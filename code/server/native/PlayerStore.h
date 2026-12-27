#pragma once

#include <limits>   // numeric_limits, for the trade overflow guards - MSVC supplies this
                    // transitively, the GCC container the server builds in does not

#include <mutex>    // Flush is serialised - see its note

#include "AtomicWrite.h"
#include "RecordFiles.h"    // one file per record - see Flush
#include "EconomyMigration.h"
#include "EconomyMutator.h"    // trade routes its arithmetic through the one boundary
#include "CharacterRecord.h"

#include "PermissionLevel.h"
#include <algorithm>
#include <chrono>
#include <utility>
/**
 * Where each player was, kept across sessions.
 *
 * This is the server-side answer to "can we have an autosave". Overwriting a Cyberpunk
 * save file would be the wrong mechanism twice over: those saves are tens of megabytes
 * and hitch the game when written, and repeatedly overwriting one means a crash mid-write
 * costs you the save entirely. They also describe a SINGLEPLAYER game - nothing about the
 * server, or the session, is in them.
 *
 * So the server keeps its own record instead. It already knows where everyone is; writing
 * that down is nearly free, cannot corrupt anyone's game, and is what actually needs to
 * survive - the position you were standing in when the game died, not the state of your
 * offline save.
 *
 * Keyed on Discord id for the same reason bans are: it is the only identifier a player
 * cannot change. Rename yourself, reinstall, come back on a different connection, and the
 * server still knows which character is yours.
 *
 * Deliberately small for now - position and facing. Inventory and appearance belong here
 * too eventually, and this is the file they go in.
 */
struct PlayerRecord
{
    std::string DiscordId;
    std::string Username;   // for reading the file by eye; identity is the id

    float X{0.f};
    float Y{0.f};
    float Z{0.f};
    float Yaw{0.f};

    int64_t LastSeen{0};    // unix seconds

    // Jail.
    //
    // Persisted for the same reason bans are: a sentence that ends when you alt-F4 is not
    // a sentence. Quitting, crashing, or waiting out a server restart must not release
    // anyone - otherwise the first thing every jailed player learns is to close the game.
    int64_t JailedUntil{0};   // unix seconds; 0 means not jailed
    float JailX{0.f};
    float JailY{0.f};
    float JailZ{0.f};
    std::string JailedBy;
    std::string JailReason;

    // The multiplayer characters this account owns. Empty means they have never made one,
    // which is what the join flow branches on.
    std::vector<CharacterRecord> Characters;

    // Which slot they are playing. Only 0 exists today.
    int ActiveSlot{0};

    // Characters they have replaced. Kept rather than deleted.
    //
    // Rerolling is a single click and a character is hours of somebody's evening: a
    // misclick that silently destroys one is the kind of thing people quit over. Nothing
    // reads these yet - they exist so that "can you get my old character back" has an
    // answer other than no.
    std::vector<CharacterRecord> RetiredCharacters;

    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(PlayerRecord, DiscordId, Username, X, Y, Z, Yaw, LastSeen,
                                                JailedUntil, JailX, JailY, JailZ, JailedBy, JailReason,
                                                Characters, ActiveSlot, RetiredCharacters)
};

struct PlayerStore
{
    void Load(const std::filesystem::path& acPath)
    {
        m_path = acPath;

        m_shard.Dir = ShardDirFor(m_path);

        /*
         * THE SHARD IS AUTHORITATIVE WHENEVER IT EXISTS.
         *
         * Records used to live in one players.json, rewritten whole on every save. That is
         * what let two server instances destroy each other - see Flush for the mechanism.
         * They now live one-per-file in players.d/, and this is the moment the two formats
         * meet.
         *
         * The rule is deliberately a HARD PRECEDENCE rather than a merge: if the directory
         * exists it wins outright and the legacy file is not even read. Merging the two
         * would mean guessing which copy of a record is newer, and the only honest input to
         * that guess - a timestamp - is exactly what a crash or a clock skew makes a lie.
         *
         * Both formats are then fed through the SAME parse and repair path below, because
         * the id backfill and the duplicate-stack collapse must happen identically whichever
         * way the records arrived. A second copy of that logic for the shard path would be a
         * second place for it to drift.
         */
        size_t unreadable = 0;
        const auto shardRecords = RecordFiles::LoadAll(m_shard, &unreadable);
        const bool fromShard = !shardRecords.empty();

        if (unreadable > 0)
        {
            // Named and counted, never silently absorbed. A record this instance could not
            // read is a player who will appear to have lost everything, and the next flush
            // must not treat their absence as deletion - which is why RecordFiles::Write
            // refuses to overwrite a file it never read.
            spdlog::error("{} record file(s) could not be read and are MISSING from this "
                          "instance. They are untouched on disk; this instance will refuse to "
                          "overwrite them.",
                          unreadable);
        }

        std::string document;

        if (fromShard)
        {
            /*
             * A players.json sitting beside a live shard is IGNORED, and that has to be said
             * out loud rather than left as a quiet precedence rule.
             *
             * Before the split, dropping a players.json into place WAS the restore procedure
             * - it is what a backup, an admin edit or a rollback produces. After the split it
             * silently does nothing, because the directory wins. Somebody will restore a
             * backup, watch the server start cleanly, and only discover hours later that it
             * loaded the shard instead. A log line is cheap; that afternoon is not.
             *
             * The retired .pre-split file left by the migration is deliberately NOT what is
             * checked here - this fires only for a players.json that exists NOW, which after
             * a migration means somebody put it there on purpose.
             */
            std::error_code strayEc;

            if (std::filesystem::exists(m_path, strayEc))
            {
                spdlog::warn("{} exists but is being IGNORED - {} holds {} record file(s) and "
                             "is authoritative. If you restored a backup by putting that file "
                             "back, it has NOT been loaded; move the directory aside first.",
                             m_path.string(), m_shard.Dir.string(), shardRecords.size());
            }

            // Reassembled into the array shape the loader below already understands, rather
            // than parsing each file separately and pushing records one at a time. One parse
            // means one place a malformed record can be caught, and it keeps the legacy
            // pre-rename metadata inspection working unchanged on the whole document.
            document.reserve(shardRecords.size() * 512);
            document.push_back('[');

            for (size_t i = 0; i < shardRecords.size(); ++i)
            {
                if (i != 0)
                    document.push_back(',');

                document += shardRecords[i];
            }

            document.push_back(']');
        }
        else
        {
            std::ifstream file(m_path);
            if (!file.is_open())
                return;   // nobody has played yet - a normal first run

            std::ostringstream buffer;
            buffer << file.rdbuf();
            document = buffer.str();
        }

        try
        {
            const auto data = nlohmann::json::parse(document);

            /*
             * Pre-rename metadata, checked on the RAW document before it is deserialised.
             *
             * EconomyRevision / MigratedAt became MoneyRevision / MoneyMigratedAt when money
             * and inventory stopped crossing the authority boundary together. Deserialising
             * drops keys the struct no longer declares, so this is the only moment the old
             * ones are still visible.
             *
             * A file that merely CONTAINS the old keys is normal and silent - every file
             * written before today does, and they all hold 0, which loads as "not migrated"
             * and is exactly right.
             *
             * A NONZERO old key is not guessed at. It would mean a record crossed the
             * boundary under the old meaning, which claimed money AND inventory, and nothing
             * in the number says how to narrow that. So it is reported loudly and left
             * alone: the new fields still default to 0, so the record is treated as
             * unmigrated, which is the safe reading in both directions.
             */
            if (const auto legacy = EconomyMigration::InspectLegacyMetadata(data); legacy.Nonzero)
            {
                spdlog::error("[ECONOMY] {} character(s) carry NONZERO pre-rename metadata "
                              "(EconomyRevision/MigratedAt). These are NOT reinterpreted as "
                              "MoneyRevision/MoneyMigratedAt - the old mark claimed money AND "
                              "inventory and nothing here can say which was meant. They load "
                              "as UNMIGRATED and migration must refuse them until a human "
                              "decides.",
                              legacy.Characters.size());

                for (const auto& id : legacy.Characters)
                    spdlog::error("[ECONOMY]   legacy metadata on character {}", id);
            }

            m_records = data.get<std::vector<PlayerRecord>>();
            spdlog::info("Loaded {} saved player position(s)", m_records.size());

            // Every character that predates ids gets one now, on load.
            //
            // The alternative was assigning them on the next save, which sounds equivalent
            // and is not: a character is only saved when its appearance changes, so
            // somebody who is happy with how they look would have had no id for weeks.
            // /whois would have answered "none yet" and /tp by id would have failed, for
            // exactly the established players an admin is most likely to be looking up.
            //
            // Retired characters are included. They are the ones most in need of a stable
            // handle, since their owner is no longer playing them and their name may since
            // have been taken by the replacement.
            int assigned = 0;

            // Duplicate stacks are collapsed HERE, on load, for the same reason ids are
            // assigned here rather than on the next save: a character is only saved when
            // something about it changes, so a record already carrying duplicates would stay
            // exploitable for as long as its owner was happy with it. Since every one of ten
            // stacks of a pistol funds its own fully-validated trade (see
            // Economy::NormaliseInventory), "fixed on next save" would have left the hole open
            // for exactly the established characters that have the most in them.
            //
            // Retired characters are included, as above - they can still be restored.
            uint32_t collapsed = 0;

            // Accounts pointed at a slot with nobody in it, repaired here for the same
            // reason ids are assigned here: the damage happens on the next SPAWN, not on
            // the next save, so "fixed when something changes" would leave every affected
            // account minting a fresh character on every join until they happened to visit
            // a ripperdoc. See RepointActiveSlot.
            int repointed = 0;

            for (auto& record : m_records)
            {
                for (auto* list : {&record.Characters, &record.RetiredCharacters})
                {
                    for (auto& character : *list)
                    {
                        if (character.CharacterId.empty())
                        {
                            character.CharacterId = GenerateCharacterId();
                            ++assigned;
                        }

                        collapsed += Economy::NormaliseInventory(character);
                    }
                }

                if (RepointActiveSlot(record))
                    ++repointed;
            }

            if (collapsed > 0)
            {
                // Loud, not silent. Duplicates are the normal shape the client sends, so a
                // nonzero count on first run is EXPECTED and is not evidence anybody cheated -
                // it is the backlog being cleared. A nonzero count on every subsequent restart
                // would mean something is still writing them, which is worth knowing.
                spdlog::warn("[ECONOMY] collapsed {} duplicate inventory stack(s) on load - "
                             "one stack per item id is now guaranteed, so Held() reports the "
                             "true holding instead of only the first stack",
                             collapsed);
            }

            if (assigned > 0 || collapsed > 0 || repointed > 0)
            {
                // Written straight back out. Ids generated but never persisted would be
                // different on every restart, which is worse than not having them - an id
                // an admin wrote down would stop working overnight.
                // Written straight back out for the collapse too: a normalisation held only in
                // memory would be redone on every restart, and the warning above would cry
                // duplicate-stacks-found forever on a file that was never actually repaired.
                // And for the repoint, for the strongest version of the same reason: a repair
                // held only in memory would be undone by the next restart, so the account
                // would go back to minting a character a session.
                m_dirty = true;
                Flush();

                if (assigned > 0)
                    spdlog::info("Gave {} existing character(s) a permanent id", assigned);

                if (repointed > 0)
                    spdlog::warn("Repointed {} account(s) away from an empty active slot - each "
                                 "would otherwise have been handed a brand-new character on "
                                 "their next join",
                                 repointed);
            }
        }
        catch (const std::exception& e)
        {
            // Unlike bans, losing this is not a safety problem - the worst case is
            // everyone spawns where their own save puts them, which is what happened
            // before this existed. So carry on rather than refusing to start.
            spdlog::error("Could not read {}: {}. Starting with no saved positions.",
                          m_path.string(), e.what());
            m_records.clear();
        }

        /*
         * THE SPLIT, done once, on the first start after this change.
         *
         * Forced dirty rather than relying on the repair above having found something: a
         * file with no duplicate stacks and no missing ids is exactly the healthy case, and
         * it is the one that would otherwise never migrate - leaving the best-kept servers
         * on the format with the data-loss bug.
         *
         * The legacy file is RETIRED rather than deleted, and only after the shard write has
         * actually succeeded. See RetireLegacyFile for why the rename is the safe direction.
         */
        if (!fromShard && !m_records.empty())
        {
            spdlog::info("Splitting {} record(s) out of {} into one file each under {}",
                         m_records.size(), m_path.string(), m_shard.Dir.string());

            m_dirty = true;
            Flush();

            if (!m_dirty)
                RetireLegacyFile();
            else
                spdlog::error("The split did not complete - {} is left exactly as it was and "
                              "remains the authoritative copy. It will be retried on the next "
                              "start.",
                              m_path.string());
        }
    }

    /**
     * Records where someone is. Overwrites their previous position.
     *
     * Called often, so it does NOT write to disk - see Flush. Writing a file every time
     * anyone moves would put a disk write in the movement path for no benefit.
     */
    void Remember(const std::string& acDiscordId, const std::string& acUsername,
                  const glm::vec3& acPosition, float aYaw)
    {
        if (acDiscordId.empty())
            return;   // unverified player - nothing durable to key on

        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();

        for (auto& record : m_records)
        {
            if (record.DiscordId == acDiscordId)
            {
                record.Username = acUsername;
                record.X = acPosition.x;
                record.Y = acPosition.y;
                record.Z = acPosition.z;
                record.Yaw = aYaw;
                record.LastSeen = now;
                m_dirty = true;
                return;
            }
        }

        m_records.push_back({acDiscordId, acUsername, acPosition.x, acPosition.y, acPosition.z, aYaw, now});
        m_dirty = true;
    }

    // Null when this player has never been seen, which is how a first-time player keeps
    // whatever position their own save gave them.
    const PlayerRecord* Find(const std::string& acDiscordId) const
    {
        if (acDiscordId.empty())
            return nullptr;

        for (const auto& record : m_records)
        {
            if (record.DiscordId == acDiscordId)
                return &record;
        }

        return nullptr;
    }

    static int64_t Now()
    {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    // ---------------------------------------------------------------- characters ----

    /**
     * Does this account already have a character to come back to?
     *
     * This is what the join flow branches on: somebody with a character is offered it,
     * somebody without goes straight to creation and is never asked to pick a save.
     */
    /**
     * Is this number already somebody's?
     *
     * Retired characters count. Their numbers are not free to reissue: people still have
     * them saved, and handing a retired character's number to a new one silently redirects
     * every message meant for someone who no longer exists to someone who never knew them.
     */
    bool IsPhoneNumberTaken(const std::string& acNumber) const
    {
        if (acNumber.empty())
            return true;   // never hand out an empty number

        for (const auto& record : m_records)
        {
            for (const auto& character : record.Characters)
            {
                if (character.PhoneNumber == acNumber)
                    return true;
            }

            for (const auto& character : record.RetiredCharacters)
            {
                if (character.PhoneNumber == acNumber)
                    return true;
            }
        }

        return false;
    }

    /**
     * Whoever currently holds this number, or nullptr.
     *
     * Resolved at the moment of use rather than stored, because a contact list holds
     * numbers and the person behind a number is a separate question - one that has a
     * different answer after a character is retired.
     */
    /**
     * A character by its own id, across every account.
     *
     * Keyed on CharacterId rather than the Discord account deliberately. Cam's reason:
     * "just in case they rename their discord account". A display name is not an identifier
     * - it changes whenever somebody feels like it - and an admin repairing a mangled
     * character name needs to name the CHARACTER, not the person who happens to own it
     * today.
     *
     * Returns the owner's Discord id through apOwnerDiscordId, because SaveCharacter is
     * keyed on the account and the caller will need it to write the change back.
     */
    const CharacterRecord* FindCharacterById(const std::string& acCharacterId,
                                             std::string* apOwnerDiscordId = nullptr,
                                             std::string* apOwnerUsername = nullptr) const
    {
        if (acCharacterId.empty())
            return nullptr;

        // Normalise before comparing, because this is what a PERSON typed.
        //
        // Ids are stored grouped ("AEC-MJ6P") and read aloud without the hyphen. A correct
        // id typed as "aecmj6p" is the same id and must find the same character; a
        // mistyped one must find nothing rather than somebody else's. ParseCharacterId
        // strips case, spaces and hyphens, verifies the check symbol, and hands back the
        // stored form - so a typo fails HERE instead of resolving to a stranger.
        //
        // An unparseable id falls through to the raw comparison rather than refusing
        // outright: legacy 16-hex ids parse fine, but anything else stored before this
        // existed should still be findable by its exact text.
        std::string reason;
        const std::string normalised = ParseCharacterId(acCharacterId, &reason);
        const std::string& wanted = normalised.empty() ? acCharacterId : normalised;

        for (const auto& record : m_records)
        {
            for (const auto& character : record.Characters)
            {
                if (character.CharacterId != wanted)
                    continue;

                if (apOwnerDiscordId)
                    *apOwnerDiscordId = record.DiscordId;

                if (apOwnerUsername)
                    *apOwnerUsername = record.Username;

                return &character;
            }
        }

        return nullptr;
    }

    const CharacterRecord* FindCharacterByPhoneNumber(const std::string& acNumber,
                                                      std::string* apOwnerDiscordId = nullptr) const
    {
        if (acNumber.empty())
            return nullptr;

        for (const auto& record : m_records)
        {
            for (const auto& character : record.Characters)
            {
                if (character.PhoneNumber != acNumber)
                    continue;

                if (apOwnerDiscordId)
                    *apOwnerDiscordId = record.DiscordId;

                return &character;
            }
        }

        return nullptr;
    }

    /**
     * Contacts and quest grants change HERE, never through SaveCharacter.
     *
     * SaveCharacter deliberately carries these fields across an incoming save, because the
     * save is built from what the client reported and the client does not know about them.
     * That protection makes it useless as a way to CHANGE them - the carried-over value
     * would win over the new one, and the change would vanish with every sign of having
     * worked. Separate mutators keep both behaviours correct instead of trading one for the
     * other.
     *
     * All of them act on the ACTIVE character, and all return false when there is nothing
     * to act on, so a caller can say what happened rather than reporting success blindly.
     */
    bool AddContact(const std::string& acDiscordId, const std::string& acNumber,
                    const std::string& acName = {})
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter || acNumber.empty())
            return false;

        if (FindContact(*pCharacter, acNumber))
            return false;   // already theirs - the caller says so rather than duplicating it

        Contact contact;
        contact.Number = acNumber;
        contact.Name = acName;

        pCharacter->Contacts.push_back(std::move(contact));
        pCharacter->UpdatedAt = Now();

        m_dirty = true;
        Flush();
        return true;
    }

    /**
     * Rename an entry the character already has.
     *
     * Separate from AddContact rather than folded into it as an upsert. "Add" and "rename"
     * fail for different reasons and a player needs to be told which happened - an upsert
     * that silently creates a contact when somebody meant to rename one is how you end up
     * with a phone book full of numbers nobody recognises.
     *
     * An empty name CLEARS it, falling back to whoever holds the number. That is a real
     * thing to want and there is no other way to express it.
     */
    bool SetContactName(const std::string& acDiscordId, const std::string& acNumber,
                        const std::string& acName)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter)
            return false;

        auto* pContact = FindContactMutable(*pCharacter, acNumber);
        if (!pContact)
            return false;

        pContact->Name = acName;
        pCharacter->UpdatedAt = Now();

        m_dirty = true;
        Flush();
        return true;
    }

    /**
     * Forget a contact. Deliberately does NOT touch anything else.
     *
     * Message history, payments and call records all survive, because they are records of
     * things that happened and deleting a phone book entry does not un-happen them. The
     * thread simply shows the number where the name used to be. This is why messages live
     * in their own store keyed on CharacterId rather than hanging off the contact list -
     * the separation is what makes this the easy behaviour instead of the careful one.
     */
    bool RemoveContact(const std::string& acDiscordId, const std::string& acNumber)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter)
            return false;

        const auto before = pCharacter->Contacts.size();

        pCharacter->Contacts.erase(
            std::remove_if(pCharacter->Contacts.begin(), pCharacter->Contacts.end(),
                           [&acNumber](const Contact& acContact)
                           { return acContact.Number == acNumber; }),
            pCharacter->Contacts.end());

        if (pCharacter->Contacts.size() == before)
            return false;

        pCharacter->UpdatedAt = Now();
        m_dirty = true;
        Flush();
        return true;
    }

    // ------------------------------------------------------------------ blocking ----

    /**
     * Does this character refuse messages from that number?
     *
     * Const and cheap, because it is checked on the path of every message rather than only
     * when somebody asks. A block that is enforced at the command surface and not at the
     * delivery surface is not a block - it is a rule the next caller gets to forget.
     */
    bool IsBlocked(const std::string& acDiscordId, const std::string& acNumber) const
    {
        const auto* pCharacter = FindCharacter(acDiscordId);
        if (!pCharacter)
            return false;

        return std::find(pCharacter->Blocked.begin(), pCharacter->Blocked.end(), acNumber) !=
               pCharacter->Blocked.end();
    }

    // The same question asked of a character directly, for paths that already have one and
    // must not resolve an account a second time - a block is the ACTIVE character's, and
    // re-resolving invites the wrong one to answer.
    static bool IsBlockedBy(const CharacterRecord& acCharacter, const std::string& acNumber)
    {
        return std::find(acCharacter.Blocked.begin(), acCharacter.Blocked.end(), acNumber) !=
               acCharacter.Blocked.end();
    }

    bool Block(const std::string& acDiscordId, const std::string& acNumber)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter || acNumber.empty())
            return false;

        if (std::find(pCharacter->Blocked.begin(), pCharacter->Blocked.end(), acNumber) !=
            pCharacter->Blocked.end())
            return false;

        pCharacter->Blocked.push_back(acNumber);
        pCharacter->UpdatedAt = Now();

        m_dirty = true;
        Flush();
        return true;
    }

    bool Unblock(const std::string& acDiscordId, const std::string& acNumber)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter)
            return false;

        const auto before = pCharacter->Blocked.size();

        pCharacter->Blocked.erase(
            std::remove(pCharacter->Blocked.begin(), pCharacter->Blocked.end(), acNumber),
            pCharacter->Blocked.end());

        if (pCharacter->Blocked.size() == before)
            return false;

        pCharacter->UpdatedAt = Now();
        m_dirty = true;
        Flush();
        return true;
    }

    // A character's saved name for a number, or nullptr when they have not saved one.
    static const Contact* FindContact(const CharacterRecord& acCharacter,
                                      const std::string& acNumber)
    {
        for (const auto& contact : acCharacter.Contacts)
        {
            if (contact.Number == acNumber)
                return &contact;
        }

        return nullptr;
    }

    static Contact* FindContactMutable(CharacterRecord& aCharacter, const std::string& acNumber)
    {
        for (auto& contact : aCharacter.Contacts)
        {
            if (contact.Number == acNumber)
                return &contact;
        }

        return nullptr;
    }

    bool AllowQuest(const std::string& acDiscordId, const std::string& acQuest)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter || acQuest.empty())
            return false;

        if (std::find(pCharacter->AllowedQuests.begin(), pCharacter->AllowedQuests.end(), acQuest) !=
            pCharacter->AllowedQuests.end())
            return false;

        pCharacter->AllowedQuests.push_back(acQuest);
        pCharacter->UpdatedAt = Now();

        m_dirty = true;
        Flush();
        return true;
    }

    bool DenyQuest(const std::string& acDiscordId, const std::string& acQuest)
    {
        auto* pCharacter = FindCharacterMutable(acDiscordId);
        if (!pCharacter)
            return false;

        const auto before = pCharacter->AllowedQuests.size();

        pCharacter->AllowedQuests.erase(
            std::remove(pCharacter->AllowedQuests.begin(), pCharacter->AllowedQuests.end(), acQuest),
            pCharacter->AllowedQuests.end());

        if (pCharacter->AllowedQuests.size() == before)
            return false;

        pCharacter->UpdatedAt = Now();
        m_dirty = true;
        Flush();
        return true;
    }

    bool HasCharacter(const std::string& acDiscordId) const
    {
        return FindCharacter(acDiscordId) != nullptr;
    }

    const CharacterRecord* FindCharacter(const std::string& acDiscordId, int aSlot = -1) const
    {
        const auto* pRecord = Find(acDiscordId);
        if (!pRecord)
            return nullptr;

        const int slot = (aSlot < 0) ? pRecord->ActiveSlot : aSlot;

        for (const auto& character : pRecord->Characters)
        {
            if (character.Slot == slot)
                return &character;
        }

        return nullptr;
    }

    /**
     * Stores a newly created or updated character.
     *
     * Written through immediately. A character is the single most expensive thing a
     * player produces here, and losing one to a crash in the thirty-second window before
     * the next timed flush is not a trade worth making for one file write.
     */
    void SaveCharacter(const std::string& acDiscordId, const std::string& acUsername,
                       CharacterRecord acCharacter)
    {
        if (acDiscordId.empty())
            return;

        // Given an id the first time it is stored, and never again.
        //
        // Assigned here rather than at creation because this is the single point every
        // character passes through - the creator, a ripperdoc edit, a rename and an admin
        // change all end up on this line. Anything that arrives without an id is either
        // brand new or predates ids existing, and both want the same treatment.
        if (acCharacter.CharacterId.empty())
        {
            if (const auto* pExisting = FindCharacter(acDiscordId, acCharacter.Slot);
                pExisting && !pExisting->CharacterId.empty())
            {
                // Editing a character that already has one. Keeping it is the whole point:
                // an id that changed when you visited a ripperdoc would be no use to any
                // command that references it.
                acCharacter.CharacterId = pExisting->CharacterId;
            }
            else
            {
                acCharacter.CharacterId = GenerateCharacterId();
            }
        }

        auto* pRecord = FindMutable(acDiscordId);

        if (!pRecord)
        {
            m_records.push_back({acDiscordId, acUsername});
            pRecord = &m_records.back();
        }

        pRecord->Username = acUsername;

        const auto now = Now();

        for (auto& existing : pRecord->Characters)
        {
            if (existing.Slot != acCharacter.Slot)
                continue;

            const auto created = existing.CreatedAt;   // not reset by an edit

            // Server-owned fields, carried across the assignment below.
            //
            // `existing = acCharacter` replaces the whole record, and the caller is usually
            // a save built from what the CLIENT reported - which knows nothing about phone
            // numbers, contacts or quest grants and therefore sends them empty. Without
            // this, every autosave would quietly erase a player's contact list and an
            // admin's quest grants, and the damage would look exactly like a save that
            // worked. Same shape as the CreatedAt line above, and the same reason.
            const auto number = existing.PhoneNumber;
            const auto contacts = existing.Contacts;
            const auto blocked = existing.Blocked;
            const auto allowed = existing.AllowedQuests;

            existing = acCharacter;
            existing.CreatedAt = created ? created : now;
            existing.UpdatedAt = now;

            if (!number.empty())
                existing.PhoneNumber = number;
            if (!contacts.empty())
                existing.Contacts = contacts;
            if (!blocked.empty())
                existing.Blocked = blocked;
            if (!allowed.empty())
                existing.AllowedQuests = allowed;

            if (existing.PhoneNumber.empty())
                existing.PhoneNumber = MakeUniquePhoneNumber();

            m_dirty = true;
            Flush();
            return;
        }

        auto added = acCharacter;
        added.CreatedAt = now;
        added.UpdatedAt = now;

        if (added.PhoneNumber.empty())
            added.PhoneNumber = MakeUniquePhoneNumber();

        pRecord->Characters.push_back(added);

        m_dirty = true;
        Flush();
    }

    /**
     * Puts the current character aside so a new one can be made in its place.
     *
     * Retired rather than deleted. Rerolling is one click and a character is hours of
     * somebody's evening - "I clicked the wrong thing" needs a better answer than "it is
     * gone". Nothing reads the retired list yet; it exists so that answer can be written
     * later without a time machine.
     */
    /**
     * How many character slots an account has, from its role.
     *
     * One for a player, four for staff. Cam's rule: admins and above get four.
     *
     * A PERMISSION, so the server decides it and the client is told. A client that works out
     * its own allowance is a client that can grant itself an allowance.
     */
    static int SlotsForLevel(EPermissionLevel aLevel)
    {
        // EVERY staff rank, support included. Cam's call, 2026-09-02: "all should get 4
        // character slots", and support "just gets extra character slots, nothing else".
        //
        // kSupport is the LOWEST staff rung, so this is the widest staff test there is -
        // and it is deliberately the only check support satisfies. Everything else on the
        // server asks for `>= kModerator` or higher, which support sits below.
        return aLevel >= EPermissionLevel::kSupport ? kStaffSlots : kPlayerSlots;
    }

    static constexpr int kPlayerSlots = 1;
    static constexpr int kStaffSlots = 4;

    /**
     * How many slots an account can EVER have, unlocked or not.
     *
     * The selection screen draws all four for everybody - a public account sees its one
     * unlocked slot and three locked ones, rather than seeing one slot and no hint that
     * more exist. zeldfep, 2026-09-07: "4 for devs and 4 for public players 1 slot
     * unlocked 3 more after purchasing so just grey them out for now".
     *
     * Kept beside the entitlements because the two must never disagree: a staff allowance
     * larger than the ceiling would be slots nothing could draw.
     */
    static constexpr int kMaxSlots = 4;

    static_assert(kStaffSlots <= kMaxSlots, "staff cannot be entitled to more slots than exist");
    static_assert(kPlayerSlots <= kMaxSlots, "players cannot be entitled to more slots than exist");

    /**
     * The most rows one account may EVER write, across every character it has ever had.
     *
     * Separate from the slot count, and it exists because deletion is soft: a retired
     * character keeps its row so its id is never reissued and the deletion can be undone.
     * Which means create-and-delete-and-create writes a new row every single time, and
     * without a ceiling one account can grow the file forever.
     *
     * Sixty is not a considered figure - it is "far more than anybody will legitimately use,
     * and far fewer than a script can produce in an afternoon".
     */
    static constexpr int kLifetimeRowCeiling = 60;

    /**
     * Whether this account may create a character in this slot, and why not if not.
     *
     * Returns an empty string for yes, or a stable refusal code. Codes rather than sentences
     * so the caller can branch, log and render them - "slot_taken" survives translation and a
     * log grep in a way that "That slot already has a character on it" does not.
     */
    std::string MayCreateInSlot(const std::string& acDiscordId, int aSlot, EPermissionLevel aLevel) const
    {
        const int slots = SlotsForLevel(aLevel);

        if (aSlot < 0 || aSlot >= slots)
            return "slot_out_of_range";

        const auto* pRecord = Find(acDiscordId);
        if (!pRecord)
            return {}; // no record yet: the first character of a new account

        for (const auto& character : pRecord->Characters)
        {
            if (character.Slot == aSlot)
                return "slot_taken";
        }

        // Live and retired both count. The ceiling is about rows written, not characters
        // held - that is the whole reason it is separate from the slot count.
        const size_t rows = pRecord->Characters.size() + pRecord->RetiredCharacters.size();

        if (rows >= static_cast<size_t>(kLifetimeRowCeiling))
            return "row_ceiling";

        return {};
    }

    /**
     * The live characters on an account, for the selector.
     *
     * Returns them as they are stored, INCLUDING their slot numbers, which are not
     * contiguous: retiring the character in slot 1 of three leaves slots 0 and 2 occupied.
     * The caller draws holes where the gaps are rather than renumbering, because a slot
     * number that moves is a slot number somebody's UI is about to act on wrongly.
     */
    const std::vector<CharacterRecord>* GetCharacters(const std::string& acDiscordId) const
    {
        const auto* pRecord = Find(acDiscordId);
        return pRecord ? &pRecord->Characters : nullptr;
    }

    /**
     * Play as the character in this slot.
     *
     * Refuses rather than falling back to slot 0. "You asked for a character that is not
     * there, so here is a different one" is how somebody ends up playing, and saving over,
     * a character they did not choose.
     */
    /**
     * Point the account at one of its slots.
     *
     * AN EMPTY SLOT IS A VALID DESTINATION, and that is the whole mechanism behind adding a
     * character rather than replacing one. Selecting an empty slot arms it: the account is
     * now pointed somewhere with nobody in it, and the next appearance save creates a
     * character THERE instead of overwriting whoever was in play.
     *
     * This used to refuse with "empty_slot", which is why NEW CHARACTER could only ever
     * replace - there was no way to be pointed at an empty slot, so every creation landed
     * on the character you already had.
     *
     * The entitlement is checked here rather than trusted from the caller, because this is
     * the line that decides which slots an account may use at all. A locked slot is not a
     * refusal about state, it is a refusal about permission, and it gets its own code so
     * the client can say "buy it" rather than "try again".
     */
    std::string SelectSlot(const std::string& acDiscordId, int aSlot, EPermissionLevel aLevel)
    {
        if (aSlot < 0 || aSlot >= kMaxSlots)
            return "slot_out_of_range";

        if (aSlot >= SlotsForLevel(aLevel))
            return "slot_locked";

        auto* pRecord = FindMutable(acDiscordId);
        if (!pRecord)
        {
            // An account with no record is already on slot 0 (see ActiveSlotFor), so asking for
            // it is a success with nothing to write. Refusing it told every brand-new player
            // their new character could not be started, while it started anyway.
            return aSlot == 0 ? std::string{} : std::string{"no_account"};
        }

        if (pRecord->ActiveSlot != aSlot)
        {
            pRecord->ActiveSlot = aSlot;
            m_dirty = true;
            Flush();
        }

        return {};
    }

    /**
     * Which slot this account is pointed at. Zero for an account with no record yet, which
     * is the first slot every account starts on.
     */
    int ActiveSlotFor(const std::string& acDiscordId) const
    {
        const auto* pRecord = Find(acDiscordId);
        return pRecord ? pRecord->ActiveSlot : 0;
    }

    /**
     * THE RULE: an account that HAS characters is never left pointed at a hole.
     *
     * "Make a new character every single session" is this one state, and it is durable.
     * SelectSlot deliberately accepts an empty slot - that is the whole mechanism for
     * ADDING a character rather than replacing one (see its note) - but the arming is
     * session-shaped and the storage is not. ActiveSlot is persisted, and nothing ever
     * un-points it, so every way a creation fails to complete leaves the pointer aimed at
     * nobody forever:
     *
     *   - the selector arms "create in empty slot N" and the player quits, crashes, or
     *     never finishes the creator (test.116, 2026-12-08: a stray click at the moment the
     *     selector opened armed slot 2 on its own, and the next connect came back
     *     "active slot 1 (EMPTY)" - Atlas
     *     the-character-selector-acts-on-the-click-that-opened-it-and);
     *   - "/character new" points at the first free slot and says so, and the player never
     *     goes to a ripperdoc;
     *   - the character in the active slot is retired or deleted.
     *
     * What that costs on EVERY later session, with the character still sitting safely in
     * another slot:
     *
     *   1. FindCharacter(discordId) answers null, because it reads the ACTIVE slot.
     *   2. Level::HandleSpawnCharacterRequest therefore reads bornThisSession == true,
     *      relocates them to the arrivals point and sets RelocatedAwaitingRecord.
     *   3. HandleSaveCharacterRequest also sees null, so it starts from CharacterRecord{}
     *      instead of the stored one and writes it to ActiveSlotFor() - MINTING A NEW
     *      CHARACTER into the empty slot from whatever body is standing there.
     *
     * So the record is saved, the login roster is correct, and the player is still handed a
     * stranger every time. The pajeet-vanishes fix made the selector SHOW the real
     * characters; it did not stop the server playing and saving an empty slot.
     *
     * The repair cannot cancel a creation that is genuinely in flight, because a creation
     * lives inside one connection and this is only ever called BEFORE one exists - at load,
     * and at the moment an account is admitted. By then any arming from an earlier session
     * is not in flight; it is debris.
     *
     * Deliberately NOT applied to an account with no characters at all: slot 0 is the right
     * place for a brand-new account's first character, and there is no occupied slot to
     * point at.
     *
     * The lowest occupied slot, not the newest. It is stable across restarts and does not
     * depend on a timestamp, which is the field a crash or a clock skew makes a lie.
     */
    static bool RepointActiveSlot(PlayerRecord& aRecord)
    {
        if (aRecord.Characters.empty())
            return false;

        // Tracked as a POINTER, not just an index, because the log line below has to name
        // the character actually being pointed at. Characters is not ordered by slot - a
        // retire-and-recreate leaves it in insertion order - so front() is not the lowest
        // slot, and naming it would print somebody else's character in the one line anybody
        // reads to find out what happened.
        const CharacterRecord* pLowest = nullptr;

        for (const auto& character : aRecord.Characters)
        {
            if (character.Slot == aRecord.ActiveSlot)
                return false;   // pointed at a real character - nothing to do

            if (!pLowest || character.Slot < pLowest->Slot)
                pLowest = &character;
        }

        if (!pLowest || pLowest->Slot == aRecord.ActiveSlot)
            return false;

        spdlog::warn("[Character] account {} was pointed at EMPTY slot {} while holding {} "
                     "character(s) - repointed at slot {} ('{}'). Left alone, the next spawn "
                     "would have read that hole as a brand-new character, relocated them to "
                     "the arrivals point, and saved whatever body arrived into the empty slot.",
                     aRecord.DiscordId, aRecord.ActiveSlot, aRecord.Characters.size(),
                     pLowest->Slot, pLowest->Name.empty() ? "unnamed" : pLowest->Name.c_str());

        aRecord.ActiveSlot = pLowest->Slot;
        return true;
    }

    /**
     * Repair one account, written through immediately.
     *
     * Called at admission, which is the last moment before anything reads the active slot
     * for this session and the first moment the server knows which account has arrived. A
     * restart-time repair alone would miss the account that armed an empty slot and
     * reconnected without the server going down.
     */
    bool HealActiveSlot(const std::string& acDiscordId)
    {
        auto* pRecord = FindMutable(acDiscordId);

        if (!pRecord || !RepointActiveSlot(*pRecord))
            return false;

        m_dirty = true;
        Flush();
        return true;
    }

    /**
     * The lowest slot this account may use and has nobody in, or -1 when it is full.
     *
     * "May use" is the entitlement, so a public account with one slot and one character is
     * full at one - the other three exist on screen but are not theirs yet.
     */
    int FirstFreeSlot(const std::string& acDiscordId, EPermissionLevel aLevel) const
    {
        const int slots = SlotsForLevel(aLevel);
        const auto* pRecord = Find(acDiscordId);

        if (!pRecord)
            return slots > 0 ? 0 : -1;

        for (int slot = 0; slot < slots; ++slot)
        {
            bool taken = false;

            for (const auto& character : pRecord->Characters)
            {
                if (character.Slot == slot)
                {
                    taken = true;
                    break;
                }
            }

            if (!taken)
                return slot;
        }

        return -1;
    }

    bool RetireCharacter(const std::string& acDiscordId, int aSlot = -1)
    {
        auto* pRecord = FindMutable(acDiscordId);
        if (!pRecord)
            return false;

        const int slot = (aSlot < 0) ? pRecord->ActiveSlot : aSlot;

        for (auto it = pRecord->Characters.begin(); it != pRecord->Characters.end(); ++it)
        {
            if (it->Slot != slot)
                continue;

            auto retired = *it;
            retired.UpdatedAt = Now();
            pRecord->RetiredCharacters.push_back(retired);

            pRecord->Characters.erase(it);

            m_dirty = true;
            Flush();
            return true;
        }

        return false;
    }

    // Jail is written through immediately rather than waiting for the next timed flush.
    // Thirty seconds is a fine window to lose a position in; it is not a fine window in
    // which a sentence can vanish because the server went down.
    void SetJail(const std::string& acDiscordId, const std::string& acUsername,
                 int64_t aUntil, const glm::vec3& acCell,
                 const std::string& acBy, const std::string& acReason)
    {
        if (acDiscordId.empty())
            return;

        auto* pRecord = FindMutable(acDiscordId);

        if (!pRecord)
        {
            m_records.push_back({acDiscordId, acUsername});
            pRecord = &m_records.back();
        }

        pRecord->Username = acUsername;
        pRecord->JailedUntil = aUntil;
        pRecord->JailX = acCell.x;
        pRecord->JailY = acCell.y;
        pRecord->JailZ = acCell.z;
        pRecord->JailedBy = acBy;
        pRecord->JailReason = acReason;

        m_dirty = true;
        Flush();
    }

    void ClearJail(const std::string& acDiscordId)
    {
        auto* pRecord = FindMutable(acDiscordId);
        if (!pRecord)
            return;

        pRecord->JailedUntil = 0;
        pRecord->JailedBy.clear();
        pRecord->JailReason.clear();

        m_dirty = true;
        Flush();
    }

    PlayerRecord* FindMutable(const std::string& acDiscordId)
    {
        if (acDiscordId.empty())
            return nullptr;

        for (auto& record : m_records)
        {
            if (record.DiscordId == acDiscordId)
                return &record;
        }

        return nullptr;
    }

    /**
     * The active character, writable. Mirrors FindCharacter's slot rule so a mutation and a
     * read never disagree about which character "theirs" means.
     */
    CharacterRecord* FindCharacterMutable(const std::string& acDiscordId, int aSlot = -1)
    {
        auto* pRecord = FindMutable(acDiscordId);
        if (!pRecord)
            return nullptr;

        const int slot = (aSlot < 0) ? pRecord->ActiveSlot : aSlot;

        for (auto& character : pRecord->Characters)
        {
            if (character.Slot == slot)
                return &character;
        }

        return nullptr;
    }

    // ------------------------------------------------------------------- trading ----

    /**
     * One side of an exchange: what this character GIVES.
     *
     * Addressed by CharacterId, like everything else that belongs to a character rather
     * than an account. A player's two characters are two traders.
     */
    struct TradeSide
    {
        std::string CharacterId;
        int64_t Money{0};
        std::vector<CharacterRecord::ItemStack> Items;
    };

    /**
     * Move both sides at once, or move nothing.
     *
     * HERE, IN THE STORE, and not in a trade system beside it. This file is already the
     * authority for money and possessions; a second thing that could also move them would
     * be a second authority, and the two would disagree the first time either changed.
     * The trade system decides WHETHER an exchange happens. This decides that it happens
     * completely.
     *
     * ATOMICITY, and honestly what kind. Both records are copied, both copies are mutated,
     * everything is validated against the copies, and only then are they written back -
     * followed by ONE flush. So there is no ordering in which a partial exchange becomes
     * visible to anything else on the server, and no window where one side has paid and
     * the other has not.
     *
     * What this is NOT is durable-transactional. The backing store is a JSON file; if the
     * process dies inside Flush the file can be truncated, and no amount of care here fixes
     * that. The brief asks for a write-ahead journal, and that belongs with the move to a
     * database rather than bolted onto a file - which is also where the replicable-instance
     * rule takes it. The audit ledger records every completed trade in the meantime, which
     * is what makes a bad outcome repairable rather than invisible.
     *
     * Returns false and changes NOTHING on any failure, with a stable reason.
     */
    bool ApplyTrade(const TradeSide& acLeft, const TradeSide& acRight, std::string* apReason = nullptr)
    {
        const auto fail = [apReason](const char* acpWhy)
        {
            if (apReason)
                *apReason = acpWhy;
            return false;
        };

        if (acLeft.CharacterId == acRight.CharacterId)
            return fail("same_character");

        auto* pLeftRecord = FindRecordByCharacterId(acLeft.CharacterId);
        auto* pRightRecord = FindRecordByCharacterId(acRight.CharacterId);

        if (!pLeftRecord || !pRightRecord)
            return fail("no_character");

        auto* pLeft = FindCharacterInRecord(*pLeftRecord, acLeft.CharacterId);
        auto* pRight = FindCharacterInRecord(*pRightRecord, acRight.CharacterId);

        if (!pLeft || !pRight)
            return fail("no_character");

        /*
         * REVISION HEADROOM IS PART OF VALIDATION, checked before a single byte moves.
         *
         * Asked here rather than at the end because discovering that the second participant
         * cannot take another revision AFTER the first has been mutated would mean unwinding
         * a transaction that should never have started. A trade where either side is
         * exhausted fails whole - both live records untouched.
         *
         * Unmigrated characters answer Success and stay at revision 0, so this changes
         * nothing for the legacy population while migration is inactive.
         */
        // Only asked when money is actually going to move. A trade that advances no revision
        // needs no revision headroom, and refusing an ITEM-ONLY trade because somebody's
        // MoneyRevision is exhausted would block a transaction that never touches the field.
        if (acLeft.Money > 0 || acRight.Money > 0)
        {
            if (Economy::CanAdvanceRevision(*pLeft) != Economy::Result::Success ||
                Economy::CanAdvanceRevision(*pRight) != Economy::Result::Success)
            {
                return fail("revision_exhausted");
            }
        }

        // Copies. Every mutation below happens on these, so a validation failure halfway
        // through leaves the real records untouched rather than half-traded.
        CharacterRecord left = *pLeft;
        CharacterRecord right = *pRight;

        if (!MoveAssets(left, right, acLeft, apReason))
            return false;

        if (!MoveAssets(right, left, acRight, apReason))
            return false;

        /*
         * ONE revision each, for the whole trade - and ONLY IF MONEY MOVED.
         *
         * Not one per item, not one per direction, not one per Economy call: a trade of two
         * thousand eddies and three items is ONE thing that happened to each participant.
         * The primitives deliberately do not touch the revision so that this is the only
         * place it can advance.
         *
         * THE MONEY GATE (stage 6). The field is MoneyRevision now, not EconomyRevision, so
         * an ITEM-ONLY TRADE MUST NOT ADVANCE IT - and item-only trades are real, deliberate
         * and tested ("an item-only trade succeeds - zero money is not an error"). Advancing
         * there would tell a client its balance had changed when nothing had touched it.
         *
         * Either side offering money moves BOTH balances, so one flag covers both
         * participants. Note this stays true when the two offers are equal: 500 each way is
         * a debit and a credit on each side, not a no-op, and both balances really did
         * change on the way through.
         */
        const bool moneyMoved = acLeft.Money > 0 || acRight.Money > 0;

        if (moneyMoved)
        {
            Economy::AdvanceRevision(left);
            Economy::AdvanceRevision(right);
        }

        // Only now does anything real change.
        *pLeft = left;
        *pRight = right;

        const auto now = Now();
        pLeft->UpdatedAt = now;
        pRight->UpdatedAt = now;

        m_dirty = true;
        Flush();

        if (apReason)
            apReason->clear();

        return true;
    }

    /**
     * What a character can actually spend, given what they have already promised.
     *
     * The brief's concurrency case: somebody with 10,000 who has offered 8,000 in a live
     * trade must not also be able to send 8,000 by phone. Reserved money is not available
     * money, and every path that spends has to ask the same question or the reservation is
     * decorative.
     *
     * The reserved figure comes from the caller - the trade system owns live trades and
     * this file does not know about them - so that this stays the single authority on what
     * is OWNED without also becoming the authority on what is promised.
     */
    static int64_t AvailableMoney(const CharacterRecord& acCharacter, int64_t aReserved)
    {
        const auto available = acCharacter.Money - aReserved;
        return available > 0 ? available : 0;
    }

    // How many of an item a character holds. Zero for one they do not.
    static uint32_t HeldQuantity(const CharacterRecord& acCharacter, uint64_t aItemId)
    {
        for (const auto& stack : acCharacter.Inventory)
        {
            if (stack.Id == aItemId)
                return stack.Quantity;
        }

        return 0;
    }

    // Writes only when something actually changed, so calling this on a timer is cheap.
    /**
     * What the trust-once economy migration WOULD do. Changes nothing.
     *
     * Phase 5 stage 3. Reads the server's own persisted records - never a client's save,
     * never a live inventory query, never anything the client can influence.
     *
     * NOT CALLED BY ANYTHING during normal operation. See EconomyMigration.h for why the
     * mechanism exists before it is allowed to run.
     */
    EconomyMigration::Report InspectEconomyMigration() const
    {
        return EconomyMigration::Inspect(GatherCharacters(m_records));
    }

    /**
     * Cross the boundary for every character, or for none of them.
     *
     * THE TRANSACTION, and its order is the whole point:
     *
     *     inspect the live records          - read only
     *     refuse unless every one is clean  - all or nothing
     *     COPY them                         - the live set is still untouched
     *     migrate the copy
     *     persist the copy atomically       - Stage 1's guarantee, same writer
     *     only THEN swap the copy in
     *
     * The last two lines in that order are what stops RAM and disk disagreeing. Migrating
     * the live records first and persisting afterwards would mean a failed write leaves the
     * server believing everybody is migrated while the file says nobody is - and the next
     * successful save would then write that false belief to disk permanently.
     *
     * Persistence goes through AtomicWrite, exactly as Flush does, under the same mutex.
     * There is deliberately no second writer.
     *
     * `aNowSeconds` is injected rather than read here so tests are deterministic; callers
     * pass server time.
     */
    bool CommitEconomyMigration(int64_t aNowSeconds, EconomyMigration::Report* apReport = nullptr,
                                std::string* apError = nullptr)
    {
        const auto fail = [apError](const char* acpWhy)
        {
            if (apError)
                *apError = acpWhy;
            return false;
        };

        std::lock_guard<std::mutex> lock(m_writeMutex);

        const auto report = EconomyMigration::Inspect(GatherCharacters(m_records));

        if (apReport)
            *apReport = report;

        if (!report.CanCommit())
            return fail("some records need attention - nothing was migrated");

        if (report.Candidates == 0)
            return true;   // everything already migrated; a no-op is a success

        // The copy. Nothing live is touched until the write has succeeded.
        std::vector<PlayerRecord> candidate = m_records;

        size_t migrated = 0;

        for (auto& record : candidate)
        {
            for (auto* pList : {&record.Characters, &record.RetiredCharacters})
            {
                for (auto& character : *pList)
                {
                    if (EconomyMigration::Apply(character, aNowSeconds))
                        ++migrated;
                }
            }
        }

        /*
         * PERSISTED THROUGH THE SHARD, which CHANGES THIS FUNCTION'S GUARANTEE. Read this
         * before relying on the old one.
         *
         * It used to serialise the whole migrated population and write it with ONE atomic
         * replace, so the population was marked either entirely or not at all. Records now
         * live one per file, and there is no single atomic write across a directory - so
         * that guarantee is not available any more and pretending otherwise would be worse
         * than losing it.
         *
         * What replaces it is IDEMPOTENCE. EconomyMigration::Apply skips a character that is
         * already marked, and AlreadyMigrated counts them, so a run that writes some records
         * and fails on others leaves a population that is partly marked and entirely safe to
         * migrate again - the next run finishes the rest and marks nothing twice. The
         * property that actually mattered (no character is ever double-migrated, and none is
         * marked without its data being on disk) still holds; the property that was lost
         * (every character crosses the line in the same instant) was never observable by
         * anything but a reader looking at the file mid-write, which per-record files make
         * impossible anyway.
         *
         * MEMORY IS SWAPPED FIRST so Flush serialises the migrated records, and ROLLED BACK
         * if the flush did not fully succeed - m_dirty surviving a Flush is exactly the
         * signal that at least one record was refused or failed. Rolling memory back keeps
         * the old invariant that the server never believes a migration the disk did not take.
         */
        auto previous = m_records;

        m_records = std::move(candidate);
        m_dirty = true;
        FlushLocked();   // the lock is already held by this function

        if (m_dirty)
        {
            m_records = std::move(previous);
            m_dirty = false;

            spdlog::error("[MIGRATION] could not persist every record. Memory is rolled back "
                          "and this server has NOT marked the population migrated. Any record "
                          "that did reach disk is marked and will be skipped next time, so "
                          "running the migration again is safe and is the fix.");
            return fail("the write failed");
        }

        spdlog::info("[MIGRATION] economy migration committed: {} character(s) migrated, {} "
                     "already were. Their money and inventory are unchanged; the server now "
                     "owns them.",
                     migrated, report.AlreadyMigrated);

        return true;
    }

    // Whether a change is waiting for Flush - for the shutdown trace in ~GameServer.
    bool IsDirty() const
    {
        return m_dirty;
    }

    /**
     * Persist every record, one file per record, without ever leaving one truncated.
     *
     * TWO rewrites are behind this comment and the heading used to name only the first.
     * Originally every character on the server lived in ONE players.json, opened with an
     * ofstream - which TRUNCATES - and then streamed into. Between those two moments the
     * authoritative copy of every character DID NOT EXIST, so a crash, a power cut, a full
     * disk or a killed container in that window left an empty or half-written file with no
     * backup. AtomicWrite fixed that by writing a temporary and replacing, and BanList.h
     * still uses it for exactly that reason.
     *
     * Then the one-file-per-record split (players.d/<id>.json) replaced the whole-file
     * rewrite outright, because an atomic rewrite of one shared document still makes every
     * character a write conflict with every other - two instances serving different players
     * clobbered each other. So this function no longer writes players.json at all: it calls
     * RecordFiles::Write per record, and the truncation hazard the old heading warned about
     * is gone by construction rather than by careful ordering.
     *
     * Kept rather than deleted because the ORDER of AtomicWrite is still the design wherever
     * a single document genuinely has to be replaced whole, and the next person to add one
     * should know why it exists before reaching for an ofstream.
     *
     * SERIALISED FIRST, INTO MEMORY. A json exception now happens before anything on disk
     * has been touched, so a record that cannot be serialised costs a log line rather than
     * the database.
     *
     * LOCKED. The three callers - the thirty-second tick, the disconnect path and the
     * destructor - are all on the game thread today, but a shutdown racing a tick would
     * interleave two serialisations into one file, and a file that is half one state and
     * half another is corrupt in a way that reads as valid JSON. The mutex is uncontended
     * on the normal path and removes the whole class.
     *
     * m_dirty is cleared ONLY on success. A failed write leaves the store dirty so the next
     * tick tries again, rather than silently believing it has been saved.
     */
    void Flush()
    {
        if (!m_dirty || m_path.empty())
            return;

        std::lock_guard<std::mutex> lock(m_writeMutex);

        // Re-checked under the lock: another caller may have written it while we waited.
        if (!m_dirty)
            return;

        FlushLocked();
    }

    /**
     * The write itself, with the lock ALREADY HELD by the caller.
     *
     * Split out because CommitEconomyMigration holds m_writeMutex for the whole commit and
     * then needs to persist - and calling Flush() from there relocks a non-recursive
     * std::mutex on the same thread, which is undefined behaviour. It does not hang in a
     * way anybody would recognise either: MSVC fail-fasts with 0xC0000409, a stack-buffer
     * overrun code that sends you looking for memory corruption rather than a lock. Making
     * the locking explicit in the NAME is the cheap way to stop that returning.
     */
    void FlushLocked()
    {
        size_t written = 0;
        size_t unchanged = 0;
        size_t conflicts = 0;
        size_t failures = 0;

        for (const auto& record : m_records)
        {
            std::string payload;

            try
            {
                payload = nlohmann::json(record).dump(2);
            }
            catch (const std::exception& e)
            {
                // Serialised into memory first, so a record that cannot be serialised costs
                // a log line rather than a file. Per record now rather than per document:
                // one unserialisable record used to cost EVERY record its save.
                spdlog::error("Could not serialise record {}: {}. Its file is UNCHANGED and "
                              "still valid; every other record is still written.",
                              record.DiscordId, e.what());
                ++failures;
                continue;
            }

            std::string detail;

            switch (RecordFiles::Write(m_shard, record.DiscordId, payload, &detail))
            {
            case RecordFiles::Result::Written:
                ++written;

                if (!detail.empty())
                    spdlog::warn("record {}: {}", record.DiscordId, detail);

                break;

            case RecordFiles::Result::Unchanged:
                ++unchanged;
                break;

            case RecordFiles::Result::Conflict:
                // NOT overwritten, and deliberately loud. Another process changed this
                // record since we read it, and there is no generic way to reconcile two
                // divergent records - so both are kept: theirs on disk, ours in memory and
                // still dirty. A silent overwrite would keep one and call it a save.
                spdlog::error("[CONCURRENCY] record {} NOT written: {}. Another server "
                              "instance owns this player. Our copy is kept in memory and will "
                              "be retried; nothing on disk was overwritten.",
                              record.DiscordId, detail);
                ++conflicts;
                break;

            case RecordFiles::Result::Failed:
                spdlog::error("Could not write record {}: {}. The previous file is intact - "
                              "it will be retried on the next save.",
                              record.DiscordId, detail);
                ++failures;
                break;
            }
        }

        if (written > 0 || conflicts > 0 || failures > 0)
        {
            spdlog::info("Saved {} record(s); {} unchanged, {} refused as conflicts, {} failed",
                         written, unchanged, conflicts, failures);
        }

        /*
         * CLEARED ONLY WHEN EVERY RECORD IS SAFELY ON DISK.
         *
         * A conflict counts as not-saved, exactly like a failed write, because from this
         * instance's point of view they are the same thing: our version is still only in
         * memory. Leaving the store dirty means the next tick tries again, which is what
         * recovers the case where the other instance releases the player.
         *
         * It also means a PERMANENT conflict logs on every tick rather than once. That is
         * the intended trade: two instances both believing they own the same player is a
         * misconfiguration that should be impossible to ignore, and the alternative - going
         * quiet after the first complaint - is how it would be ignored.
         */
        if (conflicts == 0 && failures == 0)
            m_dirty = false;
    }

    /**
     * Where one record's file lives. players.json -> players.d/<id>.json
     *
     * Derived from the path the caller gave rather than configured separately, so there is
     * no way to point the two halves at different places.
     */
    static std::filesystem::path ShardDirFor(const std::filesystem::path& acPath)
    {
        return acPath.parent_path() / (acPath.stem().string() + ".d");
    }

    /**
     * Rename the legacy whole-file document out of the way once the shard holds everything.
     *
     * RENAMED, NOT DELETED, and the direction matters. If this build is rolled back, the old
     * code looks for players.json, does not find it, and starts empty - whereupon its first
     * save writes a fresh players.json and leaves players.d/ untouched, so rolling forward
     * again recovers everything. Had the file been LEFT in place, the old code would have
     * loaded a now-stale document and then written it back over itself, and every change
     * made since the split would be gone. Starting empty is alarming; starting stale is
     * silent data loss, so the alarming option is the safe one.
     *
     * A failure here is logged and otherwise ignored: the shard is already authoritative by
     * this point, and Load will not read the legacy file again while the directory exists.
     */
    void RetireLegacyFile()
    {
        std::error_code ec;
        const auto retired = m_path.string() + ".pre-split";

        std::filesystem::rename(m_path, retired, ec);

        if (ec)
        {
            spdlog::warn("Split finished, but {} could not be renamed to {}: {}. It is now "
                         "STALE and is no longer read - the directory beside it is "
                         "authoritative.",
                         m_path.string(), retired, ec.message());
            return;
        }

        spdlog::info("Split finished. {} is retired as {} and is no longer read.",
                     m_path.string(), retired);
    }

private:
    PlayerRecord* FindRecordByCharacterId(const std::string& acCharacterId)
    {
        for (auto& record : m_records)
        {
            for (auto& character : record.Characters)
            {
                if (character.CharacterId == acCharacterId)
                    return &record;
            }
        }

        return nullptr;
    }

    static CharacterRecord* FindCharacterInRecord(PlayerRecord& aRecord,
                                                  const std::string& acCharacterId)
    {
        for (auto& character : aRecord.Characters)
        {
            if (character.CharacterId == acCharacterId)
                return &character;
        }

        return nullptr;
    }

    /**
     * Take what one side offered off them and put it on the other. Conserving, always.
     *
     * The governing rule of the whole trade system: it never CREATES value, it only moves
     * value that already exists. So every removal is checked against what is actually held,
     * and every addition is exactly what was removed - no rounding, no clamping to zero
     * that would silently vaporise the remainder, and no path where a quantity is added
     * without having been taken.
     *
     * Operates on the caller's COPIES. Returning false mid-way leaves those copies
     * inconsistent, which is exactly why ApplyTrade validates on copies and only assigns
     * the real records once both directions have succeeded.
     */
    static bool MoveAssets(CharacterRecord& aFrom, CharacterRecord& aTo, const TradeSide& acOffer,
                           std::string* apReason)
    {
        const auto fail = [apReason](const char* acpWhy)
        {
            if (apReason)
                *apReason = acpWhy;
            return false;
        };

        if (acOffer.Money < 0)
            return fail("negative_money");   // "pay me" is theft with extra steps

        if (aFrom.Money < acOffer.Money)
            return fail("insufficient_funds");

        // Items first, so a failure on the last stack does not leave money already moved
        // in this copy - it costs nothing and keeps the failure shape uniform.
        /*
         * Through Economy::RemoveItem. Same rules, one implementation.
         *
         * RemoveItem erases an emptied stack as it goes, where this loop used to sweep them
         * afterwards. The outcome is identical - a zero-quantity stack is not a holding
         * either way - and doing it inside the primitive means every caller gets it rather
         * than every caller having to remember the sweep.
         *
         * The distinct reasons are preserved because callers and tests read them: a zero
         * quantity is a malformed offer, a missing or too-small stack is not.
         */
        for (const auto& offered : acOffer.Items)
        {
            const auto taken = Economy::RemoveItem(aFrom, offered.Id, offered.Quantity);

            if (taken == Economy::Result::Success)
                continue;

            if (taken == Economy::Result::InvalidAmount)
                return fail("zero_quantity");

            if (taken == Economy::Result::InvalidItem)
                return fail("insufficient_items");   // id 0 is not something anybody holds

            return fail("insufficient_items");
        }

        /*
         * OVERFLOW IS CHECKED ON THE WAY IN, not hoped away.
         *
         * The brief's section 17 lists integer overflow among the duplication exploits to
         * defend against, and until now neither add was guarded. Quantity is uint32_t and
         * Money is int64_t, so a large enough receiving side wraps: a stack of 4.29 billion
         * plus ten becomes nine, and the difference is not moved anywhere - it is destroyed.
         * The same arithmetic run the other way mints value out of nothing.
         *
         * WHY IT IS REACHABLE AT ALL, which is the part worth writing down. The offer itself
         * is bounded - a sender cannot offer more than they hold, checked above. But what
         * they HOLD arrives from SaveCharacterRequest, which is the client reporting its own
         * inventory, so a hostile client can claim to be carrying four billion of something.
         * Section 24 is explicit that every client is assumed malicious; that makes this a
         * live path rather than a theoretical one.
         *
         * Refusing is right rather than clamping. A clamp silently changes the trade both
         * players agreed to, and "you now have fewer than we said" is a support ticket
         * nobody can reconstruct. ApplyTrade validates on copies, so a refusal here leaves
         * both records exactly as they were.
         */
        /*
         * Through Economy::AddItem rather than by hand - the merge-or-create and the uint32
         * overflow guard now live in one place instead of being restated here.
         *
         * Semantics are unchanged: AddItem merges into the first matching stack or creates
         * one, exactly as this loop did, and refuses a wrap rather than clamping. The
         * duplicate-stack quirk (first match wins) is preserved deliberately - see the note
         * on Economy::FindStack.
         */
        for (const auto& offered : acOffer.Items)
        {
            if (Economy::AddItem(aTo, offered.Id, offered.Quantity) != Economy::Result::Success)
                return fail("quantity_overflow");
        }

        /*
         * MONEY THROUGH Economy::Transfer, and this DOES change one thing - deliberately,
         * and it is the reason this is worth a paragraph.
         *
         * The old code checked only for an int64 wrap. Transfer also refuses a result above
         * kMaxPlausibleMoney, the same ceiling the save path and the migration use. So a
         * trade that would push somebody past a billion eddies now fails where it used to
         * succeed.
         *
         * That is a fix rather than a regression. Without it, trade could produce a balance
         * that HandleSaveCharacterRequest then refuses on the next save - so the money would
         * appear, then silently revert, and the player would report losing it with nothing
         * in the log explaining why. One ceiling, enforced everywhere, is the only version
         * of this that does not produce that.
         *
         * A zero-money trade is common - most trades are items only - so it is skipped
         * rather than passed to Transfer, which correctly treats a zero amount as invalid.
         */
        if (acOffer.Money > 0)
        {
            const auto moved = Economy::Transfer(aFrom, aTo, acOffer.Money);

            if (moved == Economy::Result::InsufficientFunds)
                return fail("insufficient_funds");

            if (moved != Economy::Result::Success)
                return fail("money_overflow");
        }

        return true;
    }

    static CharacterRecord::ItemStack* FindStack(CharacterRecord& aCharacter, uint64_t aItemId)
    {
        for (auto& stack : aCharacter.Inventory)
        {
            if (stack.Id == aItemId)
                return &stack;
        }

        return nullptr;
    }

    /**
     * A number nobody else has.
     *
     * Retried rather than accepted, like vehicle plates. Bounded so a full number space
     * cannot hang the tick loop - and unlike a plate, a duplicate here is not a cosmetic
     * problem, so exhausting the attempts returns empty and the caller reports a failure
     * instead of issuing a number that already rings somebody else's phone.
     */
    std::string MakeUniquePhoneNumber() const
    {
        for (int attempt = 0; attempt < 64; ++attempt)
        {
            auto candidate = GeneratePhoneNumber();

            if (!IsPhoneNumberTaken(candidate))
                return candidate;
        }

        spdlog::error("Could not find a free phone number after 64 attempts - the number "
                      "space may be exhausted. Character left without one.");
        return {};
    }

    std::vector<PlayerRecord> m_records;
    std::filesystem::path m_path;
    // Every character on the account, live and retired, as const pointers for Inspect.
    // Retired ones are included deliberately: a restored character must not come back with
    // an unmigrated economy, which would be a second opening balance long after the line.
    static std::vector<const CharacterRecord*> GatherCharacters(const std::vector<PlayerRecord>& acRecords)
    {
        std::vector<const CharacterRecord*> all;

        for (const auto& record : acRecords)
        {
            for (const auto* pList : {&record.Characters, &record.RetiredCharacters})
            {
                for (const auto& character : *pList)
                    all.push_back(&character);
            }
        }

        return all;
    }

    // Serialises Flush. Uncontended on the normal path; see Flush.
    mutable std::mutex m_writeMutex;
    bool m_dirty{false};

    // One directory of record files, plus the exact bytes last read from or written to
    // each. See RecordFiles - that memory is what makes a foreign write DETECTABLE rather
    // than something we silently flatten.
    RecordFiles::Shard m_shard;
};
