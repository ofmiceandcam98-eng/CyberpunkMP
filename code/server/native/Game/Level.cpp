#include "Level.h"

#include <Components/LevelTag.h>
#include <Components/MovementComponent.h>
#include <Components/PlayerComponent.h>
#include <Components/AppearanceComponent.h>
#include <Components/AttachmentComponent.h>
#include "Components/CellComponent.h"
#include <Components/CharacterComponent.h>
#include <Components/VehicleComponent.h>
#include <Components/AuthorityComponent.h>
#include <Components/NpcComponent.h>
#include <Components/HealthComponent.h>
#include <Components/WeaponComponent.h>
#include <Components/QuickhackComponent.h>

#include "GameServer.h"
#include "World.h"
#include "PlayerManager.h"
#include "WorldClock.h"
#include "Systems/ChatSystem.h"   // telling someone their seat is taken
#include "VehicleSeats.h"         // seat ids are CName hashes - names, never magic numbers
#include "Validation.h"           // sanity checks on anything a client sent
#include "LogThrottle.h"          // a refusal at movement rate is one line, not thirty a second

#include <chrono>
#include <cmath>                  // std::floor, for ToCell - see Level::kCellSize
#include <unordered_map>
#include <utility>

// Aliases for the contract in Level.h. Declared there because the client is told these
// numbers and checks our arithmetic against them - see the comment on Level::kCellSize.
constexpr static float sCellSize = Level::kCellSize;
constexpr static int16_t sCellLoadRadius = Level::kLoadRadius;
constexpr static int16_t sCellUnloadRadius = Level::kUnloadRadius;

static bool IsCellInRange(const GridCell::TPosition aCenter, const GridCell::TPosition aCell,
                          const int16_t aRange) noexcept
{
    return aCell.x >= aCenter.x - aRange && aCell.x < aCenter.x + aRange &&
           aCell.y >= aCenter.y - aRange && aCell.y < aCenter.y + aRange;
}

// Tells one player what is in somebody's hand.
//
// For whoever starts seeing a puppet after it drew its weapon: the event that said so went
// out before they could hear it, and a weapon is only announced when it changes.
static void SendHeldWeapon(const ConnectionId aConnection, flecs::entity aPuppet)
{
    const auto* pWeapon = aPuppet.get<WeaponComponent>();

    if (!pWeapon || pWeapon->WeaponId == 0)
        return;

    server::NotifyWeaponEvent event;
    event.set_id(aPuppet.id());
    event.set_kind(0);
    event.set_weapon_id(pWeapon->WeaponId);
    event.set_magazine_ammo(pWeapon->MagazineAmmo);

    GServer->Send(aConnection, event);
}

// An empty vehicle awaiting teardown.
//
// NOTHING SETS THIS ANY MORE, and the system that consumes it therefore never fires.
// Kept, rather than deleted, because it is the shape an abandoned-vehicle cleanup policy
// will want: a deadline per entity and a sweep that acts when it passes.
//
// It became unused when ReleaseVehicleIfEmpty stopped destroying empty vehicles and began
// parking them instead - a car whose driver got out is a parked car, not litter. The delay
// existed to absorb a seat swap, which is an exit and an enter a millisecond apart, where
// destroying at the exit deleted the car out from under the re-enter with its simulator
// still driving it. Parking is reversible, so that race no longer needs absorbing.
//
// Anyone reviving this: the trigger for removing a car should be a real lifecycle rule -
// stored, destroyed, owner reclaimed it, idle for hours - and never "the driver got out".
struct PendingReleaseComponent
{
    std::chrono::steady_clock::time_point At;
};

GridCell::TPosition Level::ToCell(const glm::vec3& acLocation) noexcept
{
    // std::floor, matching the client exactly. A plain cast truncates toward zero, which
    // for x = -1769 gives cell 0 where floor gives -1 - so the client, which floors,
    // computed a different cell and threw the load away as map-invalid.
    return {static_cast<int16_t>(std::floor(acLocation.x / sCellSize)),
            static_cast<int16_t>(std::floor(acLocation.y / sCellSize))};
}

Level::Level(World* apWorld) noexcept
    : m_pWorld(apWorld)
{
    GServer->RegisterHandler<&Level::HandleSpawnCharacterRequest>(this);
    GServer->RegisterHandler<&Level::HandleMoveEntityRequest>(this);
    GServer->RegisterHandler<&Level::HandleEnterVehicleRequest>(this);
    GServer->RegisterHandler<&Level::HandleExitVehicleRequest>(this);
    GServer->RegisterHandler<&Level::HandleUpdateAppearanceRequest>(this);
    GServer->RegisterHandler<&Level::HandleVoiceFrameRequest>(this);
    GServer->RegisterHandler<&Level::HandleCombatEventRequest>(this);
    GServer->RegisterHandler<&Level::HandleWeaponEventRequest>(this);
    GServer->RegisterHandler<&Level::HandleStatusEffectRequest>(this);
    GServer->RegisterHandler<&Level::HandleQuickhackRequest>(this);
    GServer->RegisterHandler<&Level::HandleQuickhackUploadRequest>(this);

    m_updateSystem = m_pWorld->system<const LevelActorTag>("Level Update")
        .each([this](flecs::entity aEntity, const LevelActorTag&)
        {
            Update(aEntity);
        });

    m_updateSystem.child_of(m_pWorld->entity("systems"));

    // Sweeps vehicles whose teardown grace expired. Occupancy is re-checked at the
    // deadline because an enter can arrive by a path that never touches the tag.
    m_releaseSystem = m_pWorld->system<const PendingReleaseComponent>("Vehicle release grace")
        .each([this](flecs::entity aVehicle, const PendingReleaseComponent& aPending)
        {
            if (std::chrono::steady_clock::now() < aPending.At)
                return;

            bool occupied = false;

            GetWorld()->each(
                [aVehicle, &occupied](flecs::entity, const AttachmentComponent& aAttachment)
                {
                    if (aAttachment.Parent == aVehicle)
                        occupied = true;
                });

            if (occupied)
            {
                aVehicle.remove<PendingReleaseComponent>();
                return;
            }

            Remove(aVehicle);
        });

    m_releaseSystem.child_of(m_pWorld->entity("systems"));
}

Level::Level(Level&& aLevel) noexcept
    : m_cells(std::exchange(aLevel.m_cells, {}))
    , m_pWorld(std::exchange(aLevel.m_pWorld, nullptr))
{
}

Level& Level::operator=(Level&& aLevel) noexcept
{
    std::swap(m_pWorld, aLevel.m_pWorld);
    std::swap(m_cells, aLevel.m_cells);

    return *this;
}

void Level::Add(flecs::entity aEntity) noexcept
{
    if (!aEntity)
        return;

    if(aEntity.has<PlayerComponent>())
    {
        AddPlayer(aEntity);
        return;
    }

    aEntity.add<LevelActorTag>();

    auto* pMovementComponent = aEntity.get<MovementComponent>();
    if (!pMovementComponent)
    {
        spdlog::error("Attempt to add entity to level without a movement component!");
        return;
    }

    const auto cellPosition = ToCell(pMovementComponent->Position);
    const auto pCell = GetCell(cellPosition);
    aEntity.set<CellComponent>({pCell});

    server::NotifyCharacterLoad load = Serialize(aEntity);

    flecs::entity owner = aEntity.parent();

    GetWorld()->each([this, &load, owner](flecs::entity aEntity, const PlayerComponent& aPlayerComponent, const LevelSystemTag&)
    {
        if (!IsDebug() && owner == aEntity)
            return;

        GServer->Send(aPlayerComponent.Connection, load);
    });

    pCell->Add(aEntity);
}

void Level::Remove(flecs::entity aEntity) noexcept
{
    if (!aEntity)
        return;

    if (aEntity.has<PlayerComponent>())
    {
        RemovePlayer(aEntity);
        return;
    }

    server::NotifyEntityUnload unload;
    unload.set_id(aEntity);

    flecs::entity owner = aEntity.parent();

    // Vehicles are the exception to skipping the owner: an ADOPTED car's owner holds a
    // network mirror (and engine copy) of it, and a spawned car's owner holds a memory
    // pairing its ids - without the unload, both linger as the ghost cars players kept
    // trying to board. Puppets keep the skip; a client must not be told to unload its
    // own character.
    const bool includeOwner = aEntity.has<AuthorityComponent>();

    GetWorld()->each([this, &unload, owner, includeOwner](flecs::entity aEntity, const PlayerComponent& aPlayerComponent)
    {
        if (!IsDebug() && owner == aEntity && !includeOwner)
            return;

        GServer->Send(aPlayerComponent.Connection, unload);
    });

    // The owner is skipped by the unload broadcast, so when the server destroys an
    // entity whose simulator still believes they are driving it, nothing told their
    // client to stop. That silence was a 512-packet rejected-move flood in one session.
    // An explicit revoke runs the client's existing stop-simulating path.
    if (const auto* pAuthority = aEntity.get<AuthorityComponent>(); pAuthority && owner)
    {
        if (const auto* pPlayer = owner.get<PlayerComponent>())
        {
            server::NotifyAuthorityRevoked revoked;
            revoked.set_entity_id(aEntity);
            revoked.set_epoch(pAuthority->Epoch);

            GServer->Send(pPlayer->Connection, revoked);
        }
    }

    if (auto* pCellComponent = aEntity.get<CellComponent>(); pCellComponent)
    {
        auto& pCell = pCellComponent->pCell;

        pCell->Remove(aEntity);

        if (pCell->Count() == 0)
        {
            m_cells.erase(pCell->GetPosition());
        }
    }

    aEntity.destruct();
}

void Level::Update(flecs::entity aEntity) noexcept
{
}

void Level::AddPlayer(flecs::entity aEntity) noexcept
{
    aEntity.add<LevelSystemTag>();

    auto* pPlayerComponent = aEntity.get<PlayerComponent>();
    if (!pPlayerComponent)
        return;

    // The world's clock and sky, before anything stands in the world - so the city a
    // player loads into is already showing the same hour everyone else is living in.
    if (auto* pClock = GetWorld()->get_mut<WorldClock>())
        pClock->SendTo(pPlayerComponent->Connection);

    Add(pPlayerComponent->Puppet);

    GetWorld()->each(
        [this, player = aEntity, pPlayerComponent](flecs::entity aEntity, const LevelActorTag&)
        {
            if (aEntity.parent() == player)
                return;

            GServer->Send(pPlayerComponent->Connection, Serialize(aEntity));
            SendHeldWeapon(pPlayerComponent->Connection, aEntity);
        });

    // Replay the rolling stock. Vehicle spawns and seat entries replicate through
    // observers (VehicleComponent.cpp, AttachmentComponent.cpp) - which by definition
    // only reach players PRESENT when they fire. A late joiner missed all of them, so
    // they got the characters (replayed above) and none of the cars: anyone already
    // driving appeared standing in the road, gliding along at highway speed, and every
    // parked car simply did not exist. Cars before seats, both after the characters -
    // the client queues a mount until its local copy of the vehicle is ready, but the
    // character being seated has to exist before the mount can name them.
    GetWorld()->each(
        [pPlayerComponent](flecs::entity aVehicle, const VehicleComponent& aVehicleComponent,
                           const MovementComponent& aMovementComponent)
        {
            common::Vector3 pos;
            pos.set_x(aMovementComponent.Position.x);
            pos.set_y(aMovementComponent.Position.y);
            pos.set_z(aMovementComponent.Position.z);

            server::NotifyVehicleLoad load;
            load.set_position(pos);
            load.set_id(aVehicle);
            load.set_rotation(aMovementComponent.Rotation.z);
            load.set_tweak_id(aVehicleComponent.TweakDBID);

            GServer->Send(pPlayerComponent->Connection, load);
        });

    GetWorld()->each(
        [player = aEntity, pPlayerComponent](flecs::entity aOccupant, const AttachmentComponent& aAttachment)
        {
            // Nothing of the joiner's can be seated this early; the guard keeps the
            // symmetry every other replication loop here has.
            if (aOccupant.parent() == player)
                return;

            server::NotifyVehicleEnter enter;
            enter.set_vehicle_id(aAttachment.Parent);
            enter.set_character_id(aOccupant);
            enter.set_sit_id(aAttachment.SlotId);

            GServer->Send(pPlayerComponent->Connection, enter);
        });
}

void Level::RemovePlayer(flecs::entity aEntity) noexcept
{
    aEntity.remove<LevelSystemTag>();
}

// The occupant who should inherit a departing simulator's car, front passenger first.
//
// Excludes everyone belonging to the departing PLAYER (their puppet may still be marked
// as sitting in the driver seat at disconnect time). A seat not in the list (a bike
// pillion, a future vehicle) still counts as a fallback - an arbitrary simulator beats
// none.
//
// The three ids used to be pasted hex with the names in comments. They are DERIVED now,
// from VehicleSeats.h, because a pasted hash is unverifiable by eye and goes silently
// wrong when a digit is mistyped - and the failure here would be subtle: a mistyped
// priority entry does not crash, it just never matches, so the car quietly hands itself to
// the wrong passenger or to nobody. The note this replaces had independently confirmed the
// FNV1a64 claim; that is now the mechanism rather than a comment about one.
static flecs::entity NextOccupant(flecs::entity aVehicle, flecs::entity aDepartingPlayer) noexcept
{
    constexpr uint64_t cSeatPriority[] = {
        Fnv1a64("seat_front_right"),
        Fnv1a64("seat_back_left"),
        Fnv1a64("seat_back_right"),
    };
    constexpr size_t cSeatCount = sizeof(cSeatPriority) / sizeof(cSeatPriority[0]);

    flecs::entity bySeat[cSeatCount]{};
    flecs::entity fallback{};

    aVehicle.world().each(
        [&](flecs::entity aOccupant, const AttachmentComponent& aAttachment)
        {
            if (aAttachment.Parent != aVehicle || aOccupant.parent() == aDepartingPlayer)
                return;

            for (size_t i = 0; i < cSeatCount; ++i)
            {
                if (aAttachment.SlotId == cSeatPriority[i])
                {
                    bySeat[i] = aOccupant;
                    return;
                }
            }

            if (!fallback)
                fallback = aOccupant;
        });

    for (const auto& occupant : bySeat)
        if (occupant)
            return occupant;

    return fallback;
}

// Takes a leaving player's cars with them - unless somebody is still inside.
//
// Vehicles are created as children of whoever is driving, so flecs destroys them when the
// player entity goes - silently. Everyone else's client had been told to spawn a copy and
// is never told to remove it, so every disconnect while driving left a permanent
// abandoned car in the other players' worlds. Routing it through Remove() sends the
// unload first.
//
// A passenger changes the answer entirely: deleting the car around them is worse than
// any alternative, so the car is handed to them instead and lives on.
void Level::RemoveOwnedVehicles(flecs::entity aPlayer) noexcept
{
    if (!aPlayer)
        return;

    Vector<flecs::entity> owned;

    GetWorld()->each(
        [aPlayer, &owned](flecs::entity aEntity, const VehicleComponent&)
        {
            if (aEntity.parent() == aPlayer)
                owned.push_back(aEntity);
        });

    // Collected first. Destroying entities from inside the iteration would invalidate it.
    for (auto vehicle : owned)
    {
        if (const auto next = NextOccupant(vehicle, aPlayer))
        {
            PromoteToDriver(vehicle, next.parent());
            continue;
        }

        // Nobody left inside, so park it rather than delete it.
        //
        // A player's connection dropping is not a reason for their car to stop existing.
        // It used to be: the vehicle was a child of the player entity, so losing the player
        // took the car with it - somebody's parked car evaporating out from under the
        // people standing next to it because its last driver alt-tabbed and timed out.
        //
        // Same parking as the exit path. The car keeps its network id, its position, and
        // its place on every client; the only thing it loses is a simulator, which is
        // correct, because the machine that was simulating it has gone.
        TransferAuthority(vehicle, flecs::entity::null());
    }
}

void Level::ClearAbandonedVehicles() noexcept
{
    // Only ever called with the world empty, so every vehicle still standing is by
    // definition abandoned - there is no occupant left to check for and no client left to
    // surprise. Collected before removing: destroying entities from inside the iteration
    // would invalidate it, the same reason RemoveOwnedVehicles collects first.
    Vector<flecs::entity> abandoned;

    GetWorld()->each([&abandoned](flecs::entity aEntity, const VehicleComponent&) { abandoned.push_back(aEntity); });

    if (abandoned.empty())
        return;

    for (auto vehicle : abandoned)
        Remove(vehicle);

    spdlog::info("Cleared {} abandoned vehicle(s) - no players left to own them", abandoned.size());
}

void Level::HandleSpawnCharacterRequest(PacketEvent<client::SpawnCharacterRequest>& aMessage) noexcept
{
    auto player = GetWorld()->get<PlayerManager>()->GetByConnectionId(aMessage.ConnectionId);

    glm::vec3 pos = {aMessage.get_position().get_x(), aMessage.get_position().get_y(), aMessage.get_position().get_z()};
    glm::vec3 rot = {0.f, 0.f, aMessage.get_rotation()};
    Vector<uint64_t> equipment = aMessage.get_equipment();
    const Vector<uint8_t> ccstate = aMessage.get_ccstate();

    server::SpawnCharacterResponse response;
    response.set_cookie(aMessage.get_cookie());

    auto* pComponent = player.get_mut<PlayerComponent>();
    if (!pComponent)
    {
        spdlog::warn("Received a spawn character request from player who doesn't have a player component!");

        GServer->Send(aMessage.ConnectionId, response);
        return;
    }

    // A spawn arrives once, and everything in it is stored and rebroadcast to every other
    // client - so this is the packet where a bad value does the most damage and gets the
    // least scrutiny.
    if (!Validation::IsSanePosition(pos) || !Validation::IsSaneRotation(rot))
    {
        spdlog::warn("Refused a spawn from {} at a nonsense position ({}, {}, {})",
                     pComponent->Username, pos.x, pos.y, pos.z);

        // Answered rather than ignored. The client waits on this response and would hang
        // at a black screen if we simply dropped it.
        GServer->Send(aMessage.ConnectionId, response);
        return;
    }

    // The appearance blob is relayed verbatim to everyone in range. Unbounded, it is a way
    // to make one join allocate arbitrary memory on the server and on every other client.
    // Real ones measure 6-9KB.
    constexpr size_t kMaxCcstate = 256 * 1024;
    constexpr size_t kMaxEquipment = 64;

    if (ccstate.size() > kMaxCcstate || equipment.size() > kMaxEquipment)
    {
        spdlog::warn("Refused a spawn from {} - {} bytes of appearance, {} equipment item(s)",
                     pComponent->Username, ccstate.size(), equipment.size());

        GServer->Send(aMessage.ConnectionId, response);
        return;
    }

    if (IsDebug())
    {
        pos += glm::vec3(2, 0, 0);
        rot += glm::vec3(0, 0, 3.1415);
    }

    // Put returning players back where they left off.
    //
    // The client spawns at whatever position its own singleplayer save had, which has
    // nothing to do with where this character was standing on the server. Somebody who
    // crashes in the middle of a scene should come back to that scene, not to wherever
    // their offline save last put V.
    //
    // The server's record wins, and the client is asked to move itself - it owns its own
    // position, so editing our copy alone would be undone by its next update.
    // A player the server has never seen starts where the server says, not where the world
    // template happens to leave V standing.
    //
    // Checked BEFORE the saved-position branch below, and only when there is no record at
    // all - a returning player is put back where they were, which is the whole point of
    // the position store. Getting this order wrong would teleport everybody to the
    // arrivals point on every single join.
    glm::vec3 startPosition;
    float startYaw = 0.f;

    // "Brand-new" means a brand-new CHARACTER, not an account nobody has seen.
    //
    // This is why /setstart appeared to do nothing. It tested whether the account had a
    // PlayerRecord, and a record is created the moment anything about a player is stored -
    // so by the time anyone reached this line they already had one, the condition was
    // false, and the arrivals point was skipped every single time. It could only ever have
    // fired for an account that had never been stored at all.
    //
    // Worse, it was the wrong question anyway: somebody who replaces their character with
    // a new one is exactly who the arrivals point is for, and they always have a record.
    //
    // The character's own flag answers it properly, and a replacement character defaults
    // to false so it is sent to the start point without anything having to reset it.
    const auto* pExistingCharacter = GServer->GetPlayerStore().FindCharacter(pComponent->DiscordId);

    // Dressed as the record says. What the client sent is what the world template happens to
    // be wearing, which is not this character's clothing unless nobody has saved any yet.
    if (pExistingCharacter && !pExistingCharacter->Worn.empty())
        equipment.assign(pExistingCharacter->Worn.begin(), pExistingCharacter->Worn.end());

    // The fire-once flag lives on the character record. TWO cases put a not-yet-placed
    // player here, and the difference is whether that record exists yet:
    //
    //   * a RETURNING new character - it was created in an earlier session, so the record is
    //     present with SpawnedBefore=false. Write the flag straight onto it (below).
    //
    //   * a BRAND-NEW character mid-creation - the account was pointed at a free slot but the
    //     creator's save has not landed, so the active slot is still EMPTY and FindCharacter
    //     returns null. This is the case that used to be excluded, and excluding it is why a
    //     freshly made character sat in the q000 box until they reconnected: relocation could
    //     only ever fire "the join after". We relocate them now and set a per-connection flag
    //     that the creator save (arriving moments later) consumes to write SpawnedBefore=true
    //     onto the new record - see PlayerComponent::RelocatedAwaitingRecord and
    //     ChatSystem::HandleSaveCharacterRequest.
    //
    // The repeat bug the old comment warned about ("teleport everybody to the arrivals point
    // on every single join") is still guarded: a returning player ALWAYS has a record in
    // their active slot with SpawnedBefore=true, so isNewHere is false for them. Only an empty
    // active slot - which is a character being born, not a returning one - reaches the
    // record-less branch, and the flag it sets lands on the record the very next save.
    const bool hasUnplacedRecord = (pExistingCharacter != nullptr) && !pExistingCharacter->SpawnedBefore;
    const bool bornThisSession = (pExistingCharacter == nullptr);
    const bool isNewHere = hasUnplacedRecord || bornThisSession;

    bool placedAtStart = false;

    if (isNewHere && GServer->GetStartPoint(startPosition, startYaw))
    {
        placedAtStart = true;

        pos = startPosition;
        rot = glm::vec3(0.f, 0.f, startYaw);

        server::NotifyTeleport teleport;

        common::Vector3 destination;
        destination.set_x(startPosition.x);
        destination.set_y(startPosition.y);
        destination.set_z(startPosition.z);
        teleport.set_position(destination);
        teleport.set_rotation(startYaw);

        GServer->Send(aMessage.ConnectionId, teleport);

        spdlog::info("New arrival {} placed at the start point ({:.1f}, {:.1f}, {:.1f})",
                     pComponent->Username, startPosition.x, startPosition.y, startPosition.z);

        // Recorded straight away, so this happens once per character rather than on every
        // join. When the record already exists, write the flag onto it now. When the
        // character is being born (no record yet), there is nothing to write to - so hand the
        // flag to the creator save through the component, and it lands on the new record the
        // moment it is created. Either way the flag ends up on the record, which is the
        // fire-once guarantee; the only difference is which handler writes it.
        if (pExistingCharacter)
        {
            auto updated = *pExistingCharacter;
            updated.SpawnedBefore = true;
            GServer->GetPlayerStore().SaveCharacter(pComponent->DiscordId, pComponent->Username, updated);
        }
        else
        {
            pComponent->RelocatedAwaitingRecord = true;
        }

        // Say it out loud, to the person it happened to.
        //
        // Being silently moved somewhere on arrival is indistinguishable from the mod
        // being broken - zeldfep, 2026-09-04, landing in an enclosed arrivals point:
        // "I'm in the damn box... don't just toss me in there." The placement is a
        // feature; being unable to tell it apart from a bug is not. Whoever lands here
        // now knows what moved them and that it is movable.
        if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
        {
            pChat->Tell(*pComponent,
                        "You have arrived at the crew's arrivals point. An admin can move it "
                        "with /setstart while standing somewhere better.");
        }
    }

    // Skipped entirely when they were just placed at the arrivals point.
    //
    // Both branches teleport, and this one runs second - so without the guard it would
    // immediately drag a new arrival back to the last position their account happened to
    // have stored, undoing the placement above and leaving no trace of why.
    const auto* pSaved = placedAtStart ? nullptr
                                       : GServer->GetPlayerStore().Find(pComponent->DiscordId);
    if (pSaved)
    {
        pos = glm::vec3(pSaved->X, pSaved->Y, pSaved->Z);
        rot = glm::vec3(0.f, 0.f, pSaved->Yaw);

        server::NotifyTeleport teleport;

        common::Vector3 position;
        position.set_x(pSaved->X);
        position.set_y(pSaved->Y);
        position.set_z(pSaved->Z);
        teleport.set_position(position);
        teleport.set_rotation(pSaved->Yaw);

        GServer->Send(aMessage.ConnectionId, teleport);

        spdlog::info("Restored {} to ({:.1f}, {:.1f}, {:.1f})", pComponent->Username,
                     pSaved->X, pSaved->Y, pSaved->Z);
    }

    // The server's character wins over whatever the client's save happens to contain.
    //
    // This is the line that ends the dependency on singleplayer saves. The client still
    // loads A save, because Cyberpunk has no way to build a world without one - but which
    // save that is stops mattering, because the appearance everyone SEES comes from here.
    // The save becomes a world template rather than anybody's identity.
    //
    // A player with no character yet keeps what they arrived with, so this is inert until
    // the creator exists and nothing breaks in the meantime.
    Vector<uint8_t> appearance = ccstate;

    if (const auto* pCharacter = GServer->GetPlayerStore().FindCharacter(pComponent->DiscordId))
    {
        if (!pCharacter->Appearance.empty())
        {
            const auto stored = Base64::Decode(pCharacter->Appearance);

            // A blob that decodes to nothing means the record is corrupt. Falling back to
            // what the client sent gets them into the world looking wrong, which beats
            // refusing to spawn them at all.
            if (!stored.empty())
            {
                appearance.assign(stored.begin(), stored.end());

                spdlog::info("Spawned {} as their saved character '{}' ({} bytes of appearance)",
                             pComponent->Username,
                             pCharacter->Name.empty() ? "unnamed" : pCharacter->Name,
                             stored.size());
            }
            else
            {
                spdlog::warn("Stored appearance for {} did not decode - using the client's",
                             pComponent->Username);
            }
        }

        // Ask on spawn if they still have not chosen a name.
        //
        // Asking only after the creator missed everybody who already had a character,
        // which was every existing player - their character was made before the prompt
        // existed, so the one moment that triggers it had already passed for them. This
        // is the route that reaches them, and it stops as soon as they answer.
        if (!pCharacter->NameChosen)
        {
            if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
                pChat->AskForCharacterName(*pComponent, *pCharacter);
        }
    }

    pComponent->Puppet = GetWorld()->entity()
        .child_of(player)
        .set<MovementComponent>({pos, rot, {}})
        .set<AppearanceComponent>({equipment, appearance})

        // Everyone arrives whole. Defaults live in the component rather than here so a
        // server-declared NPC gets the same treatment without a second spawn path - one
        // Combatant, per the brief.
        .set<HealthComponent>({})

        // Empty-handed until their client says otherwise. Present from the start so the
        // weapon path never has to ask whether the component exists.
        .set<WeaponComponent>({})

        // A full deck on arrival. RAM regeneration is the game's own curve and is not
        // modelled here - see QuickhackComponent.
        .set<QuickhackComponent>({});

    // The play-time anchor: this is the moment the character is actually standing in the
    // world, which is what PlayTimeSeconds counts - selector and menu time deliberately do
    // not. Folded into the record at every save and cleared at leave/disconnect; see
    // ChatSystem::FoldPlayTime.
    pComponent->WorldEnteredAt = std::chrono::duration_cast<std::chrono::seconds>(
                                     std::chrono::system_clock::now().time_since_epoch())
                                     .count();

    // The one line that says a person actually arrived in the world. Vehicle spawns log
    // similar-sounding lines and have been misread as player spawns during diagnosis;
    // this one names the human.
    spdlog::info("Puppet {:x} spawned for {} (connection {:x})",
                 pComponent->Puppet.id(), pComponent->Username, aMessage.ConnectionId);

    // Somebody with no character is told, once, on arrival.
    //
    // The server is the only side that knows whether they have one, and a player who is
    // silently playing as whoever the world template contains has no way to find out that
    // is not who they are meant to be. Being asked is the difference between a system that
    // exists and a system anybody uses.
    if (!GServer->GetPlayerStore().HasCharacter(pComponent->DiscordId))
    {
        // Ask for whatever they are wearing right now, and keep it as their character.
        //
        // This is what makes MULTIPLAYER - NEW CHARACTER work. That flow runs the game's
        // creator BEFORE the world exists and before anyone connects, so the client's
        // appearance watcher - which only runs while connected - never sees the session at
        // all. Somebody could spend ten minutes building a face and have none of it kept.
        //
        // Asking on first spawn catches it: by now they are standing in the world as
        // whoever they just made. The reply carries the body gender too, which the server
        // cannot read out of the appearance blob itself.
        server::OpenCharacterCreator capture;
        capture.set_capture_only(true);
        GServer->Send(aMessage.ConnectionId, capture);

        if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
        {
            pChat->Tell(*pComponent, "Welcome. This is now your character - the server will remember you.");
            pChat->Tell(*pComponent, "Choose what you are called with /name <name>.");
            pChat->Tell(*pComponent, "Any ripperdoc can change how you look later, and it saves by itself.");
        }

        spdlog::info("{} has no character yet - capturing the one they arrived as", pComponent->Username);
    }

    // Anything texted to this character while they were away.
    //
    // Here rather than at connect because arrival is the first moment they can read
    // anything, and because this is also where a character SWITCH lands - which is the
    // other time the answer changes, since the inbox belongs to the character and not to
    // the account. Somebody switching from their first character to their second must be
    // handed the second one's messages and none of the first one's.
    if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
        pChat->DeliverPendingMessages(*pComponent);

    // Hand back what this character owns.
    //
    // Sent with the spawn rather than afterwards, so there is no window in which somebody
    // is standing in the world holding whatever their local save gave them. Their save
    // decides nothing about their possessions any more; this does.
    //
    // has_possessions is the important flag. An empty inventory is ambiguous - it means
    // either "this character owns nothing" or "the server has never been told what they
    // own", and the two demand opposite behaviour. Applying an empty record to a character
    // created before possessions were stored would empty their pockets on their next
    // login, which is a far worse failure than a character keeping a save's contents for
    // one more session.
    if (const auto* pCharacter = GServer->GetPlayerStore().FindCharacter(pComponent->DiscordId))
    {
        const bool known = !pCharacter->Inventory.empty() || pCharacter->Money > 0;

        if (known)
        {
            // Built as a vector and set in one go - the generator here is netpack, not
            // protobuf, so there is no add_inventory() to append with.
            Vector<server::ItemStack> stacks;
            stacks.reserve(pCharacter->Inventory.size());

            for (const auto& stack : pCharacter->Inventory)
            {
                server::ItemStack entry;
                entry.set_id(stack.Id);
                entry.set_quantity(stack.Quantity);
                stacks.push_back(entry);
            }

            response.set_inventory(stacks);
            response.set_money(pCharacter->Money);
        }

        response.set_has_possessions(known);

        if (!pCharacter->Proficiencies.empty())
        {
            Vector<server::Proficiency> profs;
            profs.reserve(pCharacter->Proficiencies.size());

            for (const auto& prof : pCharacter->Proficiencies)
            {
                server::Proficiency entry;
                entry.set_type(prof.Type);
                entry.set_level(prof.Level);
                profs.push_back(entry);
            }

            response.set_proficiencies(profs);
        }

        if (!pCharacter->Attributes.empty())
        {
            Vector<server::Attribute> attrs;
            attrs.reserve(pCharacter->Attributes.size());

            for (const auto& a : pCharacter->Attributes)
            {
                server::Attribute entry;
                entry.set_type(a.Type);
                entry.set_value(a.Value);
                attrs.push_back(entry);
            }

            response.set_attributes(attrs);
        }

        if (!pCharacter->Perks.empty())
        {
            Vector<server::Perk> perks;
            perks.reserve(pCharacter->Perks.size());

            for (const auto& k : pCharacter->Perks)
            {
                server::Perk entry;
                entry.set_type(k.Type);
                entry.set_level(k.Level);
                perks.push_back(entry);
            }

            response.set_perks(perks);
        }

        // What appears in this player's phone.
        //
        // Derived from the vehicles they OWN, not from what their client reported having
        // unlocked. The client's own garage is a consequence of ownership here, never a
        // source of it - otherwise "which cars do I have" would be answered by the machine
        // most motivated to lie about it.
        //
        // Models rather than instances, because the phone menu is a list of models and
        // cannot be anything else. Owning three Quadras puts one Quadra in the menu; which
        // particular one arrives is the server's business, and /garage is where the
        // difference between them is visible.
        {
            Vector<String> models;

            for (const auto& vehicle : GServer->GetVehicles().OwnedBy(pComponent->DiscordId))
            {
                if (vehicle.ModelName.empty())
                    continue;

                const auto already = std::any_of(models.begin(), models.end(),
                                                 [&vehicle](const String& acName)
                                                 { return acName == vehicle.ModelName.c_str(); });

                if (!already)
                    models.push_back(String(vehicle.ModelName.c_str()));
            }

            if (!models.empty())
            {
                response.set_vehicles(models);
                spdlog::info("{} owns {} vehicle model(s) - unlocking them in their phone",
                             pComponent->Username, models.size());
            }
        }

        spdlog::info("{} spawns with {} stored item stack(s) and {} eddies{}",
                     pComponent->Username, pCharacter->Inventory.size(), pCharacter->Money,
                     known ? "" : " - nothing stored yet, their save keeps what it has");
    }

    // The server's version of which doors are open.
    //
    // Sent to everybody, not just to characters with stored possessions - an unlocked
    // building is a property of the world rather than of a character, and a new player
    // should walk into the same city as everyone else.
    {
        const auto& facts = GServer->GetWorldFacts().All();

        if (!facts.empty())
        {
            Vector<server::WorldFact> wire;
            wire.reserve(facts.size());

            for (const auto& fact : facts)
            {
                server::WorldFact entry;
                entry.set_name(fact.Name.c_str());
                entry.set_value(fact.Value);
                wire.push_back(entry);
            }

            response.set_facts(wire);
        }
    }

    response.set_id(pComponent->Puppet);
    GServer->Send(aMessage.ConnectionId, response);

    // Tell this player who THEY are, not just everybody else.
    //
    // The stored appearance above has always gone out to every other client - which is why
    // remote players looked correct - but never back to its owner. So the one person who
    // never saw their own character was the person playing it: Cam pressed MULTIPLAYER on
    // 27 August and walked out as the female template from his local save, at her last
    // position, holding her inventory, while everyone else saw the male character he had
    // actually made.
    //
    // Reusing NotifyAppearanceUpdate rather than adding fields to the spawn response, which
    // was the first attempt. netpack prefixes each message with a presence bitfield sized to
    // its optional fields - SpawnCharacterResponse reads 6 bits - so adding two would make
    // it 8 and every field after them would misalign on any client that had not been
    // rebuilt in lockstep. This message already carries exactly what is needed (an id, the
    // equipment and the ccstate) and the body gender is inside the blob, so nothing on the
    // wire changes and older clients are unaffected.
    //
    // Addressed to the player's OWN id. The client recognises it as itself and applies the
    // appearance to the local player instead of looking for a puppet under that id.
    if (!appearance.empty())
    {
        server::NotifyAppearanceUpdate own;
        own.set_id(pComponent->Puppet);
        own.set_equipment(equipment);
        own.set_ccstate(appearance);

        GServer->Send(aMessage.ConnectionId, own);

        spdlog::info("Sent {} their own stored appearance ({} bytes) so they play as their character",
                     pComponent->Username, appearance.size());
    }

    Add(player);
}

void Level::HandleMoveEntityRequest(PacketEvent<client::MoveEntityRequest>& aMessage) noexcept
{
    flecs::entity target(GetWorld()->get_world(), aMessage.get_id());

    // The four refusals below are throttled per entity id - see LogThrottle.h for the
    // measurements. A client that is wrong about an entity is wrong about it at movement
    // rate, so each of these was a flushed warning per packet: the live server once wrote
    // 89,531 of them in two hours. The first refusal for an id is always written in full,
    // then one line every five seconds for that id with "unlogged repeats" saying how many
    // arrived in between. The wording before that field is unchanged, so anything that
    // searches the log for these messages still finds them.
    uint64_t repeats = 0;

    if (!target)
    {
        static thread_local LogThrottle s_throttle;

        if (s_throttle.ShouldLog(aMessage.get_id(), repeats))
            spdlog::warn("Attempt to move invalid entity {:x} from connection {:x}, unlogged repeats={}",
                         aMessage.get_id(), aMessage.ConnectionId, repeats);
        return;
    }

    const auto player = target.parent();
    if (!player)
    {
        static thread_local LogThrottle s_throttle;

        if (s_throttle.ShouldLog(aMessage.get_id(), repeats))
            spdlog::warn("Attempt to move an entity without an owner from connection {:x}, move id={:#x} unlogged repeats={}",
                         aMessage.ConnectionId, aMessage.get_id(), repeats);
        return;
    }

    auto* pPlayer = player.get<PlayerComponent>();
    if (!pPlayer)
    {
        static thread_local LogThrottle s_throttle;

        // Every observed desync on the container deployment funnels through this branch,
        // so it says everything it knows: which id the client sent (generation bits
        // included), whether that entity is alive, and what the parent actually is.
        if (s_throttle.ShouldLog(aMessage.get_id(), repeats))
            spdlog::warn("The entity's owner is not a player! move id={:#x} alive={} target='{}' parent id={:#x} parent='{}' from connection {:x}, unlogged repeats={}",
                         aMessage.get_id(), target.is_alive(), target.name().c_str(),
                         player.raw_id(), player.name().c_str(), aMessage.ConnectionId, repeats);
        return;
    }

    if (pPlayer->Connection != aMessage.ConnectionId)
    {
        static thread_local LogThrottle s_throttle;

        if (s_throttle.ShouldLog(aMessage.get_id(), repeats))
            spdlog::warn("The entity's owner is not the current player! From connection {:x}, move id={:#x} unlogged repeats={}",
                         aMessage.ConnectionId, aMessage.get_id(), repeats);
        return;
    }

    // Stale-authority guard. Movement is unreliable and unordered across a handoff, so
    // the PREVIOUS simulator's packets can arrive after a transfer. The epoch names the
    // grant; a mismatch is dropped silently - that race is expected after every handoff,
    // not an attack, and a warning per stale packet would be pure noise. Entities that
    // never change hands (player puppets) carry no AuthorityComponent and skip this.
    if (const auto* pAuthority = target.get<AuthorityComponent>())
    {
        if (aMessage.get_epoch() != pAuthority->Epoch)
            return;
    }

    MovementComponent component;

    auto& pos = aMessage.get_position();

    if (aMessage.has_full_rotation())
    {
        component.Rotation = {aMessage.get_full_rotation().get_x(), aMessage.get_full_rotation().get_y(), aMessage.get_full_rotation().get_z()};
    }
    else
    {
        auto& rot = aMessage.get_rotation();

        component.Rotation = {0.f, 0.f, rot};
    }

    component.Position = {pos.get_x(), pos.get_y(), pos.get_z()};
    component.Velocity = aMessage.get_speed();
    component.Tick = aMessage.get_tick();
    component.Locomotion = aMessage.get_locomotion();
    component.UpperBody = aMessage.get_upper_body();

    // Carried forward, because the component is replaced wholesale below rather than
    // edited. Interest management sends only every Nth update to distant players, and a
    // sequence that reset to zero on every packet would make "every 4th" mean "every one".
    if (const auto* pPrevious = target.get<MovementComponent>())
    {
        /*
         * ORDERING. An older packet must never overwrite newer authoritative state.
         *
         * MoveEntityRequest is UNRELIABLE (client.proto marks it so), which is correct for
         * movement - retransmitting a stale position is worse than losing it - but it means
         * UDP reordering is expected rather than exceptional. Until now the server took
         * whatever arrived last, so a packet overtaken in flight could rewind the server's
         * idea of where somebody is.
         *
         * That is not only a visual problem. The server's position is what chat range,
         * voice range, jail geofencing, trade distance and medical distance are all decided
         * from, so a rewind is a wrong AUTHORIZATION answer, not just a wrong dot on a map.
         *
         * WHAT `tick` IS, established before writing this rather than assumed. It is
         * wall-clock milliseconds since the Unix epoch (NetworkWorldSystem::GetTick, and
         * InterpolationSystem.cpp:208 names the magnitude - ~1.787e12). That has three
         * consequences worth stating, because each removes machinery this would otherwise
         * have needed:
         *
         *   - it is globally monotonic, so there is no per-connection or per-character
         *     ordering domain to maintain;
         *   - it does NOT reset on spawn, respawn, character switch or reconnect, so none
         *     of those lifecycle transitions need a baseline reset - a respawn simply
         *     continues from the current wall clock;
         *   - a uint64 of milliseconds does not wrap in any timeframe that matters, so a
         *     plain comparison is correct and serial-number arithmetic would be inventing
         *     a problem.
         *
         * A NEW ENTITY starts with Tick == 0 and is accepted unconditionally, which is what
         * makes a fresh puppet - respawn, character switch, reconnect - work without any
         * special case: the ordering domain belongs to the component, and a new component
         * is a new domain.
         *
         * THE ONE REAL EDGE CASE is the client's wall clock moving backwards - an NTP
         * correction, or somebody changing their system time. Strict rejection would freeze
         * that player until real time caught up, which for a large jump is permanent. So a
         * jump backwards LARGER than any plausible reordering is treated as a clock reset
         * and accepted, re-baselining from there. That is safe rather than a hole: ownership
         * and epoch are already validated above, so this only ever concerns an entity the
         * sender already controls - and a client that wanted to put itself somewhere false
         * can simply send a position, which no ordering rule would catch anyway. The check
         * defends against the NETWORK reordering packets, not against a lying client.
         */
        constexpr uint64_t kClockResetMs = 30'000;

        const auto incoming = aMessage.get_tick();

        if (pPrevious->Tick != 0 && incoming <= pPrevious->Tick &&
            (pPrevious->Tick - incoming) < kClockResetMs)
        {
            // Stale. Dropped here, before the component is written and before anything is
            // marked pending - so it costs no state change, no replication and no walk of
            // the player list. Not logged: reordering is expected traffic, and a line per
            // stale packet would be the disk amplification this audit exists to remove.
            return;
        }

        component.Sequence = pPrevious->Sequence + 1;

        /*
         * Carried forward too, and they must be.
         *
         * ReplicatedSequence drives the wire value and the distance LOD; letting the
         * wholesale replace reset it to zero would make `sequence % 4` true on every single
         * update, so every distant player would get full-rate traffic - the interest
         * management silently switched off. ReplicationPending has to survive for the same
         * structural reason: a packet arriving between ticks must not clear the flag raised
         * by the packet before it.
         */
        component.ReplicatedSequence = pPrevious->ReplicatedSequence;
        component.ReplicationPending = pPrevious->ReplicationPending;
    }

    // Dropped, not clamped. See Validation.h - a non-finite position does not crash
    // anything, it silently switches off every system that measures distance, and then
    // gets written to the persistent store on disconnect so it survives a restart.
    //
    // Keeping the last good position is right: this arrives thirty times a second, so
    // discarding one is invisible, and inventing a position the player is not at would be
    // a desync we would then have to debug.
    if (!Validation::IsSanePosition(component.Position) ||
        !Validation::IsSaneRotation(component.Rotation) ||
        !Validation::IsSaneSpeed(component.Velocity))
    {
        // Rate-limited: a client stuck producing NaN would otherwise write thirty lines a
        // second and bury everything else in the log.
        static thread_local std::chrono::steady_clock::time_point s_lastComplaint{};
        const auto now = std::chrono::steady_clock::now();

        if (now - s_lastComplaint > std::chrono::seconds(5))
        {
            s_lastComplaint = now;
            spdlog::warn("Dropped a nonsense movement packet from {} - pos ({}, {}, {}) speed {}",
                         pPlayer->Username, component.Position.x, component.Position.y,
                         component.Position.z, component.Velocity);
        }

        return;
    }

    if constexpr (IsDebug())
    {
        component.Position += glm::vec3(5, 0, 0);
        if (!target.has<VehicleComponent>())
            component.Rotation += glm::vec3(0, 0, 3.1415);
    }

    const auto* pOldCell = target.get<CellComponent>();
    // {0, 0} rather than {}: Vector2 declares only a (x, y) constructor, so it has no
    // default one and TPosition{} does not compile. The value is unused when pOldCell is
    // null - the comparison below is short-circuited by !pOldCell - it just has to exist.
    const auto oldCellPosition = pOldCell ? pOldCell->pCell->GetPosition() : GridCell::TPosition{0, 0};
    const auto newCellPosition = ToCell(component.Position);

    target.set(component);

    if (!pOldCell || oldCellPosition != newCellPosition)
    {
        const auto pNewCell = GetCell(newCellPosition);
        if (pOldCell)
        {
            TransferCell(target, pOldCell->pCell, pNewCell);
        }
        else
        {
            target.set<CellComponent>({pNewCell});
            pNewCell->Add(target);
        }
    }
}

void Level::PromoteToDriver(flecs::entity aVehicle, flecs::entity aPlayer) noexcept
{
    if (!aVehicle || !aVehicle.is_alive() || !aPlayer || !aPlayer.is_alive())
        return;

    TransferAuthority(aVehicle, aPlayer);

    const auto* pPlayer = aPlayer.get<PlayerComponent>();
    if (!pPlayer)
        return;

    // The server picks the driver, never the clients.
    //
    // Every client can see who is in the car, so every client could work out a new driver
    // for itself - and they would not always agree, which is two people at one wheel. The
    // choice is made once here, by seat priority, and the chosen client is told.
    server::NotifyVehicleControlAssigned message;
    message.set_vehicle_id(aVehicle.id());

    GServer->Send(pPlayer->Connection, message);

    spdlog::info("{} promoted to driver of vehicle {:x}", pPlayer->Username, aVehicle.id());
}

void Level::BroadcastAppearance(flecs::entity aPuppet) noexcept
{
    if (!aPuppet || !aPuppet.is_alive())
        return;

    const auto* pAppearance = aPuppet.get<AppearanceComponent>();
    if (!pAppearance)
        return;

    const auto owner = aPuppet.parent();

    server::NotifyAppearanceUpdate message;
    message.set_id(aPuppet.id());
    message.set_equipment(pAppearance->equipment);
    message.set_ccstate(pAppearance->ccstate);

    // Everyone except the person it is about. Their own game already shows what they are
    // wearing - it is where the change came from - and echoing it back invites the client
    // to re-apply an appearance to the local player, which is a different code path with
    // its own hazards.
    GetWorld()->get_world().each(
        [&message, owner](flecs::entity player, const PlayerComponent& aPlayerComponent)
        {
            if (player == owner)
                return;

            GServer->Send(aPlayerComponent.Connection, message);
        });
}

// What each quickhack costs and does. THE SERVER'S OPINION, not the client's.
//
// A request names which hack; every number about it comes from here. That is the whole
// difference between "the client asked for Overheat" and "the client says Overheat does
// 999999 damage".
//
// These are deliberately placeholder values rather than Cyberpunk's real ones, which live
// in TweakDB and vary by cyberdeck, perks and hack tier. Getting them exactly right needs
// the same live-dump treatment the objectActions needed. Getting them ROUGHLY right makes
// the authority real today, and a wrong damage figure is a balance problem rather than a
// security one - which is the correct order to solve them in.
//
// Anything not listed is refused rather than given a default: an unknown hack is either a
// game update we have not looked at or a client inventing one, and both deserve a no.
static const std::unordered_map<uint64_t, QuickhackRule>& QuickhackRules()
{
    static const std::unordered_map<uint64_t, QuickhackRule> rules = {
        // DAMAGE IS ZERO ON EVERY ENTRY, and that is the correct value rather than a
        // placeholder waiting to be filled in.
        //
        // Cyberpunk applies quickhack damage through its ORDINARY hit pipeline - an Overheat
        // burns health via gameHitEvent exactly like a bullet. The hit hook therefore
        // already reports the game's own figure, computed with the attacker's cyberdeck,
        // perks and the target's resistances, none of which this server models.
        //
        // An earlier version of this table carried numbers I chose (Overheat = 25). Those
        // would have been added ON TOP of the native damage the hit path was already
        // carrying, so every damaging quickhack would have hit twice - once correctly and
        // once with a made-up figure. The bug was not that the values were wrong; it was
        // that they existed at all.
        //
        // THE FIRST NUMBER IS A CEILING, NOT A PRICE, and it is the same for every hack
        // deliberately. RAM cost is computed per use from the attacker's deck and perks, so
        // no per-hack figure here could be right - and a ceiling set to a guessed price
        // would silently UNDERCHARGE, clamping a legitimate expensive hack down to it.
        //
        // One generous bound does the only job a bound can do: refuse absurd values. The
        // pool is what actually limits hacking, and the pool is ours.
        //
        // The second number is always zero - see above. The third is a rate floor, not the
        // game's cooldown.
        //
        // What the server still owns is everything the client must not: the RAM pool,
        // whether a hack may run at all, and how often. Damage comes from the game, through
        // the same validated path a rifle uses.
        {TweakDBIDFromName("QuickHack.BaseOverheatHack"), {40.f, 0.f, 12000}},
        {TweakDBIDFromName("QuickHack.BrainMeltBaseHack"), {40.f, 0.f, 20000}},
        {TweakDBIDFromName("QuickHack.OverloadBaseHack"), {40.f, 0.f, 15000}},
        {TweakDBIDFromName("QuickHack.BaseContagionHack"), {40.f, 0.f, 18000}},
        {TweakDBIDFromName("QuickHack.SystemCollapseHackBase"), {40.f, 0.f, 60000}},
        {TweakDBIDFromName("QuickHack.SuicideHackBase"), {40.f, 0.f, 60000}},

        // Control and disruption. No direct damage - the effect IS the point.
        {TweakDBIDFromName("QuickHack.BaseBlindHack"), {40.f, 0.f, 10000}},
        {TweakDBIDFromName("QuickHack.BaseWeaponMalfunctionHack"), {40.f, 0.f, 12000}},
        {TweakDBIDFromName("QuickHack.BaseLocomotionMalfunctionHack"), {40.f, 0.f, 12000}},
        {TweakDBIDFromName("QuickHack.BaseCyberwareMalfunctionHack"), {40.f, 0.f, 15000}},
        {TweakDBIDFromName("QuickHack.BaseMemoryWipeHack"), {40.f, 0.f, 20000}},
        {TweakDBIDFromName("QuickHack.MadnessHackBase"), {40.f, 0.f, 30000}},

        // Cheap utility.
        {TweakDBIDFromName("QuickHack.BasePingHack"), {40.f, 0.f, 3000}},
        {TweakDBIDFromName("QuickHack.BaseWhistleHack"), {40.f, 0.f, 6000}},
        {TweakDBIDFromName("QuickHack.BaseCommsCallInHack"), {40.f, 0.f, 8000}},
        {TweakDBIDFromName("QuickHack.BaseCommsNoiseHack"), {40.f, 0.f, 8000}},
    };

    return rules;
}

void Level::HandleQuickhackRequest(PacketEvent<client::QuickhackRequest>& aMessage) noexcept
{
    enum : uint32_t
    {
        kAccepted = 0,
        kNoRam = 1,
        kOnCooldown = 2,
        kBadTarget = 3,
        kOutOfRange = 4,
        kUnknownHack = 5
    };

    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    const auto attacker = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!attacker)
        return;

    auto* pAttacker = attacker.get_mut<PlayerComponent>();
    if (!pAttacker || !pAttacker->Puppet || !pAttacker->Puppet.is_alive())
        return;

    const auto attackerPuppet = pAttacker->Puppet;

    auto* pQuickhack = attackerPuppet.get_mut<QuickhackComponent>();
    if (!pQuickhack)
        return;

    // Replay rejection, same rule as everywhere else.
    if (pQuickhack->HasSequence)
    {
        const int32_t age = static_cast<int32_t>(aMessage.get_sequence() - pQuickhack->LastSequence);

        if (age <= 0)
            return;
    }

    pQuickhack->LastSequence = aMessage.get_sequence();
    pQuickhack->HasSequence = true;

    const auto now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());

    auto refuse = [&](uint32_t aReason)
    {
        server::NotifyQuickhackResult result;
        result.set_source_id(attackerPuppet.id());
        result.set_target_id(aMessage.get_target_id());
        result.set_quickhack_id(aMessage.get_quickhack_id());
        result.set_accepted(false);
        result.set_reason(aReason);
        result.set_ram_after(pQuickhack->Ram);

        // Only the person who asked. A refusal is not news to anybody else.
        GServer->Send(pAttacker->Connection, result);

        spdlog::info("[QUICKHACK] refused {} from {} - reason {}", aMessage.get_quickhack_id(), pAttacker->Username,
                     aReason);
    };

    // A hack we do not have a rule for. Refused rather than defaulted - see QuickhackRules.
    const auto& rules = QuickhackRules();
    const auto rule = rules.find(aMessage.get_quickhack_id());

    if (rule == rules.end())
    {
        refuse(kUnknownHack);
        return;
    }

    flecs::entity target(GetWorld()->get_world(), aMessage.get_target_id());

    if (!target || !target.is_alive())
    {
        refuse(kBadTarget);
        return;
    }

    auto* pTargetHealth = target.get_mut<HealthComponent>();

    if (!pTargetHealth || pTargetHealth->LifeState != 0)
    {
        refuse(kBadTarget);
        return;
    }

    // Range. Quickhacks have per-hack ranges in the game's own rules; this is the outer
    // bound that stops one being run from across the city, and is noted as coarser than
    // the real thing rather than pretended to be it.
    constexpr float kMaxHackRange = 100.f;

    const auto* pAttackerMovement = attackerPuppet.get<MovementComponent>();
    const auto* pTargetMovement = target.get<MovementComponent>();

    if (pAttackerMovement && pTargetMovement)
    {
        const auto delta = pTargetMovement->Position - pAttackerMovement->Position;

        if (glm::dot(delta, delta) > kMaxHackRange * kMaxHackRange)
        {
            refuse(kOutOfRange);
            return;
        }
    }

    // Rate floor, per hack. Not the game's cooldown - see MinIntervalMs.
    if (const auto last = pQuickhack->LastUsedMs.find(aMessage.get_quickhack_id());
        last != pQuickhack->LastUsedMs.end() && now - last->second < rule->second.MinIntervalMs)
    {
        refuse(kOnCooldown);
        return;
    }

    // Regenerate the pool lazily, from however long has passed since it was last touched.
    if (pQuickhack->RamStampMs != 0 && now > pQuickhack->RamStampMs)
    {
        const auto elapsedSeconds = static_cast<float>(now - pQuickhack->RamStampMs) / 1000.f;

        pQuickhack->Ram =
            std::min(pQuickhack->MaxRam, pQuickhack->Ram + elapsedSeconds * QuickhackComponent::kRamRegenPerSecond);
    }

    pQuickhack->RamStampMs = now;

    // THE POOL IS OURS, THE PRICE IS THE GAME'S.
    //
    // The client reports what its own game charged, because that figure is computed from
    // the attacker's deck, perks and the target - there is no correct number the server
    // could hold. What the server refuses to accept is a price outside sane bounds, and
    // more importantly a spend the pool cannot cover.
    //
    // That is the same arrangement ammunition has: the game decides how fast a weapon
    // fires, the server decides how many rounds exist. A client can lie about the cost
    // within the ceiling and gain very little; it cannot refill, and it cannot overspend.
    float cost = aMessage.get_ram_cost();

    if (!std::isfinite(cost) || cost < 0.f)
        return;

    // A floor as well as a ceiling. Zero-cost hacks are how "the client reports the price"
    // becomes "the client hacks for free".
    constexpr float kMinRamCost = 1.f;

    cost = std::clamp(cost, kMinRamCost, rule->second.MaxRamCost);

    if (pQuickhack->Ram < cost)
    {
        refuse(kNoRam);
        return;
    }

    pQuickhack->Ram -= cost;
    pQuickhack->LastUsedMs[aMessage.get_quickhack_id()] = now;

    server::NotifyQuickhackResult result;
    result.set_source_id(attackerPuppet.id());
    result.set_target_id(target.id());
    result.set_quickhack_id(aMessage.get_quickhack_id());
    result.set_accepted(true);
    result.set_reason(kAccepted);
    result.set_ram_after(pQuickhack->Ram);

    GetWorld()->get_world().each([&result](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, result); });

    spdlog::info("[QUICKHACK] request {} | source {} ({}) | target {} | hack {} | validated TRUE | ram cost {:.1f} | "
                 "ram after {:.0f} | damage {:.0f}",
                 aMessage.get_sequence(), attackerPuppet.id(), pAttacker->Username, target.id(),
                 aMessage.get_quickhack_id(), rule->second.MaxRamCost, pQuickhack->Ram, rule->second.Damage);

    // Damage, if this hack does any - through the SAME path a bullet takes, so a quickhack
    // and a rifle reach a health bar identically. One damage pipeline, per the brief.
    if (rule->second.Damage <= 0.f)
        return;

    const float before = pTargetHealth->Health;
    const float after = std::max(0.f, before - rule->second.Damage);

    pTargetHealth->Health = after;

    const bool downed = after <= 0.f;

    if (downed)
        pTargetHealth->LifeState = 1;

    server::NotifyDamageResult damage;
    damage.set_event_id(0);
    damage.set_attacker_id(attackerPuppet.id());
    damage.set_target_id(target.id());
    damage.set_source_type(2); // quickhack
    damage.set_damage_type(0);
    damage.set_hit_zone(0);

    // Raw and final are the same figure here, and both are OURS. There is no client claim
    // to clamp because the request never carried one.
    damage.set_raw_damage(rule->second.Damage);
    damage.set_final_damage(before - after);
    damage.set_target_health_after(after);
    damage.set_target_max_health(pTargetHealth->MaxHealth);
    damage.set_killed(false);
    damage.set_knocked_down(downed);

    GetWorld()->get_world().each([&damage](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, damage); });

    if (downed)
        BroadcastCombatState(target);
}

void Level::HandleQuickhackUploadRequest(PacketEvent<client::QuickhackUploadRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    const auto attacker = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!attacker)
        return;

    const auto* pAttacker = attacker.get<PlayerComponent>();
    if (!pAttacker || !pAttacker->Puppet || !pAttacker->Puppet.is_alive())
        return;

    flecs::entity target(GetWorld()->get_world(), aMessage.get_target_id());

    if (!target || !target.is_alive())
        return;

    // Only the two states the game models. An upload that claims to be in some third state
    // is a client saying something the engine cannot produce.
    if (aMessage.get_state() > 1)
        return;

    server::NotifyQuickhackUpload message;
    message.set_target_id(target.id());
    message.set_source_id(pAttacker->Puppet.id());
    message.set_state(aMessage.get_state());
    message.set_quickhack_id(aMessage.get_quickhack_id());
    message.set_duration(aMessage.get_duration());

    // Everyone, target included. This is presentation rather than authority - nothing here
    // changes any state the server owns, which is why it needs no validation beyond "these
    // two entities exist". A forged upload notification makes somebody flicker; it cannot
    // hurt them, and the damage path is where that is defended.
    GetWorld()->get_world().each([&message](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, message); });
}

void Level::HandleStatusEffectRequest(PacketEvent<client::StatusEffectRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    const auto attacker = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!attacker)
        return;

    const auto* pAttacker = attacker.get<PlayerComponent>();
    if (!pAttacker || !pAttacker->Puppet || !pAttacker->Puppet.is_alive())
        return;

    // A downed player is not hacking anybody.
    if (const auto* pHealth = pAttacker->Puppet.get<HealthComponent>(); pHealth && pHealth->LifeState != 0)
        return;

    flecs::entity target(GetWorld()->get_world(), aMessage.get_target_id());

    if (!target || !target.is_alive())
        return;

    if (aMessage.get_effect_id() == 0)
        return;

    // Range, same outer bound the damage path uses. A quickhack has a real range in the
    // game's own rules; this is not that, it is the sanity check that stops an effect being
    // applied from across the city. Per-hack ranges need quickhack data the server does not
    // hold, and is noted as a gap rather than pretended away.
    constexpr float kMaxHackRange = 250.f;

    const auto* pAttackerMovement = pAttacker->Puppet.get<MovementComponent>();
    const auto* pTargetMovement = target.get<MovementComponent>();

    if (pAttackerMovement && pTargetMovement)
    {
        const auto delta = pTargetMovement->Position - pAttackerMovement->Position;

        if (glm::dot(delta, delta) > kMaxHackRange * kMaxHackRange)
            return;
    }

    server::NotifyStatusEffect message;
    message.set_target_id(target.id());
    message.set_source_id(pAttacker->Puppet.id());
    message.set_effect_id(aMessage.get_effect_id());
    message.set_stacks(aMessage.get_stacks());

    // Everyone who can see it, and crucially the TARGET - they are the one person for whom
    // this is not cosmetic. The effect was applied to their puppet on somebody else's
    // machine; this is what makes it happen to them.
    GetWorld()->get_world().each([&message](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, message); });

    spdlog::info("{} applied status effect {} to entity {}", pAttacker->Username, aMessage.get_effect_id(),
                 target.id());
}

void Level::HandleWeaponEventRequest(PacketEvent<client::WeaponEventRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    const auto player = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!player)
        return;

    auto* pPlayerComponent = player.get_mut<PlayerComponent>();
    if (!pPlayerComponent || !pPlayerComponent->Puppet || !pPlayerComponent->Puppet.is_alive())
        return;

    const auto puppet = pPlayerComponent->Puppet;

    // A downed combatant is not firing. Checked here as well as in the damage path, because
    // the two arrive independently and a client that stopped sending one would otherwise
    // keep the other.
    if (const auto* pHealth = puppet.get<HealthComponent>(); pHealth && pHealth->LifeState != 0)
        return;

    auto* pWeapon = puppet.get_mut<WeaponComponent>();
    if (!pWeapon)
        return;

    if (pWeapon->HasSequence)
    {
        const int32_t age = static_cast<int32_t>(aMessage.get_sequence() - pWeapon->LastSequence);

        if (age <= 0)
            return;
    }

    pWeapon->LastSequence = aMessage.get_sequence();
    pWeapon->HasSequence = true;

    const auto now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());

    enum : uint32_t
    {
        kEquip = 0,
        kUnequip = 1,
        kFire = 2,
        kReloadStart = 3,
        kReloadComplete = 4,
        kSwitchStart = 5,
        kSwitchComplete = 6,
        kMeleeSwing = 7,
        kThrow = 8
    };

    const auto kind = aMessage.get_kind();
    bool correctClient = false;

    switch (kind)
    {
    case kEquip:
    case kSwitchComplete:
    {
        // The server learns what somebody is holding from them, because it has no inventory
        // to check against - that is a real gap and is noted as one. What it does NOT accept
        // is the ammunition that comes with it, because that is the number worth forging.
        //
        // Taken on trust the first time a weapon is seen and defended from then on: a
        // re-equip cannot be used to top the magazine back up.
        if (pWeapon->WeaponId != aMessage.get_weapon_id())
        {
            pWeapon->WeaponId = aMessage.get_weapon_id();
            pWeapon->MagazineAmmo = aMessage.get_magazine_ammo();
            pWeapon->ReserveAmmo = aMessage.get_reserve_ammo();
        }

        pWeapon->Reloading = false;
        break;
    }

    case kUnequip:
        pWeapon->WeaponId = 0;
        pWeapon->Reloading = false;
        break;

    case kFire:
    {
        // Nothing in the magazine, nothing leaves the barrel. The single most valuable check
        // here, because infinite ammunition is the cheapest cheat to write.
        if (pWeapon->MagazineAmmo == 0)
        {
            correctClient = true;
            break;
        }

        // A ceiling on SUSTAINED fire - not a per-shot floor. The server does not model
        // weapons, so this is one rate for all, enough to separate a fast weapon from a script
        // firing forever without refusing legitimate automatic fire.
        //
        // Why not a per-shot floor: fire events arrive BATCHED. A burst of automatic fire is
        // delivered in one network flush and processed inside the same millisecond, so a
        // "refuse if <40ms since the previous shot" test - measured by server ARRIVAL time -
        // saw "0ms since the last one" for every shot after the first and refused them all,
        // then corrected the client (the gun felt dead). Arrival time is not shot time when
        // delivery batches (zeldfep + noremacxxi, test.21, 2026-09-10).
        //
        // GCRA (a leaky bucket as one virtual clock): caps the sustained rate at one shot per
        // T while tolerating a burst of up to tau/T shots arriving together. Batched delivery
        // passes; a script firing every frame forever runs the clock past tau and is refused.
        constexpr uint64_t kShotIntervalMs = 40;   // sustained: 1500 RPM, above anything shipped
        constexpr uint64_t kBurstToleranceMs = 500; // ~12 shots may arrive in one flush

        // Refuse only when the stream has run more than the tolerance ahead of the sustained
        // rate - genuine over-fire, not a delivery batch.
        if (pWeapon->ShotTatMs != 0 && now + kBurstToleranceMs < pWeapon->ShotTatMs)
        {
            spdlog::warn("Refused a shot from {} - sustained fire rate over the ceiling",
                         pPlayerComponent->Username);
            correctClient = true;
            break;
        }

        // Conforming shot. Advance the virtual clock, never letting it fall behind real time
        // (an idle gap resets the burst allowance rather than banking it).
        pWeapon->ShotTatMs = (now > pWeapon->ShotTatMs ? now : pWeapon->ShotTatMs) + kShotIntervalMs;
        pWeapon->MagazineAmmo -= 1;
        break;
    }

    case kReloadStart:
        if (pWeapon->ReserveAmmo == 0)
        {
            correctClient = true;
            break;
        }

        pWeapon->Reloading = true;
        pWeapon->ReloadStartedMs = now;
        break;

    case kReloadComplete:
    {
        // A completion with no start is a client refilling instantly. Refused, and the real
        // state sent back so the refusal is visible rather than silent.
        constexpr uint64_t kMinReloadMs = 500;

        if (!pWeapon->Reloading || now - pWeapon->ReloadStartedMs < kMinReloadMs)
        {
            spdlog::warn("Refused a reload from {}", pPlayerComponent->Username);
            correctClient = true;
            break;
        }

        // How big the magazine is comes from the client, for the same reason the weapon does:
        // there is no weapon table here. What the server enforces is CONSERVATION - rounds
        // come out of the reserve it is tracking, so a reload cannot create ammunition.
        const uint32_t wanted = aMessage.get_magazine_ammo() > pWeapon->MagazineAmmo
                                    ? aMessage.get_magazine_ammo() - pWeapon->MagazineAmmo
                                    : 0;

        const uint32_t moved = std::min(wanted, pWeapon->ReserveAmmo);

        pWeapon->MagazineAmmo += moved;
        pWeapon->ReserveAmmo -= moved;
        pWeapon->Reloading = false;

        if (moved != wanted)
            correctClient = true;

        break;
    }

    default:
        // Switch start, melee swing, throw: presentation only. Relayed so other people see
        // the animation, with no state to defend.
        break;
    }

    if (correctClient)
    {
        server::NotifyWeaponState state;
        state.set_weapon_id(pWeapon->WeaponId);
        state.set_magazine_ammo(pWeapon->MagazineAmmo);
        state.set_reserve_ammo(pWeapon->ReserveAmmo);

        GServer->Send(pPlayerComponent->Connection, state);
        return;
    }

    server::NotifyWeaponEvent event;
    event.set_id(puppet.id());
    event.set_kind(kind);
    event.set_weapon_id(aMessage.get_weapon_id());
    event.set_magazine_ammo(pWeapon->MagazineAmmo);
    event.set_position(aMessage.get_position());
    event.set_direction(aMessage.get_direction());

    // Everyone, the shooter included - their client predicted this locally and the echo is
    // what confirms the server agreed.
    GetWorld()->get_world().each([&event](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, event); });
}

void Level::BroadcastCombatState(flecs::entity aPuppet) noexcept
{
    if (!aPuppet || !aPuppet.is_alive())
        return;

    const auto* pHealth = aPuppet.get<HealthComponent>();
    if (!pHealth)
        return;

    server::NotifyCombatState message;
    message.set_id(aPuppet.id());
    message.set_health(pHealth->Health);
    message.set_max_health(pHealth->MaxHealth);
    message.set_life_state(pHealth->LifeState);

    // Everyone, including the owner. Unlike appearance - where echoing a change back to the
    // person who made it invites a re-apply loop - health is decided HERE, so the owner is
    // exactly who most needs telling. Their own client only ever proposed a number.
    GetWorld()->get_world().each([&message](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, message); });
}

void Level::HandleCombatEventRequest(PacketEvent<client::CombatEventRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    // The attacker is the CONNECTION. See CombatEventRequest - there is no attacker field
    // to forge.
    const auto attacker = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!attacker)
        return;

    auto* pAttackerComponent = attacker.get_mut<PlayerComponent>();
    if (!pAttackerComponent || !pAttackerComponent->Puppet || !pAttackerComponent->Puppet.is_alive())
        return;

    const auto attackerPuppet = pAttackerComponent->Puppet;

    auto* pAttackerHealth = attackerPuppet.get_mut<HealthComponent>();
    if (!pAttackerHealth)
        return;

    // A corpse cannot shoot. Checked before anything else because every rule below assumes
    // the attacker is a participant.
    if (pAttackerHealth->LifeState != 0)
        return;

    // Replay and duplicate rejection. A burst of fire is a rising sequence; a replayed
    // packet is not. Compared as a difference so wrap-around does not silently drop
    // everything for a full cycle.
    if (pAttackerHealth->HasCombatSequence)
    {
        const int32_t age = static_cast<int32_t>(aMessage.get_sequence() - pAttackerHealth->LastCombatSequence);

        if (age <= 0)
        {
            spdlog::warn("Dropped a stale or duplicate combat event from {} (sequence {})",
                         pAttackerComponent->Username, aMessage.get_sequence());
            return;
        }
    }

    flecs::entity target(GetWorld()->get_world(), aMessage.get_target_id());

    if (!target || !target.is_alive())
        return;

    auto* pTargetHealth = target.get_mut<HealthComponent>();
    if (!pTargetHealth)
        return;

    // Already down. Refusing rather than clamping to zero, so a body cannot be farmed for
    // events and so "killed" is reported exactly once.
    if (pTargetHealth->LifeState != 0)
        return;

    // Range. The cheapest physical-plausibility check there is, and the one that catches
    // the most: an attack from across the district is not a hit however well-formed the
    // packet is. Deliberately generous - this is an outer bound on what any weapon in the
    // game can reach, not a per-weapon range, which needs weapon state the server does not
    // own yet.
    constexpr float kMaxAttackRange = 250.f;

    const auto* pAttackerMovement = attackerPuppet.get<MovementComponent>();
    const auto* pTargetMovement = target.get<MovementComponent>();

    if (pAttackerMovement && pTargetMovement)
    {
        const auto delta = pTargetMovement->Position - pAttackerMovement->Position;

        if (glm::dot(delta, delta) > kMaxAttackRange * kMaxAttackRange)
        {
            spdlog::warn("Refused a combat event from {} - target is {:.0f}m away", pAttackerComponent->Username,
                         std::sqrt(glm::dot(delta, delta)));
            return;
        }
    }

    // What the client claimed, clamped to something a single hit can plausibly be.
    //
    // The engine's own numbers are trusted only as far as this: the client is the only
    // thing that can see what Cyberpunk calculated, so throwing its figure away would mean
    // reimplementing every weapon, mod and resistance in the game on the server. Clamping
    // is the compromise - a wrong number costs a fraction of a health bar, where an
    // unclamped one is an instant kill from anywhere.
    //
    // 100 is a full health pool, so this permits a one-shot kill (a sniper headshot is
    // one) while refusing the 999999 the brief calls out.
    constexpr float kMaxSingleHit = 100.f;

    float damage = aMessage.get_reported_damage();

    if (!std::isfinite(damage) || damage < 0.f)
        return;

    if (damage > kMaxSingleHit)
    {
        spdlog::warn("Clamped a combat event from {} - claimed {:.0f} damage", pAttackerComponent->Username, damage);
        damage = kMaxSingleHit;
    }

    pAttackerHealth->LastCombatSequence = aMessage.get_sequence();
    pAttackerHealth->HasCombatSequence = true;

    const float before = pTargetHealth->Health;
    const float after = std::max(0.f, before - damage);

    pTargetHealth->Health = after;

    // Downed, not dead. The client currently cannot die at all - Death.reds applies the
    // engine's Immortal flag so the death menu never opens - and a server that declared
    // people dead while their game refused to let them be would be the worst of both. Down
    // is the state both halves can agree on today.
    const bool downed = after <= 0.f;

    if (downed)
    {
        // Only on the TRANSITION into down. Shooting somebody who is already down must not
        // restart their bleedout - that would make a body impossible to lose and, worse,
        // would let an attacker hold a victim permanently un-revivable by hitting them
        // occasionally.
        if (pTargetHealth->LifeState != 1)
        {
            pTargetHealth->LifeState = 1;
            pTargetHealth->DownedAt = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            pTargetHealth->Stabilized = false;
            pTargetHealth->TreatedBy.clear();
            pTargetHealth->TreatmentEndsAt = 0;
        }
    }

    // The combat trace. One line per validated event, with everything needed to compare
    // three machines afterwards.
    //
    // A two-client test without this produces "the damage looked wrong", which is a
    // starting point for an argument rather than a diagnosis. With it, the server's view is
    // written down: who, whom, how much was claimed, how much was allowed, and what the
    // target is on now. Any disagreement with either client is then a specific number that
    // differs, and the side that is wrong is obvious.
    //
    // Always on, unlike the ImGui overlay. It is one line per hit - a burst of automatic
    // fire is thirty lines a second at worst - and the moment it would be useful is
    // precisely the moment nobody thought to enable it first.
    spdlog::info("[COMBAT] event {} | attacker {} ({}) | target {} | src {} | claimed {:.1f} | allowed {:.1f} | "
                 "health {:.1f} -> {:.1f} | {}",
                 aMessage.get_event_id(), attackerPuppet.id(), pAttackerComponent->Username, target.id(),
                 aMessage.get_source_type(), aMessage.get_reported_damage(), before - after, before, after,
                 downed ? "DOWNED" : "validated");

    server::NotifyDamageResult result;
    result.set_event_id(aMessage.get_event_id());
    result.set_attacker_id(attackerPuppet.id());
    result.set_target_id(target.id());
    result.set_source_type(aMessage.get_source_type());
    result.set_damage_type(aMessage.get_damage_type());
    result.set_hit_zone(aMessage.get_hit_zone());
    result.set_raw_damage(aMessage.get_reported_damage());
    result.set_final_damage(before - after);
    result.set_target_health_after(after);
    result.set_target_max_health(pTargetHealth->MaxHealth);
    result.set_critical(aMessage.get_critical());
    result.set_headshot(aMessage.get_headshot());
    result.set_killed(false);
    result.set_knocked_down(downed);
    result.set_hit_position(aMessage.get_hit_position());
    result.set_hit_direction(aMessage.get_hit_direction());

    // Everyone gets the event, not just the two involved - a bystander has to see the hit
    // reaction and hear the impact, and giving them only a health number would leave them
    // inventing a reason for it.
    GetWorld()->get_world().each([&result](flecs::entity, const PlayerComponent& aPlayerComponent)
                                 { GServer->Send(aPlayerComponent.Connection, result); });

    if (downed)
    {
        spdlog::info("{} downed entity {}", pAttackerComponent->Username, target.id());
        BroadcastCombatState(target);
    }
}

void Level::HandleVoiceFrameRequest(PacketEvent<client::VoiceFrameRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    // The speaker comes from the CONNECTION, exactly as the appearance path does. There is
    // no id field on this request, so "play this audio as me" cannot be spelled "play it as
    // somebody else" - impersonation over voice is not a bug anyone should have to notice.
    const auto speaker = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!speaker)
        return;

    const auto* pSpeaker = speaker.get<PlayerComponent>();
    if (!pSpeaker || !pSpeaker->Puppet || !pSpeaker->Puppet.is_alive())
        return;

    // A 20ms Opus frame at any sane bitrate is well under 200 bytes; 1KB is generous and
    // still bounds what one connection can make the server relay to everybody near them.
    // Empty frames are dropped rather than forwarded - silence is the absence of frames.
    constexpr size_t kMaxFrame = 1024;

    if (aMessage.get_data().empty() || aMessage.get_data().size() > kMaxFrame)
        return;

    /*
     * INBOUND FLOOD GUARD. Placed here on purpose: after the two cheap rejections above
     * (unknown connection, bad frame size) and before ANY of the work below.
     *
     * What it protects. Everything past this point is per-frame cost that scales with the
     * server's population: a movement lookup, a search of the live call list for a phone
     * partner, and then a walk of EVERY player with a distance check and a send for each
     * one in range. A rejected frame must cost none of that, or the guard becomes the
     * amplifier it exists to prevent.
     *
     * The arithmetic that sets the number. A legitimate client sends 20ms Opus frames, so
     * about 50 a second. At 100 a second with 31 others in radius the worst case is 3,100
     * relays a second from one speaker - and at the ~200 bytes a real Opus frame occupies
     * (not the 1KB ceiling, which exists to bound the pathological case) that is roughly
     * 620 KB/s of relay traffic. Uncapped, the same speaker at 1000 frames a second is
     * 31,000 relays and megabytes per second, from one connection.
     *
     * Double the legitimate rate is the right ceiling: no real speaker can reach it even
     * with jitter or a burst after a stall, and it bounds the attack at 2x normal rather
     * than unbounded. This does NOT change voice cadence - a normal speaker never sees it.
     *
     * Logged at most once per window, never answered. A reply per rejected frame would be
     * the same denial of service with the server volunteering to do the work, and a log
     * line per frame would be disk amplification wearing a different hat.
     */
    constexpr int64_t kVoiceWindowMs = 1000;
    constexpr uint32_t kVoiceBurst = 100;

    {
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();

        auto* pRate = speaker.get_mut<PlayerComponent>();

        if (nowMs - pRate->VoiceWindowStartMs >= kVoiceWindowMs)
        {
            pRate->VoiceWindowStartMs = nowMs;
            pRate->VoiceInWindow = 0;
            pRate->VoiceFloodWarned = false;
        }

        ++pRate->VoiceInWindow;

        if (pRate->VoiceInWindow > kVoiceBurst)
        {
            if (!pRate->VoiceFloodWarned)
            {
                pRate->VoiceFloodWarned = true;

                spdlog::warn("[voice] rate limited {} ({} frames in {}ms - a normal client sends ~50/s)",
                             pSpeaker->Username, pRate->VoiceInWindow, kVoiceWindowMs);
            }

            return;   // no movement lookup, no partner search, no relay walk
        }
    }

    const auto* pSpeakerMovement = pSpeaker->Puppet.get<MovementComponent>();
    if (!pSpeakerMovement)
        return;

    // What the range values MEAN, decided here rather than by the client.
    //
    // The client sends an intent - whisper, local, yell - and the server turns it into
    // metres. A client that invents a range of 9 gets the default, not the horizon.
    float radius;

    switch (aMessage.get_range())
    {
    case 0: radius = 6.f; break;   // whisper - the people immediately around you
    case 2: radius = 60.f; break;  // yell - across a junction
    default: radius = 25.f; break; // local - normal speech, and the fall-back
    }

    const float radiusSquared = radius * radius;
    const auto speakerPosition = pSpeakerMovement->Position;

    server::NotifyVoiceFrame message;
    message.set_id(pSpeaker->Puppet.id());
    message.set_data(aMessage.get_data());
    message.set_sequence(aMessage.get_sequence());

    /**
     * Whoever this character is on the phone to, if anyone.
     *
     * This is what makes a call a call rather than an announcement: the person on the
     * other end hears you from anywhere, and only they do. Resolved once per FRAME rather
     * than once per listener - the loop below runs for everybody online, fifty times a
     * second per speaker, and this is a search through the live call list.
     *
     * Empty for the overwhelmingly common case of nobody being on a call, which costs one
     * walk of an empty list.
     */
    std::string partnerCharacterId;

    if (const auto* pSpeakerCharacter = GServer->GetPlayerStore().FindCharacter(pSpeaker->DiscordId))
        partnerCharacterId = GServer->GetCalls().ConnectedPartner(pSpeakerCharacter->CharacterId);

    GetWorld()->get_world().each(
        [&message, &partnerCharacterId, speaker, speakerPosition,
         radiusSquared](flecs::entity player, const PlayerComponent& aPlayerComponent)
        {
            // Never echo somebody their own voice. Hearing yourself a ping later is the
            // single most disorienting thing a voice system can do.
            if (player == speaker)
                return;

            /**
             * On the phone: heard wherever they are, and BEFORE the distance test.
             *
             * Checked against the listener's ACTIVE character, so somebody who has swapped
             * to a different character does not keep receiving a call the character they
             * left was in.
             *
             * Deliberately not merged into the proximity test as "distance OR call" - the
             * early return also means a caller standing next to the person they rang is
             * sent one frame rather than two, which would otherwise be audible.
             */
            if (!partnerCharacterId.empty())
            {
                const auto* pListener =
                    GServer->GetPlayerStore().FindCharacter(aPlayerComponent.DiscordId);

                if (pListener && pListener->CharacterId == partnerCharacterId)
                {
                    GServer->Send(aPlayerComponent.Connection, message);
                    return;
                }
            }

            if (!aPlayerComponent.Puppet || !aPlayerComponent.Puppet.is_alive())
                return;

            const auto* pMovement = aPlayerComponent.Puppet.get<MovementComponent>();
            if (!pMovement)
                return;

            // Squared distance - no square root, and this runs per listener per frame at
            // 50 frames a second per speaker.
            const auto delta = pMovement->Position - speakerPosition;

            if (glm::dot(delta, delta) > radiusSquared)
                return;

            GServer->Send(aPlayerComponent.Connection, message);
        });
}

void Level::HandleUpdateAppearanceRequest(PacketEvent<client::UpdateAppearanceRequest>& aMessage) noexcept
{
    auto* pPlayerManager = GetWorld()->get_mut<PlayerManager>();

    const auto player = pPlayerManager->GetByConnectionId(aMessage.ConnectionId);
    if (!player)
        return;

    auto* pComponent = player.get_mut<PlayerComponent>();
    if (!pComponent || !pComponent->Puppet || !pComponent->Puppet.is_alive())
        return;

    // The puppet comes from the CONNECTION, never from the message.
    //
    // There is no id field on this request precisely so that "change my clothes" cannot be
    // spelled "change theirs". The authenticated connection decides whose appearance this
    // is, and a client that wants to dress somebody else has nowhere to say so.
    const auto puppet = pComponent->Puppet;

    auto* pAppearance = puppet.get_mut<AppearanceComponent>();
    if (!pAppearance)
        return;

    // Same bounds the spawn path uses, for the same reason - this is relayed to every other
    // client, so an unbounded blob is a way to make one wardrobe visit allocate arbitrary
    // memory everywhere.
    constexpr size_t kMaxCcstate = 256 * 1024;
    constexpr size_t kMaxEquipment = 64;

    if (aMessage.get_ccstate().size() > kMaxCcstate || aMessage.get_equipment().size() > kMaxEquipment)
    {
        spdlog::warn("Refused an appearance update from {} - {} bytes, {} item(s)",
                     pComponent->Username, aMessage.get_ccstate().size(),
                     aMessage.get_equipment().size());
        return;
    }

    bool changed = false;

    if (aMessage.get_equipment() != pAppearance->equipment)
    {
        pAppearance->equipment = aMessage.get_equipment();
        changed = true;
    }

    // Only when it is plausible AND actually sent.
    //
    // Absence means "clothing only", which is most updates - clearing the stored face
    // because a jacket changed would undo a ripperdoc visit every time somebody got
    // dressed. Too small means the customization state was read before it was populated,
    // which is the 23-byte case that has already reached storage once.
    constexpr size_t kMinCcstate = 1024;

    if (aMessage.get_ccstate().size() >= kMinCcstate && aMessage.get_ccstate() != pAppearance->ccstate)
    {
        pAppearance->ccstate = aMessage.get_ccstate();
        changed = true;
    }

    if (!changed)
        return;

    puppet.modified<AppearanceComponent>();

    spdlog::info("{} changed appearance - {} item(s), {} bytes", pComponent->Username,
                 pAppearance->equipment.size(), pAppearance->ccstate.size());

    BroadcastAppearance(puppet);
}

void Level::HandleEnterVehicleRequest(PacketEvent<client::EnterVehicleRequest>& aMessage) noexcept
{
    flecs::entity target(GetWorld()->get_world(), aMessage.get_id());

    // These rejections say everything they know - which id the client sent (generation
    // bits included), whether that entity is alive, and what the parent actually is -
    // the same shape the movement rejection took when every observed desync turned out
    // to funnel through a warn that named nothing.
    if (!target)
    {
        spdlog::warn("Attempt to enter vehicle from invalid entity id={:#x} from connection {:x}",
                     aMessage.get_id(), aMessage.ConnectionId);
        return;
    }

    const auto player = target.parent();
    if (!player)
    {
        spdlog::warn("Attempt to enter vehicle from an entity without an owner! enter id={:#x} alive={} target='{}' from connection {:x}",
                     aMessage.get_id(), target.is_alive(), target.name().c_str(), aMessage.ConnectionId);
        return;
    }

    auto* pPlayer = player.get<PlayerComponent>();
    if (!pPlayer)
    {
        spdlog::warn("The entity's owner is not a player! enter id={:#x} alive={} target='{}' parent id={:#x} parent='{}' from connection {:x}",
                     aMessage.get_id(), target.is_alive(), target.name().c_str(),
                     player.raw_id(), player.name().c_str(), aMessage.ConnectionId);
        return;
    }

    if (pPlayer->Connection != aMessage.ConnectionId)
    {
        spdlog::warn("The entity's owner is not the current player! enter id={:#x} owned by '{}' on connection {:x}, sent from connection {:x}",
                     aMessage.get_id(), pPlayer->Username, pPlayer->Connection, aMessage.ConnectionId);
        return;
    }

    flecs::entity vehicle;

    if (aMessage.has_remote_vehicle_id())
    {
        vehicle = flecs::entity(GetWorld()->get_world(), aMessage.get_remote_vehicle_id());
        if (!vehicle)
        {
            spdlog::warn("Attempt to enter invalid vehicle {:x} from connection {:x}", aMessage.get_remote_vehicle_id(), aMessage.ConnectionId);
            return;
        }

        spdlog::info("Player {:x} entered vehicle {:x}", aMessage.get_id(), vehicle.id());

        // Someone is boarding - any scheduled teardown is off.
        vehicle.remove<PendingReleaseComponent>();
    }
    else
    {
        // Position-spawning a car into a PASSENGER seat is never intent - it means the
        // client failed to resolve a car it can see (its network copy just unloaded, or
        // never loaded). Honoring it forks a split-brain duplicate: one player driving
        // the real entity, the other sitting in a private copy nobody else can see.
        // Refused the same way a taken seat is refused - told, then left alone.
        if (aMessage.get_sit_id() != kDriverSeat)
        {
            spdlog::warn("Player {:x} tried to spawn a vehicle into {} - refused as a desync fork (connection {:x})",
                         aMessage.get_id(), VehicleSeatName(aMessage.get_sit_id()), aMessage.ConnectionId);

            if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
                pChat->Tell(*pPlayer, "Couldn't sync that car - give it a moment, or take the driver's seat.");

            return;
        }

        glm::vec3 pos = {aMessage.get_position().get_x(), aMessage.get_position().get_y(), aMessage.get_position().get_z()};
        glm::vec3 rot = {0.f, 0.f, aMessage.get_rotation()};

        if (IsDebug())
        {
            pos += glm::vec3(5, 0, 0);
        }

        // AuthorityComponent from birth: the creator is the first simulator (they are the
        // parent, and their client's movement arrives with epoch 0, which matches). Every
        // later change of hands goes through TransferAuthority.
        vehicle = GetWorld()->entity().child_of(player).set<MovementComponent>({pos, rot, {}}).set<VehicleComponent>({aMessage.get_vehicle_id()}).set<AuthorityComponent>({});

        // Named "Vehicle ... spawned", not "Player ... spawned" - this line kept being
        // misread as a player spawn in log forensics.
        spdlog::info("Vehicle {:x} spawned by character {:x} (driver seat)", vehicle.id(), aMessage.get_id());
    }

    // One person per seat.
    //
    // Nothing checked this. Each client decides its own seat locally, and two people
    // getting into the same car from opposite sides can both report seat_front_left -
    // whereupon the server replicated two puppets into one seat and they rendered inside
    // each other. That is what "four people cannot fit in a four-door car" looks like from
    // the inside: the seats are there, they were just all being asked for at once.
    //
    // Refused rather than silently reassigned. Being told the seat is taken is something a
    // player can act on; being moved somewhere they did not choose is not.
    const auto requestedSeat = aMessage.get_sit_id();

    /**
     * IS IT A SEAT? This is what let a fifth person into a four-seat car.
     *
     * Occupancy was already enforced - one person per seat, refused rather than reassigned
     * - but nothing ever asked whether the id WAS a seat. Any 64-bit number a client
     * invented looked like an empty seat, because no attachment matched it, so it was
     * accepted and occupied. Four people already fitted; a fifth only had to name a
     * position nobody else had claimed.
     *
     * The check has to be identity, not a count. The server cannot see game data and does
     * not know how many seats a Mackinaw has, so counting would mean either refusing seats
     * that exist or inventing ones that do not. Which seats a car HAS is decided by the
     * game's own mount system when the client picks a door; which seats EXIST at all is
     * this list, and that is a fact about the game rather than about any one vehicle.
     */
    if (!IsKnownSeat(requestedSeat))
    {
        spdlog::warn("Player {:x} asked for {} in vehicle {:x} - not a seat, refused (connection {:x})",
                     aMessage.get_id(), VehicleSeatName(requestedSeat), vehicle.id(),
                     aMessage.ConnectionId);

        if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
            pChat->Tell(*pPlayer, "There is no room in that car.");

        return;
    }

    bool seatTaken = false;

    GetWorld()->each(
        [vehicle, requestedSeat, target, &seatTaken](flecs::entity aOccupant, const AttachmentComponent& aAttachment)
        {
            if (aOccupant == target)
                return;

            if (aAttachment.Parent == vehicle && aAttachment.SlotId == requestedSeat)
                seatTaken = true;
        });

    if (seatTaken)
    {
        spdlog::info("Player {:x} tried to take {}, already occupied, in vehicle {:x}",
                     aMessage.get_id(), VehicleSeatName(requestedSeat), vehicle.id());

        // Told, then left alone. The client is already sitting there locally, so saying
        // nothing would leave them looking at a seat the server disagrees about.
        if (auto* pChat = GetWorld()->get_mut<ChatSystem>())
            pChat->Tell(*pPlayer, fmt::format("Someone is already in {} - try another door.",
                                              VehicleSeatDescription(requestedSeat)));

        return;
    }

    target.set<AttachmentComponent>({vehicle, requestedSeat});
}

void Level::HandleExitVehicleRequest(PacketEvent<client::ExitVehicleRequest>& aMessage) noexcept
{
    flecs::entity target(GetWorld()->get_world(), aMessage.get_id());

    // Same informative shape as the enter and movement rejections: the id as sent,
    // liveness, and the actual parent, so a live desync names itself in one line.
    if (!target)
    {
        spdlog::warn("Attempt to exit vehicle from invalid entity id={:#x} from connection {:x}",
                     aMessage.get_id(), aMessage.ConnectionId);
        return;
    }

    const auto player = target.parent();
    if (!player)
    {
        spdlog::warn("Attempt to exit vehicle from an entity without an owner! exit id={:#x} alive={} target='{}' from connection {:x}",
                     aMessage.get_id(), target.is_alive(), target.name().c_str(), aMessage.ConnectionId);
        return;
    }

    auto* pPlayer = player.get<PlayerComponent>();
    if (!pPlayer)
    {
        spdlog::warn("The entity's owner is not a player! exit id={:#x} alive={} target='{}' parent id={:#x} parent='{}' from connection {:x}",
                     aMessage.get_id(), target.is_alive(), target.name().c_str(),
                     player.raw_id(), player.name().c_str(), aMessage.ConnectionId);
        return;
    }

    if (pPlayer->Connection != aMessage.ConnectionId)
    {
        spdlog::warn("The entity's owner is not the current player! exit id={:#x} owned by '{}' on connection {:x}, sent from connection {:x}",
                     aMessage.get_id(), pPlayer->Username, pPlayer->Connection, aMessage.ConnectionId);
        return;
    }

    // Which vehicle they were in, before we forget.
    flecs::entity vehicle;
    uint64_t currentSlot = 0;
    if (const auto* pAttachment = target.get<AttachmentComponent>())
    {
        vehicle = pAttachment->Parent;
        currentSlot = pAttachment->SlotId;
    }

    // The stale-exit guard. A seat swap is exit+enter a millisecond apart; when the
    // enter is applied first, the trailing exit no longer describes reality - honoring
    // it emptied a car whose driver believed he was driving it, and it was destroyed
    // under him. An exit that names a mount we do not currently have is dropped.
    // Requests without the fields (older clients) keep the old unconditional behaviour.
    if (aMessage.has_vehicle_id() && vehicle &&
        (aMessage.get_vehicle_id() != static_cast<uint64_t>(vehicle) ||
         (aMessage.has_sit_id() && aMessage.get_sit_id() != currentSlot)))
    {
        spdlog::info("Stale exit from player {:x}: names vehicle {:x} seat {:x}, but they are in vehicle {:x} seat {:x} - dropped",
                     aMessage.get_id(), aMessage.get_vehicle_id(), aMessage.get_sit_id(),
                     vehicle.id(), currentSlot);
        return;
    }

    // Start interpolation again
    target.remove<AttachmentComponent>();

    // If the leaver was the simulator, hand the car to somebody still inside - exactly
    // one simulator at all times is the invariant. The heir cannot drive from the
    // passenger seat, but their machine keeps the car coherent instead of leaving it
    // ownerless with people in it, which was the old behaviour.
    if (vehicle && vehicle.is_alive() && vehicle.parent() == player)
    {
        if (const auto next = NextOccupant(vehicle, player))
            PromoteToDriver(vehicle, next.parent());
    }

    ReleaseVehicleIfEmpty(vehicle);
}

// Destroys a network vehicle once nobody is sitting in it.
//
// Nothing used to. HandleEnterVehicleRequest creates a fresh entity for every car a
// player gets into, so every entry told every other client to spawn another one, and
// nothing ever told them to take it away. Get in and out of the same car three times and
// everyone else has three copies of it stacked in the road - which is both the "it
// duplicates it underneath the car" report and, with each copy carrying full physics, a
// large part of why frames collapse while driving. One test session left seven.
//
// Passengers matter: the driver leaving must not delete a car with someone still in the
// back, so this counts occupants rather than assuming.
void Level::ReleaseVehicleIfEmpty(flecs::entity aVehicle) noexcept
{
    if (!aVehicle || !aVehicle.is_alive())
        return;

    if (!aVehicle.has<VehicleComponent>())
        return;

    bool occupied = false;

    GetWorld()->each(
        [aVehicle, &occupied](flecs::entity, const AttachmentComponent& aAttachment)
        {
            if (aAttachment.Parent == aVehicle)
                occupied = true;
        });

    if (occupied)
    {
        aVehicle.remove<PendingReleaseComponent>();
        return;
    }

    // PARK IT. Do not destroy it.
    //
    // This used to schedule the vehicle for destruction two seconds after the last person
    // got out, which is why a car vanished the moment its driver stepped away from it. The
    // destruction was never the goal: it was the fix for a DIFFERENT bug, where entering a
    // car created a fresh network entity every single time and nothing ever removed the old
    // ones - seven copies stacked in the road in one session.
    //
    // That duplication is prevented at the other end now: a client entering a car that is
    // already networked names it with remote_vehicle_id and joins the existing entity
    // rather than making another. So the entity can safely outlive its occupants, which is
    // what a parked car in the street actually is.
    //
    // Parking is TransferAuthority with no player, which the handoff already supports:
    // nobody simulates it, nobody may move it, and it holds its last replicated position
    // until somebody takes it over. Crucially it is reversible - the two-second delay
    // existed to absorb a reordered exit/enter pair, and a parked car that is re-entered
    // simply gets an owner again. There is nothing left to race against.
    //
    // The vehicle is NOT unloaded on the clients, so their mapping from the car in front of
    // them to its network id survives, and getting back in reuses this same entity.
    //
    // Still missing, deliberately: a cleanup policy. Nothing removes an abandoned car yet,
    // so a long session will accumulate them. That is a server-side lifecycle rule to be
    // written, not a reason to keep deleting cars people are still standing next to.
    TransferAuthority(aVehicle, flecs::entity::null());

    aVehicle.remove<PendingReleaseComponent>();
}

server::NotifyCharacterLoad Level::Serialize(flecs::entity aEntity) noexcept
{
    server::NotifyCharacterLoad message;

    if (auto* pMovementComponent = aEntity.get<MovementComponent>())
    {
        common::Vector3 pos;
        pos.set_x(pMovementComponent->Position.x);
        pos.set_y(pMovementComponent->Position.y);
        pos.set_z(pMovementComponent->Position.z);

        message.set_position(pos);
        message.set_rotation(pMovementComponent->Rotation.z);
        const auto cell = ToCell(pMovementComponent->Position);
        message.set_world_revision(1);
        message.set_cell_x(cell.x);
        message.set_cell_y(cell.y);
        message.set_sequence(pMovementComponent->Sequence);

        if (const auto* pAuthority = aEntity.get<AuthorityComponent>())
            message.set_authority_epoch(pAuthority->Epoch);
    }

    if (auto* pCharacterComponent = aEntity.get<CharacterComponent>())
    {
        message.set_is_player(pCharacterComponent->IsPlayerPuppet);
    }

    if (auto* pAppearanceComponent = aEntity.get<AppearanceComponent>())
    {
        message.set_equipment(pAppearanceComponent->equipment);
        message.set_ccstate(pAppearanceComponent->ccstate);
    }

    // A server-declared NPC: the record says WHO to build (a specific person, not a
    // player mannequin), and the name is whatever the admin called them.
    if (auto* pNpcComponent = aEntity.get<NpcComponent>())
    {
        message.set_puppet_record(pNpcComponent->Record.c_str());
        message.set_username(pNpcComponent->Name.c_str());
    }

    // The name lives on the PLAYER, not the puppet - the puppet is a child entity with no
    // idea who owns it. Server-side and Discord-derived, so it cannot be spoofed by a
    // client claiming to be someone else.
    if (const auto owner = aEntity.parent())
    {
        if (const auto* pPlayerComponent = owner.get<PlayerComponent>())
        {
            // The CHARACTER's name, when they have one - this is what other players read
            // off the nameplate when they scan someone.
            //
            // Falling back to the Discord name only until a character exists. Somebody
            // being "noremacxxi" and their character being someone else is the whole
            // point of roleplay; showing the account name over a character's head breaks
            // it every time anybody looks at anybody.
            const auto* pCharacter = GServer->GetPlayerStore().FindCharacter(pPlayerComponent->DiscordId);

            if (pCharacter && !pCharacter->Name.empty())
                message.set_username(pCharacter->Name.c_str());
            else
                message.set_username(pPlayerComponent->Username.c_str());

            // Body gender is granted here, next to the name, for the same reason: the
            // server is the only side that stored the explicit answer. A player with no
            // character yet gets the old default (male) until they save one.
            message.set_is_male(pCharacter ? pCharacter->IsMale : true);
        }
    }

    message.set_id(aEntity);

    return message;
}

void Level::TransferCell(flecs::entity aEntity, GridCell* apOldCell, GridCell* apNewCell) noexcept
{
    if (apOldCell == apNewCell)
        return;

    const auto owner = aEntity.parent();
    const auto oldPosition = apOldCell->GetPosition();
    const auto newPosition = apNewCell->GetPosition();

    Set<GridCell*> cellsToLoad;
    Set<GridCell*> cellsToUnload;
    CollectCells(apNewCell, apOldCell, cellsToLoad, cellsToUnload);

    if (owner)
    {
        if (const auto* pPlayer = owner.get<PlayerComponent>())
        {
            for (const auto pCell : cellsToLoad)
            {
                pCell->ForEach(
                    [owner, connection = pPlayer->Connection](flecs::entity aVisible)
                    {
                        if (aVisible != owner)
                        {
                            GServer->Send(connection, Level::Serialize(aVisible));
                            SendHeldWeapon(connection, aVisible);
                        }
                    });
            }

            for (const auto pCell : cellsToUnload)
            {
                pCell->ForEach(
                    [owner, connection = pPlayer->Connection](flecs::entity aVisible)
                    {
                        if (aVisible != owner)
                        {
                            server::NotifyEntityUnload unload;
                            unload.set_id(aVisible);
                            GServer->Send(connection, unload);
                        }
                    });
            }
        }
    }

    GetWorld()->each(
        [aEntity, owner, oldPosition, newPosition](flecs::entity aPlayer,
                                                    const PlayerComponent& aPlayerComponent)
        {
            if (!IsDebug() && aPlayer == owner)
                return;

            const auto puppet = aPlayerComponent.Puppet;
            const auto* pCell = puppet ? puppet.get<CellComponent>() : nullptr;
            if (!pCell)
                return;

            const auto recipientPosition = pCell->pCell->GetPosition();
            const bool wasVisible = IsCellInRange(recipientPosition, oldPosition, sCellLoadRadius);
            const bool isVisible = IsCellInRange(recipientPosition, newPosition, sCellLoadRadius);

            if (!wasVisible && isVisible)
            {
                GServer->Send(aPlayerComponent.Connection, Level::Serialize(aEntity));
                SendHeldWeapon(aPlayerComponent.Connection, aEntity);
            }
            else if (wasVisible && !isVisible)
            {
                server::NotifyEntityUnload unload;
                unload.set_id(aEntity);
                GServer->Send(aPlayerComponent.Connection, unload);
            }
        });

    apOldCell->Remove(aEntity);
    aEntity.set<CellComponent>({apNewCell});
    apNewCell->Add(aEntity);

    if (apOldCell->Count() == 0)
        m_cells.erase(apOldCell->GetPosition());
}

gsl::not_null<GridCell*> Level::GetCell(const GridCell::TPosition aPosition) noexcept
{
    auto itor = m_cells.find(aPosition);
    if (itor == std::end(m_cells))
    {
        const auto insertRes = m_cells.emplace(aPosition, MakeUnique<GridCell>(aPosition));
        itor = insertRes.first;
    }

    return itor.value().get();
}

void Level::CollectCells(const GridCell* apNewCell, const GridCell* apOldCell, Set<GridCell*>& aToLoad, Set<GridCell*>& aToUnload) noexcept
{
    // Gather all cells we need loaded
    ForEachCellInRange(apNewCell, sCellLoadRadius, [&aToLoad](GridCell* apCell) { aToLoad.insert(apCell); });

    // Remove all cells already loaded from old cell
    ForEachCellInRange(
        apOldCell, sCellLoadRadius,
        [&aToLoad, &aToUnload](GridCell* apCell)
        {
            if (!aToLoad.contains(apCell))
            {
                aToUnload.insert(apCell);
            }
            else
                aToLoad.erase(apCell);
        });
}

