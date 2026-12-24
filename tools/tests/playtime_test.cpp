// THE DOSSIER'S TIME AND PLACE SURVIVE, AND THE SERVER IS THE ONE COUNTING.
//
// The flag day behind Atlas character-select-mockup-items-never-built: CharacterSummary
// gained proficiencies, play_time_seconds and last_location, the record gained
// PlayTimeSeconds and LastLocation, and the server counts the time itself between spawn
// and leave/disconnect, folding at every save so a crash costs at most one autosave
// interval.
//
// Two kinds of guarantee here:
//
//   * the RECORD round-trips - a players.json written before the fields existed loads with
//     zero and empty rather than throwing (the _WITH_DEFAULT contract every field addition
//     has leaned on), and values written survive a save/load;
//   * the FOLD SITES exist - the fold itself runs inside handlers that cannot be compiled
//     without the whole server, so, like reentry_spawn_test, this checks the source for the
//     sentences a regression has to delete. Guards against tidying, not proof of life - the
//     live proof is a session and the Atlas branch records it.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "CharacterRecord.h"

static int s_failures = 0;
static int s_checks = 0;

static void Check(bool aCondition, const char* acpWhat)
{
    ++s_checks;
    if (aCondition)
    {
        std::printf("ok    %s\n", acpWhat);
    }
    else
    {
        ++s_failures;
        std::printf("FAIL  %s\n", acpWhat);
    }
}

static std::string ReadRepoFile(const char* acpRelative)
{
    const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
    std::ifstream file(root / acpRelative, std::ios::binary);
    if (!file)
    {
        std::printf("FAIL  cannot open %s - the file moved, so this guard no longer guards it\n", acpRelative);
        ++s_failures;
        return {};
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

// The text from a function's signature to the next function at column zero.
static std::string BodyOf(const std::string& acSource, const char* acpSignature)
{
    const auto start = acSource.find(acpSignature);
    if (start == std::string::npos)
        return {};

    auto end = acSource.find("\nvoid ", start + 1);
    if (end == std::string::npos)
        end = acSource.size();

    return acSource.substr(start, end - start);
}

static size_t CountOf(const std::string& acSource, const char* acpNeedle)
{
    size_t count = 0;
    size_t at = acSource.find(acpNeedle);

    while (at != std::string::npos)
    {
        ++count;
        at = acSource.find(acpNeedle, at + 1);
    }

    return count;
}

int main()
{
    std::printf("-- 1. the record: old files load, new values survive --\n");

    {
        // A record written before the fields existed - the live players.json, the day this
        // ships. Loading it must default rather than throw, which is the _WITH_DEFAULT
        // contract every prior field addition relied on.
        const nlohmann::json old = {{"Slot", 0}, {"Name", "Pajeet"}, {"Level", 18}};
        CharacterRecord loaded = old.get<CharacterRecord>();

        Check(loaded.PlayTimeSeconds == 0, "a record from before the fields loads with zero play time");
        Check(loaded.LastLocation.empty(), "a record from before the fields loads with no last location");
    }

    {
        CharacterRecord character;
        character.Name = "Pajeet";
        character.PlayTimeSeconds = 7265;      // 2h 1m 5s
        character.LastLocation = "Kabuki";

        const nlohmann::json written = character;
        const CharacterRecord reloaded = written.get<CharacterRecord>();

        Check(reloaded.PlayTimeSeconds == 7265, "play time survives a save/load round trip");
        Check(reloaded.LastLocation == "Kabuki", "last location survives a save/load round trip");
    }

    std::printf("-- 2. the fold sites: spawn anchors, saves fold, both exits fold --\n");

    const auto chat = ReadRepoFile("code/server/native/Systems/ChatSystem.cpp");
    const auto level = ReadRepoFile("code/server/native/Game/Level.cpp");
    const auto server = ReadRepoFile("code/server/native/GameServer.cpp");

    // The anchor is set where the puppet is born - the moment the character is actually
    // standing in the world, which is what the number claims to count.
    Check(level.find("pComponent->WorldEnteredAt =") != std::string::npos,
          "the spawn handler anchors the session clock on the component");

    {
        const auto save = BodyOf(chat, "void ChatSystem::HandleSaveCharacterRequest");

        Check(save.find("FoldPlayTime(*pPlayer, character);") != std::string::npos,
              "every character save folds the running session into the record");
        Check(save.find("character.LastLocation") != std::string::npos,
              "every character save stores the district the client reported");
        Check(save.find("kMaxLocation") != std::string::npos,
              "the stored location is bounded - it lands in players.json and on the wire");
    }

    {
        const auto leave = BodyOf(chat, "void ChatSystem::HandleLeaveWorldRequest");

        Check(leave.find("FoldPlayTime(") != std::string::npos,
              "leaving for the selector folds the session onto the character being left");
        Check(leave.find("WorldEnteredAt = 0") != std::string::npos,
              "leaving for the selector clears the anchor - selector time never counts");
        Check(leave.find("SendCharacterList(*pPlayer);") != std::string::npos,
              "leaving for the selector refreshes the roster, so the dossier shows the session that just ended");
    }

    {
        const auto gone = BodyOf(server, "void GameServer::OnDisconnection");

        Check(gone.find("ChatSystem::FoldPlayTime(") != std::string::npos,
              "a disconnect - crash included - folds the session before teardown");
        Check(gone.find("WorldEnteredAt > 0") != std::string::npos,
              "a player who only sat at the selector writes nothing at disconnect");
    }

    // The fold helper's two load-bearing properties, in its own body: nothing counted while
    // not embodied, and the anchor moves so two folds cannot count the same minute twice.
    {
        const auto fold = BodyOf(chat, "void ChatSystem::FoldPlayTime");

        Check(fold.find("WorldEnteredAt <= 0") != std::string::npos,
              "the fold is a no-op for a player who is not embodied");
        Check(fold.find("aPlayer.WorldEnteredAt = now;") != std::string::npos,
              "the fold re-anchors, so the time between two folds is counted exactly once");
    }

    std::printf("-- 3. the wire: the roster carries it, the capture sends it --\n");

    {
        const auto roster = BodyOf(chat, "Vector<server::CharacterSummary> ChatSystem::RosterOf");

        Check(roster.find("set_proficiencies(") != std::string::npos,
              "the roster carries the proficiencies - street cred and playstyle read them");
        Check(roster.find("set_play_time_seconds(") != std::string::npos,
              "the roster carries the server-counted play time");
        Check(roster.find("set_last_location(") != std::string::npos,
              "the roster carries the last location");
    }

    const auto client = ReadRepoFile("code/client/App/World/NetworkWorldSystem.cpp");

    // Both save paths - the autosave/disconnect one and the ripperdoc one - send the
    // captured district, and only when the capture produced one.
    Check(CountOf(client, "request.set_location(m_capturedLocation.c_str());") == 2,
          "both client save paths send the captured district");
    Check(client.find("m_capturedLocation.clear();") != std::string::npos,
          "the capture buffer is cleared per capture, so a failed read sends nothing rather than yesterday's district");

    const auto inventory = ReadRepoFile("code/assets/redscript/Inventory.reds");

    Check(inventory.find("GetCurrentDistrict()") != std::string::npos,
          "the capture reads the district from the PreventionSystem - the same answer the police radio uses");
    Check(inventory.find("network.ReportLocation(") != std::string::npos,
          "the capture reports the district to the native side");

    const auto select = ReadRepoFile("code/assets/redscript/CharacterSelect.reds");

    Check(select.find("MpCsStreetCred") != std::string::npos &&
          select.find("LAST LOCATION") != std::string::npos &&
          select.find("MAIN PLAYSTYLE") != std::string::npos,
          "the dossier draws the render's rows - street cred, last location, play time, playstyle");
    Check(select.find("gamedataProficiencyType.StreetCred") != std::string::npos,
          "street cred is picked out by the game's own enum, on the side that has it");

    std::printf("\n%d check(s), %d failure(s)\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
