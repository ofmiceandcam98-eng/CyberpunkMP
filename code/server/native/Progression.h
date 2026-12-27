#pragma once

/**
 * Improvement Points, skill advancement, and the rule that stops progression being a
 * treadmill. The server owns all three, and this is the only place they may change.
 *
 * WHY THIS IS A SEPARATE LAYER FROM StatBlock
 *
 * StatBlock owns what a character IS - attributes, skills, humanity, the bounds each may
 * hold, and the arithmetic that moves them. It deliberately knows nothing about progression,
 * and says so: "It does NOT know skill costs, difficulty values, progression rates".
 *
 * This file is the thing that knows those. It sits ON TOP of StatBlock and calls into it; it
 * never reaches past it. Every skill number this layer changes is changed by
 * Stats::AdjustSkill, every bound that refuses a raise is StatBlock's bound, and if those
 * bounds are ever corrected this file inherits the correction without being touched. There
 * is exactly one place that decides whether a skill may hold a value, and it is not here.
 *
 * The split in one sentence: StatBlock answers "is that a possible number", this answers
 * "has this character earned the right to it, and did they earn it honestly".
 *
 * ALL OR NOTHING, AND NOTHING IS EVER CLAMPED - the same contract as StatBlock and
 * EconomyMutator, for the same reason. A raise that cannot be afforded FAILS rather than
 * buying a smaller raise. An award past the ceiling FAILS rather than saturating. A spend
 * larger than the balance FAILS rather than zeroing it. Silently storing a different number
 * than the caller asked for is how a character gets quietly rebuilt, and "you got less than
 * the quest said" is a support ticket nobody can reconstruct.
 *
 * THE ATOMICITY THAT MATTERS. Raising a skill is two mutations in two different objects -
 * the skill goes up in the StatBlock, the points go down in the ledger. Either one can
 * refuse. So the pair is all-or-nothing in BOTH directions and both directions are tested:
 * a raise StatBlock refuses spends nothing, and a debit the ledger refuses leaves the skill
 * exactly where it was. This is Economy::Transfer's shape, and it is that shape because the
 * money version of this bug destroys money and the progression version of it destroys
 * somebody's evening.
 *
 * TIME IS A PARAMETER, NEVER A CALL. Every function that cares what time it is takes the
 * timestamp from the caller. Medical.h made the same choice for the bleedout deadline and
 * wrote down why: "a tick that is skipped, doubled, or delayed by a busy server changes the
 * answer; a timestamp cannot be." The second reason is that it is the only arrangement in
 * which the anti-grind tests are deterministic - a window test that calls the system clock
 * is a test that passes until the machine is busy. ProgressionNow() exists for callers at
 * the edge of the server and is used by nothing in this file.
 *
 * WHAT IS NOT ESTABLISHED HERE, and is marked rather than guessed
 *
 * The cost of a skill rank is a published table in a copyrighted rulebook, and it is also a
 * balance decision. Both of those point the same way, so it is DATA this server is handed -
 * see AdvancementCosts, which ships EMPTY exactly as Stats::SkillCatalogue does. This file
 * implements the PROCEDURE of spending points on ranks and contains no rank costs, no skill
 * list and no earning rates.
 *
 * The numeric bounds below are the server's own arithmetic-safety limits. They are in one
 * marked block, they are NOT claimed to match any rulebook, and correcting one is a one-line
 * change in one place.
 */

#include <cstdint>
#include <cstddef>
#include <vector>
#include <chrono>
#include <limits>

#include <nlohmann/json.hpp>

#include "StatBlock.h"

namespace Progression
{

// ---------------------------------------------------------------------------------------
// Where points came from
// ---------------------------------------------------------------------------------------

/**
 * What a character was doing when they earned the points.
 *
 * This exists so the anti-grind cap can be PER SOURCE. A single global cap would mean an
 * hour of contracts also used up the allowance for a medic who spent the evening patching
 * people, and the system would punish the second activity for the first one's success. The
 * point of the cap is "vary what you do", not "stop playing".
 *
 * Count is a bound, never a value - the same convention as Stats::Attribute.
 *
 * DO NOT REORDER, and for the same reason StatBlock gives: the id is stored, both in a
 * character's per-source ledger and in the operator's policy file, so reordering silently
 * re-points every stored window and every configured cap at a different activity. Append
 * before Count if more are ever needed.
 *
 * There is deliberately NO "exempt" or "administrative override" source that bypasses the
 * cap. Administrative is a source like any other with a cap of its own; an operator who
 * wants it uncapped says so in the policy. A backdoor that skips the limiter is a backdoor
 * that eventually gets called by something that is not an administrator.
 */
enum class Source : uint8_t
{
    Contract = 0,
    Roleplay,
    Investigation,
    Crafting,
    Medical,
    Exploration,
    Training,
    Administrative,

    Count
};

inline constexpr size_t kSourceCount = static_cast<size_t>(Source::Count);

inline bool IsKnown(Source aSource)
{
    return static_cast<size_t>(aSource) < kSourceCount;
}

/**
 * Short names, for logs and for telling a player which allowance they have used up.
 *
 * A SWITCH rather than an index-matched table, and that is deliberate. StatBlock's Name()
 * uses a table sized by the enum, which compiles fine when somebody appends an attribute and
 * forgets the table - the new slot is value-initialised to nullptr and Name() hands a
 * nullptr to whatever formats it. A switch with no default label makes the same mistake a
 * COMPILER WARNING (MSVC C4062, on at /W4, which is how this project builds its tests), so
 * the drift is caught at build time rather than in a log line nobody reads.
 */
inline const char* Name(Source aSource)
{
    switch (aSource)
    {
    case Source::Contract:       return "contract";
    case Source::Roleplay:       return "roleplay";
    case Source::Investigation:  return "investigation";
    case Source::Crafting:       return "crafting";
    case Source::Medical:        return "medical";
    case Source::Exploration:    return "exploration";
    case Source::Training:       return "training";
    case Source::Administrative: return "administrative";
    case Source::Count:          return "?";
    }

    return "?";   // a cast gone wrong, or a stale stored id
}

// ---------------------------------------------------------------------------------------
// UNCONFIRMED - provisional bounds and policy defaults. See the header comment.
// ---------------------------------------------------------------------------------------

/**
 * NOT VERIFIED against any ruleset, and not claimed to match one. These are the bounds the
 * SERVER enforces so that the arithmetic below cannot wrap or go negative, which is a
 * different job from matching a book. Every one of them is deliberately generous: a bound
 * that is too tight refuses a legitimate character, which is worse than one that is too
 * loose, because the loose one still prevents every overflow this layer exists to prevent.
 */

/** The most unspent points a character may be holding at once. */
inline constexpr int64_t kMaxPoints = 1000000000LL;             // one billion

/**
 * The most a character may have earned, or spent, over their whole life.
 *
 * A thousand times the unspent ceiling, so that in practice it is never the binding
 * constraint - it exists so the lifetime counters cannot wrap, not to end anybody's career.
 * Reaching it refuses the award rather than wrapping the total, because a wrapped lifetime
 * figure is worse than a stuck one: it reads as a brand new character.
 */
inline constexpr int64_t kMaxLifetimePoints = 1000000000000LL;  // one trillion

/**
 * The anti-grind window, in seconds, when the operator has not said otherwise.
 *
 * One hour. Short enough that a capped player is back to earning within one play session
 * rather than being told to come back tomorrow, long enough that it cannot be defeated by
 * waiting out a coffee break. This is the number to tune once there are people on the
 * server; it is one constant in one place.
 */
inline constexpr int64_t kDefaultWindowSeconds = 3600;

/** A cap of this value means "this source is not capped at all". Zero means "earns nothing". */
inline constexpr int64_t kUncapped = -1;

// ---------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------

/**
 * Why an operation did or did not happen. A bool would lose the "why", and the why is the
 * half the caller needs: "you cannot afford that", "you have earned all the contract points
 * you can this hour" and "that skill is already at its ceiling" are three different
 * sentences and only one of them means try again later.
 */
enum class Result
{
    Success,
    UnknownSource,       // outside the enum - a cast gone wrong, or a stale stored id
    InvalidAmount,       // zero or negative where the operation requires a positive
    InvalidPolicy,       // the supplied anti-grind policy is not usable - see IsValid
    SourceCapped,        // the anti-grind allowance for that source is used up
    InsufficientPoints,  // the balance will not cover the cost
    Overflow,            // the result would exceed a ceiling, or wrap the type
    UnknownSkill,        // the character does not have that skill - this layer never mints one
    NoCostDefined,       // the supplied cost table has no price for that rank
    DuplicateCost,       // defining a price that already exists
    DuplicateCap,        // capping a source that is already capped
    SkillRefused,        // StatBlock refused the raise; the reason is in Raise::SkillError
    CorruptLedger,       // the stored ledger holds impossible values - refuse rather than build on it
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Success:            return "ok";
    case Result::UnknownSource:      return "unknown source";
    case Result::InvalidAmount:      return "invalid amount";
    case Result::InvalidPolicy:      return "invalid anti-grind policy";
    case Result::SourceCapped:       return "source allowance exhausted for this window";
    case Result::InsufficientPoints: return "insufficient improvement points";
    case Result::Overflow:           return "overflow";
    case Result::UnknownSkill:       return "unknown skill";
    case Result::NoCostDefined:      return "no cost defined for that rank";
    case Result::DuplicateCost:      return "duplicate cost entry";
    case Result::DuplicateCap:       return "duplicate source cap";
    case Result::SkillRefused:       return "the skill itself refused the raise";
    case Result::CorruptLedger:      return "corrupt progression ledger";
    }

    return "?";
}

// ---------------------------------------------------------------------------------------
// The ledger
// ---------------------------------------------------------------------------------------

/**
 * One source's earning window for one character.
 *
 * A VECTOR keyed by an explicit id, rather than an array indexed by the enum like
 * StatBlock::Attributes. That difference is deliberate and it is about persistence: an array
 * of fixed length deserialises from a stored array of DIFFERENT length by throwing, so
 * appending a Source would break every ledger written before the append. Carrying the id
 * makes appending free and makes a stored entry for a source this build no longer knows
 * about something that can be ignored rather than something that corrupts the read.
 *
 * It is bounded without needing a cap: there is at most one window per Source, and Source
 * is a closed enum. This is the difference from RequestLedger, which IS keyed on
 * client-supplied strings and therefore needs TTLs and per-owner limits to stop a client
 * making the server remember a million things. Nothing a client sends can add a window here.
 */
struct SourceWindow
{
    uint8_t SourceId{0};
    int64_t WindowStart{0};   // the timestamp the current window began, caller-supplied
    int64_t Earned{0};        // points awarded from this source since WindowStart
};

/**
 * One character's improvement-point ledger.
 *
 * ALL ZEROES IS A VALID STATE HERE, and that is the opposite of Stats::StatBlock, where all
 * zeroes means "never created" and needs IsInitialised to catch it. The difference is real:
 * zero attributes is not a character anybody could have, but zero points is exactly what a
 * character has the moment they are made. So there is no sentinel and no initialised
 * predicate - a default ledger is a new character, and a record written before this system
 * existed deserialises into a new character, which is the honest answer for both.
 *
 * What a ledger CAN be is impossible - negative points, more spent than ever awarded - and
 * that is what IsSane is for. Those states cannot be produced by this file; they come from a
 * corrupted save or from something editing the struct directly, and the mutators refuse to
 * build on them rather than producing a plausible wrong number.
 */
struct Advancement
{
    int64_t Points{0};            // unspent, the only figure anything may spend from
    int64_t LifetimeAwarded{0};   // every point ever earned - audit only, never spent from
    int64_t LifetimeSpent{0};     // every point ever spent - audit only

    std::vector<SourceWindow> Windows;
};

/**
 * Could this ledger have been produced by this layer?
 *
 * Not a formality. A negative balance passed into the award path would add to a number that
 * is already below the floor and produce a total that passes every ceiling check, and the
 * character would end up with a balance nobody can explain. Every mutator asks this first
 * and refuses with CorruptLedger rather than carrying on.
 *
 * Deliberately NOT "Points == LifetimeAwarded - LifetimeSpent". That identity is true of a
 * ledger that started at zero and was only ever touched through this file, but an
 * administrative correction or an import legitimately breaks it, and a predicate that
 * refuses those would make correcting a broken ledger impossible. See IsBalanced for the
 * stricter check, which is an audit question rather than a gate.
 */
inline bool IsSane(const Advancement& acLedger)
{
    if (acLedger.Points < 0 || acLedger.Points > kMaxPoints)
        return false;

    if (acLedger.LifetimeAwarded < 0 || acLedger.LifetimeAwarded > kMaxLifetimePoints)
        return false;

    if (acLedger.LifetimeSpent < 0 || acLedger.LifetimeSpent > kMaxLifetimePoints)
        return false;

    for (const auto& window : acLedger.Windows)
    {
        if (window.Earned < 0 || window.Earned > kMaxPoints)
            return false;
    }

    return true;
}

/**
 * The stricter identity: everything earned is either held or spent.
 *
 * True of any ledger this file built from zero. An audit tool's question, not a gate - see
 * IsSane for why the mutators do not demand it.
 */
inline bool IsBalanced(const Advancement& acLedger)
{
    return acLedger.Points == acLedger.LifetimeAwarded - acLedger.LifetimeSpent;
}

// ---------------------------------------------------------------------------------------
// Anti-grind: the policy, which is data
// ---------------------------------------------------------------------------------------

/**
 * How much one source may yield inside one window.
 */
struct SourceCap
{
    uint8_t SourceId{0};
    int64_t PointsPerWindow{kUncapped};
};

/**
 * THE ANTI-GRIND POLICY. A per-source ceiling inside a tumbling window.
 *
 * WHAT THE PROBLEM ACTUALLY IS. Any progression system where an action grants points is a
 * system somebody will perform that action ten thousand times. The two shapes it takes are
 * farming - a human doing the single highest-yield loop all evening instead of playing - and
 * AFK, a macro doing it with nobody at the keyboard. Both end the same way: the players who
 * advance are the ones who ground, the content nobody farms is content nobody sees, and the
 * ruleset the server is built on stops describing what is happening on it.
 *
 * WHY A PER-SOURCE CAP, and not the alternatives:
 *
 *   - Diminishing returns was the first instinct and is the wrong one. It is INVISIBLE. A
 *     player whose fourth contract paid less than the first cannot tell a balance rule from
 *     a bug, and the support answer - "that is working as intended, you are being quietly
 *     taxed" - is worse than the problem. A cap can be shown: "contract points this hour:
 *     40 of 40". A rule a player can see is a rule a player can plan around, which is the
 *     entire behaviour we want.
 *
 *   - A cooldown between awards stops the fast macro and does nothing about the patient one.
 *     A loop that fires once per cooldown earns exactly as much as it likes, just slower,
 *     and slower does not matter to a script that runs overnight. A cap bounds the TOTAL
 *     regardless of how the grind is paced, which is the property that actually holds.
 *
 *   - A single global cap punishes variety, which is what we are trying to reward. See the
 *     Source enum.
 *
 * The cap is therefore the mechanism, and the per-source split is what makes it an
 * encouragement rather than a curfew: a player who has used up contracts has their whole
 * investigation, medical, crafting and roleplay allowance untouched, and the cheapest way
 * back to earning is to go and do something else. That is the design goal stated as an
 * if-statement.
 *
 * WHAT IT DOES NOT DO. It does not detect AFK, because this layer cannot and should not -
 * "is somebody at the keyboard" is an input-liveness question for the systems that own
 * input. What it guarantees is that AFK is not PROFITABLE past the cap, which is the part
 * that needs to be true and the part that can be proven here.
 *
 * TUMBLING, NOT SLIDING, and the same shape as the chat flood limiter already in this
 * codebase (ChatSystem's window start / count / reset, mirrored in tools/tests/
 * ratelimit_test.cpp). Reused rather than reinvented because a second rate-limiting idiom is
 * a second set of edge cases to get wrong, and because the tumbling window's one weakness -
 * you can earn a full window's worth either side of a boundary - costs a player at most one
 * extra window's points, which is not the abuse this exists to stop. A sliding window needs
 * a per-award history, which is unbounded storage keyed on how fast somebody acts, and
 * RequestLedger's header is a long explanation of why that needs caps of its own.
 *
 * THE WINDOW IS NOT ALIGNED to the clock. It starts at the timestamp of the first award
 * after the previous one lapsed, exactly as the chat limiter does. Aligning to the hour
 * would make the boundary predictable and therefore farmable.
 *
 * DEFAULT: UNCAPPED. An empty Caps list caps nothing, and that is a deliberate starting
 * point rather than an oversight, on Medical.h's reasoning about kTreatPermission: the
 * failure mode of defaulting to uncapped is "the limiter was not configured yet", and the
 * failure mode of defaulting to capped-at-zero is "nobody on the server can advance and
 * nothing says why". Ask IsConfigured at boot and log loudly if it is false.
 */
struct GrindPolicy
{
    int64_t WindowSeconds{kDefaultWindowSeconds};
    std::vector<SourceCap> Caps;
};

/**
 * Is this policy usable at all?
 *
 * A zero or negative window is not a window - every award would land in a window that had
 * already lapsed, which silently disables the limiter. A duplicate source id is refused
 * rather than resolved first-match, because two caps for one source means somebody edited
 * the file twice and the one that wins would be whichever was written first, which is not a
 * decision anybody made.
 */
inline bool IsValid(const GrindPolicy& acPolicy)
{
    if (acPolicy.WindowSeconds <= 0)
        return false;

    for (size_t i = 0; i < acPolicy.Caps.size(); ++i)
    {
        const auto& cap = acPolicy.Caps[i];

        if (!IsKnown(static_cast<Source>(cap.SourceId)))
            return false;

        if (cap.PointsPerWindow < kUncapped || cap.PointsPerWindow > kMaxPoints)
            return false;

        for (size_t j = i + 1; j < acPolicy.Caps.size(); ++j)
        {
            if (acPolicy.Caps[j].SourceId == cap.SourceId)
                return false;
        }
    }

    return true;
}

/** Has anybody actually configured this, or is the limiter switched off? */
inline bool IsConfigured(const GrindPolicy& acPolicy)
{
    return !acPolicy.Caps.empty();
}

/** The cap for a source, or kUncapped if the policy does not mention it. */
inline int64_t CapFor(const GrindPolicy& acPolicy, Source aSource)
{
    const auto id = static_cast<uint8_t>(aSource);

    for (const auto& cap : acPolicy.Caps)
    {
        if (cap.SourceId == id)
            return cap.PointsPerWindow;
    }

    return kUncapped;
}

/**
 * Set one source's allowance. Refuses a duplicate rather than updating in place, matching
 * Stats::SkillCatalogue::Define - a config loader that silently accepts the same source
 * twice hides a typo in the file it was reading.
 */
inline Result SetCap(GrindPolicy& aPolicy, Source aSource, int64_t aPointsPerWindow)
{
    if (!IsKnown(aSource))
        return Result::UnknownSource;

    if (aPointsPerWindow < kUncapped || aPointsPerWindow > kMaxPoints)
        return Result::InvalidAmount;

    const auto id = static_cast<uint8_t>(aSource);

    for (const auto& cap : aPolicy.Caps)
    {
        if (cap.SourceId == id)
            return Result::DuplicateCap;
    }

    aPolicy.Caps.push_back({id, aPointsPerWindow});
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Anti-grind: the window arithmetic
// ---------------------------------------------------------------------------------------

/**
 * Has the window that began at aStart lapsed by aNow?
 *
 * TWO THINGS ARE LOAD-BEARING HERE and both are about arithmetic rather than policy.
 *
 * A BACKWARDS CLOCK NEVER RESETS A WINDOW. If aNow is at or before aStart the window has not
 * lapsed, full stop. Timestamps come from the caller, and a caller whose clock stepped
 * backwards - an NTP correction, a host migration, a replayed message - must not be able to
 * hand a player a fresh allowance by doing it. The limiter gets STRICTER when time
 * misbehaves and never looser, which is the only safe direction for a thing whose job is to
 * refuse.
 *
 * THE SUBTRACTION IS DONE UNSIGNED. "aNow - aStart" on two int64 timestamps is undefined
 * when the true difference does not fit - aStart at INT64_MIN and aNow at zero is the
 * obvious case - and a guard that overflows while checking for overflow is the exact bug
 * StatBlock documents in AdjustAttribute. Once aNow > aStart is known, the unsigned
 * difference is the true difference by construction, for every pair of int64 values, with no
 * case left over.
 */
inline bool WindowElapsed(int64_t aStart, int64_t aNow, int64_t aWindowSeconds)
{
    if (aWindowSeconds <= 0)
        return false;   // not a window; IsValid refuses this policy before it gets here

    if (aNow <= aStart)
        return false;

    const uint64_t elapsed = static_cast<uint64_t>(aNow) - static_cast<uint64_t>(aStart);
    return elapsed >= static_cast<uint64_t>(aWindowSeconds);
}

inline const SourceWindow* FindWindow(const Advancement& acLedger, Source aSource)
{
    const auto id = static_cast<uint8_t>(aSource);

    for (const auto& window : acLedger.Windows)
    {
        if (window.SourceId == id)
            return &window;
    }

    return nullptr;
}

/**
 * How much this source has yielded inside the window that is current at aNow.
 *
 * A lapsed window reads as zero WITHOUT being rewritten, so this stays a read. That matters
 * more than it looks: Grantable is a preview that callers are expected to ask before
 * deciding anything, and a preview that quietly rolled a player's window forward would mean
 * asking the question changed the answer.
 */
inline int64_t EarnedInWindow(const Advancement& acLedger, const GrindPolicy& acPolicy,
                              Source aSource, int64_t aNowSeconds)
{
    const auto* pWindow = FindWindow(acLedger, aSource);

    if (!pWindow)
        return 0;

    if (WindowElapsed(pWindow->WindowStart, aNowSeconds, acPolicy.WindowSeconds))
        return 0;

    return pWindow->Earned;
}

/**
 * How much of aAmount the server would actually grant right now, from 0 to aAmount.
 *
 * WHY THIS EXISTS AS A SEPARATE QUESTION. The house rule is that nothing is ever clamped: an
 * award of 20 into an allowance of 5 FAILS, it does not quietly become an award of 5.
 * Diminishing returns and partial awards are nevertheless real things a gameplay system
 * wants to express, so the shape is the one RestoreHumanity uses - the ceiling is public, so
 * a caller that wants "as much as is allowed" asks for exactly that much and then awards it.
 * The caller stays the one who decided the number, which is the whole property.
 *
 * It accounts for every ceiling the award path enforces - the source allowance, the unspent
 * balance ceiling, and both lifetime ceilings - so an award of exactly this value succeeds.
 * That agreement is asserted in the tests, because a preview that disagrees with the thing
 * it previews is worse than no preview.
 */
inline int64_t Grantable(const Advancement& acLedger, const GrindPolicy& acPolicy,
                         Source aSource, int64_t aAmount, int64_t aNowSeconds)
{
    if (!IsKnown(aSource) || aAmount <= 0 || !IsValid(acPolicy) || !IsSane(acLedger))
        return 0;

    int64_t allowed = aAmount;

    const auto cap = CapFor(acPolicy, aSource);

    if (cap != kUncapped)
    {
        const auto earned = EarnedInWindow(acLedger, acPolicy, aSource, aNowSeconds);
        const auto headroom = cap - earned;   // cap >= 0 and earned >= 0, so this cannot wrap

        if (headroom <= 0)
            return 0;

        if (headroom < allowed)
            allowed = headroom;
    }

    // The window counter has a ceiling of its own even when the source is uncapped, or an
    // uncapped source could be used to wrap Earned over a long window.
    {
        const auto earned = EarnedInWindow(acLedger, acPolicy, aSource, aNowSeconds);
        const auto headroom = kMaxPoints - earned;

        if (headroom <= 0)
            return 0;

        if (headroom < allowed)
            allowed = headroom;
    }

    const int64_t balanceHeadroom = kMaxPoints - acLedger.Points;
    if (balanceHeadroom < allowed)
        allowed = balanceHeadroom;

    const int64_t lifetimeHeadroom = kMaxLifetimePoints - acLedger.LifetimeAwarded;
    if (lifetimeHeadroom < allowed)
        allowed = lifetimeHeadroom;

    return allowed > 0 ? allowed : 0;
}

// ---------------------------------------------------------------------------------------
// Mutation - the only place points may change
// ---------------------------------------------------------------------------------------

/**
 * Award points from a source, subject to the anti-grind policy. All-or-nothing.
 *
 * The order of the checks is the order that leaves the ledger byte-identical on every
 * refusal: everything is validated against copies and public reads, and the window is only
 * CREATED once the award is certain. Creating the window first and then refusing would leave
 * a zero-earned window behind, which is a mutation on a failed call - small, invisible, and
 * exactly the kind of thing that makes "a failed operation changes nothing" stop being true.
 *
 * aNowSeconds is the caller's timestamp. See the header for why it is not read from a clock.
 */
inline Result AwardPoints(Advancement& aLedger, const GrindPolicy& acPolicy, Source aSource,
                          int64_t aAmount, int64_t aNowSeconds)
{
    if (!IsKnown(aSource))
        return Result::UnknownSource;

    if (aAmount <= 0)
        return Result::InvalidAmount;

    if (!IsValid(acPolicy))
        return Result::InvalidPolicy;

    if (!IsSane(aLedger))
        return Result::CorruptLedger;

    const auto earned = EarnedInWindow(aLedger, acPolicy, aSource, aNowSeconds);
    const auto cap = CapFor(acPolicy, aSource);

    // cap >= 0 and aAmount > 0, so "cap - aAmount" cannot wrap; earned >= 0 by IsSane.
    if (cap != kUncapped && earned > cap - aAmount)
        return Result::SourceCapped;

    if (earned > kMaxPoints - aAmount)
        return Result::Overflow;

    if (aLedger.Points > kMaxPoints - aAmount)
        return Result::Overflow;

    if (aLedger.LifetimeAwarded > kMaxLifetimePoints - aAmount)
        return Result::Overflow;

    // Nothing below here can fail, which is what makes the mutation atomic.
    const auto id = static_cast<uint8_t>(aSource);
    SourceWindow* pWindow = nullptr;

    for (auto& window : aLedger.Windows)
    {
        if (window.SourceId == id)
        {
            pWindow = &window;
            break;
        }
    }

    if (!pWindow)
    {
        aLedger.Windows.push_back({id, aNowSeconds, 0});
        pWindow = &aLedger.Windows.back();
    }
    else if (WindowElapsed(pWindow->WindowStart, aNowSeconds, acPolicy.WindowSeconds))
    {
        pWindow->WindowStart = aNowSeconds;
        pWindow->Earned = 0;
    }

    pWindow->Earned += aAmount;
    aLedger.Points += aAmount;
    aLedger.LifetimeAwarded += aAmount;

    return Result::Success;
}

/**
 * Take points. Fails rather than going negative.
 *
 * Public because an operator correction and a future respec both need it, and because
 * RaiseSkill is built out of it rather than reaching into the fields - one debit path means
 * one place the lifetime counters are kept honest.
 */
inline Result SpendPoints(Advancement& aLedger, int64_t aAmount)
{
    if (aAmount <= 0)
        return Result::InvalidAmount;

    if (!IsSane(aLedger))
        return Result::CorruptLedger;

    if (aLedger.Points < aAmount)
        return Result::InsufficientPoints;

    if (aLedger.LifetimeSpent > kMaxLifetimePoints - aAmount)
        return Result::Overflow;

    aLedger.Points -= aAmount;
    aLedger.LifetimeSpent += aAmount;

    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// The cost table - data, deliberately not compiled in
// ---------------------------------------------------------------------------------------

/**
 * What one rank costs.
 *
 * KEYED ON THE LEVEL BEING LEFT, not the level being reached. "Going from 4 to 5 costs this"
 * is how every advancement table in the genre is written and how an operator will read their
 * own file; keying on the destination makes off-by-one the default state of the config.
 *
 * SkillId 0 is the WILDCARD and means "every skill that has no entry of its own". That is
 * what makes a usable file short: one curve under id 0, and an override only for the skills
 * an operator has decided are dearer. Id 0 is not a skill - Stats::AddSkill refuses it - so
 * borrowing it as the wildcard cannot collide with a real one.
 */
struct CostEntry
{
    uint32_t SkillId{0};     // 0 = the default curve, used when the skill has no entry
    int32_t FromLevel{0};    // the level being left
    int64_t Cost{0};         // what leaving it costs, in improvement points
};

/**
 * The advancement costs, SUPPLIED rather than contained.
 *
 * SHIPS EMPTY, exactly as Stats::SkillCatalogue does, and for both of its reasons at once:
 *
 *   - A rank cost is a balance decision. A server with the curve compiled in is a server
 *     that needs rebuilding to retune progression, and retuning progression is the single
 *     most likely thing an operator will want to do.
 *   - A rank cost table is published material. Keeping it in a file the operator supplies
 *     keeps this engine free of content it has no right to ship, which is the whole of the
 *     licensing position: the PROCEDURE for spending points on ranks is ours, the NUMBERS
 *     are not ours to distribute.
 *
 * So this class knows how to price a raise and ships no prices. An empty table means every
 * raise fails with NoCostDefined, which is loud, immediate and obviously a configuration
 * problem - far better than a default curve that silently becomes the balance of every
 * server that never looked.
 */
class AdvancementCosts
{
public:
    /**
     * Price leaving one level of one skill. Pass skill id 0 for the default curve.
     *
     * A zero or negative cost is refused rather than stored. A free rank is not a price, and
     * a negative one would MINT points through the spend path - SpendPoints would be handed
     * a negative amount, refuse it, and the raise would be undone, but a table that can
     * express "this rank pays you" is a table somebody will eventually write by accident.
     */
    Result Define(uint32_t aSkillId, int32_t aFromLevel, int64_t aCost)
    {
        // Stats::kMinSkillLevel rather than a literal zero: the floor is StatBlock's to
        // state and this is a key into levels it owns. If that bound is ever corrected, this
        // validation follows it without being touched.
        if (aFromLevel < Stats::kMinSkillLevel)
            return Result::InvalidAmount;

        if (aCost <= 0 || aCost > kMaxLifetimePoints)
            return Result::InvalidAmount;

        for (const auto& entry : m_entries)
        {
            if (entry.SkillId == aSkillId && entry.FromLevel == aFromLevel)
                return Result::DuplicateCost;
        }

        m_entries.push_back({aSkillId, aFromLevel, aCost});
        return Result::Success;
    }

    /**
     * The price of leaving aFromLevel in aSkillId, or null.
     *
     * The skill's own entry wins over the wildcard, which is the only ordering in which an
     * override overrides. Never falls back the other way.
     */
    const int64_t* Find(uint32_t aSkillId, int32_t aFromLevel) const
    {
        if (aSkillId != 0)
        {
            for (const auto& entry : m_entries)
            {
                if (entry.SkillId == aSkillId && entry.FromLevel == aFromLevel)
                    return &entry.Cost;
            }
        }

        for (const auto& entry : m_entries)
        {
            if (entry.SkillId == 0 && entry.FromLevel == aFromLevel)
                return &entry.Cost;
        }

        return nullptr;
    }

    size_t Size() const { return m_entries.size(); }

    /** For an operator's loader to read back what it loaded. */
    const std::vector<CostEntry>& Entries() const { return m_entries; }

private:
    std::vector<CostEntry> m_entries;
};

// ---------------------------------------------------------------------------------------
// Quoting and buying a raise
// ---------------------------------------------------------------------------------------

/**
 * What raising a skill would cost, worked out without touching anything.
 *
 * Reported in full rather than as a single number because a client that can show "rank 5
 * costs 50, you have 32" is a client nobody has to explain the system to.
 */
struct CostQuote
{
    bool Known{false};
    Result Error{Result::Success};

    int64_t Total{0};
    int32_t FromLevel{0};
    int32_t ToLevel{0};
};

/**
 * Price raising a skill by aRanks, summing each rank's own cost.
 *
 * THE LOOP IS BOUNDED BY THE DATA, not by a guess. aRanks is caller-supplied and may be
 * INT32_MAX; the loop nevertheless runs at most one iteration past the last level the
 * supplied table prices, because the first missing price ends it with NoCostDefined. That is
 * why there is no "and also check aRanks is sensible" line here - a bound derived from the
 * table cannot drift away from the table.
 *
 * aRanks <= 0 is refused outright, and that is also what makes INT32_MIN safe. The undo path
 * in RaiseSkill negates the rank count, and negating INT32_MIN is undefined behaviour - the
 * same class of bug StatBlock found in its own bounds check. Refusing the whole
 * non-positive half means no negation in this file ever sees a value it cannot represent.
 */
inline CostQuote QuoteRaise(const AdvancementCosts& acCosts, const Stats::StatBlock& acBlock,
                            uint32_t aSkillId, int32_t aRanks)
{
    CostQuote quote{};

    if (aRanks <= 0)
    {
        quote.Error = Result::InvalidAmount;
        return quote;
    }

    // Must already exist. This layer never mints a skill: a typo in a skill id that created
    // one would put a field on the character sheet nobody added, which is the reason
    // Stats::AdjustSkill refuses to create one either.
    const auto* pSkill = Stats::FindSkill(acBlock, aSkillId);

    if (!pSkill)
    {
        quote.Error = Result::UnknownSkill;
        return quote;
    }

    quote.FromLevel = pSkill->Level;

    int64_t total = 0;
    int64_t level = pSkill->Level;

    for (int32_t step = 0; step < aRanks; ++step)
    {
        // Unreachable with any table a human could write, and cheap: the cast below is only
        // defined for levels an int32 can hold.
        if (level > static_cast<int64_t>(std::numeric_limits<int32_t>::max()))
        {
            quote.Error = Result::NoCostDefined;
            return quote;
        }

        const auto* pCost = acCosts.Find(aSkillId, static_cast<int32_t>(level));

        if (!pCost)
        {
            quote.Error = Result::NoCostDefined;
            return quote;
        }

        // Each cost is positive and the running total is int64. Checked rather than assumed:
        // a table of two very large prices overflows, and an overflowed total is a raise
        // that looks free.
        if (total > std::numeric_limits<int64_t>::max() - *pCost)
        {
            quote.Error = Result::Overflow;
            return quote;
        }

        total += *pCost;
        ++level;
    }

    quote.Total = total;
    quote.ToLevel = static_cast<int32_t>(level);
    quote.Known = true;
    return quote;
}

/**
 * What happened, in enough detail to explain it to a player afterwards.
 *
 * Modelled on Stats::Outcome, and for the same reason: "you needed 50 and had 32" is the
 * feedback that makes a system feel fair, and it cannot be reconstructed from a boolean.
 */
struct Raise
{
    bool Applied{false};
    Result Error{Result::Success};

    /** Set only when Error is SkillRefused - StatBlock's own reason, passed through unedited. */
    Stats::Result SkillError{Stats::Result::Success};

    int64_t Cost{0};
    int32_t FromLevel{0};
    int32_t ToLevel{0};
    int64_t PointsBefore{0};
    int64_t PointsAfter{0};
};

/**
 * Spend improvement points to raise a skill. ATOMIC IN BOTH DIRECTIONS.
 *
 * The two mutations live in two different objects and either can refuse, so the pair is
 * ordered the way Economy::Transfer is ordered - validate what can be validated for free,
 * mutate, and undo if the second half still refuses:
 *
 *   1. Price the raise. A missing price, a bad rank count or an unknown skill stops here
 *      with nothing touched at all.
 *   2. Check affordability as a READ. This is the refusal that happens in normal play, and
 *      doing it before anything moves means the common failure needs no undo.
 *   3. Raise the skill through Stats::AdjustSkill. StatBlock owns the ceiling, so a raise
 *      past it is refused by StatBlock, and the points have not been touched.
 *   4. Debit the points. If that still refuses - the ledger has other ceilings, and a
 *      corrupt record refuses everything - the raise is UNDONE and nothing moved.
 *
 * STEP 4's UNDO IS NOT DEAD CODE, and the tests drive it. It is reachable through
 * SpendPoints' lifetime-ceiling refusal, which is deliberately not duplicated into step 2:
 * affordability is the caller's question and the ledger's own ceilings are the ledger's, and
 * restating one inside the other is how the two drift apart. The undo is exact because
 * aRanks is known positive - the skill was at a level StatBlock accepted a moment ago, so
 * moving it back by the same amount is a move StatBlock accepts.
 *
 * THE BOUNDS ARE NOT RESTATED HERE. There is no "if level + ranks > max" line in this
 * function and there must never be one. StatBlock owns what a skill may hold; a copy of that
 * rule in this file is a copy that will one day disagree with the original, and the
 * character sheet would then depend on which code path was taken.
 */
inline Raise RaiseSkill(Advancement& aLedger, Stats::StatBlock& aBlock,
                        const AdvancementCosts& acCosts, uint32_t aSkillId, int32_t aRanks)
{
    Raise raise{};
    raise.PointsBefore = aLedger.Points;
    raise.PointsAfter = aLedger.Points;

    const auto quote = QuoteRaise(acCosts, aBlock, aSkillId, aRanks);

    if (!quote.Known)
    {
        /**
         * NoCostDefined is AMBIGUOUS and the ambiguity is worth resolving here.
         *
         * A sensible operator prices every rank up to the ceiling and no further, so a
         * character who is already AT the ceiling asks for a rank that has no price - and
         * the honest answer is "you are at the maximum", not "the server is misconfigured".
         * Those are different sentences and only one of them is somebody's fault.
         *
         * This file does not know where the ceiling is, and must not learn: the bound is
         * StatBlock's and a copy of it here is a copy that will one day disagree. So it
         * ASKS. The probe is the raise itself, immediately undone if it would have been
         * allowed, which means a refusal is byte-identical either way - and if StatBlock
         * accepts the move, the rank really is just unpriced and NoCostDefined stands.
         *
         * Only reachable with a positive aRanks, because every non-positive count left as
         * InvalidAmount above - so the negation below can never be INT32_MIN.
         */
        if (quote.Error == Result::NoCostDefined)
        {
            const auto probe = Stats::AdjustSkill(aBlock, aSkillId, aRanks);

            if (probe == Stats::Result::Success)
            {
                Stats::AdjustSkill(aBlock, aSkillId, -aRanks);
            }
            else
            {
                raise.Error = Result::SkillRefused;
                raise.SkillError = probe;
                return raise;
            }
        }

        raise.Error = quote.Error;
        return raise;
    }

    raise.Cost = quote.Total;
    raise.FromLevel = quote.FromLevel;
    raise.ToLevel = quote.ToLevel;

    if (!IsSane(aLedger))
    {
        raise.Error = Result::CorruptLedger;
        return raise;
    }

    if (aLedger.Points < quote.Total)
    {
        raise.Error = Result::InsufficientPoints;
        return raise;
    }

    const auto raised = Stats::AdjustSkill(aBlock, aSkillId, aRanks);

    if (raised != Stats::Result::Success)
    {
        raise.Error = Result::SkillRefused;
        raise.SkillError = raised;
        return raise;   // the points were never touched
    }

    const auto spent = SpendPoints(aLedger, quote.Total);

    if (spent != Result::Success)
    {
        // Put the skill back. aRanks is positive, so the negation is representable and the
        // level it returns to is one StatBlock accepted moments ago.
        Stats::AdjustSkill(aBlock, aSkillId, -aRanks);

        raise.Error = spent;
        return raise;
    }

    raise.PointsAfter = aLedger.Points;
    raise.Applied = true;
    return raise;
}

// ---------------------------------------------------------------------------------------
// The clock, for callers at the edge
// ---------------------------------------------------------------------------------------

/**
 * Wall-clock seconds, for the server tick to pass IN to the functions above.
 *
 * Nothing in this file calls it, and nothing in this file should. It is here so that call
 * sites have one definition of "now" rather than three, in the shape Medical.h already uses.
 */
inline int64_t ProgressionNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

/**
 * WITH_DEFAULT, like everything else in the record, so a save written before this system
 * existed loads as a ledger of zeroes - which, unlike StatBlock's all-zero case, is the
 * correct and complete answer for a character who has never earned a point. See the comment
 * on Advancement for why there is no sentinel here.
 *
 * INSIDE the namespace, and that is load-bearing. The NON_INTRUSIVE macro defines to_json
 * and from_json as free functions in whatever namespace it is invoked in, and nlohmann finds
 * them by argument-dependent lookup - which for Progression::Advancement searches
 * Progression and NOT the global namespace. Invoked outside, the functions exist, nothing
 * finds them, and the error is an unreadable wall of template notes about get_impl rather
 * than "no from_json". StatBlock.h carries the same warning; it is repeated rather than
 * referenced because the person who hits it will be reading this file.
 *
 * AdvancementCosts is NOT serialised, matching Stats::SkillCatalogue. It is configuration an
 * operator supplies, not character state, and round-tripping it through a save would make a
 * stale copy of the balance file part of every character record. CostEntry is serialisable
 * on its own so a loader can read a file into a vector and feed it through Define(), which
 * is the only path that validates.
 */
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SourceWindow, SourceId, WindowStart, Earned)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Advancement, Points, LifetimeAwarded, LifetimeSpent, Windows)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SourceCap, SourceId, PointsPerWindow)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GrindPolicy, WindowSeconds, Caps)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CostEntry, SkillId, FromLevel, Cost)

} // namespace Progression
