#pragma once

/**
 * Cyberware installation, and the humanity it costs - the server-authoritative layer.
 *
 * WHY THIS IS A SEPARATE FILE AND NOT MORE OF StatBlock.h
 *
 * StatBlock already owns humanity outright: it stores the current value, derives the
 * ceiling from EMP, and is the only place either may change (SpendHumanity,
 * RestoreHumanity). That is deliberate and this layer does not relitigate it. What is
 * missing there is not arithmetic - it is the PROCEDURE that decides a spend is legitimate:
 * which piece of chrome, into which slot, on top of which foundation, and whether the slot
 * had room.
 *
 * So the split is the same one EconomyMutator draws between "the caller decides whether"
 * and "this decides whether the resulting numbers are possible". Here: the catalogue
 * decides what a piece of cyberware IS, this decides whether installing it is possible and
 * performs it safely if so, and StatBlock performs the arithmetic. Three layers, each
 * ignorant of the next one up.
 *
 * THE LOADOUT IS A SIDECAR, not a field on StatBlock. Two reasons, and they point the same
 * way. A new field on StatBlock is a change to a struct several other workstreams are
 * building against at the same time, and this layer does not need one: a Loadout is
 * composed beside a StatBlock by whatever owns the character record, and the two are passed
 * together to the one function that needs both. It also keeps the dependency pointing in
 * one direction only - Cyberware knows about Stats, Stats knows nothing about Cyberware -
 * which is what makes it possible to test either without the other.
 *
 * ALL OR NOTHING, AND THE HUMANITY IS THE WHOLE POINT. An install that spends humanity and
 * then fails to install has charged somebody for nothing, and an install that succeeds
 * without spending has given away chrome. Both are unrecoverable without a manual
 * correction, because neither leaves a trace saying it happened. Every validation this
 * layer can perform is therefore performed BEFORE the spend, the vector is grown BEFORE the
 * spend so the commit cannot throw, and the spend is the last thing that can fail.
 *
 * NOTHING IS EVER CLAMPED, matching StatBlock and EconomyMutator. A slot that is full
 * refuses rather than evicting; a cost that cannot be paid refuses rather than taking what
 * is there.
 *
 * WHAT IS NOT ESTABLISHED HERE, and is marked rather than guessed
 *
 * This file implements PROCEDURES and ships NO CONTENT. There is no list of cyberware, no
 * per-item humanity cost, no slot capacity, and no descriptive text, because all of those
 * are published in a copyrighted rulebook and R. Talsorian's Homebrew Content Policy does
 * not permit reproducing it. The catalogue below ships EMPTY and is handed its definitions
 * at runtime, exactly like Stats::SkillCatalogue and for exactly the same two reasons - the
 * licensing one, and the balance one: a cost compiled into a mutation primitive is a cost
 * nobody can retune without a rebuild.
 *
 * Every numeric bound in this file lives in the single "UNCONFIRMED" block below, is
 * enforced so that arithmetic cannot overflow or go negative, and is NOT claimed to match
 * the rulebook.
 */

#include <cstdint>
#include <cstddef>
#include <array>
#include <vector>

#include <nlohmann/json.hpp>

#include "StatBlock.h"

namespace Cyberware
{

// ---------------------------------------------------------------------------------------
// The slots
// ---------------------------------------------------------------------------------------

/**
 * Where a piece of cyberware goes.
 *
 * Count is a bound, never a value - the same convention Stats::Attribute uses, and the
 * reason an appended slot cannot be mistaken for a real one by a loop that stops at Count.
 *
 * DO NOT REORDER. The numeric value of each entry is written into every stored loadout by
 * the json macro at the bottom of this file, and into the per-slot capacity array, which is
 * indexed by it. Reordering silently moves every player's installed chrome into a different
 * slot - a cyberarm becomes fashionware, a capacity of two is read as a capacity of eight -
 * and nothing anywhere would report an error, because every value involved stays perfectly
 * valid. Append before Count if more are ever needed.
 */
enum class Slot : uint8_t
{
    Fashionware = 0,
    Neuralware,
    Cyberoptics,
    Cyberaudio,
    InternalBody,
    ExternalBody,
    Cyberarms,
    Cyberlegs,
    Borgware,

    Count
};

inline constexpr size_t kSlotCount = static_cast<size_t>(Slot::Count);

/**
 * Short names, for logs and the audit trail. Index-matched to the enum above.
 *
 * TWO separate protections, because they catch different mistakes:
 *
 * - The bounds check stops a Count, or a stale stored value from a future build, reading
 *   past the end of the table at runtime.
 * - The static_assert stops the table and the enum drifting apart when somebody appends a
 *   slot and forgets this list. That one needs the UNSIZED array declaration above it to
 *   work: an array declared `kNames[kSlotCount]` with fewer initialisers is perfectly legal
 *   C++ and value-initialises the rest to NULLPTR, so the drift compiles cleanly and the
 *   new slot's name is a null pointer that the first std::string built from it dereferences.
 *   Sizing the array FROM the initialiser and asserting the count is what turns that into a
 *   build failure naming the problem.
 */
inline const char* Name(Slot aSlot)
{
    static constexpr const char* kNames[] = {
        "fashionware", "neuralware", "cyberoptics", "cyberaudio", "internal body",
        "external body", "cyberarms", "cyberlegs", "borgware"
    };

    static_assert(sizeof(kNames) / sizeof(kNames[0]) == kSlotCount,
                  "Cyberware::Name's table has drifted from the Slot enum - append the new "
                  "slot's name, in the same position");

    const auto index = static_cast<size_t>(aSlot);
    return index < kSlotCount ? kNames[index] : "?";
}

inline bool IsKnown(Slot aSlot)
{
    return static_cast<size_t>(aSlot) < kSlotCount;
}

// ---------------------------------------------------------------------------------------
// UNCONFIRMED - provisional bounds. See the header comment.
// ---------------------------------------------------------------------------------------

/**
 * The inclusive range a slot's capacity may hold.
 *
 * NOT VERIFIED against the source ruleset, and deliberately NOT an attempt to match it.
 * These are the bounds the SERVER enforces so that a capacity supplied by an operator's
 * data file cannot be negative or large enough to overflow the arithmetic that compares
 * against it. Matching the book is a different job, done in the data file.
 *
 * A capacity of zero is legal and means "this slot is closed" - an operator running a
 * no-borgware server expresses that by setting it, not by hoping nobody defines any.
 */
inline constexpr int32_t kMinSlotCapacity = 0;
inline constexpr int32_t kMaxSlotCapacity = 64;

/**
 * The capacity a slot has before an operator says otherwise.
 *
 * It is the CEILING, on purpose, and that is a licensing position as much as a technical
 * one: this layer claims no knowledge of how many pieces of chrome fit anywhere. Shipping a
 * smaller "sensible" default would be shipping a rulebook number with a shrug attached, and
 * would silently reject legitimate loadouts on every server whose operator had not yet
 * supplied a capacity table. Until one is supplied the only limit is the arithmetic-safety
 * ceiling above, which is what an unconfigured catalogue honestly means.
 */
inline constexpr int32_t kDefaultSlotCapacity = kMaxSlotCapacity;

/**
 * The inclusive range a single item's humanity cost may hold.
 *
 * Same status: enforced for arithmetic safety, not claimed to match the book. The upper
 * bound is deliberately far above anything payable - the humanity ceiling is EMP * 10, so
 * at Stats::kMaxAttribute it is 100 - because the job of this bound is to stop a corrupt or
 * mistyped data file from overflowing a sum, not to express an opinion about what chrome
 * ought to cost. A cost nobody can afford fails honestly at install time with
 * InsufficientHumanity, which is a better answer than a definition that was quietly refused
 * when the server loaded.
 *
 * Zero is legal. Some cyberware costs no humanity, and a layer that refused a zero cost
 * would be making a content decision it has no business making.
 */
inline constexpr int32_t kMinHumanityCost = 0;
inline constexpr int32_t kMaxHumanityCost = 1000;

// ---------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------

/**
 * Why an operation did or did not happen.
 *
 * A bool would lose the "why", and here the "why" is almost the entire value: "your slot is
 * full", "you need the neural link first" and "you cannot pay that" are three completely
 * different sentences to say to a player, and only one of them is about humanity.
 */
enum class Result
{
    Success,
    NotCreated,            // the stat block is not a created character - see Stats::IsInitialised
    UnknownSlot,           // outside the enum - a cast gone wrong, or a stale stored id
    UnknownCyberware,      // no such id in the catalogue, or id 0
    DuplicateDefinition,   // defining an id the catalogue already holds
    InvalidDefinition,     // a definition that could never be satisfied - see Define
    AlreadyInstalled,      // this character already has this piece
    NotInstalled,          // removing something that is not there
    FoundationMissing,     // the piece it mounts on is not installed
    FoundationInUse,       // removing it would orphan something installed on top of it
    SlotFull,              // the slot is at capacity
    InsufficientHumanity,  // the spend would go below zero
    OutOfRange,            // a supplied value is outside the bounds enforced above
};

inline const char* Describe(Result aResult)
{
    switch (aResult)
    {
    case Result::Success:              return "ok";
    case Result::NotCreated:           return "character not created";
    case Result::UnknownSlot:          return "unknown slot";
    case Result::UnknownCyberware:     return "unknown cyberware";
    case Result::DuplicateDefinition:  return "duplicate definition";
    case Result::InvalidDefinition:    return "definition can never be satisfied";
    case Result::AlreadyInstalled:     return "already installed";
    case Result::NotInstalled:         return "not installed";
    case Result::FoundationMissing:    return "required foundation is not installed";
    case Result::FoundationInUse:      return "something is installed on top of it";
    case Result::SlotFull:             return "slot is full";
    case Result::InsufficientHumanity: return "insufficient humanity";
    case Result::OutOfRange:           return "out of range";
    }

    return "?";
}

// ---------------------------------------------------------------------------------------
// The loadout
// ---------------------------------------------------------------------------------------

/**
 * One installed piece.
 *
 * THE PAID COST IS RECORDED, not re-derived from the catalogue, and that is the single most
 * important field in this file.
 *
 * The catalogue is operator-supplied data that changes between restarts. If removal, audit
 * or any future refund path looked up today's cost for a piece installed last month, the
 * character's sheet would silently rewrite itself every time somebody retuned a data file -
 * and in the one direction that matters, because a cost edited upward would hand back more
 * humanity than was ever spent. What a character PAID is a fact about something that
 * happened; it belongs on the character, not in a table.
 *
 * Where is recorded for the same reason, and because it makes a per-slot count answerable
 * without a catalogue lookup per item - which matters when the definition has since been
 * withdrawn and the lookup would fail.
 */
struct Installed
{
    uint32_t Id{0};
    Slot Where{Slot::Count};   // Count means "unset", and will not match any real slot
    int32_t HumanityPaid{0};
};

/**
 * Everything one character has installed.
 *
 * A flat list rather than per-slot buckets: the slot is on the item, the lists are short,
 * and buckets would make the storage format depend on the enum's SHAPE as well as its
 * values - so appending a slot would become a migration rather than an append.
 */
struct Loadout
{
    std::vector<Installed> Items;
};

// ---------------------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------------------

inline const Installed* Find(const Loadout& acLoadout, uint32_t aId)
{
    for (const auto& item : acLoadout.Items)
    {
        if (item.Id == aId)
            return &item;
    }

    return nullptr;
}

inline bool IsInstalled(const Loadout& acLoadout, uint32_t aId)
{
    return aId != 0 && Find(acLoadout, aId) != nullptr;
}

/**
 * How many pieces occupy one slot. Counted from the recorded Where, never from the
 * catalogue - a piece whose definition has been withdrawn still occupies the space it is
 * bolted into.
 */
inline int32_t CountIn(const Loadout& acLoadout, Slot aSlot)
{
    int32_t count = 0;

    for (const auto& item : acLoadout.Items)
    {
        if (item.Where == aSlot)
            ++count;
    }

    return count;
}

/**
 * Everything this character has ever paid, in humanity, for what is installed RIGHT NOW.
 *
 * WIDENED ON PURPOSE. Each cost is an int32 bounded by kMaxHumanityCost, but the sum of a
 * loadout's worth of them is not: at the bounds this file enforces it takes only a few
 * million items to overflow int32, and a corrupt or hostile stored loadout is exactly the
 * input that would supply them. The parts are int32 because a single cost is; the total is
 * int64 because a total is a different number. Reporting a wider type costs nothing and
 * removes the whole question.
 *
 * This is a REPORT, not a refund. See Remove for why nothing here is given back.
 */
inline int64_t TotalHumanityPaid(const Loadout& acLoadout)
{
    int64_t total = 0;

    for (const auto& item : acLoadout.Items)
        total += static_cast<int64_t>(item.HumanityPaid);

    return total;
}

// ---------------------------------------------------------------------------------------
// The catalogue - data, deliberately not compiled in
// ---------------------------------------------------------------------------------------

/**
 * What a piece of cyberware IS: where it goes, what it costs, and what it mounts on.
 *
 * This is a TABLE THE SERVER IS HANDED, not a table it contains, and the reasoning is
 * Stats::SkillCatalogue's verbatim because the situation is identical:
 *
 * - Balance values do not belong in unrelated gameplay code. A humanity cost is a design
 *   decision, and a server that compiles it in is a server that needs rebuilding to retune
 *   a single piece of chrome.
 * - The item list, its costs and its slot assignments are published material. Keeping them
 *   in a data file the operator supplies keeps this engine free of content it should not be
 *   shipping, which is the whole of the licensing position.
 *
 * So this layer knows how to USE the table and ships none of it. The catalogue starts empty
 * on every server and stays empty until somebody loads one.
 */
struct Definition
{
    uint32_t Id{0};
    Slot Where{Slot::Count};    // Count means "unset" and fails the lookup
    int32_t HumanityCost{0};

    /**
     * The piece this one mounts on, or 0 for none.
     *
     * ONE foundation, not a list, and that is sufficient rather than a simplification:
     * chains are expressed by the foundation having a foundation of its own, and the chain
     * is enforced transitively because each link had to be installed before the next one
     * could be. A genuine conjunction ("requires BOTH of these") is not modelled, is not
     * needed by anything yet, and would be an append to this struct rather than a rework -
     * recorded here so the next person does not have to rediscover that it was a choice.
     */
    uint32_t FoundationId{0};
};

/**
 * The definitions a server was handed, plus the per-slot capacities.
 *
 * Capacity lives here rather than in the Loadout because it is a PROPERTY OF THE RULESET,
 * not of the character: two characters on the same server have the same number of optic
 * slots, and storing it per-character would let a save file disagree with the rules it was
 * created under. It is settable because it is content, for the same reason the costs are.
 */
class Catalogue
{
public:
    Catalogue()
    {
        m_capacities.fill(kDefaultSlotCapacity);
    }

    /**
     * Register one piece. Refuses anything it can prove is unusable.
     *
     * The self-foundation check is the one worth naming: a piece that requires itself can
     * never be installed, because the foundation check demands it already be present. It
     * would not corrupt anything - it would just be permanently, silently uninstallable,
     * and the report would be the player's. Refusing it at load time puts the error where
     * the mistake is.
     *
     * A foundation id that is not (yet) defined is NOT refused, because definitions load in
     * whatever order the data file lists them and demanding a topological sort of an
     * operator's file would be a cruelty. An id that is never defined simply makes its
     * dependant uninstallable - FoundationMissing, at install time, naming the id.
     *
     * Mutual requirement (A needs B, B needs A) is likewise not detected and does not need
     * to be: neither is installable, each says so, and the message names the other half.
     */
    Result Define(uint32_t aId, Slot aSlot, int32_t aHumanityCost, uint32_t aFoundationId = 0)
    {
        if (aId == 0)
            return Result::UnknownCyberware;

        if (!IsKnown(aSlot))
            return Result::UnknownSlot;

        if (aHumanityCost < kMinHumanityCost || aHumanityCost > kMaxHumanityCost)
            return Result::OutOfRange;

        if (aFoundationId == aId)
            return Result::InvalidDefinition;

        if (Find(aId))
            return Result::DuplicateDefinition;

        m_definitions.push_back({aId, aSlot, aHumanityCost, aFoundationId});
        return Result::Success;
    }

    const Definition* Find(uint32_t aId) const
    {
        for (const auto& definition : m_definitions)
        {
            if (definition.Id == aId)
                return &definition;
        }

        return nullptr;
    }

    size_t Size() const { return m_definitions.size(); }

    int32_t Capacity(Slot aSlot) const
    {
        return IsKnown(aSlot) ? m_capacities[static_cast<size_t>(aSlot)] : 0;
    }

    /**
     * Set one slot's capacity outright. Fails rather than clamping.
     *
     * Note what this deliberately does NOT do: it does not look at anybody's loadout.
     * Lowering a capacity below what characters already have installed leaves them
     * over-capacity, and that is the correct behaviour - the alternative is a data-file
     * edit that silently rips chrome out of people. An over-capacity character simply
     * cannot install anything more into that slot until they remove something, which is
     * what the install check already says.
     */
    Result SetCapacity(Slot aSlot, int32_t aCapacity)
    {
        if (!IsKnown(aSlot))
            return Result::UnknownSlot;

        if (aCapacity < kMinSlotCapacity || aCapacity > kMaxSlotCapacity)
            return Result::OutOfRange;

        m_capacities[static_cast<size_t>(aSlot)] = aCapacity;
        return Result::Success;
    }

    /**
     * Move one slot's capacity by a delta. Fails rather than clamping at either end.
     *
     * WIDENED ON PURPOSE, and this is the exact bug Stats::AdjustAttribute documents, caught
     * by the test that passes INT32_MIN rather than merely a large number. The obvious guard
     * - "current < kMinSlotCapacity - aDelta" - performs undefined behaviour for itself:
     * with aDelta == INT32_MIN, negating it produces a value int32 cannot represent, so the
     * check written to prevent UB is the UB. int64 holds the sum of any two int32 without
     * exception, so the bounds test is done once, on a value that cannot already have
     * wrapped before it is read.
     *
     * A zero delta is accepted here rather than refused. It differs from the stat-block
     * convention on purpose: "apply this capacity table" is a bulk operator action where
     * unchanged entries are normal and expected, whereas "raise this attribute by zero" is
     * always a caller mistake.
     */
    Result AdjustCapacity(Slot aSlot, int32_t aDelta)
    {
        if (!IsKnown(aSlot))
            return Result::UnknownSlot;

        const auto current = m_capacities[static_cast<size_t>(aSlot)];
        const int64_t result = static_cast<int64_t>(current) + static_cast<int64_t>(aDelta);

        if (result < kMinSlotCapacity || result > kMaxSlotCapacity)
            return Result::OutOfRange;

        m_capacities[static_cast<size_t>(aSlot)] = static_cast<int32_t>(result);
        return Result::Success;
    }

private:
    std::vector<Definition> m_definitions;
    std::array<int32_t, kSlotCount> m_capacities{};
};

// ---------------------------------------------------------------------------------------
// Installation - the only place chrome goes on, and the only place it costs anything
// ---------------------------------------------------------------------------------------

/**
 * Everything that can be checked without touching anything, checked.
 *
 * Split out from Install so that a caller can ask "could this be installed" - a shop UI, a
 * ripperdoc menu, a validation pass over a proposed character - without a StatBlock being
 * mutated behind the question, and so that Install's own ordering is readable: validate,
 * grow, spend, commit.
 *
 * It does NOT check affordability. That is the one thing it cannot answer honestly without
 * duplicating StatBlock's arithmetic, and a duplicated bound is a bound that drifts. Ask
 * Stats::CurrentHumanity if you want to preview the cost; the authority is the spend.
 */
inline Result CanInstall(const Stats::StatBlock& acBlock, const Loadout& acLoadout,
                         const Catalogue& acCatalogue, uint32_t aId)
{
    /**
     * THE GATE, and it is not a formality - see Stats::IsInitialised for the full reasoning.
     *
     * A default-constructed block has every attribute at zero, which is what every record
     * saved before the stat system existed deserialises into. EMP of zero makes MaxHumanity
     * zero and CurrentHumanity zero, so installing anything with a cost would fail anyway -
     * but it would fail with InsufficientHumanity, which tells the operator the character is
     * poor when the truth is that the character does not exist. Worse, a zero-cost piece
     * would SUCCEED: an uncreated character would quietly acquire permanent chrome and a
     * loadout, and whatever creates them later would be building on top of it.
     *
     * So the state is named rather than stumbled into, and it is checked first, before
     * anything else has a chance to produce a more plausible-sounding wrong answer.
     */
    if (!Stats::IsInitialised(acBlock))
        return Result::NotCreated;

    const auto* pDefinition = acCatalogue.Find(aId);

    if (!pDefinition)
        return Result::UnknownCyberware;

    if (!IsKnown(pDefinition->Where))
        return Result::UnknownSlot;

    // Re-checked even though Define already enforced it. A Definition is a plain struct and
    // nothing stops a caller building a Catalogue some other way later; a bound that is only
    // enforced on one path is a bound with a hole in it, and this one guards a spend.
    if (pDefinition->HumanityCost < kMinHumanityCost ||
        pDefinition->HumanityCost > kMaxHumanityCost)
    {
        return Result::OutOfRange;
    }

    // Refused rather than treated as an upgrade or a second copy. Find returns the first
    // match, so a second entry with the same id would be permanently unreachable - the same
    // first-match quirk EconomyMutator documents for item stacks - and here it would also
    // double-charge the humanity for a piece the player can only ever see once.
    if (Find(acLoadout, aId))
        return Result::AlreadyInstalled;

    if (pDefinition->FoundationId != 0 && !Find(acLoadout, pDefinition->FoundationId))
        return Result::FoundationMissing;

    // Widened for the same reason the capacity arithmetic is: CountIn is bounded by the
    // loadout's size, which is bounded by nothing this layer controls.
    const int64_t occupied = static_cast<int64_t>(CountIn(acLoadout, pDefinition->Where));

    if (occupied + 1 > static_cast<int64_t>(acCatalogue.Capacity(pDefinition->Where)))
        return Result::SlotFull;

    return Result::Success;
}

/**
 * Install one piece, spending its humanity. All or nothing, both ways.
 *
 * THE ORDERING IS THE WHOLE FUNCTION, so it is spelled out:
 *
 *   1. validate everything that does not require touching anything (CanInstall). A failure
 *      here has spent nothing and written nothing - the block and the loadout are both
 *      exactly as they were.
 *   2. GROW THE VECTOR FIRST. reserve() is the only step between here and the end that can
 *      throw, so it is done before the humanity moves. A push_back that threw bad_alloc
 *      after a successful spend would charge a player for chrome they did not receive, and
 *      an exception unwinding past a half-finished transaction leaves nothing behind that
 *      says so. After the reserve, the commit is a copy into memory that already exists.
 *   3. spend. This is the last thing that can fail, and if it does, step 2 left the loadout
 *      observably unchanged - it has spare capacity and nothing else.
 *   4. commit.
 *
 * "Observably unchanged" is the honest claim about step 2, and it is worth being precise:
 * reserve may reallocate, so pointers into Items are invalidated and the vector's capacity
 * differs. Its CONTENTS are identical, which is what every caller, every comparison and
 * every serialisation can see. No caller holds a pointer across an Install, and anything
 * that did would be broken by a successful install anyway.
 *
 * A ZERO COST SKIPS THE SPEND ENTIRELY, and must. Stats::SpendHumanity refuses a
 * non-positive amount with InvalidDelta, which is correct for it - "spend nothing" is a
 * caller mistake there. Here a cost of zero is a legitimate and common property of a piece
 * of cyberware, so it is handled as "no spend is required" rather than translated into a
 * failure. Getting this wrong would make every free piece uninstallable, and the error
 * message would say the delta was invalid, which explains nothing to anybody.
 */
inline Result Install(Stats::StatBlock& aBlock, Loadout& aLoadout,
                      const Catalogue& acCatalogue, uint32_t aId)
{
    const auto checked = CanInstall(aBlock, aLoadout, acCatalogue, aId);

    if (checked != Result::Success)
        return checked;

    // CanInstall already proved this is non-null; re-found rather than passed around so that
    // the validation really is a single self-contained function with one exit condition.
    const auto* pDefinition = acCatalogue.Find(aId);
    const auto cost = pDefinition->HumanityCost;

    aLoadout.Items.reserve(aLoadout.Items.size() + 1);

    if (cost > 0)
    {
        const auto spent = Stats::SpendHumanity(aBlock, cost);

        if (spent != Stats::Result::Success)
        {
            // Translated rather than forwarded. OutOfRange from the spend means exactly one
            // thing here - the cost exceeds what is left - and saying "out of range" to a
            // player who cannot afford a cyberdeck is a sentence nobody can act on. Anything
            // else coming back is a bug in this function's own preconditions, not a player
            // condition, and is reported as the range failure it is rather than disguised.
            return spent == Stats::Result::OutOfRange ? Result::InsufficientHumanity
                                                      : Result::OutOfRange;
        }
    }

    aLoadout.Items.push_back({aId, pDefinition->Where, cost});
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Removal
// ---------------------------------------------------------------------------------------

/**
 * Take a piece out. RESTORES NO HUMANITY, and the missing StatBlock parameter is the policy.
 *
 * This is the subtle decision in the file, so the reasoning is written down rather than
 * implied by a signature.
 *
 * WHY NOTHING IS GIVEN BACK
 *
 * 1. It is not what was lost. Humanity spent on cyberware is not a deposit held against the
 *    hardware; it is damage done by the process of having it put in. Unbolting the arm does
 *    not unhappen the surgery. The ruleset's own recovery path for humanity is therapy, and
 *    this layer already has one - Stats::RestoreHumanity - which is a DIFFERENT event, with
 *    a different trigger, a different cost and a different person authorising it.
 *
 * 2. A refund makes humanity reversible, and a reversible resource is not a cost. Install,
 *    remove, install, remove is free under a refunding rule, so every humanity budget in the
 *    game becomes a budget on what you are wearing at this instant rather than on what you
 *    have done - which is the opposite of the thing being modelled.
 *
 * 3. It is an exploit even with the paid cost recorded faithfully. Install at a cost of two,
 *    an operator retunes the data file to five, remove: a refund of the RECORDED two is
 *    honest but a refund of the CURRENT five mints three humanity from a text edit. Storing
 *    the paid cost closes that specific hole, and the test that proves the paid cost is
 *    stored exists for it - but closing it leaves points 1 and 2 untouched.
 *
 * 4. The ceiling makes a refund partial, and a partial refund is a clamp. If EMP has fallen
 *    since the install - and EMP falling is exactly what a heavily-chromed character is
 *    expected to do - the recorded cost no longer fits under MaxHumanity. RestoreHumanity
 *    correctly refuses rather than capping, so a refunding Remove would have to either fail
 *    the removal over an unrelated arithmetic bound, or quietly hand back less than it
 *    promised. Both are worse than handing back nothing and saying so.
 *
 * WHAT IS PROVIDED INSTEAD. The cost that was paid is reported through apHumanityPaidOut,
 * and it is also readable from the Installed entry beforehand. A ripperdoc, a therapy
 * system or an admin correction that has decided a refund is warranted has everything it
 * needs to call Stats::RestoreHumanity itself, on its own authority, with its own audit
 * trail - and will discover the ceiling problem in point 4 as its own failure rather than
 * as a mysterious removal that did not happen. That is the same split the rest of this file
 * draws: the caller decides whether, this decides whether it is possible.
 *
 * REFUSING TO ORPHAN. A piece that something else is mounted on cannot be removed while the
 * dependant is still installed. Allowing it would leave a loadout that Install could never
 * have produced, and every later foundation check would be asking a question about a
 * character whose chrome does not make sense. The caller removes the dependant first; the
 * error names the situation so it can say which.
 *
 * KNOWN LIMITATION, recorded rather than silently accepted: the dependency scan can only see
 * dependants whose definitions are still in the catalogue. An operator who withdraws a
 * definition while a character has that piece installed makes it invisible to this check,
 * and its foundation becomes removable underneath it. The alternative - refusing removal
 * whenever any installed piece has no definition - means one withdrawn data-file line locks
 * every affected character's chrome in place permanently, which is a worse failure and a
 * far more likely one. The catalogue is authoritative at the moment of the call, and that is
 * stated here so nobody reads it as an oversight.
 */
inline Result Remove(Loadout& aLoadout, const Catalogue& acCatalogue, uint32_t aId,
                     int32_t* apHumanityPaidOut = nullptr)
{
    if (aId == 0)
        return Result::UnknownCyberware;

    size_t index = aLoadout.Items.size();

    for (size_t i = 0; i < aLoadout.Items.size(); ++i)
    {
        if (aLoadout.Items[i].Id == aId)
        {
            index = i;
            break;
        }
    }

    if (index == aLoadout.Items.size())
        return Result::NotInstalled;

    // Checked BEFORE anything is erased. A scan performed afterwards would have to put the
    // item back, and an undo path is a second place for this to be wrong.
    for (const auto& item : aLoadout.Items)
    {
        if (item.Id == aId)
            continue;

        const auto* pDefinition = acCatalogue.Find(item.Id);

        if (pDefinition && pDefinition->FoundationId == aId)
            return Result::FoundationInUse;
    }

    if (apHumanityPaidOut)
        *apHumanityPaidOut = aLoadout.Items[index].HumanityPaid;

    aLoadout.Items.erase(aLoadout.Items.begin() + static_cast<std::ptrdiff_t>(index));
    return Result::Success;
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

/**
 * Serialised with the WITH_DEFAULT macro, like everything else in the record, so that a save
 * written before cyberware existed loads as an empty loadout rather than throwing. An empty
 * loadout is the honest answer for a character who predates the system: they have no chrome
 * and have spent no humanity on any, which is exactly what their stat block already says.
 *
 * INSIDE the namespace, and that is load-bearing - the same trap StatBlock.h documents. The
 * NON_INTRUSIVE macro defines to_json and from_json as free functions in whatever namespace
 * it is invoked in, and nlohmann finds them by argument-dependent lookup, which for
 * Cyberware::Loadout searches Cyberware and NOT the global namespace. Invoked outside, the
 * functions compile, exist, and are found by nothing; the error is an unreadable wall of
 * template notes about get_impl rather than anything that says "no from_json".
 *
 * Slot rides across as its underlying integer, which is why the DO-NOT-REORDER note on the
 * enum is not advisory.
 */
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Installed, Id, Where, HumanityPaid)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Loadout, Items)

} // namespace Cyberware
