// AN ACCOUNT THAT HAS CHARACTERS IS NEVER PLAYED OUT OF AN EMPTY SLOT.
//
// This is the "make a new character every single session" bug, and it is one durable state
// rather than a race: PlayerRecord::ActiveSlot pointing at a slot with nobody in it, on an
// account whose real character is sitting safely in another slot.
//
// SelectSlot accepts an empty slot on purpose - that is the whole mechanism for ADDING a
// character instead of replacing one. The gap is that the arming is session-shaped and the
// storage is not: ActiveSlot is persisted and nothing ever un-pointed it, so every way a
// creation fails to finish left the pointer aimed at nobody permanently. The selector arming
// "create in empty slot 2" and the player quitting does it (test.116, 2026-12-08: a stray
// click as the selector opened armed it with nobody asking, and the next connect came back
// "active slot 1 (EMPTY)"). So does "/character new" followed by never visiting a ripperdoc.
// So does retiring the character in the active slot.
//
// What it cost on EVERY session after that, with the character still on disk the whole time:
//
//   FindCharacter reads the ACTIVE slot, so it answered null
//     -> Level::HandleSpawnCharacterRequest read bornThisSession, relocated them to arrivals
//     -> HandleSaveCharacterRequest also read null, started from CharacterRecord{} rather than
//        the stored one, and wrote it to ActiveSlotFor() - MINTING A NEW CHARACTER into the
//        hole from whatever body was standing there.
//
// The pajeet fix made the login roster carry every slot, so the selector DRAWS the real
// characters again. It did not touch any of the three steps above. The guarantee this file
// holds is the one a regression has to break: after a session that left the pointer in a
// hole, the next load finds the character that was already there.
//
// Everything is asserted by re-reading through a FRESH store, never by asking the store that
// just wrote - a store reporting its own memory is exactly the failure mode being tested.

#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <string>

// PlayerStore.h opens files without including <fstream> itself, so every test that compiles
// it has to supply one - same as characterslots_test and playerstore_migration_test.
#include <fstream>
#include <sstream>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "PlayerStore.h"

static int g_checks = 0;
static int g_failed = 0;

static void Expect(bool aCondition, const char* acpWhat)
{
    ++g_checks;

    if (aCondition)
    {
        std::printf("ok    %s\n", acpWhat);
    }
    else
    {
        ++g_failed;
        std::printf("FAIL  %s\n", acpWhat);
    }
}

namespace
{

// Staff, because an empty slot past the first is only reachable by an account entitled to
// more than one. A public account cannot get into this state through SelectSlot at all - it
// gets into it by having its single character retired.
constexpr EPermissionLevel kStaff = EPermissionLevel::kAdmin;

const std::string kAccount = "232998000000000001";

std::filesystem::path ShardOf(const std::filesystem::path& acPath)
{
    return acPath.parent_path() / (acPath.stem().string() + ".d");
}

void Wipe(const std::filesystem::path& acPath)
{
    std::error_code ec;
    std::filesystem::remove_all(ShardOf(acPath), ec);
    std::filesystem::remove(acPath, ec);
    std::filesystem::remove(acPath.string() + ".pre-split", ec);
}

CharacterRecord MakeCharacter(int aSlot, const char* acpName)
{
    CharacterRecord character;
    character.Slot = aSlot;
    character.Name = acpName;

    // A plausible blob. The store does not validate it - that is the request handler's job -
    // but an empty one would make "did this character survive" ambiguous.
    character.Appearance = "AAAA";
    character.SpawnedBefore = true;

    return character;
}

// What one session leaves behind. A character is made and played, then the pointer is armed
// at an empty slot and the session ends without a character ever being created there.
void SeedDanglingPointer(const std::filesystem::path& acPath, int aCharacterSlot, int aArmedSlot)
{
    Wipe(acPath);

    PlayerStore store;
    store.Load(acPath);
    store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(aCharacterSlot, "Pajeet"));

    const auto refusal = store.SelectSlot(kAccount, aArmedSlot, kStaff);
    Expect(refusal.empty(), "an empty slot is still a valid destination - arming it is not refused");
}

} // namespace

int main()
{
    // Quiet unless something is actually wrong. The repair logs a warning by design and the
    // test deliberately triggers it several times.
    spdlog::set_level(spdlog::level::err);

    const auto path = std::filesystem::temp_directory_path() / "nco-active-slot-heal" / "players.json";
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    // ------------------------------------------------------------------ the bug itself

    SeedDanglingPointer(path, 0, 1);

    {
        // The session that ended. Exactly the shape found on disk after test.116.
        PlayerStore ended;
        ended.Load(path);
        Expect(ended.FindCharacter(kAccount, 0) != nullptr,
               "the character the player made is on disk, in the slot they made it in");
    }

    {
        // THE GUARANTEE. A fresh server reading that record must come back pointed at the
        // character the account actually has.
        PlayerStore next;
        next.Load(path);

        Expect(next.ActiveSlotFor(kAccount) == 0,
               "load repoints an account away from an empty active slot");

        const auto* pActive = next.FindCharacter(kAccount);
        Expect(pActive != nullptr,
               "the active character is found again - this is the one that was null every session");
        Expect(pActive && pActive->Name == "Pajeet",
               "and it is the character they made, not a fresh one");

        // The three consequences, stated as the server states them. FindCharacter answering
        // null is what made Level read bornThisSession and what made the appearance save
        // start from a blank record.
        Expect(next.FindCharacterMutable(kAccount) != nullptr,
               "money, inventory and contacts can reach it again - they all key on the active slot");
    }

    {
        // Repaired ON DISK, not only in the instance that noticed. A repair held in memory
        // would be undone by the next restart and the account would go back to minting a
        // character a session.
        PlayerStore reread;
        reread.Load(path);

        Expect(reread.ActiveSlotFor(kAccount) == 0, "the repair was written through, not just held");

        const auto* pRecord = reread.Find(kAccount);
        Expect(pRecord && pRecord->Characters.size() == 1,
               "and it repaired the pointer rather than creating anything");
        Expect(pRecord && pRecord->RetiredCharacters.empty(),
               "nothing was retired to achieve it");
    }

    // ------------------------------------------------- the same repair without a restart
    //
    // A player who arms an empty slot, disconnects and reconnects while the server stays up
    // never passes through Load. Admission repairs that one, which is why the rule has a
    // by-id entry point as well.

    SeedDanglingPointer(path, 0, 2);

    {
        PlayerStore live;
        live.Load(path);

        // Arm it again inside this instance, the way a selector click does.
        Expect(live.SelectSlot(kAccount, 3, kStaff).empty(), "armed slot 3 within the session");
        Expect(live.ActiveSlotFor(kAccount) == 3, "and the account is pointed there, as creation needs");

        Expect(live.HealActiveSlot(kAccount), "admission repairs a pointer armed in this same session");
        Expect(live.ActiveSlotFor(kAccount) == 0, "back on the character they have");
        Expect(live.FindCharacter(kAccount) != nullptr, "and it resolves");
    }

    {
        PlayerStore after;
        after.Load(path);
        Expect(after.ActiveSlotFor(kAccount) == 0, "the admission repair reached the disk too");
    }

    // -------------------------------------------------------- what must NOT be repaired

    {
        // A BRAND-NEW ACCOUNT IS NOT BROKEN. It has no characters and slot 0 is exactly
        // where its first one belongs; there is no occupied slot to point at. Repairing here
        // would be inventing a destination.
        Wipe(path);

        PlayerStore fresh;
        fresh.Load(path);
        Expect(fresh.ActiveSlotFor(kAccount) == 0, "an account with no record is on slot 0");
        Expect(!fresh.HealActiveSlot(kAccount), "and there is nothing to repair");
    }

    {
        // CREATION STILL WORKS. The whole point of an empty active slot is that the next
        // appearance save creates a character there - so arming it, and then creating,
        // must be untouched by any of this.
        Wipe(path);

        PlayerStore store;
        store.Load(path);
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(0, "Pajeet"));
        Expect(store.SelectSlot(kAccount, 1, kStaff).empty(), "armed the free slot");
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(1, "Vik"));

        PlayerStore reread;
        reread.Load(path);

        Expect(reread.ActiveSlotFor(kAccount) == 1, "a slot that was FILLED is left pointed at");
        Expect(reread.FindCharacter(kAccount, 0) != nullptr, "the first character is still there");
        Expect(reread.FindCharacter(kAccount, 1) != nullptr, "and the new one was added, not swapped in");

        const auto* pActive = reread.FindCharacter(kAccount);
        Expect(pActive && pActive->Name == "Vik", "the account plays the character it just made");
    }

    {
        // A NON-CONTIGUOUS ROSTER IS NORMAL, and the lowest OCCUPIED slot is the answer -
        // not slot 0, which may be a hole. Retiring slot 0 of {0,2} leaves slot 2 occupied
        // and the pointer on 0.
        Wipe(path);

        PlayerStore store;
        store.Load(path);
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(0, "Pajeet"));
        Expect(store.SelectSlot(kAccount, 2, kStaff).empty(), "armed slot 2");
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(2, "Vik"));

        // Retire what is in slot 0 while pointed at 2, then point back at the hole - the
        // shape a delete plus a stray selector click leaves.
        Expect(store.RetireCharacter(kAccount, 0), "retired the character in slot 0");
        Expect(store.SelectSlot(kAccount, 0, kStaff).empty(), "pointed back at the now-empty slot 0");

        PlayerStore reread;
        reread.Load(path);

        Expect(reread.ActiveSlotFor(kAccount) == 2,
               "repointed at the lowest OCCUPIED slot, not slot 0");

        const auto* pActive = reread.FindCharacter(kAccount);
        Expect(pActive && pActive->Name == "Vik", "which is the character that is actually there");

        const auto* pRecord = reread.Find(kAccount);
        Expect(pRecord && pRecord->RetiredCharacters.size() == 1,
               "and the retired one is still kept, not resurrected into the pointer");
    }

    {
        // STORAGE ORDER IS NOT SLOT ORDER, so "lowest occupied" cannot be read off the front
        // of the vector. Characters is in INSERTION order - a retire-and-recreate, or simply
        // making the staff slots out of order, leaves the highest slot sitting first - and the
        // repair has to walk for the minimum rather than trust position 0.
        //
        // The three cases above would all have passed a front()-based implementation, because
        // in each of them the lowest slot happened to be first. This one does not: slot 2 is
        // stored before slot 1, so a front() answer would repoint at 2 and the player would
        // come back as the wrong character - and the warning line would NAME the wrong
        // character, which is worse, because that line is the only account anybody reads.
        Wipe(path);

        PlayerStore store;
        store.Load(path);

        // The record has to exist before a slot past the first can be armed: SelectSlot
        // answers "no_account" for any non-zero slot on an account it has never stored, so
        // slot 0 is where every account necessarily begins. Found by this test failing on
        // its first run against a sequence that skipped it.
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(0, "Temp"));

        Expect(store.SelectSlot(kAccount, 2, kStaff).empty(), "armed slot 2 before slot 1");
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(2, "Vik"));

        Expect(store.SelectSlot(kAccount, 1, kStaff).empty(), "then armed slot 1");
        store.SaveCharacter(kAccount, "zeldfep", MakeCharacter(1, "Pajeet"));

        // Retiring the first-stored character is what leaves the vector out of slot order.
        Expect(store.RetireCharacter(kAccount, 0), "retired the character in slot 0");

        {
            const auto* pRecord = store.Find(kAccount);
            Expect(pRecord && pRecord->Characters.size() == 2 &&
                       pRecord->Characters.front().Slot == 2,
                   "slot 2 is now stored FIRST - storage order is insertion order, not slot order");
        }

        // Point at the one slot nobody is in.
        Expect(store.SelectSlot(kAccount, 0, kStaff).empty(), "pointed at the now-empty slot 0");

        PlayerStore reread;
        reread.Load(path);

        Expect(reread.ActiveSlotFor(kAccount) == 1,
               "repointed at the lowest occupied slot (1), NOT the first one stored (2)");

        const auto* pActive = reread.FindCharacter(kAccount);
        Expect(pActive && pActive->Name == "Pajeet",
               "so the player comes back as the right character, not whichever was stored first");
    }

    Wipe(path);

    std::printf("\n%d check(s), %d failure(s)\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
