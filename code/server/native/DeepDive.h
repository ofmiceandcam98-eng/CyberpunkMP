#pragma once

/**
 * Deep Dive eligibility and chair occupancy - the server-authoritative layer.
 *
 * THE RULE THIS FILE EXISTS TO ENFORCE
 *
 * A character may use a Deep Dive chair only if a Deep Dive Port is INSTALLED as cyberware.
 * Owning the item is not installation. That distinction is the whole point, and it is not
 * enforced by a check that could be forgotten - it is enforced by the TYPE SIGNATURE. Every
 * function here reads a Cyberware::Loadout, which is the record of what is bolted into a
 * person. There is no parameter anywhere in this header through which an inventory, a stack
 * list or an item id a character merely possesses could be passed. A caller holding only an
 * inventory has nothing to hand us, so the mistake cannot be made by writing the call
 * wrongly; it can only be made by installing the port, which is the intended way.
 *
 * WHY A SEPARATE FILE
 *
 * Cyberware.h owns installation - which slot, what it costs in humanity, whether the
 * foundation is there. It deliberately knows nothing about what any particular piece of
 * chrome is FOR. Deep diving is the first feature that cares about the purpose of a specific
 * implant, and teaching Cyberware.h about chairs would make a general installation layer
 * depend on one feature's fixtures. So the dependency points this way and never back.
 *
 * WHAT THIS LAYER IS NOT
 *
 * It decides ENTITLEMENT and OCCUPANCY. It does not simulate cyberspace, render anything,
 * choose a route, or price a dive. It answers "may this character sit in this chair and
 * remain in it", at the three moments the answer can change, and it refuses with a reason
 * that can be shown to a player verbatim.
 *
 * ACCESS POINTS ARE NOT DEEP DIVES, and the distinction is encoded rather than assumed - see
 * AccessPointEligibility at the bottom. Jacking into a wall socket needs a deck and a nearby
 * point. It does NOT need a chair and it does NOT need a Deep Dive Port. That is written as
 * its own function, with its own refusals, precisely so nobody later "unifies" the two and
 * quietly makes every street netrunner buy a Port.
 */

#include <cstdint>
#include <string>
#include <vector>

#include "StatBlock.h"
#include "Cyberware.h"

namespace DeepDive
{

// ---------------------------------------------------------------------------------------
// Outcomes
// ---------------------------------------------------------------------------------------

/**
 * Every way entitlement can be refused. Describe() returns text written to be shown to a
 * player unchanged - "Deep Dive Port not installed" rather than "ERR_PORT_MISSING" - because
 * a refusal nobody can read becomes a support ticket, and a refusal that has to be
 * translated at the UI boundary becomes two strings that drift apart.
 */
enum class Result
{
    Success = 0,

    // Entitlement: the person
    PortNotInstalled,
    PortDisabled,
    NoOperatingSystem,
    IncompatibleOperatingSystem,
    NoRig,

    // Occupancy: the fixture
    UnknownChair,
    ChairOccupied,

    // Session integrity
    AlreadyDiving,
    NotSeated,
    StaleCommit,
    AlreadyCommitted,

    // Configuration
    NoPortInCatalogue,
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Success:                     return "Connected";
    case Result::PortNotInstalled:            return "Deep Dive Port not installed";
    case Result::PortDisabled:                return "Deep Dive Port offline";
    case Result::NoOperatingSystem:           return "No operating system installed";
    case Result::IncompatibleOperatingSystem: return "Incompatible OS";
    case Result::NoRig:                       return "No rig equipped";
    case Result::UnknownChair:                return "Unknown chair";
    case Result::ChairOccupied:               return "Chair occupied";
    case Result::AlreadyDiving:               return "Already connected elsewhere";
    case Result::NotSeated:                   return "Not seated";
    case Result::StaleCommit:                 return "Connection expired - sit down again";
    case Result::AlreadyCommitted:            return "Route already committed";
    case Result::NoPortInCatalogue:           return "Deep diving is not configured on this server";
    }

    // No default label above, so adding a Result without a string fails the build rather
    // than reaching here. This line exists only to satisfy the compiler's flow analysis.
    return "Unknown";
}

// ---------------------------------------------------------------------------------------
// Operator data
// ---------------------------------------------------------------------------------------

/**
 * Which implant IS a Deep Dive Port, and which operating systems it will carry.
 *
 * SHIPS EMPTY, like every other catalogue in this layer. Which cyberware id counts as a Port
 * is content, not a constant: a server that renames or re-ids its chrome must not need a
 * recompile, and a server that does not run deep diving at all should refuse with
 * NoPortInCatalogue rather than silently accept whatever implant happens to be installed.
 *
 * CompatibleOperatingSystems is a list on the PORT rather than a flag on the OS, because
 * compatibility is a relationship and storing it on one side only is what makes it drift.
 * An empty list means this Port carries nothing yet - which refuses, rather than permitting
 * everything. Defaulting an unconfigured relationship to "allowed" is how a gate becomes
 * decorative.
 */
struct PortDefinition
{
    uint32_t PortId{0};
    std::vector<uint32_t> CompatibleOperatingSystems;
};

struct Catalogue
{
    std::vector<PortDefinition> Ports;
};

inline const PortDefinition* FindPort(const Catalogue& acCatalogue, uint32_t aPortId)
{
    for (const auto& port : acCatalogue.Ports)
    {
        if (port.PortId == aPortId)
            return &port;
    }

    return nullptr;
}

/**
 * The Port this character actually has fitted, or nullptr.
 *
 * Reads the LOADOUT against the catalogue, in that order: a character is entitled because of
 * what is installed in them, and the catalogue only says which of those things is a Port.
 * Doing it the other way round - walking the catalogue and asking "do they have this?" -
 * gives the same answer today and stops doing so the moment a server lists two Port models,
 * because it would return the catalogue's first rather than the character's.
 */
inline const Cyberware::Installed* FittedPort(const Cyberware::Loadout& acLoadout,
                                              const Catalogue& acCatalogue)
{
    for (const auto& item : acLoadout.Items)
    {
        if (FindPort(acCatalogue, item.Id) != nullptr)
            return &item;
    }

    return nullptr;
}

// ---------------------------------------------------------------------------------------
// What a character brings to the chair
// ---------------------------------------------------------------------------------------

/**
 * The parts of a dive attempt that do NOT live in the cyberware loadout.
 *
 * OperatingSystemId is the OS the character currently runs; RigEquipped says whether they
 * have a usable rig active. Both are passed in rather than derived here because neither is
 * this layer's to own - the OS is cyberware whose selection belongs to the loadout screen,
 * and the rig is equipment. Taking them as arguments keeps this file a judge rather than a
 * second source of truth.
 */
struct Readiness
{
    uint32_t OperatingSystemId{0};
    bool RigEquipped{false};
    bool PortOnline{true};
};

// ---------------------------------------------------------------------------------------
// Occupancy
// ---------------------------------------------------------------------------------------

/**
 * One character, in one chair.
 *
 * Revision is monotonic per lease and is what makes a stale commit detectable. A client that
 * was told to sit down, lost its connection, and came back holding the old number cannot
 * commit a route against a lease that has since been released and reopened - the numbers
 * will not match, and the refusal is StaleCommit rather than a dive into somebody else's
 * session.
 *
 * There is deliberately no "resume" here. Reconnecting does not restore a lease; it starts a
 * new one, which re-runs eligibility from scratch. Resuming would mean trusting that nothing
 * about the character changed while they were gone, and the thing most likely to have
 * changed is exactly the thing this layer exists to check.
 */
struct Lease
{
    std::string ChairId;
    std::string CharacterId;
    uint32_t PortId{0};
    uint32_t OperatingSystemId{0};
    uint64_t OpenedAtMs{0};
    uint64_t Revision{0};
    bool RouteCommitted{false};
};

struct SeatRegistry
{
    std::vector<std::string> Chairs;   // the fixtures that exist in the world
    std::vector<Lease> Leases;         // at most one per chair, enforced on Enter
    uint64_t NextRevision{1};
};

inline bool ChairExists(const SeatRegistry& acRegistry, const std::string& acChairId)
{
    for (const auto& id : acRegistry.Chairs)
    {
        if (id == acChairId)
            return true;
    }

    return false;
}

inline const Lease* LeaseForChair(const SeatRegistry& acRegistry, const std::string& acChairId)
{
    for (const auto& lease : acRegistry.Leases)
    {
        if (lease.ChairId == acChairId)
            return &lease;
    }

    return nullptr;
}

inline const Lease* LeaseForCharacter(const SeatRegistry& acRegistry,
                                      const std::string& acCharacterId)
{
    for (const auto& lease : acRegistry.Leases)
    {
        if (lease.CharacterId == acCharacterId)
            return &lease;
    }

    return nullptr;
}

// ---------------------------------------------------------------------------------------
// The one judgement, asked at every stage
// ---------------------------------------------------------------------------------------

/**
 * Is this character entitled to be connected, right now?
 *
 * ONE function, called at seat entry, at route commit and on every active-session recheck.
 * That is the single most important decision in this file. Three separately written checks
 * would answer the same question three ways within a month, and the gap between them is
 * exactly where "installed when I sat down, removed before I committed" lives.
 *
 * Note what is NOT a parameter: an inventory. See the header comment.
 */
inline Result Entitled(const Stats::StatBlock& acBlock, const Cyberware::Loadout& acLoadout,
                       const Catalogue& acCatalogue, const Readiness& acReadiness)
{
    if (acCatalogue.Ports.empty())
        return Result::NoPortInCatalogue;

    // Deliberately unused for now, and kept in the signature on purpose: every other gate in
    // this layer takes the stat block, the eventual INT/Interface requirement belongs here,
    // and adding a parameter later would change every call site at once. Referenced so /W4
    // does not warn.
    (void)acBlock;

    const auto* pFitted = FittedPort(acLoadout, acCatalogue);

    if (pFitted == nullptr)
        return Result::PortNotInstalled;

    if (!acReadiness.PortOnline)
        return Result::PortDisabled;

    if (acReadiness.OperatingSystemId == 0)
        return Result::NoOperatingSystem;

    const auto* pDefinition = FindPort(acCatalogue, pFitted->Id);

    // Cannot be null - FittedPort only returns items the catalogue knows - but checked
    // rather than asserted, because a future caller could hand us a loadout and a different
    // catalogue than the one it was matched against.
    if (pDefinition == nullptr)
        return Result::PortNotInstalled;

    bool compatible = false;

    for (const auto id : pDefinition->CompatibleOperatingSystems)
    {
        if (id == acReadiness.OperatingSystemId)
        {
            compatible = true;
            break;
        }
    }

    if (!compatible)
        return Result::IncompatibleOperatingSystem;

    if (!acReadiness.RigEquipped)
        return Result::NoRig;

    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Transitions
// ---------------------------------------------------------------------------------------

/**
 * Take the chair.
 *
 * All-or-nothing: on any refusal the registry is untouched, so a failed entry cannot leave a
 * half-open lease that blocks the chair for everybody else. The reserve-before-mutate shape
 * is the same one Cyberware::Install uses and for the same reason - a throwing allocation
 * must not be able to leave the registry holding a lease nobody is sitting in.
 */
inline Result Enter(const Stats::StatBlock& acBlock, const Cyberware::Loadout& acLoadout,
                    const Catalogue& acCatalogue, const Readiness& acReadiness,
                    SeatRegistry& aRegistry, const std::string& acChairId,
                    const std::string& acCharacterId, uint64_t aNowMs, Lease* apOut = nullptr)
{
    if (!ChairExists(aRegistry, acChairId))
        return Result::UnknownChair;

    // Occupancy before entitlement, so a player who cannot dive at all is still told the
    // chair is taken rather than being handed a reason to go and buy a Port for a seat
    // somebody else is in.
    if (LeaseForChair(aRegistry, acChairId) != nullptr)
        return Result::ChairOccupied;

    // One body, one chair. Without this a character could hold leases on every chair in the
    // city, which is the concurrent-lease case - and the duplicate-instance case, since each
    // lease would later unwind and restore a body state.
    if (LeaseForCharacter(aRegistry, acCharacterId) != nullptr)
        return Result::AlreadyDiving;

    if (const auto verdict = Entitled(acBlock, acLoadout, acCatalogue, acReadiness);
        verdict != Result::Success)
        return verdict;

    const auto* pFitted = FittedPort(acLoadout, acCatalogue);

    if (pFitted == nullptr)
        return Result::PortNotInstalled;

    Lease lease;
    lease.ChairId = acChairId;
    lease.CharacterId = acCharacterId;
    lease.PortId = pFitted->Id;
    lease.OperatingSystemId = acReadiness.OperatingSystemId;
    lease.OpenedAtMs = aNowMs;
    lease.Revision = aRegistry.NextRevision;
    lease.RouteCommitted = false;

    aRegistry.Leases.reserve(aRegistry.Leases.size() + 1);
    aRegistry.Leases.push_back(lease);
    ++aRegistry.NextRevision;

    if (apOut != nullptr)
        *apOut = lease;

    return Result::Success;
}

/**
 * Commit a route and spend whatever the dive costs.
 *
 * Entitlement is re-asked here even though Enter just asked it, because the whole attack is
 * the gap between the two: sit down with a Port fitted, have it pulled, then commit. The
 * revision check closes the other half - a commit carrying a number that is not the live
 * lease's is refused rather than applied to whatever lease now holds the chair.
 */
inline Result CommitRoute(const Stats::StatBlock& acBlock, const Cyberware::Loadout& acLoadout,
                          const Catalogue& acCatalogue, const Readiness& acReadiness,
                          SeatRegistry& aRegistry, const std::string& acCharacterId,
                          uint64_t aRevision)
{
    Lease* pLease = nullptr;

    for (auto& lease : aRegistry.Leases)
    {
        if (lease.CharacterId == acCharacterId)
        {
            pLease = &lease;
            break;
        }
    }

    if (pLease == nullptr)
        return Result::NotSeated;

    if (pLease->Revision != aRevision)
        return Result::StaleCommit;

    if (pLease->RouteCommitted)
        return Result::AlreadyCommitted;

    if (const auto verdict = Entitled(acBlock, acLoadout, acCatalogue, acReadiness);
        verdict != Result::Success)
        return verdict;

    // The loadout may have been swapped for a DIFFERENT but still-valid Port or OS since the
    // lease opened. That passes Entitled and is still wrong: the lease records what was
    // fitted when the dive was authorised, and a mid-session swap is the loadout-swap case
    // the brief asks for. Compared against the lease, not merely re-validated.
    const auto* pFitted = FittedPort(acLoadout, acCatalogue);

    if (pFitted == nullptr || pFitted->Id != pLease->PortId)
        return Result::PortNotInstalled;

    if (acReadiness.OperatingSystemId != pLease->OperatingSystemId)
        return Result::IncompatibleOperatingSystem;

    pLease->RouteCommitted = true;

    return Result::Success;
}

/**
 * The active-session recheck.
 *
 * Called on a tick while somebody is under. Returns Success while they may remain connected,
 * and otherwise the reason they may not - which the caller turns into an unwind: drop the
 * virtual state, hand the camera and controls back, and leave the body where the chair is.
 * This function does NOT unwind; it only judges, so that the decision and the teardown can
 * be tested apart.
 */
inline Result RecheckSession(const Stats::StatBlock& acBlock,
                             const Cyberware::Loadout& acLoadout, const Catalogue& acCatalogue,
                             const Readiness& acReadiness, const SeatRegistry& acRegistry,
                             const std::string& acCharacterId, uint64_t aRevision)
{
    const auto* pLease = LeaseForCharacter(acRegistry, acCharacterId);

    if (pLease == nullptr)
        return Result::NotSeated;

    if (pLease->Revision != aRevision)
        return Result::StaleCommit;

    if (const auto verdict = Entitled(acBlock, acLoadout, acCatalogue, acReadiness);
        verdict != Result::Success)
        return verdict;

    const auto* pFitted = FittedPort(acLoadout, acCatalogue);

    if (pFitted == nullptr || pFitted->Id != pLease->PortId)
        return Result::PortNotInstalled;

    if (acReadiness.OperatingSystemId != pLease->OperatingSystemId)
        return Result::IncompatibleOperatingSystem;

    return Result::Success;
}

/**
 * Give the chair back.
 *
 * Idempotent on purpose: a disconnect, a timeout sweep and a deliberate jack-out can all
 * arrive for the same lease, and the second and third must not be errors. Returns whether a
 * lease was actually removed, so a caller that cares can tell "released" from "was not
 * there" without that distinction being a failure.
 */
inline bool Release(SeatRegistry& aRegistry, const std::string& acCharacterId)
{
    for (size_t i = 0; i < aRegistry.Leases.size(); ++i)
    {
        if (aRegistry.Leases[i].CharacterId == acCharacterId)
        {
            aRegistry.Leases.erase(aRegistry.Leases.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }

    return false;
}

// ---------------------------------------------------------------------------------------
// Access points are a different thing, and this is where that is written down
// ---------------------------------------------------------------------------------------

/**
 * Jacking into a wall socket. NOT a deep dive.
 *
 * Takes no chair, no Port and no Readiness. It needs a deck and a point within reach, and
 * that is the whole gate. This exists as its own function with its own refusals so that the
 * two paths cannot be "unified" later without somebody deliberately deleting this comment -
 * because unifying them would silently require a Deep Dive Port for every street netrunner,
 * which is precisely backwards.
 */
enum class AccessResult
{
    Success = 0,
    NoDeck,
    NoPointInRange,
};

inline const char* Describe(AccessResult aResult)
{
    switch (aResult)
    {
    case AccessResult::Success:       return "Connected";
    case AccessResult::NoDeck:        return "No cyberdeck equipped";
    case AccessResult::NoPointInRange: return "No access point in range";
    }

    return "Unknown";
}

inline AccessResult AccessPointEligibility(bool aDeckEquipped, bool aPointInRange)
{
    if (!aDeckEquipped)
        return AccessResult::NoDeck;

    if (!aPointInRange)
        return AccessResult::NoPointInRange;

    return AccessResult::Success;
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

/**
 * INSIDE the namespace - the same argument-dependent-lookup trap StatBlock.h and Cyberware.h
 * both document. Invoked outside, to_json and from_json compile, exist, and are found by
 * nothing.
 *
 * The catalogue is serialised because it is operator data read from a file. The registry is
 * NOT: leases are live state belonging to one running process, and a lease restored from
 * disk would claim a chair for somebody who is not connected to anything. On restart every
 * chair is empty, which is the only honest reading.
 */
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PortDefinition, PortId,
                                                CompatibleOperatingSystems)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Catalogue, Ports)

} // namespace DeepDive
