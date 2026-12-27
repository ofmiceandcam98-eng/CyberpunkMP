#include "App/World/AppearanceSystem.h"

#include <memory>

#include "RED4ext/Scripting/Natives/gameIEntityStubSystem.hpp"
#include "RED4ext/Scripting/Natives/gameITransactionSystem.hpp"
#include "RED4ext/Scripting/Natives/gameItemModParams.hpp"
#include "RED4ext/Scripting/Natives/gameAddItemToSlotContext.hpp"
#include "RED4ext/Scripting/Natives/Generated/game/EntityStubComponentPS.hpp"
#include "RED4ext/Scripting/Natives/Generated/game/data/Item_Record.hpp"
#include "RED4ext/NativeTypes.hpp"
#include "RED4ext/ResourceLoader.hpp"


#include "NetworkWorldSystem.h"
#include "Game/Utils.h"
#include "Game/CharacterCustomizationSystem.h"
#include "RED4ext/Scripting/Natives/Generated/game/PuppetPS.hpp"

AppearanceSystem::AppearanceSystem()
{

}

void AppearanceSystem::OnInitialize(const RED4ext::JobHandle& aJob)
{
    spdlog::info("[AppearanceSystem] OnInitialize");
}

void AppearanceSystem::OnWorldAttached(RED4ext::world::RuntimeScene* aScene)
{    
    spdlog::info("[AppearanceSystem] OnWorldAttached");
    Red::CallVirtual(this, "OnWorldAttached");
}

void AppearanceSystem::OnBeforeWorldDetach(RED4ext::world::RuntimeScene* aScene)
{
    spdlog::info("[AppearanceSystem] OnBeforeWorldDetach");
    Red::CallVirtual(this, "OnBeforeWorldDetach");
}

// FNV-1a. Used only for the [Identity] log lines below: a cheap fingerprint of the
// appearance data, so a session log can show whether the bytes ADDED for an entity are
// the same bytes APPLIED to it. When two players render as each other, these hashes say
// on which side of the map the swap happened - distinct at add + swapped at apply means
// our maps; identical at both means the engine's appearance changer.
static uint64_t HashBytes(const void* apData, size_t aSize)
{
    const auto* p = static_cast<const uint8_t*>(apData);
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < aSize; ++i)
    {
        hash ^= p[i];
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

static uint64_t HashEquipment(const Red::DynArray<Red::TweakDBID>& aItems)
{
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (const auto& item : aItems)
    {
        hash ^= item.value;
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

Red::DynArray<Red::TweakDBID> AppearanceSystem::GetEntityItems(Red::EntityID & entityID)
{
    std::lock_guard lock(m_mapLock);

    // find, not operator[] - a read must not insert an empty entry for an unknown entity.
    const auto it = m_playerEquipment.find(entityID);
    return it == m_playerEquipment.end() ? Red::DynArray<Red::TweakDBID>() : it->second;
}

Vector<uint64_t> AppearanceSystem::GetPlayerItems(Red::Handle<Red::GameObject> player)
{
    // Numbers, not names.
    //
    // This used to collect TDBID.ToStringDEBUG output. That helper reads TweakDB's debug
    // name table, which release builds of the game do not ship, so on 2.31 every entry
    // was an empty string. The empty strings serialised fine, crossed the wire fine, and
    // then failed on the far side as eight "ItemID creation failed" warnings per spawn -
    // which is why remote players had no clothes or weapons.
    auto equipment = Vector<uint64_t>();

    Red::DynArray<uint64_t> items;
    Red::CallVirtual(this, "GetPlayerItems", items);

    for (auto item : items)
        equipment.push_back(item);

    // One line for the lot, rather than one per item. This runs on every equipment read,
    // and eight lines of raw ids per read pushed the things worth reading off the screen.
    spdlog::info("[Appearance] read {} equipment item(s) from the local player", equipment.size());

    return equipment;
}

void AppearanceSystem::AddEntity(const Red::EntityID entityID, const Red::DynArray<Red::TweakDBID>& items, const Vector<uint8_t> ccstate)
{
    // Kept, trimmed to one line.
    //
    // These were three PROBE lines placed to find the spawn crash of 12 August, which was
    // fixed that day. The hunt is over; the fact is not - what a remote player arrives
    // carrying is the first thing worth knowing when they look wrong, and it has earned
    // its place several times since.
    spdlog::info("[Appearance] entity {:x}: {} equipment item(s), {} bytes of ccstate",
                 entityID.hash, items.Size(), ccstate.size());

    {
        std::lock_guard lock(m_mapLock);
        m_playerEquipment[entityID] = items;
        m_playerCcstate[entityID] = ccstate;
    }

    // The identity fingerprint for this entity, at the moment its data arrives. Compare
    // against the matching 'apply' line - see HashBytes above.
    spdlog::info("[Identity] add   entity {:x}: ccstate {} bytes hash={:016x}, equipment {} items hash={:016x}",
                 entityID.hash, ccstate.size(), HashBytes(ccstate.data(), ccstate.size()),
                 items.Size(), HashEquipment(items));

}

Vector<uint8_t> AppearanceSystem::GetEntityCcstate(const Red::EntityID entityID)
{
    std::lock_guard lock(m_mapLock);

    const auto it = m_playerCcstate.find(entityID);
    if (it == m_playerCcstate.end())
        return {};

    return it->second;
}

void AppearanceSystem::SetEntityName(Red::EntityID entityID, const std::string& acName)
{
    std::lock_guard lock(m_mapLock);
    m_playerNames[entityID] = acName;
}

std::string AppearanceSystem::GetEntityName(Red::EntityID entityID) const
{
    std::lock_guard lock(m_mapLock);
    const auto it = m_playerNames.find(entityID);
    return it == m_playerNames.end() ? std::string() : it->second;
}

// Whether the ITransactionSystem vtable slots AddItems calls through were decoded on THIS
// game build - see IsGame231Layout. Anything other than 2.31 takes the script path; see the
// call site in ApplyAppearance.
static bool IsDecodedTransactionLayout()
{
    static const bool s_decoded = [] {
        const bool decoded = IsGame231Layout();
        if (!decoded)
            spdlog::warn("[Appearance] not the 2.31 layout - remote players are dressed through the script "
                         "TransactionSystem API, not the native vtable path");
        return decoded; }();
    return s_decoded;
}

void AddItems(Red::Handle<Red::game::Object> & object, Red::DynArray<Red::TweakDBID> const & items, game::ui::CharacterCustomizationState const * state)
{
    auto system = Red::GetGameSystem<Red::game::ITransactionSystem>();
    for (auto item : items)
    {
        auto itemID = Red::ItemID();
        ItemID_Create(&itemID, item, -1);
        if (!itemID.IsValid())
        {
            spdlog::warn("ItemID creation failed");
            continue;
        }

        auto item_record = Red::Handle<Red::game::data::Item_Record>();
        GetItemRecord(&item_record, item);
        if (!item_record)
        {
            spdlog::warn("Item record not found");
            continue;
        }
        
        // Was a raw address (hash 1934369954), which patch 2.51 dropped - and because
        // Core::RawFunc resolves on first call, that was a TerminateProcess the first time any
        // remote player's equipment was built, with no warning anywhere earlier. Now an RTTI
        // call that fails safe; see GetPlacementSlotHandle in Game/CharacterCustomizationSystem.h
        // for the evidence that the accessor exists on 2.51.
        auto placementSlotHandle = Red::Handle<Red::game::data::AttachmentSlot_Record>();
        if (!GetPlacementSlotHandle(item_record, placementSlotHandle, 0))
        {
            spdlog::warn("Placement slot not found... kinda weird");
            continue;
        }

        auto placementSlot = placementSlotHandle.instance->recordID;

        auto appearanceName = EvalCName(&item_record.instance->appearanceName);
        std::string appearance = appearanceName.ToString();
        // auto suffixes = EvalArrayTweakDBID(&item_record.instance->appearanceSuffixes);
        // for (auto const suffix : suffixes) {
        //     if (suffix == Red::TweakDBID("itemsFactoryAppearanceSuffix.Gender")) {
        //         if (state->isBodyGenderMale) {
        //             appearance.append("&Male");
        //         } else {
        //             appearance.append("&Female");
        //         }
        //     } else if (suffix == Red::TweakDBID("itemsFactoryAppearanceSuffix.Camera")) {
        //         appearance.append("&TPP");
        //     } else if (suffix == Red::TweakDBID("itemsFactoryAppearanceSuffix.Partial")) {
        //         appearance.append("&Full");
        //     } else if (suffix == Red::TweakDBID("itemsFactoryAppearanceSuffix.HairType")) {
        //         if (state->tags.Contains("Short")) {
        //             appearance.append("&Short");
        //         } else if (state->tags.Contains("Long")) {
        //             appearance.append("&Long");
        //         } else if (state->tags.Contains("Dreads")) {
        //             appearance.append("&Dreads");
        //         } else if (state->tags.Contains("Buzz")) {
        //             appearance.append("&Buzz");
        //         } else {
        //             appearance.append("&Bald");
        //         }
        //     }
        // }
        // The two ToStringDEBUG calls that used to log the item and slot names here are
        // gone. TweakDB's debug name table is stripped from release builds, so both
        // returned an empty string on 2.31 - two TweakDB lookups per item per spawn to
        // print nothing.
        // Hash 3029088864 is gone on 2.51 and nothing was found to replace it, so this is
        // guarded: without the guard the first remote player's first garment killed the
        // process. Skipping it drops the variant suffix from the appearance name, so the
        // garment renders in its base variant - visibly wrong, and survivable.
        Red::CString redAppStr;
        if (const auto getItemAppearanceName =
                NcoGuardedAddress::TryGet<kHash_GetItemAppearanceName, GetItemAppearanceName_t>())
        {
            getItemAppearanceName(&redAppStr, object, object, item_record, itemID);
        }
        else
        {
            static bool s_warned = false;
            if (!s_warned)
            {
                s_warned = true;
                spdlog::error("[Appearance] GetItemAppearanceName (hash {}) is not in this game "
                              "build's address library - appearance variant suffixes will be "
                              "omitted. Run tools/address-sweep/Sweep.ps1.",
                              kHash_GetItemAppearanceName);
            }
        }
        spdlog::info("[Appearance] {}{}", appearance, redAppStr.c_str());
        appearance.append(redAppStr.c_str());

        appearanceName = appearance.c_str();

        auto params = Red::game::ItemModParams();
        params.quantity = 1;
        params.itemID = itemID;

        auto context = Red::game::AddItemToSlotContext();
        context.object = object.instance;
        context.slotID = placementSlot;
        context.itemID = itemID;
        // context.itemID.flags |= 1;
        // context.ignoreRestrictions = 1;
        context.renderingPlane = Red::ERenderingPlane::RPl_Scene;
        // context.renderingPlane = Red::ERenderingPlane::RPl_Weapon;
        context.garmentAppearanceName = appearanceName;

        auto given = system->GiveItem(*object, params);
        if (given)
        {
            auto added = system->AddItemToSlot(context);
            if (!added)
            {
                // Previously logged nothing identifying - every failure looked the same
                // in the log and this line was seen ~106 times in one evening with no way
                // to tell which item/slot/puppet was involved. A dropped equip here leaves
                // the puppet's async garment part-entities attached to a still-assembling
                // entity, a plausible delayed 0xC0000005 source.
                spdlog::warn("[Appearance] AddItemToSlot failed: entity {:x}, item {:016x}, slot {:016x}",
                             object->id.hash, static_cast<uint64_t>(item), static_cast<uint64_t>(placementSlot));
            }
        } else
        {
            spdlog::warn("[Appearance] GiveItem failed: entity {:x}, item {:016x}",
                          object->id.hash, static_cast<uint64_t>(item));
        }
    }
}

bool AppearanceSystem::ApplyAppearance(Red::Handle<Red::game::Object> object)
{
    // Was placed to prove the appearance callback fired at all for a puppet that then
    // crashed. That crash is fixed and this line has no reader now - the lines that
    // follow it say everything it did, and more usefully.

    if (!object.instance)
    {
        spdlog::error("[Appearance] ApplyAppearance called with a null object - aborting");
        return false;
    }

    // One locked copy-out for everything this function needs from the maps. The rest of
    // the function works on the copies, so nothing engine-facing runs under the lock -
    // and GetEntityName is NOT called here because it takes the same (non-recursive)
    // lock.
    Vector<uint8_t> bytes;
    Red::DynArray<Red::TweakDBID> items;
    std::string name;
    {
        std::lock_guard lock(m_mapLock);

        const auto ccIt = m_playerCcstate.find(object.instance->id);
        if (ccIt == m_playerCcstate.end())
        {
            // not our entity
            return false;
        }
        bytes = ccIt->second;

        const auto eqIt = m_playerEquipment.find(object.instance->id);
        if (eqIt != m_playerEquipment.end())
            items = eqIt->second;

        const auto nameIt = m_playerNames.find(object.instance->id);
        if (nameIt != m_playerNames.end())
            name = nameIt->second;
    }

    if (bytes.size() == 0)
    {
        spdlog::info("no bytes for {}", object->id.hash);
        return false;
    }

    // The identity fingerprint at the moment of application. If two players render as
    // each other and this line's hashes MATCH their 'add' lines, the swap happened
    // downstream of us - in the engine's appearance changer. If they differ, it is ours.
    spdlog::info("[Identity] apply entity {:x}: ccstate {} bytes hash={:016x}, equipment {} items hash={:016x}, name '{}'",
                 object.instance->id.hash, bytes.size(), HashBytes(bytes.data(), bytes.size()),
                 items.Size(), HashEquipment(items), name);

    // The name on the puppet.
    //
    // This was hardcoded to "Test" upstream. Left alone, the nameplate falls back to the
    // TweakDB record the puppet was built from - Character.MaMuppet - which is why every
    // remote player appeared as "Panam" regardless of who they were.
    //
    // The name comes from the server, which got it from Discord. A client never says who
    // it is; it is told.
    if (!name.empty())
        object.instance->displayName.unk08 = Red::CString(name.c_str());

    spdlog::info("Loaded bytes: {}", bytes.size());

    // Hash 2710710832 is gone on 2.51. Guarded rather than replaced: the RTTI route
    // (CRTTISystem::Get()->GetClass("gameuiCharacterCustomizationState")->CreateInstance())
    // has a hash that IS present, but building a correct Handle around an engine object made
    // that way is unverified, and an unverified instantiation trades a known crash for an
    // unknown one. The null branch below already does the right thing.
    Red::Handle<game::ui::CharacterCustomizationState> stateHandle;
    if (const auto createHandle = NcoGuardedAddress::TryGet<kHash_CreateHandle_CharacterCustomizationState,
                                                           CreateHandle_CharacterCustomizationState_t>())
    {
        createHandle(&stateHandle);
    }
    else
    {
        spdlog::error("[Appearance] CreateHandle_CharacterCustomizationState (hash {}) is not in "
                      "this game build's address library - this remote player gets a default "
                      "appearance. Run tools/address-sweep/Sweep.ps1.",
                      kHash_CreateHandle_CharacterCustomizationState);
    }

    if (!stateHandle.instance)
    {
        spdlog::error("[Appearance] CreateHandle_CharacterCustomizationState returned null - aborting");
        return false;
    }

    if (bytes.empty())
    {
        spdlog::warn("[Appearance] no ccstate bytes for this entity - appearance will be default");
    }
    else
    {
        auto reader = CMPReader(bytes);
        CharacterCustomizationState_Serialize(stateHandle.instance, &reader);

        // A short or mis-sized ccstate blob used to deserialize "successfully" into
        // garbage customization arrays (Serialize silently stopped writing once the
        // buffer ran out). Now that a real under-run is reported, refuse to build a
        // puppet's appearance from it - a default appearance is a visible, harmless
        // fallback; garbage customization keys feeding into the appearance job later
        // is a plausible crash input, and worse on the bigger female payloads.
        if (!reader.IsOK() || reader.GetOffset() != bytes.size())
        {
            spdlog::error("[Appearance] ccstate for entity {:x} did not deserialize cleanly "
                           "(consumed {}/{} bytes, ok={}) - aborting apply, appearance stays default",
                           object.instance->id.hash, reader.GetOffset(), bytes.size(), reader.IsOK());
            return false;
        }
    }

    // shouldn't be needed
    // Red::CallVirtual(this, "AddBodyParts", object, stateHandle.instance->isBodyGenderMale);

    auto ps = reinterpret_cast<Red::game::PuppetPS*>(object.instance->persistentState.instance);
    if (!ps)
    {
        spdlog::error("[Appearance] puppet persistentState is null - aborting before writing unk72");
        return false;
    }
    // checked during item adding process for &TPP
    ps->unk72[0] = 1;

    // old method
    // Red::CallVirtual(this, "AddItems", object);

    // c++ method - items were copied out under the lock at the top of this function
    // if (stateHandle.instance->isBodyGenderMale) {
    //     // items.PushBack("Items.PlayerMaTppHead");
    //     items.PushBack("Items.MuppetMaHead");
    // } else {
    //     // items.PushBack("Items.PlayerWaTppHead");
    //     items.PushBack("Items.MuppetWaHead");
    // }
    // items.PushBack("Items.MuppetArms");
    //
    // Native dressing only on the layout it was decoded on.
    //
    // AddItems reaches GiveItem and AddItemToSlot through hand-numbered ITransactionSystem
    // vtable slots (0x250 and on) that were read off 2.31 and carried to 2.5 unverified. On
    // 2.5 that call lands somewhere else: a new tester's game died every time, 16 seconds
    // after joining, the instant it dressed the one other player in the world (0xC0000005
    // reading 0xFFFFFFFF in Cyberpunk2077.exe right after the "[Appearance] holstered_default"
    // line, 2026-11-01 23:05 and 23:08). Any client seeing anybody with a stored look crashed.
    //
    // The script version calls the same two operations through TransactionSystem's
    // declared API, which the redscript compiler checks against the installed game - so it
    // survives a patch that moves the vtable. It does not pass a garment appearance name,
    // so a remote outfit can render with the item's default variant; a plain outfit is
    // recoverable, a client that crashes on contact is not.
    if (IsDecodedTransactionLayout())
        AddItems(object, items, stateHandle.instance);
    else
        Red::CallVirtual(this, "AddItems", object);

    // spdlog::info("head groups read:");
    // for (auto &group : stateHandle.instance->unk70) 
    // {
    //     spdlog::info(group.name.ToString());
    // }
    // ma
    //  TPP
    //  FPP
    //  hairs
    //  character_customization
    //  TPP_proxy
    //  FPP_proxy
    //  FPP_hairs
    //  TPP_photomode
    //  beards
    //  face
    //  finalSceneBruises
    // wa
    //  TPP
    //  FPP
    //  hairs
    //  character_customization
    //  TPP_proxy
    //  FPP_proxy
    //  FPP_hairs
    //  TPP_photomode
    //  face
    //  finalSceneBruises

    // spdlog::info("body groups read:");
    // for (auto &group : stateHandle.instance->unk80) 
    // {
    //     spdlog::info(group.name.ToString());
    // }
    // FPP_Body
    // TPP_Body
    // character_creation
    // genitals
    // breast

    // FPP_Body
    // TPP_Body
    // character_creation
    // genitals
    // breast
    // lifted_feet
    // flat_feet

    // spdlog::info("arm groups read:");
    // for (auto &group : stateHandle.instance->unk90) 
    // {
    //     spdlog::info(group.name.ToString());
    // }
    // holstered_default
    // holstered_strong
    // unholstered_strong
    // holstered_nanowire
    // unholstered_nanowire
    // character_customization
    // personal_link_simple
    // personal_link_advanced      
    // holstered_launcher
    // unholstered_launcher
    // holstered_mantis
    // unholstered_mantis
    // nails

    // holstered_default_tpp
    // holstered_default_fpp
    // holstered_strong_tpp
    // holstered_strong_fpp
    // unholstered_strong
    // holstered_nanowire_tpp
    // holstered_nanowire_fpp
    // unholstered_nanowire
    // character_customization
    // personal_link_simple
    // personal_link_advanced
    // holstered_launcher_tpp
    // holstered_launcher_fpp
    // unholstered_launcher
    // holstered_mantis_tpp
    // holstered_mantis_fpp
    // unholstered_mantis
    // nails

    // Has this face/body already been scheduled onto this puppet?
    //
    // Clothing and customization arrive in ONE message, so a holstered weapon changing
    // the visual item count - which it does on its own, every possessions autosave -
    // re-ran everything below for a face that had not changed a byte. Live, 2026-09-04:
    // 15 applies in 16 minutes, all with ccstate hash 78a96dec..., the observing client
    // dying on the last one right after "Scheduling change". The items above are cheap
    // and idempotent, so they always run; asking the engine to synchronise an appearance
    // it is already displaying is the part that is neither.
    // Taken now, not later: `object` is MOVED into the completion capture below, so
    // reading its id after that point reads a moved-from handle.
    const auto objectId = object.instance->id;

    const uint64_t ccstateHash = HashBytes(bytes.data(), bytes.size());
    bool alreadyScheduled = false;
    {
        std::lock_guard lock(m_mapLock);
        const auto it = m_scheduledCcstate.find(objectId);
        alreadyScheduled = (it != m_scheduledCcstate.end() && it->second == ccstateHash);
    }

    if (alreadyScheduled)
    {
        spdlog::info("[Appearance] entity {:x} already wears this exact state (hash={:016x}) - "
                     "clothing applied, customization left alone",
                     object.instance->id.hash, ccstateHash);
        return true;
    }

    if (stateHandle)
    {
        spdlog::info("Scheduling change");

        Red::DynArray<Red::world::EntityAppearanceChangeParameter::Key> keys;
        CollectCustomizationKeys(stateHandle.instance, keys);

        // How many appearance keys the remote player's state actually produced.
        //
        // This one number decides where the face bug lives, and nothing else in the log
        // can tell us. Established so far: the correct remote appearance arrives (6586
        // bytes where the local player's is 6518), deserialises, and their clothes apply
        // from the separate equipment path - yet each player sees the OTHER wearing their
        // own whole character. The puppet is built from player_ma_tpp_cutscene.ent, the
        // PLAYER template, which customises itself from the local player - so "the change
        // did not take" and "they look exactly like me" are the same outcome.
        //
        //   0 keys  -> the state is not resolving its options. The bytes are right but
        //              GetHeadCustomization has nothing to map them through, so an empty
        //              change is scheduled and the template's own face survives.
        //   n keys  -> the keys exist and something downstream overrides them, which puts
        //              the fault in the entity template rather than in this state.
        //
        // Guessing between those two means editing native appearance code blind, and a
        // wrong guess here crashes the game on spawn rather than failing visibly.
        spdlog::info("[Appearance] remote state produced {} customization key(s), male={}",
                     keys.Size(), stateHandle.instance->isBodyGenderMale);

        auto changer = Red::GetRuntimeSystem<Red::world::RuntimeSystemEntityAppearanceChanger>();
        Red::WeakHandle<Red::game::Object> weakHandle = object;
        Span<Red::world::EntityAppearanceChangeParameter::Key> old_keys = {
            .start = nullptr,
            .end = nullptr
        };

        // keys was a stack-lifetime DynArray: this Span pointed into its heap-allocated
        // entries, which is fine ONLY if ScheduleSynchronizedAppearanceChanges reads the
        // span before returning. If it defers reading the spans until the change actually
        // executes (plausible - it takes a completion callback, i.e. it is async), this
        // read freed memory seconds later - a use-after-free that reproduces more on
        // female states (more customization groups -> more keys -> bigger, differently
        // reused allocations), matching the female-biased crash signature. Moving keys
        // onto the heap and keeping it alive in the SAME capture as stateHandle/object
        // (already tied to completion) makes the span's backing memory outlive the
        // engine's read regardless of when that read happens.
        auto keysStorage = std::make_shared<Red::DynArray<Red::world::EntityAppearanceChangeParameter::Key>>(std::move(keys));
        Span<Red::world::EntityAppearanceChangeParameter::Key> new_keys = {
            .start = keysStorage->Data(),
            .end = &keysStorage->Data()[keysStorage->Size()]
        };
        const std::function<void (void)> callback = [stateHandle = std::move(stateHandle), object = std::move(object), keysStorage](void)
        {
            // AddItems(object, items, stateHandle.instance);

            // this might not be needed? - JACK
            // also makes wa faces disappear :/

            // spdlog::info("Changed callback");
            // // TransactionSystem::sub_440(object, std::function);
            // // hide some components based on Get*Customization
            // // MorphHead;
            
            // stateHandle.instance->MorphHead("TPP", true, object, true);
            // // stateHandle.instance->MorphHead("face", true, object, true);
            // stateHandle.instance->MorphHead("hairs", true, object, true);
            
            // if (stateHandle.instance->isBodyGenderMale) 
            // {
            //     stateHandle.instance->MorphHead("beards", true, object, true);
            // }

            // stateHandle.instance->MorphBody("TPP_Body", true, object, true);
            // // stateHandle.instance->MorphBody("genitals", true, object, true);
            // // stateHandle.instance->MorphBody("breast", true, object, true);

            // stateHandle.instance->MorphArms("holstered_default", true, object, true);
            // // stateHandle.instance->MorphArms("nails", true, object, true);

            // stateHandle.instance->ApplyHead("TPP", true, object);
            // // stateHandle.instance->ApplyHead("face", true, object);
            // stateHandle.instance->ApplyHead("hairs", true, object);
        
            // if (stateHandle.instance->isBodyGenderMale) 
            // {
            //     stateHandle.instance->ApplyHead("beards", true, object);
            // }

            // stateHandle.instance->ApplyBody("TPP_Body", true, object);
            // // stateHandle.instance->ApplyBody("genitals", true, object);
            // // stateHandle.instance->ApplyBody("breast", true, object);

            // stateHandle.instance->ApplyArms("holstered_default", true, object);
            // // stateHandle.instance->ApplyArms("nails", true, object);
        
            // // auto apprSystem = Red::GetGameSystem<AppearanceSystem>();
            // // Red::CallVirtual(apprSystem, "AddItems", object);
            // // Red::CallVirtual(apprSystem, "AddBodyParts", object, stateHandle.instance->isBodyGenderMale);
            
        };
        ScheduleSynchronizedAppearanceChanges(changer, weakHandle, &old_keys, &new_keys, callback, 0);

        // Recorded AFTER the schedule is accepted, so a failure before this point is
        // retried by the next update rather than being remembered as done.
        {
            std::lock_guard lock(m_mapLock);
            m_scheduledCcstate[objectId] = ccstateHash;
        }
    }
    else
    {
        spdlog::warn("CustomizationState was null");
    }

    return true;
}
