#pragma once

#include <RED4ext/Scripting/Natives/Generated/game/ui/CharacterCustomizationSystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/ui/CharacterCustomizationState.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/ui/CharacterCustomizationPreset.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/data/Item_Record.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/data/AttachmentSlot_Record.hpp>
#include <RED4ext/Scripting/Natives/Generated/ink/GameSettingsResource.hpp>
#include <RED4ext/Scripting/Natives/CResource.hpp>
#include <RED4ext/Scripting/Natives/Generated/world/RuntimeSystemEntityAppearanceChanger.hpp>
#include "Game/Utils.h"

using namespace Red;

// ---------------------------------------------------------------------------------------
// Resolving an address hash WITHOUT taking the process down with it.
//
// Core::RawFunc goes through RED4ext::UniversalRelocBase::Resolve, which on a hash the game
// no longer has puts up a MessageBox and calls TerminateProcess
// (vendor/RED4ext.SDK/include/RED4ext/Relocation-inl.hpp:56-64). It resolves LAZILY, on the
// first call, so nothing warns at build time or at startup: the mod loads, reaches the menu,
// and the game dies the instant the path runs.
//
// RED4ext.dll's own exported resolver does NOT terminate - it RETURNS 0 for a hash it cannot
// find, and the SDK wrapper is what turns that into a kill. Calling the export directly and
// checking for null therefore converts "the game dies" into "this one feature is skipped and
// says so in the log", which for every call site below is a visible, survivable degradation.
//
// On patch 2.51 three of the hashes this header used are gone from
// bin/x64/cyberpunk2077_addresses.json and have no RTTI replacement yet - run
// tools/address-sweep/Sweep.ps1 for the current list. This guard is what stops them being
// fatal while that work is outstanding.
//
// THIS BELONGS IN code/client/Core/Raw.hpp, as an OptionalRawFunc beside RawFunc. It is
// duplicated here and in App/World/VehicleSystem.cpp only because this change was scoped to
// the files with dead hashes in them; fold it into Core when that file is free to touch.
namespace NcoGuardedAddress
{
inline uintptr_t TryResolve(uint32_t aHash)
{
    using resolve_t = uintptr_t (*)(uint32_t);
    static const resolve_t s_resolve = []() -> resolve_t
    {
        const auto handle = GetModuleHandleA("RED4ext.dll");
        return handle ? reinterpret_cast<resolve_t>(GetProcAddress(handle, "RED4ext_ResolveAddress")) : nullptr;
    }();
    return s_resolve ? s_resolve(aHash) : 0;
}

// Null if this hash is not in the installed game's address library. Resolved once.
template <uint32_t AHash, typename TFunc>
inline TFunc TryGet()
{
    static const TFunc s_fn = reinterpret_cast<TFunc>(TryResolve(AHash));
    return s_fn;
}
} // namespace NcoGuardedAddress

// DEAD ON 2.51 - hash absent from the address library, no replacement found.
//
// This is the engine's own "construct a gameuiCharacterCustomizationState and hand back a
// handle to it" helper. The RTTI route would be
// CRTTISystem::Get()->GetClass("gameuiCharacterCustomizationState")->CreateInstance(), whose
// own hash (1518341917, rtti::ClassType::CreateObject) IS present on 2.51 - but forming a
// correct Handle around a natively-constructed engine object is not something that has been
// verified here, and guessing at it trades a known crash for an unknown one. Guarded instead:
// the caller in App/World/AppearanceSystem.cpp already handles a null handle by aborting that
// one remote player's appearance.
constexpr uint32_t kHash_CreateHandle_CharacterCustomizationState = 2710710832UL;
using CreateHandle_CharacterCustomizationState_t =
    Handle<game::ui::CharacterCustomizationState> * (*)(Handle<game::ui::CharacterCustomizationState> *);


constexpr auto CharacterCustomizationState_InitFromPreset = Core::RawFunc<1993027039UL, 
    Handle<game::ui::CharacterCustomizationState> * (*)(game::ui::CharacterCustomizationState *, Handle<game::ui::CharacterCustomizationPreset> *)>();

constexpr auto CharacterCustomizationState_Serialize = Core::RawFunc<108403442UL, 
    void (*)(game::ui::CharacterCustomizationState *, CMPStream *)>();

// constexpr auto gameTransactionSystem_AddItemToSlot = Core::RawFunc<56564470UL, 
//     void (*)(game::TransactionSystem *, const AddItemToSlotContext *)>();

// GetGameSettings (hash 394336209) was declared here and never called. The hash is gone on
// 2.51, so leaving the declaration in place meant the sweep had to keep reporting a dead hash
// that could never fire. Deleted rather than guarded: nothing wants it.

// constexpr auto ItemID_SetUniqueCounterValue = Core::RawFunc<1713639304UL, void (*)(ItemID *)>();

constexpr auto ItemID_Create = Core::RawFunc<3020231866UL, ItemID * (*)(ItemID *, TweakDBID, int64_t seed)>();

constexpr auto GetItemRecord = Core::RawFunc<3236045910UL, 
    Handle<game::data::Item_Record> * (Handle<game::data::Item_Record>::*)(TweakDBID)>();

// GetPlacementSlot (hash 1934369954) is GONE on 2.51 and was on a live path. REPLACED by an
// RTTI call - see GetPlacementSlotHandle below. The raw declaration is deleted rather than
// kept as a fallback: a fallback here is a TerminateProcess waiting for the RTTI path to miss
// once, which is strictly worse than the RTTI path simply reporting failure.
//
// gamedataItem_Record exposes the same accessor to scripts:
//   GetPlacementSlotsItemHandle(Int32) -> ref<AttachmentSlot_Record>   (strong handle)
//   GetPlacementSlotsItem(Int32)       -> wref<AttachmentSlot_Record>  (weak)
//   GetPlacementSlotsCount()           -> Int32
// The strong-handle form matches the raw function's shape exactly: the raw signature was
// (this, Handle<AttachmentSlot_Record>* out, int32_t index), i.e. an out-param strong handle
// at an index. Confirmed present in patch 2.51's script RTTI by type-checking a probe against
// this install's own r6/cache/final.redscripts with engine/tools/scc.exe: the probe
//   public func P(r: ref<Item_Record>) -> ref<AttachmentSlot_Record> {
//       return r.GetPlacementSlotsItemHandle(0);
//   }
// compiles clean, while the same probe for every symbol listed as dead here does not.
//
// Red::CallVirtual fails SAFE - code/client/Red/TypeInfo/Invocation.hpp returns false if the
// function is missing or the signature does not match, and never terminates. Return value
// first, then parameters, per CallFunctionWithArgs.
inline bool GetPlacementSlotHandle(const Handle<game::data::Item_Record>& aRecord,
                                   Handle<game::data::AttachmentSlot_Record>& aOut,
                                   int32_t aIndex = 0)
{
    if (!aRecord)
        return false;

    return Red::CallVirtual(aRecord.instance, "GetPlacementSlotsItemHandle", aOut, aIndex) && aOut;
}

// EvalArrayTweakDBID (hash 523315084) was declared here and only ever used from a block that
// is commented out in App/World/AppearanceSystem.cpp. The hash is gone on 2.51, so deleted.
// If that appearance-suffix logic is ever revived, do NOT reinstate a raw address for it -
// gamedataItem_Record exposes the suffix array to scripts and those accessors are confirmed
// present on 2.51 by the same scc probe as above:
//   GetAppearanceSuffixesCount() -> Int32
//   GetAppearanceSuffixesItemHandle(Int32) -> ref<ItemsFactoryAppearanceSuffixBase_Record>

constexpr auto EvalCName = Core::RawFunc<3648983380UL, 
    CName const & (game::data::Val::*)(void)>();

constexpr auto ResolveSuffix = Core::RawFunc<4124714348UL, 
    CString * (*)(void *, CString *, Handle<game::data::Item_Record> &, bool isMale)>();

// ResolveVisualTags (hash 1337337421) was declared here and never called. Gone on 2.51,
// deleted. ResolveSuffix above is its live sibling and its hash IS still present.

// DEAD ON 2.51 - hash absent from the address library, on a live path, no replacement found.
//
// Searched for and did not find a script-RTTI equivalent: GetItemAppearanceName is not on
// UIItemsHelper, GetClothingItemAppearanceName is not on UIItemsHelper or on
// ItemsFactoryAppearanceSuffixBase_Record, and there is no global of either name - each
// checked by scc probe against this install's final.redscripts. The pieces it composes ARE
// reachable (Item_Record.AppearanceName(), GetAppearanceSuffixesItemHandle(Int32),
// GameObject.GetCurrentAppearanceName(), and the still-present raw ResolveSuffix above), so
// rebuilding the resolution rather than finding one call is the likely fix - that is real
// work, not a hash swap, and it is not done here.
//
// Guarded meanwhile. The caller appends this to an appearance name it has already built from
// Item_Record.appearanceName, so skipping it yields an appearance without its variant suffix:
// wrong-looking clothing on a remote player, not a dead client.
constexpr uint32_t kHash_GetItemAppearanceName = 3029088864UL;
using GetItemAppearanceName_t = CString * (*)(CString *, Handle<game::Object> const &,
                                              Handle<game::Object> const &,
                                              Handle<game::data::Item_Record> const &,
                                              ItemID const &);

template <class T>
struct Span 
{
    T * start;
    T * end;
};

constexpr auto ScheduleSynchronizedAppearanceChanges = Core::RawFunc<386815609UL, 
    void (*)(world::RuntimeSystemEntityAppearanceChanger *, 
        WeakHandle<game::Object> &, 
        Span<world::EntityAppearanceChangeParameter::Key> * old_keys,
        Span<world::EntityAppearanceChangeParameter::Key> * new_keys,
        std::function<void (void)> const &,
        uint32_t //io::EAsyncPriority
    )>();

// The appearance keys a customization state resolves to, as one list for the changer above.
//
// The group set the remote dressing path has used since 2.31, and the set that dresses remote
// players correctly on 2.5. Shared with the local-body experiment
// (NetworkWorldSystem::DressLocalBodyFromStoredLook) so the two cannot drift apart: whatever
// dresses somebody else properly is exactly what the experiment tries on yourself.
inline void CollectCustomizationKeys(game::ui::CharacterCustomizationState* apState,
                                     DynArray<world::EntityAppearanceChangeParameter::Key>& aKeys)
{
    apState->GetHeadCustomization("TPP", true, aKeys);
    apState->GetHeadCustomization("face", true, aKeys);
    apState->GetHeadCustomization("hairs", true, aKeys);
    if (apState->isBodyGenderMale)
    {
        apState->GetHeadCustomization("beards", true, aKeys);
    }

    // does all of them
    // apState->GetHeadCustomization("character_customization", true, aKeys);

    apState->GetBodyCustomization("TPP_Body", true, aKeys);
    // make genitals appear as well
    // apState->GetBodyCustomization("character_creation", true, aKeys);
    // pops through clothes lol
    // apState->GetBodyCustomization("genitals", true, aKeys);
    apState->GetBodyCustomization("breast", true, aKeys);
    apState->GetBodyCustomization("lifted_feet", true, aKeys);
    apState->GetBodyCustomization("flat_feet", true, aKeys);

    // apState->GetArmsCustomization("character_customization", true, aKeys);
    apState->GetArmsCustomization("holstered_default", true, aKeys);
    apState->GetArmsCustomization("nails", true, aKeys);
}

// CharacterCustomizationSystem
// THandle<game::ui::CharacterCustomizationState> unk78

// could use game::ui::CharacterCustomizationState::Serialize to pass data to server

// Whether this is the game build the client's hand-decoded internals were read from.
//
// Every raw offset, hand-numbered vtable slot and engine-struct mimic in the client was
// decoded on 2.31 and carried into the 2.5 SDK merge unverified - and on 2.5 they have
// overwritten a character, crashed every client dressing a remote player, and crashed every
// client moving one. There is no direct way to ask the engine which build it is, so this
// uses a fingerprint: gameuiCharacterCustomizationSystem is 0x388 bytes on 2.31 and 0x3D8
// on 2.5. A code path that depends on a 2.31 decode asks this and takes a safer route when
// the answer is no.
inline bool IsGame231Layout()
{
    static const bool s_is231 = []
    {
        const auto* pClass = Red::GetClass("gameuiCharacterCustomizationSystem");
        return pClass && pClass->size == 0x388;
    }();

    return s_is231;
}

// The creator's state, read raw at +0x78 - an offset decoded on the 2.31 layout (class size 0x388)
// and never re-decoded. Game 2.5 grew the class to 0x3D8 and the slot stopped being empty in
// ordinary play: the 90-second automatic save, which relies on "no state outside the creator",
// serialised the default body and stored it over the player's character every time it ran
// (zeldfep's Pajeet, 2026-11-01). On any other layout this answers "no state" - creator and
// ripperdoc saves stop, which is recoverable; overwriting somebody's face is not.
inline Handle<game::ui::CharacterCustomizationState> * GetCustomizationState(game::ui::CharacterCustomizationSystem * self)
{
    // static: the lambda below has no captures, and passing this to spdlog binds a reference to
    // it, which needs an object it can reach. The CI compiler refuses a plain local (C3493).
    static constexpr uint32_t kDecodedLayoutSize = 0x388;

    static Handle<game::ui::CharacterCustomizationState> s_none;
    static const bool s_layoutKnown = []
    {
        const auto* pClass = Red::GetClass("gameuiCharacterCustomizationSystem");
        const auto size = pClass ? pClass->size : 0u;
        const bool known = size == kDecodedLayoutSize;
        if (!known)
            spdlog::warn("[Character] CharacterCustomizationSystem is 0x{:X} bytes, the +0x78 creator-state read was "
                         "decoded on 0x{:X} - creator and ripperdoc appearance saves are OFF on this game version",
                         size, kDecodedLayoutSize);
        return known;
    }();

    if (!self || !s_layoutKnown)
        return &s_none;

    return reinterpret_cast<Handle<game::ui::CharacterCustomizationState> *>((uintptr_t)self + 0x78);
}
