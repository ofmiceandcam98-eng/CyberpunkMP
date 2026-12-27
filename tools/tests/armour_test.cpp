// The server-owned armour and damage mitigation layer.
//
// Tests the SHIPPED Armour.h. The rules these protect are the ones that outlive any
// individual caller: mitigation can never increase damage and can never turn a hit into a
// heal, nothing a caller asked for is ever clamped, a refused operation leaves the set
// byte-identical, and every number in the report adds up to every other number in it.
//
// The mitigation cases are table-driven deliberately. The arithmetic is procedure and the
// policy values it uses carry an UNCONFIRMED caveat in the header, so the thing worth
// pinning is that the ARITHMETIC matches the stated procedure exactly - and if a policy
// value is later corrected against the book, this table is where the correction gets stated
// once.
//
// There is no armour table here and there must not be one. Every stopping-power number
// below is an arbitrary test fixture chosen to make an arithmetic case legible; none of them
// is claimed to be any armour from any published source.

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Armour.h"

static int failures = 0;
static void Expect(bool c, const char* what)
{
    std::printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) ++failures;
}

using namespace Armour;

// A set with known, distinguishable armour in both locations.
static ArmourSet Worn(int32_t aHead = 7, int32_t aBody = 11)
{
    ArmourSet s{};
    if (aHead > 0) Equip(s, Location::Head, aHead);
    if (aBody > 0) Equip(s, Location::Body, aBody);
    return s;
}

static bool Identical(const ArmourSet& a, const ArmourSet& b)
{
    for (size_t i = 0; i < kLocationCount; ++i)
    {
        if (a.Pieces[i].StoppingPower != b.Pieces[i].StoppingPower) return false;
        if (a.Pieces[i].MaxStoppingPower != b.Pieces[i].MaxStoppingPower) return false;
    }

    return true;
}

// Every invariant the report promises, checked in one place so that every case below gets
// them for free rather than only the cases somebody remembered to assert them on.
static bool Coherent(const MitigationReport& r)
{
    if (!r.Applied)
        return r.Error != Result::Success;

    if (r.StoppedDamage + r.FinalDamage != r.RawDamage) return false;
    if (r.FinalDamage > r.RawDamage) return false;       // never INCREASES damage
    if (r.FinalDamage < 0) return false;                 // never heals
    if (r.StoppedDamage < 0) return false;
    if (r.AblationApplied < 0) return false;
    if (r.StoppingPowerAfter != r.StoppingPower - r.AblationApplied) return false;
    if (r.AblationApplied > 0 && r.StoppedDamage <= 0) return false;
    if (r.EffectiveStoppingPower < 0) return false;
    if (r.EffectiveStoppingPower > r.StoppingPower) return false;

    return true;
}

int main()
{
    // ------------------------------------------------------------ the enum contract ----
    {
        Expect(kLocationCount == 2, "head and body are separate locations");
        Expect(std::string(Name(Location::Head)) == "head", "head is named");
        Expect(std::string(Name(Location::Body)) == "body", "body is named");
        Expect(std::string(Name(Location::Count)) == "?", "Count is a bound, not a value");
        Expect(IsKnown(Location::Head) && IsKnown(Location::Body) && !IsKnown(Location::Count),
               "Count is not a known location");

        std::vector<std::string> names;
        for (size_t i = 0; i < kLocationCount; ++i)
            names.push_back(Name(static_cast<Location>(i)));

        bool allDistinct = true;
        for (size_t i = 0; i < names.size(); ++i)
            for (size_t j = i + 1; j < names.size(); ++j)
                if (names[i] == names[j]) allDistinct = false;

        Expect(allDistinct, "every location name is distinct");
    }

    // ------------------------------------------------------------ equip and unequip ----
    {
        ArmourSet s{};
        Expect(!IsEquipped(s.Pieces[0]) && !IsEquipped(s.Pieces[1]),
               "a default set is somebody wearing nothing");
        Expect(IsSane(s), "...and that is a perfectly sane state");

        Expect(Equip(s, Location::Body, 11) == Result::Success, "armour can be equipped");
        Expect(StoppingPowerAt(s, Location::Body) == 11, "...and reads back");
        Expect(s.Pieces[static_cast<size_t>(Location::Body)].MaxStoppingPower == 11,
               "...arriving as new, so current equals maximum");
        Expect(StoppingPowerAt(s, Location::Head) == 0, "...and the other location is untouched");

        const auto before = s;
        Expect(Equip(s, Location::Body, 0) == Result::InvalidAmount,
               "equipping zero is refused rather than meaning 'take it off'");
        Expect(Equip(s, Location::Body, -5) == Result::InvalidAmount, "equipping negative is refused");
        Expect(Equip(s, Location::Body, kMaxStoppingPower + 1) == Result::OutOfRange,
               "equipping past the ceiling FAILS rather than capping");
        Expect(Equip(s, Location::Count, 5) == Result::UnknownLocation, "equipping Count is refused");
        Expect(Identical(s, before), "...and not one of those four touched the set");

        Expect(Unequip(s, Location::Body) == Result::Success, "armour can be taken off");
        Expect(!IsEquipped(s.Pieces[static_cast<size_t>(Location::Body)]),
               "...leaving nothing worn there");
        Expect(Unequip(s, Location::Body) == Result::NotEquipped,
               "unequipping an empty slot FAILS rather than succeeding vacuously");
        Expect(Unequip(s, Location::Count) == Result::UnknownLocation, "unequipping Count is refused");
    }

    // ------------------------------------------- zero SP is NOT the same as no armour ----
    {
        ArmourSet none{};
        auto wrecked = Worn(0, 9);
        Expect(Ablate(wrecked, Location::Body, 9) == Result::Success, "a piece can be worn to zero");

        const auto& empty = none.Pieces[static_cast<size_t>(Location::Body)];
        const auto& dead = wrecked.Pieces[static_cast<size_t>(Location::Body)];

        Expect(!IsEquipped(empty) && !IsDestroyed(empty), "an empty slot is not destroyed armour");
        Expect(IsEquipped(dead) && IsDestroyed(dead), "a worn-out piece is equipped AND destroyed");

        // Arithmetically identical - that is the point of the distinction being in the
        // report rather than in the subtraction.
        const auto onNone = Preview(none, Attack{Location::Body, 10, 0, true});
        const auto onDead = Preview(wrecked, Attack{Location::Body, 10, 0, true});

        Expect(onNone.FinalDamage == 10 && onDead.FinalDamage == 10,
               "both stop exactly nothing, so the damage is identical");
        Expect(onNone.AblationApplied == 0 && onDead.AblationApplied == 0,
               "...and neither can ablate any further");
        Expect(!onNone.ArmourEquipped && !onNone.ArmourDestroyed,
               "the report says 'you are not wearing any'");
        Expect(onDead.ArmourEquipped && onDead.ArmourDestroyed,
               "the report says 'yours is finished' - a DIFFERENT sentence");

        // The repair difference is the practical consequence of keeping them apart.
        Expect(Repair(none, Location::Body, 1) == Result::NotEquipped,
               "nothing to repair in an empty slot");
        Expect(Repair(wrecked, Location::Body, 1) == Result::Success,
               "a destroyed piece is repairable under the current policy");
        Expect(StoppingPowerAt(wrecked, Location::Body) == 1, "...and came back by one point");
    }

    // ------------------------------------------------------- mitigation arithmetic ----
    {
        // sp, penetration, raw, expected effective SP, expected stopped, expected final
        struct Case
        {
            int32_t sp; int32_t pen; int32_t raw;
            int32_t effective; int32_t stopped; int32_t fin;
            const char* note;
        };

        const Case cases[] = {
            {11, 0, 20, 11, 11,  9, "a partial stop: the armour takes its SP off the top"},
            {11, 0, 11, 11, 11,  0, "damage exactly equal to SP is fully stopped"},
            {11, 0,  4, 11,  4,  0, "a hit smaller than SP is fully stopped"},
            { 0, 0, 20,  0,  0, 20, "no armour stops nothing"},
            {11, 4, 20,  7,  7, 13, "penetration removes SP before the subtraction"},
            {11,11, 20,  0,  0, 20, "penetration equal to SP leaves nothing to stop with"},
            {11,50, 20,  0,  0, 20, "penetration beyond SP floors at zero, it does not go negative"},
            { 1, 0,  1,  1,  1,  0, "one point of armour stops one point of damage"},
            { 1, 0,  2,  1,  1,  1, "...and no more"},
            {11, 4,  3,  7,  3,  0, "penetration still leaves enough to stop a small hit"},
        };

        bool allRight = true;
        for (const auto& c : cases)
        {
            auto s = Worn(0, c.sp);
            const auto r = Preview(s, Attack{Location::Body, c.raw, c.pen, true});

            const bool ok = r.Applied
                            && r.RawDamage == c.raw
                            && r.StoppingPower == c.sp
                            && r.Penetration == c.pen
                            && r.EffectiveStoppingPower == c.effective
                            && r.StoppedDamage == c.stopped
                            && r.FinalDamage == c.fin
                            && Coherent(r);

            if (!ok)
            {
                std::printf("      sp %d pen %d raw %d -> eff %d stopped %d final %d"
                            "  (expected eff %d stopped %d final %d)  %s\n",
                            c.sp, c.pen, c.raw,
                            r.EffectiveStoppingPower, r.StoppedDamage, r.FinalDamage,
                            c.effective, c.stopped, c.fin, c.note);
                allRight = false;
            }
        }

        Expect(allRight, "mitigation matches the stated procedure across the table");
    }

    // ------------------------------------------------------ head and body are apart ----
    {
        auto s = Worn(7, 11);

        const auto head = Preview(s, Attack{Location::Head, 20, 0, true});
        const auto body = Preview(s, Attack{Location::Body, 20, 0, true});

        Expect(head.FinalDamage == 13 && body.FinalDamage == 9,
               "the two locations mitigate with their own stopping power");
        Expect(head.Hit == Location::Head && body.Hit == Location::Body,
               "...and the report says which was hit");

        Mitigate(s, Attack{Location::Head, 20, 0, true});
        Expect(StoppingPowerAt(s, Location::Head) == 6, "a hit to the head ablates the head");
        Expect(StoppingPowerAt(s, Location::Body) == 11, "...and leaves the body untouched");
    }

    // ---------------------------------------------------------------- ablation ----
    {
        auto s = Worn(0, 5);

        const auto r = Mitigate(s, Attack{Location::Body, 3, 0, true});
        Expect(r.Applied && r.FinalDamage == 0, "a fully stopped hit does no damage");
        Expect(r.AblationApplied == kAblationPerStoppedHit,
               "ABLATION FIRES ON A FULLY STOPPED HIT - the armour still took the energy");
        Expect(StoppingPowerAt(s, Location::Body) == 4, "...and the armour actually degraded");
        Expect(r.StoppingPowerAfter == 4, "...with the report agreeing with the stored value");

        const auto partial = Mitigate(s, Attack{Location::Body, 100, 0, true});
        Expect(partial.FinalDamage == 96, "a partial stop lets the remainder through");
        Expect(partial.AblationApplied == kAblationPerStoppedHit,
               "ABLATION FIRES ON A PARTIAL HIT TOO - it worked hardest here");
        Expect(StoppingPowerAt(s, Location::Body) == 3, "...and degraded by the same amount");

        // A hit the armour did not touch must not wear it out.
        const auto beforeNoTouch = s;
        const auto penetrated = Mitigate(s, Attack{Location::Body, 50, 999, true});
        Expect(penetrated.StoppedDamage == 0 && penetrated.FinalDamage == 50,
               "a fully penetrating hit is not mitigated at all");
        Expect(penetrated.AblationApplied == 0,
               "...and does NOT ablate - armour that did nothing is not worn out");
        Expect(Identical(s, beforeNoTouch), "...leaving the set byte-identical");

        const auto noArmour = Mitigate(s, Attack{Location::Head, 50, 0, true});
        Expect(noArmour.AblationApplied == 0 && !noArmour.ArmourEquipped,
               "a hit on a bare location ablates nothing");

        // The caller's "this does not degrade armour" switch.
        auto t = Worn(0, 5);
        const auto gentle = Mitigate(t, Attack{Location::Body, 3, 0, false});
        Expect(gentle.FinalDamage == 0 && gentle.AblationApplied == 0,
               "an attack marked as non-ablating mitigates without degrading");
        Expect(StoppingPowerAt(t, Location::Body) == 5, "...and the armour is untouched");
    }

    { // worn all the way down, one hit at a time, and no further
        auto s = Worn(0, 3);

        for (int i = 0; i < 3; ++i)
            Mitigate(s, Attack{Location::Body, 1, 0, true});

        Expect(StoppingPowerAt(s, Location::Body) == 0, "three absorbed hits wore three SP away");
        Expect(IsDestroyed(s.Pieces[static_cast<size_t>(Location::Body)]),
               "...and the piece is now destroyed rather than gone");

        const auto before = s;
        const auto after = Mitigate(s, Attack{Location::Body, 1, 0, true});
        Expect(after.Applied && after.FinalDamage == 1,
               "a hit on destroyed armour lands in full");
        Expect(after.AblationApplied == 0, "...and there is nothing left to ablate");
        Expect(Identical(s, before), "...so the set did not move below zero");
    }

    { // the destroyed-by-this-hit flag, which is the one the UI needs to shout about
        auto s = Worn(0, 1);
        const auto fatal = Mitigate(s, Attack{Location::Body, 1, 0, true});
        Expect(fatal.DestroyedByThisHit, "the hit that finishes a piece says so");
        Expect(!fatal.ArmourDestroyed, "...and reports it was NOT already destroyed beforehand");

        auto t = Worn(0, 5);
        const auto survivable = Mitigate(t, Attack{Location::Body, 1, 0, true});
        Expect(!survivable.DestroyedByThisHit, "an ordinary hit does not claim to have finished it");

        const auto already = Mitigate(s, Attack{Location::Body, 1, 0, true});
        Expect(already.ArmourDestroyed && !already.DestroyedByThisHit,
               "a hit on already-destroyed armour does not re-announce it");
    }

    // ------------------------------------------------------------------ repair ----
    {
        auto s = Worn(0, 10);
        for (int i = 0; i < 4; ++i)
            Mitigate(s, Attack{Location::Body, 1, 0, true});

        Expect(StoppingPowerAt(s, Location::Body) == 6, "four absorbed hits took four points");
        Expect(Repair(s, Location::Body, 3) == Result::Success && StoppingPowerAt(s, Location::Body) == 9,
               "a repair puts points back");

        const auto before = s;
        Expect(Repair(s, Location::Body, 2) == Result::OutOfRange,
               "a repair past the MAXIMUM fails rather than topping up to it");
        Expect(Identical(s, before), "...and leaves the set byte-identical");
        Expect(StoppingPowerAt(s, Location::Body) == 9, "...with nothing saturated");

        Expect(Repair(s, Location::Body, 1) == Result::Success && StoppingPowerAt(s, Location::Body) == 10,
               "a repair to exactly the maximum is allowed");
        Expect(Repair(s, Location::Body, 1) == Result::OutOfRange,
               "...and no repair above as-new is ever allowed");

        Expect(Repair(s, Location::Body, 0) == Result::InvalidAmount, "repairing zero is refused");
        Expect(Repair(s, Location::Body, -4) == Result::InvalidAmount, "repairing a negative is refused");
        Expect(Repair(s, Location::Head, 1) == Result::NotEquipped, "repairing a bare location is refused");
        Expect(Repair(s, Location::Count, 1) == Result::UnknownLocation, "repairing Count is refused");
    }

    // ------------------------------------------------------- fail, never clamp ----
    {
        // Downward: ablation past the floor.
        auto s = Worn(0, 2);
        Expect(Ablate(s, Location::Body, 2) == Result::Success && StoppingPowerAt(s, Location::Body) == 0,
               "ablation can take a piece to exactly zero");

        const auto atFloor = s;
        Expect(Ablate(s, Location::Body, 1) == Result::OutOfRange,
               "ablation below the floor FAILS rather than clamping");
        Expect(Identical(s, atFloor), "...and the value is untouched, not saturated");

        Expect(Ablate(s, Location::Body, 0) == Result::InvalidAmount, "ablating zero is refused");
        Expect(Ablate(s, Location::Body, -3) == Result::InvalidAmount, "ablating a negative is refused");
        Expect(Ablate(s, Location::Head, 1) == Result::NotEquipped, "ablating a bare location is refused");
        Expect(Ablate(s, Location::Count, 1) == Result::UnknownLocation, "ablating Count is refused");

        // Upward: repair past the ceiling, already covered above, restated here as the
        // other half of the same rule so the pair reads as one promise.
        auto t = Worn(0, 4);
        const auto full = t;
        Expect(Repair(t, Location::Body, 1) == Result::OutOfRange,
               "repair above the ceiling FAILS rather than clamping");
        Expect(Identical(t, full), "...and the value is untouched, not saturated");
    }

    // ------------------------------------------------ the guard must be on the maths ----
    {
        auto s = Worn(6, 6);
        const auto before = s;

        Expect(Ablate(s, Location::Body, INT32_MAX) == Result::OutOfRange,
               "an ablation of INT32_MAX is caught BEFORE it wraps");
        Expect(Ablate(s, Location::Body, INT32_MIN) == Result::InvalidAmount,
               "an ablation of INT32_MIN is refused as a non-positive amount, not negated");
        Expect(Repair(s, Location::Body, INT32_MAX) == Result::OutOfRange,
               "a repair of INT32_MAX is caught BEFORE it wraps");
        Expect(Repair(s, Location::Body, INT32_MIN) == Result::InvalidAmount,
               "a repair of INT32_MIN is refused as a non-positive amount, not negated");
        Expect(Identical(s, before), "...and not one of the four moved the armour");

        // The same hazard inside the mitigation path: these are the values that would wrap
        // an int32 subtraction, and the widening is why they do not.
        const auto huge = Preview(s, Attack{Location::Body, INT32_MAX, INT32_MAX, true});
        Expect(huge.Applied && Coherent(huge), "INT32_MAX damage against INT32_MAX penetration is coherent");
        Expect(huge.EffectiveStoppingPower == 0, "...the penetration floors the SP at zero");
        Expect(huge.FinalDamage == INT32_MAX, "...and every point of it lands");

        const auto huger = Preview(s, Attack{Location::Body, INT32_MAX, 0, true});
        Expect(huger.Applied && Coherent(huger), "INT32_MAX damage with no penetration is coherent");
        Expect(huger.StoppedDamage == 6 && huger.FinalDamage == INT32_MAX - 6,
               "...the armour takes its six points off an enormous number without wrapping");

        const auto negPen = Preview(s, Attack{Location::Body, 10, INT32_MIN, true});
        Expect(!negPen.Applied && negPen.Error == Result::InvalidPenetration,
               "a penetration of INT32_MIN is refused, not negated");
    }

    // ---------------------------------------------- zero, negative and absent inputs ----
    {
        auto s = Worn(7, 11);
        const auto before = s;

        const auto zero = Preview(s, Attack{Location::Body, 0, 0, true});
        Expect(!zero.Applied && zero.Error == Result::InvalidAmount,
               "a zero-damage hit is refused - it is not a hit");

        const auto negative = Preview(s, Attack{Location::Body, -25, 0, true});
        Expect(!negative.Applied && negative.Error == Result::InvalidAmount,
               "NEGATIVE damage is refused - a heal must not arrive down the damage path");

        const auto minimum = Preview(s, Attack{Location::Body, INT32_MIN, 0, true});
        Expect(!minimum.Applied && minimum.Error == Result::InvalidAmount,
               "INT32_MIN damage is refused the same way");

        const auto nowhere = Preview(s, Attack{Location::Count, 10, 0, true});
        Expect(!nowhere.Applied && nowhere.Error == Result::UnknownLocation,
               "a hit on an unknown location is refused");

        // Every refusal, through the MUTATING entry point this time.
        Mitigate(s, Attack{Location::Body, 0, 0, true});
        Mitigate(s, Attack{Location::Body, -25, 0, true});
        Mitigate(s, Attack{Location::Body, INT32_MIN, 0, true});
        Mitigate(s, Attack{Location::Body, 10, -1, true});
        Mitigate(s, Attack{Location::Count, 10, 0, true});
        Expect(Identical(s, before), "a refused Mitigate leaves the set byte-identical");

        Expect(Coherent(zero) && Coherent(negative) && Coherent(minimum) && Coherent(nowhere),
               "a refused report carries an error and claims nothing");
    }

    // ------------------------------------- corrupt stored state is refused, not used ----
    {
        // The input that could make mitigation ADD damage, built by hand because nothing in
        // the API can produce it. This is the case that makes the never-increase promise a
        // guarantee rather than a consequence of everything else behaving.
        ArmourSet bad{};
        bad.Pieces[static_cast<size_t>(Location::Body)] = ArmourPiece{-40, 10};

        Expect(!IsSane(bad), "a negative stopping power is not a sane stored state");

        const auto r = Preview(bad, Attack{Location::Body, 10, 0, true});
        Expect(!r.Applied && r.Error == Result::CorruptArmour,
               "mitigation REFUSES corrupt armour rather than computing with it");

        const auto before = bad;
        Mitigate(bad, Attack{Location::Body, 10, 0, true});
        Expect(Identical(bad, before), "...and does not quietly repair it either");

        Expect(Ablate(bad, Location::Body, 1) == Result::CorruptArmour, "ablation refuses it too");
        Expect(Repair(bad, Location::Body, 1) == Result::CorruptArmour, "and so does repair");

        ArmourSet over{};
        over.Pieces[static_cast<size_t>(Location::Head)] = ArmourPiece{20, 10};
        Expect(!IsSane(over), "current above as-new is not a sane stored state");
        Expect(!Preview(over, Attack{Location::Head, 5, 0, true}).Applied,
               "...and is refused as well");

        ArmourSet wild{};
        wild.Pieces[static_cast<size_t>(Location::Head)] =
            ArmourPiece{kMaxStoppingPower + 1, kMaxStoppingPower + 1};
        Expect(!IsSane(wild), "a stopping power above the ceiling is not sane either");
    }

    // --------------------------------- mitigation never increases damage, swept ----
    {
        const int32_t damages[] = {1, 2, 5, 9, 10, 11, 37, 100, 1000, 65535,
                                   INT32_MAX - 1, INT32_MAX};
        const int32_t powers[] = {0, 1, 2, 7, 11, 50, kMaxStoppingPower};
        const int32_t pens[] = {0, 1, 3, 11, 99, 100000, INT32_MAX};

        bool neverWorse = true, alwaysCoherent = true, monotonic = true;
        long long checked = 0;

        for (const auto sp : powers)
        {
            for (const auto pen : pens)
            {
                for (const auto dmg : damages)
                {
                    auto s = Worn(0, sp);
                    const auto r = Preview(s, Attack{Location::Body, dmg, pen, true});

                    if (!r.Applied) { alwaysCoherent = false; continue; }
                    if (!Coherent(r)) alwaysCoherent = false;
                    if (r.FinalDamage > dmg || r.FinalDamage < 0) neverWorse = false;

                    // More armour can never mean more damage. This is the property a real
                    // balance bug would break long before the strict invariants did.
                    auto weaker = Worn(0, sp > 0 ? sp - 1 : 0);
                    const auto w = Preview(weaker, Attack{Location::Body, dmg, pen, true});
                    if (w.Applied && r.FinalDamage > w.FinalDamage) monotonic = false;

                    ++checked;
                }
            }
        }

        Expect(checked == static_cast<long long>(sizeof(damages) / sizeof(damages[0])) *
                          static_cast<long long>(sizeof(powers) / sizeof(powers[0])) *
                          static_cast<long long>(sizeof(pens) / sizeof(pens[0])),
               "the sweep covered every combination it claims to");
        Expect(neverWorse, "across the whole sweep, mitigation NEVER increased damage");
        Expect(alwaysCoherent, "...and every report's parts added up");
        Expect(monotonic, "...and more stopping power never meant more damage");
    }

    // ---------------------------------------------------- penetration against SP ----
    {
        auto s = Worn(0, 20);

        // Walk penetration up past the stopping power and watch the two meet.
        bool stepsRight = true;
        for (int32_t pen = 0; pen <= 25; ++pen)
        {
            const auto r = Preview(s, Attack{Location::Body, 30, pen, true});
            const int32_t expectedEffective = pen >= 20 ? 0 : 20 - pen;

            if (r.EffectiveStoppingPower != expectedEffective) stepsRight = false;
            if (r.FinalDamage != 30 - expectedEffective) stepsRight = false;
            if (!Coherent(r)) stepsRight = false;
        }

        Expect(stepsRight, "every step of penetration removes exactly one point of effective SP");

        const auto exact = Preview(s, Attack{Location::Body, 30, 20, true});
        Expect(exact.EffectiveStoppingPower == 0 && exact.FinalDamage == 30,
               "penetration equal to SP defeats the armour exactly");
        Expect(exact.AblationApplied == 0,
               "...and defeated armour is not degraded by the hit that defeated it");
        Expect(exact.StoppingPower == 20,
               "...with the report still showing the SP the piece really has");

        const auto justShort = Preview(s, Attack{Location::Body, 30, 19, true});
        Expect(justShort.EffectiveStoppingPower == 1 && justShort.FinalDamage == 29,
               "one point short of defeating it still stops one point");
        Expect(justShort.AblationApplied == kAblationPerStoppedHit,
               "...and that one point of work still wears the armour");
    }

    // ----------------------------------------- Preview and Mitigate must agree ----
    {
        auto s = Worn(7, 11);
        const auto before = s;

        const auto preview = Preview(s, Attack{Location::Body, 18, 2, true});
        Expect(Identical(s, before), "Preview touches NOTHING");

        const auto applied = Mitigate(s, Attack{Location::Body, 18, 2, true});
        Expect(applied.FinalDamage == preview.FinalDamage
               && applied.StoppedDamage == preview.StoppedDamage
               && applied.AblationApplied == preview.AblationApplied
               && applied.StoppingPowerAfter == preview.StoppingPowerAfter,
               "Mitigate reports exactly what Preview predicted");
        Expect(StoppingPowerAt(s, Location::Body) == preview.StoppingPowerAfter,
               "...and the stored armour matches the prediction");
        Expect(!Identical(s, before), "...because Mitigate, unlike Preview, did apply it");
    }

    // --------------------------------------------------------------- catalogue ----
    {
        ArmourCatalogue cat;
        Expect(cat.Size() == 0,
               "the catalogue ships EMPTY - armour values are supplied, never compiled in");

        Expect(cat.Define(900001ull, Location::Body, 11) == Result::Success, "an item can be defined");
        Expect(cat.Define(900001ull, Location::Head, 4) == Result::OutOfRange, "redefining is refused");
        Expect(cat.Define(0ull, Location::Body, 11) == Result::InvalidAmount, "id 0 cannot be defined");
        Expect(cat.Define(900002ull, Location::Count, 4) == Result::UnknownLocation,
               "a definition with no real location is refused");
        Expect(cat.Define(900003ull, Location::Head, 0) == Result::OutOfRange,
               "a definition that stops nothing is refused");
        Expect(cat.Define(900004ull, Location::Head, kMaxStoppingPower + 1) == Result::OutOfRange,
               "a definition past the ceiling is refused");
        Expect(cat.Size() == 1, "only the accepted definition was stored");

        Expect(cat.Find(900001ull) != nullptr && cat.Find(900001ull)->StoppingPower == 11,
               "a definition reads back");
        Expect(cat.Find(123ull) == nullptr, "an undefined item is absent");

        ArmourSet s{};
        Expect(EquipFrom(s, cat, 900001ull) == Result::Success, "an item equips through the catalogue");
        Expect(StoppingPowerAt(s, Location::Body) == 11, "...into the location the data named");
        Expect(StoppingPowerAt(s, Location::Head) == 0, "...and nowhere else");
        Expect(EquipFrom(s, cat, 555ull) == Result::NotEquipped,
               "an item the catalogue does not know cannot be equipped");
    }

    // ------------------------------------------------------------- persistence ----
    {
        auto s = Worn(7, 11);
        Mitigate(s, Attack{Location::Body, 5, 0, true});
        Mitigate(s, Attack{Location::Head, 5, 0, true});

        const nlohmann::json j = s;
        const auto back = j.get<ArmourSet>();

        Expect(Identical(s, back), "a set survives a json round trip byte-identical");
        Expect(back.Pieces[static_cast<size_t>(Location::Body)].StoppingPower == 10
               && back.Pieces[static_cast<size_t>(Location::Body)].MaxStoppingPower == 11,
               "...including the gap between worn and as-new");

        const auto mitigated = Preview(back, Attack{Location::Body, 20, 0, true});
        Expect(mitigated.FinalDamage == 10, "...so the mitigation agrees after a reload");

        // The whole point of WITH_DEFAULT: a record written before armour existed.
        const nlohmann::json empty = nlohmann::json::object();
        const auto legacy = empty.get<ArmourSet>();
        Expect(IsSane(legacy), "an EMPTY json object loads as a sane set rather than throwing");
        Expect(!IsEquipped(legacy.Pieces[0]) && !IsEquipped(legacy.Pieces[1]),
               "...with nothing worn, which is an ordinary state and needs no sentinel");

        const auto onLegacy = Preview(legacy, Attack{Location::Body, 12, 0, true});
        Expect(onLegacy.Applied && onLegacy.FinalDamage == 12,
               "...and a legacy character simply takes the whole hit");
    }

    // ---------------------------------------------------------------- describe ----
    {
        Expect(std::string(Describe(Result::Success)) == "ok", "success describes itself");
        Expect(std::string(Describe(Result::NotEquipped)) != "?", "NotEquipped has a sentence");
        Expect(std::string(Describe(Result::CorruptArmour)) != "?", "CorruptArmour has a sentence");
        Expect(std::string(Describe(Result::Destroyed)) != "?",
               "the currently-unarmed Destroyed policy still has a sentence ready");
        Expect(std::string(Describe(static_cast<Result>(99))) == "?",
               "an unknown result does not claim to be ok");
    }

    // ---------------------------------------------------------------------------------
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
