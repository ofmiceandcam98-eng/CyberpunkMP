// Player data survival: restart, rollback, concurrent instances, migration.
//
// authority_test proves the CLOBBER is closed. This proves the data is SAFE around it - the
// four ways a player's record can be lost that have nothing to do with two writers racing:
// the server restarting, the build being rolled back, a record file nobody can read, and the
// one-way split itself.
//
// Every assertion here is about a file on disk, re-read through a fresh store. Nothing is
// checked by asking the store that just wrote it, because a store that reports what it has
// in memory is exactly the failure mode these tests exist to catch.

#include <cstdio>
#include <cstring>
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
constexpr uint64_t kPistol = 0xAABBCCDDull;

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

// A legacy whole-file document, the format every existing server still has on disk.
void SeedLegacy(const std::filesystem::path& acPath, int64_t aMoney, uint32_t aPistols)
{
    WipeAll(acPath);

    nlohmann::json character;
    character["CharacterId"] = "AAA-111A";
    character["Name"] = "Jack";
    character["Money"] = aMoney;
    character["Inventory"] = nlohmann::json::array();

    if (aPistols > 0)
    {
        nlohmann::json stack;
        stack["Id"] = kPistol;
        stack["Quantity"] = aPistols;
        character["Inventory"].push_back(stack);
    }

    nlohmann::json record;
    record["DiscordId"] = "111";
    record["Username"] = "jack";
    record["Characters"] = nlohmann::json::array({character});

    nlohmann::json second;
    second["DiscordId"] = "222";
    second["Username"] = "jane";
    second["Characters"] = nlohmann::json::array();

    nlohmann::json doc = nlohmann::json::array({record, second});

    std::ofstream f(acPath, std::ios::binary);
    f << doc.dump(2);
}

const CharacterRecord* FirstCharacter(const PlayerStore& acStore, const char* acpDiscord)
{
    const auto* pRecord = acStore.Find(acpDiscord);
    return (pRecord && !pRecord->Characters.empty()) ? &pRecord->Characters[0] : nullptr;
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
}

int main()
{
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec) / "nco-persistence-safety";
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    const auto path = dir / "players.json";

    std::printf("\n-- 1. the one-way split ------------------------------------------\n\n");

    {
        SeedLegacy(path, 1000, 3);

        PlayerStore store;
        store.Load(path);

        Expect(CountRecordFiles(path) == 2, "both records became their own file");

        Expect(!std::filesystem::exists(path, ec),
               "the legacy file is gone from its old name, so old code cannot load it stale");

        Expect(std::filesystem::exists(path.string() + ".pre-split", ec),
               "but it is RETIRED, not deleted - the pre-split state is still on disk");

        const auto* pJack = FirstCharacter(store, "111");
        Expect(pJack && pJack->Money == 1000 && PlayerStore::HeldQuantity(*pJack, kPistol) == 3,
               "nothing was lost crossing the format boundary");
    }

    std::printf("\n-- 2. restart --------------------------------------------------\n\n");

    {
        SeedLegacy(path, 2500, 2);

        {
            PlayerStore first;
            first.Load(path);
            first.Remember("111", "jack", glm::vec3(10.f, 20.f, 30.f), 1.5f);
            first.Flush();
        }   // destroyed, exactly as a server shutting down

        PlayerStore afterRestart;
        afterRestart.Load(path);

        const auto* pJack = FirstCharacter(afterRestart, "111");

        Expect(pJack && pJack->Money == 2500,
               "money survives a full store teardown and reload");

        Expect(pJack && PlayerStore::HeldQuantity(*pJack, kPistol) == 2,
               "and so does the inventory");

        const auto* pRecord = afterRestart.Find("111");
        Expect(pRecord && pRecord->X == 10.f && pRecord->Z == 30.f,
               "and the position that was saved on the way down");

        // A SECOND restart. The first one migrated; this one must read the shard it left and
        // not try to migrate again, which is where an off-by-one in the precedence would show.
        PlayerStore third;
        third.Load(path);

        Expect(CountRecordFiles(path) == 2,
               "a second restart does not duplicate or re-split anything");

        const auto* pAgain = FirstCharacter(third, "111");
        Expect(pAgain && pAgain->Money == 2500, "and reads the same money again");
    }

    std::printf("\n-- 3. rollback to the old build ---------------------------------\n\n");

    {
        SeedLegacy(path, 7000, 1);

        {
            PlayerStore current;
            current.Load(path);   // splits
        }

        /*
         * Old code looks for players.json. The split RENAMED it, so old code finds nothing,
         * starts empty, and on its first save writes a fresh players.json of its own. That is
         * the whole reason the rename is the safe direction: the alternative - leaving the
         * file in place - would have old code load a stale document and write it back over
         * itself, silently discarding everything since the split.
         *
         * Simulated by writing what old code would write: an empty document at the old name.
         */
        { std::ofstream f(path, std::ios::binary); f << "[]"; }

        Expect(CountRecordFiles(path) == 2,
               "rolling back does NOT touch the record files - they are still there");

        // Roll forward again: the shard wins, and everything is recovered.
        PlayerStore rolledForward;
        rolledForward.Load(path);

        const auto* pJack = FirstCharacter(rolledForward, "111");
        Expect(pJack && pJack->Money == 7000,
               "rolling forward recovers everything - the empty file old code wrote is ignored");

        Expect(std::filesystem::exists(path, ec),
               "and that stray players.json is LEFT ALONE, not deleted behind the operator");
    }

    std::printf("\n-- 4. two instances, different players --------------------------\n\n");

    {
        SeedLegacy(path, 500, 0);

        PlayerStore one;
        PlayerStore two;

        one.Load(path);
        two.Load(path);

        // The case per-record files exist to make work: each instance touches a DIFFERENT
        // player. Under the old whole-file flush this was the clobber; here both must land.
        one.Remember("111", "jack", glm::vec3(1.f, 1.f, 1.f), 0.f);
        one.Flush();

        two.Remember("222", "jane", glm::vec3(2.f, 2.f, 2.f), 0.f);
        two.Flush();

        PlayerStore reader;
        reader.Load(path);

        const auto* pJack = reader.Find("111");
        const auto* pJane = reader.Find("222");

        Expect(pJack && pJack->X == 1.f,
               "instance 1's write to player A survived instance 2's flush");

        Expect(pJane && pJane->X == 2.f,
               "and instance 2's write to player B survived too - BOTH, not whoever was last");
    }

    std::printf("\n-- 5. a record file nobody can read ------------------------------\n\n");

    {
        SeedLegacy(path, 4242, 5);

        {
            PlayerStore seedStore;
            seedStore.Load(path);
        }

        // Make one record unreadable by replacing it with a directory. The store must not
        // pretend that player does not exist and must never write over them - their data is
        // still on disk and recoverable by hand.
        std::filesystem::path victim;

        for (const auto& e : std::filesystem::directory_iterator(ShardOf(path), ec))
        {
            if (e.path().extension() == ".json")
            {
                victim = e.path();
                break;
            }
        }

        const auto rescued = victim.string() + ".rescued";
        std::filesystem::rename(victim, rescued, ec);
        std::filesystem::create_directories(victim, ec);

        PlayerStore damaged;
        damaged.Load(path);

        Expect(std::filesystem::is_directory(victim, ec),
               "the unreadable entry is left exactly as it was");

        // Touch the OTHER player and flush. The damaged record must not be recreated from an
        // empty memory state, which would be indistinguishable from deleting that player.
        damaged.Remember("222", "jane", glm::vec3(9.f, 9.f, 9.f), 0.f);
        damaged.Flush();

        Expect(std::filesystem::is_directory(victim, ec),
               "and a later flush does NOT overwrite a record this instance never read");

        Expect(std::filesystem::exists(rescued, ec),
               "the real data is untouched and recoverable by hand");
    }

    std::printf("\n-- 6. a stray players.json beside a live shard -------------------\n\n");

    {
        SeedLegacy(path, 3300, 1);

        {
            PlayerStore splitter;
            splitter.Load(path);
        }

        // Somebody restores a backup the old way. Under the new layout this does NOTHING, and
        // the danger is that it does nothing SILENTLY - the server starts cleanly and serves
        // the shard while the operator believes the restore took.
        SeedLegacy(path, 999999, 99);   // wipes the shard too, so re-split and then intrude
        {
            PlayerStore splitAgain;
            splitAgain.Load(path);
        }

        nlohmann::json intruder = nlohmann::json::array();
        { std::ofstream f(path, std::ios::binary); f << intruder.dump(2); }

        PlayerStore store;
        store.Load(path);

        const auto* pJack = FirstCharacter(store, "111");
        Expect(pJack != nullptr,
               "the shard is served, not the file somebody dropped in");

        Expect(pJack && pJack->Money == 999999,
               "and it is the SHARD's money, proving the stray file was ignored");
    }

    std::filesystem::remove_all(dir, ec);

    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
