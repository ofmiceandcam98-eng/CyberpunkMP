// Server authority. ONE of these invariants is now guarded; the other still is not.
//
// READ THIS BANNER BEFORE READING A GREEN RUN. Every other test in tools/tests asserts that
// a guard WORKS. The TWO SECTIONS HERE MEAN OPPOSITE THINGS.
//
// SECTION 1 (duplicate stacks) is now a NORMAL test. The hole it was written to witness has
// been CLOSED - Economy::NormaliseInventory collapses duplicates at both boundaries where a
// record enters the server (PlayerStore::Load and the character save handler), so one stack
// per id is guaranteed and the ledger reports the true holding. Those checks assert the FIX;
// if they go red, a real regression has reopened an exploitable duplication path.
//
// The comment that fix replaced claimed the under-report was "the safe direction - nobody can
// spend what the server cannot see". That sentence was wrong and it is why nobody looked:
// nobody can spend what the server cannot see, but they can spend what it CAN see over and
// over, because erase-on-empty reveals the next stack.
//
// SECTION 2 (whole-file flush) is still a DEFECT WITNESS. It does the opposite: it
// assert the behaviour the server has TODAY, which in both cases violates an invariant the
// code's own comments claim to hold. A green run here means "the hole is still open", not
// "the hole is closed".
//
// That inversion is deliberate and it is the only honest way to express these two findings
// as passing checks. Each witness says, in its own failure string, what it will mean when it
// flips - so whoever lands the fix sees this file go red and knows to invert the assertion
// rather than to go hunting for a regression.
//
// WHY THESE TWO AND NOT OTHERS. The economy's real guards - half-trade atomicity, self
// trade, ghost characters, over-balance offers, uint32 stack wrap, the money ceiling - are
// already covered by trade_test, trade_real_test and trade_abuse_test, and they all hold.
// These are what is left after reading those three: the places where the ledger the server
// keeps and the assets that actually move are allowed to disagree.
//
//   1. DUPLICATE STACKS. Economy::FindStack and Held both take the FIRST match, and
//      HandleSaveCharacterRequest stores a client's declared inventory verbatim with no
//      merge and no duplicate-id check. So a holding can be larger than the server can see,
//      and RemoveItem's erase-on-empty REVEALS the next hidden stack. The note on
//      Economy::FindStack calls the under-reporting "the safe direction - nobody can spend
//      what the server cannot see". Section 1 shows that is not so: what the server cannot
//      see can be spent, one stack at a time, while the server's own account of the holding
//      never moves.
//
//   2. ONE PROCESS, ONE FILE. PlayerStore::Flush serialises EVERY record and replaces the
//      whole file. Two instances over one players.json therefore clobber each other
//      wholesale: the second writer's in-memory snapshot, taken before the first writer's
//      trade, becomes the file. The items are on the recipient in instance A's memory AND
//      on the sender on disk. That is a duplication across instances, and replicable
//      instances with load balancing is a HARD project constraint - so this is not a
//      hypothetical shape of a future deployment, it is the one the project is required to
//      reach.
//
// Compiles against the REAL PlayerStore and the REAL Economy primitives. A miniature model
// of either would prove nothing about the server.

#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "PlayerStore.h"

static int failures = 0;

static void Expect(bool aCondition, const char* acpWhat)
{
    std::printf("%s  %s\n", aCondition ? "ok  " : "FAIL", acpWhat);
    if (!aCondition)
        ++failures;
}

static constexpr uint64_t kPistol = 0x1111;

// One account, one character, with the inventory spelled out stack by stack - including
// repeats of the same id, which is the whole point of this file and which no other seed
// helper in tools/tests can express.
static void Seed(const std::filesystem::path& acPath,
                 const std::vector<CharacterRecord::ItemStack>& acStacksForA,
                 int64_t aMoneyA, int64_t aMoneyB)
{
    // The shard is cleared FIRST. Once players.d/ exists it is authoritative and a freshly
    // written players.json is ignored entirely - which is exactly the operational trap the
    // store now warns about, and it silently made the second section seed itself with the
    // FIRST section's leftovers until that was found.
    {
        std::error_code seedEc;
        std::filesystem::remove_all(acPath.parent_path() / (acPath.stem().string() + ".d"), seedEc);
        std::filesystem::remove(acPath.string() + ".pre-split", seedEc);
    }

    nlohmann::json doc = nlohmann::json::array();

    const auto make = [](const char* acpDiscord, const char* acpCharacterId, int64_t aMoney,
                         const std::vector<CharacterRecord::ItemStack>& acStacks)
    {
        nlohmann::json character;
        character["CharacterId"] = acpCharacterId;
        character["Name"] = acpCharacterId;
        character["Money"] = aMoney;
        character["Inventory"] = nlohmann::json::array();

        for (const auto& stack : acStacks)
            character["Inventory"].push_back({{"Id", stack.Id}, {"Quantity", stack.Quantity}});

        nlohmann::json record;
        record["DiscordId"] = acpDiscord;
        record["Username"] = acpDiscord;
        record["Characters"] = nlohmann::json::array({character});
        return record;
    };

    doc.push_back(make("111", "CHAR-A", aMoneyA, acStacksForA));
    doc.push_back(make("222", "CHAR-B", aMoneyB, {}));

    std::ofstream file(acPath, std::ios::binary);
    file << doc.dump(2);
}

static const CharacterRecord* CharacterOf(const PlayerStore& acStore, const char* acpDiscord)
{
    const auto* pRecord = acStore.Find(acpDiscord);

    if (!pRecord || pRecord->Characters.empty())
        return nullptr;

    return &pRecord->Characters[0];
}

int main()
{
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec) / "nco-authority";
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    const auto path = dir / "players.json";

    std::printf("\n-- 1. the duplicate-stack ledger gap -------------------------------\n\n");

    /*
     * THE MECHANISM, in the primitives, before any trade is involved.
     *
     * CORRECTION to what this comment used to say. It claimed "a legitimate client never
     * produces this - the game merges". It does not. Inventory.reds:86-103 loops
     * `for item in items` and emits one AddInventoryItem per item OBJECT, keyed on
     * TDBID.ToNumber(tdbid). Two identical pistols are two separate gameItemData sharing one
     * TweakDBID, so they have ALWAYS arrived as two stacks of {pistol, 1}. Duplicate stacks
     * are the NORMAL shape for any non-stackable item held in multiples, not an attack shape.
     *
     * That is also why summing is the correct repair rather than a guess: ten stacks of one
     * mean ten real objects, so the true holding is ten.
     */
    {
        CharacterRecord record;
        for (int i = 0; i < 10; ++i)
            record.Inventory.push_back({kPistol, 1});

        Expect(record.Inventory.size() == 10, "a client can send ten stacks of one id");

        // UNNORMALISED, this is what the read primitives still do - and it is why the hole
        // existed. The primitives were NOT changed; the boundary was. Kept as a check so that
        // if somebody ever makes Held() sum on its own, the duplication of effort is visible.
        Expect(Economy::Held(record, kPistol) == 1,
               "before normalising, Held answers with the FIRST stack, never the sum");

        const auto collapsed = Economy::NormaliseInventory(record);

        Expect(collapsed == 9, "normalising collapses nine duplicate stacks");

        Expect(record.Inventory.size() == 1,
               "FIXED: exactly one stack per item id survives");

        Expect(Economy::Held(record, kPistol) == 10,
               "FIXED: Held now reports the TRUE holding of 10, so first-match and summing "
               "are the same answer");

        const auto taken = Economy::RemoveItem(record, kPistol, Economy::Held(record, kPistol));

        Expect(taken == Economy::Result::Success, "removing everything Held reports succeeds");

        Expect(Economy::Held(record, kPistol) == 0,
               "FIXED: and the holding is genuinely 0 afterwards - there is no next hidden "
               "stack for erase-on-empty to reveal");

        Expect(record.Inventory.empty(),
               "FIXED: no stacks are left, so the holding was exactly what the server saw");
    }

    /*
     * The overflow edge, because NormaliseInventory saturates rather than wrapping. A wrap
     * would SHRINK a holding, which is the one direction possessions must never move.
     */
    {
        CharacterRecord record;
        record.Inventory.push_back({kPistol, 0xFFFFFFFFu});
        record.Inventory.push_back({kPistol, 5});

        Expect(Economy::NormaliseInventory(record) == 1, "the overflowing pair still merges");

        Expect(Economy::Held(record, kPistol) == 0xFFFFFFFFu,
               "saturates at the ceiling instead of wrapping to 4 - a wrap would delete "
               "almost the entire holding");
    }

    /*
     * THE SAME THING THROUGH THE REAL ApplyTrade, which is what makes it an economy problem
     * rather than a container quirk.
     *
     * A offers one pistol, ten times over. Every single offer is validated against
     * HeldQuantity and passes honestly - A really does hold at least one each time. The
     * server's account of A's pistols reads 1 before the first trade and 1 before the last,
     * and ten pistols leave the character anyway.
     *
     * Nothing here is created out of nothing: the ten units were declared by the client at
     * save time. That is precisely the point. Inventory is client-declared (see the standing
     * note in HandleSaveCharacterRequest), the declaration is unbounded in stack COUNT as
     * well as in quantity, and the ledger a human or a tool would consult - Held,
     * HeldQuantity, /inventory - cannot see the difference.
     */
    {
        std::vector<CharacterRecord::ItemStack> tenOnes;
        for (int i = 0; i < 10; ++i)
            tenOnes.push_back({kPistol, 1});

        Seed(path, tenOnes, 0, 0);

        PlayerStore store;
        store.Load(path);

        const auto* pA = CharacterOf(store, "111");

        // PlayerStore::Load normalises, so the holding the server reports is now the real one.
        // This is the assertion that used to read "reports a holding of 1".
        Expect(pA && PlayerStore::HeldQuantity(*pA, kPistol) == 10,
               "FIXED: the store loads ten stacks and reports the true holding of 10");

        const uint32_t reportedAtStart = pA ? PlayerStore::HeldQuantity(*pA, kPistol) : 0;

        int moved = 0;
        bool everyOfferValidated = true;
        bool ledgerTracksReality = true;

        for (int i = 0; i < 10; ++i)
        {
            const auto* pBefore = CharacterOf(store, "111");

            // The ledger must DECREMENT. Previously it read 1 before every single trade,
            // because erase-on-empty kept revealing the next hidden stack.
            if (!pBefore ||
                PlayerStore::HeldQuantity(*pBefore, kPistol) != static_cast<uint32_t>(10 - i))
                ledgerTracksReality = false;

            PlayerStore::TradeSide left;
            left.CharacterId = "CHAR-A";
            left.Items.push_back({kPistol, 1});

            PlayerStore::TradeSide right;
            right.CharacterId = "CHAR-B";

            std::string why;

            if (!store.ApplyTrade(left, right, &why))
            {
                everyOfferValidated = false;
                break;
            }

            ++moved;
        }

        Expect(everyOfferValidated && moved == 10,
               "ten one-pistol trades commit - which is CORRECT, because ten stacks of one "
               "are ten real item objects");

        Expect(ledgerTracksReality,
               "FIXED: A's reported holding decremented 10, 9, 8 ... before each trade, "
               "instead of reading 1 before every one of them");

        // THE INVARIANT THE HOLE BROKE, stated plainly: what the server said it held is what
        // was able to leave. Before the fix this read 1 against 10 - a tenfold discrepancy
        // between the ledger and reality, which is what made honest validation meaningless.
        Expect(static_cast<int>(reportedAtStart) == moved,
               "FIXED: the holding the server reported up front equals exactly what could be "
               "traded away (was 1 reported against 10 moved)");

        const auto* pAfterA = CharacterOf(store, "111");
        const auto* pAfterB = CharacterOf(store, "222");

        Expect(pAfterA && PlayerStore::HeldQuantity(*pAfterA, kPistol) == 0,
               "A is finally empty - the tenth trade took the last stack");

        Expect(pAfterB && PlayerStore::HeldQuantity(*pAfterB, kPistol) == 10,
               "FIXED: B received ten pistols from a character the server credited with ten - "
               "the two numbers finally agree");
    }

    std::printf("\n-- 2. two instances, one shard --------------------------------\n\n");

    /*
     * THE WHOLE-FILE CLOBBER, NOW CLOSED. This section used to be a DEFECT WITNESS.
     *
     * Flush used to serialise every record this process holds and replace players.json with
     * them. No threads were needed to lose data - the writes were strictly ordered and the
     * clobber happened anyway, because a whole-document write carries the writer's ENTIRE
     * view of the world, including the records it has not touched since it loaded them.
     *
     * Records now live one per file, and a write is refused when the file changed since we
     * read it. So the sequence below ends with both instances' work intact, instead of
     * whichever one flushed last.
     *
     * Remember() is still the second instance's mutation, because it is the most ordinary
     * thing a server does - it is what a disconnect writes - and it needs no economy call at
     * all. That is what made the old bug so easy to hit by accident.
     */
    {
        Seed(path, {{kPistol, 1}}, 1000, 1000);

        PlayerStore instanceOne;
        PlayerStore instanceTwo;

        instanceOne.Load(path);   // migrates the seed into the shard
        instanceTwo.Load(path);   // reads the shard; the snapshot that used to win

        PlayerStore::TradeSide left;
        left.CharacterId = "CHAR-A";
        left.Money = 500;
        left.Items.push_back({kPistol, 1});

        PlayerStore::TradeSide right;
        right.CharacterId = "CHAR-B";

        std::string why;
        Expect(instanceOne.ApplyTrade(left, right, &why),
               "instance 1 commits a trade and flushes it");

        {
            PlayerStore reader;
            reader.Load(path);
            const auto* pA = CharacterOf(reader, "111");
            const auto* pB = CharacterOf(reader, "222");
            Expect(pA && pB && pA->Money == 500 && pB->Money == 1500 &&
                       PlayerStore::HeldQuantity(*pB, kPistol) == 1,
                   "the trade is on disk");
        }

        // An ordinary position save on the other instance. No economy call, no trade. This
        // is the flush that used to revert everything above.
        instanceTwo.Remember("111", "111", glm::vec3(0.f, 0.f, 0.f), 0.f);
        instanceTwo.Flush();

        {
            PlayerStore reader;
            reader.Load(path);
            const auto* pA = CharacterOf(reader, "111");
            const auto* pB = CharacterOf(reader, "222");

            Expect(pA && pB && pA->Money == 500 && pB->Money == 1500,
                   "FIXED: the balances still reflect the trade - instance 2's stale snapshot "
                   "did not become the file");

            Expect(pB && PlayerStore::HeldQuantity(*pB, kPistol) == 1,
                   "FIXED: the pistol is still on the RECIPIENT on disk");

            Expect(pA && PlayerStore::HeldQuantity(*pA, kPistol) == 0,
                   "FIXED: and it is NOT also back on the sender - one pistol, in one place");

            Expect(pB && pB->Money == 1500,
                   "FIXED: a record instance 2 never touched is left exactly as instance 1 "
                   "wrote it, rather than reverted to instance 2's stale copy of it");
        }
    }

    std::filesystem::remove_all(dir, ec);

    std::printf("\n%s\n", failures ? "FAILURES"
                                   : "both holes are CLOSED and guarded here");
    return failures ? 1 : 0;
}
