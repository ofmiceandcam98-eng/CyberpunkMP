// The server-authoritative progression layer: improvement points, skill advancement, and
// the anti-grind cap.
//
// Tests the SHIPPED Progression.h against the REAL StatBlock.h - no miniature model of
// either. The rules these protect are the ones that outlive any individual caller:
//
//   - nothing is ever clamped; a refusal leaves BOTH the ledger and the stat block
//     byte-identical, in whichever order the two halves fail;
//   - the anti-grind cap bounds one source without touching another, and its window is
//     driven entirely by caller-supplied timestamps, so this file never calls a clock;
//   - the skill ceiling is StatBlock's and is never restated in the progression layer, so a
//     raise past it is refused by StatBlock and the points stay where they were;
//   - the cost table ships EMPTY, because a rank price is balance data and rulebook-adjacent
//     content, and an engine that contains one is shipping both.
//
// The overflow cases are not padding. StatBlock found real undefined behaviour by passing
// INT32_MIN rather than "a big number" - negating it is not representable - so the same
// shape is used here on the rank count, and the int64 ledger ceilings are driven to their
// exact boundary rather than near it.

#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Progression.h"

static int failures = 0;
static void Expect(bool c, const char* what)
{
    std::printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) ++failures;
}

using namespace Progression;

// ---------------------------------------------------------------------------- helpers ----

static Stats::StatBlock MadeBlock()
{
    Stats::StatBlock b{};
    for (size_t i = 0; i < Stats::kAttributeCount; ++i)
        b.Attributes[i] = 5;

    return b;
}

static bool Identical(const Advancement& a, const Advancement& b)
{
    if (a.Points != b.Points) return false;
    if (a.LifetimeAwarded != b.LifetimeAwarded) return false;
    if (a.LifetimeSpent != b.LifetimeSpent) return false;
    if (a.Windows.size() != b.Windows.size()) return false;

    for (size_t i = 0; i < a.Windows.size(); ++i)
    {
        if (a.Windows[i].SourceId != b.Windows[i].SourceId) return false;
        if (a.Windows[i].WindowStart != b.Windows[i].WindowStart) return false;
        if (a.Windows[i].Earned != b.Windows[i].Earned) return false;
    }

    return true;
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

// A flat curve, supplied the way an operator would supply one: a wildcard entry per level.
// The NUMBERS ARE THE TEST'S OWN and are not a ruleset - they are 10 per rank because that
// makes every sum in this file checkable by eye.
static AdvancementCosts FlatCurve(int64_t aPerRank = 10, int32_t aTopLevel = Stats::kMaxSkillLevel)
{
    AdvancementCosts costs;
    for (int32_t level = Stats::kMinSkillLevel; level < aTopLevel; ++level)
        costs.Define(0, level, aPerRank);

    return costs;
}

static const int64_t kT0 = 1000000;   // an arbitrary, fixed "now" - never a real clock

int main()
{
    // ------------------------------------------------------------- the enum contract ----
    {
        Expect(kSourceCount == 8, "there are exactly eight award sources");
        Expect(IsKnown(Source::Contract) && IsKnown(Source::Administrative),
               "the first and last real sources are known");
        Expect(!IsKnown(Source::Count), "Count is a bound, not a value");
        Expect(std::string(Name(Source::Count)) == "?", "...and names as one");
        Expect(static_cast<uint8_t>(Source::Contract) == 0,
               "Contract is id 0 - the stored ids are part of the format, DO NOT REORDER");

        std::vector<std::string> names;
        for (size_t i = 0; i < kSourceCount; ++i)
            names.push_back(Name(static_cast<Source>(i)));

        bool allDistinct = true, allNamed = true;
        for (size_t i = 0; i < names.size(); ++i)
        {
            if (names[i] == "?" || names[i].empty()) allNamed = false;
            for (size_t j = i + 1; j < names.size(); ++j)
                if (names[i] == names[j]) allDistinct = false;
        }

        Expect(allNamed, "every source has a real name - no unhandled enumerator");
        Expect(allDistinct, "all eight names are distinct");
        Expect(std::string(Describe(Result::Success)) == "ok", "Success describes as ok");
        Expect(std::string(Describe(Result::SourceCapped)).find("allowance") != std::string::npos,
               "SourceCapped says WHY in words a player can be shown");
    }

    // --------------------------------------------------------------- a fresh ledger ----
    {
        Advancement l{};
        Expect(l.Points == 0 && l.LifetimeAwarded == 0 && l.LifetimeSpent == 0,
               "a fresh ledger is all zeroes");
        Expect(l.Windows.empty(), "...with no windows");
        Expect(IsSane(l), "...and all zeroes is a SANE ledger, unlike StatBlock's all-zero case");
        Expect(IsBalanced(l), "...and a balanced one");

        Advancement negative{};
        negative.Points = -1;
        Expect(!IsSane(negative), "a negative balance is not a ledger this layer could build");

        Advancement huge{};
        huge.Points = kMaxPoints + 1;
        Expect(!IsSane(huge), "a balance past the ceiling is not either");

        Advancement badWindow{};
        badWindow.Windows.push_back({0, kT0, -5});
        Expect(!IsSane(badWindow), "a negative window total is not either");
    }

    // ---------------------------------------------------------------- the policy ----
    {
        GrindPolicy p{};
        Expect(p.WindowSeconds == kDefaultWindowSeconds, "the window defaults to one hour");
        Expect(p.Caps.empty() && !IsConfigured(p),
               "the policy ships with NO caps - the limiter is off until an operator says otherwise");
        Expect(IsValid(p), "...and an unconfigured policy is still a valid one");
        Expect(CapFor(p, Source::Contract) == kUncapped, "an unmentioned source is uncapped");

        Expect(SetCap(p, Source::Contract, 40) == Result::Success, "a cap can be set");
        Expect(CapFor(p, Source::Contract) == 40, "...and reads back");
        Expect(IsConfigured(p), "...and the policy now counts as configured");
        Expect(SetCap(p, Source::Contract, 50) == Result::DuplicateCap,
               "setting the same source twice is REFUSED, not silently resolved first-match");
        Expect(CapFor(p, Source::Contract) == 40, "...and the original stands");
        Expect(SetCap(p, Source::Count, 10) == Result::UnknownSource, "Count cannot be capped");
        Expect(SetCap(p, Source::Crafting, -2) == Result::InvalidAmount,
               "only -1 means uncapped; other negatives are a typo");
        Expect(SetCap(p, Source::Crafting, kMaxPoints + 1) == Result::InvalidAmount,
               "a cap above the point ceiling is refused");
        Expect(SetCap(p, Source::Crafting, 0) == Result::Success,
               "a cap of ZERO is legal and means this source earns nothing");

        GrindPolicy noWindow{};
        noWindow.WindowSeconds = 0;
        Expect(!IsValid(noWindow),
               "a zero-length window is refused - it would silently disable the limiter");

        GrindPolicy dupe{};
        dupe.Caps.push_back({0, 10});
        dupe.Caps.push_back({0, 20});
        Expect(!IsValid(dupe), "a hand-edited policy with two caps for one source is refused");

        GrindPolicy badSource{};
        badSource.Caps.push_back({static_cast<uint8_t>(kSourceCount), 10});
        Expect(!IsValid(badSource), "a cap for a source id this build does not know is refused");
    }

    // ------------------------------------------------------------ award arithmetic ----
    {
        GrindPolicy p{};
        Advancement l{};

        Expect(AwardPoints(l, p, Source::Contract, 25, kT0) == Result::Success,
               "points can be awarded");
        Expect(l.Points == 25 && l.LifetimeAwarded == 25 && l.LifetimeSpent == 0,
               "...and land in the balance and the lifetime total");
        Expect(IsBalanced(l), "...leaving the ledger balanced");
        Expect(l.Windows.size() == 1 && l.Windows[0].Earned == 25
               && l.Windows[0].WindowStart == kT0,
               "...and a window opened at the SUPPLIED timestamp");

        Expect(AwardPoints(l, p, Source::Contract, 15, kT0 + 5) == Result::Success
               && l.Points == 40 && l.Windows[0].Earned == 40,
               "a second award inside the window accumulates");
        Expect(l.Windows[0].WindowStart == kT0,
               "...and does NOT slide the window start forward");

        const auto before = l;
        Expect(AwardPoints(l, p, Source::Contract, 0, kT0) == Result::InvalidAmount,
               "awarding zero is refused rather than being a silent no-op");
        Expect(AwardPoints(l, p, Source::Contract, -5, kT0) == Result::InvalidAmount,
               "awarding a negative is refused");
        Expect(AwardPoints(l, p, Source::Count, 5, kT0) == Result::UnknownSource,
               "awarding from Count is refused");
        Expect(Identical(l, before), "...and none of the three touched the ledger");

        GrindPolicy broken{};
        broken.WindowSeconds = -1;
        Expect(AwardPoints(l, broken, Source::Contract, 5, kT0) == Result::InvalidPolicy,
               "an unusable policy refuses the award rather than being ignored");
        Expect(Identical(l, before), "...and changes nothing");

        Advancement corrupt{};
        corrupt.Points = -10;
        const auto corruptBefore = corrupt;
        Expect(AwardPoints(corrupt, p, Source::Contract, 5, kT0) == Result::CorruptLedger,
               "a corrupt ledger is refused rather than built on");
        Expect(Identical(corrupt, corruptBefore), "...and left exactly as found");
    }

    // ------------------------------------------------- spending points on their own ----
    {
        GrindPolicy p{};
        Advancement l{};
        AwardPoints(l, p, Source::Contract, 100, kT0);

        Expect(SpendPoints(l, 30) == Result::Success && l.Points == 70 && l.LifetimeSpent == 30,
               "points can be spent");
        Expect(l.LifetimeAwarded == 100, "...without touching what was ever awarded");
        Expect(IsBalanced(l), "...and the ledger stays balanced");

        const auto before = l;
        Expect(SpendPoints(l, 71) == Result::InsufficientPoints,
               "spending MORE than is held is REFUSED, not clamped to the balance");
        Expect(Identical(l, before), "...and leaves the ledger byte-identical");
        Expect(l.Points == 70, "...with the balance intact rather than zeroed");

        Expect(SpendPoints(l, 0) == Result::InvalidAmount, "spending zero is refused");
        Expect(SpendPoints(l, -1) == Result::InvalidAmount, "spending a negative is refused");
        Expect(Identical(l, before), "...and neither moved anything");

        Expect(SpendPoints(l, 70) == Result::Success && l.Points == 0,
               "the balance can be spent down to exactly zero");
        Expect(SpendPoints(l, 1) == Result::InsufficientPoints, "...and no further");
        Expect(l.Points == 0, "...staying at zero rather than going negative");
    }

    // ------------------------------------------------------- ANTI-GRIND: the cap ----
    {
        GrindPolicy p{};
        SetCap(p, Source::Contract, 40);
        SetCap(p, Source::Roleplay, 25);
        // Investigation deliberately left out of the policy: uncapped.

        Advancement l{};
        Expect(AwardPoints(l, p, Source::Contract, 40, kT0) == Result::Success,
               "a source can be earned up to exactly its cap");

        const auto atCap = l;
        Expect(AwardPoints(l, p, Source::Contract, 1, kT0 + 1) == Result::SourceCapped,
               "one point past the cap is REFUSED - a grind does not pay");
        Expect(Identical(l, atCap), "...and the refusal changes nothing at all");

        Expect(AwardPoints(l, p, Source::Contract, 500, kT0 + 2) == Result::SourceCapped,
               "and a large award into an exhausted allowance is refused, not truncated to zero");
        Expect(Identical(l, atCap), "...also changing nothing");

        // The whole point of a PER-SOURCE cap: go and do something else.
        Expect(AwardPoints(l, p, Source::Roleplay, 25, kT0 + 3) == Result::Success,
               "a DIFFERENT capped source is completely unaffected by the first one's cap");
        Expect(l.Points == 65, "...and its points land in full");
        Expect(AwardPoints(l, p, Source::Investigation, 900, kT0 + 4) == Result::Success,
               "a source the policy does not mention is uncapped");
        Expect(l.Points == 965, "...and pays in full");

        Expect(l.Windows.size() == 3, "one window per source that has been used, and no more");

        // A cap of zero really does mean zero.
        GrindPolicy zero{};
        SetCap(zero, Source::Crafting, 0);
        Advancement z{};
        Expect(AwardPoints(z, zero, Source::Crafting, 1, kT0) == Result::SourceCapped,
               "a cap of zero refuses every award from that source");
        Expect(z.Windows.empty(),
               "...without even opening a window - a refused award writes NOTHING");
    }

    // ------------------------------------------- ANTI-GRIND: the window expiring ----
    {
        GrindPolicy p{};
        SetCap(p, Source::Contract, 40);
        const auto window = p.WindowSeconds;

        Advancement l{};
        AwardPoints(l, p, Source::Contract, 40, kT0);

        Expect(AwardPoints(l, p, Source::Contract, 1, kT0 + window - 1) == Result::SourceCapped,
               "one second before the window lapses, the allowance is still exhausted");
        Expect(AwardPoints(l, p, Source::Contract, 40, kT0 + window) == Result::Success,
               "at exactly one window, the allowance is fresh again");
        Expect(l.Points == 80, "...and a full second window's worth was earned");
        Expect(l.Windows[0].WindowStart == kT0 + window,
               "...with the window restarted at the award that reopened it, not clock-aligned");
        Expect(l.Windows[0].Earned == 40, "...and the counter reset rather than accumulating");

        Expect(EarnedInWindow(l, p, Source::Contract, kT0 + window + window) == 0,
               "a lapsed window READS as zero");
        Expect(l.Windows[0].Earned == 40,
               "...without the read rewriting it - asking must not change the answer");

        // A clock that steps backwards must not hand out a fresh allowance.
        Expect(AwardPoints(l, p, Source::Contract, 1, kT0 - 100000) == Result::SourceCapped,
               "a BACKWARDS timestamp does not reset the window");
        Expect(WindowElapsed(kT0, kT0 - 1, window) == false,
               "...because an earlier 'now' never counts as elapsed");
        Expect(WindowElapsed(INT64_MIN, INT64_MAX, window),
               "...and the elapsed test survives the widest possible pair without wrapping");
        Expect(WindowElapsed(0, 10, 0) == false, "a zero-length window never reports elapsed");
    }

    // ------------------------------------------------- ANTI-GRIND: Grantable agrees ----
    {
        GrindPolicy p{};
        SetCap(p, Source::Contract, 40);

        Advancement l{};
        AwardPoints(l, p, Source::Contract, 30, kT0);

        Expect(Grantable(l, p, Source::Contract, 25, kT0) == 10,
               "Grantable reports the remaining allowance, not the amount asked for");
        Expect(Grantable(l, p, Source::Contract, 5, kT0) == 5,
               "...and reports the amount asked for when it fits");
        Expect(Grantable(l, p, Source::Contract, 25, kT0 + p.WindowSeconds) == 25,
               "...and sees a lapsed window as a fresh allowance");

        // The contract between the preview and the thing it previews.
        bool agrees = true;
        for (int64_t ask = 1; ask <= 30; ++ask)
        {
            Advancement probe = l;
            const auto allowed = Grantable(probe, p, Source::Contract, ask, kT0);

            if (allowed > 0)
            {
                Advancement exact = l;
                if (AwardPoints(exact, p, Source::Contract, allowed, kT0) != Result::Success)
                    agrees = false;
            }

            if (allowed < ask)
            {
                Advancement over = l;
                if (AwardPoints(over, p, Source::Contract, allowed + 1, kT0) == Result::Success)
                    agrees = false;
            }
        }

        Expect(agrees, "an award of exactly Grantable always succeeds, and one more never does");

        Advancement full{};
        AwardPoints(full, p, Source::Contract, 40, kT0);
        Expect(Grantable(full, p, Source::Contract, 10, kT0) == 0,
               "an exhausted allowance grants nothing");
        Expect(Grantable(full, p, Source::Count, 10, kT0) == 0, "Count grants nothing");
        Expect(Grantable(full, p, Source::Contract, 0, kT0) == 0, "asking for zero grants zero");
    }

    // ----------------------------------------------------------- the cost table ----
    {
        AdvancementCosts costs;
        Expect(costs.Size() == 0,
               "the cost table ships EMPTY - a rank price is balance data and is SUPPLIED");
        Expect(costs.Find(0, 0) == nullptr, "...so nothing is priced");

        Expect(costs.Define(0, 0, 10) == Result::Success, "a wildcard price can be defined");
        Expect(costs.Define(0, 0, 20) == Result::DuplicateCost, "redefining it is refused");
        Expect(*costs.Find(0, 0) == 10, "...and the original stands");
        Expect(costs.Define(0, -1, 10) == Result::InvalidAmount,
               "a level below StatBlock's floor cannot be priced");
        Expect(costs.Define(0, 1, 0) == Result::InvalidAmount, "a FREE rank is not a price");
        Expect(costs.Define(0, 1, -5) == Result::InvalidAmount,
               "a NEGATIVE price is refused - a table that pays you is a table that mints points");

        Expect(costs.Define(501, 0, 99) == Result::Success, "a per-skill override can be defined");
        Expect(*costs.Find(501, 0) == 99, "...and wins over the wildcard at that level");
        Expect(*costs.Find(502, 0) == 10, "...while every other skill still gets the wildcard");

        // The override is per LEVEL, so a skill with an override at one level still falls
        // back to the wildcard at the levels it does not override. That is what makes a
        // short operator file possible: one curve, plus the few exceptions.
        Expect(costs.Define(0, 1, 20) == Result::Success, "the wildcard curve can be extended");
        Expect(*costs.Find(501, 1) == 20,
               "an overridden skill still takes the wildcard at a level it does not override");
        Expect(costs.Find(501, 7) == nullptr,
               "and a level neither of them prices is unpriced - never guessed");
        Expect(costs.Entries().size() == costs.Size(), "the loader can read back what it loaded");
    }

    // ------------------------------------------------------------------ quoting ----
    {
        const auto costs = FlatCurve(10);
        auto b = MadeBlock();
        Stats::AddSkill(b, 101, 3);

        const auto one = QuoteRaise(costs, b, 101, 1);
        Expect(one.Known && one.Total == 10 && one.FromLevel == 3 && one.ToLevel == 4,
               "a one-rank quote prices the level being LEFT");

        const auto three = QuoteRaise(costs, b, 101, 3);
        Expect(three.Known && three.Total == 30 && three.ToLevel == 6,
               "a multi-rank quote sums each rank's own price");

        const auto absent = QuoteRaise(costs, b, 999, 1);
        Expect(!absent.Known && absent.Error == Result::UnknownSkill,
               "quoting a skill the character does not have FAILS - this layer never mints one");

        AdvancementCosts empty;
        const auto unpriced = QuoteRaise(empty, b, 101, 1);
        Expect(!unpriced.Known && unpriced.Error == Result::NoCostDefined,
               "an empty table prices nothing, loudly");

        Expect(QuoteRaise(costs, b, 101, 0).Error == Result::InvalidAmount,
               "a zero-rank quote is refused");
        Expect(QuoteRaise(costs, b, 101, -3).Error == Result::InvalidAmount,
               "a negative-rank quote is refused");

        // The loop is bounded by the DATA. The flat curve prices levels 0..9, so a quote for
        // INT32_MAX ranks from level 3 runs seven times and stops - it does not hang.
        const auto absurd = QuoteRaise(costs, b, 101, INT32_MAX);
        Expect(!absurd.Known && absurd.Error == Result::NoCostDefined,
               "INT32_MAX ranks terminates at the first unpriced level rather than looping");

        const auto negatives = QuoteRaise(costs, b, 101, INT32_MIN);
        Expect(!negatives.Known && negatives.Error == Result::InvalidAmount,
               "INT32_MIN ranks is refused BEFORE anything negates it");

        // The running total is int64 and the sum is CHECKED rather than assumed, but the
        // first line of defence is that Define will not store a price large enough to make
        // the sum interesting. Both halves are asserted: the table refuses the absurd
        // price, and a pair of prices at the largest value it WILL accept still sums
        // without wrapping to a negative - a wrapped total would read as a free raise.
        AdvancementCosts enormous;
        const int64_t half = std::numeric_limits<int64_t>::max() / 2 + 1;
        Expect(enormous.Define(0, 3, half) == Result::InvalidAmount,
               "a price above the lifetime ceiling cannot even be defined");

        AdvancementCosts big;
        big.Define(0, 3, kMaxLifetimePoints);
        big.Define(0, 4, kMaxLifetimePoints);
        const auto summed = QuoteRaise(big, b, 101, 2);
        Expect(summed.Known && summed.Total == 2 * kMaxLifetimePoints,
               "two ceiling-priced ranks still sum inside an int64");
        Expect(summed.Total > 0, "...without wrapping to a negative, which would read as free");
    }

    // -------------------------------------------------------- buying a rank ----
    {
        const auto costs = FlatCurve(10);
        GrindPolicy p{};
        Advancement l{};
        AwardPoints(l, p, Source::Training, 100, kT0);

        auto b = MadeBlock();
        Stats::AddSkill(b, 101, 2);

        const auto r = RaiseSkill(l, b, costs, 101, 1);
        Expect(r.Applied && r.Error == Result::Success, "a rank can be bought");
        Expect(Stats::SkillLevelOf(b, 101) == 3, "...and the skill went up by exactly one");
        Expect(l.Points == 90 && l.LifetimeSpent == 10, "...and exactly the price was debited");
        Expect(r.Cost == 10 && r.FromLevel == 2 && r.ToLevel == 3,
               "...with a receipt saying what it cost and where it moved");
        Expect(r.PointsBefore == 100 && r.PointsAfter == 90,
               "...and what the balance was either side");
        Expect(IsBalanced(l), "...leaving the ledger balanced");

        const auto multi = RaiseSkill(l, b, costs, 101, 3);
        Expect(multi.Applied && Stats::SkillLevelOf(b, 101) == 6 && l.Points == 60,
               "several ranks can be bought in one atomic call");
    }

    // ------------------------- A FAILED RAISE SPENDS NO IP - ordering one: the skill ----
    {
        // The SKILL half refuses first. StatBlock owns the ceiling and this layer never
        // restates it, so the refusal comes back from StatBlock and the points are untouched.
        const auto costs = FlatCurve(10);
        GrindPolicy p{};
        Advancement l{};
        AwardPoints(l, p, Source::Training, 1000, kT0);

        auto b = MadeBlock();
        Stats::AddSkill(b, 101, Stats::kMaxSkillLevel);

        const auto ledgerBefore = l;
        const auto blockBefore = b;

        const auto r = RaiseSkill(l, b, costs, 101, 1);
        Expect(!r.Applied && r.Error == Result::SkillRefused,
               "raising past the skill ceiling FAILS rather than clamping");
        Expect(r.SkillError == Stats::Result::OutOfRange,
               "...and StatBlock's own reason is passed through unedited");
        Expect(Identical(l, ledgerBefore), "...the LEDGER is byte-identical - no IP was spent");
        Expect(Identical(b, blockBefore), "...and the STAT BLOCK is byte-identical too");
        Expect(r.PointsBefore == r.PointsAfter, "...and the receipt says the balance did not move");

        // Same thing from below the ceiling, with enough ranks to overshoot it. The cost
        // table prices those levels, so the quote succeeds and StatBlock is what refuses.
        AdvancementCosts tall;
        for (int32_t level = 0; level < 25; ++level)
            tall.Define(0, level, 1);

        auto c = MadeBlock();
        Stats::AddSkill(c, 202, 0);
        Advancement l2{};
        AwardPoints(l2, p, Source::Training, 1000, kT0);
        const auto l2Before = l2;
        const auto cBefore = c;

        const auto over = RaiseSkill(l2, c, tall, 202, 20);
        Expect(!over.Applied && over.Error == Result::SkillRefused
               && over.SkillError == Stats::Result::OutOfRange,
               "a priced, affordable raise THROUGH the ceiling is still refused by StatBlock");
        Expect(Identical(l2, l2Before) && Identical(c, cBefore),
               "...and neither the ledger nor the block moved");
        Expect(Stats::SkillLevelOf(c, 202) == 0,
               "...the skill in particular did not creep up to the ceiling");

        // An unknown skill, and an unpriced one, also leave everything alone.
        const auto unknown = RaiseSkill(l2, c, tall, 777, 1);
        Expect(unknown.Error == Result::UnknownSkill && Identical(l2, l2Before)
               && Identical(c, cBefore),
               "raising a skill the character does not have changes nothing and mints nothing");

        AdvancementCosts none;
        const auto unpriced = RaiseSkill(l2, c, none, 202, 1);
        Expect(unpriced.Error == Result::NoCostDefined && Identical(l2, l2Before)
               && Identical(c, cBefore),
               "an unpriced rank changes nothing");

        // THE DISTINCTION, asserted directly because it is the whole reason RaiseSkill
        // probes StatBlock instead of giving up at the quote.
        //
        // An operator prices every rank up to the ceiling and no further, so "there is no
        // price for this rank" covers two completely different situations: the character
        // is maxed, or the file is wrong. Both reach the cost table the same way and only
        // one of them is anybody's fault, so the two must not report the same error.
        const auto curve = FlatCurve(10);          // prices levels 0..9 - a sane file

        auto maxed = MadeBlock();
        Stats::AddSkill(maxed, 606, Stats::kMaxSkillLevel);
        auto room = MadeBlock();
        Stats::AddSkill(room, 606, 2);

        Advancement rich{};
        rich.Points = 1000;
        rich.LifetimeAwarded = 1000;

        const auto atCeiling = RaiseSkill(rich, maxed, curve, 606, 1);
        const auto justUnpriced = RaiseSkill(rich, room, FlatCurve(10, 2), 606, 1);

        Expect(atCeiling.Error == Result::SkillRefused
               && atCeiling.SkillError == Stats::Result::OutOfRange,
               "a MAXED skill reports the ceiling, not a missing price");
        Expect(justUnpriced.Error == Result::NoCostDefined,
               "...while a rank nobody priced still reports the missing price");
        Expect(Stats::SkillLevelOf(maxed, 606) == Stats::kMaxSkillLevel
               && Stats::SkillLevelOf(room, 606) == 2,
               "...and the probe that tells them apart leaves both skills exactly as found");
        Expect(rich.Points == 1000, "...with no points spent by either");
    }

    // ---------------------- A FAILED RAISE SPENDS NO IP - ordering two: the ledger ----
    {
        // The LEDGER half refuses. The skill must not move, including when the refusal
        // happens AFTER the raise has already been applied and has to be undone.
        const auto costs = FlatCurve(10);
        GrindPolicy p{};

        // (a) the ordinary case: cannot afford it. Caught before anything is touched.
        Advancement poor{};
        AwardPoints(poor, p, Source::Training, 9, kT0);

        auto b = MadeBlock();
        Stats::AddSkill(b, 101, 2);

        const auto poorBefore = poor;
        const auto blockBefore = b;

        const auto r = RaiseSkill(poor, b, costs, 101, 1);
        Expect(!r.Applied && r.Error == Result::InsufficientPoints,
               "a raise that cannot be afforded FAILS rather than buying a cheaper one");
        Expect(Identical(b, blockBefore), "...the STAT BLOCK is byte-identical - the skill did not move");
        Expect(Identical(poor, poorBefore), "...and the LEDGER is byte-identical");
        Expect(Stats::SkillLevelOf(b, 101) == 2, "...the skill in particular is untouched");
        Expect(r.Cost == 10, "...and the receipt still says what it would have cost");

        // (b) the UNDO path: affordable, the skill raise succeeds, and the debit still
        // refuses. Reached through SpendPoints' lifetime ceiling, which affordability
        // deliberately does not restate. This is the branch that proves the raise is
        // reversed rather than left applied.
        Advancement exhausted{};
        exhausted.Points = 1000;
        exhausted.LifetimeAwarded = kMaxLifetimePoints;
        exhausted.LifetimeSpent = kMaxLifetimePoints;
        Expect(IsSane(exhausted), "the exhausted-lifetime ledger is still a SANE ledger");

        auto c = MadeBlock();
        Stats::AddSkill(c, 303, 2);
        const auto exhaustedBefore = exhausted;
        const auto cBefore = c;

        const auto undone = RaiseSkill(exhausted, c, costs, 303, 1);
        Expect(!undone.Applied && undone.Error == Result::Overflow,
               "a debit the ledger refuses fails the whole raise");
        Expect(Stats::SkillLevelOf(c, 303) == 2,
               "...and the skill is put BACK - it does not keep a rank it did not pay for");
        Expect(Identical(c, cBefore), "...leaving the stat block byte-identical");
        Expect(Identical(exhausted, exhaustedBefore), "...and the ledger byte-identical");

        // (c) a corrupt ledger refuses before anything is touched.
        Advancement corrupt{};
        corrupt.Points = -5;
        auto d = MadeBlock();
        Stats::AddSkill(d, 404, 2);
        const auto dBefore = d;
        const auto corruptBefore = corrupt;

        const auto refused = RaiseSkill(corrupt, d, costs, 404, 1);
        Expect(refused.Error == Result::CorruptLedger && Identical(d, dBefore)
               && Identical(corrupt, corruptBefore),
               "a corrupt ledger refuses the raise and touches neither side");
    }

    // ------------------------------------------------- INT32 / INT64 boundaries ----
    {
        const auto costs = FlatCurve(10);
        GrindPolicy p{};
        Advancement l{};
        AwardPoints(l, p, Source::Training, 1000, kT0);

        auto b = MadeBlock();
        Stats::AddSkill(b, 101, 3);

        const auto ledgerBefore = l;
        const auto blockBefore = b;

        // INT32_MIN is the specific value: the undo path negates the rank count, and
        // negating INT32_MIN is not representable. Refusing the non-positive half up front
        // is what makes that impossible rather than merely unlikely.
        const auto low = RaiseSkill(l, b, costs, 101, INT32_MIN);
        Expect(low.Error == Result::InvalidAmount,
               "a rank count of INT32_MIN is refused BEFORE anything negates it");

        // INT32_MAX runs out of priced levels, so the quote stops on the data; RaiseSkill
        // then asks StatBlock whether the move was ever possible and reports its refusal
        // rather than the misleading "nobody priced that rank".
        const auto high = RaiseSkill(l, b, costs, 101, INT32_MAX);
        Expect(high.Error == Result::SkillRefused && high.SkillError == Stats::Result::OutOfRange,
               "a rank count of INT32_MAX terminates on the data and is refused by StatBlock");
        Expect(Identical(l, ledgerBefore) && Identical(b, blockBefore),
               "...and neither extreme moved the ledger or the block");

        // The unspent-balance ceiling, driven to its exact boundary.
        Advancement nearTop{};
        nearTop.Points = kMaxPoints - 5;
        nearTop.LifetimeAwarded = kMaxPoints - 5;
        Expect(AwardPoints(nearTop, p, Source::Contract, 5, kT0) == Result::Success
               && nearTop.Points == kMaxPoints,
               "the balance can be filled to EXACTLY the ceiling");

        const auto atTop = nearTop;
        Expect(AwardPoints(nearTop, p, Source::Contract, 1, kT0) == Result::Overflow,
               "one point past the ceiling FAILS rather than saturating");
        Expect(Identical(nearTop, atTop), "...and changes nothing");
        Expect(AwardPoints(nearTop, p, Source::Contract,
                           std::numeric_limits<int64_t>::max(), kT0) == Result::Overflow,
               "an award of INT64_MAX is caught BEFORE the addition wraps");
        Expect(Identical(nearTop, atTop), "...and changes nothing either");

        // The lifetime ceiling is separate and is checked separately.
        Advancement spentOut{};
        spentOut.Points = 0;
        spentOut.LifetimeAwarded = kMaxLifetimePoints;
        Expect(AwardPoints(spentOut, p, Source::Contract, 1, kT0) == Result::Overflow,
               "a lifetime total at its ceiling refuses rather than wrapping to a new character");

        // The per-window counter has a ceiling of its own, even uncapped.
        Advancement wide{};
        wide.Windows.push_back({static_cast<uint8_t>(Source::Exploration), kT0, kMaxPoints});
        const auto wideBefore = wide;
        Expect(AwardPoints(wide, p, Source::Exploration, 1, kT0) == Result::Overflow,
               "an UNCAPPED source still cannot wrap its own window counter");
        Expect(Identical(wide, wideBefore), "...and the refusal changes nothing");
        Expect(AwardPoints(wide, p, Source::Exploration, 1, kT0 + p.WindowSeconds)
               == Result::Success,
               "...and the next window clears it");

        // SpendPoints at the lifetime-spent ceiling.
        Advancement spender{};
        spender.Points = 100;
        spender.LifetimeAwarded = kMaxLifetimePoints;
        spender.LifetimeSpent = kMaxLifetimePoints;
        const auto spenderBefore = spender;
        Expect(SpendPoints(spender, 1) == Result::Overflow,
               "a lifetime-spent total at its ceiling refuses the debit");
        Expect(Identical(spender, spenderBefore), "...leaving the balance alone");
        Expect(SpendPoints(spender, std::numeric_limits<int64_t>::max())
               == Result::InsufficientPoints,
               "a debit of INT64_MAX is refused on the balance, without wrapping");
        Expect(Identical(spender, spenderBefore), "...and still changes nothing");
    }

    // ----------------------------------------------------------- determinism ----
    {
        // Same inputs and the SAME SUPPLIED TIMESTAMPS must give the same answer. Nothing in
        // the layer reads a clock, so this has to hold exactly rather than approximately.
        const auto costs = FlatCurve(10);
        GrindPolicy p{};
        SetCap(p, Source::Contract, 40);
        SetCap(p, Source::Roleplay, 25);

        const int64_t stamps[] = {kT0, kT0 + 1, kT0 + 900, kT0 + 3600, kT0 + 3601, kT0 - 50};
        const Source sources[] = {Source::Contract, Source::Contract, Source::Roleplay,
                                  Source::Contract, Source::Contract, Source::Roleplay};

        auto run = [&](Advancement& l, Stats::StatBlock& b, std::vector<int>& trace)
        {
            Stats::AddSkill(b, 101, 1);

            for (size_t i = 0; i < 6; ++i)
            {
                trace.push_back(static_cast<int>(AwardPoints(l, p, sources[i], 30, stamps[i])));
                trace.push_back(static_cast<int>(Grantable(l, p, sources[i], 30, stamps[i])));
                const auto r = RaiseSkill(l, b, costs, 101, 1);
                trace.push_back(static_cast<int>(r.Error));
                trace.push_back(static_cast<int>(r.Cost));
                trace.push_back(static_cast<int>(l.Points));
            }
        };

        Advancement l1{}, l2{};
        auto b1 = MadeBlock(), b2 = MadeBlock();
        std::vector<int> t1, t2;
        run(l1, b1, t1);
        run(l2, b2, t2);

        Expect(t1 == t2, "the same inputs and timestamps produce an identical trace");
        Expect(Identical(l1, l2), "...an identical ledger");
        Expect(Identical(b1, b2), "...and an identical stat block");
        Expect(!t1.empty(), "...and the trace was not vacuously empty");
    }

    // ----------------------------------------------------------- persistence ----
    {
        GrindPolicy p{};
        SetCap(p, Source::Contract, 40);

        Advancement l{};
        AwardPoints(l, p, Source::Contract, 40, kT0);
        AwardPoints(l, p, Source::Medical, 17, kT0 + 60);
        SpendPoints(l, 12);

        const nlohmann::json j = l;
        auto back = j.get<Advancement>();          // non-const: the cap is re-enforced against it below

        Expect(Identical(l, back), "a ledger survives a json round trip byte-identical");
        Expect(back.Points == 45 && back.LifetimeAwarded == 57 && back.LifetimeSpent == 12,
               "...with every total intact");
        Expect(back.Windows.size() == 2, "...and both windows");
        Expect(EarnedInWindow(back, p, Source::Contract, kT0) == 40,
               "...so the anti-grind state survives a restart - a reboot is not a fresh allowance");
        Expect(AwardPoints(back, p, Source::Contract, 1, kT0 + 1) == Result::SourceCapped,
               "...and the cap is still enforced against it after the round trip");

        // The whole point of WITH_DEFAULT: a record written before this system existed.
        const nlohmann::json empty = nlohmann::json::object();
        auto legacy = empty.get<Advancement>();    // non-const: it is awarded to below
        Expect(legacy.Points == 0 && legacy.LifetimeAwarded == 0 && legacy.LifetimeSpent == 0,
               "an EMPTY json object loads as a zeroed ledger rather than throwing");
        Expect(legacy.Windows.empty(), "...with no windows");
        Expect(IsSane(legacy) && IsBalanced(legacy),
               "...and a legacy character is a SANE new character, not a broken one");
        Expect(AwardPoints(legacy, p, Source::Contract, 5, kT0) == Result::Success,
               "...who can immediately be awarded points");

        // The policy is config, and it round-trips too.
        const nlohmann::json pj = p;
        const auto pBack = pj.get<GrindPolicy>();
        Expect(IsValid(pBack) && CapFor(pBack, Source::Contract) == 40
               && pBack.WindowSeconds == p.WindowSeconds,
               "the policy round-trips");

        const auto legacyPolicy = nlohmann::json::object().get<GrindPolicy>();
        Expect(IsValid(legacyPolicy) && !IsConfigured(legacyPolicy)
               && legacyPolicy.WindowSeconds == kDefaultWindowSeconds,
               "an empty policy object loads as the unconfigured default, not as a broken one");

        // CostEntry is serialisable so a loader can read a file; the table itself is not,
        // because it is configuration rather than character state.
        const nlohmann::json ce = CostEntry{501, 4, 50};
        const auto ceBack = ce.get<CostEntry>();
        Expect(ceBack.SkillId == 501 && ceBack.FromLevel == 4 && ceBack.Cost == 50,
               "a cost entry round-trips, so an operator's file can be loaded through Define");
    }

    // ---------------------------------------------------------------------------------
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
