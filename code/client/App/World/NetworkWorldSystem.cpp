#include "NetworkWorldSystem.h"

// For routing flecs's own allocations onto our allocator - see OnInitialize.
#include <mimalloc.h>

// For the crash/terminate reporting in OnInitialize.
#include <set>
#include <mutex>
#include <atomic>
#include <csignal>
#include <exception>
#include <cstdlib>

#include <App/Settings.h>

#include "App/Network/NetworkService.h"
#include "RED4ext/Scripting/Natives/Generated/game/Puppet.hpp"
#include "RED4ext/Scripting/Natives/Generated/vehicle/BaseObject.hpp"
#include "RED4ext/Scripting/Natives/gameIEntityStubSystem.hpp"
#include "RED4ext/Scripting/Natives/Generated/game/EntityStubComponentPS.hpp"
#include <RED4ext/Scripting/Natives/Generated/game/mounting/MountingFacility.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/mounting/MountingInfo.hpp>
#include <RED4ext/Scripting/Natives/Generated/vehicle/MoveSystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/TimeSystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/world/WeatherScriptInterface.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/BlackboardSystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/bb/AllScriptDefinitions.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/bb/ScriptDefinition.hpp>

#include "App/Components/EntityComponent.h"
#include "App/Components/SpawningComponent.h"
#include "App/Components/InterpolationComponent.h"
#include "App/Components/DriverComponent.h"
#include "App/World/PuppetRegistry.h"
#include "App/World/ServerIdRegistry.h"
#include "App/World/FlecsThread.h"
#include "Game/Utils.h"
#include "Game/CharacterCustomizationSystem.h"

#include "ChatSystem.h"

static uint64_t GTick = 0;

uint64_t NetworkWorldSystem::GetTick()
{
    return GTick;
}

NetworkWorldSystem::NetworkWorldSystem()
{
    set_entity_range(10'000'000, 20'000'000);
}

bool NetworkWorldSystem::Spawn(uint64_t aServerId, const Red::Vector4& aPosition, const Red::Quaternion& aRotation, const Red::DynArray<Red::TweakDBID>& aEquipment, const Vector<uint8_t> aCcstate, bool aIsMale, const std::string& acUsername, const std::string& acRecord)
{
    // Not ready is a WHEN problem, not a whether problem. The server front-loads
    // everyone already online the moment we join, which can beat the world attach -
    // dropping those spawns meant whoever was online first simply never existed for
    // the person loading in. Queue them; OnWorldAttached replays the queue.
    if (!m_ready)
    {
        spdlog::info("[Spawn] remote id {} arrived before the world was ready - queued", aServerId);
        m_pendingSpawns.push_back({aServerId, aPosition, aRotation, aEquipment, aCcstate, aIsMale, acUsername, acRecord});
        return true;
    }

    // A spawn for an id we already track replaces the old puppet instead of standing a
    // second copy next to it. Reconnects re-announce, and a missed unload in between
    // used to leave a frozen duplicate behind forever.
    if (GetEntityByServerId(aServerId))
    {
        spdlog::info("[Spawn] remote id {} already has a puppet - replacing it", aServerId);
        DeSpawn(aServerId);
    }

    const auto handle = Red::GetGameSystem<NetworkWorldSystem>();
    Red::EntityID id;
    Red::ScriptGameInstance game;

    spdlog::info("[Spawn] remote id {} - ccstate {} bytes, {} equipment item(s)", aServerId, aCcstate.size(),
                 aEquipment.Size());

    if (!m_pCreatePuppet)
    {
        spdlog::error("[Spawn] CreatePuppet script function was never resolved - aborting");
        return false;
    }

    // Body gender is SERVER-GRANTED, carried on the spawn message next to the name.
    // It used to be re-derived here by parsing the appearance blob, with a silent
    // fall-back to male - and a parse hiccup spawned a female character as the male
    // mannequin (live, 2026-08-21). The blob still travels for the appearance system;
    // it just no longer gets a vote on which body to build.
    const bool isBodyGenderMale = aIsMale;

    if (aCcstate.empty() && acRecord.empty())
    {
        spdlog::warn("[Spawn] remote player sent no ccstate - spawning with default appearance");
    }

    // A server-declared NPC names its exact record; players get the configured puppet
    // record for their body gender.
    const std::string record = !acRecord.empty()
        ? acRecord
        : std::string((isBodyGenderMale ? Settings::Get().puppetRecordMale : Settings::Get().puppetRecordFemale).c_str());

    if (!Red::CallFunction(handle, m_pCreatePuppet, id, aPosition, aRotation, isBodyGenderMale,
                                           Red::CString(record.c_str())))
    {
        spdlog::error("[Spawn] CreatePuppet call failed for remote id {}", aServerId);
        return false;
    }

    auto apprSystem = Red::GetGameSystem<NetworkWorldSystem>()->GetAppearanceSystem();
    apprSystem->AddEntity(id, aEquipment, aCcstate);

    // Recorded BEFORE ApplyAppearance runs, since that is what reads it back to set the
    // nameplate. Doing it afterwards leaves the puppet named after whatever record it was
    // built from.
    apprSystem->SetEntityName(id, acUsername);

    if (!id.IsDynamic())
    {
        spdlog::warn("[Spawn] entity id is not dynamic - bailing out for remote id {}", aServerId);
        return false;
    }

    // Player-record puppets never enter the NPC idle-controller pipeline the legacy
    // path hooks - they are driven by the mod-owned PuppetDriver instead. The flag
    // routes EVERYTHING through the driver for A/B testing the old path's retirement.
    //
    // Off 2.31, EVERY puppet takes the driver path. The legacy path plugs MultiMovementController -
    // a C++ mimic of a 2.31 engine movement controller - into the engine through AttachController,
    // and on 2.5 the engine called into it and crashed the observing client 2.2s after the attach
    // (0xC0000005 writing into Cyberpunk2077.exe's image, 2026-11-01 23:39). Driver puppets are
    // never handed to the engine's controller pipeline; the idle hook skips them.
    //
    // Unless this machine opted back into the original controller (mod-original-movement.on):
    // every interface it touches was measured identical on 2.5 on 2026-11-03, so the crash above
    // is being re-tested one machine at a time rather than assumed.
    const bool usesDriver = Settings::Get().puppetDriverAll ||
                            record.rfind("Character.Player_Puppet", 0) == 0 ||
                            (!IsGame231Layout() && !Settings::Get().originalMovement);

    // Register BEFORE the entity finishes assembling. The animation-thread hook
    // identifies our puppets through this registry instead of reading the entity's
    // tag array off-thread, which was racing against the main thread's setup. Driver
    // puppets go in BOTH tables - the second silences the hook for them entirely.
    App::PuppetRegistry::Add(id.hash);
    if (usesDriver)
        App::PuppetRegistry::AddDriver(id.hash);

    // Same reason, different hook. The hit hook asks GetServerIdByEntity to turn an engine
    // entity into a server id, and it asks from the job threads; answering with a flecs
    // query from there was the data race behind the crash loop. Record the mapping here,
    // on the main thread, so that lookup never has to touch the world.
    //
    // make_alive(aServerId) below gives the mirror exactly aServerId as its flecs id, which
    // is what the old query returned via entity.id() - so this registers the same answer.
    App::ServerIdRegistry::Add(id.hash, aServerId);

    auto spawned = make_alive(aServerId);

    // All four fields, in order. SpawningComponent is {Id, Controller, AuthorityEpoch, UsesDriver},
    // and this call used to pass three - so usesDriver landed in AuthorityEpoch and UsesDriver
    // stayed false for every puppet ever spawned. That is the real reason test.78/79 logged
    // "promoted - driver no" for a driver puppet; 162aca8c's archetype-move theory was a misread,
    // and only FindDriver's registry fallback kept the driver path running at all.
    spawned.emplace<SpawningComponent>(id, nullptr, 0u, usesDriver);

    // Give the puppet somewhere to put movement immediately.
    //
    // InterpolationComponent is normally added by an observer on EntityComponent, which
    // does not exist until the promotion poll runs up to 200ms later. Movement arriving
    // before that had nowhere to go - it used to crash on a null component, and merely
    // guarding that would instead silently discard the first fifth of a second of a
    // player's movement and make them snap on arrival. Adding it here means their very
    // first update is buffered.
    spawned.add<InterpolationComponent>();

    return true;
}

void NetworkWorldSystem::DeSpawn(uint64_t aServerId) const
{
    // An unload for a spawn still waiting in the queue cancels the queue entry - the
    // player left again before our world even finished loading.
    std::erase_if(const_cast<NetworkWorldSystem*>(this)->m_pendingSpawns,
                  [aServerId](const PendingSpawn& s) { return s.ServerId == aServerId; });

    const auto entity = GetEntityByServerId(aServerId);

    // Said out loud. A remote player who left and rejoined showed up as a "ghost" - their old
    // body still standing beside the new one (2026-11-01 23:40, his first puppet spawned five
    // seconds before that connection ended) - and this function was silent whether it ran,
    // found nothing, or failed, so the log could not say which.
    if (!entity)
    {
        spdlog::warn("[Spawn] unload for server id {} - nothing registered under it, nothing removed", aServerId);
        return;
    }

    if (auto* pEntity = entity.get<EntityComponent>())
    {
        App::PuppetRegistry::Remove(pEntity->Id.hash);
        App::PuppetRegistry::RemoveDriver(pEntity->Id.hash);
        App::ServerIdRegistry::Remove(pEntity->Id.hash);
        const auto handle = Red::GetGameSystem<NetworkWorldSystem>();
        const bool deleted = Red::CallFunction(handle, m_pDeletePuppet, pEntity->Id);
        spdlog::info("[Spawn] unload for server id {} - puppet {:x} delete {}", aServerId, pEntity->Id.hash,
                     deleted ? "called" : "FAILED");
    }
    else if (auto* pEntity = entity.get<SpawningComponent>())
    {
        App::PuppetRegistry::Remove(pEntity->Id.hash);
        App::PuppetRegistry::RemoveDriver(pEntity->Id.hash);
        App::ServerIdRegistry::Remove(pEntity->Id.hash);
        const auto handle = Red::GetGameSystem<NetworkWorldSystem>();
        const bool deleted = Red::CallFunction(handle, m_pDeletePuppet, pEntity->Id);
        spdlog::info("[Spawn] unload for server id {} - still-spawning puppet {:x} delete {}", aServerId,
                     pEntity->Id.hash, deleted ? "called" : "FAILED");
    }

    entity.destruct();
}

Red::Handle<Red::Entity> NetworkWorldSystem::GetEntity(Red::EntityID aId) const
{
    Red::Handle<Red::IGameSystem> dynamicEntitySystem;
    if (!Red::CallStatic("ScriptGameInstance", "GetDynamicEntitySystem", dynamicEntitySystem))
        return nullptr;

    Red::Handle<Red::Entity> entity;
    if (!Red::CallVirtual(dynamicEntitySystem, "GetEntity", entity, aId))
        return nullptr;

    return entity;
}

flecs::entity NetworkWorldSystem::GetEntityByServerId(uint64_t aServerId) const
{
    return flecs::entity(*this, aServerId);
}

Red::EntityID NetworkWorldSystem::GetEntityIdByServerId(uint64_t aServerId) const
{
    const auto entity = GetEntityByServerId(aServerId);
    if (!entity)
        return 0;

    if (auto* pEntity = entity.get<EntityComponent>())
        return pEntity->Id;

    if (auto* pEntity = entity.get<SpawningComponent>())
        return pEntity->Id;

    return 0;
}

// MAIN THREAD ONLY. This builds flecs queries, which take a cursor from the stage's
// unlocked iterator stack - calling it from a job thread races the main thread's system
// iteration. That was the crash loop; see ServerIdRegistry.h for the full account.
//
// The off-thread caller has been removed: GetServerIdByEntity now answers from the
// registry. The tripwire below stays for one release to prove the two remaining callers
// (VehicleSystem's OnVehicleEnter and OnVehicleReady, both RTTI methods called from
// redscript) really are on the main thread, rather than assuming it - assuming it by
// reading the code is exactly the mistake that cost a day here.
flecs::entity NetworkWorldSystem::FindEntity(Red::EntityID aId) const
{
    App::FlecsThread::Assert("NetworkWorldSystem::FindEntity");

    auto entity = query<EntityComponent>().find(
        [aId](const EntityComponent& component)
        {
            return component.Id == aId;
        });

    if (!entity)
    {
        entity = query<SpawningComponent>().find(
            [aId](const SpawningComponent& component)
            {
                return component.Id == aId;
            });
    }

    return entity;
}

void NetworkWorldSystem::Update(uint64_t aTick)
{
    GTick = aTick;

    // Send whatever the microphone produced since the last frame.
    //
    // HERE, on the game thread, and not from the capture thread that encoded it. The
    // transport is not documented as safe to call from an arbitrary thread, and a voice
    // feature that corrupts the connection would cost the whole session rather than just
    // sounding bad. The queue between the two is what makes that safe - see VoiceClient.h.
    if (m_voiceClient.IsRunning())
    {
        // Say what voice is actually doing, every ten seconds.
        //
        // "Voice does not work" was diagnosed last time by reading a WASAPI error that
        // happened to be logged; there was no way to tell whether a single frame had ever
        // been encoded, sent, or received. These four numbers answer that outright - see
        // VoiceStats for what each zero means.
        if (++m_voiceStatsTicks % 600 == 0)
        {
            const auto stats = m_voiceClient.GetStats();

            // The REASON, not just the symptom.
            //
            // This line said "mic NOT CAPTURING" three hundred times across two sessions
            // and never once said why - the capture thread's failures are recorded on a
            // string that nothing printed. Reading it here means the next log answers
            // "which stage failed" AND "because of what", which is the whole difference
            // between a diagnosis and another round trip.
            const auto reason = m_voiceClient.GetLastError();

            spdlog::info("[Voice] mic {} / speakers {} - encoded {}, sent {}, received {}, decoded {}{}",
                         stats.CaptureAlive ? "ok" : "NOT CAPTURING", stats.PlaybackAlive ? "ok" : "NOT PLAYING",
                         stats.Encoded, m_voiceSequence, stats.Received, stats.Decoded,
                         (!stats.CaptureAlive && !reason.empty()) ? fmt::format(" - {}", reason)
                                                                  : std::string{});
        }

        auto frames = m_voiceClient.TakeOutgoing();

        if (!frames.empty())
        {
            const auto pNetworkService = Core::Container::Get<NetworkService>();

            if (pNetworkService && pNetworkService->IsConnected())
            {
                const auto range = m_voiceClient.GetRange();

                for (auto& frame : frames)
                {
                    client::VoiceFrameRequest request;

                    // The generator spells "bytes" as a vector with its own allocator.
                    // Taken from the setter itself rather than written out, so a change to
                    // how the protocol represents bytes does not silently break here.
                    using VoiceBytes = std::decay_t<decltype(request.get_data())>;

                    request.set_data(VoiceBytes(frame.begin(), frame.end()));
                    request.set_sequence(m_voiceSequence++);
                    request.set_range(range);

                    // Unreliable, and declared so on the MESSAGE - VoiceFrameRequest carries
                    // the `unreliable` tag field, which is how this protocol says it (see
                    // MoveEntityRequest). Send() reads that trait and picks the channel, so
                    // passing one here would not compile.
                    //
                    // A voice frame that arrives late is worse than one that never arrives:
                    // retransmitting pushes every frame behind it later still, heard as a
                    // delay that grows and never recovers.
                    pNetworkService->Send(request);
                }
            }
        }
    }

    // Apply the server's possessions as soon as there is somebody to give them to.
    //
    // Retried from the update loop rather than fired once on the spawn response, because
    // that response beats the player's own puppet into existence. A single attempt there
    // found no player and returned, and the only symptom was possessions never arriving.
    if (m_restorePending)
    {
        const auto system = Red::GetGameSystem<Game::PlayerSystem>();
        Red::Handle<Red::GameObject> player;

        if (system)
            system->GetLocalPlayerControlledGameObject(player);

        // Says what it is waiting for, once a second, instead of retrying in silence.
        //
        // The previous version returned quietly on every tick when the player was not
        // there yet - so a retry that never succeeded was indistinguishable from one that
        // was never armed. That is the fourth time tonight a silent path has cost an hour.
        if (++m_restoreTicks % 60 == 0)
        {
            spdlog::info("[Inventory] still waiting to restore - player system {}, player {}",
                         system ? "ready" : "MISSING", player ? "ready" : "not yet");
        }

        // A player handle is not the same as a world that will accept a script call.
        //
        // The first version fired the moment the handle existed - the same millisecond as
        // the spawn response - and the call returned success while the script never ran.
        // No bail message either, because RestorePossessions was never entered. The proof
        // it is timing rather than mechanism: the identical CallVirtual to CaptureInventory
        // works fine eighteen seconds later, from a network handler.
        //
        // So the handle starts a countdown rather than firing. Three seconds at 60 ticks,
        // which is far longer than needed and costs nothing - the alternative is a restore
        // that silently does not happen, and that has now cost two test rounds.
        if (player)
        {
            if (m_restoreReadyAt == 0)
            {
                m_restoreReadyAt = m_restoreTicks;
                spdlog::info("[Inventory] player exists - letting the world settle before applying");
            }
            else if (m_restoreTicks - m_restoreReadyAt >= 180)
            {
                m_restorePending = false;

                /*
                 * ARM THE COUNTDOWN AGAIN FOR THE NEXT RESTORE.
                 *
                 * This latch was set once and never cleared, so it only ever delayed the
                 * FIRST restore. Every later one - and the starter kit always produces a
                 * later one, because NotifyPossessions arms a second restore after the
                 * spawn response armed the first - found m_restoreReadyAt still holding a
                 * tick from minutes ago, saw the difference already far past 180, and fired
                 * on the very next tick with NO settle time at all.
                 *
                 * That is exactly the failure the countdown above was added to fix, quoted
                 * there: "the call returned success while the script never ran... no bail
                 * message either, because RestorePossessions was never entered."
                 *
                 * It is the starter-kit money bug measured live on 2026-09-06. The server
                 * granted 20000, logged it, and the game never saw it; ninety seconds later
                 * the honest capture of 300 overwrote the server's record. The map recorded
                 * it as "the GRANT is fictional" - it is not fictional, it is applied into a
                 * world that is not ready to accept it, which looks identical from the log.
                 *
                 * Resetting here means every restore gets the same three seconds the first
                 * one gets, rather than the first being careful and the rest being racy.
                 */
                m_restoreReadyAt = 0;

                // From here the player standing in the world IS the server's character, so
                // it is safe to save what they are carrying. Cleared again by any world
                // detach - see OnBeforeWorldDetach.
                EnterCharacterState(CharacterState::Live, "restore completed");

                // The face BEFORE the belongings. Restoring the inventory first would dress
                // the local save's V in this character's clothes for a frame, and the strip
                // pass reads equipment slots - better it reads them off the right body.
                ApplyStoredAppearance();

                spdlog::info("[Inventory] applying possessions now");

                if (!Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "RestorePossessions"))
                    spdlog::error("[Inventory] RestorePossessions could not be called");
            }
        }
    }

    const auto delta = std::min(aTick - m_lastTick, 1000ull);
    m_lastTick = aTick;

    // Re-assert the server's clock and sky - the singleplayer simulation drifts them
    // between broadcasts, and thirty seconds of drift at high time scale is visible.
    if (m_worldState &&
        std::chrono::steady_clock::now() - m_lastWorldStateApply > std::chrono::seconds(30))
        ApplyWorldState();

    // WHICH THREAD IS THIS? Logged once per distinct thread, not per frame.
    //
    // The 21:10:54 crash caught TWO threads - 147148 and 101680 - at the same
    // instruction, in the same millisecond, with the SAME RCX. RCX is the ecs_stack_t*,
    // so both were inside flecs_stack_restore_cursor on the same stack allocator at
    // once. That is a data race on a structure with no locking, and it explains the
    // small-integer pointers, the absence of any assert, and why survival ranged from
    // two seconds to six minutes.
    //
    // I had ruled a race out earlier by reading the code - no thread in NetworkService,
    // packet handlers dispatched before progress() in the same callback - and concluded
    // "single-threaded with respect to flecs". That was an argument, not a measurement,
    // and it was wrong. This is the measurement.
    // Whichever thread drives progress() owns the world. Published so the tripwires can
    // check themselves against it.
    //
    // The census that used to sit here - a mutex and a std::set, taken on EVERY frame to
    // notice new thread ids - has done its job and gone. It is what proved the race was
    // real, and a per-frame lock is not something to leave in the update loop once the
    // answer is known. The tripwire in FlecsThread::Assert is the part still worth paying
    // for: one relaxed atomic load on functions that are not called every frame.
    App::FlecsThread::MarkCurrent();

    const auto service = Core::Container::Get<NetworkService>();
    if (service && service->IsConnected())
        progress(static_cast<float>(delta) / 1000.f);
}

void NetworkWorldSystem::OnWorldAttached(RED4ext::world::RuntimeScene* aScene)
{
    if (Settings::IsDisabled())
    {
        return;
    }
    spdlog::info("[NetworkWorldSystem] OnWorldAttached");
    IGameSystem::OnWorldAttached(aScene);

    // Deliberately here rather than on connect.
    //
    // RTTI is loaded with the game and has nothing to do with the server, so requiring a
    // successful connection to read it made the diagnostic depend on the very thing that
    // might be failing. A launch that only reaches the main menu now still answers the
    // question.
    DumpCustomizationApi();

    m_chatSystem->OnWorldAttached(aScene);
    m_appearanceSystem->OnWorldAttached(aScene);
    m_interpolationSystem->OnWorldAttached(aScene);
    m_vehicleSystem->OnWorldAttached(aScene);

    // A world that loads UNDER a live connection gets its interpolator back.
    //
    // The interpolator is created on connect and destroyed by every detach's stand-down.
    // While the connect happened inside the world, that order was fine. Since CONNECT moved to
    // the main menu (c4085596), the connection comes FIRST and loading the world detaches the
    // menu scene afterwards - so the stand-down destroyed the interpolator seconds after it was
    // made, nothing ever recreated it, and no remote player moved for the whole session. Every
    // two-player run on 2026-11-01 was a room of statues for this reason, under four builds
    // aimed at 2.5 offsets that the frame never reached.
    if (const auto& service = Core::Container::Get<NetworkService>(); service && service->IsConnected())
        m_interpolationSystem->OnConnected();

    m_ready = true;

    // Replay every spawn that arrived while the world was still loading. Swapped out
    // first so a spawn arriving DURING the replay queues fresh instead of interleaving.
    if (!m_pendingSpawns.empty())
    {
        auto pending = std::exchange(m_pendingSpawns, {});
        spdlog::info("[Spawn] world ready - replaying {} queued spawn(s)", pending.size());

        for (const auto& spawn : pending)
            Spawn(spawn.ServerId, spawn.Position, spawn.Rotation, spawn.Equipment, spawn.Ccstate, spawn.IsMale, spawn.Username, spawn.Record);
    }

    // NO automatic connecting.
    //
    // This used to connect here, and it was wrong twice over. Cyberpunk's MAIN MENU is
    // itself a world, so OnWorldAttached fires about half a second after startup - long
    // before any save exists. The client connected from the menu, the server began
    // streaming players into a world with no game in it, and it died trying to spawn
    // them.
    //
    // The deeper problem is that joining a server should be a decision, not something
    // that happens to you because of how the game was launched. Connecting is now driven
    // explicitly - see the MULTIPLAYER entry in MainMenu.reds.
}

void NetworkWorldSystem::HandleTeleport(const PacketEvent<server::NotifyTeleport>& aMessage)
{
    const auto& destination = aMessage.get_position();

    const Red::Vector4 position{destination.get_x(), destination.get_y(), destination.get_z(), 1.f};

    spdlog::info("[NetworkWorldSystem] teleport to ({:.1f}, {:.1f}, {:.1f})", position.X, position.Y, position.Z);

    // Handed to redscript because the teleportation facility is script-side machinery -
    // it deals with streaming the destination in and putting the camera somewhere sane,
    // which writing a position straight into the entity does not.
    Red::CallVirtual(this, "TeleportLocalPlayer", position, aMessage.get_rotation());
}

void NetworkWorldSystem::HandleInteraction(const PacketEvent<server::NotifyInteraction>& aMessage)
{
    // Only the TARGET's client acts. The pusher and every bystander see the outcome
    // through ordinary movement sync - one machine owns each body, same rule as always.
    if (!m_remotePlayerId || aMessage.get_target_id() != *m_remotePlayerId)
        return;

    // 1 = push. Unknown interactions are ignored, not errored - an older client meeting
    // a newer server's interactions should shrug, not break.
    if (aMessage.get_interaction_id() != 1)
        return;

    if (!m_hasLastPosition)
        return;

    // Direction: away from whoever pushed. Their puppet's last synced position is in
    // the mirror's interpolation buffer.
    const auto actor = GetEntityByServerId(aMessage.get_actor_id());
    const auto* pInterpolation = actor ? actor.get<InterpolationComponent>() : nullptr;
    if (!pInterpolation || !pInterpolation->HasPrevious)
        return;

    const glm::vec3 from = pInterpolation->PreviousFrame.Position;
    glm::vec3 dir = m_lastPosition - from;
    dir.z = 0.f;

    const float length = glm::length(dir);
    if (length < 0.01f)
        return; // standing inside each other - no sane direction to stumble

    dir /= length;

    constexpr float kStumble = 1.5f;
    const glm::vec3 dest = m_lastPosition + dir * kStumble;

    // Face the pusher - anyone shoved turns around to see who did it. The game's yaw
    // convention has facing = (-sin(yaw), cos(yaw)); solving for the vector pointing
    // back along the push gives:
    const float yaw = std::atan2(dir.x, -dir.y);

    spdlog::info("[Interaction] pushed by {:x} - stumbling to ({:.1f}, {:.1f})",
                 aMessage.get_actor_id(), dest.x, dest.y);

    const Red::Vector4 position{dest.x, dest.y, dest.z, 1.f};
    Red::CallVirtual(this, "TeleportLocalPlayer", position, yaw);
}

void NetworkWorldSystem::HandleWorldState(const PacketEvent<server::NotifyWorldState>& aMessage)
{
    const auto total = aMessage.get_game_time_seconds();
    spdlog::info("[WorldState] server clock: day {} {:02}:{:02} (x{}), weather {:x}",
                 total / 86400, (total % 86400) / 3600, (total % 3600) / 60,
                 aMessage.get_time_scale(), aMessage.get_weather_id());

    m_worldState = WorldState{
        static_cast<double>(total),
        aMessage.get_time_scale(),
        aMessage.get_weather_id(),
        aMessage.get_transition_seconds(),
        std::chrono::steady_clock::now(),
    };

    ApplyWorldState();
}

void NetworkWorldSystem::ApplyWorldState()
{
    if (!m_worldState || !m_ready)
        return;

    m_lastWorldStateApply = std::chrono::steady_clock::now();

    // Advance from the snapshot rather than replaying it: a re-assert with the stale
    // value would rewind the sky every thirty seconds.
    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - m_worldState->ReceivedAt).count();
    const auto seconds =
        static_cast<int32_t>(m_worldState->GameTimeSeconds + elapsed * m_worldState->TimeScale);

    if (auto* pTimeSystem = Red::GetGameSystem<Red::game::TimeSystem>())
        Red::CallVirtual(pTimeSystem, "SetGameTimeBySeconds", seconds);

    // 0 = natural cycle. Forcing weather is STICKY engine-side, so going back to 0
    // after a forced state must actively release the sky - just not re-asserting left
    // /weather reset doing nothing, forever rain.
    if (m_worldState->WeatherId != 0)
    {
        Red::ScriptGameInstance game;
        Red::Handle<Red::world::WeatherScriptInterface> weatherSystem;

        // SetWeather is Codeware's extension (a hard prerequisite of this mod). The
        // optional blend/priority parameters must still be passed - the invoker
        // enforces exact argument counts.
        if (Red::CallStatic("ScriptGameInstance", "GetWeatherSystem", weatherSystem, game) && weatherSystem)
        {
            bool ok = false;
            Red::CallVirtual(weatherSystem, "SetWeather", ok, Red::CName(m_worldState->WeatherId),
                             m_worldState->TransitionSeconds, 5u);

            if (!ok)
                spdlog::warn("[WorldState] SetWeather refused state {:x}", m_worldState->WeatherId);
            else
                m_weatherForced = true;
        }
    }
    else if (m_weatherForced)
    {
        Red::ScriptGameInstance game;
        Red::Handle<Red::world::WeatherScriptInterface> weatherSystem;

        if (Red::CallStatic("ScriptGameInstance", "GetWeatherSystem", weatherSystem, game) && weatherSystem)
        {
            bool ok = false;
            Red::CallVirtual(weatherSystem, "ResetWeather", ok, true, m_worldState->TransitionSeconds);

            spdlog::info("[WorldState] weather released back to the natural cycle ({})", ok);
            m_weatherForced = false;
        }
    }
}

void NetworkWorldSystem::RequestJoin()
{
    // The second door. Connect() opens the socket; this arms the arrival that happens once
    // the world loads, and arming it without a launcher session would leave a client
    // expecting to join a server it is not allowed to reach.
    if (Settings::IsDisabled())
    {
        spdlog::warn("[NetworkWorldSystem] join refused - not started through the launcher");
        return;
    }

    spdlog::info("[NetworkWorldSystem] join requested from the main menu");
    m_joinRequested = true;
}

void NetworkWorldSystem::MarkNewCharacter()
{
    // The third door, and the one Cam named explicitly: they should not "even create a
    // character". A character is created by capturing an appearance and sending it, so
    // refusing to arm that capture is where creation stops.
    if (Settings::IsDisabled())
    {
        spdlog::warn("[Character] creation refused - not started through the launcher");
        return;
    }

    spdlog::info("[Character] NEW CHARACTER chosen - this appearance will replace the stored one");
    m_newCharacterPending = true;
}

void NetworkWorldSystem::ClearNewCharacter()
{
    // The disarm MarkNewCharacter never had. Entering with an EXISTING character must not
    // carry "new character" over from an earlier click: test.86, the login roster carried only
    // the (empty) active slot, the selector drew every slot empty, zeldfep clicked Pajeet's
    // slot - which read as "create here" and armed this - then picked Pajeet once the real
    // roster arrived. The spawn still sent '/character new confirm' and tried to save the body
    // as a NEW character, repointing the account at an empty slot every session (Atlas
    // pajeet-vanishes-from-the-connect-selector-after-multiplayer).
    if (m_newCharacterPending)
        spdlog::info("[Character] entering with an existing character - NEW CHARACTER disarmed");

    m_newCharacterPending = false;
}

uint32_t NetworkWorldSystem::GetRestoreCount() const
{
    return static_cast<uint32_t>(m_restoreInventory.size());
}

uint64_t NetworkWorldSystem::GetRestoreId(uint32_t aIndex) const
{
    return aIndex < m_restoreInventory.size() ? m_restoreInventory[aIndex].get_id() : 0;
}

uint32_t NetworkWorldSystem::GetRestoreQuantity(uint32_t aIndex) const
{
    return aIndex < m_restoreInventory.size() ? m_restoreInventory[aIndex].get_quantity() : 0;
}

int32_t NetworkWorldSystem::GetRestoreMoney() const
{
    return static_cast<int32_t>(m_restoreMoney);
}

/**
 * Walks UP from a widget and reports every ancestor, because redscript cannot.
 *
 * The chat box does not draw until the player gets into a vehicle. Everything measured so
 * far says the widget itself is fine - the [ChatVisible] probe reports the chat root as
 * visible=true opacity=1 pos=(0,0) scale=(1,1) size=1000x1000, and decoding the assets with
 * WolvenKit confirms that IS the authored state: size 1000x1000, Fixed, Fill/Fill, opacity
 * 1. The prototype_hud entry is not the problem either - multiplayer_ui carries the most
 * permissive context list in the whole file (every real gameuiContext, every scene tier)
 * and is otherwise field-for-field identical to new_phone, which works.
 *
 * So a correct, visible widget is not being drawn, and ChatController's own comment named
 * the remaining suspect months ago: "correct-looking values everywhere mean the problem is
 * a PARENT or the render order rather than anything in this file". Its probe never checked,
 * because inkWidget in 2.31 exposes Reparent and no GetParentWidget - the script API can
 * walk DOWN the tree and not up.
 *
 * Native can. parentWidget is a real field at 0x168, and layerProxy at 0x148 says which
 * layer a widget belongs to - a null one on our side while the HUD around us has one would
 * explain "visible but never rendered" exactly.
 *
 * Read the output as a chain from the widget outwards. The first ancestor with visible=0,
 * opacity=0, a zero scale, or layer=none is the answer. If every ancestor looks correct all
 * the way to the top, then the widget tree is not the problem and the fault is the HUD
 * layer this entry was spawned into - which is a different thing to go and measure, and at
 * least it would be named.
 */
void NetworkWorldSystem::LogWidgetAncestry(const Red::Handle<Red::ink::Widget>& aWidget,
                                           const Red::CString& acLabel) const
{
    if (!aWidget)
    {
        spdlog::warn("[Ancestry] {}: no widget", acLabel.c_str());
        return;
    }

    spdlog::info("[Ancestry] {} - walking up", acLabel.c_str());

    auto current = aWidget;

    // Bounded. A parent chain should be a handful of levels deep; anything longer means a
    // cycle, and this is diagnostic code walking live engine state - it does not get to
    // hang the game thread to prove a point.
    for (uint32_t depth = 0; depth < 32 && current; ++depth)
    {
        // Non-const: GetNativeType() is a non-const member, and the class name is the most
        // useful column here - it says whether an ancestor is a canvas, a layer root or
        // something unexpected.
        auto* pWidget = current.instance;
        if (!pWidget)
            break;

        const auto& transform = pWidget->renderTransform;

        spdlog::info("[Ancestry]   [{}] '{}' ({}) visible={} opacity={:.2f} size={:.0f}x{:.0f} "
                     "desired={:.0f}x{:.0f} pos=({:.0f},{:.0f}) scale=({:.2f},{:.2f}) layer={}",
                     depth,
                     pWidget->name.ToString(),
                     pWidget->GetNativeType() ? pWidget->GetNativeType()->GetName().ToString() : "?",
                     pWidget->visible,
                     pWidget->opacity,
                     pWidget->size.X, pWidget->size.Y,
                     pWidget->desiredSize.X, pWidget->desiredSize.Y,
                     transform.translation.X, transform.translation.Y,
                     transform.scale.X, transform.scale.Y,
                     pWidget->layerProxy ? "yes" : "NONE");

        // Lock the parent pointer while reading it. The engine reparents widgets from its
        // own threads, and this walk is long enough to be caught mid-change - parentLock is
        // the lock the engine itself keeps for exactly this field.
        Red::Handle<Red::ink::Widget> parent;
        {
            const auto weak = current->parentWidget;
            parent = weak.Lock();
        }

        if (!parent)
        {
            spdlog::info("[Ancestry]   [{}] '{}' is the TOP - no parent above it", depth,
                         pWidget->name.ToString());
            break;
        }

        current = parent;
    }
}

bool NetworkWorldSystem::IsModLocalPuppetEnabled() const
{
    return Settings::Get().useModLocalPuppet;
}

bool NetworkWorldSystem::IsModLocalPuppetFemale() const
{
    return Settings::Get().modLocalPuppetFemale;
}

/**
 * The record the experiment spawns its local puppet from.
 *
 * The SAME setting remote players use, deliberately. If the local puppet were built from
 * some other record the experiment would prove nothing transferable - the whole argument
 * for this architecture is that remote players already get a correct gendered body from
 * this exact path.
 */
Red::CString NetworkWorldSystem::GetLocalPuppetRecord() const
{
    const auto& settings = Settings::Get();

    return settings.modLocalPuppetFemale ? Red::CString(settings.puppetRecordFemale.c_str())
                                         : Red::CString(settings.puppetRecordMale.c_str());
}

void NetworkWorldSystem::ScriptLog(const Red::CString& acText) const
{
    spdlog::info("[script] {}", acText.c_str());
}

/**
 * The attributes on one roster entry.
 *
 * Bounds-checked rather than trusted: the index comes from redscript, which reads it from a
 * roster that can change between the draw and the click. Out of range answers zero, which
 * the selector renders as an empty bar - a character with no attributes recorded looks
 * unremarkable rather than crashing the menu.
 */
uint32_t NetworkWorldSystem::GetRosterAttributeCount(uint32_t aIndex) const
{
    if (aIndex >= m_roster.size())
        return 0;

    return static_cast<uint32_t>(m_roster[aIndex].Attributes.size());
}

uint32_t NetworkWorldSystem::GetRosterAttributeType(uint32_t aIndex, uint32_t aAttribute) const
{
    if (aIndex >= m_roster.size() || aAttribute >= m_roster[aIndex].Attributes.size())
        return 0;

    return m_roster[aIndex].Attributes[aAttribute].Type;
}

int32_t NetworkWorldSystem::GetRosterAttributeValue(uint32_t aIndex, uint32_t aAttribute) const
{
    if (aIndex >= m_roster.size() || aAttribute >= m_roster[aIndex].Attributes.size())
        return 0;

    return m_roster[aIndex].Attributes[aAttribute].Value;
}

uint32_t NetworkWorldSystem::GetRosterProficiencyCount(uint32_t aIndex) const
{
    if (aIndex >= m_roster.size())
        return 0;

    return static_cast<uint32_t>(m_roster[aIndex].Proficiencies.size());
}

uint32_t NetworkWorldSystem::GetRosterProficiencyType(uint32_t aIndex, uint32_t aProficiency) const
{
    if (aIndex >= m_roster.size() || aProficiency >= m_roster[aIndex].Proficiencies.size())
        return 0;

    return m_roster[aIndex].Proficiencies[aProficiency].Type;
}

int32_t NetworkWorldSystem::GetRosterProficiencyLevel(uint32_t aIndex, uint32_t aProficiency) const
{
    if (aIndex >= m_roster.size() || aProficiency >= m_roster[aIndex].Proficiencies.size())
        return 0;

    return m_roster[aIndex].Proficiencies[aProficiency].Level;
}

uint32_t NetworkWorldSystem::GetRosterPlayTimeSeconds(uint32_t aIndex) const
{
    if (aIndex >= m_roster.size())
        return 0;

    const auto seconds = m_roster[aIndex].PlayTimeSeconds;

    // Negative would be a corrupted record; zero reads as "not recorded", which is the
    // honest rendering of corruption too.
    return seconds > 0 ? static_cast<uint32_t>(seconds) : 0;
}

Red::CString NetworkWorldSystem::GetRosterLastLocation(uint32_t aIndex) const
{
    return aIndex < m_roster.size() ? Red::CString(m_roster[aIndex].LastLocation.c_str())
                                    : Red::CString("");
}

void NetworkWorldSystem::AddProficiency(uint32_t aType, int32_t aLevel)
{
    // Level 0 is the game's default for a proficiency nobody has touched. Storing it is
    // harmless but noisy, and restoring it is a no-op, so it is dropped here rather than
    // carried through the record and the wire for nothing.
    if (aLevel <= 0)
        return;

    client::Proficiency prof;
    prof.set_type(aType);
    prof.set_level(aLevel);

    m_capturedProficiencies.push_back(prof);
}

void NetworkWorldSystem::AddAttribute(uint32_t aType, int32_t aValue)
{
    if (aValue <= 0)
        return;

    client::Attribute a;
    a.set_type(aType);
    a.set_value(aValue);
    m_capturedAttributes.push_back(a);
}

void NetworkWorldSystem::AddPerk(uint32_t aType, int32_t aLevel)
{
    if (aLevel <= 0)
        return;

    client::Perk k;
    k.set_type(aType);
    k.set_level(aLevel);
    m_capturedPerks.push_back(k);
}

uint32_t NetworkWorldSystem::GetFactCount() const
{
    return static_cast<uint32_t>(m_worldFacts.size());
}

Red::CString NetworkWorldSystem::GetFactName(uint32_t aIndex) const
{
    return aIndex < m_worldFacts.size() ? Red::CString(m_worldFacts[aIndex].get_name().c_str())
                                        : Red::CString("");
}

int32_t NetworkWorldSystem::GetFactValue(uint32_t aIndex) const
{
    return aIndex < m_worldFacts.size() ? m_worldFacts[aIndex].get_value() : 0;
}

void NetworkWorldSystem::AddVehicle(const Red::CString& acName)
{
    if (acName.Length() == 0)
        return;

    m_capturedVehicles.push_back(String(acName.c_str()));
}

uint32_t NetworkWorldSystem::GetRestoreVehicleCount() const
{
    return static_cast<uint32_t>(m_restoreVehicles.size());
}

Red::CString NetworkWorldSystem::GetRestoreVehicle(uint32_t aIndex) const
{
    return aIndex < m_restoreVehicles.size() ? Red::CString(m_restoreVehicles[aIndex].c_str())
                                             : Red::CString("");
}

uint32_t NetworkWorldSystem::GetRestorePerkCount() const
{
    return static_cast<uint32_t>(m_restorePerks.size());
}

uint32_t NetworkWorldSystem::GetRestorePerkType(uint32_t aIndex) const
{
    return aIndex < m_restorePerks.size() ? m_restorePerks[aIndex].get_type() : 0;
}

int32_t NetworkWorldSystem::GetRestorePerkLevel(uint32_t aIndex) const
{
    return aIndex < m_restorePerks.size() ? m_restorePerks[aIndex].get_level() : 0;
}

uint32_t NetworkWorldSystem::GetRestoreWornCount() const
{
    return static_cast<uint32_t>(m_restoreWorn.size());
}

uint64_t NetworkWorldSystem::GetRestoreWornId(const uint32_t aIndex) const
{
    return aIndex < m_restoreWorn.size() ? m_restoreWorn[aIndex] : 0;
}

/*
 * The re-dress is queued, and a report taken before it lands would tell the server this
 * character wears whatever is left over from the strip. So reports hold for a few seconds,
 * and the first one afterwards always goes out: the first-read baseline in
 * PollEquipmentChanges assumes the spawn already told everyone, which is not true of a body
 * that has just been changed.
 */
void NetworkWorldSystem::MarkWornRestored()
{
    m_wornSettleUntil = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    m_lastSentEquipment.clear();
    m_sendFirstWornRead = true;
}

uint32_t NetworkWorldSystem::GetRestoreAttributeCount() const
{
    return static_cast<uint32_t>(m_restoreAttributes.size());
}

uint32_t NetworkWorldSystem::GetRestoreAttributeType(uint32_t aIndex) const
{
    return aIndex < m_restoreAttributes.size() ? m_restoreAttributes[aIndex].get_type() : 0;
}

int32_t NetworkWorldSystem::GetRestoreAttributeValue(uint32_t aIndex) const
{
    return aIndex < m_restoreAttributes.size() ? m_restoreAttributes[aIndex].get_value() : 0;
}

void NetworkWorldSystem::SetLifepath(const uint32_t aLifepath)
{
    m_capturedLifepath = aLifepath;
}

void NetworkWorldSystem::BeginInventoryCapture()
{
    m_capturedVehicles.clear();
    m_capturedAttributes.clear();
    m_capturedPerks.clear();
    m_capturedProficiencies.clear();
    m_capturedInventory.clear();
    m_capturedLocation.clear();
    m_capturedMoney = 0;
    m_hasCapturedPossessions = false;
}

void NetworkWorldSystem::ReportLocation(const Red::CString& acLocation)
{
    m_capturedLocation = acLocation.c_str();
}

void NetworkWorldSystem::AddInventoryItem(uint64_t aId, uint32_t aQuantity)
{
    // A zero id is not an item and a zero count is not a holding. Both mean the read
    // failed upstream, and storing them would hand the player junk back on their next
    // spawn - which is worse than the item simply being missed.
    if (aId == 0 || aQuantity == 0)
        return;

    client::ItemStack stack;
    stack.set_id(aId);
    stack.set_quantity(aQuantity);

    m_capturedInventory.push_back(stack);
}

Red::TweakDBID NetworkWorldSystem::TdbidFromNumber(uint64_t aValue) const
{
    Red::TweakDBID id;
    id.value = aValue;
    return id;
}

void NetworkWorldSystem::EndInventoryCapture(int64_t aMoney)
{
    m_capturedMoney = aMoney;
    m_hasCapturedPossessions = true;

    spdlog::info("[Inventory] captured {} stack(s) and {} eddies", m_capturedInventory.size(), aMoney);
}

void NetworkWorldSystem::RequestRespawn()
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    spdlog::info("[NetworkWorldSystem] downed - asking the server where to respawn");

    client::RespawnRequest request;
    service->Send(request);
}

/**
 * Asks the game what the character customization system can actually do.
 *
 * Every other way of finding this out has been exhausted. redscript sees two methods on
 * the interface; the type dump has no open event, no mirror class and no creator
 * controller; the SDK's generated class is an opaque blob. All of which establish only
 * that the answer is not written down anywhere WE can read.
 *
 * The game itself knows. RTTI carries every native function on every class, including the
 * ones never exposed to scripts - that is how the engine dispatches them. So rather than
 * guessing at names, this walks the class and its parents and writes down what is really
 * there.
 *
 * Once per session, on connect. It is a few dozen log lines and it is the difference
 * between "the creator cannot be opened" and knowing the name of the function that opens
 * it.
 */
void NetworkWorldSystem::DumpCustomizationApi() const
{
    static bool s_dumped = false;
    if (s_dumped)
        return;

    s_dumped = true;

    auto* pRtti = Red::CRTTISystem::Get();
    if (!pRtti)
        return;

    // Both the concrete class and the interface it inherits - the interesting methods
    // could be on either, and checking one and concluding "not there" is how this took
    // three attempts already.
    for (const char* name : {"gameuiCharacterCustomizationSystem", "gameuiICharacterCustomizationSystem"})
    {
        auto* pClass = pRtti->GetClass(name);

        if (!pClass)
        {
            spdlog::warn("[CCApi] no RTTI class named {}", name);
            continue;
        }

        spdlog::info("[CCApi] === {} : {} function(s) ===", name, pClass->funcs.Size());

        for (auto* pFunc : pClass->funcs)
        {
            if (!pFunc)
                continue;

            std::string params;

            for (auto* pParam : pFunc->params)
            {
                if (!pParam || !pParam->type)
                    continue;

                Red::CName typeName;
                pParam->type->GetName(typeName);

                if (!params.empty())
                    params += ", ";

                params += typeName.ToString();
            }

            spdlog::info("[CCApi]   {}({})", pFunc->shortName.ToString(), params);
        }
    }
}

/**
 * Notices when the player has finished changing how they look, and saves it.
 *
 * Nobody should have to type a command to keep their own face. An earlier version made
 * saving explicit because the creator gives no callback when it closes and the
 * customization system has no IsActive to poll - both true, and both the wrong thing to
 * look at.
 *
 * The signal was already written down a few lines up in NetworkService: the customization
 * STATE INSTANCE is null during normal gameplay and non-null only while somebody is
 * editing. So the transition from non-null back to null is exactly "they closed the
 * mirror", which is the event that seemed unavailable.
 *
 * Polled rather than hooked because there is nothing to hook - but it is a null check
 * once a second, not a serialisation, so the cost is nothing until someone is actually
 * standing at a mirror.
 */
void NetworkWorldSystem::PollEquipmentChanges()
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    // Nothing to compare against until the restore has landed.
    //
    // A capture during restore reads the pre-restore loadout, and reporting THAT as a
    // change would tell everyone the player got dressed in whatever the world template was
    // wearing - the same race the possessions autosave already refuses to run into.
    if (m_restorePending || std::chrono::steady_clock::now() < m_wornSettleUntil)
        return;

    const auto system = Red::GetGameSystem<Game::PlayerSystem>();
    Red::Handle<Red::GameObject> player;

    if (system)
        system->GetLocalPlayerControlledGameObject(player);

    if (!player)
        return;

    const auto apprSystem = GetAppearanceSystem();
    if (!apprSystem)
        return;

    // Not after a world reload. What is wearing these clothes may be the local save's
    // template rather than the server's character - the same reason the possessions
    // autosave and the disconnect save are gated. This one is only equipment, so it would
    // have dressed Cam's stored character in the template's outfit rather than replacing
    // it outright, but it is the same mistake at a smaller scale.
    if (!MaySaveCharacter())
        return;

    auto items = apprSystem->GetPlayerItems(player);

    // An empty read is "nobody looked", not "wearing nothing" - the same ambiguity the
    // server refuses to act on for possessions. Sending it would strip the player on every
    // other screen the first time the item system was busy.
    if (items.empty())
        return;

    if (items == m_lastSentEquipment)
        return;

    // First read of the session establishes the baseline without sending. What they are
    // wearing on arrival already went out with their spawn, so announcing it again would
    // be a redundant 9KB for every player who simply logged in.
    const bool firstRead = m_lastSentEquipment.empty() && !m_sendFirstWornRead;
    m_lastSentEquipment = items;
    m_sendFirstWornRead = false;

    if (firstRead)
        return;

    client::UpdateAppearanceRequest request;
    request.set_equipment(items);

    // Clothing only. The customization blob is deliberately left empty: it is 9KB, it has
    // not changed, and the server treats absence as "keep the face you have". A ripperdoc
    // visit goes through the character save path, which broadcasts on its own.
    service->Send(request);

    spdlog::info("[Appearance] equipment changed - told the server about {} item(s)", items.size());
}

void NetworkWorldSystem::PollAppearanceChanges()
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    auto ccSystem = Red::GetGameSystem<Red::game::ui::CharacterCustomizationSystem>();
    auto stateHandle = GetCustomizationState(ccSystem);

    const bool customising = stateHandle && stateHandle->instance;

    if (customising)
    {
        // Kept up to date while they edit, so whatever they had at the moment it closed is
        // what gets saved. Serialising here rather than on close matters: by the time the
        // instance is null there is nothing left to read.
        auto writer = CMPWriter();
        CharacterCustomizationState_Serialize(stateHandle->instance, &writer);

        // Implausibly small means half-built, not "a simple face".
        //
        // A real appearance is 7-9KB. A 23-byte one was captured and saved during testing,
        // and then used to spawn that player - the customization state exists for a moment
        // before it is populated, and polling caught it in that window. Rejecting only
        // EMPTY blobs was not enough, because the degenerate case is not empty.
        //
        // Held rather than replaced: if this poll caught a bad moment, the good bytes from
        // the previous one are still what gets saved.
        constexpr size_t kMinPlausibleAppearance = 1024;

        if (writer.bytes.size() >= kMinPlausibleAppearance)
        {
            m_pendingAppearance = writer.bytes;
            m_pendingIsMale = stateHandle->instance->isBodyGenderMale;
        }

        m_wasCustomising = true;
        return;
    }

    if (!m_wasCustomising)
        return;

    // Closed. Send what they finished with.
    m_wasCustomising = false;

    if (m_pendingAppearance.empty())
        return;

    // Same rule as the other three save paths. A mirror or a ripperdoc visit is a genuine
    // appearance change worth storing - but only for the character the server actually gave
    // us. After a world reload the face in that mirror belongs to the local save's V, and
    // storing it would put a stranger's head on somebody's character.
    //
    // The pending bytes are dropped with it. Holding them would only mean sending the same
    // wrong face at the next opportunity.
    if (!MaySaveCharacter())
    {
        spdlog::warn("[Character] appearance change ignored - the world was reloaded since the "
                     "restore, so this is not the server's character");
        m_pendingAppearance.clear();
        return;
    }

    client::SaveCharacterRequest request;
    request.set_ccstate(m_pendingAppearance);
    request.set_is_male(m_pendingIsMale);

    // Ask the script side to read the inventory first.
    //
    // Native cannot read it - the item API is script-only - and script cannot send it, so
    // the capture is requested here, synchronously, and lands in the buffers below before
    // this request is built.
    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "CaptureInventory");

    // Possessions ride along with the appearance save.
    //
    // The same message, rather than one of their own, because they are saved at the same
    // moments and for the same reason: this is the point at which the server is told what
    // this character IS. A separate message would be a second thing to keep in step, and
    // the two could then disagree about which character they described.
    //
    // Sent only when a capture actually ran. An empty list is ambiguous - it reads as
    // "owns nothing" and as "nobody looked" - and the server treats absence as "leave what
    // is stored alone" rather than emptying somebody's pockets.
    // AFTER the capture above, never before it.
    //
    // The first version set this beside set_is_male, several lines ahead of
    // CallVirtual("CaptureInventory") - the call that actually fills it in. So the request
    // always carried the "never reported" sentinel: the server logged "unsupported
    // lifepath (4294967295)" and granted no kit, while the client's own log showed it had
    // read the lifepath correctly (capture: lifepath 1, Nomad) a moment later. Both halves
    // were right; only the order was wrong.
    request.set_lifepath(m_capturedLifepath);

    if (m_hasCapturedPossessions)
    {
        request.set_inventory(m_capturedInventory);
        request.set_money(m_capturedMoney);

        // [MONEY] boundary 2 of 4: what actually leaves this client.
        spdlog::info("[MONEY] 2 wire: sending {} eddies with {} stack(s)", m_capturedMoney,
                     m_capturedInventory.size());
        request.set_proficiencies(m_capturedProficiencies);
        request.set_attributes(m_capturedAttributes);
        request.set_perks(m_capturedPerks);
        request.set_vehicles(m_capturedVehicles);

        // The district the capture saw, for the roster's "last seen". Only when the read
        // produced one - empty means it failed, and the server keeps what it had.
        if (!m_capturedLocation.empty())
            request.set_location(m_capturedLocation.c_str());

        // Announced, unlike the timer. This fires when somebody has just finished changing
        // their face at a ripperdoc - they did something deliberate and a confirmation
        // that it stuck is worth having. The ninety-second timer is the opposite: nobody
        // asked, and saying so every ninety seconds buries real chat.
        request.set_automatic(false);
    }

    // No name. An appearance save is not an identity change - this used to send the
    // Discord name on every ripperdoc visit, and the server took any non-empty name as a
    // rename: editing your hair as 'Silverhand92' walked you out named after your account,
    // marked NameChosen, and silenced the name prompt forever. Names travel exactly two
    // roads: /name, and /character save <name>.

    service->Send(request);

    spdlog::info("[Character] appearance changed - saved {} bytes to the server",
                 m_pendingAppearance.size());

    m_pendingAppearance.clear();
}

/**
 * Makes the local player BE the character the server stored, rather than whoever the
 * Cyberpunk save on disk happened to contain.
 *
 * This is the half that was never built. The server has always decoded the stored blob and
 * handed it to every other client - so everyone else saw the right person - but it never
 * sent it back to the owner, and SetCharacterStatus only recorded flags and logged. The
 * result on 27 August: Cam pressed MULTIPLAYER and played as the female template from his
 * local save, at her last position, holding her inventory, while everyone else saw the male
 * character he had actually made.
 *
 * The engine cannot be asked to load a world without a save, so a wrong body always arrives
 * first and has to be replaced afterwards. Every step below is checked and logs what it
 * found, because a half-applied appearance is worse than none and this runs on the live
 * player rather than on a spare puppet.
 */
/**
 * Calls a method on the character-customization system by name.
 *
 * Red::CallVirtual cannot reach these. The RTTI dump this mod prints at startup says why:
 *
 *   gameuiCharacterCustomizationSystem  : 0 function(s)
 *   gameuiICharacterCustomizationSystem : 24 function(s)
 *
 * Every method - InitializeState, ReFinalizeState, GetState, all of them - lives on the
 * INTERFACE, and the concrete class the game hands back has an empty function list of its
 * own. CallVirtual looks the name up on the object's own type, finds nothing, and returns
 * false without calling anything. That is exactly what happened on Cam's first test:
 *
 *   [Character] InitializeState BEGIN
 *   [Character] Local appearance restore FAILED: InitializeState could not be called
 *
 * So the function is resolved against the interface class explicitly and invoked on the
 * instance, the same way OnConnected/OnDisconnected are called further down this file.
 *
 * Returns false and says which half failed - a name that does not resolve is a different
 * problem from a call the engine refused, and last time the two were indistinguishable.
 */
static bool CallCustomizationFunction(Red::game::ui::CharacterCustomizationSystem* apSystem,
                                      const char* acpName)
{
    if (!apSystem)
        return false;

    auto* pRtti = Red::CRTTISystem::Get();
    if (!pRtti)
    {
        spdlog::error("[Character] no RTTI system - cannot call {}", acpName);
        return false;
    }

    auto* pClass = pRtti->GetClass("gameuiICharacterCustomizationSystem");
    if (!pClass)
    {
        spdlog::error("[Character] no RTTI class gameuiICharacterCustomizationSystem - cannot call {}",
                      acpName);
        return false;
    }

    auto* pFunc = pClass->GetFunction(acpName);
    if (!pFunc)
    {
        spdlog::error("[Character] gameuiICharacterCustomizationSystem has no function '{}'", acpName);
        return false;
    }

    RED4ext::StackArgs_t args;
    return ExecuteFunction(apSystem, pFunc, nullptr, args);
}

/**
 * The customization state the GAME uses during gameplay.
 *
 * Not the same thing as GetCustomizationState(), which reads the raw pointer at
 * (ccSystem + 0x78). That one is null in ordinary play - which is what every
 * "CustomizationState was null" line in the logs has been telling us - and I took it as
 * proof that no state exists outside the creator. It is not.
 *
 * The game's own code disagrees. equipmentSystem.script:4992 calls GetState() while
 * working out a hair suffix for an equipped item, which happens constantly during normal
 * play, and then reads tags off the result. So a state IS reachable in-game; it is just
 * reachable through the RTTI accessor rather than that offset.
 *
 * Returns an empty handle if the call fails or the state is genuinely absent.
 */
static Red::Handle<Red::game::ui::CharacterCustomizationState> GetLiveCustomizationState(
    Red::game::ui::CharacterCustomizationSystem* apSystem)
{
    Red::Handle<Red::game::ui::CharacterCustomizationState> state;

    if (!apSystem)
        return state;

    auto* pRtti = Red::CRTTISystem::Get();
    if (!pRtti)
        return state;

    auto* pClass = pRtti->GetClass("gameuiICharacterCustomizationSystem");
    if (!pClass)
        return state;

    auto* pFunc = pClass->GetFunction("GetState");
    if (!pFunc)
    {
        spdlog::error("[Character] gameuiICharacterCustomizationSystem has no function 'GetState'");
        return state;
    }

    RED4ext::StackArgs_t args;
    if (!ExecuteFunction(apSystem, pFunc, &state, args))
    {
        spdlog::error("[Character] GetState could not be called");
        return {};
    }

    return state;
}

void NetworkWorldSystem::ApplyStoredAppearance()
{
    // Nothing stored is the normal case for a brand new character: the creator has just
    // built a body and it is the correct one. Leave it alone.
    if (m_restoreAppearance.empty())
        return;

    // Once per character, never once per frame.
    //
    // InitializeState and ReFinalizeState rebuild the player's body. Running them again
    // because a duplicate update arrived, or because the settle loop ticked twice, would
    // tear down and rebuild a body that is already correct - and this is the one code path
    // here that operates on the live player rather than a spare puppet.
    if (m_appearanceRestore == AppearanceRestore::Applying ||
        m_appearanceRestore == AppearanceRestore::Applied)
    {
        spdlog::info("[Character] stored appearance already {} - ignoring",
                     m_appearanceRestore == AppearanceRestore::Applied ? "applied" : "in progress");
        return;
    }

    // Refuse a blob that belongs to a different session's character.
    //
    // The remote player id is reassigned on every spawn - 2000000dc became 3000000dc within
    // one of Cam's sessions - so it doubles as a revision token without touching the wire.
    // A late update for the character somebody just left must not repaint the one they are
    // now playing.
    if (m_appearanceRestoreFor != 0 && m_remotePlayerId && m_appearanceRestoreFor != *m_remotePlayerId)
    {
        spdlog::warn("[Character] discarding a stored appearance for id {} - we are now playing {}",
                     m_appearanceRestoreFor, *m_remotePlayerId);
        m_restoreAppearance.clear();
        m_restoredLook.clear();
        m_templateLook.clear();
        m_appearanceRestoreFor = 0;
        return;
    }

    // NOT READY is not the same as FAILED, and conflating them cost us the character.
    //
    // On a fresh connect the server sends the appearance while the player is still on the
    // MAIN MENU - MpLoadMultiplayerWorld has not loaded the world yet. There is no live
    // customization state to write into at that moment, and there cannot be. From Cam's
    // log on 2026-09-01, in this exact order:
    //
    //   00:13:34.156  server sent 9206 bytes of our own stored appearance
    //   00:13:35.164  Local appearance restore BEGIN - 9206 bytes
    //   00:13:35.164  FAILED: GetState returned nothing
    //   00:13:36.063  [OwnSave] loading 'AutoSave-12'      <- the world arrives AFTER
    //
    // The old code took the bytes with std::move BEFORE trying, so that doomed first
    // attempt consumed the only copy. By the time a world existed there was nothing left
    // to apply, OnBeforeWorldDetach cleared the (already empty) buffer, and the player
    // ended up looking like whatever save happened to load. Not their character, and not
    // the template either - a third person entirely, which is exactly what Cam reported.
    //
    // So: ask whether the engine can take an appearance at all BEFORE spending the bytes.
    // If it cannot, leave everything untouched and let the settle loop come back once the
    // world is up. Silent after the first line, because this is called repeatedly.
    if (!Red::GetGameSystem<Red::game::ui::CharacterCustomizationSystem>() ||
        !GetLiveCustomizationState(Red::GetGameSystem<Red::game::ui::CharacterCustomizationSystem>()))
    {
        if (!m_appearanceWaitLogged)
        {
            m_appearanceWaitLogged = true;
            spdlog::info("[Character] appearance held - no live customization state yet (still at the menu, "
                         "or the world has not attached). Keeping the {} bytes for when it is.",
                         m_restoreAppearance.size());
        }

        return;
    }

    m_appearanceWaitLogged = false;

    // Copied, not taken. The clear happens only once the apply has actually SUCCEEDED -
    // see the Applied assignment at the end. A failure now leaves the bytes in place so
    // the next attempt has something to work with.
    const auto bytes = m_restoreAppearance;

    m_appearanceRestore = AppearanceRestore::Applying;
    m_liveStateIsCharacter = false;

    // Stage by stage, deliberately verbose.
    //
    // Every step below is an engine call on the LIVE player, and none of it has run in
    // production before. If this goes wrong the log has to say which stage, because a
    // half-applied appearance looks like a dozen other bugs - wrong face, missing limbs,
    // naked, or correct until something rebuilds it a second later. "It failed" is not a
    // diagnosis; "it failed at ReFinalizeState" is.
    spdlog::info("[Character] Local appearance restore BEGIN - {} bytes", bytes.size());

    const auto fail = [this](const char* acpStage)
    {
        m_appearanceRestore = AppearanceRestore::Failed;
        spdlog::error("[Character] Local appearance restore FAILED: {}", acpStage);
    };

    auto ccSystem = Red::GetGameSystem<Red::game::ui::CharacterCustomizationSystem>();

    if (!ccSystem)
    {
        fail("no CharacterCustomizationSystem");
        return;
    }

    // Ask the game for the state the way the GAME asks for it.
    //
    // The previous attempt called InitializeState first, on the theory that no state exists
    // outside the creator - because GetCustomizationState(), which reads (ccSystem + 0x78),
    // is null during play. The engine refused InitializeState every time, and I read that
    // as "this cannot be done in gameplay".
    //
    // That was wrong, and the game's own scripts say so. equipmentSystem.script:4992 calls
    // GetState() to work out a hair suffix while equipping an item - ordinary gameplay, many
    // times a session - and then reads tags off what comes back. A state IS reachable in
    // play; it is reachable through the RTTI accessor, not through that offset.
    //
    // So: no InitializeState. Just take the live state and write into it.
    spdlog::info("[Character] GetState BEGIN");

    auto liveState = GetLiveCustomizationState(ccSystem);

    if (!liveState)
    {
        fail("GetState returned nothing - no live customization state to write into");
        return;
    }

    spdlog::info("[Character] GetState COMPLETE - live state present");

    // Kept in the same shape as before so the stages below read unchanged.
    auto* stateHandle = &liveState;

    if (!stateHandle || !stateHandle->instance)
    {
        fail("GetState returned a handle with no instance");
        return;
    }

    // Serialising a NULL instance crashes the game, which is why the check above is not
    // decoration. CharacterCustomizationState_Serialize runs both directions: a CMPWriter
    // serialises out, a CMPReader reads in. This is the same call AppearanceSystem uses to
    // dress a remote puppet, pointed at the local player's live state instead.
    // Snapshot the live state BEFORE touching it, so a failed apply can be undone.
    //
    // This is not defensive decoration - the previous build did real damage without it.
    // Deserialising sets isBodyGenderMale on a live state that the game reads for equipment
    // and body-part resolution, and when ReFinalizeState then refused, the player was left
    // half-converted: Cam got the template's body with male anatomy, no arms, and hair that
    // appeared in the inventory screen and vanished on a motorcycle.
    //
    // A half-applied appearance is worse than none, and worse still here because of the
    // standing rule - Cam, emphatically: "do NOT use Phantom Veronicas character for
    // ANYTHING". Leaving somebody wearing a mangled version of the template is exactly what
    // that forbids. So: if we cannot finish, we put it back the way we found it.
    auto snapshot = CMPWriter();
    CharacterCustomizationState_Serialize(stateHandle->instance, &snapshot);

    const bool haveSnapshot = !snapshot.bytes.empty();

    if (!haveSnapshot)
    {
        spdlog::warn("[Character] could not snapshot the live state - refusing to write, because a "
                     "half-applied appearance cannot be undone");
        m_appearanceRestore = AppearanceRestore::Failed;
        return;
    }

    // Off 2.31 the write below does not change the body on screen, so the template the snapshot
    // just read is still what the player sees. DressLocalBodyFromStoredLook needs both halves.
    if (!IsGame231Layout())
    {
        m_restoredLook = bytes;
        m_templateLook = snapshot.bytes;
    }

    spdlog::info("[Character] Deserialize ccstate BEGIN");

    auto reader = CMPReader(bytes);
    CharacterCustomizationState_Serialize(stateHandle->instance, &reader);

    spdlog::info("[Character] Deserialize ccstate COMPLETE - body is {}",
                 stateHandle->instance->isBodyGenderMale ? "male" : "female");

    // Rebuild the body from what was just read in.
    // Commit. Three candidates:
    //
    //   ReFinalizeState                    - what the body-morph menu calls
    //   FinalizeState                      - what the creator's summary menu calls
    //   InitializeOptionsFromFinalizedState
    //
    // CORRECTED 2026-11-05: the first two were never refused by the engine - they never RAN.
    // Both return Bool, CallCustomizationFunction passes no out-value, and the SDK's
    // ExecuteFunction returns false without calling a function that has a return type and
    // nowhere to put it (RED4ext.SDK Scripting/Utils-inl.hpp). So every run "accepts"
    // InitializeOptionsFromFinalizedState, the void one, which updates the data and does not
    // rebuild the body. Do NOT simply pass an out-value: the mirror calls InitOpts BEFORE
    // ReFinalize (BodyMorphMenu.script), and ReFinalize on its own may blank the state. Atlas
    // on-2-5-a-player-sees-themself-as-the-template-body-while-eve has both routes;
    // DressLocalBodyFromStoredLook is the first.
    spdlog::info("[Character] commit BEGIN - trying ReFinalizeState, FinalizeState, "
                 "InitializeOptionsFromFinalizedState");

    const char* committed = nullptr;

    for (const char* candidate : {"ReFinalizeState", "FinalizeState", "InitializeOptionsFromFinalizedState"})
    {
        if (CallCustomizationFunction(ccSystem, candidate))
        {
            committed = candidate;
            break;
        }

        spdlog::info("[Character] commit: {} not run (returns Bool, called with no out-value)", candidate);
    }

    if (!committed)
    {
        // PUT IT BACK. The state currently holds this character's appearance and the engine
        // will not rebuild the body from it, so leaving it would hand the player a hybrid -
        // the template's body wearing somebody else's gender. That is the exact failure Cam
        // reported, and the exact thing the "never use her character" rule forbids.
        auto undo = CMPReader(snapshot.bytes);
        CharacterCustomizationState_Serialize(stateHandle->instance, &undo);

        fail("no commit call was accepted (ReFinalizeState, FinalizeState and "
             "InitializeOptionsFromFinalizedState all refused) - the live state has been put back "
             "as it was, so nothing is half-applied");
        return;
    }

    spdlog::info("[Character] commit COMPLETE - accepted by {}", committed);

    // NOW the bytes are spent. Held until this point on purpose: every early return above
    // is a reason to try again later, and the version that consumed them up front turned
    // one badly-timed attempt into a permanently lost appearance.
    m_restoreAppearance.clear();

    m_appearanceRestore = AppearanceRestore::Applied;

    // The live state now holds this character's stored look - which is what lets a 2.5 save
    // read it back (and is how a 2.31-era look is re-saved in the 2.5 format).
    m_liveStateIsCharacter = true;
    m_liveStateIsMale = stateHandle->instance->isBodyGenderMale;

    // Deliberately NOT phrased as "the character now looks right".
    //
    // Every call above returning true proves the engine accepted the instructions, not that
    // the player on screen is the right person. Those are different claims and only one of
    // them can be checked from here.
    spdlog::info("[Character] Local appearance restore COMPLETE - {} bytes applied ({}). This is "
                 "technical success only; the body on screen still has to be looked at.",
                 bytes.size(), stateHandle->instance->isBodyGenderMale ? "male" : "female");
}

/**
 * EXPERIMENT - put the stored look on your OWN body the way everybody else's is put on theirs.
 *
 * On 2.5 each player sees the others as their real characters and themselves as the template
 * body. The remote path works because it never touches a live state: it reads the stored look
 * into a FRESH state, asks that state for its appearance keys, and hands them to the engine's
 * appearance changer for the puppet. This does the same for the local player. The live state
 * is left exactly as ApplyStoredAppearance left it, so the 90-second save stays
 * possessions-only and the look the server holds cannot be written over from here.
 *
 * Two variants, because nobody knows yet what the changer does with the keys it is told to
 * take off. Remote puppets pass none and come out right, so "new keys only" is the proven
 * shape. If that leaves the template's parts showing through, "replace" also passes the
 * template's keys, read from the snapshot ApplyStoredAppearance took before it wrote anything.
 *
 * Reached only from the admin overlay (DebugService), one press at a time, so nobody gets it
 * by accident and a bad result costs one session. INFERRED odds: about 70% for a female
 * character; about 35% for a male one such as Pajeet, whose keys go onto the single female
 * template rig. What to look for, in the log and on screen, is on the Atlas branch
 * on-2-5-a-player-sees-themself-as-the-template-body-while-eve.
 */
void NetworkWorldSystem::DressLocalBodyFromStoredLook(bool aReplaceTemplateKeys)
{
    const char* mode = aReplaceTemplateKeys ? "replacing the template's keys" : "new keys only";
    spdlog::info("[Character] local dressing BEGIN ({})", mode);

    if (IsGame231Layout())
    {
        spdlog::info("[Character] local dressing: nothing to test on 2.31, where the restore rebuilds the body itself");
        return;
    }

    if (m_appearanceRestore != AppearanceRestore::Applied || m_restoredLook.empty() || m_templateLook.empty())
    {
        spdlog::warn("[Character] local dressing: no stored look was restored this session (stored {} bytes, "
                     "template {} bytes) - enter the city as a saved character first",
                     m_restoredLook.size(), m_templateLook.size());
        return;
    }

    const auto system = Red::GetGameSystem<Game::PlayerSystem>();
    Red::Handle<Red::GameObject> player;

    if (system)
        system->GetLocalPlayerControlledGameObject(player);

    if (!player)
    {
        spdlog::warn("[Character] local dressing: no local player to dress");
        return;
    }

    // The same read the remote path makes, including its refusal of a blob that does not
    // consume to the byte: garbage keys reaching the changer is a crash, not a wrong face.
    const auto load = [](const Vector<uint8_t>& aBytes, const char* acpWhat)
    {
        Red::Handle<Red::game::ui::CharacterCustomizationState> state;
        CreateHandle_CharacterCustomizationState(&state);

        if (!state.instance)
        {
            spdlog::error("[Character] local dressing: could not create a state for the {}", acpWhat);
            return Red::Handle<Red::game::ui::CharacterCustomizationState>{};
        }

        auto reader = CMPReader(aBytes);
        CharacterCustomizationState_Serialize(state.instance, &reader);

        if (!reader.IsOK() || reader.GetOffset() != aBytes.size())
        {
            spdlog::error("[Character] local dressing: the {} did not read cleanly (consumed {}/{} bytes, ok={})",
                          acpWhat, reader.GetOffset(), aBytes.size(), reader.IsOK());
            return Red::Handle<Red::game::ui::CharacterCustomizationState>{};
        }

        return state;
    };

    auto stored = load(m_restoredLook, "stored look");
    if (!stored)
        return;

    Red::Handle<Red::game::ui::CharacterCustomizationState> previous;
    if (aReplaceTemplateKeys)
    {
        previous = load(m_templateLook, "template snapshot");
        if (!previous)
            return;
    }

    // Heap-held and captured by the completion below, for the reason the remote path gives:
    // the changer may read the spans after this function has returned.
    using Key = Red::world::EntityAppearanceChangeParameter::Key;
    auto newKeys = std::make_shared<Red::DynArray<Key>>();
    auto oldKeys = std::make_shared<Red::DynArray<Key>>();

    CollectCustomizationKeys(stored.instance, *newKeys);
    if (previous)
        CollectCustomizationKeys(previous.instance, *oldKeys);

    spdlog::info("[Character] local keys old {} new {} - stored body {}, template body {}",
                 oldKeys->Size(), newKeys->Size(), stored.instance->isBodyGenderMale ? "male" : "female",
                 previous ? (previous.instance->isBodyGenderMale ? "male" : "female") : "not read");

    // Zero keys means the state resolved none of its options, and an empty change would leave
    // the template exactly where it is while looking like it ran.
    if (newKeys->Size() == 0)
    {
        spdlog::warn("[Character] local dressing: the stored look produced no keys - nothing scheduled");
        return;
    }

    auto changer = Red::GetRuntimeSystem<Red::world::RuntimeSystemEntityAppearanceChanger>();
    if (!changer)
    {
        spdlog::error("[Character] local dressing: no appearance changer");
        return;
    }

    Red::WeakHandle<Red::game::Object> weakHandle = player;
    Span<Key> old_keys = {.start = nullptr, .end = nullptr};
    if (oldKeys->Size() > 0)
        old_keys = {.start = oldKeys->Data(), .end = &oldKeys->Data()[oldKeys->Size()]};
    Span<Key> new_keys = {.start = newKeys->Data(), .end = &newKeys->Data()[newKeys->Size()]};

    const std::function<void(void)> callback = [stored, previous, newKeys, oldKeys, player](void)
    {
        spdlog::info("[Character] local dressing COMPLETE - the engine finished the change. This is technical "
                     "success only: look at the body in third person.");
    };

    ScheduleSynchronizedAppearanceChanges(changer, weakHandle, &old_keys, &new_keys, callback, 0);

    spdlog::info("[Character] local dressing scheduled ({}). Nothing was saved and the stored look is untouched.", mode);
}

/**
 * Sends the player's current appearance to the server as their character.
 *
 * Kept as a manual override - PollAppearanceChanges is what actually saves in normal use.
 * Useful when something has gone wrong and somebody needs to force it.
 */
void NetworkWorldSystem::SaveCharacterAppearance(bool aAutomatic)
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
    {
        spdlog::warn("[Character] not connected - cannot save the character");
        return;
    }

    auto ccSystem = Red::GetGameSystem<Red::game::ui::CharacterCustomizationSystem>();

    // WHICH state to read, and whether it may be read at all.
    //
    // 2.31: the creator's state at +0x78, empty outside the creator - unchanged.
    //
    // Anything else (2.5): +0x78 stays off - it is never empty in play and holds the template's
    // default body, which once overwrote Pajeet (GetCustomizationState answers "none" there).
    // The LIVE state comes from the engine's own accessor instead - the GetState the restore
    // already writes through - and only while it provably IS this character:
    //   - a stored look was restored this session, or a new character's creator body was
    //     captured (m_liveStateIsCharacter), and the body type has not changed since; or
    //   - a NEW character is being made (MarkNewCharacter; ClearNewCharacter disarms it when an
    //     existing character is entered), so the body is the one just built in the creator.
    // Anything else - a template body, a failed restore, a reload - is refused, as before. This
    // is what had stopped EVERY 2.5 save, possessions included, since the port (Atlas
    // on-2-5-no-inventory-money-perks-or-attributes-are-ever-saved).
    Red::Handle<Red::game::ui::CharacterCustomizationState> liveState;
    Red::Handle<Red::game::ui::CharacterCustomizationState>* stateHandle = nullptr;
    const char* source = "+0x78";

    // A NEW character's look exists in the live state at exactly one moment on 2.5: as the New
    // Game world (the one the creator built the body in) is torn down. Measured on test.91,
    // hezbollahcartel's log:
    //   - mid-creator, the 90-second autosave read a 23-byte unpopulated state (refused by the
    //     server's size floor) - too EARLY;
    //   - the pre-teardown save read his creator look (10263 bytes, female, fnv 074ece6197c293a3)
    //     and that is the save that created Pelayo - the RIGHT moment;
    //   - once the multiplayer world loads, the live state is the template's body until a restore
    //     writes a stored look into it (Pajeet's re-save carried the template woman's leftovers) -
    //     too LATE. test.92 allowed only this one and so blocked the moment that works.
    // So off 2.31 a new character is captured by the pre-detach save and nothing else.
    const bool creating = m_newCharacterPending && m_savingBeforeDetach;

    // A RESTORED character's look is not re-captured on 2.5: its possessions are saved and the
    // server keeps the stored look (an existing character saved with no ccstate). The restore
    // writes the stored look INTO a state that still holds the template's body, so re-saving
    // that state stored Pajeet merged with the default woman's leftover options (female_base,
    // breast, genitals - 6283 -> 6571 bytes, 2026-11-03). A clean 2.5 conversion of a stored
    // look needs the state emptied first; until then the look the server holds is the good copy.
    const bool possessionsOnly = !IsGame231Layout() && !creating && m_liveStateIsCharacter &&
                                 m_appearanceRestore == AppearanceRestore::Applied;

    if (IsGame231Layout())
    {
        stateHandle = GetCustomizationState(ccSystem);
    }
    else if (!possessionsOnly && (m_liveStateIsCharacter || creating))
    {
        liveState = GetLiveCustomizationState(ccSystem);
        stateHandle = &liveState;
        source = creating ? "the live state, new character" : "the live state, this character";

        // Body type is fixed at creation, so a change means the state now holds somebody else.
        if (m_liveStateIsCharacter && liveState && liveState.instance &&
            liveState.instance->isBodyGenderMale != m_liveStateIsMale)
        {
            spdlog::error("[Character] NOT saving - the live state's body is {} but this character's is {}, so it "
                          "is not this character any more",
                          liveState.instance->isBodyGenderMale ? "male" : "female",
                          m_liveStateIsMale ? "male" : "female");
            return;
        }
    }

    // GetCustomizationState() returns a pointer that can never be null; the instance
    // behind it can be, and is during ordinary gameplay. Serialising a null instance
    // crashes the game, so the instance is what gets checked.
    if (!possessionsOnly && (!stateHandle || !stateHandle->instance))
    {
        // AN AUTOMATIC SAVE FINDING NO STATE IS THE NORMAL CASE, NOT A FAILURE.
        //
        // The instance exists only while the creator or a mirror is open - the comment above
        // says so and the timer does not care. So the periodic save attempted it every ~90
        // seconds all session and logged an ERROR every time: 40-odd lines per session
        // claiming something was wrong when nothing was.
        //
        // That is worse than noise. On 2026-09-08 these were the only errors in the log
        // while a real bug was being chased, and they cost time being ruled out - and a
        // genuine capture failure would have looked exactly like them. An error that fires
        // constantly during correct operation trains everyone to ignore the one that matters.
        //
        // A DELIBERATE save still reports loudly, because there the state's absence means
        // the thing the player just asked for did not happen.
        if (aAutomatic)
            spdlog::debug("[Character] no customization state - normal outside the creator");
        else
            spdlog::error("[Character] no customization state to save");

        return;
    }

    auto writer = CMPWriter();

    if (!possessionsOnly)
        CharacterCustomizationState_Serialize(stateHandle->instance, &writer);

    if (!possessionsOnly && writer.bytes.empty())
    {
        spdlog::error("[Character] the customization state serialised to nothing - not saving");
        return;
    }

    // A fingerprint of every 2.5 capture. A new character's body is read from the live state
    // here for the first time on this game version; if one ever turns out to be the template's,
    // this line - size, body type, hash - is what proves it, and comparing hashes across
    // sessions shows whether a re-save changed anything.
    if (!possessionsOnly && !IsGame231Layout())
    {
        uint64_t fnv = 0xcbf29ce484222325ull;
        for (const auto byte : writer.bytes)
        {
            fnv ^= static_cast<uint8_t>(byte);
            fnv *= 0x100000001b3ull;
        }

        spdlog::info("[Character] capture from {}: {} bytes, {} body, fnv {:016x}", source, writer.bytes.size(),
                     stateHandle->instance->isBodyGenderMale ? "male" : "female", fnv);
    }

    client::SaveCharacterRequest request;

    if (possessionsOnly)
    {
        // No ccstate means "keep the stored look". The body type still goes, so the server's
        // body-flip guard checks this save exactly like any other.
        request.set_is_male(m_liveStateIsMale);
    }
    else
    {
        request.set_ccstate(writer.bytes);
        request.set_is_male(stateHandle->instance->isBodyGenderMale);
    }

    // Ask the script side to read the inventory first.
    //
    // Native cannot read it - the item API is script-only - and script cannot send it, so
    // the capture is requested here, synchronously, and lands in the buffers below before
    // this request is built.
    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "CaptureInventory");

    // Possessions ride along with the appearance save.
    //
    // The same message, rather than one of their own, because they are saved at the same
    // moments and for the same reason: this is the point at which the server is told what
    // this character IS. A separate message would be a second thing to keep in step, and
    // the two could then disagree about which character they described.
    //
    // Sent only when a capture actually ran. An empty list is ambiguous - it reads as
    // "owns nothing" and as "nobody looked" - and the server treats absence as "leave what
    // is stored alone" rather than emptying somebody's pockets.
    // AFTER the capture above, never before it.
    //
    // The first version set this beside set_is_male, several lines ahead of
    // CallVirtual("CaptureInventory") - the call that actually fills it in. So the request
    // always carried the "never reported" sentinel: the server logged "unsupported
    // lifepath (4294967295)" and granted no kit, while the client's own log showed it had
    // read the lifepath correctly (capture: lifepath 1, Nomad) a moment later. Both halves
    // were right; only the order was wrong.
    request.set_lifepath(m_capturedLifepath);

    if (m_hasCapturedPossessions)
    {
        request.set_inventory(m_capturedInventory);
        request.set_money(m_capturedMoney);

        // [MONEY] boundary 2 of 4: what actually leaves this client.
        spdlog::info("[MONEY] 2 wire: sending {} eddies with {} stack(s)", m_capturedMoney,
                     m_capturedInventory.size());
        request.set_proficiencies(m_capturedProficiencies);
        request.set_attributes(m_capturedAttributes);
        request.set_perks(m_capturedPerks);
        request.set_vehicles(m_capturedVehicles);

        // The district the capture saw, for the roster's "last seen". Only when the read
        // produced one - empty means it failed, and the server keeps what it had.
        if (!m_capturedLocation.empty())
            request.set_location(m_capturedLocation.c_str());

        request.set_automatic(aAutomatic);
    }

    // No name here either - same reason as PollAppearanceChanges. This path also serves
    // the first capture of a brand-new character (capture_only), and that case needs no
    // name from us: the server labels a nameless new character with the account username
    // and leaves NameChosen false, which is exactly what triggers the name prompt.

    service->Send(request);

    // From here the live state IS this new character, so later saves in this session (the
    // 90-second autosave, the disconnect save) may read it too - without this a new 2.5
    // character's first session would store its look once and none of its possessions after.
    if (creating)
    {
        m_liveStateIsCharacter = true;
        m_liveStateIsMale = stateHandle->instance->isBodyGenderMale;
    }

    if (possessionsOnly)
        spdlog::info("[Character] sent possessions to the server - the stored look is kept");
    else
        spdlog::info("[Character] sent {} bytes of appearance to the server", writer.bytes.size());
}

bool NetworkWorldSystem::IsConnected() const
{
    const auto& service = Core::Container::Get<NetworkService>();
    return service && service->IsConnected();
}

/**
 * Takes the server's roster whole, slots and all.
 *
 * The old code read characters[0] and threw the rest away, which was correct while the server
 * only ever sent one - and is exactly what a selector cannot work with.
 *
 * Called from both places the roster arrives: the authentication reply, which is the earlier
 * and is what the main menu draws from before anyone asks for anything, and
 * NotifyCharacterList, which is the answer to a select or a delete. One implementation, so
 * the two cannot drift.
 */
void NetworkWorldSystem::AdoptRoster(const Vector<server::CharacterSummary>& acCharacters,
                                     int32_t aSlots)
{
    // Only believe a sane allowance. Zero would draw no slots at all and hide every
    // character the account has; a negative one is nonsense. An older server sends nothing,
    // which arrives as zero, and one slot is the honest reading of that.
    m_characterSlots = aSlots > 0 ? aSlots : 1;

    m_roster.clear();
    m_roster.reserve(acCharacters.size());

    for (const auto& summary : acCharacters)
    {
        RosterEntry entry;
        entry.Id = summary.get_id().c_str();
        entry.Name = summary.get_name().c_str();
        entry.Level = summary.get_level();
        entry.Slot = summary.get_slot();
        entry.SpawnedBefore = summary.get_spawned_before();
        entry.Active = summary.get_is_active();
        entry.IsMale = summary.get_is_male();
        entry.Lifepath = summary.get_lifepath().c_str();

        for (const auto& attribute : summary.get_attributes())
        {
            RosterEntry::Attribute held;
            held.Type = attribute.get_type();
            held.Value = attribute.get_value();
            entry.Attributes.push_back(held);
        }

        for (const auto& proficiency : summary.get_proficiencies())
        {
            RosterEntry::Proficiency held;
            held.Type = proficiency.get_type();
            held.Level = proficiency.get_level();
            entry.Proficiencies.push_back(held);
        }

        entry.PlayTimeSeconds = summary.get_play_time_seconds();
        entry.LastLocation = summary.get_last_location().c_str();

        m_roster.push_back(std::move(entry));
    }

    // Sorted by slot, with a TOTAL order.
    //
    // Slot alone is not one: two rows reported for the same slot would swap places between
    // redraws on arrival order alone, which reads on screen as rows moving by themselves.
    // The id is the tie-break because it is the only field guaranteed unique.
    std::sort(m_roster.begin(), m_roster.end(),
              [](const RosterEntry& a, const RosterEntry& b)
              {
                  if (a.Slot != b.Slot)
                      return a.Slot < b.Slot;
                  return a.Id < b.Id;
              });

    spdlog::info("[Character] roster: {} character(s), {} slot(s)", m_roster.size(),
                 m_characterSlots);
}

/**
 * The roster, read out one scalar at a time.
 *
 * Every accessor bounds-checks and answers a harmless default rather than reaching past the
 * end. redscript has no exceptions to catch and a bad index here would take the whole script
 * VM with it - and the caller most likely to pass one is a selector drawing four rows against
 * a roster that just shrank because somebody deleted a character.
 */
Red::CString NetworkWorldSystem::GetRosterId(uint32_t aIndex) const
{
    return aIndex < m_roster.size() ? Red::CString(m_roster[aIndex].Id.c_str()) : Red::CString("");
}

Red::CString NetworkWorldSystem::GetRosterName(uint32_t aIndex) const
{
    return aIndex < m_roster.size() ? Red::CString(m_roster[aIndex].Name.c_str()) : Red::CString("");
}

Red::CString NetworkWorldSystem::GetRosterLifepath(uint32_t aIndex) const
{
    // Empty on a bad index, and empty is also what an older server sends - the selector has
    // to treat "no lifepath" as a normal row rather than a broken one either way.
    return aIndex < m_roster.size() ? Red::CString(m_roster[aIndex].Lifepath.c_str()) : Red::CString("");
}

int32_t NetworkWorldSystem::GetRosterLevel(uint32_t aIndex) const
{
    return aIndex < m_roster.size() ? m_roster[aIndex].Level : 0;
}

int32_t NetworkWorldSystem::GetRosterSlot(uint32_t aIndex) const
{
    // -1 rather than 0 for a bad index. Zero is a REAL slot, and a selector that read it as
    // one would offer to delete the character in slot 0 when asked about a row that is not
    // there.
    return aIndex < m_roster.size() ? m_roster[aIndex].Slot : -1;
}

bool NetworkWorldSystem::IsRosterActive(uint32_t aIndex) const
{
    return aIndex < m_roster.size() && m_roster[aIndex].Active;
}

bool NetworkWorldSystem::HasRosterSpawnedBefore(uint32_t aIndex) const
{
    return aIndex < m_roster.size() && m_roster[aIndex].SpawnedBefore;
}

bool NetworkWorldSystem::IsRosterMale(uint32_t aIndex) const
{
    return aIndex < m_roster.size() && m_roster[aIndex].IsMale;
}

/**
 * "Play as the character in this slot."
 *
 * A REQUEST. It returns nothing because there is nothing to return yet: the server decides,
 * and the answer arrives as a fresh roster or as a refusal carried on it. A caller that
 * treats the absence of an error here as success is reading a sent packet as a verdict.
 */
void NetworkWorldSystem::SelectCharacterSlot(int32_t aSlot)
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    client::SelectCharacterRequest request;
    request.set_slot(aSlot);
    service->Send(request);

    spdlog::info("[Character] asked the server to select slot {}", aSlot);
}

/**
 * "Delete the character in this slot."
 *
 * Also a request, and deliberately not guarded here beyond the connection check: the server
 * re-resolves the slot to a character and refuses an empty one, a slot out of range, or a
 * deletion attempted while the player is standing in the world as that character. A check
 * here would be a courtesy, not a control.
 */
void NetworkWorldSystem::DeleteCharacterSlot(int32_t aSlot)
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    client::DeleteCharacterRequest request;
    request.set_slot(aSlot);
    service->Send(request);

    spdlog::info("[Character] asked the server to delete slot {}", aSlot);
}

void NetworkWorldSystem::EnterCharacterState(CharacterState aNext, const char* acpWhy)
{
    if (m_characterState == aNext)
        return;

    // Warn on the one transition that has already cost a character, so it is impossible to
    // read a log of that session and miss the moment it went wrong.
    const bool losingTheBody = m_characterState == CharacterState::Live &&
                               aNext == CharacterState::Detached;

    if (losingTheBody)
    {
        spdlog::warn("[Character] {} -> {} ({}) - the body in the world is no longer this "
                     "character; saving is refused until a restore says otherwise",
                     CharacterStateName(m_characterState), CharacterStateName(aNext), acpWhy);
    }
    else
    {
        spdlog::info("[Character] {} -> {} ({})", CharacterStateName(m_characterState),
                     CharacterStateName(aNext), acpWhy);
    }

    m_characterState = aNext;
}

void NetworkWorldSystem::SetCharacterStatus(bool aHasCharacter, const char* acName, int32_t aLevel,
                                            bool aSpawnedBefore)
{
    m_characterStatusKnown = true;
    m_hasCharacter = aHasCharacter;
    m_characterName = acName ? acName : "";
    m_characterLevel = aLevel;
    m_characterSpawnedBefore = aSpawnedBefore;

    spdlog::info("[Character] server reports: {}{}", aHasCharacter ? "has a character" : "no character",
                 aHasCharacter ? fmt::format(" - '{}' level {}, {}", m_characterName, aLevel,
                                             aSpawnedBefore ? "played before" : "never spawned")
                               : "");
}

// ---------------------------------------------------------------------------
// Voice
// ---------------------------------------------------------------------------

void NetworkWorldSystem::VoiceRefreshDevices()
{
    m_voiceInputs = m_voice.EnumerateInputDevices();
    m_voiceOutputs = m_voice.EnumerateOutputDevices();

    spdlog::info("[Voice] {} microphone(s), {} output(s)", m_voiceInputs.size(), m_voiceOutputs.size());

    for (const auto& device : m_voiceInputs)
    {
        spdlog::info("[Voice]   in  {}{}{}", device.Name,
                     device.IsDefault ? " (default)" : "",
                     device.LooksLikeLoopback ? " [SYSTEM AUDIO]" : "");
    }
}

Red::CString NetworkWorldSystem::VoiceInputName(uint32_t aIndex) const
{
    return aIndex < m_voiceInputs.size() ? Red::CString(m_voiceInputs[aIndex].Name.c_str()) : Red::CString("");
}

Red::CString NetworkWorldSystem::VoiceInputId(uint32_t aIndex) const
{
    return aIndex < m_voiceInputs.size() ? Red::CString(m_voiceInputs[aIndex].Id.c_str()) : Red::CString("");
}

bool NetworkWorldSystem::VoiceInputIsDefault(uint32_t aIndex) const
{
    return aIndex < m_voiceInputs.size() && m_voiceInputs[aIndex].IsDefault;
}

bool NetworkWorldSystem::VoiceInputIsLoopback(uint32_t aIndex) const
{
    return aIndex < m_voiceInputs.size() && m_voiceInputs[aIndex].LooksLikeLoopback;
}

Red::CString NetworkWorldSystem::VoiceOutputName(uint32_t aIndex) const
{
    return aIndex < m_voiceOutputs.size() ? Red::CString(m_voiceOutputs[aIndex].Name.c_str()) : Red::CString("");
}

Red::CString NetworkWorldSystem::VoiceOutputId(uint32_t aIndex) const
{
    return aIndex < m_voiceOutputs.size() ? Red::CString(m_voiceOutputs[aIndex].Id.c_str()) : Red::CString("");
}

bool NetworkWorldSystem::VoiceStartCapture(const Red::CString& acDeviceId)
{
    return m_voice.StartCapture(acDeviceId.c_str());
}

void NetworkWorldSystem::VoiceStopCapture()
{
    m_voice.StopCapture();
}

bool NetworkWorldSystem::VoiceIsCapturing() const
{
    return m_voice.IsCapturing();
}

float NetworkWorldSystem::VoiceInputLevel()
{
    return m_voice.ReadInputPeak();
}

Red::CString NetworkWorldSystem::VoiceLastError() const
{
    return Red::CString(m_voice.GetLastError().c_str());
}

void NetworkWorldSystem::DeleteCharacter()
{
    const auto& service = Core::Container::Get<NetworkService>();

    if (!service || !service->IsConnected())
    {
        spdlog::warn("[Character] delete requested with no connection");
        return;
    }

    spdlog::info("[Character] asking the server to delete this account's character");

    client::DeleteCharacterRequest request;
    service->Send(request);
}

void NetworkWorldSystem::LeaveWorld()
{
    const auto& service = Core::Container::Get<NetworkService>();

    if (!service || !service->IsConnected())
        return;

    // Tell the server we are at the selector; it releases our puppet so select/delete/
    // appearance-swap are no longer refused with "leave the world first". Idempotent - the
    // server no-ops if we are not embodied.
    client::LeaveWorldRequest request;
    service->Send(request);

    // The server has just destroyed the body. So the next PLAY owes it a new spawn, and until
    // that is answered nothing we send can be about an entity that still exists.
    service->HoldSpawnUntilEntry();
    m_leftWorld = true;

    spdlog::info("[Character] told the server we left the world (back at the selector)");
}

void NetworkWorldSystem::HandleCharacterList(const PacketEvent<server::NotifyCharacterList>& aMessage)
{
    m_characterError = aMessage.get_error().c_str();

    const auto& characters = aMessage.get_characters();

    // The roster arrives on TWO messages - the authentication reply and this one - so the
    // adoption lives in one place rather than being written twice and drifting.
    AdoptRoster(characters, m_characterSlots);

    if (characters.empty())
    {
        SetCharacterStatus(false, "", 0, false);
    }
    else
    {
        // The ACTIVE one drives the old single-character status, not whichever arrived
        // first. With one character those are the same row; with four they are not, and
        // every existing caller of HasCharacter/GetCharacterName means "the one I am
        // playing".
        const server::CharacterSummary* pActive = &characters[0];

        for (const auto& summary : characters)
        {
            if (summary.get_is_active())
            {
                pActive = &summary;
                break;
            }
        }

        SetCharacterStatus(true, pActive->get_name().c_str(), pActive->get_level(),
                           pActive->get_spawned_before());
    }

    if (!m_characterError.empty())
        spdlog::warn("[Character] the server refused: {}", m_characterError);
}

void NetworkWorldSystem::EnterWorld()
{
    const auto& service = Core::Container::Get<NetworkService>();

    if (!service || !service->IsConnected())
    {
        spdlog::warn("[Character] EnterWorld with no connection - nothing to announce");
        return;
    }

    // Only when one is actually owed. Entering the world by a route that already spawned -
    // the old in-world connect path - must not send a second announcement, which would
    // tell everybody to build a second puppet for this player.
    if (!service->IsSpawnDeferred())
        return;

    spdlog::info("[Character] entering the world - sending the spawn held back at the selector");

    // The capture at connect time said no, because this connection began at the menu. This
    // is the yes: a character has been chosen and there is a world to stand in.
    service->AuthorizeSpawn();
    service->SendSpawnCharacterRequest();
}

bool NetworkWorldSystem::ConsumeJoinRequest()
{
    // Deliberately one-shot. Loading a save from the MULTIPLAYER entry should connect;
    // loading another save afterwards from the pause menu should not silently reconnect
    // someone who never asked for it a second time.
    const bool requested = m_joinRequested;
    m_joinRequested = false;

    return requested;
}

void NetworkWorldSystem::OnAfterWorldDetach()
{
    if (Settings::IsDisabled())
    {
        return;
    }
    spdlog::info("[NetworkWorldSystem] OnAfterWorldDetach");
    m_ready = false;
    // Anything still queued belongs to the world we just left.
    m_pendingSpawns.clear();

    m_interpolationSystem->OnAfterWorldDetach();
    m_chatSystem->OnAfterWorldDetach();
    m_vehicleSystem->OnAfterWorldDetach();

    m_remotePlayerId = std::nullopt;

    IGameSystem::OnAfterWorldDetach();
}

void NetworkWorldSystem::OnBeforeWorldDetach(RED4ext::world::RuntimeScene* aScene)
{
    if (Settings::IsDisabled())
    {
        return;
    }

    // Stand everything down BEFORE the engine starts destroying entities. A quit (or a
    // death-reload, or a server switch) tears the world apart while remote puppets are
    // still live - and until now our animation hook, interpolation pass and vehicle
    // bookkeeping kept driving them straight into that teardown. zeldfep's 2026-08-21
    // 01:30 crash-on-quit ends exactly one line into the detach with no stage named,
    // which is why every stage announces itself here: the next teardown death names
    // its killer instead of ending the log mid-sentence.
    // The character we restored does NOT survive this.
    //
    // This is what destroyed Cam's character on 27 August. He connected, the server
    // restored him correctly (13 stacks, 20000 eddies), and then he pressed join from the
    // main menu - which detaches the world and reloads it from the local save. The player
    // standing there afterwards was the singleplayer template, not his character. Seventy
    // seconds later the disconnect save captured THAT and sent it to the server:
    //
    //   22:10:41  server sent  13 stack(s) and 20000 eddies   <- his character
    //   22:11:53  captured    409 stack(s) and   872 eddies   <- the template
    //   22:11:53  sent 9141 bytes of appearance to the server <- overwritten
    //
    // He lost a character and had to build it again. Nothing checked that the body being
    // saved was still the one the server handed us; the only guard was m_restorePending,
    // which the restore had already cleared an hour earlier.
    //
    // SAVE FIRST. This is the last moment the body in the world is still yours.
    //
    // A detach is the final instant before the engine rebuilds everything from the local
    // save, so right here the player standing there is still the server's character - and a
    // moment later they are the singleplayer V. That makes this both the safest place to
    // save and the last useful one.
    //
    // It has to happen here rather than only in Disconnect(), because not every exit goes
    // through Disconnect() first. Quitting to desktop and quitting to the main menu tear the
    // world down on the engine's schedule; if the detach ran first, the guard below would
    // (correctly) refuse the later save and the session's progress would be lost. Cam asked
    // for exactly this - "make sure the game saves when you quit the game" - and without it
    // the fix for the overwrite bug would have quietly introduced a losing-your-shopping bug.
    //
    // Note this also makes the ORIGINAL data loss impossible twice over: pressing join from
    // the main menu now saves the real character here, before the reload, instead of saving
    // the template seventy seconds later.
    {
        const auto& service = Core::Container::Get<NetworkService>();

        if (service && service->IsConnected() && !m_restorePending && MaySaveCharacter())
        {
            spdlog::info("[Inventory] saving before the world is torn down");

            // Marks the one moment a NEW character's creator look can be read on 2.5 - see
            // SaveCharacterAppearance.
            m_savingBeforeDetach = true;
            SaveCharacterAppearance(true);
            m_savingBeforeDetach = false;
        }
    }

    // So a detach revokes the claim. Saving is allowed again only when a restore completes
    // and makes it true once more.
    EnterCharacterState(CharacterState::Detached, "world detach");

    // The appearance restore starts over with the next spawn. The body it applied is being
    // destroyed along with the rest of the world, so "already Applied" would be a lie the
    // moment the new one loads - and it would suppress the restore that the reloaded player
    // actually needs.
    m_appearanceRestore = AppearanceRestore::NotStarted;
    m_appearanceRestoreFor = 0;
    m_restoreAppearance.clear();
    m_restoredLook.clear();
    m_templateLook.clear();
    m_liveStateIsCharacter = false;

    spdlog::info("[Detach] stand-down: silencing the animation hook");
    App::PuppetRegistry::Clear();
    App::PuppetRegistry::ClearDrivers();
    App::ServerIdRegistry::Clear();

    spdlog::info("[Detach] stand-down: stopping interpolation");
    m_interpolationSystem->OnDisconnected();

    spdlog::info("[Detach] stand-down: dropping vehicle state");
    m_vehicleSystem->OnDisconnected();

    spdlog::info("[Detach] engine detach");
    IGameSystem::OnBeforeWorldDetach(aScene);

    spdlog::info("[Detach] appearance detach");
    m_appearanceSystem->OnBeforeWorldDetach(aScene);

    spdlog::info("[Detach] done - the engine owns the teardown from here");
}

void NetworkWorldSystem::HandleVehicleControlAssigned(const PacketEvent<server::NotifyVehicleControlAssigned>& aMessage)
{
    // The server has made this player the driver of a car they are already sitting in.
    // Getting them into the actual seat is script work - the mounting facility is not
    // reachable from here - so this only has to find the local entity and ask.
    const auto entity = GetEntityByServerId(aMessage.get_vehicle_id());

    if (!entity)
    {
        spdlog::warn("[Vehicle] promoted to driver of {} but we have no such vehicle",
                     aMessage.get_vehicle_id());
        return;
    }

    const auto* pEntityComponent = entity.get<EntityComponent>();
    if (!pEntityComponent)
        return;

    spdlog::info("[Vehicle] promoted to driver of {} - taking the seat", aMessage.get_vehicle_id());

    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "TakeDriverSeat", pEntityComponent->Id);
}

void NetworkWorldSystem::SendWeaponEvent(uint32_t aKind, uint64_t aWeaponId, uint32_t aMagazine, uint32_t aReserve)
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    if (!pNetworkService || !pNetworkService->IsConnected())
        return;

    client::WeaponEventRequest request;
    request.set_kind(aKind);
    request.set_weapon_id(aWeaponId);
    request.set_magazine_ammo(aMagazine);
    request.set_reserve_ammo(aReserve);
    request.set_sequence(++m_weaponSequence);
    request.set_client_tick(GetTick());

    pNetworkService->Send(request);
}

void NetworkWorldSystem::SendQuickhackRequest(uint64_t aTargetServerId, uint64_t aQuickhackId, float aRamCost)
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    if (!pNetworkService || !pNetworkService->IsConnected() || aTargetServerId == 0)
        return;

    client::QuickhackRequest request;
    request.set_target_id(aTargetServerId);
    request.set_quickhack_id(aQuickhackId);
    request.set_ram_cost(aRamCost);
    request.set_sequence(++m_quickhackSequence);

    pNetworkService->Send(request);

    spdlog::info("[Combat] quickhack request on entity {} - reported cost {:.1f}", aTargetServerId, aRamCost);
}

void NetworkWorldSystem::SendStatusEffect(uint64_t aTargetServerId, uint64_t aEffectId, uint32_t aStacks,
                                          uint64_t aSourceId)
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    if (!pNetworkService || !pNetworkService->IsConnected() || aTargetServerId == 0 || aEffectId == 0)
        return;

    client::StatusEffectRequest request;
    request.set_target_id(aTargetServerId);
    request.set_effect_id(aEffectId);
    request.set_stacks(aStacks);
    request.set_source_id(aSourceId);
    request.set_sequence(++m_combatSequence);

    pNetworkService->Send(request);

    spdlog::info("[Combat] reported status effect {} on entity {}", aEffectId, aTargetServerId);
}

void NetworkWorldSystem::HandleStatusEffect(const PacketEvent<server::NotifyStatusEffect>& aMessage)
{
    // Is this about US? Everyone in range receives it, because a bystander may want to
    // render something; only the target actually applies it.
    const auto self = GetRemotePlayerId();

    if (!self || *self != aMessage.get_target_id())
        return;

    // Queued rather than applied here. Applying a status effect is a script-side API, and
    // this runs on the network thread - the same reason voice frames are queued rather than
    // decoded where they arrive.
    m_incomingStatusEffects.push_back(aMessage.get_effect_id());

    spdlog::info("[Combat] status effect {} landed on us from entity {}", aMessage.get_effect_id(),
                 aMessage.get_source_id());
}

void NetworkWorldSystem::HandleDamageResult(const PacketEvent<server::NotifyDamageResult>& aMessage)
{
    const auto self = GetRemotePlayerId();

    // Everyone in range receives this so bystanders can render the hit. Only the person it
    // happened to changes their own health from it.
    if (!self || *self != aMessage.get_target_id())
        return;

    // Absolute, not a delta. A dropped delta diverges forever; an absolute figure from the
    // authority cannot, and the server is the only thing that knows what armour actually
    // did to the number.
    m_incomingHealth = aMessage.get_target_health_after();

    if (aMessage.get_knocked_down())
        m_downed = true;

    spdlog::info("[Combat] we took {:.1f} damage from entity {} - health now {:.1f}{}",
                 aMessage.get_final_damage(), aMessage.get_attacker_id(), aMessage.get_target_health_after(),
                 aMessage.get_knocked_down() ? " (DOWNED)" : "");
}

void NetworkWorldSystem::HandleWeaponEvent(const PacketEvent<server::NotifyWeaponEvent>& aMessage)
{
    // Equip, unequip and switch complete are the ones that change what is in the hand.
    // Fire, reload and the rest are for effects nobody draws yet.
    enum : uint32_t
    {
        kEquip = 0,
        kUnequip = 1,
        kSwitchComplete = 6
    };

    const auto kind = aMessage.get_kind();

    if (kind != kEquip && kind != kUnequip && kind != kSwitchComplete)
        return;

    // The echo of our own. We are already holding it.
    if (m_remotePlayerId && aMessage.get_id() == *m_remotePlayerId)
        return;

    // Finds a body still being spawned as well as a finished one: this can land first.
    const auto entityId = GetEntityIdByServerId(aMessage.get_id());
    const auto apprSystem = GetAppearanceSystem();

    if (!entityId || !apprSystem)
        return;

    const auto weapon = kind == kUnequip ? Red::TweakDBID() : Red::TweakDBID(aMessage.get_weapon_id());

    spdlog::info("[Weapon] {} {} for puppet {}", kind == kUnequip ? "holstered" : "drawn", aMessage.get_weapon_id(),
                 aMessage.get_id());

    Red::CallVirtual(apprSystem, "SetRemoteWeapon", entityId, weapon);
}

void NetworkWorldSystem::HandleCombatState(const PacketEvent<server::NotifyCombatState>& aMessage)
{
    const auto self = GetRemotePlayerId();

    if (!self || *self != aMessage.get_id())
        return;

    m_incomingHealth = aMessage.get_health();
    m_downed = aMessage.get_life_state() != 0;

    spdlog::info("[Combat] server set our health to {:.1f} (state {})", aMessage.get_health(),
                 aMessage.get_life_state());
}

void NetworkWorldSystem::SendQuickhackUpload(uint64_t aTargetServerId, uint32_t aState, uint64_t aQuickhackId,
                                             float aDuration)
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    if (!pNetworkService || !pNetworkService->IsConnected() || aTargetServerId == 0)
        return;

    client::QuickhackUploadRequest request;
    request.set_target_id(aTargetServerId);
    request.set_state(aState);
    request.set_quickhack_id(aQuickhackId);
    request.set_duration(aDuration);
    request.set_sequence(++m_combatSequence);

    pNetworkService->Send(request);
}

void NetworkWorldSystem::HandleQuickhackUpload(const PacketEvent<server::NotifyQuickhackUpload>& aMessage)
{
    // Which local entity is the target? For a remote player that is their puppet; when the
    // target is US there is no puppet, and script uses the local player instead.
    const auto self = GetRemotePlayerId();
    const bool aboutUs = self && *self == aMessage.get_target_id();

    const auto entityId =
        aboutUs ? Red::EntityID{} : GetEntityIdByServerId(aMessage.get_target_id());

    // A hack aimed at somebody whose puppet we do not hold - out of range, or not yet
    // spawned here. Nothing to draw.
    if (!aboutUs && entityId.hash == 0)
        return;

    m_incomingUploads.push_back(aboutUs ? 0 : entityId.hash);
    m_incomingUploadStates.push_back(aMessage.get_state());

    spdlog::info("[Combat] quickhack upload {} on {} from entity {}",
                 aMessage.get_state() == 0 ? "started" : "completed", aboutUs ? "US" : "a remote player",
                 aMessage.get_source_id());
}

uint64_t NetworkWorldSystem::ConsumeIncomingUploadTarget()
{
    if (m_incomingUploads.empty())
    {
        m_incomingUploadState = 0;
        return 0;
    }

    // The state is read through a separate accessor rather than returned alongside, because
    // redscript cannot receive two values from one native call without a struct - and a
    // struct across RTTI is exactly the marshalling this boundary avoids everywhere else.
    // Set BEFORE the id is handed over, so a caller that reads both always sees a pair.
    m_incomingUploadState = m_incomingUploadStates.front();

    const auto target = m_incomingUploads.front();

    m_incomingUploads.erase(m_incomingUploads.begin());
    m_incomingUploadStates.erase(m_incomingUploadStates.begin());

    // Zero means "us", which is a real answer rather than "nothing waiting" - so it is
    // returned as a sentinel the caller distinguishes by having asked at all. An empty
    // queue is the only case that yields zero with state left at zero as well.
    return target == 0 ? std::numeric_limits<uint64_t>::max() : target;
}

float NetworkWorldSystem::ConsumeIncomingHealth()
{
    const auto health = m_incomingHealth;
    m_incomingHealth = -1.f;

    return health;
}

uint64_t NetworkWorldSystem::ConsumeIncomingStatusEffect()
{
    if (m_incomingStatusEffects.empty())
        return 0;

    const auto effect = m_incomingStatusEffects.front();
    m_incomingStatusEffects.erase(m_incomingStatusEffects.begin());

    return effect;
}

void NetworkWorldSystem::HandleVoiceFrame(const PacketEvent<server::NotifyVoiceFrame>& aMessage)
{
    // Straight into the queue. This runs on the network thread, and decoding here would put
    // Opus decoder state under two threads - see the header note on VoiceClient.
    const auto& data = aMessage.get_data();

    m_voiceClient.OnFrameReceived(aMessage.get_id(), data.data(), data.size(), aMessage.get_sequence());
}

bool NetworkWorldSystem::VoiceStart(const Red::CString& acInputDevice, const Red::CString& acOutputDevice)
{
    // The settings meter and voice cannot both hold the microphone. Whoever asks last wins,
    // and the meter is the one that gives way - somebody pressing talk means it.
    m_voice.StopCapture();

    return m_voiceClient.Start(acInputDevice.c_str(), acOutputDevice.c_str());
}

void NetworkWorldSystem::VoiceStop()
{
    m_voiceClient.Stop();
}

bool NetworkWorldSystem::VoiceIsRunning() const
{
    return m_voiceClient.IsRunning();
}

void NetworkWorldSystem::VoiceSetTransmitting(bool aOn)
{
    m_voiceClient.SetTransmitting(aOn);
}

bool NetworkWorldSystem::VoiceIsTransmitting() const
{
    return m_voiceClient.IsTransmitting();
}

void NetworkWorldSystem::VoiceSetRange(uint32_t aRange)
{
    m_voiceClient.SetRange(aRange);
}

uint32_t NetworkWorldSystem::VoiceGetRange() const
{
    return m_voiceClient.GetRange();
}

void NetworkWorldSystem::VoiceSetMicVolume(uint32_t aPercent)
{
    m_voiceClient.SetMicVolume(aPercent);
}

void NetworkWorldSystem::VoiceSetPlaybackVolume(uint32_t aPercent)
{
    m_voiceClient.SetPlaybackVolume(aPercent);
}

uint32_t NetworkWorldSystem::VoiceActiveSpeakerCount() const
{
    m_voiceActiveSpeakersSnapshot = m_voiceClient.GetActiveSpeakers();
    return static_cast<uint32_t>(m_voiceActiveSpeakersSnapshot.size());
}

uint64_t NetworkWorldSystem::VoiceActiveSpeakerId(uint32_t aIndex) const
{
    if (aIndex >= m_voiceActiveSpeakersSnapshot.size())
        return 0;

    return m_voiceActiveSpeakersSnapshot[aIndex];
}

bool NetworkWorldSystem::HackablePuppetsEnabled() const
{
    return Settings::Get().hackablePuppets;
}

uint64_t NetworkWorldSystem::GetServerIdByEntity(Red::EntityID aEntityId) const
{
    // NO FLECS HERE. This runs on the game's job threads.
    //
    // It used to answer with query<EntityComponent>().find(...), and the hit hook that
    // calls it is dispatched from the game's job system. A thread census on 27 August
    // logged FindEntity arriving from FOURTEEN distinct threads in one session, none of
    // them the thread running progress().
    //
    // Building a flecs query takes a cursor from the stage's iterator stack, which has no
    // locking by design. So those worker threads were rewinding the same cursor chain the
    // main thread was iterating through, and the result was two threads faulting at the
    // same instruction inside flecs_stack_restore_cursor, in the same millisecond, with
    // the same ecs_stack_t* in RCX. That is the crash that survived six other fixes.
    //
    // The registry is a lock-free table maintained on the main thread - the same shape as
    // PuppetRegistry next door, which exists because the animation hook had this exact
    // problem first. A mutex is not used for the same reason it is not used there: this
    // fires for every bullet in the scene.
    return App::ServerIdRegistry::Find(aEntityId.hash);
}

void NetworkWorldSystem::SendCombatEvent(uint64_t aTargetServerId, uint32_t aSourceType, uint32_t aAttackType,
                                         uint64_t aSourceId, uint32_t aDamageType, uint32_t aHitZone, float aDamage,
                                         const Red::Vector4& aPosition, const Red::Vector4& aDirection, bool aCritical,
                                         bool aHeadshot)
{
    const auto pNetworkService = Core::Container::Get<NetworkService>();

    if (!pNetworkService || !pNetworkService->IsConnected() || aTargetServerId == 0)
        return;

    client::CombatEventRequest request;

    // Ours, so the result can be matched back. Connection-scoped - the server pairs it with
    // the connection, so it does not have to be globally unique.
    request.set_event_id(++m_combatEventId);

    request.set_target_id(aTargetServerId);
    request.set_source_type(aSourceType);
    request.set_attack_type(aAttackType);
    request.set_source_id(aSourceId);
    request.set_damage_type(aDamageType);
    request.set_hit_zone(aHitZone);
    request.set_reported_damage(aDamage);
    request.set_critical(aCritical);
    request.set_headshot(aHeadshot);
    request.set_client_tick(GetTick());
    request.set_sequence(++m_combatSequence);

    common::Vector3 position;
    position.set_x(aPosition.X);
    position.set_y(aPosition.Y);
    position.set_z(aPosition.Z);
    request.set_hit_position(position);

    common::Vector3 direction;
    direction.set_x(aDirection.X);
    direction.set_y(aDirection.Y);
    direction.set_z(aDirection.Z);
    request.set_hit_direction(direction);

    // Reliable, unlike movement and voice. A lost hit is a shot that did nothing, which
    // players notice immediately and cannot explain - and unlike a voice frame, a late one
    // is still correct.
    pNetworkService->Send(request);

    spdlog::info("[Combat] reported {:.1f} damage to entity {} (zone {})", aDamage, aTargetServerId, aHitZone);
}

void NetworkWorldSystem::HandleAppearanceUpdate(const PacketEvent<server::NotifyAppearanceUpdate>& aMessage)
{
    // An update about OURSELVES is the server telling us which character we are playing.
    //
    // There is no puppet under our own id - the local player is the game's V, not one of our
    // mirrors - so the lookup below would find nothing and log "arrived before its puppet"
    // forever. This is the message that fixes pressing MULTIPLAYER and getting whoever
    // happened to be in your Cyberpunk save.
    if (m_remotePlayerId && aMessage.get_id() == *m_remotePlayerId)
    {
        const auto& blob = aMessage.get_ccstate();

        if (blob.empty())
            return; // clothing-only update about ourselves; nothing to rebuild

        // What this character was last wearing, for the restore to put back on.
        m_restoreWorn = aMessage.get_equipment();

        // A duplicate must not queue a second rebuild of a body that is already correct.
        // Applying is one-shot per character - see ApplyStoredAppearance.
        if (m_appearanceRestore == AppearanceRestore::Applied &&
            m_appearanceRestoreFor == *m_remotePlayerId)
        {
            spdlog::info("[Character] ignoring a duplicate appearance for our own character");
            return;
        }

        // Buffered, not applied here. This lands with the spawn response, before the
        // player's puppet has finished being built - ApplyStoredAppearance runs on the same
        // settle path as the inventory restore, once there is somebody to apply it to.
        m_restoreAppearance = blob;

        // Which character these bytes belong to. The id is reassigned every spawn, so it
        // serves as a revision token and lets a late update for a character we have already
        // left be thrown away rather than painted onto the current one.
        m_appearanceRestoreFor = *m_remotePlayerId;

        spdlog::info("[Character] server sent {} bytes of our own stored appearance - will apply "
                     "once the player exists",
                     blob.size());
        return;
    }

    const auto entity = GetEntityByServerId(aMessage.get_id());

    if (!entity)
    {
        // Nothing to re-dress. Not an error worth shouting about: a player can change
        // clothes while somebody else is still streaming them in, and their spawn carries
        // the current appearance anyway - so the update is redundant rather than lost.
        spdlog::info("[Appearance] update for id {} arrived before its puppet", aMessage.get_id());
        return;
    }

    const auto* pEntityComponent = entity.get<EntityComponent>();
    if (!pEntityComponent)
        return;

    const auto apprSystem = GetAppearanceSystem();
    if (!apprSystem)
        return;

    // An empty blob means the clothing changed and the face did not, which is most
    // updates. Keeping what is already stored is what stops a wardrobe visit from
    // wiping a ripperdoc one.
    Vector<uint8_t> ccstate = aMessage.get_ccstate();

    if (ccstate.empty())
        ccstate = apprSystem->GetEntityCcstate(pEntityComponent->Id);

    Red::DynArray<Red::TweakDBID> items;
    for (const auto id : aMessage.get_equipment())
        items.PushBack(Red::TweakDBID(id));

    // Replace the stored data, then ask the script side to make the game read it again -
    // ApplyAppearance is script-only, and it is what actually re-dresses the puppet.
    apprSystem->AddEntity(pEntityComponent->Id, items, ccstate);

    Red::CallVirtual(apprSystem, "ReapplyAppearance", pEntityComponent->Id);
}

void NetworkWorldSystem::HandleCharacterLoad(const PacketEvent<server::NotifyCharacterLoad>& aMessage)
{
    auto& pos = aMessage.get_position();
    auto& rot = aMessage.get_rotation();

    const auto& settings = Core::Container::Get<NetworkService>()->GetServerSettings();
    const auto cellSize = settings.get_cell_size();
    const auto expectedCellX = cellSize
                                   ? static_cast<int32_t>(std::floor(pos.get_x() / static_cast<float>(cellSize)))
                                   : 0;
    const auto expectedCellY = cellSize
                                   ? static_cast<int32_t>(std::floor(pos.get_y() / static_cast<float>(cellSize)))
                                   : 0;
    if (cellSize == 0 || aMessage.get_world_revision() != 1 ||
        aMessage.get_cell_x() != expectedCellX || aMessage.get_cell_y() != expectedCellY)
    {
        spdlog::warn("[World] dropped map-invalid character load {}", aMessage.get_id());
        return;
    }

    const Red::Vector4 position{pos.get_x(), pos.get_y(), pos.get_z(), 1.f};
    const auto eulerAngles = glm::vec3(0.f, 0.f, rot);
    const auto quat = glm::quat(eulerAngles);

    const Red::Quaternion rotation{quat.x, quat.y, quat.z, quat.w};

    auto equipment = Red::DynArray<Red::TweakDBID>(this->GetAllocator());
    for (auto item : aMessage.get_equipment())
    {
        // The wire carries the ID's numeric value; TweakDBID is a thin wrapper around
        // exactly that, so this is a reinterpretation rather than a lookup. Constructing
        // one from a STRING would hash the text - which is what used to happen, with an
        // empty string, producing an ID that matches no item at all.
        Red::TweakDBID id;
        id.value = item;

        equipment.EmplaceBack(id);
    }

    auto ccstate = aMessage.get_ccstate();

    Spawn(aMessage.get_id(), position, rotation, equipment, ccstate, aMessage.get_is_male(),
          aMessage.get_username().c_str(), aMessage.get_puppet_record().c_str());
}

void NetworkWorldSystem::HandleEntityUnload(const PacketEvent<server::NotifyEntityUnload>& aMessage)
{
    DeSpawn(aMessage.get_id());
}

/**
 * The server has asked this client to make a character.
 *
 * Handed straight to redscript - the creator is script-side machinery, and driving the
 * game's own UI from native would mean reimplementing what redscript can already call.
 */
void NetworkWorldSystem::HandleOpenCharacterCreator(const PacketEvent<server::OpenCharacterCreator>& aMessage)
{
    if (aMessage.get_capture_only())
    {
        spdlog::info("[Character] the server asked for our current appearance");
        SaveCharacterAppearance();
        return;
    }

    spdlog::info("[Character] the server asked us to open the character creator");

    Red::CallVirtual(this, "OpenCharacterCreator");
}

/**
 * The server wants to know what this character is called.
 *
 * Handed to redscript for the same reason as the creator above: the prompt is a UI widget,
 * and the answer travels back out as an ordinary chat command, both of which are script
 * side already.
 */
void NetworkWorldSystem::HandleRequestCharacterName(const PacketEvent<server::RequestCharacterName>& aMessage)
{
    spdlog::info("[Character] the server asked what our character is called");

    Red::CallVirtual(this, "RequestCharacterName", Red::CString(aMessage.get_current().c_str()));
}

void NetworkWorldSystem::HandleNotifyMoney(const PacketEvent<server::NotifyMoney>& aMessage)
{
    m_targetMoney = aMessage.get_balance();

    spdlog::info("[Money] server says the balance is now {} ({})", m_targetMoney,
                 aMessage.get_reason().empty() ? "no reason given" : aMessage.get_reason().c_str());

    // Applied by script, which is where the transaction system lives. Same split as
    // everything else: native holds what came off the wire, script does the work.
    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "ApplyServerMoney");
}

/**
 * Where a call is now, straight from the server.
 *
 * The ONLY writer of the call state. Every field is replaced together rather than merged,
 * so the mirror cannot drift from the server one field at a time - which is exactly what
 * happens when a client updates "the name" on one message and "the state" on another.
 *
 * A finished call is CLEARED rather than kept in its terminal state. A phone still holding
 * a declined call would keep offering ANSWER for something nobody is ringing, and the
 * player would press it and see nothing happen.
 */
void NetworkWorldSystem::HandleNotifyCall(const PacketEvent<server::NotifyCall>& aMessage)
{
    const auto state = aMessage.get_state();

    // Mirrors IsCallOver in the server's CallStore.h. Duplicated as a comparison rather
    // than shared, because the client must not gain an opinion about what a state MEANS -
    // it only needs to know whether to keep showing the phone.
    constexpr uint32_t kDialing = 0;
    constexpr uint32_t kRinging = 1;
    constexpr uint32_t kConnected = 2;

    const bool live = state == kDialing || state == kRinging || state == kConnected;

    if (!live)
    {
        spdlog::info("[Call] {} ended (state {})", aMessage.get_call_id().c_str(), state);

        m_callState = kNoCall;
        m_callId.clear();
        m_callName.clear();
        m_callNumber.clear();
        m_callIncoming = false;
    }
    else
    {
        m_callState = state;
        m_callId = aMessage.get_call_id().c_str();
        m_callName = aMessage.get_display_name().c_str();
        m_callNumber = aMessage.get_number().c_str();
        m_callIncoming = aMessage.get_incoming();

        spdlog::info("[Call] {} state {} with {} ({}), incoming {}", m_callId, state, m_callName,
                     m_callNumber, m_callIncoming);
    }

    /**
     * Handed to script, which owns the phone.
     *
     * The native half holds what came off the wire and the script half presents it - the
     * same split as money, and the reason the terminal state is still announced rather
     * than silently cleared: the phone has to be told to take the call DOWN, and "no call"
     * arriving as an absence would leave it showing one forever.
     */
    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "OnCallStateChanged");
}

void NetworkWorldSystem::HandleNotifyTrade(const PacketEvent<server::NotifyTrade>& aMessage)
{
    const auto copy = [](const auto& acStacks, std::vector<std::pair<uint64_t, uint32_t>>& aOut)
    {
        aOut.clear();
        aOut.reserve(acStacks.size());

        for (const auto& stack : acStacks)
            aOut.emplace_back(stack.get_id(), stack.get_quantity());
    };

    // Wholesale, every field, every time - see the note on m_tradeState.
    m_tradeState = aMessage.get_state();
    m_tradeId = aMessage.get_trade_id().c_str();
    m_tradePartner = aMessage.get_partner().c_str();
    m_tradeIncoming = aMessage.get_incoming();
    m_tradeVersion = aMessage.get_version();
    m_tradeMyMoney = aMessage.get_my_money();
    m_tradeTheirMoney = aMessage.get_their_money();
    m_tradeMyConfirmed = aMessage.get_my_confirmed();
    m_tradeTheirConfirmed = aMessage.get_their_confirmed();
    m_tradeAvailable = aMessage.get_available_money();
    copy(aMessage.get_my_items(), m_tradeMyItems);
    copy(aMessage.get_their_items(), m_tradeTheirItems);
    copy(aMessage.get_holdings(), m_tradeHoldings);
    m_tradeReason = aMessage.get_reason().c_str();

    // Armed only for a trade not already handed over - the latch's other half.
    m_tradeCompletionPending = m_tradeState == kTradeCompleted && m_tradeId != m_tradeCompletionTaken;

    spdlog::info("[Trade] {} state {} with {} v{} - mine {} eddies/{} item(s){}, theirs {} eddies/{} item(s){}, "
                 "{} holding(s), {} available{}{}",
                 m_tradeId, m_tradeState, m_tradePartner, m_tradeVersion, m_tradeMyMoney, m_tradeMyItems.size(),
                 m_tradeMyConfirmed ? " [confirmed]" : "", m_tradeTheirMoney, m_tradeTheirItems.size(),
                 m_tradeTheirConfirmed ? " [confirmed]" : "", m_tradeHoldings.size(), m_tradeAvailable,
                 m_tradeReason.empty() ? "" : " - ", m_tradeReason);

    // Script owns the panel and the game's inventory; native holds what came off the wire.
    Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "OnTradeStateChanged");
}

// Eddies cross to script as Int32 (see GetRestoreMoney). Clamped rather than cast, so a
// figure past two billion reads as the most it can be instead of wrapping negative.
static int32_t TradeEddiesForScript(int64_t aValue)
{
    if (aValue < 0)
        return 0;

    return aValue > 2147483647 ? 2147483647 : static_cast<int32_t>(aValue);
}

int32_t NetworkWorldSystem::GetTradeMoney(bool aMine) const
{
    return TradeEddiesForScript(aMine ? m_tradeMyMoney : m_tradeTheirMoney);
}

int32_t NetworkWorldSystem::GetTradeAvailableMoney() const
{
    return TradeEddiesForScript(m_tradeAvailable);
}

uint32_t NetworkWorldSystem::GetTradeItemCount(bool aMine) const
{
    return static_cast<uint32_t>((aMine ? m_tradeMyItems : m_tradeTheirItems).size());
}

uint64_t NetworkWorldSystem::GetTradeItemId(bool aMine, uint32_t aIndex) const
{
    const auto& items = aMine ? m_tradeMyItems : m_tradeTheirItems;
    return aIndex < items.size() ? items[aIndex].first : 0;
}

uint32_t NetworkWorldSystem::GetTradeItemQuantity(bool aMine, uint32_t aIndex) const
{
    const auto& items = aMine ? m_tradeMyItems : m_tradeTheirItems;
    return aIndex < items.size() ? items[aIndex].second : 0;
}

uint64_t NetworkWorldSystem::GetTradeHoldingId(uint32_t aIndex) const
{
    return aIndex < m_tradeHoldings.size() ? m_tradeHoldings[aIndex].first : 0;
}

uint32_t NetworkWorldSystem::GetTradeHoldingQuantity(uint32_t aIndex) const
{
    return aIndex < m_tradeHoldings.size() ? m_tradeHoldings[aIndex].second : 0;
}

bool NetworkWorldSystem::TakeTradeCompletion()
{
    if (!m_tradeCompletionPending)
        return false;

    m_tradeCompletionPending = false;
    m_tradeCompletionTaken = m_tradeId;
    return true;
}

bool NetworkWorldSystem::IsModEnabled() const
{
    // The SAME question Main.cpp and Core::Application::Update already ask, answered from
    // the same place - not a second flag that could drift from it.
    return !Settings::IsDisabled();
}

void NetworkWorldSystem::RequestCall(const Red::CString& acNumber)
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    client::CallRequest request;
    request.set_number(acNumber.c_str());
    service->Send(request);

    spdlog::info("[Call] asked the server to ring {}", acNumber.c_str());
}

/**
 * Answer, decline, hang up.
 *
 * All three send the call id the phone is CURRENTLY showing. The server checks it against
 * the sender's own active call rather than looking one up by it, so a button pressed a
 * moment too late acts on nothing instead of on the call that replaced the one the player
 * was looking at.
 *
 * Nothing is applied locally. The phone changes when the server says it has, which is what
 * stops a client that pressed ANSWER from showing "connected" against a call the server
 * refused.
 */
void NetworkWorldSystem::SendCallControl(uint32_t aAction)
{
    const auto& service = Core::Container::Get<NetworkService>();
    if (!service || !service->IsConnected())
        return;

    if (m_callId.empty())
        return;

    client::CallControlRequest request;
    request.set_call_id(m_callId.c_str());
    request.set_action(aAction);
    service->Send(request);
}

void NetworkWorldSystem::AnswerCall()
{
    SendCallControl(0);
}

void NetworkWorldSystem::DeclineCall()
{
    SendCallControl(1);
}

void NetworkWorldSystem::HangUpCall()
{
    SendCallControl(2);
}

void NetworkWorldSystem::HandleNotifyPossessions(const PacketEvent<server::NotifyPossessions>& aMessage)
{
    // The server changing what we own, rather than answering something we asked.
    //
    // Today that means the starter kit. A new character is granted their kit AFTER the
    // spawn response has gone out, so the possessions the client discarded on arrival were
    // the retired character's and the real ones arrive here, a moment later.
    //
    // Fed into the SAME restore that is already pending rather than applied directly. The
    // restore waits for the world to settle before it touches anything, and doing it here
    // instead would mean two code paths handing a player their things - which is how you
    // get one of them quietly disagreeing with the other.
    m_restoreInventory.clear();
    m_restoreInventory.reserve(aMessage.get_inventory().size());

    for (const auto& stack : aMessage.get_inventory())
        m_restoreInventory.push_back(stack);

    m_restoreMoney = aMessage.get_money();

    // A starter kit is meant to be WORN, not carried.
    //
    // GiveItemByTDBID puts things in the inventory and stops there, so a new character
    // arrived with the right clothes and gun sitting in a bag and had to dress themselves
    // before they could do anything. Only the kit sets this: a returning player's restore
    // must not re-equip a hundred items and overwrite what they chose to wear.
    m_restoreShouldEquip = aMessage.get_reason() == "starter kit";

    // A new character discarded its payload on arrival and would otherwise discard this one
    // too. This IS the character's possessions, so the discard has done its job.
    m_newCharacterPending = false;

    // Re-arm if the restore has already run. On the creating session it has not - the
    // grant lands within a second or two of the spawn - but a later grant (an admin
    // handing something over) must not silently do nothing.
    m_restorePending = true;
    m_restoreTicks = 0;

    spdlog::info("[Inventory] server granted possessions: {} stack(s), {} eddies ({})",
                 m_restoreInventory.size(), m_restoreMoney,
                 aMessage.get_reason().empty() ? "no reason given" : aMessage.get_reason().c_str());
}

void NetworkWorldSystem::HandleSpawnCharacterResponse(const PacketEvent<server::SpawnCharacterResponse>& aMessage)
{
    // Step logging, because this path went SILENT and silence was all we had.
    //
    // 2026-08-26, 19:38: the client connected, sent its spawn request, and the server
    // answered - its log shows "Puppet da spawned" and "spawns with 130 stored item
    // stack(s)". The client then printed nothing at all from this handler, sat doing its
    // once-a-second appearance poll for seven seconds, and died. Not a hang and not the
    // restore, which never ran. With no line between "Connected" and death there was no
    // way to tell whether this handler was even entered, let alone where it stopped.
    //
    // The last step printed before the log stops names the killer - the same bisection
    // that found the vehicle-mount crash. Cheap: this runs once per join.
    spdlog::info("[SpawnResponse] entered");

    m_leftWorld = false;

    if (!aMessage.has_id())
    {
        spdlog::error("Failed to spawn our character on the server...");
        return;
    }

    spdlog::info("[SpawnResponse] id {:x} - setting remote player id", aMessage.get_id());
    SetRemotePlayerId(aMessage.get_id());
    spdlog::info("[SpawnResponse] remote player id set");
    EnterCharacterState(CharacterState::Selected, "spawn response - a character is chosen");

    // Which doors the server says are open.
    //
    // Applied for everybody, not only characters with stored possessions - an unlocked
    // building belongs to the world, not to a character, and a new player should walk
    // into the same city as everyone else.
    spdlog::info("[SpawnResponse] reading world facts");
    m_worldFacts = aMessage.get_facts();

    if (!m_worldFacts.empty())
        spdlog::info("[World] server sent {} fact(s) to apply", m_worldFacts.size());

    spdlog::info("[SpawnResponse] facts done - has_possessions={}", aMessage.get_has_possessions());

    // Put back what this character owns.
    //
    // has_possessions rather than a non-empty list: empty means both "owns nothing" and
    // "the server has never been told", and applying the second would empty somebody's
    // pockets. The server decides which it is; this only obeys.
    if (aMessage.get_has_possessions())
    {
        m_restoreInventory = aMessage.get_inventory();
        m_restoreMoney = aMessage.get_money();
        m_restoreAttributes = aMessage.get_attributes();
        m_restorePerks = aMessage.get_perks();
        m_restoreVehicles = aMessage.get_vehicles();

        spdlog::info("[Inventory] server sent {} stack(s) and {} eddies - will apply once the player exists",
                     m_restoreInventory.size(), m_restoreMoney);

        // Not applied here. This handler runs before the local player's puppet is built,
        // so script would find no player and return. Update retries until there is one.
        // A REPLACEMENT character has nothing to inherit.
        //
        // Ordering problem, seen live: the server answers the spawn with the OLD
        // character's possessions before the client has told it to retire that character -
        // the retire goes out moments later, once the player is standing in the world. So
        // the client was handed the previous character's inventory, perks and cyberware
        // and dutifully restored all of it onto somebody who had just been created. Cam
        // made a Street Kid and arrived with 9 perks, 14 cyberware and Corpo clothes.
        //
        // Retiring earlier is not available: the connection and the world both have to
        // exist first. But the client already knows this is a replacement - the player
        // pressed MULTIPLAYER - NEW CHARACTER - so it can simply decline the inheritance.
        // A brand new character has nothing legitimate to restore.
        //
        // Their real belongings are captured and stored a moment later by the appearance
        // save, which is what makes the new character persistent from that point on.
        if (m_newCharacterPending)
        {
            m_restoreInventory.clear();
            m_restoreAttributes.clear();
            m_restorePerks.clear();
            m_restoreVehicles.clear();
            m_restoreMoney = 0;

            // STILL PENDING, deliberately. Empty the payload, do not skip the phase.
            //
            // The first version set m_restorePending = false here, which looked harmless -
            // there is nothing to restore, so why wait. But that flag is not only a
            // to-do marker: PollEquipmentChanges and the possessions autosave both check
            // it and stand down while it is set, precisely so nothing reads or writes the
            // player while the world is still assembling around them.
            //
            // Clearing it early let the equipment poll start touching a player who had
            // just been created and was still being built, seconds after spawn, and the
            // client died there twice - both times a few appearance polls after a NEW
            // character landed, with the server healthy and no GPU timeout.
            //
            // Leaving it set keeps the normal settle-then-apply sequence exactly as it is.
            // The restore still runs, finds nothing to give, and clears the flag itself on
            // the way out - which is the same path every other character takes.
            m_restorePending = true;

            spdlog::info("[SpawnResponse] NEW character - possessions discarded, restore will run empty");
            EnterCharacterState(CharacterState::Restoring, "new character, empty restore armed");
        }
        else
        {
            m_restorePending = true;
            spdlog::info("[SpawnResponse] possessions buffered - restore armed");
            EnterCharacterState(CharacterState::Restoring, "possessions buffered");
        }
    }
    else
    {
        // Nothing stored yet, so record what they arrived with, immediately.
        //
        // This is the ONLY spawn on which an automatic save is safe, and the reason is
        // ordering. GiveItemByTDBID and EquipRequest are queued, not immediate - a capture
        // running just after a restore reads the inventory BEFORE the server's items have
        // landed, and would then store that as the character. The server's own copy would
        // be overwritten with whatever the local save happened to contain, every single
        // spawn, while the log read "stored 124 item stacks" and looked perfectly healthy.
        //
        // So: a character the server already knows is restored and never captured here.
        // One the server has never seen is captured once, which is exactly the character
        // that would otherwise be lost if they never visited a ripperdoc.
        spdlog::info("[Inventory] nothing stored for this character - recording what they arrived with");

        SaveCharacterAppearance();
    }

    // A character made through NEW CHARACTER is sent up the moment we are in the world.
    //
    // The server only captures an appearance for a player with NO character, so replacing
    // one was impossible: you went through the creator, connected, and were spawned as the
    // character you had just replaced. hyliangenesis built a male V and stayed female for a
    // day - their stored record was created on the 14th at 21:37 and never changed again,
    // through several attempts.
    //
    // Sent from here because this is the first moment the world is real and the player is
    // standing in it as whoever they just built. Reusing SaveCharacterRequest means no new
    // message and no protocol change - the server already overwrites the stored character
    // with what arrives, keeping level and perks.
    //
    // Cleared either way. A failed save must not leave the flag armed, or the next ordinary
    // join would overwrite their character with whatever save happened to load.
    if (m_newCharacterPending)
    {
        // Retire the stored character FIRST, through the same command a player could
        // type. The save below reuses SaveCharacterRequest, and the server builds a save
        // by COPYING the stored record - so without the retire, the old character's name
        // and its named-once lock (and SpawnedBefore) ride along onto the replacement,
        // and the "new" character walks out pre-named after the old one. Retiring makes
        // the save arrive to no record at all: fresh name prompt, arrivals spawn, a
        // genuinely new person. Reliable messages on one connection stay ordered, so the
        // retire always lands before the appearance.
        //
        // "/character new confirm", not "/character new". The bare command became a
        // CONFIRMATION PROMPT on 2026-08-26 - typing it while spawned used to retire the
        // character you were standing in, so it now asks first. This caller is not a
        // person who might have fumbled a command; it is the creator flow, which has
        // already had the player press MULTIPLAYER - NEW CHARACTER and walk through the
        // whole creator. The intent is not in doubt here, so it answers the prompt.
        //
        // Missing this is what made a "new character" arrive wearing the old one's
        // clothes: the retire was refused, the save copied the surviving record, and the
        // player was handed back their previous perks, cyberware and inventory on top of
        // whatever their new lifepath gave them.
        {
            client::ChatMessageRequest retire;
            retire.set_message("/character new confirm");
            Core::Container::Get<NetworkService>()->Send(retire);
        }

        spdlog::info("[Character] new character - sending this appearance to replace the stored one");
        SaveCharacterAppearance();

        // Cleared AFTER the save, not before it: on 2.5 the save reads the live state only
        // while a new character is being made, so clearing first refused this very capture.
        // Still cleared whatever the save did - see above.
        m_newCharacterPending = false;
    }
}

static Core::RawFunc<
    1160782872UL,
    bool (*)(Red::game::mounting::MountingFacility *, const Red::ent::Entity &, const Red::game::mounting::MountingSlotId &, bool)>
    IsMountedToObject;
static Core::RawFunc<
    3120376212UL,
    bool (*)(Red::game::mounting::MountingFacility *, const Red::ent::Entity &, const Red::game::mounting::MountingSlotId &, Red::game::mounting::MountingInfo &)>
    GetMountingInfo;

bool NetworkWorldSystem::AcquirePsmBlackboard(const Red::Handle<Red::GameObject>& acPlayer) const
{
    // PlayerStateMachineDef is a SCRIPTED class - none of its members exist in the
    // generated headers, so both the definition object and its field ids are reached
    // through RTTI reflection. CProperty::GetValue handles the script value holder.
    Red::Handle<Red::gamebbAllScriptDefinitions> allDefs;
    if (!Red::CallGlobal("GetAllBlackboardDefs", allDefs) || !allDefs)
        return false;

    auto* pDefProp = allDefs->GetType()->GetProperty("PlayerStateMachine");
    if (!pDefProp)
        return false;

    const auto psmDef = pDefProp->GetValue<Red::Handle<Red::gamebbScriptDefinition>>(allDefs.instance);
    if (!psmDef)
        return false;

    auto* pDefClass = psmDef->GetType();
    auto* pLocProp = pDefClass->GetProperty("Locomotion");
    auto* pUpProp = pDefClass->GetProperty("UpperBody");
    if (!pLocProp || !pUpProp)
        return false;

    m_psmLocomotionId = pLocProp->GetValue<Red::gamebbScriptID_Int32>(psmDef.instance);
    m_psmUpperBodyId = pUpProp->GetValue<Red::gamebbScriptID_Int32>(psmDef.instance);

    auto* pBbSystem = Red::GetGameSystem<Red::game::BlackboardSystem>();
    if (!pBbSystem)
        return false;

    // PSM is a LOCAL-INSTANCED blackboard, keyed by the player entity - plain Get()
    // is for global boards and answers the wrong thing here.
    if (!Red::CallVirtual(pBbSystem, "GetLocalInstanced", m_psmBlackboard, acPlayer->id, psmDef)
        || !m_psmBlackboard)
        return false;

    m_pPsmGetInt = Red::GetFunction(m_psmBlackboard->GetType(), "GetInt");
    m_psmOwner = acPlayer->id;

    if (m_pPsmGetInt)
        spdlog::info("[PSM] PlayerStateMachine blackboard acquired for player {:x}", acPlayer->id.hash);

    return m_pPsmGetInt != nullptr;
}

void NetworkWorldSystem::ReadPlayerState(const Red::Handle<Red::GameObject>& acPlayer,
                                         uint32_t& aLocomotion, uint32_t& aUpperBody) const
{
    aLocomotion = 0;
    aUpperBody = 0;

    // Re-acquire when the player entity changed (new save, respawn). Failure is
    // ordinary early in a session - try again next tick, send Default meanwhile.
    if (!m_psmBlackboard || m_psmOwner.hash != acPlayer->id.hash)
    {
        if (!AcquirePsmBlackboard(acPlayer))
            return;
    }

    int32_t locomotion = 0;
    int32_t upperBody = 0;
    Red::CallFunction(m_psmBlackboard, m_pPsmGetInt, locomotion, m_psmLocomotionId);
    Red::CallFunction(m_psmBlackboard, m_pPsmGetInt, upperBody, m_psmUpperBodyId);

    aLocomotion = static_cast<uint32_t>(locomotion);
    aUpperBody = static_cast<uint32_t>(upperBody);
}

void NetworkWorldSystem::UpdatePlayerLocation() const
{
    const auto system = Red::GetGameSystem<Game::PlayerSystem>();
    Red::Handle<Red::GameObject> player;
    system->GetLocalPlayerControlledGameObject(player);

    // m_leftWorld: test.68 sent ~770 moves in 20 seconds for a puppet the selector had already
    // released, each one a server-side "Attempt to move invalid entity".
    if (!player || !GetRemotePlayerId() || m_leftWorld)
        return;

    auto puppet = Red::Cast<Red::game::Puppet>(player);

    // Resolved BEFORE choosing a stream, so a vehicle that cannot be found falls back to the
    // on-foot stream below instead of sending nothing. This used to `return`, and a wrong or
    // stale vehicle id silenced the player completely: "vehicle" 1 - the player's own entity,
    // from a body pickup that VehicleSystem.reds reported as a car entry - froze
    // hezbollahcartel on zeldfep's screen for as long as he held it (test.86: his send rate
    // fell to 12-17/s, 349 "Couldn't find vehicle: 1" lines, zeldfep's buffer ran dry).
    // Red::Cast returns a reference into its argument, so the entity handle is a local.
    Red::Handle<Red::vehicle::BaseObject> vehicle;
    if (const auto vehicleId = GetVehicleSystem()->GetVehicleGameId())
    {
        const auto vehicleEntity = GetEntity(*vehicleId);
        vehicle = Red::Cast<Red::vehicle::BaseObject>(vehicleEntity);
        if (!vehicle)
        {
            // Once per id, not once per tick: the old line printed 30 times a second.
            static uint64_t s_reportedMissing = 0;
            if (std::exchange(s_reportedMissing, vehicleId->hash) != vehicleId->hash)
                spdlog::warn("[Movement] VehicleSystem says we are in vehicle {:x}, but no such vehicle is in the "
                             "world - streaming the on-foot position instead",
                             vehicleId->hash);
        }
    }

    if (vehicle)
    {
        if (auto remote_id = GetVehicleSystem()->GetVehicleRemoteId(); remote_id != std::nullopt)
        {
            auto transform = Red::WorldTransform();

            transform = vehicle->rigidBody->currentTransform;

            const auto cEntityPosition = transform.Position;
            const auto cEntityRotation = eulerAngles(Game::ToGlm(transform.Orientation));
            float speed = vehicle->rigidBody->velocity.Magnitude();

            common::Vector3 pos;
            pos.set_x(cEntityPosition.x);
            pos.set_y(cEntityPosition.y);
            pos.set_z(cEntityPosition.z);

            common::Vector3 rot;
            rot.set_x(cEntityRotation.x);
            rot.set_y(cEntityRotation.y);
            rot.set_z(cEntityRotation.z);

            client::MoveEntityRequest request;
            request.set_position(pos);
            request.set_full_rotation(rot);
            request.set_id(*remote_id);
            request.set_speed(speed);
            request.set_tick(GetTick());

            // Which grant of authority this movement belongs to. The server drops
            // anything stale, which is what keeps an ex-driver's in-flight packets from
            // fighting the new simulator after a handoff.
            request.set_epoch(GetVehicleSystem()->GetAuthorityEpoch());

            const auto pNetworkService = Core::Container::Get<NetworkService>();
            pNetworkService->Send(request);

            client::MoveEntityRequest characterRequest;
            characterRequest.set_position(pos);
            characterRequest.set_rotation(cEntityRotation.z);
            characterRequest.set_id(*GetRemotePlayerId());
            characterRequest.set_speed(speed);
            characterRequest.set_tick(GetTick());

            pNetworkService->Send(characterRequest);
        }
    }
    else
    {
        // localTransform is not updated as the player walks (V moves via the character
        // controller), so it stays frozen at its spawn value. Rotation already reads
        // worldTransform on the next line - use it for position too.
        const auto cEntityPosition = puppet->placedComponent->worldTransform.Position;
        const auto cEntityRotation = eulerAngles(Game::ToGlm(puppet->placedComponent->worldTransform.Orientation));

        // Speed is MEASURED, not read from the game.
        //
        // This used to be moveComponent->speed.Magnitude() - a field at a hand-mapped
        // offset. That offset moved on 2.31, so it returned garbage around 3e8. The
        // animation state machine compares against 3 m/s to walk and 5 to run, so an
        // absurd value pinned every remote player past both thresholds forever and their
        // animations never matched what they were doing.
        //
        // Distance over time needs no offsets and cannot break on a game update. The
        // numbers are metres per second by construction, which is exactly what the state
        // machine wants.
        const glm::vec3 here{cEntityPosition.x, cEntityPosition.y, cEntityPosition.z};
        const auto now = std::chrono::steady_clock::now();

        float speed = 0.f;

        if (m_hasLastPosition)
        {
            const float elapsed = std::chrono::duration<float>(now - m_lastPositionAt).count();

            // Guard against a zero or absurdly small interval - dividing by it produces
            // an infinity that behaves exactly like the bug this replaces.
            if (elapsed > 0.001f)
            {
                speed = glm::distance(here, m_lastPosition) / elapsed;

                // A teleport is not sprinting. Without this, /tp or a loading screen
                // registers as several hundred metres per second and slams the puppet
                // into a sprint animation on arrival.
                constexpr float kFastestPlausible = 20.f;
                if (speed > kFastestPlausible)
                    speed = 0.f;
            }
        }

        m_lastPosition = here;
        m_lastPositionAt = now;
        m_hasLastPosition = true;

        common::Vector3 pos;
        pos.set_x(cEntityPosition.x);
        pos.set_y(cEntityPosition.y);
        pos.set_z(cEntityPosition.z);

        client::MoveEntityRequest request;
        request.set_position(pos);
        request.set_rotation(cEntityRotation.z);
        request.set_id(*GetRemotePlayerId());
        request.set_speed(speed);
        request.set_tick(GetTick());

        // What V is DOING, not just where V is. Read only on the on-foot path: seated
        // in a vehicle the PSM just holds its last on-foot value, and the vehicle
        // stream already says everything a passenger needs said.
        uint32_t locomotion = 0;
        uint32_t upperBody = 0;
        ReadPlayerState(player, locomotion, upperBody);
        request.set_locomotion(locomotion);
        request.set_upper_body(upperBody);

        const auto pNetworkService = Core::Container::Get<NetworkService>();
        pNetworkService->Send(request);
    }

    // if (GetEntityByServerId(*GetRemotePlayerId()).get_mut<InterpolationComponent>()->Attached)
    // {
    //     auto vehicle_id = GetVehicleSystem()->GetVehicle(player->id);
    //     if (!vehicle_id)
    //     {
    //         spdlog::warn("No vehicle for player({})", player->id.hash);
    //         return;
    //     }
    //     auto entity = GetEntity(vehicle_id);
    //     if (!entity)
    //     {
    //         spdlog::warn("No entity for vehicle({})", vehicle_id.hash);
    //         return;
    //     }
    //     auto vehicle = Red::Cast<Red::vehicle::BaseObject>(entity);
    //     if (!vehicle)
    //     {
    //         spdlog::warn("Entity is not vehicle");
    //         return;
    //     }
    //     else
    //     {
    //         // if (vehicle->placedComponent) {
    //             // entityPosition = vehicle->placedComponent->localTransform.Position;
    //         // } else {
    //             // entityPosition = vehicle->worldTransform.Position;
    //             entityPosition = vehicle->rigidBody->worldPosition;
    //         // }
    //     }
    // }
}

void InstallCrashReporter()
{
    // Our own crash reporter, because the game's has stopped producing one.
    //
    // Every termination since the instrumented flecs build went in has written NO minidump,
    // NO CrashInfo.json entry and NO Windows error record - while every crash before it
    // wrote all three. Clearing the report queue (it was at 160 reports and 4.5GB) did not
    // bring them back, so it is not a storage cap. Whatever is killing the process is not
    // reaching the game's own handler, and without a dump there is nothing to read.
    //
    // A vectored handler sees the exception before any of that and needs nobody's
    // cooperation. It only reports: it returns EXCEPTION_CONTINUE_SEARCH so the normal
    // handling still runs, and it swallows nothing.
    //
    // Filtered hard on purpose. A vectored handler fires for EVERY exception in the
    // process, including the C++ and debugger ones the game raises as a matter of course,
    // and logging those would bury the one line that matters.
    static std::once_flag s_crashHandlerOnce;
    std::call_once(s_crashHandlerOnce,
                   []()
                   {
                       AddVectoredExceptionHandler(
                           1 /* call first */,
                           [](PEXCEPTION_POINTERS apInfo) -> LONG
                           {
                               const auto* pRec = apInfo->ExceptionRecord;
                               const auto code = pRec->ExceptionCode;

                               // C++ EXCEPTIONS ARE LOGGED TOO, and that is the point now.
                               //
                               // The first version of this filtered 0xE06D7363 out as noise.
                               // That was the mistake: the handler was installed, no fatal
                               // SEH exception ever arrived, and the process still died -
                               // no dump, no CrashInfo entry, no Windows record, no assert.
                               // Nothing was crashing, so something is TERMINATING.
                               //
                               // An uncaught C++ exception leaving a noexcept function calls
                               // std::terminate and then abort, which ends the process with
                               // no fatal SEH exception at all - exactly the shape observed,
                               // and exactly what the old filter hid.
                               //
                               // Rate-limited rather than filtered, because the game throws
                               // these routinely and the interesting one is whichever is
                               // last before the log stops.
                               if (code == 0xE06D7363)
                               {
                                   static std::atomic<uint32_t> s_cppSeen{0};
                                   const auto n = ++s_cppSeen;

                                   if (n <= 20 || (n % 100) == 0)
                                   {
                                       spdlog::warn("[Crash] C++ exception #{} at 0x{:016X}, thread {}",
                                                    n, reinterpret_cast<uint64_t>(pRec->ExceptionAddress),
                                                    GetCurrentThreadId());
                                       spdlog::default_logger()->flush();
                                   }

                                   /*
                                    * THE ADDRESS ABOVE NAMES NOBODY, so the first few get a stack.
                                    *
                                    * For a C++ throw the ExceptionAddress is the runtime's throw
                                    * site - the SAME value for every throw in the process. An
                                    * Atlas item spent a fortnight on "a fixed address means one
                                    * identifiable site, symbolicate it"; it cannot be
                                    * symbolicated into anything but the thrower. zeldfep's
                                    * 2026-09-14 logs show all twenty lines inside 250ms of
                                    * startup across a dozen engine threads - routine engine
                                    * noise, and the log could not say so.
                                    *
                                    * A short backtrace CAN say so: the frame above the throw is
                                    * the code that threw. Three occurrences only, because this
                                    * runs inside a vectored handler on every throw in the
                                    * process and the game throws routinely - the point is to
                                    * characterise the noise once per session, not to trace it.
                                    */
                                   if (n <= 3)
                                   {
                                       void* frames[8]{};
                                       const auto captured = CaptureStackBackTrace(1, 8, frames, nullptr);

                                       for (USHORT frame = 0; frame < captured; ++frame)
                                       {
                                           HMODULE mod{};
                                           if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                                      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                                  static_cast<LPCSTR>(frames[frame]), &mod) &&
                                               mod)
                                           {
                                               char path[MAX_PATH]{};
                                               GetModuleFileNameA(mod, path, MAX_PATH);
                                               const auto rva = reinterpret_cast<uint64_t>(frames[frame]) -
                                                                reinterpret_cast<uint64_t>(mod);
                                               spdlog::warn("[Crash]   #{} frame {}: {}+0x{:X}", n, frame, path, rva);
                                           }
                                           else
                                           {
                                               spdlog::warn("[Crash]   #{} frame {}: 0x{:016X} (no module)", n, frame,
                                                            reinterpret_cast<uint64_t>(frames[frame]));
                                           }
                                       }

                                       spdlog::default_logger()->flush();
                                   }

                                   return EXCEPTION_CONTINUE_SEARCH;
                               }

                               // Only the ones that actually end a process.
                               const bool fatal = code == EXCEPTION_ACCESS_VIOLATION ||
                                                  code == EXCEPTION_STACK_OVERFLOW ||
                                                  code == EXCEPTION_ILLEGAL_INSTRUCTION ||
                                                  code == EXCEPTION_PRIV_INSTRUCTION ||
                                                  code == EXCEPTION_INT_DIVIDE_BY_ZERO ||
                                                  code == EXCEPTION_ARRAY_BOUNDS_EXCEEDED ||
                                                  code == 0xC0000409 /* __fastfail / stack cookie */ ||
                                                  code == 0xC0000374 /* heap corruption */;

                               if (!fatal)
                                   return EXCEPTION_CONTINUE_SEARCH;

                               const auto* pCtx = apInfo->ContextRecord;

                               spdlog::error("[Crash] code 0x{:08X} at 0x{:016X}, thread {}",
                                             code, reinterpret_cast<uint64_t>(pRec->ExceptionAddress),
                                             GetCurrentThreadId());

                               if (code == EXCEPTION_ACCESS_VIOLATION && pRec->NumberParameters >= 2)
                               {
                                   const char* op = pRec->ExceptionInformation[0] == 0   ? "read"
                                                    : pRec->ExceptionInformation[0] == 1 ? "write"
                                                                                         : "execute";
                                   spdlog::error("[Crash]   tried to {} 0x{:X}", op,
                                                 pRec->ExceptionInformation[1]);
                               }

                               spdlog::error("[Crash]   RIP={:016X} RSP={:016X} RBP={:016X}",
                                             pCtx->Rip, pCtx->Rsp, pCtx->Rbp);
                               spdlog::error("[Crash]   RAX={:016X} RCX={:016X} RDX={:016X}",
                                             pCtx->Rax, pCtx->Rcx, pCtx->Rdx);
                               spdlog::error("[Crash]   R8 ={:016X} R9 ={:016X} RBX={:016X}",
                                             pCtx->R8, pCtx->R9, pCtx->Rbx);

                               // The module and offset, so the address means something
                               // without a dump to attribute it against.
                               HMODULE mod{};
                               if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                      static_cast<LPCSTR>(pRec->ExceptionAddress), &mod))
                               {
                                   char path[MAX_PATH]{};
                                   GetModuleFileNameA(mod, path, MAX_PATH);
                                   const auto rva = reinterpret_cast<uint64_t>(pRec->ExceptionAddress) -
                                                    reinterpret_cast<uint64_t>(mod);
                                   spdlog::error("[Crash]   in {}+0x{:X}", path, rva);
                               }

                               spdlog::default_logger()->flush();

                               // Report only. Let the game handle it as it normally would.
                               return EXCEPTION_CONTINUE_SEARCH;
                           });

                       // The termination paths themselves, which raise no SEH exception at
                       // all and are therefore invisible to the handler above.
                       //
                       // This is where the evidence points. The vectored handler was
                       // installed and never fired, yet the process died - so nothing threw.
                       // std::terminate and abort both end a process quietly, and both are
                       // reachable from an uncaught C++ exception or a failed assertion in
                       // any library in the address space, ours included.
                       std::set_terminate(
                           []()
                           {
                               spdlog::error("[Crash] std::terminate called on thread {}", GetCurrentThreadId());

                               if (const auto e = std::current_exception())
                               {
                                   try
                                   {
                                       std::rethrow_exception(e);
                                   }
                                   catch (const std::exception& ex)
                                   {
                                       spdlog::error("[Crash]   uncaught std::exception: {}", ex.what());
                                   }
                                   catch (...)
                                   {
                                       spdlog::error("[Crash]   uncaught non-std exception");
                                   }
                               }
                               else
                               {
                                   spdlog::error("[Crash]   no in-flight exception - terminate called directly");
                               }

                               spdlog::default_logger()->flush();
                               std::abort();
                           });

                       std::signal(SIGABRT,
                                   [](int)
                                   {
                                       spdlog::error("[Crash] SIGABRT on thread {} - something called abort()",
                                                     GetCurrentThreadId());

                                       // WHO called it. This is the whole question now.
                                       //
                                       // The 21:03:35 run proved the process is aborted, not
                                       // crashed - no SEH exception reached the vectored
                                       // handler, and no std::terminate ran, so it is a
                                       // DIRECT abort() call. Only a few things do that here:
                                       // flecs's ecs_os_abort, mimalloc on a fatal heap
                                       // error, or a CRT assertion. Neither our [Heap]
                                       // handler nor a flecs assert logged anything, so
                                       // elimination cannot separate them - but the return
                                       // addresses can.
                                       //
                                       // Module+RVA rather than symbols, because the PDB
                                       // will not load (dbghelp reports SymType None even
                                       // with a matching GUID). Whichever module owns these
                                       // frames is the culprit, and
                                       // tools/AnalyseCrashDump.ps1 can name the function
                                       // from the RVA the same way it does for a dump.
                                       void* frames[48]{};
                                       const auto captured =
                                           RtlCaptureStackBackTrace(0, 48, frames, nullptr);

                                       for (USHORT i = 0; i < captured; ++i)
                                       {
                                           HMODULE mod{};
                                           if (GetModuleHandleExA(
                                                   GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                   static_cast<LPCSTR>(frames[i]), &mod))
                                           {
                                               char path[MAX_PATH]{};
                                               GetModuleFileNameA(mod, path, MAX_PATH);

                                               const char* name = strrchr(path, '\\');
                                               name = name ? name + 1 : path;

                                               spdlog::error("[Crash]   #{:02} {}+0x{:X}", i, name,
                                                             reinterpret_cast<uint64_t>(frames[i]) -
                                                                 reinterpret_cast<uint64_t>(mod));
                                           }
                                           else
                                           {
                                               spdlog::error("[Crash]   #{:02} 0x{:016X} <no module>", i,
                                                             reinterpret_cast<uint64_t>(frames[i]));
                                           }
                                       }

                                       spdlog::default_logger()->flush();
                                       std::_Exit(3);
                                   });

                       spdlog::info("[Crash] vectored handler + terminate/abort hooks installed");
                   });
}

void NetworkWorldSystem::OnInitialize(const RED4ext::JobHandle& aJob)
{
    spdlog::info("[OnInitialize]");

    IGameSystem::OnInitialize(aJob);

    if (Settings::IsDisabled())
        return;

    // Usually installed already, right after plugin load (Main.cpp); call_once makes this a no-op then.
    InstallCrashReporter();

    // Let flecs speak. Nothing was listening, which is why the crashes are silent.
    //
    // flecs reports its own fatal misuse - "invalid move assignment for %s", the illegal
    // ctor/move handlers in addons/cpp/lifecycle_traits.hpp - through ecs_os_api.log_, and
    // this project never set that callback on either half. So the library was formatting a
    // message that names the exact offending component and writing it into a null handler
    // before aborting. Every one of these crashes ends with the client simply gone and the
    // log stopping mid-line, and this is why.
    //
    // The %s in that message is the type name. Routing this means the next occurrence tells
    // us WHICH component is being moved illegally instead of leaving it to be inferred from
    // a faulting address - which has been wrong three times, because the address is where
    // the damage was touched, never where it was done.
    {
        ecs_os_set_api_defaults();
        ecs_os_api_t api = ecs_os_get_api();

        api.log_ = [](int32_t aLevel, const char* acpFile, int32_t aLine, const char* acpMessage)
        {
            const char* file = acpFile ? acpFile : "?";
            const char* msg = acpMessage ? acpMessage : "";

            // Negative levels are errors and fatals in flecs; everything else is chatter we
            // do not want a line of per frame.
            if (aLevel < 0)
            {
                spdlog::error("[flecs] {}:{} {}", file, aLine, msg);

                // FLUSH IMMEDIATELY. A flecs assert calls this and then ecs_os_abort(),
                // and abort() does not unwind, does not run destructors and does not flush
                // spdlog - so the one message worth having is left sitting in a buffer that
                // is never written.
                //
                // That is almost certainly what happened on 27 August. Two consecutive
                // terminations produced NO crash dump at all, where all fifteen before them
                // produced one every time - which is what an abort looks like rather than an
                // access violation - and yet the log showed nothing. A fired assert plus a
                // lost buffer explains both halves at once.
                spdlog::default_logger()->flush();
            }
            else if (aLevel == 0)
                spdlog::warn("[flecs] {}", msg);
        };

        // Put flecs on OUR allocator, which is the one built with guard pages.
        //
        // The heap tripwire was watching the wrong heap. ecs_os_set_api_defaults() leaves
        // flecs on the system allocator, so secure mimalloc never covered a single flecs
        // allocation - including the stack cursors the client keeps dying inside. That is
        // why the run of 13:54 crashed with nothing to say for itself: mimalloc was
        // guarding memory that was never involved.
        //
        // Routed here so a corrupted flecs structure runs into a guard page and reports,
        // instead of being read back later as a small integer pretending to be a pointer.
        api.malloc_ = [](ecs_size_t aSize) -> void*
        { return mi_malloc(static_cast<size_t>(aSize)); };

        api.calloc_ = [](ecs_size_t aSize) -> void*
        { return mi_calloc(1, static_cast<size_t>(aSize)); };

        api.realloc_ = [](void* apPtr, ecs_size_t aSize) -> void*
        { return mi_realloc(apPtr, static_cast<size_t>(aSize)); };

        // The 0xDD poisoning that used to live here is GONE.
        //
        // It filled every freed flecs allocation with 0xDD so a cursor read after being
        // freed would say "0xDDDDDDDDDDDDDDDD" instead of looking like an uninitialised
        // object. It was hunting a use-after-free, and it never found one - because there
        // was none. The crash was two threads in the stack allocator at once, fixed by
        // keeping flecs on one thread (see ServerIdRegistry.h), and poisoning could not
        // have seen that: those cursors are carved from live stack pages and never freed.
        //
        // Removed rather than left in, because it memset the WHOLE block on every single
        // free, which is real cost on a path flecs uses constantly. The routing onto
        // mimalloc stays - that is a deliberate choice, not an instrument.
        api.free_ = [](void* apPtr) { mi_free(apPtr); };

        ecs_os_set_api(&api);
    }

    // Components that OWN MEMORY, declared before anything can touch one.
    //
    // NetworkWorldSystem IS a flecs::world, and until now the client registered nothing at
    // all - so every component was registered implicitly, by whichever code path happened
    // to touch it first, and a component discovered that way is treated as plain data.
    // flecs then memcpy's it on an archetype move and never runs a destructor.
    //
    // Two of ours cannot survive that. InterpolationComponent holds a List<Timepoint>
    // (std::list, on every networked entity, growing as position updates arrive) and
    // DriverComponent holds a std::shared_ptr. memcpy'ing either duplicates an owning
    // pointer without telling the owner: the list's nodes get freed twice, the shared_ptr
    // refcount goes wrong, and the heap is quietly corrupted. The crash lands later, in
    // whatever unlucky code next walks a free list - which is why nothing logs near it.
    //
    // That is Cam's crash of 27 August: four dumps, all EXCEPTION_ACCESS_VIOLATION inside
    // this DLL at the same instruction, reading [rax+0x12] where rax held 0x11 and 0x13 -
    // small integers being used as pointers, the signature of freed and reused memory
    // rather than a missing null check.
    //
    // This is the same bug the server hit and the server's World.cpp already carries the
    // matching list, ending with the note that anything non-trivial added later belongs on
    // it. The client simply never had one. The tags and POD components are listed too, so
    // the rule is "every component goes here" and nobody has to make the judgement call
    // again after adding a std::string to one of them.
    component<InterpolationComponent>();
    component<DriverComponent>();
    component<EntityComponent>();
    component<SpawningComponent>();

    // Registering a component is not enough on its own - the type has to be one flecs can
    // actually move, or flecs quietly installs ecs_move_illegal/ecs_move_ctor_illegal and
    // aborts the moment an entity carrying it changes archetype:
    //
    //     template <typename T, if_not_t< std::is_move_assignable<T>::value > = 0>
    //     ecs_move_t move() { return ecs_move_illegal; }
    //
    // Asserting it here means a component that cannot survive an archetype change fails the
    // BUILD, naming itself, instead of killing the client seconds after a player spawns and
    // leaving a faulting address that says nothing about which type was at fault.
    static_assert(std::is_move_assignable_v<InterpolationComponent>,
                  "InterpolationComponent must be move assignable or flecs will abort on archetype change");
    static_assert(std::is_move_constructible_v<InterpolationComponent>,
                  "InterpolationComponent must be move constructible");
    static_assert(std::is_move_assignable_v<DriverComponent>,
                  "DriverComponent must be move assignable or flecs will abort on archetype change");
    static_assert(std::is_move_constructible_v<DriverComponent>,
                  "DriverComponent must be move constructible");
    static_assert(std::is_move_assignable_v<EntityComponent>,
                  "EntityComponent must be move assignable or flecs will abort on archetype change");
    static_assert(std::is_move_constructible_v<EntityComponent>,
                  "EntityComponent must be move constructible");
    static_assert(std::is_move_assignable_v<SpawningComponent>,
                  "SpawningComponent must be move assignable or flecs will abort on archetype change");
    static_assert(std::is_move_constructible_v<SpawningComponent>,
                  "SpawningComponent must be move constructible");
    static_assert(std::is_default_constructible_v<InterpolationComponent> &&
                  std::is_default_constructible_v<DriverComponent> &&
                  std::is_default_constructible_v<EntityComponent> &&
                  std::is_default_constructible_v<SpawningComponent>,
                  "flecs default-constructs components when an entity moves between archetypes");

    const auto pNetworkService = Core::Container::Get<NetworkService>();
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleCharacterLoad>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleEntityUnload>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleTeleport>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleSpawnCharacterResponse>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleOpenCharacterCreator>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleNotifyMoney>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleNotifyCall>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleNotifyPossessions>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleNotifyTrade>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleRequestCharacterName>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleWorldState>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleInteraction>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleAppearanceUpdate>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleVoiceFrame>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleStatusEffect>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleDamageResult>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleCombatState>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleWeaponEvent>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleQuickhackUpload>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleVehicleControlAssigned>(this);
    pNetworkService->RegisterHandler<&NetworkWorldSystem::HandleCharacterList>(this);

    m_remotePlayerId = std::nullopt;

    m_pCreatePuppet = Red::GetFunction(GetType(), "CreatePuppet");
    m_pDeletePuppet = Red::GetFunction(GetType(), "DeletePuppet");

    m_interpolationSystem = RED4ext::MakeHandle<InterpolationSystem>();
    m_interpolationSystem->OnInitialize(aJob);

    m_appearanceSystem = RED4ext::MakeHandle<AppearanceSystem>();
    m_appearanceSystem->OnInitialize(aJob);

    m_chatSystem = RED4ext::MakeHandle<ChatSystem>();
    m_chatSystem->OnInitialize(aJob);

    m_vehicleSystem = RED4ext::MakeHandle<VehicleSystem>();
    m_vehicleSystem->OnInitialize(aJob);
}

void NetworkWorldSystem::Connect()
{
    ConnectAs(false);
}

void NetworkWorldSystem::ConnectFromMenu()
{
    ConnectAs(true);
}

void NetworkWorldSystem::ConnectAs(const bool aFromMenu)
{
    /**
     * NOT THROUGH THE LAUNCHER, NOT CONNECTING. Cam's rule, 2026-09-03.
     *
     * Enforced HERE rather than only in the menu, because the menu is a suggestion and this
     * is the door. Script can be edited by anyone who can open a text file - the entries
     * are hidden without --online, but hiding a button is not the same as closing the path
     * behind it, and the difference matters for a server whose characters are its whole
     * point.
     *
     * The same check the rest of the client already makes (Settings::IsDisabled), so there
     * is one answer to "is this a multiplayer session" rather than two that can disagree.
     */
    if (Settings::IsDisabled())
    {
        spdlog::warn("[Connect] refused - this game was not started through the Night City "
                     "Online launcher");
        return;
    }

    auto address = fmt::format("{}:{}", Settings::Get().ip, Settings::Get().port);

    // Log the address we actually dial. The launch arguments must use the
    // --ip=<addr> --port=<n> form; anything else silently leaves these at their
    // defaults (127.0.0.1:11778) and the connection times out against your own PC.
    spdlog::info("Connecting to {}", address);

    // A denial describes the attempt it refused, never the one about to be made.
    ClearConnectionDenial();

    const auto& service = Core::Container::Get<NetworkService>();

    // BEFORE the dial, not after. This records whether the player is already in the world
    // at the moment they asked to connect, which is what decides whether authentication is
    // allowed to spawn them - see CaptureSpawnIntent. Asked afterwards it becomes a race
    // against whatever else the press set in motion.
    service->CaptureSpawnIntent(aFromMenu);

    service->Connect(address);
}

void NetworkWorldSystem::SetConnectionDenial(const uint32_t aCode, const std::string& acMessage,
                                             const std::string& acRequiredManifest)
{
    m_denialCode = aCode;
    m_denialMessage = acMessage;
    m_requiredManifest = acRequiredManifest;
}

void NetworkWorldSystem::ClearConnectionDenial()
{
    m_denialCode = 0;
    m_denialMessage.clear();
    m_requiredManifest.clear();
}

void NetworkWorldSystem::Disconnect()
{
    // Save on the way out, before the socket closes.
    //
    // The ninety-second timer is a backstop, not a guarantee: somebody who buys a gun and
    // leaves twenty seconds later would have bought nothing, and would be handed the older
    // inventory on their next join - which reads exactly like the server eating their
    // money. Nobody should have to know a command exists to keep what they earned.
    //
    // Before Close(), obviously - there is no sending anything afterwards. This only
    // covers a deliberate disconnect; a crash or a pulled cable still falls back to the
    // timer, which is why the timer exists as well as this.
    const auto& service = Core::Container::Get<NetworkService>();

    if (service && service->IsConnected() && !m_restorePending && MaySaveCharacter())
    {
        spdlog::info("[Inventory] saving on disconnect");
        SaveCharacterAppearance(true);
    }
    else if (service && service->IsConnected() && !MaySaveCharacter())
    {
        // Refusing to save is the RIGHT outcome here, not a failure.
        //
        // This is the exact line that would have saved Cam's character on 27 August. The
        // world had been detached and reloaded from his local save, so the body about to be
        // captured was the singleplayer template - and saving it replaced a real character
        // with 409 stacks of somebody else's inventory.
        //
        // Losing the last few minutes of a session is recoverable. Overwriting the stored
        // character is not.
        spdlog::warn("[Inventory] NOT saving on disconnect - state is {}, not Live. The body in "
                     "the world is not this character, so saving it would overwrite the stored "
                     "record with somebody else's.",
                     CharacterStateName(m_characterState));
    }

    // The player's own hand ends a resume too: without this, leaving the server during
    // the redial window would be undone three seconds later by the next dial.
    Core::Container::Get<NetworkService>()->CancelResume("the player chose to disconnect");

    Core::Container::Get<NetworkService>()->Close();
}

bool NetworkWorldSystem::IsResuming() const
{
    const auto& service = Core::Container::Get<NetworkService>();
    return service && service->IsResuming();
}

void NetworkWorldSystem::OnConnected()
{
    RED4ext::StackArgs_t args;
    ExecuteFunction(this, this->GetNativeType()->GetFunction("OnConnected"), nullptr, args);

    // Voice starts with the session, not with the first key press.
    //
    // Opening a microphone and a render endpoint takes long enough to be heard as a clipped
    // first word if it happened when somebody pressed talk. Starting here means the audio
    // path is already warm and push-to-talk only flips a flag.
    //
    // Devices and volumes come from the launcher (Settings::Load). Empty ids follow the
    // Windows defaults, which is what somebody means by not having chosen.
    {
        const auto& settings = Settings::Get();

        m_voiceClient.SetMicVolume(settings.voiceMicVolume);
        m_voiceClient.SetPlaybackVolume(settings.voiceChatVolume);

        if (!m_voiceClient.Start(settings.voiceInputDevice.c_str(), settings.voiceOutputDevice.c_str()))
        {
            // Never fatal. Somebody with no working audio device still gets to play - they
            // just cannot talk, and the log says why rather than leaving it a mystery.
            spdlog::warn("[Voice] not available this session: {}", m_voiceClient.GetLastError());
        }
    }

    const auto pNetworkService = Core::Container::Get<NetworkService>();

    m_updatePlayerLocation = system("Update player location")
        .kind(flecs::OnUpdate)
        .interval(1.f / pNetworkService->GetServerSettings().get_update_rate())
        .run([this](flecs::iter& it)
        {
            // Do NOT release this iterator - see the appearance watch below.
            UpdatePlayerLocation();
        });

    // Once a second is plenty - somebody adjusting their face is not in a hurry, and this
    // is a null check until they actually are at a mirror.
    m_updateAppearance = system("Appearance watch")
        .interval(1.f)
        .run([this](flecs::iter& it)
        {
            // DO NOT release this iterator, by fini() OR by draining. Both were tried on
            // 27 August; both were reverted the same hour.
            //
            // The theory is sound and flecs states it in its own source - FLECS_STACK_LEAK_MSG
            // says "a stack allocator leak is most likely due to an unterminated iteration:
            // call ecs_iter_fini to fix" - and .run() genuinely does leave finalising to the
            // callback: run_delegate::invoke clears EcsIterIsValid, calls the function, and
            // returns without finalising. What actually happened:
            //
            //   while (it.next()) {}  ->  HUNG the client. These systems declare no
            //                             components and next() never returns false.
            //   it.fini();            ->  SEGFAULTED the SERVER. Exit 139, crash-looping
            //                             roughly a minute after each start, production down
            //                             until it was reverted.
            //
            // The conclusion the evidence supports: flecs finalises these iterators itself
            // somewhere after the callback returns, so doing it here is a double release.
            // Neither instrument is the way to whatever the cursor problem actually is.

            PollAppearanceChanges();
            PollEquipmentChanges();
        });

    // Save what the character owns on a timer, so nobody has to remember a command.
    //
    // Possessions changed constantly - every purchase, every pickup, every sale - and
    // until now the only things that stored them were /character save and a ripperdoc
    // visit. A player who bought a gun and logged off had bought nothing, and would be
    // handed the older inventory back on their next join, which reads as the server
    // eating their money.
    //
    // Ninety seconds is a compromise, not a computed figure: a full capture walks the
    // whole inventory and sends it, so once a second would be waste, and once every ten
    // minutes loses a real session's shopping to a crash.
    m_updatePossessions = system("Possessions autosave")
        .interval(90.f)
        .run([this](flecs::iter& it)
        {
            // Do NOT release this iterator - see the appearance watch above.
            const auto& service = Core::Container::Get<NetworkService>();
            if (!service || !service->IsConnected())
                return;

            // Never while a restore is outstanding.
            //
            // A capture running before the server's items have landed reads the pre-restore
            // inventory and stores THAT, overwriting the server's copy with a stale one -
            // and it would do it every ninety seconds, quietly, with a healthy-looking
            // number in the log. This is the same race the first-spawn save had to avoid.
            if (m_restorePending)
                return;

            // Nor after a world reload. m_restorePending only covers the window before the
            // FIRST restore lands; it says nothing about a detach an hour later, which is
            // how the template's inventory came to be written over Cam's character. See
            // OnBeforeWorldDetach.
            if (!MaySaveCharacter())
                return;

            SaveCharacterAppearance(true);
        });

    m_updateSpawningEntities = system<SpawningComponent>("Spawning entity process")
        .interval(0.2f)
        .write<EntityComponent>()
        .write<SpawningComponent>()
        .each([this](flecs::entity aEntity, SpawningComponent& aSpawning)
        {
            const auto pEntity = GetEntity(aSpawning.Id);

            if (!pEntity)
                return;

            if (const auto pOwner = Red::Cast<Red::GameObject>(pEntity))
            {
                if (pOwner->tags.Contains(Red::CName("CyberpunkMP.Vehicle")))
                    return;

                // Copied BEFORE the first structural change. aSpawning is a reference into this
                // entity's SpawningComponent column, and emplace/add below can move the entity to
                // another archetype - after which reading aSpawning.UsesDriver reads wherever the
                // column used to be. test.78, both clients: a puppet registered as a driver came
                // out of here with no DriverComponent and never reached the driver path.
                const auto spawnId = aSpawning.Id;
                auto* const pController = aSpawning.Controller;
                const bool usesDriver = aSpawning.UsesDriver;

                aEntity.emplace<EntityComponent>(spawnId, false, pController);

                // Added here rather than by an OnAdd observer - see InterpolationSystem.cpp
                // for why that observer was removed. The interpolator matches
                // <EntityComponent, InterpolationComponent>, so both must be present.
                aEntity.add<InterpolationComponent>();

                // Added here rather than by an OnAdd observer - see InterpolationSystem.cpp.
                // The interpolator matches <EntityComponent, InterpolationComponent>, so both
                // have to be present, and doing it in one place avoids a structural change
                // during observer dispatch.
                aEntity.add<InterpolationComponent>();

                // Driver puppets get their animation writer bound here, on the main
                // thread, with no engine hook involved - the driver re-binds itself if
                // a mount rebuilds the component later.
                spdlog::info("[Spawn] puppet {:x} promoted - driver {}", spawnId.hash,
                             usesDriver ? (IsGame231Layout() ? "yes" : "yes (transform only)") : "no (legacy controller)");

                if (usesDriver)
                {
                    // Off 2.31 the driver moves the puppet by transform ONLY, with no animation
                    // writer. PuppetDriver's AnimationDriver hands a mimic of a 2.31 engine struct
                    // to engine functions (Attach/SendParameters) - the same class of decode that
                    // has crashed 2.5 twice tonight. A null Driver is the transform-only mode:
                    // DriveEntity guards every use of it. The puppet glides without a walk cycle;
                    // a gliding player beats a crashed game.
                    if (IsGame231Layout())
                    {
                        auto pDriver = std::make_shared<PuppetDriver>();
                        pDriver->EnsureAttached(pEntity.GetPtr(), aEntity.raw_id());
                        aEntity.set<DriverComponent>({std::move(pDriver)});
                    }
                    else
                    {
                        aEntity.set<DriverComponent>({nullptr});
                    }
                }

                aEntity.remove<SpawningComponent>();

                pOwner->tags.Add(Red::CName("CyberpunkMP.Puppet"));
            }
        });

    m_interpolationSystem->OnConnected();
}

void NetworkWorldSystem::OnDisconnected(Client::EDisconnectReason aReason)
{
    m_leftWorld = false;

    // Release the microphone and the speakers before anything else. Leaving a capture
    // thread running after a disconnect would hold somebody's headset open for a session
    // that no longer exists - and on a reconnect, try to open it twice.
    m_voiceClient.Stop();

    each([this](flecs::entity entity, EntityComponent&)
        {
            DeSpawn(entity.raw_id());
            entity.destruct();
        });

    each([this](flecs::entity entity, SpawningComponent&)
        {
            DeSpawn(entity.raw_id());
            entity.destruct();
        });

    App::PuppetRegistry::Clear();
    App::PuppetRegistry::ClearDrivers();
    App::ServerIdRegistry::Clear();

    if (m_updatePlayerLocation)
        m_updatePlayerLocation.destruct();

    if (m_updateSpawningEntities)
        m_updateSpawningEntities.destruct();

    if (m_updateAppearance)
        m_updateAppearance.destruct();

    m_interpolationSystem->OnDisconnected();
    m_vehicleSystem->OnDisconnected();

    // A trade does not survive the session - the server cancels it on disconnect - but the
    // ending it pushes never reaches a client that is no longer connected. Taken down here
    // so the panel does not sit on screen offering a deal that no longer exists. A completed
    // trade still waiting to be applied is left armed: that move is owed either way.
    if (m_tradeState <= kTradeCommitting)
    {
        m_tradeState = kNoTrade;
        m_tradeReason = "Trade cancelled - the connection dropped.";
        Red::CallVirtual(Red::GetGameSystem<NetworkWorldSystem>(), "OnTradeStateChanged");
    }

    // The session id dies with the session. Only world detach cleared it before, so a
    // disconnect with the world still attached (server restart mid-play) left the old
    // id behind - and the reconnect streamed it at the new session, which the server
    // rejected packet by packet as an invalid entity: a player nobody could see move.
    m_remotePlayerId = std::nullopt;

    // Do not hold a strong blackboard handle across sessions; the next session
    // re-acquires against whatever player entity it actually has.
    m_psmBlackboard = {};
    m_psmOwner = {};
    m_pPsmGetInt = nullptr;

    RED4ext::StackArgs_t args;
    auto reason = (uint32_t)aReason;
    args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("Uint32"), &reason);
    ExecuteFunction(this, this->GetNativeType()->GetFunction("OnDisconnected"), nullptr, args);
}
