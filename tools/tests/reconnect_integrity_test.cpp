// WHAT A PLAYER COMES BACK TO. The case where the character IS found and something on it
// is not.
//
// persistence_safety_test proves the RECORD survives - restart, rollback, an unreadable
// file, the one-way split, two instances writing different players. It proves it with money
// and a position, which is enough to prove the file is safe and is not enough to prove the
// CHARACTER is. A record that reloads with its money intact and its perks gone reads as a
// completely successful save at every layer that logs anything.
//
// So this checks the round trip FIELD BY FIELD, across a full store teardown, and then the
// two ways the trip can lose something quietly:
//
//   - a save that reports money and no items. The possession gate admits it on the money
//     and the body then rebuilt the inventory from an empty list, so the items went. That
//     is the hard rule ("what a player picks up must never vanish") broken by a read that
//     half worked, and it is now refused by CharacterRecord::WouldWipeStoredInventory.
//   - a flush that cannot complete. The previous good state has to still be there, whole
//     and parseable, and the store has to still be dirty so the next tick retries - a
//     failed write that clears the dirty flag is data loss that looks like a save.
//
// Every assertion is read back through a FRESH PlayerStore, never by asking the store that
// just wrote. A store reporting its own memory is exactly the failure these exist to catch.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "PlayerStore.h"
#include "RecordFiles.h"

static int g_checks = 0;
static int g_failed = 0;

static void Expect(bool aCondition, const char* acpWhat)
{
    ++g_checks;
    if (aCondition) { std::printf("ok    %s\n", acpWhat); }
    else { ++g_failed; std::printf("FAIL  %s\n", acpWhat); }
}

namespace
{
// Three distinct ids, so a test that passes by holding ONE stack cannot pass by accident.
constexpr uint64_t kPistol  = 0x1111AAAABBBBCCCDull;
constexpr uint64_t kVest    = 0x2222AAAABBBBCCCDull;
constexpr uint64_t kGrenade = 0x3333AAAABBBBCCCDull;

constexpr uint64_t kWornJacket = 0x9001ull;
constexpr uint64_t kWornBoots  = 0x9002ull;

constexpr const char* kDiscord = "707070707070707070";

std::filesystem::path ShardOf(const std::filesystem::path& acPath)
{
    return acPath.parent_path() / (acPath.stem().string() + ".d");
}

void WipeAll(const std::filesystem::path& acPath)
{
    std::error_code ec;
    std::filesystem::remove_all(ShardOf(acPath), ec);
    std::filesystem::remove(acPath, ec);
    std::filesystem::remove(acPath.string() + ".pre-split", ec);
}

// Everything a session puts on a character, so that a field quietly dropped from the
// serialisation macro shows up here rather than in somebody's evening.
CharacterRecord FullyLoadedCharacter()
{
    CharacterRecord c;

    c.Slot = 0;
    c.Name = "Vik";
    c.NameChosen = true;
    c.Appearance = std::string(2048, 'A');   // plausible size; contents are opaque here
    c.IsMale = true;
    c.Level = 27;
    c.AttributePoints = 4;
    c.PerkPoints = 9;
    c.Initialised = true;
    c.SpawnedBefore = true;
    c.Lifepath = "nomad";
    c.StarterKitGranted = true;

    c.Money = 48219;

    c.Inventory.push_back({kPistol, 1});
    c.Inventory.push_back({kVest, 2});
    c.Inventory.push_back({kGrenade, 17});

    c.Proficiencies.push_back({1u, 12});    // a skill
    c.Proficiencies.push_back({8u, 27});    // level
    c.Proficiencies.push_back({9u, 31});    // street cred

    c.Attributes.push_back({1u, 14});
    c.Attributes.push_back({2u, 11});
    c.Attributes.push_back({3u, 6});
    c.Attributes.push_back({4u, 3});
    c.Attributes.push_back({5u, 20});

    c.Perks.push_back({44u, 2});
    c.Perks.push_back({91u, 1});

    c.Worn.push_back(kWornJacket);
    c.Worn.push_back(kWornBoots);

    return c;
}

const CharacterRecord* ActiveCharacter(const PlayerStore& acStore)
{
    return acStore.FindCharacter(kDiscord);
}

size_t CountRecordFiles(const std::filesystem::path& acPath)
{
    std::error_code ec;
    size_t n = 0;

    if (!std::filesystem::is_directory(ShardOf(acPath), ec))
        return 0;

    for (const auto& e : std::filesystem::directory_iterator(ShardOf(acPath), ec))
    {
        if (e.is_regular_file(ec) && e.path().extension() == ".json")
            ++n;
    }

    return n;
}

bool HasPerk(const CharacterRecord& acCharacter, uint32_t aType, int32_t aLevel)
{
    for (const auto& perk : acCharacter.Perks)
    {
        if (perk.Type == aType)
            return perk.Level == aLevel;
    }

    return false;
}

bool HasProficiency(const CharacterRecord& acCharacter, uint32_t aType, int32_t aLevel)
{
    for (const auto& prof : acCharacter.Proficiencies)
    {
        if (prof.Type == aType)
            return prof.Level == aLevel;
    }

    return false;
}

bool HasAttribute(const CharacterRecord& acCharacter, uint32_t aType, int32_t aValue)
{
    for (const auto& attr : acCharacter.Attributes)
    {
        if (attr.Type == aType)
            return attr.Value == aValue;
    }

    return false;
}

bool Wears(const CharacterRecord& acCharacter, uint64_t aId)
{
    return std::find(acCharacter.Worn.begin(), acCharacter.Worn.end(), aId) !=
           acCharacter.Worn.end();
}

// The record file this account's data lives in, found rather than spelled out, so the
// naming rule in RecordFiles::SafeName stays its own business.
std::filesystem::path RecordFileFor(const std::filesystem::path& acPath, const std::string& acId)
{
    std::error_code ec;

    for (const auto& e : std::filesystem::directory_iterator(ShardOf(acPath), ec))
    {
        if (!e.is_regular_file(ec) || e.path().extension() != ".json")
            continue;

        std::ifstream file(e.path(), std::ios::binary);
        std::ostringstream buffer;
        buffer << file.rdbuf();

        if (buffer.str().find(acId) != std::string::npos)
            return e.path();
    }

    return {};
}
}

int main()
{
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec) / "nco-reconnect-integrity";
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    const auto path = dir / "players.json";

    std::printf("\n-- 1. disconnect, then reconnect: every field ---------------------\n\n");

    std::string characterId;
    std::string phoneNumber;

    {
        WipeAll(path);

        {
            PlayerStore session;
            session.Load(path);

            session.SaveCharacter(kDiscord, "vik", FullyLoadedCharacter());

            // Contacts and quest grants do NOT arrive through SaveCharacter - it carries
            // them across precisely because a client-built save sends them empty - so they
            // are set the way the server sets them, through their own mutators.
            session.AddContact(kDiscord, "555-0100", "Jackie");
            session.AllowQuest(kDiscord, "q104");
            session.Block(kDiscord, "555-0666");

            // What the disconnect path writes: where they were standing when they left.
            session.Remember(kDiscord, "vik", glm::vec3(-1234.5f, 678.25f, 31.5f), 2.25f);
            session.Flush();

            const auto* pLive = ActiveCharacter(session);
            Expect(pLive != nullptr, "the character exists before the server goes down");

            if (pLive)
            {
                characterId = pLive->CharacterId;
                phoneNumber = pLive->PhoneNumber;
            }
        }   // destroyed, exactly as GameServer going down after the disconnect save

        // A FRESH store. Nothing below asks the writer what it remembers.
        PlayerStore reconnect;
        reconnect.Load(path);

        const auto* pRecord = reconnect.Find(kDiscord);
        const auto* pBack = ActiveCharacter(reconnect);

        Expect(pBack != nullptr, "the character is found again after a full teardown");

        if (pBack == nullptr)
        {
            std::printf("\n(cannot check fields - the character did not come back at all)\n");
        }
        else
        {
            Expect(pBack->CharacterId == characterId && !characterId.empty(),
                   "the character id is the SAME id, not a freshly generated one");

            Expect(pBack->PhoneNumber == phoneNumber && !phoneNumber.empty(),
                   "and the phone number survived, so messages still reach them");

            Expect(pBack->Money == 48219, "money came back to the eddie");

            Expect(pBack->Inventory.size() == 3,
                   "all three stacks came back - not one, which is what a first-match read "
                   "of a collapsed inventory would give");

            Expect(PlayerStore::HeldQuantity(*pBack, kPistol) == 1 &&
                       PlayerStore::HeldQuantity(*pBack, kVest) == 2 &&
                       PlayerStore::HeldQuantity(*pBack, kGrenade) == 17,
                   "and every quantity with them");

            Expect(HasProficiency(*pBack, 1u, 12) && HasProficiency(*pBack, 8u, 27) &&
                       HasProficiency(*pBack, 9u, 31),
                   "skills, level and street cred all survived");

            Expect(pBack->Attributes.size() == 5 && HasAttribute(*pBack, 1u, 14) &&
                       HasAttribute(*pBack, 5u, 20),
                   "all five attributes survived at their values");

            Expect(pBack->Perks.size() == 2 && HasPerk(*pBack, 44u, 2) && HasPerk(*pBack, 91u, 1),
                   "perks survived - the build is not bought back from scratch");

            Expect(pBack->Worn.size() == 2 && Wears(*pBack, kWornJacket) && Wears(*pBack, kWornBoots),
                   "WORN EQUIPMENT survived, which is the field an audit once claimed was "
                   "not persisted at all");

            Expect(pBack->Level == 27 && pBack->AttributePoints == 4 && pBack->PerkPoints == 9,
                   "level and unspent points survived");

            Expect(pBack->Name == "Vik" && pBack->NameChosen,
                   "the name survived, and so did the fact that it was chosen");

            Expect(pBack->Appearance.size() == 2048 && pBack->IsMale,
                   "the appearance blob and the body type came back whole");

            Expect(pBack->SpawnedBefore && pBack->Initialised && pBack->StarterKitGranted,
                   "the fire-once flags survived - a reconnect is not a second starter kit");

            Expect(pBack->Lifepath == "nomad", "and the lifepath");

            Expect(pBack->Contacts.size() == 1 && pBack->Contacts[0].Number == "555-0100" &&
                       pBack->Contacts[0].Name == "Jackie",
                   "the contact list survived");

            Expect(pBack->Blocked.size() == 1 && pBack->Blocked[0] == "555-0666",
                   "and the block list, which is a safety setting and not a convenience");

            Expect(pBack->AllowedQuests.size() == 1 && pBack->AllowedQuests[0] == "q104",
                   "and an admin's quest grant");
        }

        Expect(pRecord && pRecord->X == -1234.5f && pRecord->Y == 678.25f &&
                   pRecord->Z == 31.5f && pRecord->Yaw == 2.25f,
               "they come back standing where they disconnected, facing the same way");

        Expect(pRecord && pRecord->LastSeen > 0, "and the server knows when that was");
    }

    std::printf("\n-- 2. reconnect twice: nothing drifts ---------------------------\n\n");

    {
        // The first reconnect read the shard and wrote nothing. A second one must agree with
        // it exactly - a load that repairs something on every pass (an id regenerated, a
        // stack re-collapsed) would show up here as a moving value.
        PlayerStore again;
        again.Load(path);

        const auto* pBack = ActiveCharacter(again);

        Expect(pBack && pBack->CharacterId == characterId,
               "a second reconnect reads the same id, so an id written down still works");

        Expect(pBack && pBack->Money == 48219 && pBack->Inventory.size() == 3 &&
                   pBack->Worn.size() == 2,
               "and the same possessions - the load path repaired nothing, because there was "
               "nothing to repair");

        Expect(CountRecordFiles(path) == 1,
               "and did not leave a second file behind for the same account");
    }

    std::printf("\n-- 3. a save that reports money and NO items --------------------\n\n");

    {
        /*
         * The partial capture, tested on the guard the save handler calls.
         *
         * HandleSaveCharacterRequest cannot be linked here - it needs a world, a connection
         * and the whole server - so the decision it makes was moved onto the record as a
         * static guard, exactly as the body-type refusal was (character_body_test.cpp). This
         * is the real function the handler calls, not a model of it.
         */
        PlayerStore reader;
        reader.Load(path);

        const auto* pStored = ActiveCharacter(reader);
        Expect(pStored && !pStored->Inventory.empty(), "the stored character owns things");

        Expect(CharacterRecord::WouldWipeStoredInventory(pStored, 0, 20000),
               "a save reporting 20,000 eddies and ZERO stacks is REFUSED - that is the shape "
               "that emptied pockets, and it passed the gate on the money");

        Expect(!CharacterRecord::WouldWipeStoredInventory(pStored, 3, 20000),
               "a save that actually reports stacks is allowed to replace them");

        Expect(!CharacterRecord::WouldWipeStoredInventory(pStored, 0, 0),
               "a save reporting nothing at all does not reach the guard's case - the gate "
               "above it already keeps everything");

        Expect(!CharacterRecord::WouldWipeStoredInventory(nullptr, 0, 20000),
               "a character being created has nothing to protect and is never refused");

        CharacterRecord empty;
        Expect(!CharacterRecord::WouldWipeStoredInventory(&empty, 0, 20000),
               "and neither is one the server has no items for - a legitimately empty record "
               "must still be writable");

        // The money half has no equivalent exposure, and this is the assertion that says so:
        // a save that reports items and a balance of zero is a real capture of somebody who
        // is broke, and it is not this guard's business.
        Expect(!CharacterRecord::WouldWipeStoredInventory(pStored, 3, 0),
               "items with a zero balance is a broke player, not a failed read");
    }

    std::printf("\n-- 4. a flush that cannot complete ------------------------------\n\n");

    {
        PlayerStore store;
        store.Load(path);

        const auto victim = RecordFileFor(path, kDiscord);
        Expect(!victim.empty(), "found the record file this account lives in");

        // The exact bytes of the last good save, for the comparison below.
        std::string before;
        {
            std::ifstream f(victim, std::ios::binary);
            std::ostringstream b;
            b << f.rdbuf();
            before = b.str();
        }

        Expect(!before.empty() && nlohmann::json::parse(before, nullptr, false).is_object(),
               "which currently holds one complete, parseable record");

        // Change something, then make the target impossible to replace.
        //
        // An open handle without delete sharing is what does it on Windows, where this suite
        // runs; the directory's write bit is what does it on POSIX. Both are applied so the
        // injection does not depend on which one the platform honours, and the outcome is
        // ASSERTED rather than assumed - if neither bites, the checks below say so instead of
        // quietly passing.
        store.Remember(kDiscord, "vik", glm::vec3(777.f, 888.f, 999.f), 0.5f);

        FILE* pHold = nullptr;
#ifdef _WIN32
        _wfopen_s(&pHold, victim.wstring().c_str(), L"rb");
#else
        pHold = std::fopen(victim.string().c_str(), "rb");
#endif
        std::filesystem::permissions(ShardOf(path),
                                     std::filesystem::perms::owner_write |
                                         std::filesystem::perms::group_write |
                                         std::filesystem::perms::others_write,
                                     std::filesystem::perm_options::remove, ec);

        store.Flush();

        std::filesystem::permissions(ShardOf(path),
                                     std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::add, ec);

        if (pHold)
            std::fclose(pHold);

        std::string after;
        {
            std::ifstream f(victim, std::ios::binary);
            std::ostringstream b;
            b << f.rdbuf();
            after = b.str();
        }

        if (after == before)
        {
            Expect(after == before,
                   "the write was refused and the PREVIOUS good record is byte-identical - "
                   "not truncated, not half-written, not empty");

            Expect(store.IsDirty(),
                   "and the store is STILL DIRTY, so the next tick retries rather than "
                   "believing a failed write was a save");

            // Nothing is lost, only delayed: with the obstruction gone the same store writes
            // it. This is the half that makes the refusal acceptable instead of merely safe.
            store.Flush();

            Expect(!store.IsDirty(), "once the target is writable again the retry lands");

            PlayerStore afterRetry;
            afterRetry.Load(path);

            const auto* pRecord = afterRetry.Find(kDiscord);
            Expect(pRecord && pRecord->X == 777.f && pRecord->Z == 999.f,
                   "and a fresh store reads the change that was held back");

            const auto* pBack = ActiveCharacter(afterRetry);
            Expect(pBack && pBack->Money == 48219 && pBack->Inventory.size() == 3 &&
                       pBack->Worn.size() == 2 && pBack->Perks.size() == 2,
                   "with the character still whole on the other side of it");
        }
        else
        {
            // The platform allowed the replace. Say so rather than reporting a guarantee
            // nobody observed - and still check the one thing that must hold either way.
            std::printf("note  this platform allowed the replace, so the REFUSAL branch was "
                        "not exercised here\n");

            Expect(nlohmann::json::parse(after, nullptr, false).is_object(),
                   "the record file is still one complete, parseable record");

            Expect(!store.IsDirty(),
                   "and the write that was allowed actually cleared the dirty flag");
        }
    }

    std::printf("\n-- 5. the record is never recreated from an empty memory --------\n\n");

    {
        // A second instance that has never read this player must not write them at all, and
        // the first instance's held-back change must not be lost to it. This is the shape a
        // restore or a second shard-aware tool arrives in, and it is the one case where
        // "found but empty" would look identical to "deleted".
        RecordFiles::Shard stranger;
        stranger.Dir = ShardOf(path);   // points at the shard, and has read nothing from it

        const std::string payload = nlohmann::json(PlayerRecord{}).dump(2);

        const auto result = RecordFiles::Write(stranger, kDiscord, payload);

        Expect(result == RecordFiles::Result::Conflict,
               "a writer that never read this record is REFUSED, so an empty record cannot "
               "overwrite a full one");

        PlayerStore check;
        check.Load(path);

        const auto* pBack = ActiveCharacter(check);
        Expect(pBack && pBack->Money == 48219 && pBack->Inventory.size() == 3,
               "and the character is exactly as it was");
    }

    std::printf("\n-- 6. the handler actually calls the guard -----------------------\n\n");

    {
        /*
         * A guard nothing calls is a guard that passes its own tests forever.
         *
         * Section 3 proves WouldWipeStoredInventory decides correctly. It cannot prove
         * HandleSaveCharacterRequest asks it, because that handler needs a world, a
         * connection and the whole server to link - so the wiring is checked in the SOURCE,
         * the same way reentry_spawn_test guards the sentences a regression has to delete.
         * This is a guard against a tidy-up, not a proof that the handler runs.
         *
         * Both halves are checked. The call alone would still pass if somebody rebuilt the
         * inventory unconditionally underneath it, so the rebuild being inside the else is
         * checked too - that is where the wipe actually happened.
         */
        const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();

        std::string source;
        {
            std::ifstream file(root / "code/server/native/Systems/ChatSystem.cpp", std::ios::binary);
            std::ostringstream buffer;
            buffer << file.rdbuf();
            source = buffer.str();
        }

        // CRLF out. Git hands this file back with Windows line endings on a Windows
        // checkout and Unix ones in the container, and a guard that matched only one of
        // those would report the wiring missing on the other - which reads as the fix
        // having been removed.
        source.erase(std::remove(source.begin(), source.end(), '\r'), source.end());

        Expect(!source.empty(),
               "ChatSystem.cpp is where it was - a moved file means this guard stopped "
               "guarding anything");

        // The ASSIGNMENT, not the name. The name also appears in the comment above the call
        // ("See CharacterRecord::WouldWipeStoredInventory for why..."), so searching for it
        // alone would keep passing after somebody deleted the call and left the comment -
        // which is exactly the shape a tidy-up takes.
        const auto call = source.find("keepStoredItems = CharacterRecord::WouldWipeStoredInventory");

        Expect(call != std::string::npos,
               "HandleSaveCharacterRequest still ASKS the guard before touching possessions");

        const auto clear = source.find("character.Inventory.clear()");

        Expect(clear != std::string::npos && call < clear,
               "and asks it BEFORE the clear, not after - the order is the whole fix");

        // The refusal branch keeps the stored items by doing nothing, so what proves it is
        // still wired is the clear sitting under an else.
        const auto guarded = source.find("else\n        {\n            character.Inventory.clear()");

        Expect(guarded != std::string::npos,
               "and the clear is inside the else, so a refusal leaves the record alone");
    }

    std::filesystem::remove_all(dir, ec);

    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
