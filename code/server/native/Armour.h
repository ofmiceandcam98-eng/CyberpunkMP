#pragma once

/**
 * Armour and damage mitigation, server-owned, and the one place armour may change.
 *
 * WHAT THIS IS
 *
 * The arithmetic that turns a raw incoming damage number into a final one: stopping power
 * per armour location, penetration from the attack side, ablation when armour stops a hit,
 * and repair up to a maximum. It sits beside StatBlock.h and is the same kind of thing - a
 * SERVER-OWNED ruleset layer, in the server's own units, answering a question the game
 * cannot be asked to answer on a client's behalf.
 *
 * WHERE IT FITS, AND THE TRAP TO AVOID
 *
 * Combat.reds states the combat philosophy and it is not negotiable: INTERCEPT, DO NOT
 * REPLACE. The game computes the hit, the body part, the damage type and a damage number;
 * the client REPORTS that, the server validates and replicates, and the authoritative answer
 * comes back as NotifyDamageResult. Nothing here changes that. This layer does not detect
 * hits, does not know what a weapon is, and is never reached by a network message - it is
 * called by the server system that has already decided a hit is legitimate, exactly as
 * EconomyMutator is called only after a sale has been validated.
 *
 * THE TRAP, AND IT IS A REAL ONE. Combat.reds says in so many words that the damage number
 * it sends has already had the GAME's armour and resistances applied to it:
 *
 *     "armour and resistances have already been applied by this point, which is precisely
 *      why taking the game's number is better than recomputing it"
 *
 * So feeding that number straight into this layer mitigates it TWICE - once by Cyberpunk's
 * own armour system on the attacker's machine, once by this. That is a design decision for
 * the system that calls Mitigate, and it is deliberately NOT made here: this layer takes
 * whatever the caller calls raw and is honest about what it did to it. But the hazard is
 * written down here rather than discovered in a balance pass, because a double-mitigated
 * damage model looks like "bullets feel weak" and not like a bug.
 *
 * NARROW ON PURPOSE, in StatBlock's and EconomyMutator's shape. This layer knows
 * subtraction, bounds and ablation. It does NOT know armour items, what any armour type
 * stops, which body part a hit-shape name maps to, what a damage type is, or how much
 * penetration a weapon has. Every one of those is either a balance decision or published
 * content, and both belong outside - see ArmourCatalogue, which ships EMPTY on purpose.
 *
 * ALL OR NOTHING, AND NOTHING THE CALLER ASKED FOR IS EVER CLAMPED. A refused operation
 * leaves the set byte-identical. A repair past the maximum FAILS rather than topping up to
 * the maximum, exactly as a credit past the money ceiling fails rather than saturating.
 *
 * INTEGERS ONLY IN THE DAMAGE PATH, and this is a decision rather than a habit:
 *
 *  - HealthComponent stores Health as a float because that is the unit the game reports in.
 *    The conversion from that float to an integer damage value happens ONCE, at the edge,
 *    in the caller - and the caller owns the rounding direction, because rounding is a
 *    balance decision. Note the consequence: a sub-one-point hit rounded down becomes zero,
 *    and Mitigate REFUSES a zero, so the edge has to decide what a graze is. That is the
 *    right place to decide it; it is the wrong place to be surprised by it.
 *  - Floating-point subtraction is not associative, so a server and a client that sum the
 *    same reported components can disagree in the last bit - and the whole point of the
 *    report below is that somebody can check the arithmetic. A report whose parts do not
 *    quite add up is worse than no report.
 *  - Ablation is a count of hits absorbed. There is no fractional point of armour.
 *
 * WHAT IS NOT ESTABLISHED HERE, and is marked rather than guessed
 *
 * The source ruleset is published in a copyrighted rulebook, and R. Talsorian's homebrew
 * policy does not permit reproducing their rules text or stat blocks. What is implemented
 * here is PROCEDURE - the arithmetic of how stopping power, penetration and ablation relate
 * - and no CONTENT: there is no armour table, no stopping-power value for any armour type,
 * and no descriptive text from any book. Every numeric policy value sits in the single
 * "UNCONFIRMED" block below, enforced for arithmetic safety and NOT claimed to match the
 * book, so correcting one is a one-line change in one place.
 */

#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <array>
#include <vector>

#include <nlohmann/json.hpp>

namespace Armour
{

// ---------------------------------------------------------------------------------------
// Where armour is worn
// ---------------------------------------------------------------------------------------

/**
 * The armour locations, in a fixed order that is part of the storage format.
 *
 * HEAD AND BODY ARE SEPARATE PIECES, each with their own stopping power, their own ablation
 * and their own repair ceiling. They are not two views of one number: a helmet that has been
 * shot to pieces must not make a vest weaker, and the commonest thing a player wants to know
 * after a fight is which of the two is gone.
 *
 * Count is a bound, never a value - the same convention Stats::Attribute uses.
 *
 * DO NOT REORDER. A stored set is an array indexed by these, so reordering rewrites every
 * character's armour into the wrong slot. Append before Count if more locations are ever
 * needed; arms and legs are the obvious next two and nothing here assumes there are only
 * two.
 *
 * WHICH LOCATION A HIT LANDED ON IS NOT DECIDED HERE. Combat.reds sends a hit zone as the
 * truncated hash of the engine's own hit-shape CName, and records that the vocabulary of
 * those names cannot be read statically and is still being learned from live hits. Mapping
 * a hash to a location is therefore data that is still being gathered, and compiling a guess
 * at it into the mitigation layer would bake today's incomplete list into the one place that
 * is hardest to change later. The caller resolves the zone and passes a Location.
 */
enum class Location : uint8_t
{
    Head = 0,
    Body,

    Count
};

inline constexpr size_t kLocationCount = static_cast<size_t>(Location::Count);

/**
 * Short names, for logs and the audit trail. Index-matched to the enum above; the same
 * drift hazard Stats::Name documents applies, and the same out-of-range answer is given.
 */
inline const char* Name(Location aLocation)
{
    static constexpr const char* kNames[kLocationCount] = {"head", "body"};

    const auto index = static_cast<size_t>(aLocation);
    return index < kLocationCount ? kNames[index] : "?";
}

inline bool IsKnown(Location aLocation)
{
    return static_cast<size_t>(aLocation) < kLocationCount;
}

// ---------------------------------------------------------------------------------------
// UNCONFIRMED - provisional policy values. See the header comment.
// ---------------------------------------------------------------------------------------

/**
 * The inclusive range a single piece's stopping power may hold.
 *
 * NOT VERIFIED against the source ruleset, and deliberately not derived from any published
 * armour. These are the bounds the SERVER enforces so that the arithmetic downstream cannot
 * go negative or overflow, which is a different job from matching the book. Generous at the
 * top on purpose: a ceiling that is too tight rejects a legitimate piece of armour, which is
 * worse than one that is too loose, because the loose one still prevents every bad state
 * this bound exists to prevent.
 *
 * Zero is the floor and it is a real value - see ArmourPiece for what zero means.
 */
inline constexpr int32_t kMinStoppingPower = 0;
inline constexpr int32_t kMaxStoppingPower = 100;

/**
 * How much stopping power one absorbed hit costs the piece that absorbed it.
 *
 * NOT VERIFIED. Ablation is PER HIT and not per point of damage, and that part is a
 * deliberate decision rather than an unverified one: per-point ablation makes one large hit
 * destroy a vest outright and turns ablation into a second damage scale that nobody has
 * tuned against the first. Per-hit means armour wears out at a rate set by how often you are
 * shot, which is the behaviour the ablation rule exists to produce.
 *
 * The VALUE of one is the unverified half. It is also the value that makes the no-clamp
 * discipline exact: ablation only ever fires when the piece had at least one point left, so
 * at one point per hit the subtraction can never go below the floor. Raising it means the
 * min() in Mitigate starts doing real work - it is already written and already reported, but
 * read that comment before changing this number.
 */
inline constexpr int32_t kAblationPerStoppedHit = 1;

/**
 * Whether armour that has been ablated all the way to zero can be repaired at all, or must
 * be replaced.
 *
 * NOT VERIFIED, and the permissive reading is the default ON PURPOSE. The restrictive
 * reading - destroyed armour is gone and a repair cannot bring it back - is a plausible rule
 * and may well be the real one, but it is a rule that DESTROYS A PLAYER'S PROPERTY, and
 * guessing in that direction costs somebody an item they paid for. Guessing in this
 * direction costs a balance pass. Flip the constant when somebody has checked the book; the
 * refusal path is written and tested, it is simply not armed.
 */
inline constexpr bool kDestroyedArmourIsRepairable = true;

// ---------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------

/**
 * Why an operation did or did not happen. A bool would lose the "why", which is the half the
 * caller needs in order to tell somebody something useful - "that armour is already as good
 * as it gets" and "you are not wearing any" are different sentences.
 */
enum class Result
{
    Success,
    UnknownLocation,     // outside the enum - a cast gone wrong, or a stale stored id
    InvalidAmount,       // zero or negative where the operation requires an actual amount
    InvalidPenetration,  // a negative penetration value, which is not a thing an attack has
    OutOfRange,          // the resulting value is outside the permitted bounds
    NotEquipped,         // there is no armour in that location to operate on
    Destroyed,           // the piece is at zero and this ruleset does not repair those
    CorruptArmour,       // the STORED state is outside the bounds; refused rather than used
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Success:            return "ok";
    case Result::UnknownLocation:    return "unknown armour location";
    case Result::InvalidAmount:      return "invalid amount";
    case Result::InvalidPenetration: return "invalid penetration";
    case Result::OutOfRange:         return "out of range";
    case Result::NotEquipped:        return "no armour equipped there";
    case Result::Destroyed:          return "armour is destroyed and cannot be repaired";
    case Result::CorruptArmour:      return "stored armour state is out of bounds";
    }

    return "?";
}

// ---------------------------------------------------------------------------------------
// The armour itself
// ---------------------------------------------------------------------------------------

/**
 * One worn piece.
 *
 * ZERO SP AND NO ARMOUR ARE DIFFERENT STATES, and keeping them apart is the reason this is
 * two numbers rather than one.
 *
 *   - MaxStoppingPower == 0 means NOTHING IS WORN in that location. There is no item.
 *   - MaxStoppingPower > 0 with StoppingPower == 0 means the item is WORN AND DESTROYED. It
 *     stops nothing, but it exists, it occupies the slot, and it can be repaired back up to
 *     its maximum (subject to kDestroyedArmourIsRepairable).
 *
 * Arithmetically the two are identical - both stop exactly zero damage, and Mitigate does
 * not branch on them. They are kept apart because everything AROUND the arithmetic needs the
 * difference: "your vest is finished, get it repaired" and "you are not wearing a vest" are
 * different sentences, a repair is valid in one state and meaningless in the other, and a UI
 * that cannot tell them apart will show an empty slot for an item the player is still
 * carrying. Collapsing them into a single number would save four bytes and lose all of that.
 *
 * MaxStoppingPower is ALSO the repair ceiling, and that is the whole of "a maximum beyond
 * which armour cannot be repaired": a piece repairs back to as-new and no further. A ruleset
 * where the as-new value itself degrades with each repair is a real variant and is NOT
 * implemented - it would need a third number, and inventing one unverified is worse than
 * leaving the hook off.
 */
struct ArmourPiece
{
    int32_t StoppingPower{0};
    int32_t MaxStoppingPower{0};
};

inline bool IsEquipped(const ArmourPiece& acPiece)
{
    return acPiece.MaxStoppingPower > 0;
}

inline bool IsDestroyed(const ArmourPiece& acPiece)
{
    return IsEquipped(acPiece) && acPiece.StoppingPower <= 0;
}

/**
 * Whether a piece's stored numbers are ones this layer is willing to compute with.
 *
 * THIS IS NOT A FORMALITY. Nothing stops a hand-built struct, a hand-edited save, or a
 * future deserialiser from presenting a NEGATIVE stopping power, and a negative SP would
 * make Mitigate ADD damage - the one outcome this layer promises can never happen. The
 * invariant is therefore checked on the way in rather than assumed, and a set that fails it
 * is refused rather than quietly repaired: silently rewriting somebody's armour is how a
 * corrupt record becomes a permanent one.
 */
inline bool IsSane(const ArmourPiece& acPiece)
{
    if (acPiece.MaxStoppingPower < kMinStoppingPower || acPiece.MaxStoppingPower > kMaxStoppingPower)
        return false;

    if (acPiece.StoppingPower < kMinStoppingPower || acPiece.StoppingPower > kMaxStoppingPower)
        return false;

    // Current above as-new is not a state any operation here can produce, so seeing one means
    // the record came from somewhere else and should not be trusted to be right about the
    // rest of it either.
    return acPiece.StoppingPower <= acPiece.MaxStoppingPower;
}

/**
 * Everything one combatant is wearing.
 *
 * A default-constructed set is somebody in their underwear - every piece at zero/zero, which
 * IsEquipped correctly reports as nothing worn. That is the right default for a legacy
 * record that predates this field, and unlike Stats::StatBlock there is no "never
 * initialised" sentinel to distinguish, because "wearing nothing" is a completely ordinary
 * state and needs no special case.
 */
struct ArmourSet
{
    std::array<ArmourPiece, kLocationCount> Pieces{};
};

inline const ArmourPiece* Find(const ArmourSet& acSet, Location aLocation)
{
    return IsKnown(aLocation) ? &acSet.Pieces[static_cast<size_t>(aLocation)] : nullptr;
}

inline int32_t StoppingPowerAt(const ArmourSet& acSet, Location aLocation)
{
    const auto* pPiece = Find(acSet, aLocation);
    return pPiece ? pPiece->StoppingPower : 0;
}

inline bool IsSane(const ArmourSet& acSet)
{
    for (size_t i = 0; i < kLocationCount; ++i)
    {
        if (!IsSane(acSet.Pieces[i]))
            return false;
    }

    return true;
}

// ---------------------------------------------------------------------------------------
// Mutation - the only place armour may change
// ---------------------------------------------------------------------------------------

/**
 * Put armour on, as new.
 *
 * Takes the stopping power as an argument rather than looking it up, because what an item
 * stops is data the server is handed (ArmourCatalogue) and not something this layer knows.
 *
 * Equipping sets current AND maximum: a piece arrives undamaged, and a caller that wants to
 * restore a part-worn piece from a save writes the struct directly rather than equipping and
 * then ablating it back down to where it was.
 *
 * Zero is refused rather than treated as "take it off". Unequip says that, and an Equip that
 * silently meant the opposite of equipping is the kind of overload that costs an evening.
 */
inline Result Equip(ArmourSet& aSet, Location aLocation, int32_t aStoppingPower)
{
    if (!IsKnown(aLocation))
        return Result::UnknownLocation;

    if (aStoppingPower <= 0)
        return Result::InvalidAmount;

    if (aStoppingPower > kMaxStoppingPower)
        return Result::OutOfRange;

    auto& piece = aSet.Pieces[static_cast<size_t>(aLocation)];

    piece.StoppingPower = aStoppingPower;
    piece.MaxStoppingPower = aStoppingPower;
    return Result::Success;
}

/**
 * Take armour off. Refuses when there is nothing there, rather than succeeding vacuously:
 * "the slot is now empty" and "the slot was already empty" are different answers, and a
 * caller unequipping an item it believes exists wants to know when it does not.
 */
inline Result Unequip(ArmourSet& aSet, Location aLocation)
{
    if (!IsKnown(aLocation))
        return Result::UnknownLocation;

    auto& piece = aSet.Pieces[static_cast<size_t>(aLocation)];

    if (!IsEquipped(piece))
        return Result::NotEquipped;

    piece = ArmourPiece{};
    return Result::Success;
}

/**
 * Wear a piece down by hand. Fails rather than going below the floor.
 *
 * Mitigate calls this for the ablation it computed, and nothing else in the server should
 * need it - it exists separately so that the ablation Mitigate applies goes through exactly
 * the same guard as an administrative one, rather than through a second copy of the same
 * subtraction that could drift from it.
 */
inline Result Ablate(ArmourSet& aSet, Location aLocation, int32_t aPoints)
{
    if (!IsKnown(aLocation))
        return Result::UnknownLocation;

    if (aPoints <= 0)
        return Result::InvalidAmount;

    auto& piece = aSet.Pieces[static_cast<size_t>(aLocation)];

    if (!IsEquipped(piece))
        return Result::NotEquipped;

    if (!IsSane(piece))
        return Result::CorruptArmour;

    // WIDENED ON PURPOSE, and for the exact bug Stats::AdjustAttribute documents: a guard
    // written as "piece.StoppingPower - aPoints" is fine here only because aPoints is known
    // positive, and a guard written the other way round - kMinStoppingPower + aPoints, or
    // anything that negates the argument - performs undefined behaviour on INT32_MIN, which
    // is not representable as a positive. int64 holds the difference of any two int32
    // without exception, so the bounds test is done once on a value that cannot have wrapped
    // before it is read.
    const int64_t result = static_cast<int64_t>(piece.StoppingPower) - static_cast<int64_t>(aPoints);

    if (result < kMinStoppingPower)
        return Result::OutOfRange;

    piece.StoppingPower = static_cast<int32_t>(result);
    return Result::Success;
}

/**
 * Repair a piece. Fails rather than capping at the maximum.
 *
 * Refusing an over-repair rather than topping up is the same policy as the money ceiling and
 * the humanity ceiling, and for the same reason: a workshop that silently delivered less
 * than it charged for is a support ticket nobody can reconstruct. The caller knows the
 * ceiling - MaxStoppingPower is right there on the piece - so a caller that wants "repair to
 * full" asks for exactly that many points.
 */
inline Result Repair(ArmourSet& aSet, Location aLocation, int32_t aPoints)
{
    if (!IsKnown(aLocation))
        return Result::UnknownLocation;

    if (aPoints <= 0)
        return Result::InvalidAmount;

    auto& piece = aSet.Pieces[static_cast<size_t>(aLocation)];

    if (!IsEquipped(piece))
        return Result::NotEquipped;

    if (!IsSane(piece))
        return Result::CorruptArmour;

    // if constexpr rather than if: with the permissive default the branch is discarded
    // outright, so there is no dead comparison for the compiler to warn about at /W4 and no
    // runtime cost to a policy that is currently off.
    if constexpr (!kDestroyedArmourIsRepairable)
    {
        if (IsDestroyed(piece))
            return Result::Destroyed;
    }

    // Widened for the same reason as Ablate - see the note there. aPoints is positive, so
    // this is the overflow direction: a repair of INT32_MAX on a piece with any SP at all
    // wraps negative in int32 and would sail through a naive ceiling check.
    const int64_t result = static_cast<int64_t>(piece.StoppingPower) + static_cast<int64_t>(aPoints);

    if (result > piece.MaxStoppingPower)
        return Result::OutOfRange;

    piece.StoppingPower = static_cast<int32_t>(result);
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Mitigation
// ---------------------------------------------------------------------------------------

/**
 * What is arriving.
 *
 * Damage is what the CALLER calls raw. This layer does not know, and must not try to work
 * out, whether the game has already taken a bite out of it - see the trap in the header
 * comment.
 *
 * Penetration carries every armour-defeating effect the caller has already worked out,
 * summed, as a number of stopping-power points to negate. This layer does not know what any
 * of them were and must not: "an armour-piercing round through a seam at close range" is the
 * caller's sentence to assemble, exactly as Stats::Check::Modifier is.
 *
 * SUBTRACTIVE RATHER THAN PROPORTIONAL, deliberately. A rule of the form "penetration halves
 * stopping power" is a rulebook value this file is not permitted to reproduce and has not
 * verified; a caller that believes in such a rule computes the points it removes and passes
 * those. So the MECHANISM lives here and the POLICY lives with whoever owns the weapon data,
 * which is also the only arrangement where retuning it does not mean rebuilding the server.
 *
 * Ablates exists so a caller with a rule like "this damage type does not degrade armour" can
 * express it without this layer learning what a damage type is.
 */
struct Attack
{
    Location Target{Location::Body};
    int32_t Damage{0};
    int32_t Penetration{0};
    bool Ablates{true};
};

/**
 * What happened, in enough detail to explain it to a player afterwards.
 *
 * EVERY COMPONENT IS REPORTED SEPARATELY rather than only the final number, because "you
 * took 12 because your armour was down to 3" is the feedback that makes a system feel fair,
 * and it cannot be reconstructed from an integer. It is also the only way anybody can check
 * the arithmetic: the parts are required to add up, and a test asserts that they do.
 *
 * The invariants this struct promises, all of which are tested:
 *
 *   StoppedDamage + FinalDamage == RawDamage
 *   FinalDamage <= RawDamage          - mitigation can never INCREASE damage
 *   FinalDamage >= 0                  - and never turn a hit into healing
 *   StoppingPowerAfter == StoppingPower - AblationApplied
 *   AblationApplied > 0 implies StoppedDamage > 0
 */
struct MitigationReport
{
    bool Applied{false};            // false means nothing was computed and nothing changed
    Result Error{Result::Success};  // why, when Applied is false

    Location Hit{Location::Count};

    int32_t RawDamage{0};
    int32_t StoppingPower{0};           // what the piece had BEFORE this hit
    int32_t Penetration{0};             // what the attack claimed
    int32_t EffectiveStoppingPower{0};  // after penetration, floored at zero
    int32_t StoppedDamage{0};           // what the armour actually absorbed
    int32_t AblationApplied{0};
    int32_t StoppingPowerAfter{0};
    int32_t FinalDamage{0};

    bool ArmourEquipped{false};
    bool ArmourDestroyed{false};        // equipped and at zero BEFORE the hit
    bool DestroyedByThisHit{false};     // this hit's ablation took it to zero
};

/**
 * Work out what a hit would do, touching nothing.
 *
 * Mitigate is this function plus one write, which is how "all or nothing" is achieved here
 * without any unwinding: everything is computed and validated against a const set first, and
 * the single mutation happens only once the whole answer is known to be well-formed.
 *
 * It is also useful on its own - a hit-preview, a damage-number estimate, or a test that
 * wants to assert the arithmetic without consuming the armour.
 */
inline MitigationReport Preview(const ArmourSet& acSet, const Attack& acAttack)
{
    MitigationReport report{};
    report.Hit = acAttack.Target;
    report.RawDamage = acAttack.Damage;
    report.Penetration = acAttack.Penetration;

    if (!IsKnown(acAttack.Target))
    {
        report.Error = Result::UnknownLocation;
        return report;
    }

    // A zero or negative hit is refused rather than returned as a no-op. Negative is the one
    // that matters: a negative raw damage run through the subtraction below is a heal
    // arriving through the damage path, and the "mitigation never increases damage" promise
    // would be technically kept while the player gained health from being shot. Zero is
    // refused with it because a hit that does nothing is not a hit - Combat.reds already
    // drops those client-side, and the edge that converts the game's float owns the question
    // of what a sub-one-point graze becomes.
    if (acAttack.Damage <= 0)
    {
        report.Error = Result::InvalidAmount;
        return report;
    }

    // Negative penetration would ADD stopping power the armour does not have. It cannot
    // increase damage, so it is not dangerous in the way a negative SP is, but it is not a
    // thing an attack has, and accepting it would make "penetration" quietly mean "armour
    // bonus" in half the call sites.
    if (acAttack.Penetration < 0)
    {
        report.Error = Result::InvalidPenetration;
        return report;
    }

    const auto& piece = acSet.Pieces[static_cast<size_t>(acAttack.Target)];

    // Refused, not repaired, and refused BEFORE any arithmetic reads the numbers. A negative
    // stored SP is the one input that could make this function add damage.
    if (!IsSane(piece))
    {
        report.Error = Result::CorruptArmour;
        return report;
    }

    report.StoppingPower = piece.StoppingPower;
    report.ArmourEquipped = IsEquipped(piece);
    report.ArmourDestroyed = IsDestroyed(piece);

    // Widened: penetration may legitimately be enormous and SP is small, so the difference is
    // done where it cannot wrap, then floored at zero. The floor is the ONLY place anything
    // in this layer saturates, and it is not a clamp of the no-clamp rule - nobody asked for
    // a negative effective SP, it is an intermediate value, and "penetration beyond what the
    // armour had" is an ordinary thing for an attack to have rather than an error to report.
    const int64_t effective = static_cast<int64_t>(piece.StoppingPower) -
                              static_cast<int64_t>(acAttack.Penetration);

    report.EffectiveStoppingPower = effective > 0 ? static_cast<int32_t>(effective) : 0;

    // The whole of mitigation, and the reason it cannot increase damage: StoppedDamage is a
    // minimum of two non-negative numbers and is therefore in [0, RawDamage], so FinalDamage
    // is in [0, RawDamage] by construction rather than by a check that could be forgotten.
    report.StoppedDamage = std::min(acAttack.Damage, report.EffectiveStoppingPower);
    report.FinalDamage = acAttack.Damage - report.StoppedDamage;

    // ABLATION FIRES ON A STOPPED HIT AND ON A PARTIAL ONE - on any hit the armour actually
    // absorbed something from. The condition is StoppedDamage > 0 rather than "the hit was
    // fully stopped", because the armour did the same job in both cases: it took energy, and
    // taking energy is what wears it out. Ablating only on fully-stopped hits would mean a
    // vest that is being overwhelmed - exactly when it is working hardest - never degrades.
    //
    // And it does NOT fire when the armour absorbed nothing: a hit whose penetration wiped
    // out the stopping power entirely, or a hit on a location with no armour, leaves the
    // piece alone. Degrading armour that demonstrably did nothing is both unfair and
    // untestable, and this way the report's "AblationApplied > 0 implies StoppedDamage > 0"
    // invariant holds exactly.
    //
    // The min() against the remaining SP is not a silent clamp: at the current ablation value
    // it can never bind at all (ablation only fires when StoppedDamage > 0, which requires
    // EffectiveStoppingPower >= 1, which requires StoppingPower >= 1), and if the value is
    // ever raised the amount ACTUALLY taken is what the report carries. A clamp is dishonest
    // when it is unreported; this one is the report.
    if (acAttack.Ablates && report.StoppedDamage > 0)
        report.AblationApplied = std::min(kAblationPerStoppedHit, piece.StoppingPower);

    report.StoppingPowerAfter = piece.StoppingPower - report.AblationApplied;
    report.DestroyedByThisHit = report.ArmourEquipped && !report.ArmourDestroyed &&
                                report.StoppingPowerAfter == 0;

    report.Applied = true;
    return report;
}

/**
 * Apply a hit: work out the mitigation and take the ablation off the armour.
 *
 * Returns the whole report rather than a damage number, for the reason the report documents.
 * It does NOT touch health - the caller owns HealthComponent, and a mitigation layer that
 * also applied damage would be a second health authority, which is exactly what
 * HealthComponent's own comment says must not exist.
 *
 * ALL OR NOTHING: a report with Applied false means the armour was not touched, and the
 * ordering guarantees it - Preview reads a const reference and the single write below cannot
 * be reached until the answer is complete. The Ablate call cannot fail on an amount Preview
 * computed, but its result is checked anyway and a failure unwinds the whole report, because
 * "cannot fail" is a claim that stops being true the first time somebody edits one of the
 * two functions and not the other.
 */
inline MitigationReport Mitigate(ArmourSet& aSet, const Attack& acAttack)
{
    MitigationReport report = Preview(aSet, acAttack);

    if (!report.Applied || report.AblationApplied == 0)
        return report;

    const auto ablated = Ablate(aSet, acAttack.Target, report.AblationApplied);

    if (ablated != Result::Success)
    {
        MitigationReport refused{};
        refused.Hit = acAttack.Target;
        refused.RawDamage = acAttack.Damage;
        refused.Penetration = acAttack.Penetration;
        refused.Error = ablated;
        return refused;
    }

    return report;
}

// ---------------------------------------------------------------------------------------
// The armour catalogue - data, deliberately not compiled in
// ---------------------------------------------------------------------------------------

/**
 * What an armour item is: where it is worn and what it stops.
 *
 * This is a TABLE THE SERVER IS HANDED, not a table it contains, and it ships EMPTY. Two
 * reasons, pointing the same way, and they are the same two Stats::SkillCatalogue gives:
 *
 *  - Stopping power per armour type is a BALANCE value. A server that compiles it in is a
 *    server that needs rebuilding to retune a vest.
 *  - It is also PUBLISHED CONTENT. R. Talsorian's homebrew policy permits implementing the
 *    procedures and does not permit reproducing the stat blocks, so the engine ships the
 *    arithmetic and the operator supplies the numbers. There is no armour table in this
 *    repository and there must not be one.
 *
 * So this layer knows how to USE the mapping and ships none of it. A catalogue with nothing
 * in it is the correct state of a fresh server, and a test asserts it starts that way.
 */
struct ArmourDefinition
{
    uint64_t ItemId{0};
    Location Worn{Location::Count};   // Count means "unset" and fails the lookup
    int32_t StoppingPower{0};
};

class ArmourCatalogue
{
public:
    Result Define(uint64_t aItemId, Location aWorn, int32_t aStoppingPower)
    {
        if (aItemId == 0)
            return Result::InvalidAmount;

        if (!IsKnown(aWorn))
            return Result::UnknownLocation;

        if (aStoppingPower <= 0 || aStoppingPower > kMaxStoppingPower)
            return Result::OutOfRange;

        // Refused rather than updated in place, matching Stats::SkillCatalogue and for the
        // same reason: Find returns the first match, so a second definition for one id would
        // be permanently unreachable, and a data file with a duplicate in it is a mistake
        // somebody wants told about at load rather than silently half-applied.
        for (const auto& definition : m_definitions)
        {
            if (definition.ItemId == aItemId)
                return Result::OutOfRange;
        }

        m_definitions.push_back({aItemId, aWorn, aStoppingPower});
        return Result::Success;
    }

    const ArmourDefinition* Find(uint64_t aItemId) const
    {
        for (const auto& definition : m_definitions)
        {
            if (definition.ItemId == aItemId)
                return &definition;
        }

        return nullptr;
    }

    size_t Size() const { return m_definitions.size(); }

private:
    std::vector<ArmourDefinition> m_definitions;
};

/**
 * Equip by item id, resolving what it is through the supplied catalogue.
 *
 * The convenience that keeps call sites from reaching into a definition themselves and
 * assembling the Equip call by hand - which is where the location and the stopping power
 * would eventually get transposed.
 */
inline Result EquipFrom(ArmourSet& aSet, const ArmourCatalogue& acCatalogue, uint64_t aItemId)
{
    const auto* pDefinition = acCatalogue.Find(aItemId);

    if (!pDefinition)
        return Result::NotEquipped;

    return Equip(aSet, pDefinition->Worn, pDefinition->StoppingPower);
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

/**
 * Serialised with the WITH_DEFAULT macro like everything else in the record, so a save
 * written before armour existed loads as a set with nothing worn rather than throwing.
 *
 * INSIDE the namespace, and that is load-bearing for the reason Stats::StatBlock spells out:
 * the NON_INTRUSIVE macro defines to_json and from_json in whatever namespace it is invoked
 * in, and nlohmann finds them by argument-dependent lookup, which for Armour::ArmourSet
 * searches Armour and not the global namespace.
 */
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ArmourPiece, StoppingPower, MaxStoppingPower)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ArmourSet, Pieces)

} // namespace Armour
