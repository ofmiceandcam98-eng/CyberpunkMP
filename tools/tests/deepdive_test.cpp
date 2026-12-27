// Deep Dive eligibility and chair occupancy.
//
// The headline rule, and the first thing asserted: a Deep Dive Port that a character OWNS but
// has not had INSTALLED does not admit them to a chair. That is tested here the only way it
// can be - by showing that an empty loadout refuses even when the catalogue knows the Port and
// everything else about the attempt is perfect. There is no inventory parameter to pass a
// "merely owned" item through, which is the structural half of the same guarantee.
//
// The rest covers the ways entitlement changes AFTER it was first granted, because that gap is
// where the exploits live: sit down with a Port, have it pulled, then commit the route.

#include <cstdio>
#include <cstring>
#include <string>

#include "StatBlock.h"
#include "Cyberware.h"
#include "DeepDive.h"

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
constexpr uint32_t kPort = 9001;
constexpr uint32_t kOtherPort = 9002;
constexpr uint32_t kGoodOs = 4100;
constexpr uint32_t kBadOs = 4200;

Stats::StatBlock MakeBlock()
{
    Stats::StatBlock block;

    for (size_t i = 0; i < Stats::kAttributeCount; ++i)
        block.Attributes[i] = 5;

    return block;
}

DeepDive::Catalogue MakeCatalogue()
{
    DeepDive::Catalogue catalogue;

    DeepDive::PortDefinition port;
    port.PortId = kPort;
    port.CompatibleOperatingSystems.push_back(kGoodOs);
    catalogue.Ports.push_back(port);

    return catalogue;
}

Cyberware::Loadout WithPort(uint32_t aPortId)
{
    Cyberware::Loadout loadout;
    Cyberware::Installed fitted;
    fitted.Id = aPortId;
    fitted.Where = Cyberware::Slot::Neuralware;
    fitted.HumanityPaid = 0;
    loadout.Items.push_back(fitted);

    return loadout;
}

DeepDive::Readiness Ready()
{
    DeepDive::Readiness readiness;
    readiness.OperatingSystemId = kGoodOs;
    readiness.RigEquipped = true;
    readiness.PortOnline = true;

    return readiness;
}

DeepDive::SeatRegistry OneChair()
{
    DeepDive::SeatRegistry registry;
    registry.Chairs.push_back("chair-afterlife-1");

    return registry;
}
}

int main()
{
    const auto block = MakeBlock();
    const auto catalogue = MakeCatalogue();

    std::printf("\n-- 1. owning is not installing ------------------------------------\n\n");

    {
        // The catalogue knows this Port. The OS is compatible. The rig is on. The ONLY thing
        // missing is that it was never installed - nothing is in the loadout.
        const Cyberware::Loadout empty;

        Expect(DeepDive::Entitled(block, empty, catalogue, Ready()) ==
                   DeepDive::Result::PortNotInstalled,
               "a Port that is owned but not installed refuses - the loadout is what counts");

        Expect(std::strcmp(DeepDive::Describe(DeepDive::Result::PortNotInstalled),
                           "Deep Dive Port not installed") == 0,
               "and it refuses with the exact words a player should be shown");

        // The same character, once it is actually fitted.
        Expect(DeepDive::Entitled(block, WithPort(kPort), catalogue, Ready()) ==
                   DeepDive::Result::Success,
               "installing the very same Port admits them - nothing else changed");
    }

    std::printf("\n-- 2. the rest of the entitlement gate ----------------------------\n\n");

    {
        const DeepDive::Catalogue none;

        Expect(DeepDive::Entitled(block, WithPort(kPort), none, Ready()) ==
                   DeepDive::Result::NoPortInCatalogue,
               "a server with no Port configured refuses rather than accepting any implant");

        // An implant that is not a Port, on a server that has one configured.
        Expect(DeepDive::Entitled(block, WithPort(kOtherPort), catalogue, Ready()) ==
                   DeepDive::Result::PortNotInstalled,
               "some other piece of chrome is not a Port just because something is installed");

        auto noOs = Ready();
        noOs.OperatingSystemId = 0;
        Expect(DeepDive::Entitled(block, WithPort(kPort), catalogue, noOs) ==
                   DeepDive::Result::NoOperatingSystem,
               "no OS refuses");

        auto wrongOs = Ready();
        wrongOs.OperatingSystemId = kBadOs;
        Expect(DeepDive::Entitled(block, WithPort(kPort), catalogue, wrongOs) ==
                   DeepDive::Result::IncompatibleOperatingSystem,
               "an OS the Port does not carry refuses");

        Expect(std::strcmp(DeepDive::Describe(DeepDive::Result::IncompatibleOperatingSystem),
                           "Incompatible OS") == 0,
               "with the exact words again");

        // The empty-compatibility case, which is the one most likely to be got wrong: an
        // unconfigured relationship must REFUSE, not permit everything.
        DeepDive::Catalogue silent;
        DeepDive::PortDefinition bare;
        bare.PortId = kPort;
        silent.Ports.push_back(bare);

        Expect(DeepDive::Entitled(block, WithPort(kPort), silent, Ready()) ==
                   DeepDive::Result::IncompatibleOperatingSystem,
               "a Port with no declared compatible OS carries NOTHING - it does not allow all");

        auto noRig = Ready();
        noRig.RigEquipped = false;
        Expect(DeepDive::Entitled(block, WithPort(kPort), catalogue, noRig) ==
                   DeepDive::Result::NoRig,
               "no rig refuses");

        auto offline = Ready();
        offline.PortOnline = false;
        Expect(DeepDive::Entitled(block, WithPort(kPort), catalogue, offline) ==
                   DeepDive::Result::PortDisabled,
               "an installed but disabled Port refuses");
    }

    std::printf("\n-- 3. the chair -------------------------------------------------\n\n");

    {
        auto registry = OneChair();

        Expect(DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                               "chair-nowhere", "CHAR-A", 1000) ==
                   DeepDive::Result::UnknownChair,
               "a chair that is not a fixture in the world refuses");

        Expect(registry.Leases.empty(), "and the refusal left no lease behind");

        DeepDive::Lease lease;
        Expect(DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                               "chair-afterlife-1", "CHAR-A", 1000, &lease) ==
                   DeepDive::Result::Success,
               "an entitled character takes the chair");

        Expect(registry.Leases.size() == 1 && lease.Revision != 0,
               "exactly one lease exists and it carries a revision");

        Expect(DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                               "chair-afterlife-1", "CHAR-B", 1100) ==
                   DeepDive::Result::ChairOccupied,
               "a second character cannot take the same chair");

        Expect(registry.Leases.size() == 1, "and the refused entry added nothing");

        registry.Chairs.push_back("chair-afterlife-2");

        Expect(DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                               "chair-afterlife-2", "CHAR-A", 1200) ==
                   DeepDive::Result::AlreadyDiving,
               "one body, one chair - no concurrent leases for the same character");

        // An unentitled character is still told the chair is taken, rather than being handed
        // a shopping list for a seat somebody else is in.
        const Cyberware::Loadout empty;
        Expect(DeepDive::Enter(block, empty, catalogue, Ready(), registry,
                               "chair-afterlife-1", "CHAR-C", 1300) ==
                   DeepDive::Result::ChairOccupied,
               "occupancy is answered before entitlement");
    }

    std::printf("\n-- 4. the gap between sitting down and committing -----------------\n\n");

    {
        auto registry = OneChair();
        DeepDive::Lease lease;

        DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                        "chair-afterlife-1", "CHAR-A", 1000, &lease);

        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry,
                                     "CHAR-A", lease.Revision + 99) ==
                   DeepDive::Result::StaleCommit,
               "a commit carrying the wrong revision is refused");

        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry,
                                     "CHAR-B", lease.Revision) == DeepDive::Result::NotSeated,
               "a commit from somebody who is not seated is refused");

        // THE ATTACK: fitted at seat entry, pulled before the route is committed.
        const Cyberware::Loadout pulled;
        Expect(DeepDive::CommitRoute(block, pulled, catalogue, Ready(), registry, "CHAR-A",
                                     lease.Revision) == DeepDive::Result::PortNotInstalled,
               "a Port removed between sitting down and committing refuses the commit");

        // A DIFFERENT but still-valid Port, swapped in after authorisation. Passes a bare
        // entitlement check and must still be refused, because the lease authorised the one
        // that was fitted at the time.
        DeepDive::Catalogue two = catalogue;
        DeepDive::PortDefinition second;
        second.PortId = kOtherPort;
        second.CompatibleOperatingSystems.push_back(kGoodOs);
        two.Ports.push_back(second);

        Expect(DeepDive::Entitled(block, WithPort(kOtherPort), two, Ready()) ==
                   DeepDive::Result::Success,
               "the swapped-in Port is itself perfectly valid");

        Expect(DeepDive::CommitRoute(block, WithPort(kOtherPort), two, Ready(), registry,
                                     "CHAR-A", lease.Revision) ==
                   DeepDive::Result::PortNotInstalled,
               "but it is not the Port the lease authorised, so the commit is still refused");

        auto swappedOs = Ready();
        swappedOs.OperatingSystemId = kBadOs;
        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, swappedOs, registry,
                                     "CHAR-A", lease.Revision) ==
                   DeepDive::Result::IncompatibleOperatingSystem,
               "an OS swapped after authorisation refuses the commit");

        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry,
                                     "CHAR-A", lease.Revision) == DeepDive::Result::Success,
               "the honest commit succeeds");

        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry,
                                     "CHAR-A", lease.Revision) ==
                   DeepDive::Result::AlreadyCommitted,
               "and committing twice is refused - one lease, one route");
    }

    std::printf("\n-- 5. losing the prerequisites mid-dive ---------------------------\n\n");

    {
        auto registry = OneChair();
        DeepDive::Lease lease;

        DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                        "chair-afterlife-1", "CHAR-A", 1000, &lease);
        DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry, "CHAR-A",
                              lease.Revision);

        Expect(DeepDive::RecheckSession(block, WithPort(kPort), catalogue, Ready(), registry,
                                        "CHAR-A", lease.Revision) == DeepDive::Result::Success,
               "an intact session keeps running");

        const Cyberware::Loadout ripped;
        Expect(DeepDive::RecheckSession(block, ripped, catalogue, Ready(), registry, "CHAR-A",
                                        lease.Revision) == DeepDive::Result::PortNotInstalled,
               "a Port pulled DURING the dive is caught by the recheck, so the caller unwinds");

        auto offline = Ready();
        offline.PortOnline = false;
        Expect(DeepDive::RecheckSession(block, WithPort(kPort), catalogue, offline, registry,
                                        "CHAR-A", lease.Revision) ==
                   DeepDive::Result::PortDisabled,
               "a Port disabled during the dive is caught too");
    }

    std::printf("\n-- 6. disconnect does not resume ----------------------------------\n\n");

    {
        auto registry = OneChair();
        DeepDive::Lease first;

        DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                        "chair-afterlife-1", "CHAR-A", 1000, &first);

        Expect(DeepDive::Release(registry, "CHAR-A"), "releasing an open lease reports true");
        Expect(registry.Leases.empty(), "and the chair is free again");

        Expect(!DeepDive::Release(registry, "CHAR-A"),
               "releasing again is not an error - disconnect, timeout and jack-out can race");

        DeepDive::Lease second;
        Expect(DeepDive::Enter(block, WithPort(kPort), catalogue, Ready(), registry,
                               "chair-afterlife-1", "CHAR-A", 2000, &second) ==
                   DeepDive::Result::Success,
               "the same character may sit down again");

        Expect(second.Revision != first.Revision,
               "but it is a NEW lease with a new revision, not a resumed one");

        Expect(DeepDive::CommitRoute(block, WithPort(kPort), catalogue, Ready(), registry,
                                     "CHAR-A", first.Revision) ==
                   DeepDive::Result::StaleCommit,
               "so a commit held over from before the disconnect cannot be replayed");

        Expect(!second.RouteCommitted,
               "and the new lease starts uncommitted - a reconnect re-earns the route");
    }

    std::printf("\n-- 7. access points need no chair and no Port --------------------\n\n");

    {
        Expect(DeepDive::AccessPointEligibility(true, true) == DeepDive::AccessResult::Success,
               "a deck and a point in range is the whole gate");

        Expect(DeepDive::AccessPointEligibility(false, true) == DeepDive::AccessResult::NoDeck,
               "no deck refuses");

        Expect(DeepDive::AccessPointEligibility(true, false) ==
                   DeepDive::AccessResult::NoPointInRange,
               "no point in range refuses");
    }

    std::printf("\n-- 8. every refusal has words -------------------------------------\n\n");

    {
        bool allDescribed = true;

        const DeepDive::Result all[] = {
            DeepDive::Result::Success,
            DeepDive::Result::PortNotInstalled,
            DeepDive::Result::PortDisabled,
            DeepDive::Result::NoOperatingSystem,
            DeepDive::Result::IncompatibleOperatingSystem,
            DeepDive::Result::NoRig,
            DeepDive::Result::UnknownChair,
            DeepDive::Result::ChairOccupied,
            DeepDive::Result::AlreadyDiving,
            DeepDive::Result::NotSeated,
            DeepDive::Result::StaleCommit,
            DeepDive::Result::AlreadyCommitted,
            DeepDive::Result::NoPortInCatalogue,
        };

        for (const auto r : all)
        {
            const char* text = DeepDive::Describe(r);

            if (text == nullptr || text[0] == '\0' || std::strcmp(text, "Unknown") == 0)
                allDescribed = false;
        }

        Expect(allDescribed,
               "no Result falls through to \"Unknown\" - a refusal nobody can read is a "
               "support ticket");
    }

    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);

    return g_failed == 0 ? 0 : 1;
}
