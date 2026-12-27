#include "MultiMovementController.h"

#include "AnimationData.h"
#include "Game/Utils.h"

#include <RED4ext/Scripting/Natives/moveComponent.hpp>
#include <RED4ext/Scripting/Natives/Generated/anim/AnimFeature_NPCExploration.hpp>

#include "States/Spawning.h"

Core::RawFunc<316482401, void (*)(Red::AnimationControllerComponent* AnimationController, Red::CName Name, Red::Handle<Red::anim::AnimFeature> Feature)> ApplyFeature;

RED4ext::Memory::PoolAI_Movement* MultiMovementController::GetMemoryPool()
{
    return RED4ext::Memory::PoolAI_Movement::Get();
}

MultiMovementController::~MultiMovementController() = default;

void MultiMovementController::PreTick(float delta)
{
}

void MultiMovementController::Tick(float delta)
{
    if (!m_pState)
        return;

    if (!std::exchange(m_tickLogged, true))
        spdlog::info("[MultiMovement] first Tick for puppet {:x} (delta {:.4f})", m_ownerHash, delta);

    States::Base::Update update;
    update.Delta = delta;
    update.Speed = States::Base::BandSpeed(m_speed, m_locomotion);

    while (auto transition = m_pState->Process(update))
    {
        m_pState = std::move(transition->State);  // NOLINT(bugprone-unchecked-optional-access)
    }
}

void MultiMovementController::GetDeltaTransform(Red::Vector4& positionDelta, Red::Quaternion& rotationDelta)
{
    // Runs every animation frame on the ANIMATION thread, and mounting a puppet into a
    // vehicle REPARENTS its entity - the placement chain below can go away mid-seat.
    // These were unchecked dereferences until a driver's game died ~25s after a remote
    // puppet mounted into their moving car; a zero delta is always a safe answer.
    // m_pState FIRST, and it is not redundant. Attach is the only thing that builds the
    // state machine, and Attach can bail early (missing placement chain) AFTER the engine
    // has already installed this controller - the engine then keeps calling every slot on
    // it. Tick, SendAnimationParameters and GetAnimationParameters all test m_pState and
    // return; this one tested only m_pComponent, which before the header's initialiser was
    // indeterminate on exactly that path. A null m_pState means "Attach never completed",
    // which is the honest precondition for all of the below.
    if (!m_pState || !m_pComponent || !m_pComponent->owner || !m_pComponent->owner->placedComponent)
    {
        if (!m_nullPlacementLogged)
        {
            m_nullPlacementLogged = true;
            spdlog::warn("[MultiMovement] GetDeltaTransform with missing placement chain - entity reparented under us (mounted?)");
        }

        positionDelta = {0.f, 0.f, 0.f, 0.f};
        rotationDelta = {0.f, 0.f, 0.f, 1.f};
        return;
    }

    const auto& rawPosition = m_pComponent->owner->placedComponent->localTransform.Position;
    const auto& rawRotation = m_pComponent->owner->placedComponent->localTransform.Orientation;
    const glm::vec3 pos = Game::ToGlm(rawPosition);
    const auto rot = Game::ToGlm(rawRotation);

    if (!std::exchange(m_deltaLogged, true))
        spdlog::info("[MultiMovement] first GetDeltaTransform for puppet {:x}: body ({:.1f}, {:.1f}, {:.1f}) -> target ({:.1f}, {:.1f}, {:.1f})",
                     m_ownerHash, pos.x, pos.y, pos.z, m_position.X, m_position.Y, m_position.Z);

    auto angles = eulerAngles(rot);
    angles.z = m_angle - angles.z;

    const Red::Vector4 position{pos.x, pos.y, pos.z, 0.f};

    positionDelta = {m_position.X - position.X, m_position.Y - position.Y, m_position.Z - position.Z, 0.f};
    rotationDelta = Game::ToRed(glm::quat(angles));

    // Interpolation stops feeding SetTransform while a puppet is seated (AttachedComponent
    // gates it), so m_position freezes at the mount spot. If the engine still asks this
    // controller for deltas while the car drives away, the answer grows without bound -
    // exactly the kind of impulse that hurls entities. Log the first sighting; the
    // timestamp against the mount line names the guilty tick.
    const float dx = positionDelta.X, dy = positionDelta.Y, dz = positionDelta.Z;
    if (dx * dx + dy * dy + dz * dz > 100.f * 100.f && !m_runawayLogged)
    {
        m_runawayLogged = true;
        spdlog::warn("[MultiMovement] delta runaway ({:.0f}m) - frozen target queried while the entity moves (seated in a driving car?)",
                     std::sqrt(dx * dx + dy * dy + dz * dz));
    }
}

void MultiMovementController::sub_28(bool& unk)
{
    unk = false;
}

void MultiMovementController::sub_30(Red::Vector4& positionDelta, Red::Quaternion& rotationDelta)
{
    
}

void MultiMovementController::sub_38(Red::Vector4& position, Red::Quaternion& rotation, bool& unk1, bool& unk2)
{
    
}

void MultiMovementController::SendAnimationParameters(float delta, Red::Vector4& position, Red::Quaternion& orientation)
{
    if (!m_pState)
        return;

    AnimationData data;
    data.controller = GetName();

    GetAnimationParameters(data);

    if (!m_sendLogged)
        spdlog::info("[MultiMovement] first SendAnimationParameters for puppet {:x}: style {} action {} speed {:.2f} - calling the engine",
                     m_ownerHash, static_cast<int32_t>(data.style), static_cast<int32_t>(data.action), data.speed);

    m_animationDriver.SendParameters(data);

    if (!std::exchange(m_sendLogged, true))
        spdlog::info("[MultiMovement] first SendAnimationParameters for puppet {:x} returned", m_ownerHash);
}

void MultiMovementController::sub_48(RED4ext::Vector4& somePosition1, RED4ext::Quaternion& someRotation1, RED4ext::Vector4& somePosition2, RED4ext::Quaternion& someRotation2)
{
    
}

void MultiMovementController::sub_50(RED4ext::Vector4& somePosition1, RED4ext::Quaternion& someRotation1, float unk, RED4ext::Vector4& somePosition2, RED4ext::Quaternion& someRotation2)
{
    
}

Red::CName MultiMovementController::GetName() const
{
    return NAME;
}

bool MultiMovementController::sub_60()
{
    return true;
}

void MultiMovementController::sub_68()
{
    
}

void MultiMovementController::sub_70()
{
    
}

void MultiMovementController::Mount(RED4ext::move::Component& movable, Red::Handle<Red::ent::Entity> owner)
{
    
}

void MultiMovementController::Attach(Red::move::Component& movable)
{
    if (!movable.owner || !movable.owner->placedComponent)
    {
        spdlog::warn("[MultiMovement] Attach skipped with missing placement chain");
        return;
    }

    m_pComponent = &movable;
    m_ownerHash = movable.owner->id.hash;

    const auto& pos = movable.owner->placedComponent->localTransform.Position;
    const auto& rot = movable.owner->placedComponent->localTransform.Orientation;

    const auto quat = Game::ToGlm(rot);
    SetTransform(Red::Vector4{pos.x, pos.y, pos.z, 0.f}, eulerAngles(quat).z, 0.f);

    spdlog::info("[MultiMovement] Attach for puppet {:x} - binding the engine AnimationDriver", m_ownerHash);
    m_animationDriver.Attach(movable.owner);

    m_pState = MakeUnique<States::Spawning>(m_host);
    m_pState->Enter();
    spdlog::info("[MultiMovement] Attach for puppet {:x} done - state machine running", m_ownerHash);
}

void MultiMovementController::Detach(Red::move::Component& movable)
{
    m_animationDriver.Detach();

    m_pState.reset();

    m_pComponent = nullptr;
}

void MultiMovementController::GetAnimationParameters(AnimationData& animationData)
{
    if (!m_pState)
        return;

    m_pState->GetAnimationData(animationData);
}

void MultiMovementController::SetTransform(const Red::Vector4& aPosition, float aAngle, float speed, uint32_t aLocomotion)
{
    m_position = aPosition;
    m_angle = aAngle;
    m_speed = speed;
    m_locomotion = aLocomotion;
}

float MultiMovementController::GetAnimLength(Red::CName aName) const
{
    return m_animationDriver.GetAnimLength(aName);
}

float MultiMovementController::Host::GetAnimLength(Red::CName aName) const
{
    return Parent->GetAnimLength(aName);
}

float MultiMovementController::Host::GetCurrentSpeed() const
{
    return Parent->m_speed;
}

void MultiMovementController::Reset()
{
    // Unguarded until now, and it WRITES four fields through the pointer - a
    // Clear(), two stores and a flag. On a controller that never attached (or that
    // Detach already nulled) that was an arbitrary write, not a loud null read.
    // Currently nothing calls this; it is guarded anyway rather than deleted,
    // because the next caller will not read this file first.
    if (!m_pComponent)
        return;

    m_pComponent->representation.stack.Clear();
    m_pComponent->representation.activeIndex = -1;
    m_pComponent->representation.activeEntry = nullptr;
    m_pComponent->representation.active = false;
}
