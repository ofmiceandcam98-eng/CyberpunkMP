// The server-authoritative cyberware installation and humanity accounting layer.
//
// Tests the SHIPPED Cyberware.h against the SHIPPED StatBlock.h. The rule this suite exists
// to protect is the atomicity one, and it is protected from both sides: a failed install
// must spend no humanity, and a failed spend must install nothing. Everything else here is
// support for being able to say that with a straight face.
//
// EVERY ID, COST AND CAPACITY BELOW IS FABRICATED. They are arbitrary numbers chosen to make
// the arithmetic in each case obvious and distinguishable - deliberately not rulebook
// values, because the layer under test ships no content and neither does its test. A reader
// looking for "what does a neural link cost" will not find it here, and that is the point.

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "StatBlock.h"
#include "Cyberware.h"

static int failures = 0;
static void Expect(bool c, const char* what)
{
    std::printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) ++failures;
}

namespace CW = Cyberware;

// A created character. Every attribute at a known value, EMP settable because it is the one
// that moves the humanity ceiling and therefore every affordability case below.
static Stats::StatBlock Made(int32_t aEmp = 6)
{
    Stats::StatBlock b{};
    for (size_t i = 0; i < Stats::kAttributeCount; ++i)
        b.Attributes[i] = 5;

    b.Attributes[static_cast<size_t>(Stats::Attribute::Empathy)] = aEmp;
    return b;
}

static bool Identical(const Stats::StatBlock& a, const Stats::StatBlock& b)
{
    if (a.Humanity != b.Humanity) return false;
    if (a.Attributes != b.Attributes) return false;
    if (a.Skills.size() != b.Skills.size()) return false;

    for (size_t i = 0; i < a.Skills.size(); ++i)
    {
        if (a.Skills[i].Id != b.Skills[i].Id) return false;
        if (a.Skills[i].Level != b.Skills[i].Level) return false;
    }

    return true;
}

static bool Identical(const CW::Loadout& a, const CW::Loadout& b)
{
    if (a.Items.size() != b.Items.size()) return false;

    for (size_t i = 0; i < a.Items.size(); ++i)
    {
        if (a.Items[i].Id != b.Items[i].Id) return false;
        if (a.Items[i].Where != b.Items[i].Where) return false;
        if (a.Items[i].HumanityPaid != b.Items[i].HumanityPaid) return false;
    }

    return true;
}

int main()
{
    // ------------------------------------------------------------- the slot enum ----
    {
        Expect(CW::kSlotCount == 9, "there are exactly nine slots");
        Expect(std::string(CW::Name(CW::Slot::Fashionware)) == "fashionware", "the first slot is named");
        Expect(std::string(CW::Name(CW::Slot::Borgware)) == "borgware", "the last slot is named");
        Expect(std::string(CW::Name(CW::Slot::Count)) == "?", "Count is a bound, not a value");
        Expect(!CW::IsKnown(CW::Slot::Count), "...and is not a known slot");
        Expect(CW::IsKnown(CW::Slot::Cyberarms), "a real slot is known");

        // Distinct names, or every log line about a slot is a guess.
        std::vector<std::string> names;
        for (size_t i = 0; i < CW::kSlotCount; ++i)
            names.push_back(CW::Name(static_cast<CW::Slot>(i)));

        bool allDistinct = true;
        for (size_t i = 0; i < names.size(); ++i)
            for (size_t j = i + 1; j < names.size(); ++j)
                if (names[i] == names[j]) allDistinct = false;

        Expect(allDistinct, "all nine slot names are distinct");

        // A null or empty entry is what a drifted table produces, and std::string built
        // from a null pointer is undefined behaviour rather than an error message. The
        // static_assert in Name should make this unreachable; it is asserted anyway,
        // because "should be unreachable" is how the first one got through.
        bool allPresent = true;
        for (size_t i = 0; i < CW::kSlotCount; ++i)
        {
            const char* n = CW::Name(static_cast<CW::Slot>(i));
            if (!n || *n == '\0' || std::string(n) == "?") allPresent = false;
        }

        Expect(allPresent, "every slot has a real name - no null, empty or unknown entry");

        // The stored numeric values are the storage format. Pinning the two ends here means
        // a reorder fails this test rather than silently relocating everybody's chrome.
        Expect(static_cast<uint8_t>(CW::Slot::Fashionware) == 0,
               "Fashionware is slot 0 - the stored values are the format, DO NOT REORDER");
        Expect(static_cast<uint8_t>(CW::Slot::Borgware) == 8, "...and Borgware is slot 8");
    }

    // ----------------------------------------------------------- Describe is total ----
    {
        // Every Result must say something. An unmapped case returning "?" is a failure the
        // caller only discovers in a log nobody can act on.
        const CW::Result all[] = {
            CW::Result::Success, CW::Result::NotCreated, CW::Result::UnknownSlot,
            CW::Result::UnknownCyberware, CW::Result::DuplicateDefinition,
            CW::Result::InvalidDefinition, CW::Result::AlreadyInstalled,
            CW::Result::NotInstalled, CW::Result::FoundationMissing,
            CW::Result::FoundationInUse, CW::Result::SlotFull,
            CW::Result::InsufficientHumanity, CW::Result::OutOfRange,
        };

        bool described = true;
        for (const auto r : all)
            if (std::string(CW::Describe(r)) == "?") described = false;

        Expect(described, "every Result has a description");
    }

    // ----------------------------------------------------------------- catalogue ----
    {
        CW::Catalogue cat;
        Expect(cat.Size() == 0,
               "the catalogue ships EMPTY - costs are supplied, never compiled in");

        Expect(cat.Define(1001, CW::Slot::Neuralware, 4) == CW::Result::Success,
               "a piece can be defined");
        Expect(cat.Define(1001, CW::Slot::Cyberoptics, 2) == CW::Result::DuplicateDefinition,
               "redefining an id is refused");
        Expect(cat.Define(0, CW::Slot::Neuralware, 1) == CW::Result::UnknownCyberware,
               "id 0 is not a piece of cyberware");
        Expect(cat.Define(1002, CW::Slot::Count, 1) == CW::Result::UnknownSlot,
               "a definition with no real slot is refused");
        Expect(cat.Define(1003, CW::Slot::Neuralware, 1, 1003) == CW::Result::InvalidDefinition,
               "a piece that is its own foundation can never be installed and is refused");

        Expect(cat.Define(1004, CW::Slot::Fashionware, 0) == CW::Result::Success,
               "a ZERO humanity cost is legal - that is a content decision, not ours");
        Expect(cat.Define(1005, CW::Slot::Neuralware, -1) == CW::Result::OutOfRange,
               "a negative cost is refused");

        Expect(cat.Find(1001) != nullptr && cat.Find(1001)->HumanityCost == 4
               && cat.Find(1001)->Where == CW::Slot::Neuralware,
               "a definition reads back");
        Expect(cat.Find(9999) == nullptr, "an undefined id is absent");
        Expect(cat.Size() == 2, "only the accepted definitions were stored");

        // A foundation id that is not defined yet is accepted: data files are not required
        // to be topologically sorted.
        Expect(cat.Define(1006, CW::Slot::Cyberoptics, 1, 7777) == CW::Result::Success,
               "a forward reference to an undefined foundation is accepted at Define time");
    }

    // ------------------------------------------------- cost bounds: INT32 extremes ----
    {
        CW::Catalogue cat;
        Expect(cat.Define(2001, CW::Slot::Borgware, INT32_MAX) == CW::Result::OutOfRange,
               "a cost of INT32_MAX is refused");
        Expect(cat.Define(2002, CW::Slot::Borgware, INT32_MIN) == CW::Result::OutOfRange,
               "a cost of INT32_MIN is refused");
        Expect(cat.Define(2003, CW::Slot::Borgware, CW::kMaxHumanityCost + 1) == CW::Result::OutOfRange,
               "one past the cost ceiling is refused");
        Expect(cat.Size() == 0, "...and none of them were stored");
        Expect(cat.Define(2004, CW::Slot::Borgware, CW::kMaxHumanityCost) == CW::Result::Success,
               "exactly the cost ceiling is accepted");
    }

    // ------------------------------------------------------------------ capacity ----
    {
        CW::Catalogue cat;
        Expect(cat.Capacity(CW::Slot::Cyberoptics) == CW::kDefaultSlotCapacity,
               "an unconfigured slot carries the arithmetic ceiling, not a rulebook guess");
        Expect(cat.Capacity(CW::Slot::Count) == 0, "an unknown slot has no capacity");

        Expect(cat.SetCapacity(CW::Slot::Cyberoptics, 3) == CW::Result::Success
               && cat.Capacity(CW::Slot::Cyberoptics) == 3, "a capacity can be set");
        Expect(cat.SetCapacity(CW::Slot::Cyberoptics, 0) == CW::Result::Success
               && cat.Capacity(CW::Slot::Cyberoptics) == 0,
               "zero is legal and means the slot is closed");
        Expect(cat.SetCapacity(CW::Slot::Count, 3) == CW::Result::UnknownSlot,
               "setting a capacity on Count is refused");
        Expect(cat.SetCapacity(CW::Slot::Cyberoptics, -1) == CW::Result::OutOfRange,
               "a negative capacity is refused");
        Expect(cat.SetCapacity(CW::Slot::Cyberoptics, CW::kMaxSlotCapacity + 1) == CW::Result::OutOfRange,
               "a capacity past the ceiling FAILS rather than clamping");
        Expect(cat.Capacity(CW::Slot::Cyberoptics) == 0, "...and the value is untouched");

        // Each slot's capacity is its own; a shared array index would show up here.
        cat.SetCapacity(CW::Slot::Cyberarms, 2);
        Expect(cat.Capacity(CW::Slot::Cyberarms) == 2 && cat.Capacity(CW::Slot::Cyberoptics) == 0,
               "capacities are per-slot, not shared");
    }

    { // the widening guard, which is the bug AdjustAttribute already paid for once
        CW::Catalogue cat;
        cat.SetCapacity(CW::Slot::Cyberlegs, 4);

        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, +2) == CW::Result::Success
               && cat.Capacity(CW::Slot::Cyberlegs) == 6, "an upward adjust");
        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, -6) == CW::Result::Success
               && cat.Capacity(CW::Slot::Cyberlegs) == 0, "a downward adjust to exactly zero");
        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, -1) == CW::Result::OutOfRange,
               "below zero FAILS rather than clamping");
        Expect(cat.Capacity(CW::Slot::Cyberlegs) == 0, "...and the value is untouched");

        // INT32_MIN is the specific case: the obvious guard negates it, which is UB.
        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, INT32_MAX) == CW::Result::OutOfRange,
               "a delta of INT32_MAX is caught BEFORE it wraps");
        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, INT32_MIN) == CW::Result::OutOfRange,
               "a delta of INT32_MIN is caught BEFORE it wraps");
        Expect(cat.Capacity(CW::Slot::Cyberlegs) == 0, "...and neither moved the capacity");

        cat.SetCapacity(CW::Slot::Cyberlegs, CW::kMaxSlotCapacity);
        Expect(cat.AdjustCapacity(CW::Slot::Cyberlegs, +1) == CW::Result::OutOfRange,
               "past the ceiling FAILS rather than saturating");
        Expect(cat.AdjustCapacity(CW::Slot::Count, +1) == CW::Result::UnknownSlot,
               "adjusting Count is refused");
    }

    // ------------------------------------------------- the happy path, counted once ----
    {
        CW::Catalogue cat;
        cat.Define(3001, CW::Slot::Neuralware, 7);

        auto block = Made(6);                     // ceiling 60
        CW::Loadout loadout;

        Expect(Stats::CurrentHumanity(block) == 60, "the character starts at full humanity");
        Expect(CW::Install(block, loadout, cat, 3001) == CW::Result::Success,
               "an affordable, unobstructed install succeeds");
        Expect(Stats::CurrentHumanity(block) == 53,
               "...and debits the humanity EXACTLY ONCE");
        Expect(loadout.Items.size() == 1, "...and installs exactly one piece");
        Expect(CW::IsInstalled(loadout, 3001), "...which reads back as installed");
        Expect(loadout.Items[0].HumanityPaid == 7,
               "...with the cost it ACTUALLY PAID recorded on the character");
        Expect(loadout.Items[0].Where == CW::Slot::Neuralware, "...and the slot recorded");
        Expect(CW::CountIn(loadout, CW::Slot::Neuralware) == 1, "the slot count follows");
        Expect(CW::CountIn(loadout, CW::Slot::Borgware) == 0, "...and other slots do not");
        Expect(CW::TotalHumanityPaid(loadout) == 7, "the total paid matches the debit");

        // The recorded cost is a fact about what happened, not a view of the catalogue. A
        // retuned data file must not rewrite anybody's history.
        CW::Catalogue retuned;
        retuned.Define(3001, CW::Slot::Neuralware, 99);
        Expect(loadout.Items[0].HumanityPaid == 7,
               "a retuned catalogue does NOT rewrite what was already paid");
        Expect(CW::TotalHumanityPaid(loadout) == 7, "...and the total is unaffected");
    }

    // ------------------------------------- atomicity: the humanity spend fails LAST ----
    {
        // ORDERING ONE: every validation passes and the SPEND is what fails. Nothing may be
        // installed, and the block must come out byte-identical.
        CW::Catalogue cat;
        cat.Define(4001, CW::Slot::Borgware, 50);

        auto block = Made(2);                     // ceiling 20, cost 50 - unaffordable
        CW::Loadout loadout;

        Expect(CW::CanInstall(block, loadout, cat, 4001) == CW::Result::Success,
               "the install is otherwise completely legal - only the price is wrong");

        const auto blockBefore = block;
        const auto loadoutBefore = loadout;

        Expect(CW::Install(block, loadout, cat, 4001) == CW::Result::InsufficientHumanity,
               "an unaffordable install FAILS, and says so in those words");
        Expect(Identical(block, blockBefore),
               "...spending NO humanity - the block is byte-identical");
        Expect(Identical(loadout, loadoutBefore),
               "...and installing nothing - the loadout is byte-identical");
        Expect(loadout.Items.empty() && Stats::CurrentHumanity(block) == 20,
               "...restated plainly: no chrome, full humanity");
    }

    {
        // ORDERING TWO: the INSTALL is what fails, before the spend is ever reached. The
        // humanity must be untouched in every one of these, because a validation that runs
        // after a debit is the bug this layer exists to prevent.
        CW::Catalogue cat;
        cat.Define(4101, CW::Slot::Cyberoptics, 5);
        cat.Define(4102, CW::Slot::Cyberoptics, 5);
        cat.Define(4103, CW::Slot::Cyberoptics, 5, 9001);   // foundation 9001 is never defined
        cat.SetCapacity(CW::Slot::Cyberoptics, 1);

        auto block = Made(6);                     // ceiling 60 - everything here is affordable
        CW::Loadout loadout;

        // (a) unknown id
        auto before = block;
        Expect(CW::Install(block, loadout, cat, 4199) == CW::Result::UnknownCyberware,
               "installing an unknown id FAILS");
        Expect(Identical(block, before) && loadout.Items.empty(), "...and spends nothing");

        // (b) missing foundation
        before = block;
        Expect(CW::Install(block, loadout, cat, 4103) == CW::Result::FoundationMissing,
               "installing on an absent foundation FAILS");
        Expect(Identical(block, before) && loadout.Items.empty(), "...and spends nothing");

        // one legitimate install, so the slot is full for the next case
        Expect(CW::Install(block, loadout, cat, 4101) == CW::Result::Success
               && Stats::CurrentHumanity(block) == 55, "a legal install fills the slot");

        // (c) slot full
        before = block;
        auto loadoutBefore = loadout;
        Expect(CW::Install(block, loadout, cat, 4102) == CW::Result::SlotFull,
               "installing into a full slot FAILS rather than evicting");
        Expect(Identical(block, before), "...and spends nothing");
        Expect(Identical(loadout, loadoutBefore), "...and the occupant is untouched");

        // (d) already installed
        before = block;
        loadoutBefore = loadout;
        Expect(CW::Install(block, loadout, cat, 4101) == CW::Result::AlreadyInstalled,
               "a DOUBLE INSTALL is refused");
        Expect(Identical(block, before),
               "...and crucially spends nothing - it does not charge twice");
        Expect(Identical(loadout, loadoutBefore), "...and does not append an unreachable copy");
        Expect(loadout.Items.size() == 1 && Stats::CurrentHumanity(block) == 55,
               "...restated plainly: one piece, one debit");
    }

    // ----------------------------------------------------- the uninitialised gate ----
    {
        CW::Catalogue cat;
        cat.Define(5001, CW::Slot::Fashionware, 0);   // FREE - the dangerous case
        cat.Define(5002, CW::Slot::Neuralware, 3);

        Stats::StatBlock fresh{};
        CW::Loadout loadout;

        Expect(!Stats::IsInitialised(fresh), "a default block is not a created character");
        Expect(CW::Install(fresh, loadout, cat, 5002) == CW::Result::NotCreated,
               "installing into an UNINITIALISED block is refused");
        Expect(loadout.Items.empty(), "...and nothing was installed");

        // The one that would slip past an affordability-only check: a free piece on a
        // character with zero humanity ceiling would otherwise succeed.
        Expect(Stats::MaxHumanity(fresh) == 0,
               "an uncreated block has a humanity ceiling of zero, so a cost check alone "
               "would wave a FREE piece straight through");
        Expect(CW::Install(fresh, loadout, cat, 5001) == CW::Result::NotCreated,
               "a ZERO-cost install into an uninitialised block is refused too");
        Expect(loadout.Items.empty(), "...and still nothing was installed");

        // A half-written sheet is the state most likely to look plausible and not be one.
        auto half = Made(6);
        half.Attributes[static_cast<size_t>(Stats::Attribute::Luck)] = 0;
        Expect(CW::Install(half, loadout, cat, 5002) == CW::Result::NotCreated,
               "a block with ONE attribute unset is not a character either");

        // And the gate is first: it beats every other reason to refuse.
        Expect(CW::Install(fresh, loadout, cat, 5999) == CW::Result::NotCreated,
               "the NotCreated gate is checked BEFORE the id is even looked up");
    }

    // ----------------------------------------------------- a free piece, on a real one ----
    {
        CW::Catalogue cat;
        cat.Define(5101, CW::Slot::Fashionware, 0);

        auto block = Made(4);                     // ceiling 40
        CW::Loadout loadout;

        Expect(CW::Install(block, loadout, cat, 5101) == CW::Result::Success,
               "a ZERO-cost install succeeds - the spend is skipped, not refused as "
               "InvalidDelta");
        Expect(Stats::CurrentHumanity(block) == 40, "...and nothing was debited");
        Expect(block.Humanity == -1,
               "...and the uninitialised-humanity sentinel was not even resolved");
        Expect(loadout.Items.size() == 1 && loadout.Items[0].HumanityPaid == 0,
               "...with a paid cost of zero recorded");
    }

    // ------------------------------------------------------- foundation chains ----
    {
        CW::Catalogue cat;
        cat.Define(6001, CW::Slot::Neuralware, 2);              // the base
        cat.Define(6002, CW::Slot::Neuralware, 3, 6001);        // needs the base
        cat.Define(6003, CW::Slot::Neuralware, 4, 6002);        // needs the one above

        auto block = Made(6);                     // ceiling 60
        CW::Loadout loadout;

        Expect(CW::Install(block, loadout, cat, 6003) == CW::Result::FoundationMissing,
               "the top of a chain cannot be installed first");
        Expect(CW::Install(block, loadout, cat, 6002) == CW::Result::FoundationMissing,
               "neither can the middle");
        Expect(Stats::CurrentHumanity(block) == 60, "...and neither attempt cost anything");

        Expect(CW::Install(block, loadout, cat, 6001) == CW::Result::Success,
               "the base installs");
        Expect(CW::Install(block, loadout, cat, 6002) == CW::Result::Success,
               "...then the middle");
        Expect(CW::Install(block, loadout, cat, 6003) == CW::Result::Success,
               "...then the top - the chain is enforced transitively, one link at a time");
        Expect(Stats::CurrentHumanity(block) == 51, "60 - 2 - 3 - 4 = 51");
        Expect(CW::TotalHumanityPaid(loadout) == 9, "...and the loadout agrees");

        // Mutual requirement: neither half is installable and nothing is corrupted.
        CW::Catalogue locked;
        locked.Define(6101, CW::Slot::Cyberaudio, 1, 6102);
        locked.Define(6102, CW::Slot::Cyberaudio, 1, 6101);
        auto b2 = Made(6);
        CW::Loadout l2;
        Expect(CW::Install(b2, l2, locked, 6101) == CW::Result::FoundationMissing
               && CW::Install(b2, l2, locked, 6102) == CW::Result::FoundationMissing,
               "a mutual requirement makes BOTH halves uninstallable, and says why");
        Expect(Stats::CurrentHumanity(b2) == 60 && l2.Items.empty(),
               "...costing nothing either way");
    }

    // ------------------------------------------------------------------ removal ----
    {
        CW::Catalogue cat;
        cat.Define(7001, CW::Slot::InternalBody, 6);
        cat.Define(7002, CW::Slot::InternalBody, 4, 7001);     // mounted on 7001

        auto block = Made(6);                     // ceiling 60
        CW::Loadout loadout;

        CW::Install(block, loadout, cat, 7001);
        CW::Install(block, loadout, cat, 7002);
        Expect(Stats::CurrentHumanity(block) == 50, "two installs took ten humanity");

        const auto afterInstalls = block;

        Expect(CW::Remove(loadout, cat, 7001) == CW::Result::FoundationInUse,
               "removing a foundation with something mounted on it is REFUSED");
        Expect(loadout.Items.size() == 2, "...and nothing was removed");
        Expect(Identical(block, afterInstalls), "...and nothing was restored either");

        int32_t paid = -1;
        Expect(CW::Remove(loadout, cat, 7002, &paid) == CW::Result::Success,
               "the dependant comes out first");
        Expect(paid == 4, "...reporting the humanity that was actually paid for it");
        Expect(loadout.Items.size() == 1 && !CW::IsInstalled(loadout, 7002),
               "...and it is gone from the loadout");

        // THE DECISION. Removal restores nothing. See the long comment on Remove.
        Expect(Stats::CurrentHumanity(block) == 50,
               "REMOVAL RESTORES NO HUMANITY - the damage was done by the surgery, not by "
               "the hardware, and therapy is a different event");
        Expect(Identical(block, afterInstalls),
               "...the stat block is byte-identical across the removal");

        paid = -1;
        Expect(CW::Remove(loadout, cat, 7001, &paid) == CW::Result::Success && paid == 6,
               "the foundation comes out once nothing is mounted on it");
        Expect(loadout.Items.empty() && CW::TotalHumanityPaid(loadout) == 0,
               "...leaving an empty loadout");
        Expect(Stats::CurrentHumanity(block) == 50,
               "...and STILL no humanity back, with the whole loadout gone");

        Expect(CW::Remove(loadout, cat, 7001) == CW::Result::NotInstalled,
               "removing something that is not there FAILS");
        Expect(CW::Remove(loadout, cat, 0) == CW::Result::UnknownCyberware,
               "id 0 is not something that can be removed");

        // Install, remove, install: the second install costs again. This is the direct
        // statement that humanity is not a reversible resource.
        Expect(CW::Install(block, loadout, cat, 7001) == CW::Result::Success,
               "the same piece can be re-installed after removal");
        Expect(Stats::CurrentHumanity(block) == 44,
               "...and is CHARGED AGAIN - install/remove cycling is not free");
    }

    { // removal frees the slot it occupied, which is the thing capacity is about
        CW::Catalogue cat;
        cat.Define(7101, CW::Slot::Cyberarms, 3);
        cat.Define(7102, CW::Slot::Cyberarms, 3);
        cat.SetCapacity(CW::Slot::Cyberarms, 1);

        auto block = Made(6);
        CW::Loadout loadout;

        Expect(CW::Install(block, loadout, cat, 7101) == CW::Result::Success, "the slot fills");
        Expect(CW::Install(block, loadout, cat, 7102) == CW::Result::SlotFull, "...and is full");
        Expect(CW::Remove(loadout, cat, 7101) == CW::Result::Success, "removing empties it");
        Expect(CW::CountIn(loadout, CW::Slot::Cyberarms) == 0, "...the count follows");
        Expect(CW::Install(block, loadout, cat, 7102) == CW::Result::Success,
               "...and the slot takes a new occupant");
        Expect(Stats::CurrentHumanity(block) == 54, "60 - 3 - 3, with no refund in between");
    }

    { // a closed slot, and a capacity lowered under an existing loadout
        CW::Catalogue cat;
        cat.Define(7201, CW::Slot::Borgware, 2);
        cat.Define(7202, CW::Slot::Borgware, 2);
        cat.SetCapacity(CW::Slot::Borgware, 0);

        auto block = Made(6);
        CW::Loadout loadout;
        Expect(CW::Install(block, loadout, cat, 7201) == CW::Result::SlotFull,
               "a capacity of zero closes the slot entirely");
        Expect(Stats::CurrentHumanity(block) == 60, "...at no cost");

        cat.SetCapacity(CW::Slot::Borgware, 2);
        CW::Install(block, loadout, cat, 7201);
        CW::Install(block, loadout, cat, 7202);
        Expect(CW::CountIn(loadout, CW::Slot::Borgware) == 2, "two pieces fit at capacity two");

        cat.SetCapacity(CW::Slot::Borgware, 1);
        Expect(CW::CountIn(loadout, CW::Slot::Borgware) == 2,
               "lowering the capacity does NOT rip anything out of an existing character");
        Expect(CW::Remove(loadout, cat, 7202) == CW::Result::Success
               && CW::Install(block, loadout, cat, 7202) == CW::Result::SlotFull,
               "...but an over-capacity slot accepts nothing new");
    }

    // ---------------------------------------------- humanity: zero yes, below no ----
    {
        CW::Catalogue cat;
        cat.Define(8001, CW::Slot::Borgware, 30);
        cat.Define(8002, CW::Slot::Borgware, 1);
        cat.Define(8003, CW::Slot::Fashionware, 0);

        auto block = Made(3);                     // ceiling 30
        CW::Loadout loadout;

        Expect(CW::Install(block, loadout, cat, 8001) == CW::Result::Success,
               "humanity can be spent down to EXACTLY zero");
        Expect(Stats::CurrentHumanity(block) == 0 && block.Humanity == 0,
               "...and zero is a real stored value, not the sentinel");

        const auto atZero = block;
        const auto loadoutAtZero = loadout;

        Expect(CW::Install(block, loadout, cat, 8002) == CW::Result::InsufficientHumanity,
               "...and not one point further");
        Expect(Identical(block, atZero) && Identical(loadout, loadoutAtZero),
               "...with both the block and the loadout byte-identical");
        Expect(Stats::CurrentHumanity(block) == 0,
               "...and zero preserved rather than going negative");

        Expect(CW::Install(block, loadout, cat, 8003) == CW::Result::Success,
               "a FREE piece is still installable at zero humanity");
        Expect(Stats::CurrentHumanity(block) == 0, "...and leaves it at zero");
    }

    // ------------------------------------------------------------- persistence ----
    {
        CW::Catalogue cat;
        cat.Define(9001, CW::Slot::Cyberlegs, 5);
        cat.Define(9002, CW::Slot::Cyberaudio, 2);
        cat.Define(9003, CW::Slot::Fashionware, 0);

        auto block = Made(7);
        CW::Loadout loadout;
        CW::Install(block, loadout, cat, 9001);
        CW::Install(block, loadout, cat, 9002);
        CW::Install(block, loadout, cat, 9003);

        const nlohmann::json j = loadout;
        const auto back = j.get<CW::Loadout>();

        Expect(Identical(loadout, back), "a loadout survives a json round trip byte-identical");
        Expect(back.Items.size() == 3, "...with every piece");
        Expect(CW::TotalHumanityPaid(back) == 7, "...and every paid cost");
        Expect(CW::CountIn(back, CW::Slot::Cyberlegs) == 1
               && CW::CountIn(back, CW::Slot::Cyberaudio) == 1
               && CW::CountIn(back, CW::Slot::Fashionware) == 1,
               "...and every slot, which is the enum's numeric value surviving the trip");
        Expect(back.Items[0].Where == CW::Slot::Cyberlegs,
               "...with the slot landing on the piece it belongs to, not shifted");

        // The legacy case: a record written before cyberware existed.
        const nlohmann::json empty = nlohmann::json::object();
        const auto legacy = empty.get<CW::Loadout>();
        Expect(legacy.Items.empty(),
               "an EMPTY json object loads as an empty loadout rather than throwing");
        Expect(CW::TotalHumanityPaid(legacy) == 0, "...having spent nothing");

        // A loadout serialised empty, round-tripped, is still empty - the degenerate case
        // that a WITH_DEFAULT macro can get wrong in the other direction.
        const CW::Loadout none;
        const nlohmann::json nj = none;
        Expect(nj.get<CW::Loadout>().Items.empty(), "an empty loadout round-trips as empty");

        // An entry missing its fields must not invent a real slot.
        const auto partial = nlohmann::json::parse(R"({"Items":[{"Id":1}]})").get<CW::Loadout>();
        Expect(partial.Items.size() == 1 && partial.Items[0].Id == 1,
               "a partial entry loads");
        Expect(partial.Items[0].Where == CW::Slot::Count
               && partial.Items[0].HumanityPaid == 0,
               "...with the slot defaulting to Count - unset, and matching no real slot");
        Expect(CW::CountIn(partial, CW::Slot::Fashionware) == 0,
               "...so it does not silently occupy slot zero");
    }

    // --------------------------------------------- the total is wider than its parts ----
    {
        // Each cost is an int32 bounded by kMaxHumanityCost; a long enough loadout overflows
        // the sum but not the int64 it is reported in. Built directly rather than through
        // Install, because Install would (correctly) refuse to pay for any of it.
        // 3,000,000 at the cost ceiling is 3e9, which is past INT32_MAX. An int32
        // accumulator would wrap to a negative number here, which is the failure mode worth
        // catching: a NEGATIVE total humanity spent is the kind of figure a report would
        // print without anybody believing it was a bug in the adder.
        const int32_t kItems = 3000000;

        CW::Loadout loadout;
        loadout.Items.reserve(static_cast<size_t>(kItems));
        for (int32_t i = 0; i < kItems; ++i)
            loadout.Items.push_back({static_cast<uint32_t>(i + 1), CW::Slot::Borgware,
                                     CW::kMaxHumanityCost});

        const int64_t expected = static_cast<int64_t>(kItems) * CW::kMaxHumanityCost;
        Expect(expected > static_cast<int64_t>(INT32_MAX),
               "the fixture really does exceed what an int32 could hold");
        Expect(CW::TotalHumanityPaid(loadout) == expected,
               "the total of many maximal costs is reported in int64, not wrapped into int32");
        Expect(expected > 0, "...sanity: the expectation itself did not overflow");
    }

    // ---------------------------------------------------------------------------------
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
