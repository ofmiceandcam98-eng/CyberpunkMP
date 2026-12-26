// The server-owned character statistics layer.
//
// Tests the SHIPPED StatBlock.h. The rules these protect are the ones that outlive any
// individual caller: nothing is ever clamped, a failed operation leaves the block
// byte-identical, and the die is never supplied from outside.
//
// The derived-value cases are table-driven deliberately. The two formulas carry a
// provenance caveat in the header - they came from the brief and are not confirmed against
// an official source - so the thing worth pinning is that the ARITHMETIC matches the stated
// formula exactly, including the ceiling division. If the formula is later corrected, these
// tables are where the correction gets stated once.

#include <cstdio>
#include <cstdint>
#include <random>
#include <string>

#include <nlohmann/json.hpp>
#include <vector>

#include "StatBlock.h"

static int failures = 0;
static void Expect(bool c, const char* what)
{
    std::printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) ++failures;
}

using namespace Stats;

// A block with every attribute at a known, distinguishable value.
static StatBlock Made(int32_t aBody = 6, int32_t aWill = 6, int32_t aEmp = 6)
{
    StatBlock b{};
    for (size_t i = 0; i < kAttributeCount; ++i)
        b.Attributes[i] = 5;

    b.Attributes[static_cast<size_t>(Attribute::Body)] = aBody;
    b.Attributes[static_cast<size_t>(Attribute::Willpower)] = aWill;
    b.Attributes[static_cast<size_t>(Attribute::Empathy)] = aEmp;
    return b;
}

static bool Identical(const StatBlock& a, const StatBlock& b)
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

int main()
{
    // ------------------------------------------------------------ the enum contract ----
    {
        Expect(kAttributeCount == 10, "there are exactly ten attributes");
        Expect(std::string(Name(Attribute::Intelligence)) == "INT", "INT is named");
        Expect(std::string(Name(Attribute::Empathy)) == "EMP", "EMP is named");
        Expect(std::string(Name(Attribute::Count)) == "?", "Count is a bound, not a value");

        // Every attribute must have a distinct name, or logs mislabel silently.
        std::vector<std::string> names;
        for (size_t i = 0; i < kAttributeCount; ++i)
            names.push_back(Name(static_cast<Attribute>(i)));

        bool allDistinct = true;
        for (size_t i = 0; i < names.size(); ++i)
            for (size_t j = i + 1; j < names.size(); ++j)
                if (names[i] == names[j]) allDistinct = false;

        Expect(allDistinct, "all ten names are distinct");
        Expect(names[0] == "INT" && names[9] == "EMP", "name table is index-matched to the enum");
    }

    // --------------------------------------------------------------- set and adjust ----
    {
        auto b = Made();
        Expect(SetAttribute(b, Attribute::Body, 8) == Result::Success
              && Get(b, Attribute::Body) == 8, "an in-range set");

        const auto before = b;
        Expect(SetAttribute(b, Attribute::Body, kMaxAttribute + 1) == Result::OutOfRange,
              "a set above the ceiling FAILS");
        Expect(Identical(b, before), "...and leaves the block byte-identical");

        Expect(SetAttribute(b, Attribute::Body, kMinAttribute - 1) == Result::OutOfRange,
              "a set below the floor FAILS");
        Expect(Identical(b, before), "...and leaves the block byte-identical");

        Expect(SetAttribute(b, Attribute::Count, 5) == Result::UnknownAttribute,
              "setting Count is refused");
    }

    {
        auto b = Made();
        Expect(AdjustAttribute(b, Attribute::Cool, +2) == Result::Success
              && Get(b, Attribute::Cool) == 7, "an upward adjust");
        Expect(AdjustAttribute(b, Attribute::Cool, -3) == Result::Success
              && Get(b, Attribute::Cool) == 4, "a downward adjust");
        Expect(AdjustAttribute(b, Attribute::Cool, 0) == Result::InvalidDelta,
              "a zero delta is refused rather than being a silent no-op");

        // Clamping is the specific thing this layer promises not to do.
        auto c = Made();
        SetAttribute(c, Attribute::Luck, kMaxAttribute);
        const auto before = c;
        Expect(AdjustAttribute(c, Attribute::Luck, +1) == Result::OutOfRange,
              "an adjust past the ceiling FAILS rather than clamping");
        Expect(Get(c, Attribute::Luck) == kMaxAttribute && Identical(c, before),
              "...and the value is untouched, not saturated");

        SetAttribute(c, Attribute::Luck, kMinAttribute);
        Expect(AdjustAttribute(c, Attribute::Luck, -1) == Result::OutOfRange,
              "an adjust below the floor FAILS rather than clamping");
        Expect(Get(c, Attribute::Luck) == kMinAttribute, "...and the value is untouched");
    }

    { // the guard has to be on the arithmetic, not only on the result
        auto b = Made();
        Expect(AdjustAttribute(b, Attribute::Body, INT32_MAX) == Result::OutOfRange,
              "a delta of INT32_MAX is caught BEFORE it wraps");
        Expect(AdjustAttribute(b, Attribute::Body, INT32_MIN) == Result::OutOfRange,
              "a delta of INT32_MIN is caught BEFORE it wraps");
        Expect(Get(b, Attribute::Body) == 6, "...and neither moved the value");
    }

    // ------------------------------------------------------------- derived: max HP ----
    {
        // body, will, expected -- from 10 + 5 * ceil((BODY+WILL)/2)
        struct Case { int32_t body; int32_t will; int32_t hp; };
        const Case cases[] = {
            {1, 1, 15},   // ceil(2/2)=1
            {1, 2, 20},   // ceil(3/2)=2  <- the odd-sum case the integer division must round UP
            {2, 2, 20},
            {6, 6, 40},
            {7, 6, 45},   // odd sum again, higher
            {10, 10, 60},
        };

        bool allRight = true;
        for (const auto& c : cases)
        {
            const auto b = Made(c.body, c.will);
            if (MaxHitPoints(b) != c.hp)
            {
                std::printf("      body %d will %d -> %d, expected %d\n",
                            c.body, c.will, MaxHitPoints(b), c.hp);
                allRight = false;
            }
        }

        Expect(allRight, "max HP matches the stated formula across the table");

        // The rounding direction is the part most likely to be got wrong, so it is asserted
        // on its own rather than only inside the table.
        Expect(MaxHitPoints(Made(1, 2)) > MaxHitPoints(Made(1, 1)),
              "an odd BODY+WILL rounds UP, not down");
        Expect(MaxHitPoints(Made(3, 4)) == MaxHitPoints(Made(4, 3)),
              "BODY and WILL contribute symmetrically");
    }

    // ----------------------------------------------------------------- humanity ----
    {
        auto b = Made(6, 6, 7);
        Expect(MaxHumanity(b) == 70, "the humanity ceiling is EMP * 10");
        Expect(b.Humanity == -1, "a fresh block is UNINITIALISED, not zero");
        Expect(CurrentHumanity(b) == 70, "an uninitialised block reads as full");

        Expect(SpendHumanity(b, 10) == Result::Success && CurrentHumanity(b) == 60,
              "spending resolves the sentinel and debits");
        Expect(RestoreHumanity(b, 5) == Result::Success && CurrentHumanity(b) == 65,
              "restoring credits");

        const auto before = b;
        Expect(RestoreHumanity(b, 100) == Result::OutOfRange,
              "a restore past the ceiling FAILS rather than capping");
        Expect(Identical(b, before), "...and leaves the block byte-identical");

        Expect(SpendHumanity(b, 0) == Result::InvalidDelta, "spending zero is refused");
        Expect(SpendHumanity(b, -5) == Result::InvalidDelta, "spending a negative is refused");
        Expect(RestoreHumanity(b, 0) == Result::InvalidDelta, "restoring zero is refused");
    }

    { // zero is reachable and is a real state; below zero is not
        auto b = Made(6, 6, 3);
        Expect(MaxHumanity(b) == 30, "ceiling tracks a lower EMP");
        Expect(SpendHumanity(b, 30) == Result::Success && CurrentHumanity(b) == 0,
              "humanity can be spent down to exactly zero");
        Expect(SpendHumanity(b, 1) == Result::OutOfRange, "...and no further");
        Expect(CurrentHumanity(b) == 0, "...with zero preserved rather than going negative");
        Expect(RestoreHumanity(b, 30) == Result::Success && CurrentHumanity(b) == 30,
              "a full restore from zero is allowed");
    }

    { // a dropped EMP lowers the ceiling; the stored current value is NOT silently rewritten
        auto b = Made(6, 6, 8);
        SpendHumanity(b, 10);                       // 80 -> 70
        Expect(CurrentHumanity(b) == 70, "spent down from the higher ceiling");
        SetAttribute(b, Attribute::Empathy, 5);     // ceiling is now 50
        Expect(MaxHumanity(b) == 50, "the ceiling follows EMP down");
        Expect(b.Humanity == 70, "the stored current value is left alone, not clamped");
        Expect(RestoreHumanity(b, 1) == Result::OutOfRange,
              "...and a restore above the new ceiling still fails");
    }

    // -------------------------------------------------------------------- skills ----
    {
        auto b = Made();
        Expect(AddSkill(b, 101, 4) == Result::Success, "a skill can be added");
        Expect(SkillLevelOf(b, 101) == 4, "...and read back");
        Expect(SkillLevelOf(b, 999) == 0, "an absent skill reads as zero");
        Expect(AddSkill(b, 101, 2) == Result::DuplicateSkill,
              "a duplicate id is REFUSED, not appended unreachably");
        Expect(SkillLevelOf(b, 101) == 4, "...and the original is untouched");
        Expect(AddSkill(b, 0, 1) == Result::UnknownSkill, "id 0 is not a skill");
        Expect(AddSkill(b, 102, kMaxSkillLevel + 1) == Result::OutOfRange,
              "an out-of-range level is refused at entry");

        Expect(AdjustSkill(b, 101, +2) == Result::Success && SkillLevelOf(b, 101) == 6,
              "a skill can be adjusted");
        Expect(AdjustSkill(b, 777, +1) == Result::UnknownSkill,
              "adjusting an absent skill FAILS rather than creating one");
        Expect(FindSkill(b, 777) == nullptr, "...and no skill was minted");
        Expect(AdjustSkill(b, 101, 0) == Result::InvalidDelta, "a zero skill delta is refused");

        // The same widening bug AdjustAttribute had. Tested here too rather than assumed
        // fixed by proximity.
        Expect(AdjustSkill(b, 101, INT32_MAX) == Result::OutOfRange,
               "a skill delta of INT32_MAX is caught BEFORE it wraps");
        Expect(AdjustSkill(b, 101, INT32_MIN) == Result::OutOfRange,
               "a skill delta of INT32_MIN is caught BEFORE it wraps");
        Expect(SkillLevelOf(b, 101) == 6, "...and neither moved the level");
    }

    // ----------------------------------------------------------------- catalogue ----
    {
        SkillCatalogue cat;
        Expect(cat.Size() == 0, "the catalogue ships EMPTY - the mapping is supplied, not compiled in");
        Expect(cat.Define(101, Attribute::Reflexes) == Result::Success, "a skill can be defined");
        Expect(cat.Define(101, Attribute::Body) == Result::DuplicateSkill, "redefining is refused");
        Expect(cat.Define(0, Attribute::Body) == Result::UnknownSkill, "id 0 cannot be defined");
        Expect(cat.Define(102, Attribute::Count) == Result::UnknownAttribute,
              "a definition with no real attribute is refused");
        Expect(cat.Find(101) != nullptr && cat.Find(101)->Stat == Attribute::Reflexes,
              "a definition reads back");
        Expect(cat.Find(999) == nullptr, "an undefined skill is absent");
        Expect(cat.Size() == 1, "only the accepted definition was stored");
    }

    // ---------------------------------------------------------------- resolution ----
    {
        SkillCatalogue cat;
        cat.Define(101, Attribute::Reflexes);

        auto b = Made();
        SetAttribute(b, Attribute::Reflexes, 7);
        AddSkill(b, 101, 4);

        // A fixed seed makes this deterministic. The engine is injected precisely so that
        // this is possible WITHOUT an overload that accepts a roll.
        std::mt19937 engine(12345);


        Outcome o = Resolve(b, cat, Check{Attribute::Reflexes, 101, 0, 10}, engine);
        Expect(o.Resolved, "a well-formed check resolves");
        Expect(o.Stat == 7 && o.Skill == 4, "stat and skill are both read into the total");
        Expect(o.Roll >= 1 && o.Roll <= 10, "the die is a d10");
        Expect(o.Total == o.Stat + o.Skill + o.Modifier + o.Roll
              + (o.CriticalSuccess ? o.CriticalRoll : 0)
              - (o.CriticalFailure ? o.CriticalRoll : 0),
              "the reported total is the sum of its reported parts");
        Expect(o.Margin == o.Total - o.DifficultyValue, "the margin is total minus DV");

        // A raw attribute check is legitimate; an unknown skill id is not.
        Outcome raw = Resolve(b, cat, Check{Attribute::Body, 0, 0, 5}, engine);
        Expect(raw.Resolved && raw.Skill == 0, "skill id 0 is a raw attribute check");

        Outcome bad = Resolve(b, cat, Check{Attribute::Body, 555, 0, 5}, engine);
        Expect(!bad.Resolved && bad.Error == Result::UnknownSkill,
              "an unknown skill id is REFUSED, not silently treated as a raw check");

        Outcome noStat = Resolve(b, cat, Check{Attribute::Count, 0, 0, 5}, engine);
        Expect(!noStat.Resolved && noStat.Error == Result::UnknownAttribute,
              "a check against Count is refused");
    }

    { // the tie rule, asserted directly rather than hoped for
        SkillCatalogue cat;
        auto b = Made();
        for (size_t i = 0; i < kAttributeCount; ++i) b.Attributes[i] = 5;

        // Find a seed whose first roll is known, then build a DV equal to the exact total.
        bool tieChecked = false;
        for (uint32_t seed = 0; seed < 200 && !tieChecked; ++seed)
        {
            std::mt19937 probe(seed);
            const auto roll = RollD10(probe);
            if (roll == kCriticalHigh || roll == kCriticalLow)
                continue;  // crits add a second die; this case is about the plain comparison

            std::mt19937 engine(seed);
            const auto total = 5 + roll;
            Outcome tie = Resolve(b, cat, Check{Attribute::Body, 0, 0, total}, engine);
            Expect(tie.Resolved && tie.Total == total, "a tie case was constructed");
            Expect(!tie.Succeeded, "a TIE goes to the difficulty - the total must EXCEED it");
            Expect(tie.Margin == 0, "...and the margin at a tie is exactly zero");

            // A FRESH engine on the same seed: the one above has advanced, so reusing it
            // would roll a different die and make the comparison below accidental.
            std::mt19937 again(seed);
            Outcome over = Resolve(b, cat, Check{Attribute::Body, 0, 0, total - 1}, again);
            Expect(over.Succeeded && over.Margin == 1, "one above the DV succeeds");
            tieChecked = true;
        }

        Expect(tieChecked, "a non-critical seed was found to test the tie rule");
    }

    { // criticals: both directions must actually occur and must move the total
        SkillCatalogue cat;
        auto b = Made();

        bool sawHigh = false, sawLow = false, highAdds = false, lowSubtracts = false;

        for (uint32_t seed = 0; seed < 4000 && !(sawHigh && sawLow); ++seed)
        {
            std::mt19937 engine(seed);
            Outcome o = Resolve(b, cat, Check{Attribute::Body, 0, 0, 0}, engine);

            if (o.CriticalSuccess && !sawHigh)
            {
                sawHigh = true;
                highAdds = o.Roll == kCriticalHigh
                           && o.CriticalRoll >= 1 && o.CriticalRoll <= 10
                           && o.Total == o.Stat + o.Roll + o.CriticalRoll;
            }

            if (o.CriticalFailure && !sawLow)
            {
                sawLow = true;
                lowSubtracts = o.Roll == kCriticalLow
                               && o.CriticalRoll >= 1 && o.CriticalRoll <= 10
                               && o.Total == o.Stat + o.Roll - o.CriticalRoll;
            }
        }

        Expect(sawHigh, "a natural 10 occurs within a reasonable number of seeds");
        Expect(highAdds, "a natural 10 rolls again and ADDS");
        Expect(sawLow, "a natural 1 occurs within a reasonable number of seeds");
        Expect(lowSubtracts, "a natural 1 rolls again and SUBTRACTS");
    }

    { // the die is bounded, and the follow-up die does not cascade
        std::mt19937 engine(777);
        bool bounded = true;
        for (int i = 0; i < 20000; ++i)
        {
            const auto r = RollD10(engine);
            if (r < 1 || r > 10) bounded = false;
        }
        Expect(bounded, "20000 rolls all landed within 1..10");

        SkillCatalogue cat;
        auto b = Made();
        bool noCascade = true;
        for (uint32_t seed = 0; seed < 3000; ++seed)
        {
            std::mt19937 e(seed);
            Outcome o = Resolve(b, cat, Check{Attribute::Body, 0, 0, 0}, e);

            // Exactly one follow-up die at most, and never one without a crit to justify it.
            if (!o.CriticalSuccess && !o.CriticalFailure && o.CriticalRoll != 0) noCascade = false;
            if (o.CriticalSuccess && o.CriticalFailure) noCascade = false;
            if (o.CriticalRoll > 10) noCascade = false;
        }
        Expect(noCascade, "criticals do not cascade and cannot both fire");
    }

    { // determinism: the same seed must give the same answer, or nothing above is meaningful
        SkillCatalogue cat;
        cat.Define(101, Attribute::Reflexes);
        auto b = Made();
        AddSkill(b, 101, 3);

        std::mt19937 a(42), c(42);
        Outcome first = Resolve(b, cat, Check{Attribute::Reflexes, 101, 2, 12}, a);
        Outcome second = Resolve(b, cat, Check{Attribute::Reflexes, 101, 2, 12}, c);

        Expect(first.Roll == second.Roll && first.Total == second.Total
              && first.Succeeded == second.Succeeded,
              "the same seed resolves identically");
        Expect(first.Modifier == 2, "the caller's summed modifier is carried through");
    }

    // ------------------------------------------------------- created or not ----
    {
        StatBlock fresh{};
        Expect(!IsInitialised(fresh),
               "a DEFAULT block is not a created character - this is the legacy-save state");
        Expect(MaxHitPoints(fresh) == 10,
               "...and the derived HP on it is a confident WRONG answer, which is why the "
               "predicate exists rather than a non-zero check");

        auto made = Made();
        Expect(IsInitialised(made), "a fully-populated block IS a created character");

        // A half-written sheet is the dangerous case: plausible, and not a character.
        auto half = Made();
        half.Attributes[static_cast<size_t>(Attribute::Luck)] = 0;
        Expect(!IsInitialised(half), "a block with ONE attribute unset is not a character");

        auto over = Made();
        over.Attributes[static_cast<size_t>(Attribute::Cool)] = kMaxAttribute + 5;
        Expect(!IsInitialised(over), "a block with an out-of-range attribute is not a character");
    }

    // ------------------------------------------------------------------ SetAll ----
    {
        StatBlock b{};
        std::array<int32_t, kAttributeCount> good{};
        for (size_t i = 0; i < kAttributeCount; ++i) good[i] = 4;

        Expect(SetAll(b, good) == Result::Success && IsInitialised(b),
               "SetAll creates a whole character at once");
        Expect(Get(b, Attribute::Body) == 4 && Get(b, Attribute::Empathy) == 4,
               "...and every attribute took the value");

        auto bad = good;
        bad[static_cast<size_t>(Attribute::Empathy)] = kMaxAttribute + 1;
        const auto before = b;
        Expect(SetAll(b, bad) == Result::OutOfRange,
               "SetAll with ONE bad value fails the whole call");
        Expect(Identical(b, before),
               "...and writes NOTHING - no half-written sheet");
    }

    // ------------------------------------------------------------- persistence ----
    {
        auto b = Made(7, 5, 8);
        AddSkill(b, 101, 4);
        AddSkill(b, 202, 2);
        SpendHumanity(b, 15);

        const nlohmann::json j = b;
        const auto back = j.get<StatBlock>();

        Expect(Identical(b, back), "a block survives a json round trip byte-identical");
        Expect(back.Humanity == b.Humanity, "...including a spent humanity value");
        Expect(SkillLevelOf(back, 101) == 4 && SkillLevelOf(back, 202) == 2,
               "...and every skill");
        Expect(MaxHitPoints(back) == MaxHitPoints(b), "...so the derived values agree");

        // The uninitialised sentinel must survive too, or a legacy character silently
        // becomes one with zero humanity instead of one who was never created.
        StatBlock fresh{};
        const nlohmann::json fj = fresh;
        const auto freshBack = fj.get<StatBlock>();
        Expect(freshBack.Humanity == -1, "the uninitialised humanity sentinel round-trips");
        Expect(!IsInitialised(freshBack), "...and an uncreated block stays uncreated");

        // The whole point of WITH_DEFAULT: a record written before this field existed.
        const nlohmann::json empty = nlohmann::json::object();
        const auto legacy = empty.get<StatBlock>();
        Expect(!IsInitialised(legacy),
               "an EMPTY json object loads as an uncreated block rather than throwing");
        Expect(legacy.Humanity == -1, "...with the sentinel intact");
        Expect(legacy.Skills.empty(), "...and no skills");
    }

    // ---------------------------------------------------------------------------------
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
