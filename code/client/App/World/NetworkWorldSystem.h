#pragma once

#include "Core/Hooking/HookingAgent.hpp"
#include "RED4ext/Scripting/Natives/Generated/Vector4.hpp"
#include "RED4ext/Scripting/Natives/Generated/Quaternion.hpp"
#include "RED4ext/Scripting/Natives/Generated/game/IBlackboard.hpp"
#include "RED4ext/Scripting/Natives/Generated/game/bb/ScriptID_Int32.hpp"
#include "Network/Client.h"
#include "Red/TypeInfo/Macros/Definition.hpp"
#include <RED4ext/Scripting/Natives/inkWidget.hpp>
#include "AppearanceSystem.h"
#include "App/Voice/VoiceAudioManager.h"
#include "App/Voice/VoiceClient.h"

// Vectored crash handler + terminate/abort hooks. Idempotent; see the definition.
void InstallCrashReporter();
#include "ChatSystem.h"
#include "InterpolationSystem.h"
#include "VehicleSystem.h"

struct NetworkWorldSystem : RED4ext::IGameSystem, Core::HookingAgent, flecs::world
{
    RTTI_IMPL_TYPEINFO(NetworkWorldSystem);
    RTTI_IMPL_ALLOCATOR();

    static uint64_t GetTick();

    NetworkWorldSystem();

    bool Spawn(uint64_t aServerId, const Red::Vector4& aPosition, const Red::Quaternion& aRotation, const Red::DynArray<Red::TweakDBID>& aEquipment, const Vector<uint8_t> aCcstate, bool aIsMale, const std::string& acUsername = {}, const std::string& acRecord = {});
    void DeSpawn(uint64_t aServerId) const;

    Red::Handle<Red::Entity> GetEntity(Red::EntityID aId) const;
    flecs::entity GetEntityByServerId(uint64_t aServerId) const;
    Red::EntityID GetEntityIdByServerId(uint64_t aServerId) const;
    flecs::entity FindEntity(Red::EntityID aId) const;

    void SetRemotePlayerId(uint64_t aId) { m_remotePlayerId = aId; }
    std::optional<uint64_t> GetRemotePlayerId() const { return m_remotePlayerId; }

    Red::Handle<AppearanceSystem> GetAppearanceSystem() const { return m_appearanceSystem; }
    Red::Handle<ChatSystem> GetChatSystem() const { return m_chatSystem; }
    Red::Handle<InterpolationSystem> GetInterpolationSystem() const { return m_interpolationSystem; }
    Red::Handle<VehicleSystem> GetVehicleSystem() const { return m_vehicleSystem; }

    void Update(uint64_t aTick);

    void OnInitialize(const RED4ext::JobHandle& aJob) override;

    void Connect();
    // The main menu's CONNECT and PLAY: never spawns on authentication, because on 2.5 a
    // player object exists behind the menu and the in-world test cannot tell the difference.
    void ConnectFromMenu();
    void ConnectAs(bool aFromMenu);
    void Disconnect();
    void OnConnected();
    void OnDisconnected(Client::EDisconnectReason);

    // Joining is a decision someone makes in the main menu, but it cannot be acted on
    // there: the menu has no world and no player to put anywhere. The decision has to
    // outlive the save load that follows it.
    //
    // This system is where it lives because it is the one thing in the chain that
    // survives. Game systems are created once per session and stay put while worlds
    // attach and detach around them - which is exactly why OnInitialize runs once and
    // OnWorldAttached runs for every world. Script state does not survive; this does.
    void RequestJoin();

    // Called from the main menu when MULTIPLAYER - NEW CHARACTER is chosen.
    //
    // The server captures an appearance on first spawn only for a player who has NO
    // character, which means NEW CHARACTER could never actually replace one. Somebody with
    // an existing character went through the whole creator, connected, and was spawned as
    // the character they had just replaced - hyliangenesis built a male V and stayed female
    // for a day, and their stored record never changed.
    //
    // The server cannot tell the difference on its own: from its side, a returning player
    // and a player who just rebuilt themselves look identical. Only the client knows which
    // menu entry was pressed, so the client is what says so.
    void MarkNewCharacter();
    void ClearNewCharacter();

    // Capturing what the player is carrying, so the SERVER owns it rather than their save.
    //
    // Three calls rather than one, because redscript is what can read an inventory - the
    // item API is script-side and documented there - while only C++ can put it on the
    // wire. Passing an array across that boundary means marshalling a struct array through
    // RTTI; passing two numbers at a time does not. The cost is three calls instead of
    // one, which is nothing next to getting the marshalling subtly wrong.
    //
    // Begin clears whatever a previous capture left. A capture that half-completed and
    // then failed must not merge into the next one and hand somebody an inventory that is
    // partly their own and partly a stale copy.
    void BeginInventoryCapture();
    void AddInventoryItem(uint64_t aId, uint32_t aQuantity);
    void EndInventoryCapture(int64_t aMoney);

    // The lifepath chosen in the creator, pushed over from script during capture.
    //
    // Carries the game's own gamedataLifePath value unchanged rather than a name or a
    // mod-specific enum, so nothing translates it twice. The server does the mapping once.
    void SetLifepath(uint32_t aLifepath);

    // Number back to TweakDBID, because redscript cannot.
    //
    // TDBID exposes ToNumber and no inverse - the conversion is one-way in script. A
    // TweakDBID IS its number though, so C++ reconstructs it for nothing, and this keeps
    // the item API calls in redscript where the compiler checks them.
    Red::TweakDBID TdbidFromNumber(uint64_t aValue) const;

    // Skills, street cred and level ride the same capture as possessions - they are saved
    // at the same moment and describe the same character, and a second message would be a
    // second thing to keep in step.
    void AddProficiency(uint32_t aType, int32_t aLevel);
    void AddAttribute(uint32_t aType, int32_t aValue);
    void AddPerk(uint32_t aType, int32_t aLevel);

    // Where the player is standing, as the game's own district name - read script-side
    // from the PreventionSystem during the same capture, because districts are a script
    // API like items are. Rides the save as SaveCharacterRequest.location.
    void ReportLocation(const Red::CString& acLocation);

    // Restoring attributes. Perks are stored but not yet handed back - see the note in
    // Inventory.reds; buying them back has prerequisites and spends points, and getting
    // that wrong rebuilds somebody's character wrongly rather than failing cleanly.
    // World facts - which doors the server says are open. Read out one at a time like
    // everything else on this boundary.
    uint32_t GetFactCount() const;
    Red::CString GetFactName(uint32_t aIndex) const;
    int32_t GetFactValue(uint32_t aIndex) const;

    void AddVehicle(const Red::CString& acName);

    // The balance the server last told us to have, for the script side to apply.
    int32_t GetTargetMoney() const { return m_targetMoney; }

    uint32_t GetRestoreVehicleCount() const;
    Red::CString GetRestoreVehicle(uint32_t aIndex) const;

    uint32_t GetRestorePerkCount() const;
    uint32_t GetRestorePerkType(uint32_t aIndex) const;
    int32_t GetRestorePerkLevel(uint32_t aIndex) const;

    // What the record says this character was last wearing - see MpInventory.RestoreWorn.
    uint32_t GetRestoreWornCount() const;
    uint64_t GetRestoreWornId(uint32_t aIndex) const;
    void MarkWornRestored();

    uint32_t GetRestoreAttributeCount() const;
    uint32_t GetRestoreAttributeType(uint32_t aIndex) const;
    int32_t GetRestoreAttributeValue(uint32_t aIndex) const;

    // A way for redscript to say something into a log we can actually read.
    //
    // FTLog goes somewhere none of the mod's logs collect - not CyberpunkMP.log, not the
    // RED4ext log, not redscript's own. Every script-side message written tonight went
    // into the void, so "the restore did not run" and "I cannot see the restore run" were
    // indistinguishable, and an evening went on the difference.
    // Walk UP the widget tree and report every ancestor - see the definition. redscript
    // cannot do this: inkWidget in 2.31 has Reparent and no GetParentWidget, so script can
    // only walk down. This is what the HUD bug needs and nothing else could provide.
    void LogWidgetAncestry(const Red::Handle<Red::ink::Widget>& aWidget, const Red::CString& acLabel) const;

    // PHASE 1 EXPERIMENT - see Settings.h. Read by redscript so the experiment can gate
    // itself without a second source of truth for the flag.
    bool IsModLocalPuppetEnabled() const;
    bool IsModLocalPuppetFemale() const;
    Red::CString GetLocalPuppetRecord() const;

    void ScriptLog(const Red::CString& acText) const;

    // The selected character's attributes, addressed the same way the rest of the roster is:
    // by index, one value per call. Verbose on purpose - it is the shape every other roster
    // accessor already uses, and a shape redscript can consume without a struct binding.
    uint32_t GetRosterAttributeCount(uint32_t aIndex) const;
    uint32_t GetRosterAttributeType(uint32_t aIndex, uint32_t aAttribute) const;
    int32_t GetRosterAttributeValue(uint32_t aIndex, uint32_t aAttribute) const;

    // The proficiencies, the same shape: the dossier reads street cred out of them by the
    // game's own enum, and names a playstyle from the highest skill. Uninterpreted here for
    // the same reason as the attributes - script is the side that knows what a type means.
    uint32_t GetRosterProficiencyCount(uint32_t aIndex) const;
    uint32_t GetRosterProficiencyType(uint32_t aIndex, uint32_t aProficiency) const;
    int32_t GetRosterProficiencyLevel(uint32_t aIndex, uint32_t aProficiency) const;

    // Server-counted seconds in the world. Uint32 across the boundary - redscript casts
    // between Int32/Uint32/Float comfortably and has no Int64 literals worth fighting;
    // 136 years of play time fit regardless.
    uint32_t GetRosterPlayTimeSeconds(uint32_t aIndex) const;

    // The district the character last stood in, as their game named it at the last save.
    // Empty means the server has nothing recorded, same contract as the lifepath.
    Red::CString GetRosterLastLocation(uint32_t aIndex) const;

    // Applying what the server sent back. Mirrors the capture side: native holds the data
    // that came off the wire, script does the work, and only scalars cross between them.
    uint32_t GetRestoreCount() const;
    uint64_t GetRestoreId(uint32_t aIndex) const;
    uint32_t GetRestoreQuantity(uint32_t aIndex) const;
    // Int32 rather than Int64: redscript has no cast between them, and eddies do not
    // come close to two billion. The record and the wire keep the wider type.
    int32_t GetRestoreMoney() const;

    // "Put the restored items ON" - true only for a starter kit.
    bool ShouldEquipRestored() const { return m_restoreShouldEquip; }
    void ClearEquipRestored() { m_restoreShouldEquip = false; }
    bool ConsumeJoinRequest();

    // ---------------------------------------------------------------------------
    // The character this ACCOUNT owns, as the server reported it at sign-in.
    //
    // Read by the selector. Never derived from the Cyberpunk save on disk - that save is
    // the world template, not anybody's identity, and treating it as one is how the local
    // save creeps back in as the source of truth.
    // ---------------------------------------------------------------------------
    void SetCharacterStatus(bool aHasCharacter, const char* acName, int32_t aLevel, bool aSpawnedBefore);

    // Has the server told us yet? False until the authentication reply lands, which is
    // what the selector waits on rather than assuming "no character".
    bool IsCharacterStatusKnown() const { return m_characterStatusKnown; }

    bool HasCharacter() const { return m_hasCharacter; }
    Red::CString GetCharacterName() const { return Red::CString(m_characterName.c_str()); }
    int32_t GetCharacterLevel() const { return m_characterLevel; }
    bool HasCharacterSpawnedBefore() const { return m_characterSpawnedBefore; }

    // Called when the world is up and the player pressed PLAY: sends the spawn that was
    // held back while they were on the selector.
    void EnterWorld();

    // Ask the server to delete this account's character. The confirmation happens on the
    // client, in front of the person losing it, before this is called.
// ------------------------------------------------------------------------------
    // The character roster, for the selector.
    //
    // Read out one scalar at a time, the same shape the restore inventory uses: scalars
    // cross the native boundary comfortably and arrays of structs do not.
    // Takes the server.s roster whole. Called from BOTH places it arrives - the
    // authentication reply and NotifyCharacterList - so the two cannot drift.
    void AdoptRoster(const Vector<server::CharacterSummary>& acCharacters, int32_t aSlots);

    uint32_t GetRosterCount() const { return static_cast<uint32_t>(m_roster.size()); }
    Red::CString GetRosterId(uint32_t aIndex) const;
    Red::CString GetRosterName(uint32_t aIndex) const;
    Red::CString GetRosterLifepath(uint32_t aIndex) const;
    int32_t GetRosterLevel(uint32_t aIndex) const;
    int32_t GetRosterSlot(uint32_t aIndex) const;
    bool IsRosterActive(uint32_t aIndex) const;
    bool HasRosterSpawnedBefore(uint32_t aIndex) const;
    bool IsRosterMale(uint32_t aIndex) const;

    // How many characters this ACCOUNT may hold, as the SERVER decided it. Never computed
    // here - an allowance the client works out is an allowance the client can raise.
    int32_t GetCharacterSlots() const { return m_characterSlots; }

    // Requests, not answers. Each says only that it was sent; the verdict arrives as a new
    // roster or as a refusal on it.
    void SelectCharacterSlot(int32_t aSlot);
    void DeleteCharacterSlot(int32_t aSlot);

    void DeleteCharacter();

    // Tell the server we are back at the selector so it releases our puppet - see
    // HandleLeaveWorldRequest. Without this the server keeps the puppet alive and refuses
    // every select/delete with "leave the world first".
    void LeaveWorld();

    // ---------------------------------------------------------------------------
    // Player-to-player calls, for the PHONE.
    //
    // Read-only state plus three requests. The client renders what the server says and
    // decides nothing: it does not run the ring timeout, does not decide when a call
    // connects, and cannot end one by forgetting about it. A client that misses a
    // NotifyCall shows a stale phone, which the next notification repairs; a client that
    // owned the state could disagree with the server about whether two people are talking,
    // which nothing repairs.
    //
    // Scalar accessors for the same reason as the roster: redscript crosses the native
    // boundary comfortably with scalars and badly with structs.

    // CallState from the server's CallStore.h. 0 dialing, 1 ringing, 2 connected, and the
    // terminal states above that - see IsCallOver there. kNoCall when there is none.
    uint32_t GetCallState() const { return m_callState; }
    bool HasCall() const { return m_callState != kNoCall; }

    // Already resolved through THIS character's phone book, on the server. Two people can
    // see different names for the same number, so this cannot be worked out here.
    Red::CString GetCallName() const { return m_callName.c_str(); }
    Red::CString GetCallNumber() const { return m_callNumber.c_str(); }

    // True when this player is the one being called - decides ANSWER/DECLINE against
    // CANCEL. A server fact, not something inferred from whether the client remembers
    // dialling.
    bool IsCallIncoming() const { return m_callIncoming; }

    // Requests. Each says only that it was sent; the verdict arrives as a NotifyCall.
    void RequestCall(const Red::CString& acNumber);
    void AnswerCall();
    void DeclineCall();
    void HangUpCall();

    // The three above, sharing one sender. Private in spirit - not exposed to script,
    // because a raw action number is exactly the kind of thing that gets miscounted.
    void SendCallControl(uint32_t aAction);

    // Nothing is ringing. Not a CallState value - it is the absence of one, and folding it
    // into the enum would make every server-side switch have to handle a state the server
    // can never be in.
    static constexpr uint32_t kNoCall = 0xFFFFFFFF;

    // A player-to-player trade, for the TRADE PANEL.
    //
    // The call's contract, again: a mirror of the last NotifyTrade, replaced wholesale by
    // the next, and the panel decides nothing - it draws this and sends /trade commands. The
    // server has already turned A and B into mine and theirs, so nothing here knows which
    // side of the session this player is.
    //
    // UNLIKE the call, an ending is HELD rather than cleared: the panel has to say why it
    // closed, and a completed trade's final offers are what MpInventory.ApplyTrade moves in
    // the game. IsTradeLive() is the "is there one" question; the state says which ending.
    //
    // Scalars and an index, for the roster's reason - redscript crosses the boundary well
    // with scalars and badly with structs. Item ids are numbers; TdbidFromNumber turns them
    // back. Money is Int32 for the reason GetRestoreMoney gives.
    uint32_t GetTradeState() const { return m_tradeState; }
    bool IsTradeLive() const { return m_tradeState <= kTradeCommitting; }
    Red::CString GetTradeId() const { return m_tradeId.c_str(); }
    Red::CString GetTradePartner() const { return m_tradePartner.c_str(); }
    bool IsTradeIncoming() const { return m_tradeIncoming; }
    uint32_t GetTradeVersion() const { return m_tradeVersion; }
    int32_t GetTradeMoney(bool aMine) const;
    bool IsTradeConfirmed(bool aMine) const { return aMine ? m_tradeMyConfirmed : m_tradeTheirConfirmed; }
    uint32_t GetTradeItemCount(bool aMine) const;
    uint64_t GetTradeItemId(bool aMine, uint32_t aIndex) const;
    uint32_t GetTradeItemQuantity(bool aMine, uint32_t aIndex) const;
    int32_t GetTradeAvailableMoney() const;
    uint32_t GetTradeHoldingCount() const { return static_cast<uint32_t>(m_tradeHoldings.size()); }
    uint64_t GetTradeHoldingId(uint32_t aIndex) const;
    uint32_t GetTradeHoldingQuantity(uint32_t aIndex) const;
    Red::CString GetTradeReason() const { return m_tradeReason.c_str(); }

    /**
     * True ONCE per completed trade, then false.
     *
     * The item move on completion must happen exactly once - doing it twice gives the
     * receiver a second copy and takes a second one off the giver, and that is the very
     * duplication the server's session lifecycle exists to rule out. The server sends
     * Completed once, but the latch makes "once" a property of this client rather than an
     * assumption about the wire.
     */
    bool TakeTradeCompletion();

    // TradeState values from the server's TradeStore.h. Duplicated as numbers rather than
    // shared, for the reason HandleNotifyCall gives: the client must not grow opinions about
    // what a state means beyond "still going" and "how it ended".
    static constexpr uint32_t kTradeRequested = 0;
    static constexpr uint32_t kTradeOpen = 1;
    static constexpr uint32_t kTradeCommitting = 2;
    static constexpr uint32_t kTradeCompleted = 3;
    static constexpr uint32_t kNoTrade = 0xFFFFFFFF;

    /**
     * Was the game started through the Night City Online launcher?
     *
     * True only when `--online` was passed, which is what the launcher does and what
     * starting Cyberpunk normally does not - see Settings::Load.
     *
     * EXPOSED TO SCRIPT BECAUSE THE TWO HALVES WERE DISAGREEING. The C++ half already
     * honoured this: Core::Application::Update returns early every frame when it is false,
     * so nothing connects and nothing draws. The REDSCRIPT half had no way to ask, so it
     * ran regardless - which meant a plain launch still got multiplayer entries on the main
     * menu, offering to connect and to create characters against a client that could do
     * neither.
     */
    bool IsModEnabled() const;

    // ---------------------------------------------------------------------------
    // Voice devices and capture.
    //
    // Index-based accessors rather than returning a list, matching how the restore
    // inventory is already read from script: redscript handles scalars across the native
    // boundary far more comfortably than arrays of structs.
    //
    // Refresh takes a snapshot; the accessors read it. Enumerating per call would ask
    // Windows for the whole device list once per row drawn.
    // ---------------------------------------------------------------------------
    void VoiceRefreshDevices();

    uint32_t VoiceInputCount() const { return static_cast<uint32_t>(m_voiceInputs.size()); }
    uint32_t VoiceOutputCount() const { return static_cast<uint32_t>(m_voiceOutputs.size()); }

    Red::CString VoiceInputName(uint32_t aIndex) const;
    Red::CString VoiceInputId(uint32_t aIndex) const;
    bool VoiceInputIsDefault(uint32_t aIndex) const;

    // True when the name matches a known system-audio loopback. The UI warns; nothing is
    // hidden, because on some rigs a loopback is deliberately what somebody wants.
    bool VoiceInputIsLoopback(uint32_t aIndex) const;

    Red::CString VoiceOutputName(uint32_t aIndex) const;
    Red::CString VoiceOutputId(uint32_t aIndex) const;

    // Empty id follows the Windows default, which is what somebody wants when they have
    // not chosen deliberately.
    bool VoiceStartCapture(const Red::CString& acDeviceId);
    void VoiceStopCapture();
    bool VoiceIsCapturing() const;

    // Loudest sample since the last call, 0..1. Reading clears it, so a meter shows the
    // interval it is drawing rather than the loudest thing that has ever happened.
    float VoiceInputLevel();

    Red::CString VoiceLastError() const;

    // ---------------------------------------------------------------------------
    // Voice chat proper - microphone to other people's speakers.
    //
    // Separate from the capture calls above, which exist for the settings page's level
    // meter and open a microphone WITHOUT transmitting anything. Starting voice takes over
    // the microphone, so the two are never running at once.
    // ---------------------------------------------------------------------------

    // Empty ids follow the Windows defaults. Returns false and changes nothing on failure -
    // voice refusing to start must never stop somebody playing.
    bool VoiceStart(const Red::CString& acInputDevice, const Red::CString& acOutputDevice);
    void VoiceStop();
    bool VoiceIsRunning() const;

    // Push-to-talk. Frames exist only while this is true; there is no "stopped talking"
    // message, so a lost packet cannot leave a microphone open.
    void VoiceSetTransmitting(bool aOn);
    bool VoiceIsTransmitting() const;

    // 0 whisper, 1 local, 2 yell. The SERVER decides what each means in metres.
    void VoiceSetRange(uint32_t aRange);
    uint32_t VoiceGetRange() const;

    void VoiceSetMicVolume(uint32_t aPercent);
    void VoiceSetPlaybackVolume(uint32_t aPercent);

    // How many people are audible right now, for the speaking indicator.
    //
    // Snapshots the current speaker set so the count and the indexed getter below agree
    // with each other even though the render thread is appending to the real list between
    // the two calls a script makes - without this, index N could stop existing by the time
    // VoiceActiveSpeakerId(N) runs.
    uint32_t VoiceActiveSpeakerCount() const;

    // The Nth speaker from the snapshot the last VoiceActiveSpeakerCount() call took - this
    // is the SERVER id (same space as GetEntityIdByServerId), not an index into anything
    // engine-side. Out of range returns 0, which GetEntityIdByServerId already treats as
    // "nobody".
    uint64_t VoiceActiveSpeakerId(uint32_t aIndex) const;

    // ---------------------------------------------------------------------------
    // Combat, reported from the game's own damage pipeline.
    //
    // The client detects; the SERVER decides. Nothing here applies damage to anybody -
    // these only describe what the local engine just did, and the authoritative answer
    // comes back as NotifyDamageResult. See CombatEventRequest in client.proto.
    // ---------------------------------------------------------------------------

    // Which server entity a local engine entity is. Zero when it is not one of ours -
    // an ordinary NPC, a prop, the local player.
    uint64_t GetServerIdByEntity(Red::EntityID aEntityId) const;

    // Report that the local player just hit something. A CLAIM, not a result.
    void SendCombatEvent(uint64_t aTargetServerId, uint32_t aSourceType, uint32_t aAttackType, uint64_t aSourceId,
                         uint32_t aDamageType, uint32_t aHitZone, float aDamage, const Red::Vector4& aPosition,
                         const Red::Vector4& aDirection, bool aCritical, bool aHeadshot);

    // A quickhack put a status effect on a remote player. Reported because their own game
    // has no other way of learning about it - the effect was applied to a puppet here.
    void SendStatusEffect(uint64_t aTargetServerId, uint64_t aEffectId, uint32_t aStacks, uint64_t aSourceId);

    // Weapon equip/fire/reload, reported by polling state - see MpPollWeapon.
    void SendWeaponEvent(uint32_t aKind, uint64_t aWeaponId, uint32_t aMagazine, uint32_t aReserve);

    // The authoritative quickhack request. Spends RAM and starts a cooldown, unlike the
    // upload notification which is presentation only.
    void SendQuickhackRequest(uint64_t aTargetServerId, uint64_t aQuickhackId, float aRamCost);

    // A quickhack upload started or finished on a remote player, so everyone watching can
    // see it rather than only the attacker.
    void SendQuickhackUpload(uint64_t aTargetServerId, uint32_t aState, uint64_t aQuickhackId, float aDuration);

    // An upload somebody else started, waiting for script to render. Returns the target's
    // ENGINE entity id and reports the state through the out-parameter shape below; zero
    // when nothing is waiting.
    uint64_t ConsumeIncomingUploadTarget();
    uint32_t GetIncomingUploadState() const { return m_incomingUploadState; }

    // Effects the server says landed on US, one at a time. Zero when none are waiting.
    //
    // Drained by script rather than applied in C++: applying a status effect is a script
    // API (StatusEffectHelper), and reaching for it from native would mean marshalling a
    // TweakDBID through RTTI for no benefit.
    uint64_t ConsumeIncomingStatusEffect();

    // The health the server says WE should be on, or -1 when it has not said anything new.
    //
    // A value rather than a delta, deliberately. Deltas accumulate error and diverge the
    // moment one is dropped; an absolute figure from the authority cannot drift, and the
    // server is the only thing that knows what armour and resistances actually did.
    float ConsumeIncomingHealth();

    // Whether the server has us down. Script reads it to stop treating us as upright.
    bool IsDowned() const { return m_downed; }

    // Whether --hackable-puppets was passed. See Hackable.reds.
    bool HackablePuppetsEnabled() const;

    // Why the last request was refused, empty when nothing was. The selector shows this
    // instead of appearing to ignore the button.
    Red::CString GetCharacterError() const { return Red::CString(m_characterError.c_str()); }

    // ---------------------------------------------------------------------------
    // Why the last CONNECTION was refused. Before this existed, a denied join was an
    // spdlog line and a bare disconnect - the reason reached the log file and never the
    // player ("the mod loads but does not connect", every protocol bump). Written by
    // NetworkService when a denial arrives (an AuthenticationResponse with a code, or a
    // transport-level kRefused), read by script when OnDisconnected fires, cleared when
    // the next connect attempt starts so it can never describe the wrong session.
    // ---------------------------------------------------------------------------
    void SetConnectionDenial(uint32_t aCode, const std::string& acMessage, const std::string& acRequiredManifest);
    void ClearConnectionDenial();

    Red::CString GetDenialMessage() const { return Red::CString(m_denialMessage.c_str()); }
    uint32_t GetDenialCode() const { return m_denialCode; }
    Red::CString GetRequiredManifest() const { return Red::CString(m_requiredManifest.c_str()); }

    // True while the client is redialing an involuntarily lost session by itself. Script
    // reads it in OnDisconnected to say "rejoining" instead of treating the drop as final.
    bool IsResuming() const;

    // Called from redscript when the local player is downed - see Death.reds.
    void RequestRespawn();

    // Stores the player's current appearance as their multiplayer character. A manual
    // override; PollAppearanceChanges is what saves in normal use.
    // aAutomatic marks a save nobody asked for - the timer or leaving - so the server
    // knows not to announce it in chat.
    void SaveCharacterAppearance(bool aAutomatic = false);

    // Replaces the loaded body with the character the server stored. See the definition -
    // this is what makes pressing MULTIPLAYER give you your own character rather than
    // whoever is in your Cyberpunk save.
    void ApplyStoredAppearance();

    // EXPERIMENT, admin overlay only: dresses the LOCAL player's body from the stored look the
    // way remote players are dressed, without touching the live state or any save. See the
    // definition. aReplaceTemplateKeys also hands the changer the template's keys to take off.
    void DressLocalBodyFromStoredLook(bool aReplaceTemplateKeys);

    // Watches for the player finishing a mirror or creator session, and saves it for them.
    void PollAppearanceChanges();

    // Writes every native function on the customization system to the log, once, so the
    // way to open the creator can be found rather than guessed at.
    void DumpCustomizationApi() const;

    // What they had while the customization state was still readable. Captured during the
    // session because once it closes the instance is null and there is nothing to read.
    Vector<uint8_t> m_pendingAppearance;
    bool m_pendingIsMale{true};
    bool m_wasCustomising{false};
    bool IsConnected() const;

protected:
    void OnWorldAttached(RED4ext::world::RuntimeScene* aScene) override;
    void OnAfterWorldDetach() override;
    void OnBeforeWorldDetach(RED4ext::world::RuntimeScene* aScene) override;

    void HandleCharacterLoad(const PacketEvent<server::NotifyCharacterLoad>& aMessage);

    // Somebody already in the world changed clothes or had work done. NotifyCharacterLoad
    // only fires at spawn, so without this an outfit change never left the wearer's screen.
    void HandleAppearanceUpdate(const PacketEvent<server::NotifyAppearanceUpdate>& aMessage);

    // Somebody near us said something. Queues the frame and returns - decoding happens on
    // the voice render thread, never here. See VoiceClient.h.
    void HandleVoiceFrame(const PacketEvent<server::NotifyVoiceFrame>& aMessage);

    // A quickhack landed on somebody. Applied to OUR player when we are the target.
    void HandleStatusEffect(const PacketEvent<server::NotifyStatusEffect>& aMessage);

    // The server's verdict on a hit. THE half that makes damage real - without it the
    // whole pipeline detects, validates, broadcasts, and nothing happens to anybody.
    void HandleDamageResult(const PacketEvent<server::NotifyDamageResult>& aMessage);

    // Health and life state changing without a hit - a spawn, a revive, a correction.
    void HandleCombatState(const PacketEvent<server::NotifyCombatState>& aMessage);

    // What another player has drawn. The server has relayed these since the weapon events
    // were added, and until this nothing on the client read them.
    void HandleWeaponEvent(const PacketEvent<server::NotifyWeaponEvent>& aMessage);

    // Somebody is being quickhacked. Rendered with the game's own BeingHacked state.
    void HandleQuickhackUpload(const PacketEvent<server::NotifyQuickhackUpload>& aMessage);

    // The account's characters changed - a delete landed, or one was refused.
    void HandleCharacterList(const PacketEvent<server::NotifyCharacterList>& aMessage);

    // The server made us the driver of a car we are already sitting in - take the seat.
    void HandleVehicleControlAssigned(const PacketEvent<server::NotifyVehicleControlAssigned>& aMessage);

    // Watches what the local player is wearing and tells the server when it changes.
    // Separate from PollAppearanceChanges, which only fires while the character creator is
    // open - equipping a jacket never opens it, which is why clothing never replicated.
    void PollEquipmentChanges();

    // The loadout as last reported, so a poll that finds the same thing stays silent.
    Vector<uint64_t> m_lastSentEquipment;
    void HandleEntityUnload(const PacketEvent<server::NotifyEntityUnload>& aMessage);
    void HandleSpawnCharacterResponse(const PacketEvent<server::SpawnCharacterResponse>& aMessage);

    // The server asking this client to make a character.
    void HandleOpenCharacterCreator(const PacketEvent<server::OpenCharacterCreator>& aMessage);
    void HandleRequestCharacterName(const PacketEvent<server::RequestCharacterName>& aMessage);

    // The server correcting our balance - a purchase, a sale, an admin adjustment.
    void HandleNotifyMoney(const PacketEvent<server::NotifyMoney>& aMessage);

    // Where a call is now. The only thing that writes the call state below.
    void HandleNotifyCall(const PacketEvent<server::NotifyCall>& aMessage);
    void HandleNotifyPossessions(const PacketEvent<server::NotifyPossessions>& aMessage);

    // Where a trade is now. The only thing that writes the trade state below.
    void HandleNotifyTrade(const PacketEvent<server::NotifyTrade>& aMessage);

    /**
     * The trade the panel is showing. Written ONLY by HandleNotifyTrade, every field
     * replaced by each notification - so the panel can never show one side of one version
     * beside the other side of another.
     */
    uint32_t m_tradeState{kNoTrade};
    std::string m_tradeId;
    std::string m_tradePartner;
    bool m_tradeIncoming{false};
    uint32_t m_tradeVersion{0};
    int64_t m_tradeMyMoney{0};
    int64_t m_tradeTheirMoney{0};
    bool m_tradeMyConfirmed{false};
    bool m_tradeTheirConfirmed{false};
    int64_t m_tradeAvailable{0};
    std::vector<std::pair<uint64_t, uint32_t>> m_tradeMyItems;
    std::vector<std::pair<uint64_t, uint32_t>> m_tradeTheirItems;
    std::vector<std::pair<uint64_t, uint32_t>> m_tradeHoldings;
    std::string m_tradeReason;

    // The completed trade whose items have been handed to script to move - the latch
    // behind TakeTradeCompletion. Never cleared: a trade id is never reused.
    std::string m_tradeCompletionTaken;
    bool m_tradeCompletionPending{false};

    // Set while a freshly created character is waiting to be sent to the server.
    bool m_newCharacterPending{false};

    // What the last capture read. Held until a character save sends it.
    Vector<client::ItemStack> m_capturedInventory;
    Vector<client::Proficiency> m_capturedProficiencies;
    Vector<client::Attribute> m_capturedAttributes;
    Vector<client::Perk> m_capturedPerks;
    Vector<server::Attribute> m_restoreAttributes;
    Vector<server::WorldFact> m_worldFacts;
    Vector<server::Perk> m_restorePerks;
    Vector<uint64_t> m_restoreWorn;

    // Equipment reports wait until the re-dress has landed, and the first one afterwards is
    // sent rather than taken as the baseline. See MarkWornRestored.
    std::chrono::steady_clock::time_point m_wornSettleUntil{};
    bool m_sendFirstWornRead{false};
    Vector<String> m_capturedVehicles;
    Vector<String> m_restoreVehicles;
    int32_t m_targetMoney{0};

    // What the server sent on spawn, held until script has applied it.
    Vector<server::ItemStack> m_restoreInventory;
    int64_t m_restoreMoney{0};

    // This character's stored appearance, held until there is a player to put it on.
    //
    // Arrives as a NotifyAppearanceUpdate addressed to our own id, right behind the spawn
    // response. Buffered for the same reason the inventory is: at that moment the player's
    // puppet is still being built, so there is nobody to put a face on yet. Consumed and
    // cleared by ApplyStoredAppearance on the settle path.
    //
    // Empty means the server had nothing stored - a new character - and the body the creator
    // just made is kept. The body gender is not carried separately; it is inside the blob as
    // isBodyGenderMale, which is where the save path reads it from too.
    // The account roster as the SERVER last described it - every character, with its slot.
    // Held whole rather than collapsed to one, because a selector cannot draw four rows from
    // a list the client already threw away.
    struct RosterEntry
    {
        std::string Id;
        std::string Name;
        int32_t Level{0};
        int32_t Slot{0};
        bool SpawnedBefore{false};
        bool Active{false};
        bool IsMale{false};

        // Held as the server's own string and never parsed. See the note on
        // CharacterSummary.lifepath - the client's job is to print it, not to know it.
        std::string Lifepath;

        // The five attributes, as the server sent them: the enum's own numeric type and a
        // value, uninterpreted. The selector draws a bar per entry and names it from the
        // type; nothing here decides what Reflexes means.
        struct Attribute
        {
            uint32_t Type{0};
            int32_t Value{0};
        };

        std::vector<Attribute> Attributes;

        // Skills, street cred and level, as the server sent them - same contract as the
        // attributes: numbers against the game's own enum, interpreted only by script.
        struct Proficiency
        {
            uint32_t Type{0};
            int32_t Level{0};
        };

        std::vector<Proficiency> Proficiencies;

        // Server-counted seconds in the world, and the district name the character's own
        // game reported at its last save. Zero and empty mean "not recorded".
        int64_t PlayTimeSeconds{0};
        std::string LastLocation;
    };

    std::vector<RosterEntry> m_roster;

    // The allowance, as the server decided it. Defaults to 1 so a client that has not heard
    // yet draws one slot rather than four it may not have.
    int32_t m_characterSlots{1};

    /**
     * The call the phone is showing. Written ONLY by HandleNotifyCall.
     *
     * A mirror of server state, never a copy the client maintains. Every field here is
     * replaced wholesale by the next notification, so there is no way for the two to drift
     * apart field by field - which is what happens when a client updates "the name" on one
     * message and "the state" on another.
     *
     * Cleared when a call reaches a terminal state, so a phone that was showing a finished
     * call does not keep offering ANSWER for it.
     */
    uint32_t m_callState{kNoCall};
    std::string m_callId;
    std::string m_callName;
    std::string m_callNumber;
    bool m_callIncoming{false};

    Vector<uint8_t> m_restoreAppearance;

    // Kept for DressLocalBodyFromStoredLook once ApplyStoredAppearance has spent the buffer
    // above: the stored look as the server sent it, and the live state as it was just before
    // the restore wrote into it - the template body that is still the one on screen. Set only
    // off 2.31, cleared wherever the restore starts over.
    Vector<uint8_t> m_restoredLook;
    Vector<uint8_t> m_templateLook;

    // How far the local appearance restore has got, so it happens exactly once.
    //
    // InitializeState and ReFinalizeState rebuild the LIVE player's body. Running them a
    // second time because a duplicate update arrived, or because the settle loop ticked
    // again, would tear down and rebuild a body that is already correct.
    //
    // Failed is distinct from NotStarted on purpose: it means the engine refused, and the
    // player is currently wearing the wrong face. That must not be mistaken for "no
    // appearance was ever sent", which is the ordinary state of a brand new character.
    enum class AppearanceRestore : uint32_t
    {
        NotStarted,
        Applying,
        Applied,
        Failed,
    };

    AppearanceRestore m_appearanceRestore{AppearanceRestore::NotStarted};

    // Off 2.31 only: whether the LIVE customization state (GetState) is provably this
    // character's body, and which body type that is. Set when a stored look is restored
    // (Applied) or a new character's creator body is captured; cleared wherever the restore
    // starts over. SaveCharacterAppearance reads the live state only while this holds - the
    // same state holds the template's default body otherwise (see GetCustomizationState).
    bool m_liveStateIsCharacter{false};
    bool m_liveStateIsMale{false};

    // True only for the save OnBeforeWorldDetach runs - on 2.5 the one moment a new character's
    // creator look is in the live state (the New Game world, before the multiplayer world loads).
    bool m_savingBeforeDetach{false};

    // So "waiting for a world" is said once instead of every tick. ApplyStoredAppearance is
    // called from the settle loop, and the wait is the normal case for the first second or
    // two of every connect.
    bool m_appearanceWaitLogged{false};

    // Which character the buffered appearance belongs to, as a revision token.
    //
    // The remote player id is reassigned on every spawn - one of Cam's sessions went from
    // 2000000dc to 3000000dc - so comparing against the current one is enough to tell a
    // late update for a character we have left from one for the character we are playing,
    // without adding anything to the wire.
    uint64_t m_appearanceRestoreFor{0};

    // Set when the server has sent possessions and script has not applied them yet.
    //
    // The spawn response arrives before the player's puppet is built, so calling straight
    // into script there finds no player and returns - silently, in the first version.
    // Update retries until there is somebody to give things to.
    bool m_restorePending{false};
    uint32_t m_restoreTicks{0};
    uint32_t m_restoreReadyAt{0};
    int64_t m_capturedMoney{0};
    bool m_hasCapturedPossessions{false};

    /**
     * Where this session is between "a socket opened" and "the body standing there is this
     * character".
     *
     * A CONNECTION IS NOT A CHARACTER, and treating those as one boolean is what destroyed
     * Cam's character on 27 August. He connected, was restored correctly, pressed join from
     * the main menu - which detaches the world and rebuilds it from his LOCAL SAVE - and
     * seventy seconds later the disconnect save captured the singleplayer template and sent
     * it as him: 13 stacks and 20000 eddies replaced by 409 stacks and 872.
     *
     * At that moment he had a live connection, a valid character record, AND a body in the
     * world that was neither. That is a third state, and the code had two.
     *
     *   Connected   socket up, nothing chosen. The selector lives here.
     *   Selected    a character is chosen; nothing has been applied to a body yet.
     *   Restoring   possessions and appearance are being applied.
     *   Live        the body in the world IS this character. The ONLY state where
     *               writing to the stored record is legal.
     *   Detached    the world was torn down. Whatever walks out of the reload is the
     *               local save's V until a restore says otherwise.
     *
     * Detached is the state that did not exist before and cost a character. It is not
     * "disconnected" - the connection is fine, the record is fine, and everything else looks
     * normal. That is exactly why it needs a name.
     *
     * The old m_characterLive was Live-or-not, which could not distinguish "before the first
     * restore" from "after a reload", and could not say WHY a save was refused.
     */
    enum class CharacterState : uint32_t
    {
        Connected,
        Selected,
        Restoring,
        Live,
        Detached,
    };

    CharacterState m_characterState{CharacterState::Connected};

    // Every transition goes through here, so the log tells the story of a session rather
    // than leaving it to be inferred from what happened next. Cam's lost character would
    // have been one line: "Live -> Detached (world detach)", seventy seconds before the save.
    void EnterCharacterState(CharacterState aNext, const char* acpWhy);

    // For the log line, because "refused in state 3" is not a diagnosis.
    static const char* CharacterStateName(CharacterState aState)
    {
        switch (aState)
        {
        case CharacterState::Connected: return "Connected";
        case CharacterState::Selected:  return "Selected";
        case CharacterState::Restoring: return "Restoring";
        case CharacterState::Live:      return "Live";
        case CharacterState::Detached:  return "Detached";
        }

        return "?";
    }

    // Whether it is safe to tell the server what this player is carrying or wearing.
    //
    // One rule in one place, because the three save paths (disconnect, the ninety-second
    // autosave, and the equipment watch) each had their own ad-hoc guard and none of them
    // covered a reload. A deliberate creation is the one case where saving a body the
    // server never gave us is exactly the point.
    bool MaySaveCharacter() const
    {
        // A FAILED appearance restore means the body standing here is the template's, not
        // this character's - and saving it uploads Phantom Veronica into somebody's record.
        //
        // This is a closed loop and it was running in production. From Cam's 28 August log:
        //
        //   23:00:18  sent 9141 bytes of appearance to the server   <- the template's
        //   23:00:21  Deserialize ccstate COMPLETE - body is female <- what came back
        //   23:01:19  sent 9141 bytes of appearance to the server   <- again
        //
        // Restore fails -> the player is left as the template -> the appearance save
        // uploads the template -> the stored record BECOMES the template -> the next
        // restore faithfully applies it. Every session launders her a little deeper in,
        // which is why 'Julian Voss' now has a female 9141-byte appearance stored against
        // him.
        //
        // m_characterLive does not catch this: that guards a world RELOAD, and this is an
        // ordinary connect where only the restore failed. Different failure, same damage.
        //
        // NotStarted is deliberately allowed through - it means the server sent nothing to
        // restore, which is the normal state of a brand new character whose appearance we
        // legitimately need to capture.
        if (m_appearanceRestore == AppearanceRestore::Failed)
            return false;

        // Live is the only state in which the body standing in the world is this character.
        // A deliberate creation is the one exception: pressing MULTIPLAYER - NEW CHARACTER is
        // precisely the case where saving a body the server never gave us is the point.
        return m_characterState == CharacterState::Live || m_newCharacterPending;
    }

    // Set only for a starter-kit grant - see HandleNotifyPossessions. Cleared once the
    // restore has acted on it, so a later restore does not re-dress the player.
    bool m_restoreShouldEquip{false};

    // gamedataLifePath as an integer. The sentinel means script never reported one, which
    // the server reads as unsupported and answers by granting no kit at all - deliberately,
    // because the wrong lifepath's gear is a silent bug and an empty inventory is a loud one.
    static constexpr uint32_t kLifepathUnknown = 0xFFFFFFFFu;
    uint32_t m_capturedLifepath{kLifepathUnknown};

    // The district the last capture saw, held until a save sends it. Cleared by
    // BeginInventoryCapture like every other capture buffer, so a failed read sends
    // nothing rather than yesterday's district.
    std::string m_capturedLocation;
    void HandleTeleport(const PacketEvent<server::NotifyTeleport>& aMessage);

    // The server's metronome: shared clock and sky. Applied on arrival, then re-asserted
    // on an interval, because the singleplayer brain drifts the clock and rolls its own
    // weather given the chance. See docs/WORLD-STATE.md.
    void HandleWorldState(const PacketEvent<server::NotifyWorldState>& aMessage);
    void ApplyWorldState();

    // An interaction the server decided happened (ask-don't-tell). Only the TARGET's
    // client acts on it - everyone else sees the outcome through ordinary sync.
    void HandleInteraction(const PacketEvent<server::NotifyInteraction>& aMessage);

    void UpdatePlayerLocation() const;

    // Reads the local player's PlayerStateMachine blackboard: what V is DOING
    // (sprinting, crouching, jumping, aiming), straight from the same state machine
    // the game's own animation runs on. Zeros on any failure - the movement stream
    // must never stall because a blackboard was not ready yet.
    void ReadPlayerState(const Red::Handle<Red::GameObject>& acPlayer,
                         uint32_t& aLocomotion, uint32_t& aUpperBody) const;

private:
    // PSM blackboard access, acquired once per player entity and invalidated when the
    // entity changes (new save, respawn). Mutable: UpdatePlayerLocation is const and
    // only reports - this cache is bookkeeping, not state of the world.
    bool AcquirePsmBlackboard(const Red::Handle<Red::GameObject>& acPlayer) const;
    mutable Red::Handle<Red::game::IBlackboard> m_psmBlackboard;
    mutable Red::EntityID m_psmOwner{};
    mutable Red::gamebbScriptID_Int32 m_psmLocomotionId{};
    mutable Red::gamebbScriptID_Int32 m_psmUpperBodyId{};
    mutable Red::CBaseFunction* m_pPsmGetInt{nullptr};
    bool m_ready{false};
    bool m_joinRequested{false};

    // The account's character, as reported at sign-in. See SetCharacterStatus.
    bool m_characterStatusKnown{false};
    bool m_hasCharacter{false};
    std::string m_characterName;
    int32_t m_characterLevel{0};
    bool m_characterSpawnedBefore{false};
    std::string m_characterError;

    // The last connection denial - see SetConnectionDenial.
    uint32_t m_denialCode{0};
    std::string m_denialMessage;
    std::string m_requiredManifest;

    // Owned here so its lifetime matches the system's - the destructor stops the capture
    // thread, so a world teardown cannot leave a microphone open.
    VoiceAudioManager m_voice;
    std::vector<VoiceDevice> m_voiceInputs;
    std::vector<VoiceDevice> m_voiceOutputs;

    // Voice chat proper. Owns its own capture and playback - see VoiceClient.h for which
    // thread does what.
    VoiceClient m_voiceClient;

    // Snapshot for VoiceActiveSpeakerCount/VoiceActiveSpeakerId - see the note on the
    // first. Plain std::vector, matching VoiceClient::GetActiveSpeakers()'s own return
    // type exactly - Vector<uint64_t> is a different type (Core's StlAllocator) and does
    // not implicitly convert from it.
    mutable std::vector<uint64_t> m_voiceActiveSpeakersSnapshot;

    // Numbers our outgoing frames so receivers can drop ones that arrive out of order.
    // Wraps deliberately - only differences between neighbours are ever compared.
    uint32_t m_voiceSequence{0};

    // Paces the voice diagnostic line so it appears every ten seconds rather than 60/s.
    uint32_t m_voiceStatsTicks{0};

    // Numbers our combat events so the server can reject replays and duplicates, and so a
    // result can be matched back to the event that caused it.
    uint64_t m_combatEventId{0};
    uint32_t m_combatSequence{0};

    // Separate sequences per stream, so a burst of fire and a burst of hits cannot
    // invalidate each other's replay rejection.
    uint32_t m_weaponSequence{0};
    uint32_t m_quickhackSequence{0};

    // Status effects the server says landed on US, waiting for script to apply them.
    // A queue rather than one value: two hacks can land inside a frame.
    Vector<uint64_t> m_incomingStatusEffects;

    // The health the server last told US to be on, and whether it has us down. -1 means
    // nothing new since script last looked.
    float m_incomingHealth{-1.f};
    bool m_downed{false};

    // Between telling the server we left and its answer to the next spawn, the id we hold
    // names an entity that no longer exists - so nothing may be streamed for it.
    bool m_leftWorld{false};

    // Uploads somebody else started, as (server id, state) pairs waiting for script.
    Vector<uint64_t> m_incomingUploads;
    Vector<uint32_t> m_incomingUploadStates;
    uint32_t m_incomingUploadState{0};

    // For measuring our own speed from how far we actually moved - see
    // UpdatePlayerLocation. Mutable because that function is const and only reports.
    mutable glm::vec3 m_lastPosition{};
    mutable std::chrono::steady_clock::time_point m_lastPositionAt{};
    // A spawn that arrived before the world was ready. These used to be silently
    // dropped with no retry - whoever was already online when you loaded in simply
    // never existed for you. Queued here and replayed the moment the world attaches.
    struct PendingSpawn
    {
        uint64_t ServerId;
        Red::Vector4 Position;
        Red::Quaternion Rotation;
        Red::DynArray<Red::TweakDBID> Equipment;
        Vector<uint8_t> Ccstate;
        bool IsMale;
        std::string Username;
        std::string Record; // server-declared NPCs name their exact record
    };
    std::vector<PendingSpawn> m_pendingSpawns;

    mutable bool m_hasLastPosition{false};

    // Last world state the server sent, advanced locally between re-broadcasts so a
    // re-assert never rewinds the sky. Empty until the first NotifyWorldState.
    struct WorldState
    {
        double GameTimeSeconds{0.0};
        float TimeScale{0.f};
        uint64_t WeatherId{0};
        float TransitionSeconds{0.f};
        std::chrono::steady_clock::time_point ReceivedAt{};
    };
    std::optional<WorldState> m_worldState;
    std::chrono::steady_clock::time_point m_lastWorldStateApply{};
    // Whether WE forced the sky. Forcing is sticky engine-side, so weather 0 from the
    // server must actively RELEASE it once - not just stop re-asserting.
    bool m_weatherForced{false};

    Red::CBaseFunction* m_pCreatePuppet;
    Red::CBaseFunction* m_pDeletePuppet;
    std::optional<uint64_t> m_remotePlayerId;
    uint64_t m_lastTick;
    flecs::system m_updatePlayerLocation;
    flecs::system m_updateSpawningEntities;
    flecs::system m_updateAppearance;
    flecs::system m_updatePossessions;
    Red::Handle<InterpolationSystem> m_interpolationSystem;
    Red::Handle<AppearanceSystem> m_appearanceSystem;
    Red::Handle<ChatSystem> m_chatSystem;
    Red::Handle<VehicleSystem> m_vehicleSystem;
};

RTTI_DEFINE_CLASS(NetworkWorldSystem, { 
    RTTI_ALIAS("CyberpunkMP.World.NetworkWorldSystem");
    RTTI_METHOD(Connect);
    RTTI_METHOD(ConnectFromMenu);
    RTTI_METHOD(Disconnect);
    RTTI_METHOD(RequestJoin);
    RTTI_METHOD(MarkNewCharacter);
    RTTI_METHOD(ClearNewCharacter);
    RTTI_METHOD(BeginInventoryCapture);
    RTTI_METHOD(AddInventoryItem);
    RTTI_METHOD(EndInventoryCapture);
    RTTI_METHOD(SetLifepath);
    RTTI_METHOD(TdbidFromNumber);
    RTTI_METHOD(AddProficiency);
    RTTI_METHOD(AddAttribute);
    RTTI_METHOD(AddPerk);
    RTTI_METHOD(GetFactCount);
    RTTI_METHOD(GetFactName);
    RTTI_METHOD(GetFactValue);
    RTTI_METHOD(AddVehicle);
    RTTI_METHOD(GetTargetMoney);
    RTTI_METHOD(GetRestoreVehicleCount);
    RTTI_METHOD(GetRestoreVehicle);
    RTTI_METHOD(GetRestorePerkCount);
    RTTI_METHOD(GetRestorePerkType);
    RTTI_METHOD(GetRestorePerkLevel);
    RTTI_METHOD(GetRestoreWornCount);
    RTTI_METHOD(GetRestoreWornId);
    RTTI_METHOD(MarkWornRestored);
    RTTI_METHOD(GetRestoreAttributeCount);
    RTTI_METHOD(GetRestoreAttributeType);
    RTTI_METHOD(GetRestoreAttributeValue);
    RTTI_METHOD(LogWidgetAncestry);
    RTTI_METHOD(IsModLocalPuppetEnabled);
    RTTI_METHOD(IsModLocalPuppetFemale);
    RTTI_METHOD(GetLocalPuppetRecord);
    RTTI_METHOD(ScriptLog);
    RTTI_METHOD(GetRosterAttributeCount);
    RTTI_METHOD(GetRosterAttributeType);
    RTTI_METHOD(GetRosterAttributeValue);
    RTTI_METHOD(GetRosterProficiencyCount);
    RTTI_METHOD(GetRosterProficiencyType);
    RTTI_METHOD(GetRosterProficiencyLevel);
    RTTI_METHOD(GetRosterPlayTimeSeconds);
    RTTI_METHOD(GetRosterLastLocation);
    RTTI_METHOD(ReportLocation);
    RTTI_METHOD(GetRestoreCount);
    RTTI_METHOD(GetRestoreId);
    RTTI_METHOD(GetRestoreQuantity);
    RTTI_METHOD(GetRestoreMoney);
    RTTI_METHOD(ShouldEquipRestored);
    RTTI_METHOD(ClearEquipRestored);
    RTTI_METHOD(ConsumeJoinRequest);
    RTTI_METHOD(IsCharacterStatusKnown);
    RTTI_METHOD(HasCharacter);
    RTTI_METHOD(GetCharacterName);
    RTTI_METHOD(GetCharacterLevel);
    RTTI_METHOD(HasCharacterSpawnedBefore);
    RTTI_METHOD(GetRosterCount);
    RTTI_METHOD(GetRosterId);
    RTTI_METHOD(GetRosterName);
    RTTI_METHOD(GetRosterLifepath);
    RTTI_METHOD(GetRosterLevel);
    RTTI_METHOD(GetRosterSlot);
    RTTI_METHOD(IsRosterActive);
    RTTI_METHOD(HasRosterSpawnedBefore);
    RTTI_METHOD(IsRosterMale);
    RTTI_METHOD(GetCharacterSlots);
    RTTI_METHOD(SelectCharacterSlot);
    RTTI_METHOD(DeleteCharacterSlot);
    RTTI_METHOD(EnterWorld);
    RTTI_METHOD(DeleteCharacter);
    RTTI_METHOD(LeaveWorld);
    RTTI_METHOD(IsModEnabled);
    RTTI_METHOD(GetCallState);
    RTTI_METHOD(HasCall);
    RTTI_METHOD(GetCallName);
    RTTI_METHOD(GetCallNumber);
    RTTI_METHOD(IsCallIncoming);
    RTTI_METHOD(RequestCall);
    RTTI_METHOD(AnswerCall);
    RTTI_METHOD(DeclineCall);
    RTTI_METHOD(HangUpCall);
    RTTI_METHOD(GetTradeState);
    RTTI_METHOD(IsTradeLive);
    RTTI_METHOD(GetTradeId);
    RTTI_METHOD(GetTradePartner);
    RTTI_METHOD(IsTradeIncoming);
    RTTI_METHOD(GetTradeVersion);
    RTTI_METHOD(GetTradeMoney);
    RTTI_METHOD(IsTradeConfirmed);
    RTTI_METHOD(GetTradeItemCount);
    RTTI_METHOD(GetTradeItemId);
    RTTI_METHOD(GetTradeItemQuantity);
    RTTI_METHOD(GetTradeAvailableMoney);
    RTTI_METHOD(GetTradeHoldingCount);
    RTTI_METHOD(GetTradeHoldingId);
    RTTI_METHOD(GetTradeHoldingQuantity);
    RTTI_METHOD(GetTradeReason);
    RTTI_METHOD(TakeTradeCompletion);
    RTTI_METHOD(VoiceRefreshDevices);
    RTTI_METHOD(VoiceInputCount);
    RTTI_METHOD(VoiceOutputCount);
    RTTI_METHOD(VoiceInputName);
    RTTI_METHOD(VoiceInputId);
    RTTI_METHOD(VoiceInputIsDefault);
    RTTI_METHOD(VoiceInputIsLoopback);
    RTTI_METHOD(VoiceOutputName);
    RTTI_METHOD(VoiceOutputId);
    RTTI_METHOD(VoiceStartCapture);
    RTTI_METHOD(VoiceStopCapture);
    RTTI_METHOD(VoiceIsCapturing);
    RTTI_METHOD(VoiceInputLevel);
    RTTI_METHOD(VoiceLastError);
    RTTI_METHOD(VoiceStart);
    RTTI_METHOD(VoiceStop);
    RTTI_METHOD(VoiceIsRunning);
    RTTI_METHOD(VoiceSetTransmitting);
    RTTI_METHOD(VoiceIsTransmitting);
    RTTI_METHOD(VoiceSetRange);
    RTTI_METHOD(VoiceGetRange);
    RTTI_METHOD(VoiceSetMicVolume);
    RTTI_METHOD(VoiceSetPlaybackVolume);
    RTTI_METHOD(VoiceActiveSpeakerCount);
    RTTI_METHOD(HackablePuppetsEnabled);
    RTTI_METHOD(GetServerIdByEntity);
    RTTI_METHOD(SendCombatEvent);
    RTTI_METHOD(SendStatusEffect);
    RTTI_METHOD(ConsumeIncomingStatusEffect);
    RTTI_METHOD(ConsumeIncomingHealth);
    RTTI_METHOD(IsDowned);
    RTTI_METHOD(SendQuickhackUpload);
    RTTI_METHOD(ConsumeIncomingUploadTarget);
    RTTI_METHOD(GetIncomingUploadState);
    RTTI_METHOD(SendWeaponEvent);
    RTTI_METHOD(SendQuickhackRequest);
    RTTI_METHOD(GetCharacterError);
    RTTI_METHOD(GetDenialMessage);
    RTTI_METHOD(GetDenialCode);
    RTTI_METHOD(GetRequiredManifest);
    RTTI_METHOD(IsResuming);
    RTTI_METHOD(RequestRespawn);
    RTTI_METHOD(SaveCharacterAppearance);
    RTTI_METHOD(IsConnected);
    RTTI_METHOD(GetEntityIdByServerId);
    RTTI_METHOD(VoiceActiveSpeakerId);
    RTTI_METHOD(GetAppearanceSystem);
    RTTI_METHOD(GetInterpolationSystem);
    RTTI_METHOD(GetChatSystem);
    RTTI_METHOD(GetVehicleSystem);
});
