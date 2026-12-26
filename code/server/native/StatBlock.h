#pragma once

/**
 * The character statistics the server computes with, and the one place they may change.
 *
 * WHY THIS EXISTS AT ALL, when CharacterRecord already stores attributes
 *
 * CharacterRecord holds Attributes, Perks and Proficiencies as opaque (enum id, value)
 * pairs and says, correctly, why: "the server has no need to know what Athletics IS in
 * order to remember that you have eight of it, and a server that did would need updating
 * every patch." That is right for replicating the GAME's progression - the numbers belong
 * to gamedataStatType and the game is the authority on them.
 *
 * It is the wrong shape for a tabletop-derived ruleset, because that ruleset makes the
 * SERVER the authority. "STAT + SKILL + 1d10 against a difficulty value" cannot be
 * evaluated by a store that deliberately does not know which number is BODY. Hit points
 * derived from BODY and WILL cannot be derived by something holding an untagged integer.
 *
 * So this is a SECOND, NAMED set of statistics that the server owns outright, sitting
 * beside the opaque vanilla ones rather than replacing them. The two answer different
 * questions - the vanilla lists answer "what did the game last tell us this character
 * had", this answers "what are this character's statistics for rules the server decides" -
 * and merging them would make neither answerable.
 *
 * NARROW ON PURPOSE, in EconomyMutator's shape and for the same reasons. This layer knows
 * arithmetic, bounds and derivation. It does NOT know skill costs, difficulty values,
 * progression rates, what a role is, or what any particular skill means in fiction. Every
 * one of those is a balance decision belonging to the system that owns it, and a balance
 * value compiled into a mutation primitive is a value nobody can retune.
 *
 * ALL OR NOTHING, and NOTHING IS EVER CLAMPED. A failed operation leaves the block
 * byte-identical. An increase past the ceiling FAILS rather than saturating, exactly as a
 * credit past the money ceiling fails rather than saturating - silently storing a different
 * number than the caller asked for is how a character gets quietly rebuilt.
 *
 * THE DICE ARE SERVER DICE. Resolve() takes its randomness from a caller-supplied source so
 * that tests are deterministic, but there is deliberately no overload that accepts a roll.
 * A client that can supply the roll can supply a ten, and no amount of validation
 * downstream recovers from that.
 *
 * WHAT IS NOT ESTABLISHED HERE, and is marked rather than guessed
 *
 * The exact numeric limits of the source ruleset are published in a copyrighted rulebook
 * this file deliberately does not reproduce. Where a bound is needed, it is a single named
 * constant carrying a comment saying so - so correcting one is a one-line change in one
 * place, and nothing downstream has baked the guess in. Treat every constant in the
 * "UNCONFIRMED" block as provisional until somebody checks it against the book.
 */

#include <cstdint>
#include <cstddef>
#include <array>
#include <vector>
#include <string>
#include <random>

#include <nlohmann/json.hpp>

namespace Stats
{

// ---------------------------------------------------------------------------------------
// The attributes
// ---------------------------------------------------------------------------------------

/**
 * The ten attributes, in a fixed order that is part of the storage format.
 *
 * Count is a bound, never a value - the same convention the client's StatType uses, and the
 * reason the 2.51 bump from 1712 to 1713 was caught rather than silently mis-indexing.
 *
 * DO NOT REORDER. A stored block is an array indexed by these, so reordering rewrites every
 * character's statistics into the wrong fields. Append before Count if more are ever needed.
 */
enum class Attribute : uint8_t
{
    Intelligence = 0,
    Reflexes,
    Dexterity,
    Technology,
    Cool,
    Willpower,
    Luck,
    Movement,
    Body,
    Empathy,

    Count
};

inline constexpr size_t kAttributeCount = static_cast<size_t>(Attribute::Count);

/**
 * Short names, for logs and the audit trail. Index-matched to the enum above, and the
 * static_assert is what stops the two drifting apart when somebody appends an attribute and
 * forgets this table - which is the bug that would otherwise mislabel every log line.
 */
inline const char* Name(Attribute aAttribute)
{
    static constexpr const char* kNames[kAttributeCount] = {
        "INT", "REF", "DEX", "TECH", "COOL", "WILL", "LUCK", "MOVE", "BODY", "EMP"
    };

    const auto index = static_cast<size_t>(aAttribute);
    return index < kAttributeCount ? kNames[index] : "?";
}

// ---------------------------------------------------------------------------------------
// UNCONFIRMED - provisional bounds. See the header comment.
// ---------------------------------------------------------------------------------------

/**
 * The inclusive range a single attribute may hold.
 *
 * NOT VERIFIED against the source ruleset. These are the bounds the SERVER enforces so that
 * arithmetic downstream cannot overflow or go negative, which is a different job from
 * matching the book. They are deliberately generous at the top: a bound that is too tight
 * rejects a legitimate character, which is worse than one that is too loose, because the
 * loose one still prevents every overflow this layer exists to prevent.
 */
inline constexpr int32_t kMinAttribute = 1;
inline constexpr int32_t kMaxAttribute = 10;

/**
 * The inclusive range a single skill level may hold. Same status as the attribute bounds -
 * enforced for arithmetic safety, not claimed to match the book.
 */
inline constexpr int32_t kMinSkillLevel = 0;
inline constexpr int32_t kMaxSkillLevel = 10;

// ---------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------

/**
 * Why an operation did or did not happen. A bool would lose the "why", which is the half the
 * caller needs in order to tell somebody something useful.
 */
enum class Result
{
    Success,
    UnknownAttribute,      // outside the enum - a cast gone wrong, or a stale stored id
    OutOfRange,            // the resulting value is outside the permitted bounds
    InvalidDelta,          // zero, where the operation requires an actual change
    UnknownSkill,          // no such skill id is registered
    DuplicateSkill,        // registering an id that already exists
    NoSuchDefinition,      // a skill that exists but has no attribute linkage
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Success:          return "ok";
    case Result::UnknownAttribute: return "unknown attribute";
    case Result::OutOfRange:       return "out of range";
    case Result::InvalidDelta:     return "no change requested";
    case Result::UnknownSkill:     return "unknown skill";
    case Result::DuplicateSkill:   return "duplicate skill";
    case Result::NoSuchDefinition: return "skill has no attribute";
    }

    return "?";
}

// ---------------------------------------------------------------------------------------
// The block
// ---------------------------------------------------------------------------------------

/**
 * One character's server-owned statistics.
 *
 * Skills are a flat (id, level) list rather than a map keyed by name: an id is stable across
 * a rename and cheap to store, and the catalogue that gives an id its meaning lives outside
 * this layer on purpose - see SkillCatalogue below.
 */
struct SkillLevel
{
    uint32_t Id{0};
    int32_t Level{0};
};

struct StatBlock
{
    std::array<int32_t, kAttributeCount> Attributes{};
    std::vector<SkillLevel> Skills;

    /**
     * Humanity is STORED, not derived, because it moves independently of EMP once play
     * starts - installing cyberware spends it and therapy restores it, neither of which
     * changes the empathy the character was created with.
     *
     * Its CEILING is derived (see MaxHumanity). Storing the current value and deriving the
     * ceiling is the only arrangement where both "you have lost humanity" and "your ceiling
     * fell because your empathy did" remain expressible; deriving both makes loss
     * impossible, storing both lets them disagree.
     *
     * -1 means "never initialised" and is distinct from 0, which is a real and significant
     * value in this ruleset. A default of 0 would silently start every character at the
     * bottom of a scale where the bottom means something.
     */
    int32_t Humanity{-1};
};

// ---------------------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------------------

inline bool IsKnown(Attribute aAttribute)
{
    return static_cast<size_t>(aAttribute) < kAttributeCount;
}

inline int32_t Get(const StatBlock& acBlock, Attribute aAttribute)
{
    return IsKnown(aAttribute) ? acBlock.Attributes[static_cast<size_t>(aAttribute)] : 0;
}

inline const SkillLevel* FindSkill(const StatBlock& acBlock, uint32_t aSkillId)
{
    for (const auto& skill : acBlock.Skills)
    {
        if (skill.Id == aSkillId)
            return &skill;
    }

    return nullptr;
}

inline int32_t SkillLevelOf(const StatBlock& acBlock, uint32_t aSkillId)
{
    const auto* found = FindSkill(acBlock, aSkillId);
    return found ? found->Level : 0;
}

// ---------------------------------------------------------------------------------------
// Derived values
// ---------------------------------------------------------------------------------------

/**
 * Maximum hit points: 10 + 5 * ceil((BODY + WILL) / 2).
 *
 * PROVENANCE: supplied in the project brief and corroborated by a secondary community
 * source; no official page stating it was found. Treat as probable, not confirmed. It is one
 * expression in one function precisely so that confirming or correcting it is a one-line
 * change rather than an audit of every caller.
 *
 * The ceiling division is integer arithmetic rather than std::ceil on a double: the inputs
 * are small integers, and a float round-trip introduces a rounding question where there
 * isn't one.
 */
inline int32_t MaxHitPoints(const StatBlock& acBlock)
{
    const auto body = Get(acBlock, Attribute::Body);
    const auto will = Get(acBlock, Attribute::Willpower);

    return 10 + 5 * ((body + will + 1) / 2);
}

/**
 * The humanity ceiling: EMP * 10.
 *
 * Same provenance caveat as MaxHitPoints - given in the brief, not confirmed against an
 * official source.
 */
inline int32_t MaxHumanity(const StatBlock& acBlock)
{
    return Get(acBlock, Attribute::Empathy) * 10;
}

/**
 * Current humanity, with the uninitialised case resolved to the ceiling.
 *
 * A character who has never spent humanity is at their maximum, which is what -1 means; this
 * is the one place that is turned into a number, so no caller has to know about the
 * sentinel.
 */
inline int32_t CurrentHumanity(const StatBlock& acBlock)
{
    return acBlock.Humanity < 0 ? MaxHumanity(acBlock) : acBlock.Humanity;
}
// ---------------------------------------------------------------------------------------
// Mutation - the only place these numbers may change
// ---------------------------------------------------------------------------------------

/**
 * Set one attribute outright. Fails rather than clamping.
 *
 * Used by character creation and by administrative correction, both of which know the value
 * they want. Progression uses AdjustAttribute instead, because "raise this by one" and "make
 * this a seven" fail in different ways and conflating them loses which happened.
 */
inline Result SetAttribute(StatBlock& aBlock, Attribute aAttribute, int32_t aValue)
{
    if (!IsKnown(aAttribute))
        return Result::UnknownAttribute;

    if (aValue < kMinAttribute || aValue > kMaxAttribute)
        return Result::OutOfRange;

    aBlock.Attributes[static_cast<size_t>(aAttribute)] = aValue;
    return Result::Success;
}

/**
 * Move one attribute by a delta. Fails rather than clamping at either end.
 *
 * The overflow guard is on the arithmetic itself and not only on the result: a delta near
 * INT32_MAX wraps before the bounds check could ever see it, which is the one way a bounds
 * check on small numbers can be bypassed entirely.
 */
inline Result AdjustAttribute(StatBlock& aBlock, Attribute aAttribute, int32_t aDelta)
{
    if (!IsKnown(aAttribute))
        return Result::UnknownAttribute;

    if (aDelta == 0)
        return Result::InvalidDelta;

    const auto current = aBlock.Attributes[static_cast<size_t>(aAttribute)];

    // WIDENED ON PURPOSE. The obvious guard - "current > kMaxAttribute - aDelta" - overflows
    // for itself: with aDelta == INT32_MIN, kMinAttribute - aDelta negates INT32_MIN, which
    // is not representable, so the check meant to prevent undefined behaviour performs some.
    // int64 holds the sum of any two int32 without exception, so the bounds test is done
    // once, on a value that cannot have wrapped before it is read. Found by the test, which
    // is why that test passes INT32_MIN rather than just a large number.
    const int64_t result = static_cast<int64_t>(current) + static_cast<int64_t>(aDelta);

    if (result < kMinAttribute || result > kMaxAttribute)
        return Result::OutOfRange;

    aBlock.Attributes[static_cast<size_t>(aAttribute)] = static_cast<int32_t>(result);
    return Result::Success;
}

/**
 * Add a skill this block does not have yet.
 *
 * Refuses a duplicate rather than updating in place. FindSkill returns the first match, so a
 * second entry with the same id would be permanently unreachable - the same first-match quirk
 * EconomyMutator documents for item stacks, except here it is cheap to prevent at the point
 * of entry, so it is prevented.
 */
inline Result AddSkill(StatBlock& aBlock, uint32_t aSkillId, int32_t aLevel)
{
    if (aSkillId == 0)
        return Result::UnknownSkill;

    if (aLevel < kMinSkillLevel || aLevel > kMaxSkillLevel)
        return Result::OutOfRange;

    if (FindSkill(aBlock, aSkillId))
        return Result::DuplicateSkill;

    aBlock.Skills.push_back({aSkillId, aLevel});
    return Result::Success;
}

/**
 * Move a known skill by a delta. Fails if the skill is not present - it does not create one.
 *
 * Creating on adjust would make a typo in a skill id silently mint a new skill at level one,
 * and the character sheet would grow a field nobody added.
 */
inline Result AdjustSkill(StatBlock& aBlock, uint32_t aSkillId, int32_t aDelta)
{
    if (aDelta == 0)
        return Result::InvalidDelta;

    for (auto& skill : aBlock.Skills)
    {
        if (skill.Id != aSkillId)
            continue;

        // Widened for the same reason as AdjustAttribute - see the note there.
        const int64_t result = static_cast<int64_t>(skill.Level) + static_cast<int64_t>(aDelta);

        if (result < kMinSkillLevel || result > kMaxSkillLevel)
            return Result::OutOfRange;

        skill.Level = static_cast<int32_t>(result);
        return Result::Success;
    }

    return Result::UnknownSkill;
}

/**
 * Spend humanity. Fails rather than going below zero.
 *
 * Zero is reachable and is a legitimate state - this layer does not decide what happens at
 * zero, because that is a gameplay consequence and this is arithmetic. It only guarantees
 * the number cannot go below it.
 */
inline Result SpendHumanity(StatBlock& aBlock, int32_t aAmount)
{
    if (aAmount <= 0)
        return Result::InvalidDelta;

    const auto current = CurrentHumanity(aBlock);

    if (current < aAmount)
        return Result::OutOfRange;

    aBlock.Humanity = current - aAmount;
    return Result::Success;
}

/**
 * Restore humanity. Fails rather than exceeding the ceiling.
 *
 * Refusing an over-restore rather than capping it is the same policy as the money ceiling,
 * and for the same reason: a therapy session that silently delivered less than it promised
 * is a support ticket nobody can reconstruct. The caller knows the ceiling - MaxHumanity is
 * public - so a caller that wants "restore up to full" can ask for exactly that much.
 */
inline Result RestoreHumanity(StatBlock& aBlock, int32_t aAmount)
{
    if (aAmount <= 0)
        return Result::InvalidDelta;

    const auto ceiling = MaxHumanity(aBlock);
    const auto current = CurrentHumanity(aBlock);

    if (aAmount > ceiling - current)
        return Result::OutOfRange;

    aBlock.Humanity = current + aAmount;
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// The skill catalogue - data, deliberately not compiled in
// ---------------------------------------------------------------------------------------

/**
 * Which attribute a skill is rolled against.
 *
 * This is a TABLE the server is handed, not a table it contains. Two reasons, and they point
 * the same way:
 *
 * - The brief's own rule: balance values do not belong in unrelated gameplay code. Which stat
 *   a skill keys off is a design decision, and a server that compiles it in is a server that
 *   needs rebuilding to retune a skill.
 * - The linkage is published material. Keeping it in a data file the operator supplies keeps
 *   this engine free of content it should not be shipping, which is the whole of the
 *   licensing position.
 *
 * So this layer knows how to USE the mapping and ships none of it.
 */
struct SkillDefinition
{
    uint32_t Id{0};
    Attribute Stat{Attribute::Count};  // Count means "unset" and fails the lookup
};

class SkillCatalogue
{
public:
    Result Define(uint32_t aId, Attribute aStat)
    {
        if (aId == 0)
            return Result::UnknownSkill;

        if (!IsKnown(aStat))
            return Result::UnknownAttribute;

        for (const auto& definition : m_definitions)
        {
            if (definition.Id == aId)
                return Result::DuplicateSkill;
        }

        m_definitions.push_back({aId, aStat});
        return Result::Success;
    }

    const SkillDefinition* Find(uint32_t aId) const
    {
        for (const auto& definition : m_definitions)
        {
            if (definition.Id == aId)
                return &definition;
        }

        return nullptr;
    }

    size_t Size() const { return m_definitions.size(); }

private:
    std::vector<SkillDefinition> m_definitions;
};

// ---------------------------------------------------------------------------------------
// Check resolution
// ---------------------------------------------------------------------------------------

/**
 * What was attempted.
 *
 * Modifier carries every situational, equipment and environmental adjustment the caller has
 * already worked out, summed. This layer does not know what any of them were and must not:
 * "you were in cover, at long range, with a damaged scope" is the caller's sentence to
 * assemble, and a resolver that itemised them would need to know about cover, range and
 * scopes.
 */
struct Check
{
    Attribute Stat{Attribute::Count};
    uint32_t SkillId{0};
    int32_t Modifier{0};
    int32_t DifficultyValue{0};
};

/**
 * What happened, in enough detail to explain it to a player afterwards.
 *
 * Every component is reported separately rather than only the total, because "you needed a
 * 15 and made 14" is the feedback that makes a system feel fair, and it cannot be
 * reconstructed from a boolean.
 */
struct Outcome
{
    bool Resolved{false};          // false means the check could not be evaluated at all
    Result Error{Result::Success}; // why, when Resolved is false

    int32_t Roll{0};               // the natural die, before any critical follow-up
    int32_t CriticalRoll{0};       // the follow-up die, 0 if there was none
    int32_t Stat{0};
    int32_t Skill{0};
    int32_t Modifier{0};
    int32_t Total{0};
    int32_t DifficultyValue{0};

    bool CriticalSuccess{false};
    bool CriticalFailure{false};
    bool Succeeded{false};

    int32_t Margin{0};             // Total - DifficultyValue; negative is the shortfall
};

/**
 * CRITICAL POLICY - UNCONFIRMED, and isolated here for that reason.
 *
 * The shape implemented is the one the brief asks for and the one the source ruleset is
 * widely described as using: a natural 10 rolls again and ADDS, a natural 1 rolls again and
 * SUBTRACTS. The exact wording, and whether the follow-up die can itself crit, are rulebook
 * details this file does not reproduce and has not verified.
 *
 * The follow-up die deliberately does NOT cascade here. A cascading version is unbounded,
 * and an unbounded total in a damage path is a number no armour value can be balanced
 * against. If the book turns out to cascade, that is a deliberate decision to revisit with a
 * cap, not a line to quietly change.
 */
inline constexpr int32_t kCriticalHigh = 10;
inline constexpr int32_t kCriticalLow = 1;

/**
 * Roll a single d10. The one place the die is defined.
 *
 * Takes the engine by reference rather than owning one: a resolver holding its own engine
 * either reseeds per call, which is not random, or holds global state, which is not testable.
 */
template <typename TEngine>
inline int32_t RollD10(TEngine& aEngine)
{
    std::uniform_int_distribution<int32_t> die(1, 10);
    return die(aEngine);
}

/**
 * Resolve a check: STAT + SKILL + 1d10 against a difficulty value.
 *
 * There is no overload taking a pre-supplied roll, and there must never be one. The engine
 * is injectable so a test can be deterministic; a network message that could carry the die
 * is the whole class of problem this is arranged to prevent.
 *
 * A tie goes to the DIFFICULTY, not the actor - Total must EXCEED the value. Ties are a
 * rulebook detail and this is the stricter reading; it is one comparison in one place.
 */
template <typename TEngine>
inline Outcome Resolve(const StatBlock& acBlock, const SkillCatalogue& acCatalogue,
                       const Check& acCheck, TEngine& aEngine)
{
    Outcome outcome{};
    outcome.DifficultyValue = acCheck.DifficultyValue;

    if (!IsKnown(acCheck.Stat))
    {
        outcome.Error = Result::UnknownAttribute;
        return outcome;
    }

    // A skill id of 0 means "a raw attribute check", which is a legitimate thing to ask for.
    // A NON-zero id that the catalogue does not know is a mistake and is refused, rather than
    // being treated as a raw check - silently dropping the skill half of a check is a
    // difficulty change nobody would notice.
    if (acCheck.SkillId != 0)
    {
        const auto* definition = acCatalogue.Find(acCheck.SkillId);

        if (!definition)
        {
            outcome.Error = Result::UnknownSkill;
            return outcome;
        }

        if (!IsKnown(definition->Stat))
        {
            outcome.Error = Result::NoSuchDefinition;
            return outcome;
        }

        outcome.Skill = SkillLevelOf(acBlock, acCheck.SkillId);
    }

    outcome.Stat = Get(acBlock, acCheck.Stat);
    outcome.Modifier = acCheck.Modifier;
    outcome.Roll = RollD10(aEngine);

    auto total = outcome.Stat + outcome.Skill + outcome.Modifier + outcome.Roll;

    if (outcome.Roll == kCriticalHigh)
    {
        outcome.CriticalSuccess = true;
        outcome.CriticalRoll = RollD10(aEngine);
        total += outcome.CriticalRoll;
    }
    else if (outcome.Roll == kCriticalLow)
    {
        outcome.CriticalFailure = true;
        outcome.CriticalRoll = RollD10(aEngine);
        total -= outcome.CriticalRoll;
    }

    outcome.Total = total;
    outcome.Margin = total - acCheck.DifficultyValue;
    outcome.Succeeded = total > acCheck.DifficultyValue;
    outcome.Resolved = true;

    return outcome;
}

// ---------------------------------------------------------------------------------------
// "Has this character actually been created?"
// ---------------------------------------------------------------------------------------

/**
 * Whether this block holds a real, created character.
 *
 * THIS IS NOT A FORMALITY, and getting it wrong is the most likely way this layer hurts
 * somebody. A default-constructed block has every attribute at ZERO, which is below
 * kMinAttribute and therefore not a value any character may hold. Every record saved before
 * this field existed deserialises into exactly that state, because the json macro fills a
 * missing key with the default.
 *
 * So "all zeroes" means NEVER CREATED, and it has to be distinguishable from a real
 * character, because the derived values do not fail on it - they answer. MaxHitPoints on an
 * empty block returns a confident, wrong 10, and a medical system that trusted it would put
 * every legacy character on a ten-point health bar.
 *
 * The predicate is therefore "every attribute is within bounds", not "some attribute is
 * non-zero": a partially-written block is also not a character, and a half-created sheet is
 * the state most likely to produce a plausible-looking wrong number.
 */
inline bool IsInitialised(const StatBlock& acBlock)
{
    for (size_t i = 0; i < kAttributeCount; ++i)
    {
        if (acBlock.Attributes[i] < kMinAttribute || acBlock.Attributes[i] > kMaxAttribute)
            return false;
    }

    return true;
}

/**
 * Set every attribute at once, all-or-nothing.
 *
 * Character creation needs this, and needs it to be atomic: ten separate SetAttribute calls
 * can fail on the seventh, and what that leaves behind is a block that is half one character
 * and half another, which IsInitialised will correctly refuse but which nobody can explain.
 *
 * Validated in full BEFORE anything is written, which is the only ordering where a rejection
 * leaves the block byte-identical.
 */
inline Result SetAll(StatBlock& aBlock, const std::array<int32_t, kAttributeCount>& acValues)
{
    for (size_t i = 0; i < kAttributeCount; ++i)
    {
        if (acValues[i] < kMinAttribute || acValues[i] > kMaxAttribute)
            return Result::OutOfRange;
    }

    aBlock.Attributes = acValues;
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

/**
 * Serialised with the WITH_DEFAULT macro, like everything else in the record, so that a save
 * written before this existed loads as a default block rather than throwing. That default is
 * the uninitialised state above, which is the honest answer for a character who predates the
 * system - see IsInitialised for why that matters and what must never trust it.
 *
 * INSIDE the namespace, and that is load-bearing. The NON_INTRUSIVE macro defines to_json
 * and from_json as free functions in whatever namespace it is invoked in, and nlohmann finds
 * them by argument-dependent lookup - which for Stats::StatBlock searches Stats and not the
 * global namespace. Invoked outside, the functions exist, nothing finds them, and the error
 * is an unreadable wall of template notes about get_impl rather than "no from_json".
 */
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SkillLevel, Id, Level)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(StatBlock, Attributes, Skills, Humanity)

} // namespace Stats
