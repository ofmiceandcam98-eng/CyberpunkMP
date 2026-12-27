#include "InterpolationSystem.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <atomic>
#include <unordered_map>
#include <unordered_set>

#include <App/Settings.h>
#include <App/World/NetworkWorldSystem.h>

extern std::filesystem::path GCyberpunkMpLocation;

namespace
{
// Dev-only movement tracing for tools/netlab (-sync-trace). One NDJSON line per
// received sample ("in") and per applied pose ("out"), into the mod's logs folder so it
// ships to the server with the session logs - a far player's real network behaviour can
// then be replayed through candidate algorithms without asking them for anything. The
// "out" records are the trust anchor: replay.py --validate checks the lab's port of
// THIS file against what THIS file actually rendered, on the same input.
std::ofstream& SyncTraceFile()
{
    static std::ofstream file;
    static bool opened = false;
    if (!opened)
    {
        opened = true;
        std::error_code ec;
        std::filesystem::create_directories(GCyberpunkMpLocation / "logs", ec);
        file.open(GCyberpunkMpLocation / "logs" /
                  fmt::format("sync-trace-{}.ndjson", NetworkWorldSystem::GetTick()));
    }
    return file;
}

void SyncTraceIn(const uint64_t aId, const uint64_t aTick, const glm::vec3& aPos,
                 const glm::vec3& aRot, const float aSpeed, const bool aIsVehicle,
                 const uint32_t aWorldRevision, const int32_t aCellX, const int32_t aCellY,
                 const uint32_t aSequence, const uint32_t aAuthorityEpoch,
                 const bool aCorrection)
{
    if (!Settings::Get().syncTrace)
        return;

    SyncTraceFile() << fmt::format(
        R"({{"k":"in","id":"{:x}","tick":{},"tr":{} ,"p":[{:.3f},{:.3f},{:.3f}],"r":[{:.4f},{:.4f},{:.4f}],"v":{:.3f},"veh":{},"wr":{},"cx":{},"cy":{},"seq":{},"epoch":{},"corr":{}}})",
        aId, aTick, NetworkWorldSystem::GetTick(), aPos.x, aPos.y, aPos.z,
        aRot.x, aRot.y, aRot.z, aSpeed, aIsVehicle ? 1 : 0, aWorldRevision,
        aCellX, aCellY, aSequence, aAuthorityEpoch, aCorrection ? 1 : 0) << '\n';
}

void SyncTraceOut(const uint64_t aId, const int64_t aRenderTick, const glm::vec3& aPos)
{
    if (!Settings::Get().syncTrace)
        return;

    SyncTraceFile() << fmt::format(
        R"({{"k":"out","id":"{:x}","rt":{},"p":[{:.3f},{:.3f},{:.3f}]}})",
        aId, aRenderTick, aPos.x, aPos.y, aPos.z) << '\n';
}
} // namespace

#include <App/Components/AttachedComponent.h>
#include <App/Threading/ThreadService.h>
#include <App/World/PuppetRegistry.h>

#include "App/Network/NetworkService.h"
#include "RED4ext/Scripting/Natives/Generated/game/EntityStubComponentPS.hpp"
#include "RED4ext/Scripting/Natives/Generated/move/Component.hpp"
#include "RED4ext/Scripting/Natives/Generated/ent/IPlacedComponent.hpp"
#include "RED4ext/Scripting/Natives/Generated/ent/AnimationControllerComponent.hpp"
#include <RED4ext/Scripting/Natives/Generated/vehicle/MoveSystem.hpp>
#include "RED4ext/Scripting/Natives/Generated/vehicle/BaseObject.hpp"
#include "RED4ext/Scripting/Natives/Generated/WorldPosition.hpp"
#include "RED4ext/Scripting/Natives/Vector3.hpp"

#include "Core/Hooking/HookingAgent.hpp"
#include "NetworkWorldSystem.h"
#include "App/Components/EntityComponent.h"
#include "App/Components/DriverComponent.h"
#include "Math/Math.h"
#include "App/Components/InterpolationComponent.h"
#include "App/Components/SpawningComponent.h"
#include "Game/Utils.h"
#include "Game/CharacterCustomizationSystem.h" // IsGame231Layout
#include "Game/Movement.h"
#include "Game/Animation/AnimationData.h"
#include "Game/Animation/MultiMovementController.h"

#include <Math/Spline.h>

inline void SetSimpleMovement(Red::vehicle::IMoveSystem* apMoveSystem, const Red::EntityID& aEntityId, bool enabled)
{
    reinterpret_cast<void (*)(Red::vehicle::IMoveSystem*, const Red::EntityID&, bool)>(*(uintptr_t*)(*(uintptr_t*)apMoveSystem + 0x1F0))(apMoveSystem, aEntityId, enabled);
}

// The driver path's movement primitive: write the placed transform directly - the
// exact native Codeware's Entity.SetWorldTransform calls. No move controller, no
// engine pipeline, works on any record type.
static Core::RawFunc<1828854026UL, void (*)(Red::IPlacedComponent*, const Red::WorldTransform&)>
    PlacedComponent_SetTransform;

// Steers a remote puppet with the game's own AI move commands - the transform-only (off 2.31)
// half of DriveEntity.
//
// Every remote body is a Character.Panam-based NPC carrying her whole combat brain, and on 2.5
// nothing of ours outranked it. The 2.31 controller swap that used to is what crashed the
// observer (74de8dfd); a placed-transform write is put back by the body's own movement
// component; and a teleport ten times a second did not visibly move it either (test.79). Worse,
// --hackable-puppets makes the body hostile to the local player, so once they fight anything the
// brain joins in and walks the body wherever IT likes - a different way on each client
// (2026-11-03, after a police fight, exactly as on 2026-11-01).
//
// An active AIMoveToCommand is what the behaviour tree yields movement to - in combat too, while
// ignoreInCombat is false (tweakAIConditionChecks.script:3417) - and OPEN//77 measured on 2.5
// that re-issued move commands override the tree's own movement. It also walks the body with
// the engine's locomotion, so this is the first 2.5 path with a walk cycle at all.
//
// Re-issued at most 4 a second: when the target has moved 0.75m, when the gait band changes,
// and at least once a second regardless, so a command is never missing long enough for the
// brain to take over.
//
// Every decision is made HERE from the last measured body position; the script only carries
// it out (mode 0 pathfind, 1 straight line, 2 snap). Tuned from test.82's two logs:
//
//   - Aim ahead. The body chased where the player WAS and trailed by design; the target now
//     leads by 0.4s of their measured horizontal velocity, capped at 3m.
//   - Catch up by running, not jumping. One gait faster past 2.5m behind, sprint past 5m.
//   - Snap only as a last resort: more than 8m behind for a full second, or 20m at once, at most
//     every 2s. A brief spike no longer teleports the body, which is what read as "jumps".
//   - Straight line inside 3m. The pathfinder counts ~2m as arrived, and the old 2m cut-over
//     left a stopped body parked 2.2-2.5m short of the player for minutes.
//   - Unstick. A body that has not gained 0.5m in 1.5s while more than 2m off goes straight
//     at the target instead of trusting a path it is not following.
//
// Snaps go through the AI's own AITeleportCommand (TeleportationFacility moved nothing on 2.5,
// test.80) and get 0.5s to land before the next move; every move cancels a teleport still
// pending, because a dead one sat in the queue and froze the body at a constant 12-15m (test.82).
//
// test.83 (both players): running reads right, but a jump made the other body FLOAT - it was
// being walked, and sometimes snapped, to a point in mid-air, and an AI walk cannot jump. So the
// body steers to GROUND level: the lowest height the player has been at in the last 0.8s, which
// sits still through a jump and follows stairs and ramps. Gaps are measured horizontally, with
// height only counting past 2.5m (a different floor), so a jump is never "falling behind". The
// lead grew to 0.6s and the catch-up gaits start sooner, for the lag that was left.
static void SteerPuppet(NetworkWorldSystem* apSystem, const Red::Handle<Red::Entity>& aEntity,
                        uint64_t aIdHash, const glm::vec3& aPosition, float aYaw, float aSpeed,
                        std::chrono::steady_clock::time_point aNow)
{
    using Clock = std::chrono::steady_clock;

    struct SteerState
    {
        Clock::time_point At{};
        Clock::time_point LastSnapAt{};
        Clock::time_point WindowStart{};
        Clock::time_point FarSince{};
        Clock::time_point ProgressAt{};
        Clock::time_point SampleAt{};
        glm::vec3 Target{};
        glm::vec3 Body{};
        glm::vec3 SamplePosition{};
        glm::vec3 Velocity{};
        std::deque<std::pair<Clock::time_point, float>> Heights;
        float ProgressGap{0.f};
        int32_t Band{-1};
        uint32_t Commands{0};
        uint32_t Snaps{0};
        uint32_t SnapsLanded{0};
        uint32_t Unsticks{0};
        float WorstGap{0.f};
        bool HasBody{false};
        bool HasSample{false};
        bool SnapPending{false};
        bool Logged{false};
    };
    static std::unordered_map<uint64_t, SteerState> s_steer;

    constexpr auto cMinInterval = std::chrono::milliseconds(250);
    constexpr auto cMaxInterval = std::chrono::milliseconds(1000);
    constexpr auto cSnapSettle = std::chrono::milliseconds(500);
    constexpr auto cSnapInterval = std::chrono::seconds(2);
    constexpr auto cFarFor = std::chrono::seconds(1);
    constexpr auto cStuckFor = std::chrono::milliseconds(1500);
    constexpr auto cSummaryWindow = std::chrono::seconds(10);
    constexpr float cRetargetSq = 0.75f * 0.75f;
    constexpr float cLandedGap = 3.f;
    constexpr float cLeadSeconds = 0.6f;
    constexpr float cMaxLead = 4.f;
    constexpr float cDirectGap = 3.f;
    constexpr float cRunGap = 1.5f;
    constexpr float cSprintGap = 3.5f;
    constexpr float cFarGap = 8.f;
    constexpr float cHugeGap = 20.f;
    constexpr float cProgressStep = 0.5f;
    constexpr float cVerticalSlack = 2.5f;
    constexpr auto cGroundWindow = std::chrono::milliseconds(800);

    auto& state = s_steer[aIdHash];

    // Velocity from the interpolated positions, every frame and smoothed - the lead needs it even
    // on frames that send nothing. A respawn or snap makes a huge one-frame jump; the lead is
    // capped, so that costs at most a moment of aiming off. Heights ride the same cadence.
    if (!state.HasSample)
    {
        state.HasSample = true;
        state.SamplePosition = aPosition;
        state.SampleAt = aNow;
        state.Heights.emplace_back(aNow, aPosition.z);
    }
    else if (const float dt = std::chrono::duration<float>(aNow - state.SampleAt).count(); dt >= 0.05f)
    {
        state.Velocity = glm::mix(state.Velocity, (aPosition - state.SamplePosition) / dt, 0.4f);
        state.SamplePosition = aPosition;
        state.SampleAt = aNow;
        state.Heights.emplace_back(aNow, aPosition.z);
    }

    while (state.Heights.size() > 1 && aNow - state.Heights.front().first > cGroundWindow)
        state.Heights.pop_front();

    // Ground under the player: their lowest height in the window - still through a jump, and
    // following a stair or a ramp within a fraction of a second.
    float groundZ = aPosition.z;
    for (const auto& [at, z] : state.Heights)
        groundZ = std::min(groundZ, z);
    const glm::vec3 truth{aPosition.x, aPosition.y, groundZ};

    // How far behind, as the steering sees it: horizontal, plus height only past a floor's worth.
    const auto behind = [](const glm::vec3& aFrom, const glm::vec3& aTo)
    {
        const float horizontal = glm::length(glm::vec2{aTo.x - aFrom.x, aTo.y - aFrom.y});
        return horizontal + std::max(0.f, std::abs(aTo.z - aFrom.z) - cVerticalSlack);
    };

    // From the last measured body to the ground truth (never the lead).
    const float lastGap = state.HasBody ? behind(state.Body, truth) : 0.f;

    // Gait from the mover's real speed in m/s - stand, walk, run, sprint - raised when behind.
    // A standing target is walked up to, never run at.
    int32_t band = aSpeed < 0.3f ? 0 : aSpeed < 2.5f ? 1 : aSpeed < 5.5f ? 2 : 3;
    if (lastGap > cSprintGap)
        band = 3;
    else if (lastGap > cRunGap && band > 0)
        band = std::min(band + 1, 3);

    const auto sinceLast = aNow - state.At;
    const auto delta = aPosition - state.Target;

    if (sinceLast < cMinInterval || aNow - state.LastSnapAt < cSnapSettle)
        return;
    if (band == state.Band && glm::dot(delta, delta) < cRetargetSq && sinceLast < cMaxInterval)
        return;

    state.At = aNow;
    state.Target = aPosition;
    state.Band = band;

    // Far for long enough, or very far at once - and never more than one snap per 2s.
    if (lastGap > cFarGap)
    {
        if (state.FarSince == Clock::time_point{})
            state.FarSince = aNow;
    }
    else
    {
        state.FarSince = {};
    }

    const bool snapDue = state.HasBody && aNow - state.LastSnapAt >= cSnapInterval &&
                         (lastGap > cHugeGap || (state.FarSince != Clock::time_point{} && aNow - state.FarSince >= cFarFor));

    // Progress: has the gap shrunk by 0.5m in the last 1.5s? If not, while it is more than 2m, the
    // path is not working - go straight.
    if (!state.HasBody || lastGap < state.ProgressGap - cProgressStep || lastGap <= cRunGap - 0.5f)
    {
        state.ProgressGap = lastGap;
        state.ProgressAt = aNow;
    }
    const bool stuck = state.HasBody && lastGap > 2.f && aNow - state.ProgressAt >= cStuckFor;

    int32_t mode = 0;
    if (snapDue)
        mode = 2;
    else if (!state.HasBody || lastGap < cDirectGap || stuck)
        mode = 1;

    if (mode == 1 && stuck)
        ++state.Unsticks;

    // Aim ahead of a moving target along its horizontal velocity. A snap lands on the truth -
    // on the ground, never in the air.
    glm::vec3 target = truth;
    if (mode != 2 && aSpeed >= 0.3f)
    {
        glm::vec3 lead = state.Velocity * cLeadSeconds;
        lead.z = 0.f;
        const float length = glm::length(lead);
        if (length > cMaxLead)
            lead *= cMaxLead / length;
        target += lead;
    }

    // The script answers with where the body was BEFORE acting (W = -1: no puppet to steer).
    Red::Vector4 body{0.f, 0.f, 0.f, -1.f};
    Red::CallVirtual(apSystem, "MpSteerPuppet", body, aEntity,
                     Red::Vector4{target.x, target.y, target.z, 0.f}, aYaw, band, mode);

    if (body.W < 0.f)
        return;

    state.Body = {body.X, body.Y, body.Z};
    state.HasBody = true;
    const float gap = behind(state.Body, truth);
    const bool snapped = mode == 2;

    // Did the previous snap land? Measured here, on the first look at the body after it.
    if (state.SnapPending)
    {
        state.SnapPending = false;
        if (gap < cLandedGap)
            ++state.SnapsLanded;
    }

    if (snapped)
    {
        state.LastSnapAt = aNow;
        state.SnapPending = true;
    }

    // What the engine thinks of the body - attached, appearance, AI LOD and state - because test.80
    // steered a body right next to each player for 30s and nobody could see it, and nothing in the
    // log could say why.
    const auto describe = [&]
    {
        Red::CString description;
        Red::CallVirtual(apSystem, "MpDescribePuppet", description, aEntity);
        return std::string(description.c_str());
    };

    if (!state.Logged)
    {
        state.Logged = true;
        state.WindowStart = aNow;
        spdlog::info("[Driver] puppet {:x} first steer (AI move command, off 2.31) - body {:.1f}m from target{} - {}",
                     aIdHash, gap, snapped ? ", snapped" : "", describe());
        return;
    }

    ++state.Commands;
    if (snapped)
        ++state.Snaps;
    state.WorstGap = std::max(state.WorstGap, gap);

    // How well it follows, every 10s per puppet: a body that keeps snapping, or whose gap grows,
    // is losing to something - and this is the line that says so. Both positions, so a stuck body
    // says WHERE it is stuck (under the floor, in a wall, at the spawn point).
    const auto window = aNow - state.WindowStart;
    if (window >= cSummaryWindow)
    {
        spdlog::info("[Driver] puppet {:x} steering: {} command(s), {} snap(s) ({} landed), {} unstick(s) in {}s - body ({:.1f}, {:.1f}, {:.1f}) "
                     "is {:.1f}m from target ({:.1f}, {:.1f}, {:.1f}), worst {:.1f}m - {}",
                     aIdHash, state.Commands, state.Snaps, state.SnapsLanded, state.Unsticks,
                     std::chrono::duration_cast<std::chrono::seconds>(window).count(), state.Body.x, state.Body.y,
                     state.Body.z, gap, aPosition.x, aPosition.y, aPosition.z, state.WorstGap, describe());
        state.WindowStart = aNow;
        state.Commands = 0;
        state.Snaps = 0;
        state.SnapsLanded = 0;
        state.Unsticks = 0;
        state.WorstGap = 0.f;
    }
}

// The puppet's DriverComponent - or, for a puppet the registry says is a driver but which has
// none, a shared transform-only stand-in (no PuppetDriver, no exit grace).
//
// The registry is written at spawn on the main thread and is the authority on driver-ness; the
// component is set later, by the spawn promotion. test.78 had driver-registered puppets reach
// the interpolator with no DriverComponent at all, so they took neither path and stood still
// with nothing in the log. Falling back to the registry means that can never freeze one again.
static const DriverComponent* FindDriver(flecs::entity aEntity, const EntityComponent& aEntityComponent)
{
    if (const auto* pDriver = aEntity.get<DriverComponent>())
        return pDriver;

    if (!App::PuppetRegistry::IsDriver(aEntityComponent.Id.hash))
        return nullptr;

    static std::unordered_set<uint64_t> s_reported;
    if (s_reported.insert(aEntityComponent.Id.hash).second)
        spdlog::warn("[Driver] puppet {:x} is registered as a driver but has no DriverComponent - "
                     "driving it transform-only anyway", aEntityComponent.Id.hash);

    static const DriverComponent s_transformOnly{};
    return &s_transformOnly;
}

// Place a driver-puppet and advance its animation for this frame.
static void DriveEntity(const DriverComponent& aDriver, const EntityComponent& aEntityComponent,
                        const glm::vec3& aPosition, float aYaw, float aSpeed, uint32_t aLocomotion,
                        float aFrameDeltaMs)
{
    const auto now = std::chrono::steady_clock::now();

    // Vehicle-exit grace. The engine rebuilds the puppet's components over several
    // frames after an unmount, and this path writing transforms plus re-binding into
    // that rebuild is the prime suspect for every 2026-08-19 exit crash. Stand down
    // completely until the deadline passes; the puppet holds still for the moment,
    // which beats a dead game.
    if (aDriver.SuppressUntil > now)
    {
        // Remember we were frozen this grace, so the first frame past it eases out of the
        // held position instead of teleporting. The flag lives on the PuppetDriver, which
        // stays mutable through the shared_ptr - DriverComponent arrives const here, the
        // same reason FirstWriteLogged/GateLogged live there rather than on the component.
        if (aDriver.Driver)
            aDriver.Driver->WasSuppressed = true;
        return;
    }

    const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();
    const auto entityHandle = pSystem->GetEntity(aEntityComponent.Id);

    // Every early-out logs ONCE per puppet: a frozen puppet must name its gate.
    //
    // Including in transform-only mode, where there is no PuppetDriver to hold GateLogged.
    // These gates used to log only through it, so on 2.5 all three went silent and test.77
    // showed a remote player standing still with no line saying which gate stopped him.
    const auto gateOnce = [&aDriver, &aEntityComponent]
    {
        if (aDriver.Driver)
            return !std::exchange(aDriver.Driver->GateLogged, true);

        static std::unordered_set<uint64_t> s_gated;
        return s_gated.insert(aEntityComponent.Id.hash).second;
    };

    if (!entityHandle)
    {
        if (gateOnce())
            spdlog::warn("[Driver] puppet {:x} has no engine entity - cannot move it", aEntityComponent.Id.hash);
        return;
    }

    if (!entityHandle->placedComponent)
    {
        if (gateOnce())
            spdlog::warn("[Driver] puppet {:x} has no placedComponent - transform writes have nowhere to go{}",
                         aEntityComponent.Id.hash, aDriver.Driver ? "" : " (steering it instead)");

        // Transform-only mode steers, which needs only the entity.
        if (!aDriver.Driver)
            SteerPuppet(pSystem, entityHandle, aEntityComponent.Id.hash, aPosition, aYaw, aSpeed, now);
        return;
    }

    // Off 2.31 (no PuppetDriver) the body is steered, never placed - see SteerPuppet. A
    // per-frame transform write here would only fight the move command it is walking under.
    if (!aDriver.Driver)
    {
        SteerPuppet(pSystem, entityHandle, aEntityComponent.Id.hash, aPosition, aYaw, aSpeed, now);
        return;
    }

    // Ease out of the exit-grace freeze instead of teleporting. All state lives on the
    // PuppetDriver (mutable via the shared_ptr; DriverComponent is const here), and this
    // runs only AFTER the grace - past the component rebuild - so it never writes into the
    // crash window the stand-down above guards. With no ease armed it is a plain
    // pass-through of the live position.
    constexpr float cExitEaseMs = 250.f;
    glm::vec3 writePos = aPosition;
    if (auto* pDriver = aDriver.Driver.get())
    {
        // First frame past the grace: arm a short ease FROM where the puppet was frozen,
        // fired once by clearing the was-suppressed flag.
        if (pDriver->WasSuppressed)
        {
            pDriver->WasSuppressed = false;
            if (pDriver->HasLastPosition)
            {
                pDriver->ExitEaseFrom = pDriver->LastPosition;
                pDriver->ExitEaseUntil = now + std::chrono::milliseconds(static_cast<int>(cExitEaseMs));
            }
        }

        if (pDriver->HasLastPosition && pDriver->ExitEaseUntil > now)
        {
            const float remainMs = std::chrono::duration<float, std::milli>(pDriver->ExitEaseUntil - now).count();
            const float ratio = std::clamp(1.f - remainMs / cExitEaseMs, 0.f, 1.f);
            writePos = Lerp(pDriver->ExitEaseFrom, aPosition, ratio);
        }
    }

    Red::WorldTransform transform{};
    transform.Position = Red::WorldPosition(Red::Vector4{writePos.x, writePos.y, writePos.z, 0.f});
    transform.Orientation = Game::ToRed(glm::quat(glm::vec3{0.f, 0.f, aYaw}));

    PlacedComponent_SetTransform(entityHandle->placedComponent, transform);

    // Remember what we actually drew, so a later exit eases out of the real on-screen
    // position rather than a stale sample.
    if (aDriver.Driver)
    {
        aDriver.Driver->LastPosition = writePos;
        aDriver.Driver->HasLastPosition = true;
    }

    if (aDriver.Driver)
    {
        if (!aDriver.Driver->FirstWriteLogged)
        {
            aDriver.Driver->FirstWriteLogged = true;
            spdlog::info("[Driver] puppet {:x} first transform write -> ({:.1f}, {:.1f}, {:.1f})",
                         aEntityComponent.Id.hash, aPosition.x, aPosition.y, aPosition.z);
        }

        // Mounts rebuild components; the driver re-binds itself (rate-limited) instead
        // of dying the way the engine-attached controller did.
        aDriver.Driver->EnsureAttached(entityHandle.GetPtr(), aEntityComponent.Id.hash);
        aDriver.Driver->Tick(aFrameDeltaMs * 0.001f, aSpeed, aLocomotion);
    }
}

// Traces a DRIVERLESS network vehicle through this function, to bisect the join crash.
//
// Scope is deliberately narrow. A car whose driver disconnected is the only entity class
// that reproduces the crash (docs/MAP.md: quit in a car, rejoin, dead ~1.6s after
// MakeRemoteDriven), and there is at most a handful in a world - so this is cheap, while
// tracing every remote player every frame would be thousands of lines a minute and would
// bury the one that matters.
//
// NOT behind a launch flag, on purpose. The last two attempts to capture this produced
// empty sessions: the redscript side logged through FTLog, which reaches no file anyone
// collects, and every surviving log came from a run where the flag was not passed. A
// diagnostic that has to be armed in advance is a diagnostic that is off when it matters.
//
// `aStage` names the point reached. The LAST stage printed before the log stops is the
// killer - the same bisection MakeRemoteDriven's own step logging describes.
static void TraceDriverless(flecs::entity aEntity, const EntityComponent& aEntityComponent,
                            InterpolationComponent& aInterpolation, int64_t aRenderTick,
                            const char* aStage)
{
    if (!aEntityComponent.IsVehicle || aEntity.has<DriverComponent>())
        return;

    // The first frames are where the crash lives, so they all print. After that it settles
    // into a heartbeat: enough to bracket the moment of death, not enough to drown the log.
    constexpr uint32_t cAlwaysFirst = 12;
    constexpr int64_t cHeartbeatMs = 250;

    const bool early = aInterpolation.TraceCount < cAlwaysFirst;
    if (!early && (aRenderTick - aInterpolation.LastTraceTick) < cHeartbeatMs)
        return;

    ++aInterpolation.TraceCount;
    aInterpolation.LastTraceTick = aRenderTick;

    spdlog::info("[OrphanVehicle] {:x} #{} {} - samples {}, prevTick {}, renderTick {}",
                 aEntityComponent.Id.hash, aInterpolation.TraceCount, aStage,
                 aInterpolation.TimePoints.size(), aInterpolation.PreviousFrame.Tick, aRenderTick);

    /*
     * THE RUNAWAY, SAID ONCE AND LOUDLY.
     *
     * The heartbeat above is working as designed, and that is exactly the problem when
     * reading a crash log: the session before the 2026-09-10 access violation carried ~960
     * identical [OrphanVehicle] lines, and nothing in them said "this is abnormal". A
     * vehicle that never receives a single interpolation sample is not a slow vehicle, it
     * is a vehicle that does not exist on the server the way this client thinks it does -
     * the duplicate-of-your-own-car case (see [VehicleDup] in VehicleSystem.cpp).
     *
     * So the condition gets one WARN, the first time it is unmistakable, naming what to go
     * and look at. One line, because a warning printed 960 times is another heartbeat.
     *
     * Deliberately NOT a bail-out - and the reason is now ONE reason, not two. The crash is
     * not yet understood (the Atlas calls the duplicate-vehicle root "LIKELY", not settled),
     * so changing what the interpolator DOES on this path would be a fix written before its
     * diagnosis. This only makes the diagnosis arrive.
     *
     * The other half of what used to be written here - "this netcode is frozen/reference
     * (docs/MAP.md)" - IS STALE AND HAS BEEN SINCE 2026-09-09, when the freeze was lifted
     * (see the map's "~~NETCODE FROZEN~~ - FREEZE LIFTED" entry; its own stated condition,
     * the server swap, was met, and the swap turned out to be HARDWARE, not a new
     * implementation). Corrected rather than deleted because a stale freeze citation stops
     * the next reader from touching code nothing is actually protecting. Whoever does settle
     * the duplicate-vehicle diagnosis is free to make this bail out; no freeze is in the way.
     */
    constexpr uint32_t cRunawayAt = 40; // ~10s of heartbeat, far past any legitimate stall

    if (!aInterpolation.RunawayLogged && aInterpolation.TraceCount >= cRunawayAt &&
        aInterpolation.TimePoints.empty())
    {
        aInterpolation.RunawayLogged = true;
        spdlog::warn("[OrphanVehicle] {:x} RUNAWAY - {} traces and STILL zero interpolation "
                     "samples (prevTick {} frozen while renderTick {} advances). This vehicle "
                     "has never been told where it is. Look for a [VehicleDup] line naming the "
                     "same spawn, and for a second car of the same model at the same spot: the "
                     "suspected cause is the local player's own car replicated back as a remote "
                     "copy. Atlas: two-player-vehicle-crash-first-session",
                     aEntityComponent.Id.hash, aInterpolation.TraceCount,
                     aInterpolation.PreviousFrame.Tick, aRenderTick);
    }
}

void InterpolateEntity(flecs::entity aEntity, const EntityComponent& aEntityComponent, InterpolationComponent& aInterpolation, float aSimulationDelay, Red::vehicle::IMoveSystem* apMoveSystem)
{
    // Render time, in the integer domain the ticks actually live in.
    //
    // THIS LINE USED TO BE `const float tick = GetTick() - aSimulationDelay;` AND IT WAS
    // THE FREEZE.
    //
    // GetTick() returns milliseconds since the epoch as a uint64 - about 1.787e12. A
    // 32-bit float carries 24 bits of mantissa, so at that magnitude the gap between
    // consecutive representable values is 131072, or roughly 131 SECONDS. Converting the
    // tick to float threw away everything below that. Three consequences, all silent:
    //
    //   1. Subtracting a 100ms simulation delay did nothing whatsoever - the result was
    //      bit-identical to the input, so the interpolation buffer had no delay at all.
    //   2. In the drain loop below, a sample 30ms old and the current render time rounded
    //      to the SAME float, so `sample.Tick <= tick` was true for the whole buffer and
    //      it emptied every single frame.
    //   3. With the buffer always empty, the extrapolation branch computed
    //      `ahead = tick - first.Tick` as exactly 0.0, hit its own `ahead <= 0` guard,
    //      and returned without applying anything. Every frame. Forever.
    //
    // The remote puppet therefore stayed wherever it was last placed - its spawn point -
    // while 30 packets a second arrived, the clocks agreed to within 20ms, and the
    // appearance applied correctly. Everything looked healthy because everything WAS
    // healthy except this arithmetic. Verified against real ticks out of a session log:
    // float(1787286555346) and float(1787286555346 - 100) are the same number.
    //
    // The rule from here on: absolute ticks stay integer, and only DIFFERENCES - which
    // are small - are allowed to become float.
    // Widen the buffer for THIS remote by a bounded margin sized to its own arrival jitter,
    // on top of the session-wide base delay. A jittery connection stops starving its buffer
    // (and dead-reckoning for every observer) while a clean one is untouched, so the worst
    // link in the session no longer sets everyone's visual quality. Only DIFFERENCES become
    // float, per the integer-tick rule above. Bounded so a pathological link cannot run the
    // delay away. Client-only; addresses jitter-driven starvation - a steady high-latency
    // link with near-zero jitter would still need server-sent ping (the flag-day option).
    constexpr float cJitterMargin = 2.f;      // cover ~2x the smoothed jitter
    // Was 200. With the original controller back on 2.5 the body sits exactly on the buffered
    // position, so every millisecond here is visible lag (test.85: "smoother, but the lag is
    // still there"); the 10s stats below say whether 100 starves anybody.
    constexpr float cMaxJitterMargin = 100.f; // never add more than this many ms of delay
    const float jitterExtra = std::clamp(cJitterMargin * aInterpolation.ArrivalJitter, 0.f, cMaxJitterMargin);

    // The buffer must also cover THIS remote's transit plus one arrival gap, or the next sample
    // is still in flight when render time reaches it (InterpolationComponent::AvgTransit). The
    // session base stays the floor, so two players close together on a good link are drawn
    // exactly as before (test.91: transit 20-30 + gap 33 + margin < 65 + margin). A distant
    // player - the server thins updates to 7.5/s past 200m - or a slow link gets the room it
    // needs instead of extrapolating: test.91 measured 236 dry frames in 10s at 8/s, and after
    // test.86 cut the base to 65 a ~100ms link would starve on every frame (Atlas
    // high-ping-vs-interpolation-budget). Smoothed inputs move this gradually, and it is capped.
    constexpr float cMaxDelay = 400.f;
    const float floorDelay = aSimulationDelay + jitterExtra;
    const float neededDelay = aInterpolation.AvgTransit + aInterpolation.AvgInterval + jitterExtra;
    const float delay = std::min(std::max(floorDelay, neededDelay), std::max(cMaxDelay, floorDelay));

    const int64_t now = static_cast<int64_t>(NetworkWorldSystem::GetTick());
    const int64_t renderTick = now - static_cast<int64_t>(delay);

    // The 10s delay/starvation line - see InterpolationComponent::StatsStartTick.
    if (aInterpolation.StatsStartTick == 0)
        aInterpolation.StatsStartTick = now;
    ++aInterpolation.StatsFrames;
    aInterpolation.StatsDelaySum += delay;
    if (now - aInterpolation.StatsStartTick >= 10000 && aInterpolation.StatsFrames > 0)
    {
        spdlog::info("[Interpolation] {} {:x}: drawn {:.0f}ms behind on average (base {:.0f} + jitter margin, jitter now {:.1f}ms; "
                     "transit {:.0f}ms, arrival gap {:.0f}ms) - buffer ran dry on {} of {} frames while moving, {} past the "
                     "guess window; {} sample(s) buffered",
                     aEntityComponent.IsVehicle ? "vehicle" : "puppet", aEntityComponent.Id.hash,
                     aInterpolation.StatsDelaySum / static_cast<float>(aInterpolation.StatsFrames), aSimulationDelay,
                     aInterpolation.ArrivalJitter, aInterpolation.AvgTransit, aInterpolation.AvgInterval,
                     aInterpolation.StatsExtrapolated, aInterpolation.StatsFrames, aInterpolation.StatsStarved,
                     aInterpolation.TimePoints.size());
        aInterpolation.StatsStartTick = now;
        aInterpolation.StatsFrames = 0;
        aInterpolation.StatsExtrapolated = 0;
        aInterpolation.StatsStarved = 0;
        aInterpolation.StatsDelaySum = 0.f;
    }

    TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick, "enter");

    // Advance the segment. Everything that is now behind render time becomes the anchor
    // we interpolate FROM; the first sample still ahead of it is what we interpolate TO.
    //
    // The old loop threw the past samples away entirely and then lerped from the last
    // drawn pose towards the target, which is a chase rather than an interpolation - the
    // fraction covered per frame grew as the target got closer, so every 100ms segment
    // was a small acceleration followed by a jump to the next one.
    while (!aInterpolation.TimePoints.empty() &&
           static_cast<int64_t>(aInterpolation.TimePoints.front().Tick) <= renderTick)
    {
        aInterpolation.PreviousFrame = aInterpolation.TimePoints.front();
        aInterpolation.HasPrevious = true;
        aInterpolation.TimePoints.pop_front();
    }

    // Nothing to work from yet - the puppet has spawned but no movement has arrived.
    if (!aInterpolation.HasPrevious)
        return;

    // The stub gate predates driver puppets and only means anything on the legacy
    // path - player-record entities may never get a stub at all, and this silently
    // freezing them was indistinguishable from every other freeze. Driver puppets
    // skip it; their own gates log.
    //
    // It now SAYS when it freezes something, which it never did before.
    //
    // On 19 Aug two players stood next to each other on foot and neither could see the
    // other move, with 30 packets a second arriving, full appearance applied and the
    // interpolation controller attached. This return was the obvious suspect: the only
    // path producing exactly that and leaving no trace.
    //
    // It was not the cause. With the return removed, a puppet ran twelve seconds of
    // interpolation and the warning below never fired once - so this gate was not being
    // reached. The return is therefore back exactly as it was, and the warning stays,
    // because a gate that freezes a puppet in silence is what made this cost an evening.
    //
    // Logged once per entity. This runs every frame for every remote player, so an
    // unconditional line would be thousands a minute and would bury what it reveals.
    const DriverComponent* const pDriverComponent = FindDriver(aEntity, aEntityComponent);

    if (!pDriverComponent)
    {
        const auto pEntityStubSystem = Red::GetGameSystem<Red::game::IEntityStubSystem>();
        const auto* pStub = pEntityStubSystem->FindStub(aEntityComponent.Id);

        if (!pStub)
        {
            static std::unordered_set<uint32_t> reported;
            if (reported.insert(aEntityComponent.Id.hash).second)
            {
                spdlog::warn("[Interpolation] no entity stub for puppet {:x} - FREEZING here",
                             aEntityComponent.Id.hash);
            }

            // Behaviour restored to stock. Removing this return was a guess that the
            // measurement did not support: on 19 Aug a puppet ran twelve seconds of
            // interpolation with the return removed and the warning above never fired
            // once, which means this gate was not what froze it. The warning stays,
            // because the gate being silent is what made it a suspect for a whole
            // evening in the first place.
            return;
        }
    }

    if (aEntity.has<AttachedComponent>())
    {
        TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick, "exit: attached");
        return;
    }

    const auto& first = aInterpolation.PreviousFrame;

    // Buffer starvation. A dropped or late packet leaves nothing ahead of render time,
    // and simply stopping there reads as a stutter every time the network hiccups.
    // Carrying on along the last known heading for a short while covers the gap; past
    // that the guess is worse than standing still, so it stops.
    if (aInterpolation.TimePoints.empty())
    {
        const float maxExtrapolationMs = aEntityComponent.IsVehicle ? 500.f : 250.f;

        // A difference, so float is safe here - this is milliseconds, not epoch time.
        const float ahead = static_cast<float>(renderTick - static_cast<int64_t>(first.Tick));

        if (first.Velocity > 0.3f)
        {
            ++aInterpolation.StatsExtrapolated;
            if (ahead > maxExtrapolationMs)
                ++aInterpolation.StatsStarved;
        }

        if (ahead <= 0.f || ahead > maxExtrapolationMs)
        {
            TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                            "exit: extrapolation window closed");
            return;
        }

        // Velocity is metres per second and the tick is milliseconds.
        const glm::vec3 heading{-std::sin(first.Rotation.z), std::cos(first.Rotation.z), 0.f};
        const glm::vec3 guessed = first.Position + heading * (first.Velocity * ahead * 0.001f);

        aInterpolation.LastRenderedPosition = guessed;
        aInterpolation.HasLastRenderedPosition = true;
        aInterpolation.WasExtrapolating = true;

        SyncTraceOut(aEntity.id(), renderTick, guessed);

        if (aEntityComponent.IsVehicle)
        {
            const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();
            const auto vehicle = Red::Cast<Red::vehicle::BaseObject>(pSystem->GetEntity(aEntityComponent.Id));
            if (vehicle)
            {
                auto transform = Red::WorldTransform();
                transform.Position = Red::WorldPosition(Red::Vector4{guessed.x, guessed.y, guessed.z, 0.f});
                transform.Orientation = Game::ToRed(glm::quat(first.Rotation));

                static Core::RawFunc<2933986803UL, void (*)(Red::vehicle::BaseObject*, const Red::WorldTransform&, float)> ForceMoveTo;
                const float frameDelta = (aInterpolation.LastRenderTick > 0)
                                             ? static_cast<float>(std::max(
                                                   renderTick - aInterpolation.LastRenderTick, INT64_C(0)))
                                             : 16.f;
                TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                                "extrapolate: about to ForceMoveTo");
                ForceMoveTo(vehicle, transform, frameDelta);
                TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                                "extrapolate: ForceMoveTo survived");
                    aInterpolation.LastRenderTick = renderTick;
            }
        }
        else if (const auto* pDriver = pDriverComponent)
        {
            const float frameDelta = (aInterpolation.LastRenderTick > 0)
                                         ? static_cast<float>(std::max(
                                               renderTick - aInterpolation.LastRenderTick, INT64_C(0)))
                                         : 16.f;
            DriveEntity(*pDriver, aEntityComponent, guessed, first.Rotation.z, first.Velocity,
                        first.Locomotion, frameDelta);
            aInterpolation.LastRenderTick = renderTick;
        }
        else if (aEntityComponent.Controller)
        {
            const auto pos = Red::Vector4{guessed.x, guessed.y, guessed.z, 0.f};
            aEntityComponent.Controller->SetTransform(pos, first.Rotation.z, first.Velocity, first.Locomotion);
        }
        return;
    }

    const auto& second = aInterpolation.TimePoints.front();

    // Where render time sits between the two samples, 0..1.
    // Both of these are differences between two ticks - tens of milliseconds - so they are
    // safe in float. Subtracting in the integer domain FIRST is the whole point: taking
    // float(second.Tick) - float(first.Tick) rounded both to the same value and produced a
    // delta of zero, which pinned ratio at 0 and left every segment sitting on its first
    // sample even when the buffer did have something to interpolate towards.
    auto ratio = 0.f;
    const auto tickDelta =
        static_cast<float>(static_cast<int64_t>(second.Tick) - static_cast<int64_t>(first.Tick));
    if (tickDelta > 0.f)
    {
        ratio = static_cast<float>(renderTick - static_cast<int64_t>(first.Tick)) / tickDelta;
        ratio = std::clamp(ratio, 0.f, 1.f);
    }

    glm::vec3 position{Lerp(first.Position, second.Position, ratio)};

    if (aInterpolation.WasExtrapolating &&
        aInterpolation.HasLastRenderedPosition)
    {
        const int64_t recoveryMs = aEntityComponent.IsVehicle ? 150 : 300;

        if (aInterpolation.RecoveryStartTick == 0)
        {
            aInterpolation.RecoveryFromPosition = aInterpolation.LastRenderedPosition;
            aInterpolation.RecoveryStartTick = renderTick;
        }

        const auto recoveryElapsed = renderTick - aInterpolation.RecoveryStartTick;
        const auto recoveryRatio = std::clamp(
            static_cast<float>(recoveryElapsed) / static_cast<float>(recoveryMs), 0.f, 1.f);
        position = Lerp(aInterpolation.RecoveryFromPosition, position, recoveryRatio);

        if (recoveryRatio >= 1.f)
        {
            aInterpolation.WasExtrapolating = false;
            aInterpolation.RecoveryStartTick = 0;
        }
    }

    if (aInterpolation.RecoveryStartTick != 0 &&
        aInterpolation.HasLastRenderedPosition)
    {
        const auto frameDelta = aInterpolation.LastRenderTick > 0
                                    ? std::max(renderTick - aInterpolation.LastRenderTick, INT64_C(1))
                                    : INT64_C(16);
        const auto maxStep = std::max(0.25f, second.Velocity * static_cast<float>(frameDelta) * 0.001f * 3.f);
        const auto correction = position - aInterpolation.LastRenderedPosition;
        const auto correctionDistance = glm::length(correction);
        if (correctionDistance > maxStep)
            position = aInterpolation.LastRenderedPosition + correction * (maxStep / correctionDistance);
    }

    aInterpolation.LastRenderedPosition = position;
    aInterpolation.HasLastRenderedPosition = true;

    SyncTraceOut(aEntity.id(), renderTick, position);

    if (aEntityComponent.IsVehicle)
    {
        const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();
        const auto vehicle = Red::Cast<Red::vehicle::BaseObject>(pSystem->GetEntity(aEntityComponent.Id));
        if (vehicle)
        {
            const auto deltaAngleX{DeltaAngle(first.Rotation.x, second.Rotation.x, true) * ratio};
            const auto directionX = Mod(first.Rotation.x + deltaAngleX, 2.f * static_cast<float>(Pi));

            const auto deltaAngleY{DeltaAngle(first.Rotation.y, second.Rotation.y, true) * ratio};
            const auto directionY = Mod(first.Rotation.y + deltaAngleY, 2.f * static_cast<float>(Pi));

            const auto deltaAngleZ{DeltaAngle(first.Rotation.z, second.Rotation.z, true) * ratio};
            const auto directionZ = Mod(first.Rotation.z + deltaAngleZ, 2.f * static_cast<float>(Pi));

            const auto rot = glm::vec3(directionX, directionY, directionZ);

            auto transform = Red::WorldTransform();
            transform.Position = Red::WorldPosition(Red::Vector4{position.x, position.y, position.z, 0.f});
            transform.Orientation = Game::ToRed(glm::quat(rot));

            static Core::RawFunc<2933986803UL, void (*)(Red::vehicle::BaseObject*, const Red::WorldTransform&, float)> ForceMoveTo;
            static Core::RawFunc<457775029UL, void (*)(Red::vehicle::BaseObject*, const Red::WorldTransform&, bool)> ForceTransform;
            static Core::RawFunc<2592348558UL, void (*)(Red::vehicle::BaseObject*, uint32_t, bool)> EnablePhysics;

            TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                            "interpolate: about to SetSimpleMovement");
            SetSimpleMovement(apMoveSystem, aEntityComponent.Id, true);

            // modeled after DriveToPoint::OnUpdate_Internal, 3713079867
            if ((vehicle->physicsState & 0x100) == 0)
            {
                TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                                "interpolate: about to EnablePhysics");
                EnablePhysics(vehicle, 0x100, false);
            }

            // How long this move should take: the time since we last drew, not the time
            // since the last network sample. PreviousFrame used to be rewritten every
            // frame so the two were the same number; now that it holds a real sample,
            // the frame delta has to be tracked on its own.
            const float frameDelta = (aInterpolation.LastRenderTick > 0)
                                         ? static_cast<float>(std::max(
                                               renderTick - aInterpolation.LastRenderTick, INT64_C(0)))
                                         : 16.f;

            TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                            "interpolate: about to ForceMoveTo");
            ForceMoveTo(vehicle, transform, frameDelta);
            TraceDriverless(aEntity, aEntityComponent, aInterpolation, renderTick,
                            "interpolate: ForceMoveTo survived");
            //ForceTransform(vehicle, transform, true);
        }
    }
    else
    {
        const auto speed{Lerp(first.Velocity, second.Velocity, ratio)};
        const auto deltaAngle{DeltaAngle(first.Rotation.z, second.Rotation.z, true) * ratio};
        const auto direction = Mod(first.Rotation.z + deltaAngle, 2.f * static_cast<float>(Pi));

        if (const auto* pDriver = pDriverComponent)
        {
            // Driver path FIRST - it outranks any controller a hook race may have
            // attached before the suppressor registered this puppet as driver-owned.
            const float frameDelta = (aInterpolation.LastRenderTick > 0)
                                         ? static_cast<float>(std::max(
                                               renderTick - aInterpolation.LastRenderTick, INT64_C(0)))
                                         : 16.f;
            // The band state comes from the sample AHEAD - it is where the mover is
            // heading, and it is the fresher of the two.
            DriveEntity(*pDriver, aEntityComponent, position, direction, speed, second.Locomotion, frameDelta);
        }
        else if (aEntityComponent.Controller)
        {
            // Legacy path: the engine-attached controller (NPC-record puppets).
            const auto pos = Red::Vector4{position.x, position.y, position.z, 0.f};
            aEntityComponent.Controller->SetTransform(pos, direction, speed, second.Locomotion);
        }
        else
        {
            // Movement is arriving and there is nothing to hand it to. This is exactly how a
            // remote player stands still while 30 packets a second come in, and it used to
            // say nothing. Once per entity - this runs every frame.
            //
            // Not for a puppet registered as a driver: its DriverComponent is set by a deferred
            // command and can land a frame after EntityComponent, so it passes through here
            // once on its way to the driver path. test.77 printed this for exactly that frame
            // and it read as the cause.
            static std::unordered_set<uint64_t> reported;
            if (!App::PuppetRegistry::IsDriver(aEntityComponent.Id.hash) &&
                reported.insert(aEntityComponent.Id.hash).second)
                spdlog::warn("[Interpolation] puppet {:x} has movement but no controller - the idle hook never "
                             "attached one, so it will not move", aEntityComponent.Id.hash);
        }
    }

    aInterpolation.LastRenderTick = renderTick;
}

void InterpolationSystem::OnWorldAttached(RED4ext::world::RuntimeScene* aScene)
{
    spdlog::info("[InterpolationSystem] OnWorldAttached");

    // The OnAdd observer that used to live here is gone. InterpolationComponent is now
    // added explicitly wherever EntityComponent is, which is only two places.
    //
    // What it was: observer<EntityComponent>().event(flecs::OnAdd) whose callback did
    // aEntity.add<InterpolationComponent>() - a structural change performed DURING OnAdd
    // dispatch, which moves the entity to a new archetype while flecs is still notifying
    // about the previous one.
    //
    // Why it was removed, on 27 August, while hunting a crash inside
    // flecs_stack_restore_cursor: it was the only remaining path in the client that
    // mutated during observer dispatch, and one of its two triggers runs UNDEFERRED.
    // VehicleSystem::OnVehicleReady is an RTTI_METHOD called from redscript, not from a
    // system, so ecs_emplace_id there takes its immediate branch - which ends with
    // flecs_defer_end(), flushing the command queue and dispatching this observer inline,
    // whereupon the callback made a further structural change. flecs's own error text in
    // that function warns about modifying components inside an OnAdd(T) observer.
    //
    // Adding it at the two emplace sites is equivalent and has none of that: no observer
    // iterator, no cursor, no mutation mid-dispatch. NetworkWorldSystem.cpp already did
    // exactly this for its own spawn path, so this makes the three sites consistent.
    //
    // NOT yet proven to be the crash. It is the last candidate standing after the page
    // and worker iterator paths, manual fini, the .run() leak and ten others were ruled
    // out with source evidence. If the crash survives this, instrument cursor
    // create/restore with a generation counter - and do NOT use FLECS_DEBUG, which
    // changes ecs_stack_cursor_t's layout.

    m_ready = true;
}

void InterpolationSystem::OnAfterWorldDetach()
{
    spdlog::info("[InterpolationSystem] OnAfterWorldDetach");

    m_ready = false;
}

void InterpolationSystem::OnConnected()
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    // How far behind real time remote players are drawn: one and a half send intervals, so the
    // next sample is normally already here, plus 15ms of slack - 65ms at the 30/s the servers
    // run. It was 50 + 1.5 intervals = 100ms, and with the original controller drawing exactly
    // this position that whole buffer reads as lag (test.85). Per-remote jitter still widens it
    // (InterpolateEntity), and the 10s [Interpolation] line says if 65 starves anyone.
    const auto updateRate = std::max(1u, pNetworkService->GetServerSettings().get_update_rate());
    const float cSimulationDelay = 15.f + 1.5f * (1000.f / static_cast<float>(updateRate));
    spdlog::info("[InterpolationSystem] drawing remote players {:.0f}ms behind at {}/s (plus up to 100ms per-remote jitter margin)",
                 cSimulationDelay, updateRate);

    const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();
    const auto pMoveSystem = Red::GetGameSystem<RED4ext::vehicle::IMoveSystem>();

    // Called again from NetworkWorldSystem::OnWorldAttached when a world loads under a live
    // connection (see there), so never stack a second interpolator on a first.
    if (m_interpolator)
        m_interpolator.destruct();

    spdlog::info("[InterpolationSystem] interpolator started");

    m_interpolator = pSystem->system<const EntityComponent, InterpolationComponent>().each(
        [cSimulationDelay, pMoveSystem](flecs::entity aEntity, const EntityComponent& aEntityComponent, InterpolationComponent& aInterpolation)
        {
            InterpolateEntity(aEntity, aEntityComponent, aInterpolation, cSimulationDelay, pMoveSystem);
        });
}

void InterpolationSystem::OnDisconnected()
{
    if (m_interpolator)
        m_interpolator.destruct();
}

void InterpolationSystem::HandleNotifyEntityMove(const PacketEvent<server::NotifyEntityMove>& aMessage)
{
    const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();
    const auto entity = pSystem->GetEntityByServerId(aMessage.get_id());

    const glm::vec3 position{aMessage.get_position().get_x(), aMessage.get_position().get_y(), aMessage.get_position().get_z()};
    glm::vec3 rotation{0.f, 0.f, 0.f};

    if (aMessage.has_full_rotation())
        rotation = {aMessage.get_full_rotation().get_x(), aMessage.get_full_rotation().get_y(), aMessage.get_full_rotation().get_z()};
    else
        rotation = {0.f, 0.f, aMessage.get_rotation()};

    // Movement for an id nothing is registered under.
    //
    // The sixth silent return of the evening, and the last one on this path that could
    // produce a frozen puppet while every log looks healthy: packets arrive at 30/s, the
    // link is perfect, and every single one is dropped here because the id in the movement
    // message does not match the id anything was spawned under.
    //
    // THE WARNING USED TO SAY "this is a frozen remote player" AND THAT WAS WRONG - it cost
    // a real investigation. Server ids are a SINGLE FLAT NAMESPACE shared by every network
    // object (GetEntityByServerId is literally flecs::entity(*this, aServerId), so the
    // server id IS the entity id), and there is no kind tag to consult before the entity
    // exists. On 2026-09-04 every id this fired for turned out to be a VEHICLE, each one
    // followed moments later by "OnVehicleReady: mounting queued character ... into vehicle
    // N" - movement simply arrived before the spawn did, and the puppet system was innocent.
    // Diagnosing that as a frozen player sent someone into PuppetDriver and the appearance
    // path for an ordering race in the vehicle path.
    //
    // So it now reports what it actually knows and names the two candidates, in the order
    // they have actually occurred. Logged once per unknown id rather than 30 times a second,
    // so a mismatch is legible rather than a wall.
    if (!entity)
    {
        static std::unordered_set<uint64_t> reportedUnknown;

        if (reportedUnknown.insert(aMessage.get_id()).second)
        {
            spdlog::warn("[Interpolation] movement for id {} but nothing is registered under it - "
                         "the object is not spawned (yet). Ids are one namespace for players AND "
                         "vehicles, so this is NOT necessarily a player: look for a following "
                         "'OnVehicleReady' for id {} (an ordering race, harmless and self-correcting) "
                         "before suspecting a dropped character spawn (check for a '[Spawn]' line "
                         "for the same id, which is the case that leaves somebody frozen).",
                         aMessage.get_id(), aMessage.get_id());
        }

        return;
    }

    // Tick 0 is not a timestamp - it means "this player has not moved yet".
    //
    // MovementComponent::Tick is uninitialised on the server and only ever assigned when a
    // movement message arrives (Level.cpp). Between spawning and taking their first step, a
    // player is therefore replicated with Tick = 0, and that sample reaches everybody who
    // can see them.
    //
    // Downstream it is catastrophic rather than merely wrong. Our clock is milliseconds
    // since the epoch - about 1.787e12 - so a zero tick is a sample roughly fifty-seven
    // YEARS in the past. It anchors the interpolation buffer there, every subsequent real
    // sample is newer by an amount no smoothing can absorb, and the puppet stays where it
    // spawned. Kozzi's log shows exactly this: "their tick 0 ... DIFFERENT CLOCKS - this is
    // the freeze" on the first sample, then "same clock - fine" on every one after, and a
    // remote player who never appeared to move or to get into a car.
    //
    // Dropped rather than clamped. There is genuinely nothing to interpolate towards for
    // somebody who has not moved - they are already drawn at their spawn point - and the
    // first real sample arrives the moment they do.
    if (aMessage.get_tick() == 0)
        return;

    // Is the sender's clock the same clock we interpolate against?
    //
    // This is the one difference between a real remote player and the test dummy that has
    // never been eliminated. The dummy borrows the LOCAL player's tick, so its samples
    // always land just ahead of render time - and it walks perfectly. A real player stamps
    // packets with THEIR OWN SynchronizedClock.
    //
    // Both clocks track the server's, so in theory they agree within half a ping. If they
    // do not - if one client's clock never synchronised, or drifted - every sample from
    // that player is either permanently in the future (never played, puppet frozen at its
    // spawn point) or permanently in the past (popped instantly, buffer always empty,
    // puppet frozen at the last sample). Both look exactly like "remote players do not
    // move", which is what has been chased all evening.
    //
    // Logged once per entity, with the numbers rather than a verdict, because a guess
    // about which side is wrong is what has cost this the most time.
    {
        static std::unordered_set<uint64_t> reportedClocks;

        if (reportedClocks.insert(aMessage.get_id()).second)
        {
            const auto ours = NetworkWorldSystem::GetTick();
            const auto theirs = aMessage.get_tick();
            const auto delta = static_cast<int64_t>(theirs) - static_cast<int64_t>(ours);

            spdlog::info("[Clock] remote {} first sample: their tick {}, our tick {}, delta {}ms "
                         "({})",
                         aMessage.get_id(), theirs, ours, delta,
                         std::abs(delta) < 1000 ? "same clock - fine"
                                                : "DIFFERENT CLOCKS - this is the freeze");
        }
    }

    auto* pInterpolation = entity.get_mut<InterpolationComponent>();

    // get_mut returns NULL when the entity does not have the component yet, and this was
    // dereferenced unconditionally.
    //
    // InterpolationComponent is added by an observer on EntityComponent, which is only
    // attached once the promotion poll runs - up to 200ms after the puppet spawns. A real
    // player is sending movement the entire time, so their first update reliably lands
    // inside that window and dereferenced a null pointer: an access violation with no
    // crash report, a few milliseconds after the spawn completed.
    //
    // It never reproduced with a fabricated test player because those never move.
    if (!pInterpolation)
        return;

    const auto& settings = Core::Container::Get<NetworkService>()->GetServerSettings();
    const auto* pEntityComponent = entity.get<EntityComponent>();
    const bool isVehicle = pEntityComponent && pEntityComponent->IsVehicle;
    const auto cellSize = settings.get_cell_size();
    const auto expectedCellX = cellSize
                                   ? static_cast<int32_t>(std::floor(position.x / static_cast<float>(cellSize)))
                                   : 0;
    const auto expectedCellY = cellSize
                                   ? static_cast<int32_t>(std::floor(position.y / static_cast<float>(cellSize)))
                                   : 0;

    if (settings.get_cell_size() == 0 ||
        aMessage.get_world_revision() != 1 ||
        aMessage.get_cell_x() != expectedCellX ||
        aMessage.get_cell_y() != expectedCellY)
    {
        spdlog::warn("[Interpolation] dropped map-invalid snapshot for {}: revision {}, cell ({}, {}), expected ({}, {})",
                     aMessage.get_id(), aMessage.get_world_revision(),
                     aMessage.get_cell_x(), aMessage.get_cell_y(), expectedCellX, expectedCellY);
        return;
    }

    if (pInterpolation->HasSequence &&
        aMessage.get_sequence() <= pInterpolation->LastSequence)
        return;

    if (isVehicle && pInterpolation->HasAuthorityEpoch &&
        aMessage.get_authority_epoch() < pInterpolation->LastAuthorityEpoch)
        return;

    // Drop anything that arrives out of order. The buffer is usually non-empty so its
    // last sample is the newest thing we hold, but once it drains the newest thing we
    // hold is the anchor - and without that second check a late packet could reopen a
    // segment we have already walked past and drag the puppet backwards.
    if (!pInterpolation->TimePoints.empty())
    {
        if (pInterpolation->TimePoints.back().Tick > aMessage.get_tick())
            return;
    }
    else if (pInterpolation->HasPrevious && pInterpolation->PreviousFrame.Tick > aMessage.get_tick())
    {
        return;
    }

    pInterpolation->TimePoints.push_back(InterpolationComponent::Timepoint{
        position, rotation, aMessage.get_speed(), aMessage.get_tick(),
        aMessage.get_cell_x(), aMessage.get_cell_y(), aMessage.get_sequence(),
        aMessage.get_authority_epoch(), aMessage.get_correction(),
        aMessage.get_locomotion(), aMessage.get_upper_body()});
    pInterpolation->LastSequence = aMessage.get_sequence();
    pInterpolation->HasSequence = true;
    if (isVehicle)
    {
        pInterpolation->LastAuthorityEpoch = aMessage.get_authority_epoch();
        pInterpolation->HasAuthorityEpoch = true;
    }

    // Arrival-jitter estimate for the per-remote adaptive interpolation margin (see
    // InterpolationComponent). transit is the sample's age at arrival on the shared render
    // clock; only its frame-to-frame change feeds the estimate, so the clock offset cancels.
    const int64_t transit = static_cast<int64_t>(NetworkWorldSystem::GetTick()) -
                            static_cast<int64_t>(aMessage.get_tick());
    if (pInterpolation->HasTransit)
    {
        const int64_t diff = transit - pInterpolation->LastTransit;
        const float d = static_cast<float>(diff < 0 ? -diff : diff);
        pInterpolation->ArrivalJitter += (d - pInterpolation->ArrivalJitter) / 16.f;
    }
    pInterpolation->LastTransit = transit;
    pInterpolation->HasTransit = true;

    // Absolute transit and the arrival gap, smoothed - the two sizes the buffer has to cover
    // (InterpolationComponent::AvgTransit). A negative transit is clock disagreement, never a
    // sample from the future, so it counts as zero. Gaps of 500ms or more are pauses, not a rate.
    {
        const float transitMs = static_cast<float>(std::max<int64_t>(transit, 0));
        pInterpolation->AvgTransit = pInterpolation->AvgTransit == 0.f
                                         ? transitMs
                                         : pInterpolation->AvgTransit + (transitMs - pInterpolation->AvgTransit) / 16.f;

        const auto arrived = static_cast<int64_t>(NetworkWorldSystem::GetTick());
        if (pInterpolation->LastArrivalTick != 0)
        {
            const int64_t gap = arrived - pInterpolation->LastArrivalTick;
            // Zero is real - two packets handled in one frame - and leaving it out would bias the
            // mean gap, and so the buffer, upward.
            if (gap >= 0 && gap < 500)
            {
                const float gapMs = static_cast<float>(gap);
                pInterpolation->AvgInterval = pInterpolation->AvgInterval == 0.f
                                                  ? gapMs
                                                  : pInterpolation->AvgInterval + (gapMs - pInterpolation->AvgInterval) / 16.f;
            }
        }
        pInterpolation->LastArrivalTick = arrived;
    }

    if (Settings::Get().syncTrace)
    {
        const auto* pEntityComponent = entity.get<EntityComponent>();
        SyncTraceIn(aMessage.get_id(), aMessage.get_tick(), position, rotation,
                    aMessage.get_speed(), pEntityComponent && pEntityComponent->IsVehicle,
                    aMessage.get_world_revision(), aMessage.get_cell_x(), aMessage.get_cell_y(),
                    aMessage.get_sequence(), aMessage.get_authority_epoch(),
                    aMessage.get_correction());
    }
}

static Core::RawFunc<4018412273UL, float (*)(Red::move::Component*, MultiMovementController*)> AttachController;

void (*RealIdleController_SetAnimation)(Game::Controller*, AnimationData&);
void HookIdleController_SetAnimation(Game::Controller* apController, AnimationData& data)
{
    // Proof of life, once. On 2.5 two players stood side by side and neither moved, and no
    // line in either log said whether this hook ran at all - so "the hook never fires" and
    // "the hook fires but never matches our puppet" were indistinguishable.
    static std::atomic_bool s_firedLogged{false};
    if (!s_firedLogged.exchange(true))
        spdlog::info("[Interpolation] idle-controller hook is firing");

    auto* pMoveComponent = apController->MoveComponent;

    // The owner through the SDK's IComponent::owner, which the 2.5 headers assert at 0x50,
    // not the hand offset Game::EntityPtr (0x90) that was read off 2.31 and is past the end
    // of IComponent on 2.5. A wrong owner here means no puppet ever matches the registry
    // below, no multi controller is ever attached, and remote players stand still.
    auto* pEntity = pMoveComponent ? pMoveComponent->owner : nullptr;
    if (const auto pOwner = Red::Cast<Red::GameObject>(pEntity))
    {
        // This hook runs on the game's ANIMATION thread. Reading pOwner->tags here
        // walks a heap DynArray on an entity the main thread may still be building,
        // which raced and crashed the game shortly after a remote player spawned.
        // PuppetRegistry only touches the entity's 64-bit id.
        if (App::PuppetRegistry::Contains(pOwner->id.hash))
        {
            // Driver puppets are moved and animated by the PuppetDriver from the main
            // thread. This hook attaching its legacy controller to them OUTRANKED the
            // driver (interpolation preferred a non-null Controller) and froze every
            // driver puppet solid - the 2026-08-19 live failure. Total silence for
            // them: no attach, and no vanilla idle writes either.
            //
            // Except off 2.31. There no PuppetDriver writes animation - the body is steered by
            // AI move commands and has to be animated by the engine like any other NPC, and
            // silencing its vanilla idle left it with no idle pose from anyone. test.80: a body
            // the AI walked within 2m of each player for 30s, and neither player ever saw it.
            if (App::PuppetRegistry::IsDriver(pOwner->id.hash))
            {
                if (!IsGame231Layout())
                    RealIdleController_SetAnimation(apController, data);
                return;
            }

            // A vehicle exit rebuilds this puppet's components over the next several
            // frames, and the engine hands it a fresh idle controller mid-teardown.
            // Attaching ours into that window killed the observing client on
            // 2026-08-20 (log ends 2s after the attach line below, 16s before the
            // connection died). While the exit is being digested, the vanilla idle
            // runs instead - engine code on an engine controller - and the multi
            // controller re-attaches on the first frame after the grace lapses.
            if (App::PuppetRegistry::InExitGrace(pOwner->id.hash))
            {
                RealIdleController_SetAnimation(apController, data);
                return;
            }

            if (apController->m_type == MultiMovementController::kMulti)
                return;

            // Reaching here means the engine handed this puppet a FRESH idle controller.
            // At spawn that is expected (it is how the multi controller gets attached);
            // any later sighting means the engine tore our controller off - the vehicle
            // mount pipeline is the suspect - and this timestamp against the mount line
            // in the log is the evidence.
            spdlog::info("[Interpolation] idle controller (re)entered for puppet {:x} - attaching multi controller", pOwner->id.hash);

            // The kMulti guard above is evaluated on the ANIMATION thread while the attach
            // below happens later on the MAIN thread, so every animation frame in that gap
            // queues another attach for the same move component. Harmless - the second one
            // finds the controller already multi - but it is why the same entity shows up
            // several times in a row in the logs.
            // ONLY the id crosses the thread boundary. This lambda used to capture the
            // animation thread's raw component pointer and attach through it later on
            // the main thread - but the engine rebuilds a puppet's components during a
            // vehicle mount, in exactly the window where mounts tear our controller off
            // and queue this re-attach. Attaching through the freed pointer was a
            // use-after-free with no log line: the observing client died seconds after
            // a remote car materialized with its driver, twice, on the faster machine
            // only. Everything is re-resolved from the id once we are ON the main
            // thread, where the entity cannot be rebuilt out from under us.
            ThreadService::RunInMainThread([id = pOwner->id]
            {
                const auto pSystem = Red::GetGameSystem<NetworkWorldSystem>();

                // This body runs DEFERRED, and nothing cancels it. ThreadService::Drain
                // runs on every OnGameUpdate with no world-state test and nothing empties
                // the queue on world detach, so an attach queued from the animation thread
                // can land after the player disconnected or went back to the menu - the
                // same transition that makes OnBeforeWorldDetach destruct the flecs systems
                // below. Every other GetGameSystem call in this file sits inside a message
                // handler or a system tick, where a live world is a precondition; this one
                // has no such guarantee, which is why it gets the check and they do not.
                if (!pSystem)
                {
                    spdlog::warn("[Interpolation] puppet {:x} controller attach ran with no world system - "
                                 "the world went away between the hook and the main thread; skipped", id.hash);
                    return;
                }

                // FORGET THE OLD CONTROLLER FIRST, before anything can return early.
                //
                // Getting here is positive proof that the engine installed a controller of
                // its OWN on this puppet - the `m_type == kMulti` test above failed, which
                // it only can when ours is no longer the one in the slot. From that instant
                // the raw `Controller` pointer sitting in EntityComponent/SpawningComponent
                // names an object we no longer own and that the engine is free to have
                // destroyed, and the interpolator writes through it UNCONDITIONALLY on the
                // non-null test alone (`aEntityComponent.Controller->SetTransform(...)`,
                // twice in Interpolate). A stale pointer there is not a null dereference
                // that dies loudly - it is a four-field write into freed heap, every frame,
                // for as long as movement keeps arriving.
                //
                // The window is not a few frames either. Both early returns below - the
                // puppet vanished, and the puppet has no move component right now - leave
                // WITHOUT attaching anything, and the vehicle mount pipeline is exactly
                // what rebuilds a puppet's components, i.e. the thing that produces "no
                // move component right now". Before this, those two paths left the old
                // pointer in place permanently and the interpolator kept scribbling through
                // it for the rest of the session. That is the shape of the remote-vehicle
                // MOUNT crash: a corrupted heap object whose vtable or function pointer is
                // called later, which is why the faulting RIP lands on a heap address
                // instead of in any module.
                //
                // Clearing costs nothing when everything is healthy: the attach below sets
                // it again a few lines down, and a controller the engine has torn off could
                // not move the puppet anyway. When the attach does NOT happen, the puppet
                // now stands still and says so ("has movement but no controller") instead
                // of corrupting memory quietly.
                const auto forgetController = [&]
                {
                    const auto entityQuery = pSystem->query<const EntityComponent>();
                    if (auto stale = entityQuery.find([id](const EntityComponent& c) { return c.Id == id; }))
                    {
                        stale.get_mut<EntityComponent>()->Controller = nullptr;
                        return;
                    }

                    const auto spawnQuery = pSystem->query<const SpawningComponent>();
                    if (auto stale = spawnQuery.find([id](const SpawningComponent& c) { return c.Id == id; }))
                        stale.get_mut<SpawningComponent>()->Controller = nullptr;
                };
                forgetController();

                const auto entityHandle = pSystem->GetEntity(id);
                if (!entityHandle)
                {
                    spdlog::warn("[Interpolation] puppet {:x} vanished before its controller attach - skipped", id.hash);
                    return;
                }

                Red::Handle<Red::move::Component> moveComponent;
                for (const auto& component : entityHandle->componentsStorage.components)
                {
                    if (auto casted = Red::Cast<Red::move::Component>(component))
                    {
                        moveComponent = casted;
                        break;
                    }
                }

                if (!moveComponent)
                {
                    spdlog::warn("[Interpolation] puppet {:x} has no move component right now - attach skipped", id.hash);
                    return;
                }

                const auto entityQuery = pSystem->query<const EntityComponent>();
                auto flecsEntity = entityQuery.find([id](const EntityComponent& component) { return component.Id == id; });

                auto* pController = Red::Memory::New<MultiMovementController>();

                AttachController(moveComponent.instance, pController);

                if (flecsEntity)
                {
                    flecsEntity.get_mut<EntityComponent>()->Controller = pController;
                }
                else
                {
                    const auto spawnQuery = pSystem->query<const SpawningComponent>();
                    flecsEntity = spawnQuery.find([id](const SpawningComponent& component) { return component.Id == id; });
                    if (flecsEntity)
                    {
                        flecsEntity.get_mut<SpawningComponent>()->Controller = pController;
                    }
                }
            });

            return;
        }
    }

    RealIdleController_SetAnimation(apController, data);
}


void InterpolationSystem::OnInitialize(const RED4ext::JobHandle& aJob)
{
    // Checked, not assumed. If this does not attach, no remote player can ever move - and
    // the return value used to be thrown away, so that failure was silent.
    if (!Hook<Game::IdleController_SetAnimation>(&HookIdleController_SetAnimation, &RealIdleController_SetAnimation))
        spdlog::error("[Interpolation] idle-controller hook FAILED to attach - remote players will not move "
                      "(Game::IdleController_SetAnimation did not resolve on this game version)");
    else
        spdlog::info("[Interpolation] idle-controller hook attached");

    const auto pNetworkService = Core::Container::Get<NetworkService>();
    pNetworkService->RegisterHandler<&InterpolationSystem::HandleNotifyEntityMove>(this);
}
