module CyberpunkMP.Ink

// import Codeware.UI.*
import CyberpunkMP.*
import CyberpunkMP.World.*
import CyberpunkMP.Plugins.*

/**
 * Drives the "who else is talking" readout, a few times a second, for as long as the
 * process lives.
 *
 * Not a method the controller reschedules on itself: DelayCallback needs a concrete class
 * to instantiate, and the controller is torn down and rebuilt across a disconnect/reconnect
 * while this poll (armed once, see OnConnectedToServer) is meant to keep running - it reads
 * IsConnected() itself and simply has nothing to show while that is false, the same
 * survives-a-reconnect shape as MpStatusEffectPoll in Combat.reds.
 */
// Reads the ink probe out three seconds after both asks - see MpInkProbeOnce. A concrete
// class because DelayCallback requires one, same as the speaking poll below.
public class MpInkProbeVerdict extends DelayCallback {
    public let controller: wref<MultiplayerGameController>;

    public func Call() -> Void {
        if IsDefined(this.controller) {
            this.controller.MpInkProbeReport();
        }
    }
}

public class MpVoiceSpeakingPoll extends DelayCallback {
    public let controller: wref<MultiplayerGameController>;

    public func Call() -> Void {
        if IsDefined(this.controller) {
            this.controller.MpVoiceUpdateOthersTalking();
        }

        // A fresh instance, not this one rescheduled - see MpSelectorPoll/MpStatusEffectPoll
        // for the same shape. Every other poll in this codebase reschedules by making a new
        // DelayCallback rather than resubmitting itself.
        let again = new MpVoiceSpeakingPoll();
        again.controller = this.controller;
        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(again, 0.3, false);
    }
}

// based on NewHudPhoneGameController and PauseMenuBackgroundGameController
public class MultiplayerGameController extends inkGameController {
    // Voice, kept here rather than on NetworkWorldSystem: that is a NATIVE class whose
    // layout is fixed in C++, and adding a field to one fails with a constant-pool error
    // that names nothing useful. This controller is also where the input already arrives,
    // and it is torn down with the world - which is the right lifetime, since a voice
    // state that outlived the session would come back latched on.
    private let m_voiceTransmitting: Bool = false;
    private let m_voiceMode: MpVoiceMode = MpVoiceMode.PushToTalk;

    // Local, always, at the start of a session - never restored from last time.
    //
    // Deliberate: somebody who ended yesterday on YELL and forgets would spend their first
    // conversation broadcasting to everyone within forty metres, and the person doing it
    // is the last to notice. The cost of re-pressing a key is far smaller than the cost of
    // not knowing you are shouting.
    private let m_voiceRange: MpVoiceRange = MpVoiceRange.Local;

    // The "you are talking" indicator. Built on first transmission, not at startup.
    private let m_voiceIndicator: wref<inkText>;

    // The ink-probe experiment (Atlas: can-a-cli-authored-inkwidget-be-spawned...).
    // One-shot per session; comes out the moment the question is answered.
    private let m_inkProbeArmed: Bool;
    private let m_inkProbeControl: Bool;
    private let m_inkProbeAuthored: Bool;

    // Who ELSE is talking right now - built on first sighting of a remote speaker, not at
    // startup. Separate widget from m_voiceIndicator: your own state and everyone else's
    // can be true at once, and collapsing them into one line would make one of the two
    // disappear whenever both are.
    private let m_othersTalkingIndicator: wref<inkText>;

    // MpVoiceSpeakingPoll reschedules itself forever once armed (see MpStatusEffectPoll for
    // why - it has to survive a reconnect). This guards against arming a second one: unlike
    // that poll, this one is armed from OnConnectedToServer, which runs on every connection
    // state change, not once at startup.
    private let m_voicePollArmed: Bool = false;

    public let m_audioSystem: wref<AudioSystem>;
    public let m_uiSystem: wref<UISystem>;
    public let m_repeatingScrollActionEnabled: Bool = false;
    public let m_serverListLogicController: wref<ServerListController>;
    public let m_jobListLogicController: wref<JobListController>;
    public let m_deliveryListLogicController: wref<DeliveryListController>;
    public let m_emoteSelector: wref<EmoteSelector>;
    private let m_serverListWidget: wref<inkWidget>;
    private let m_jobListWidget: wref<inkWidget>;
    private let m_deliveryListWidget: wref<inkWidget>;
    private let m_emoteSelectorWidget: wref<inkWidget>;
    // Registry of client HUD overlays (see PluginOverlay.reds). OnAction dispatches input to
    // these instead of naming each feature, so an overlay is a self-contained class rather
    // than another hardcoded branch here.
    private let m_overlays: array<ref<MpPluginOverlay>>;
    private let m_messageController: wref<ListController>;
    private let m_scrollArea: wref<inkScrollArea>;
    private let m_scrollController: wref<inkScrollController>;
    protected let m_player: wref<PlayerPuppet>;
    private let m_connectedToServer: Bool = false;
    private let m_serverListOpen: Bool = false;
    private let m_emoteSelectorOpen: Bool = false;
    private let m_jobListOpen: Bool = false;
    private let m_deliveryListOpen: Bool = false;
    private let m_chatInputOpen: Bool = false;
    private let m_input: wref<inkTextInput>;
    private let m_comDeviceBB: wref<IBlackboard>;
    private let m_comDeviceBBDef: ref<UI_ComDeviceDef>;
    private let m_mountedCallback: ref<CallbackHandle>;
    private let m_username: String;
    private let m_lastMessageData: ref<ChatMessageData>;
    public let m_backgroundAnimProxy: ref<inkAnimProxy>;
    private let psmBB: wref<IBlackboard>;
    private let bbListener: ref<CallbackHandle>;
    public let m_bbUiComDeviceDef: ref<UI_ComDeviceDef>;
    public let m_bbUiComDevice: wref<IBlackboard>;
    public let m_activePhoneElementsListener: ref<CallbackHandle>;
    public let m_phoneIconAnimProxy: ref<inkAnimProxy>;
    public let m_startupAnimProxy: ref<inkAnimProxy>;
    public let m_isInVehicle: Int32 = 2;
    public let m_phoneIconWidget: wref<inkWidget>;
    public let m_server: String;
    private let m_connectedToServerCallback: ref<CallbackHandle>;
    private let m_activeJob: Bool = false;
    private let m_activeDelivery: Bool = false;
    // public let m_textInput: ref<TextInput>;

    protected cb func OnInitialize() -> Bool {
        GameInstance.GetNetworkWorldSystem().GetAppearanceSystem().m_controller = this;

        FTLog(s"[MultiplayerGameController] OnInitialize");

        // Build the overlay registry once. Adding a HUD overlay is a new MpPluginOverlay
        // subclass plus a line in MpBuildOverlayRegistry - not another branch in OnAction.
        this.m_overlays = MpBuildOverlayRegistry();

        this.m_comDeviceBBDef = GetAllBlackboardDefs().UI_ComDevice;
        this.m_comDeviceBB = this.GetBlackboardSystem().Get(this.m_comDeviceBBDef);
        if IsDefined(this.m_comDeviceBB) {
            this.m_activePhoneElementsListener = this.m_comDeviceBB.RegisterListenerUint(this.m_comDeviceBBDef.ActivatePhoneElements, this, n"OnActivatePhoneElements", true);
        }

        let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
        let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
        let connectedToServerDef = GetAllBlackboardDefs().UIGameData.UIMultiplayerConnectedToServer;
        this.m_connectedToServerCallback = uiBlackboard.RegisterListenerBool(connectedToServerDef, this, n"OnConnectedToServer");

        // this.m_mountedCallback = this.GetBlackboardSystem().Get(GetAllBlackboardDefs().UI_ActiveVehicleData).RegisterListenerBool(GetAllBlackboardDefs().UI_ActiveVehicleData.IsPlayerMounted, this, n"OnVehicleMount", true);

        this.m_player = this.GetPlayerControlledObject() as PlayerPuppet;
        this.m_audioSystem = GameInstance.GetAudioSystem(this.m_player.GetGame());
        this.m_uiSystem = GameInstance.GetUISystem(this.m_player.GetGame());

        // this.psmBB = GameInstance.GetBlackboardSystem(this.m_player.GetGame()).Get(GetAllBlackboardDefs().PlayerStateMachine);
        // this.bbListener = this.psmBB.RegisterListenerInt(GetAllBlackboardDefs().PlayerStateMachine.Vehicle, this, n"OnPlayerEnteredVehicle", true);

        this.m_player.RegisterInputListener(this, n"UIConnectToServer");

        // Registered here rather than on connect, so holding the voice key reacts even
        // before joining - that is how somebody confirms their binding works before it
        // matters. Registered exactly once, in OnInitialize: RegisterInputListener does
        // NOT deduplicate, and the note further down this file records what a duplicate
        // registration already cost once.
        this.m_player.RegisterInputListener(this, n"VoicePushToTalk");
        this.m_player.RegisterInputListener(this, n"VoiceCycleRange");

        // this.m_player.RegisterInputListener(this, n"UIDisconnectFromServer");
        this.UpdateInputHints();

        // Whoever signed in to the launcher, not the mod author's handle.
        this.m_username = GameInstance.GetNetworkWorldSystem().GetChatSystem().GetUsername();
        // this.SpawnFromExternal(this.GetWidget(n"hud/wrapper"), r"mods\\cyberpunkmp\\multiplayer_ui.inkwidget", n"phone_device");
        this.AsyncSpawnFromLocal(this.GetWidget(n"hud"), n"phone_device", this, n"OnHotKeySpawn");


        let callbackSystem = GameInstance.GetCallbackSystem();
        callbackSystem.RegisterCallback(n"Entity/Attached", this, n"OnEntityAttached")
            .AddTarget(DynamicEntityTarget.Tag(n"CyberpunkMP.Puppet.Animation"));

        // The far side of the main-menu MULTIPLAYER entry.
        //
        // This controller only ever exists in a real gameplay world - it needs a HUD and a
        // player puppet to initialise at all, both of which the main menu lacks. So
        // reaching this line is itself the proof that there is somewhere for other players
        // to be spawned, which is exactly what was missing when this connected on world
        // attach and crashed against the menu.
        //
        // Consuming the request clears it, so this fires once for the load the player
        // actually asked to join on, and not for any load after it.
        let network = GameInstance.GetNetworkWorldSystem();
        if IsDefined(network) && network.ConsumeJoinRequest() {
            // Already signed in means the selector did it, back on the main menu, and the
            // spawn has been held ever since. Connecting again here would abort that
            // connection and start a second one - so this sends the held spawn instead,
            // which is the moment the player actually enters the world.
            //
            // Not connected is the original route: the menu armed the join and this is the
            // first point where there is somewhere for other players to be spawned.
            if network.IsConnected() {
                FTLog(s"[MultiplayerGameController] Already signed in - entering the world");
                network.EnterWorld();

                // AND FLIP THIS CONTROLLER INTO ITS CONNECTED STATE, because otherwise
                // nothing does. The native OnConnected() that sets
                // UIMultiplayerConnectedToServer fired back on the main menu, when the
                // selector dialled in - before this controller existed to hear it. The
                // listener registered in OnInitialize only fires on a CHANGE, and the value
                // is already true, so m_connectedToServer stays false: the HUD keeps offering
                // "hold / to connect", the chat box never spawns, and the player has to hold
                // the connect key to force a full reconnect just to sync the UI to a session
                // they are already in. That is zeldfep's test.21 report - PLAY took him to the
                // server but did not auto-connect.
                //
                // Driving the transition here is what makes PLAY one click: EnterWorld() above
                // sent the held spawn, and this wires up the UI. It reaches the SAME end state
                // as the hold-to-connect path (Connect() -> OnConnected() -> this callback)
                // WITHOUT the socket abort/redial that path incurs - Connect() closes the live
                // connection before dialling again, which is exactly why the branch above sends
                // the held spawn instead of reconnecting. Calling the transition directly keeps
                // that decision intact while still ending up connected in one press.
                this.OnConnectedToServer(true);
            } else {
                FTLog(s"[MultiplayerGameController] Joining - requested from the main menu");
                network.Connect();
            }
        }
    }

    protected cb func OnUninitialize() -> Bool {
        if IsDefined(this.m_comDeviceBB) {
            this.m_comDeviceBB.UnregisterListenerUint(this.m_comDeviceBBDef.ActivatePhoneElements, this.m_activePhoneElementsListener);
        };
        this.m_comDeviceBB = null;

        let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
        let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
        uiBlackboard.UnregisterListenerBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerConnectedToServer, this.m_connectedToServerCallback);

        // this.GetBlackboardSystem().Get(GetAllBlackboardDefs().UI_ActiveVehicleData).UnregisterListenerBool(GetAllBlackboardDefs().UI_ActiveVehicleData.IsPlayerMounted, this.m_mountedCallback);

        // if IsDefined(this.bbListener) {
        //     this.psmBB.UnregisterListenerInt(GetAllBlackboardDefs().PlayerStateMachine.Vehicle, this.bbListener);
        // };
        // this.m_player.UnregisterInputListener(this);
    }

// Hotkey

    /**
     * Puts the HUD where it belongs, once the chat widget actually exists.
     *
     * The invisible-chat-box bug. The native ancestry walk showed every ancestor visible
     * with opacity 1, and the 'hud' canvas sitting at pos=(0,0) - its authored position -
     * until an OnVehicleEnter moved it to (47,1688). So the whole custom HUD was drawing in
     * the top-left corner until the player got into a car.
     *
     * The first fix played from_vehicle when the connection came up. Cam tested it: "chat
     * menu still is invisible after launching into a new character". It fired, and it did
     * nothing, because AsyncSpawnFromLocal is ASYNC - at that moment the chat widget did not
     * exist yet and 'hud' had not been laid out, so the animation had nothing to move.
     *
     * This is the callback for that spawn, so it runs when there IS something to position.
     * The animation is used rather than a hardcoded (47,1688) because the offset belongs to
     * the asset - hardcoding it would drift the next time the layout is edited.
     *
     * This is not cosmetic. The server asks for a character name at spawn and a name is
     * chosen ONCE, so people were typing blind into a box they could not see - which is how
     * "JulianJulian Vale" happened.
     */
    protected cb func OnChatSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        let hudTargets = new inkWidgetsSet();
        hudTargets.Select(this.GetWidget(n"hud"));
        this.PlayLibraryAnimationOnTargets(n"from_vehicle", hudTargets);

        let network = GameInstance.GetNetworkWorldSystem();
        if IsDefined(network) {
            let hud = this.GetWidget(n"hud");
            if IsDefined(hud) {
                let pos = hud.GetTranslation();
                network.ScriptLog(s"[Hud] chat spawned - played from_vehicle, hud now at (\(pos.X), \(pos.Y))");
            } else {
                network.ScriptLog("[Hud] chat spawned but there is no 'hud' widget to position");
            }
        }
    }

    protected cb func OnHotKeySpawn(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        this.m_phoneIconWidget = widget;
        this.m_phoneIconWidget.SetVisible(false);
        let element = this.m_comDeviceBB.GetUint(this.m_comDeviceBBDef.ActivatePhoneElements);
        this.m_isInVehicle = 0;
        if Cast<Bool>(element & Cast<Uint32>(EnumInt(gameuiActivePhoneElement.InVehicle))) {
            this.m_isInVehicle = 1;
        }
        let options: inkAnimOptions;
        options.customTimeDilation = 10.00;
        options.applyCustomTimeDilation = true;
        if this.m_isInVehicle == 1 {
            this.m_startupAnimProxy = this.PlayLibraryAnimation(n"2Vehicle", options);
        } else {
            this.m_startupAnimProxy = this.PlayLibraryAnimation(n"2Phone", options);
        }
        this.m_startupAnimProxy.RegisterToCallback(inkanimEventType.OnFinish, this, n"OnPositionAnimationFinish");
    }

    protected cb func OnPositionAnimationFinish(anim: ref<inkAnimProxy>) -> Bool {
        this.m_startupAnimProxy.UnregisterFromAllCallbacks(inkanimEventType.OnFinish);
        this.m_phoneIconWidget.SetVisible(true);
        // The ink probe is DISABLED, and its being disabled IS the verdict: on 2026-09-13 it
        // HARD-CRASHED the client a few seconds after spawn, every session. AsyncSpawnFromExternal
        // of the CLI-authored character_select.inkwidget takes the game down - so a CLI-authored
        // inkwidget is NOT safely spawnable this way; the selector stays runtime-built. Do not
        // re-arm this in a build anyone plays. See atlas:can-a-cli-authored-inkwidget-be-spawned.
        // this.MpInkProbeOnce();
        //
        // RECONCILE 2026-09-22: the two branches disagreed here and the merge keeps the safe
        // half of each. lifepath disabled the probe (above) - kept, because an active probe
        // crashes the client. main replaced the hand-drawn talk button with a real input hint
        // (30fe295) and REMOVED MpBuildTalkButton, so lifepath's MpBuildTalkButton() call is
        // NOT re-added - it would not compile, and TALK is the input hint now.
    }

    /**
     * THE DISCRIMINATING TEST the menu-controller probes could not give us.
     *
     * Three builds asked SingleplayerMenuGameController to AsyncSpawnFromExternal and no
     * callback EVER fired - for the CLI-authored library OR for multiplayer_ui, which this
     * controller spawns successfully every session (chat, emotes, jobs, deliveries). So
     * the same two asks run HERE, where async spawning provably works:
     *
     *   control spawns, authored does not  -> the CLI round-trip makes bad libraries
     *   both spawn                         -> the library is fine; the MENU controller is
     *                                         the blocker, and the selector stays runtime-built
     *   both silent                        -> AsyncSpawnFromExternal (vs FromLocal) is the
     *                                         suspect on every controller
     *
     * Spawned widgets are hidden immediately - this is a measurement, not UI. Requires
     * zz_NightCityOnline_Selector.archive in the payload (the authored library lives there;
     * its backdrop texture is what proved the archive itself loads).
     */
    private func MpInkProbeOnce() -> Void {
        if this.m_inkProbeArmed {
            return;
        }
        this.m_inkProbeArmed = true;

        this.MpInkProbeLog("asking for BOTH libraries from MultiplayerGameController - verdict in 3s");

        this.AsyncSpawnFromExternal(this.GetRootCompoundWidget(),
                                    r"mods\\cyberpunkmp\\multiplayer_ui.inkwidget",
                                    n"server_list", this, n"OnMpInkProbeControl");

        this.AsyncSpawnFromExternal(this.GetRootCompoundWidget(),
                                    r"nightcityonline\\character_select.inkwidget",
                                    n"character_select", this, n"OnMpInkProbeAuthored");

        // Silence has to report itself - a wait needs a deadline and a failure branch,
        // or it cannot be told from still-working. Same lesson as the menu-side probe.
        let verdict = new MpInkProbeVerdict();
        verdict.controller = this;
        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(verdict, 3.0, false);
    }

    private func MpInkProbeLog(text: String) -> Void {
        FTLog(s"[InkProbe] \(text)");
        let network = GameInstance.GetNetworkWorldSystem();
        if IsDefined(network) {
            network.ScriptLog(s"[InkProbe] \(text)");
        }
    }

    protected cb func OnMpInkProbeControl(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        this.m_inkProbeControl = true;
        this.MpInkProbeLog(s"CONTROL callback fired - widget defined: \(IsDefined(widget))");
        if IsDefined(widget) {
            widget.SetVisible(false);
        }
    }

    protected cb func OnMpInkProbeAuthored(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        this.m_inkProbeAuthored = true;
        this.MpInkProbeLog(s"AUTHORED callback fired - widget defined: \(IsDefined(widget))");
        if IsDefined(widget) {
            widget.SetVisible(false);
        }
    }

    // Called by the verdict DelayCallback, so it cannot be private.
    public func MpInkProbeReport() -> Void {
        if this.m_inkProbeControl && this.m_inkProbeAuthored {
            this.MpInkProbeLog("VERDICT: BOTH spawned - the CLI-authored library is VALID; the menu controller is the blocker");
        } else {
            if this.m_inkProbeControl && !this.m_inkProbeAuthored {
                this.MpInkProbeLog("VERDICT: control spawned, authored SILENT - the CLI round-trip produces bad libraries");
            } else {
                if !this.m_inkProbeControl && !this.m_inkProbeAuthored {
                    this.MpInkProbeLog("VERDICT: BOTH silent - AsyncSpawnFromExternal itself is the suspect, on every controller");
                } else {
                    this.MpInkProbeLog("VERDICT: authored spawned but control did NOT - unexpected; re-read the control path");
                }
            }
        }
    }

    private cb func OnActivatePhoneElements(element: Uint32) -> Bool {
        FTLog(s"[MultiplayerGameController] OnActivatePhoneElements: \(element)");
        let isInVehicle = 0;
        if Cast<Bool>(element & Cast<Uint32>(EnumInt(gameuiActivePhoneElement.InVehicle))) {
            isInVehicle = 1;
        }
        if NotEquals(this.m_isInVehicle, isInVehicle) {
            this.m_isInVehicle = isInVehicle;
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            if this.m_isInVehicle == 1 {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Vehicle");
            } else {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Phone");
            }
        }
    }

/*
    protected cb func OnVehicleMount(value: Bool) -> Bool {
        FTLog(s"[MultiplayerGameController] OnPlayerEnteredVehicle");
        if value  {
            let targets = new inkWidgetsSet();
            targets.Select(this.GetWidget(n"hud"));
            this.PlayLibraryAnimationOnTargets(n"to_vehicle", targets);

            let message = new ChatMessageUIEvent();
            message.m_author = "jackhumbert";
            message.m_message = "Mounting to vehicle";
            this.QueueEvent(message);

        } else {
            let targets = new inkWidgetsSet();
            targets.Select(this.GetWidget(n"hud"));
            this.PlayLibraryAnimationOnTargets(n"from_vehicle", targets);

            let message = new ChatMessageUIEvent();
            message.m_author = "jackhumbert";
            message.m_message = "Unmounting from vehicle";
            this.QueueEvent(message);
        }
    }

    protected cb func OnPlayerEnteredVehicle(value: Int32) -> Bool {
        FTLog(s"[MultiplayerGameController] OnPlayerEnteredVehicle");
        if value != 0 {
            let targets = new inkWidgetsSet();
            targets.Select(this.GetWidget(n"hud"));
            this.PlayLibraryAnimationOnTargets(n"to_vehicle", targets);

            let message = new ChatMessageUIEvent();
            message.m_author = "jackhumbert";
            message.m_message = "Mounting to vehicle";
            this.QueueEvent(message);

        } else {
            let targets = new inkWidgetsSet();
            targets.Select(this.GetWidget(n"hud"));
            this.PlayLibraryAnimationOnTargets(n"from_vehicle", targets);

            let message = new ChatMessageUIEvent();
            message.m_author = "jackhumbert";
            message.m_message = "Unmounting from vehicle";
            this.QueueEvent(message);
        }
    }
    */

    private func UpdateInputHints() -> Void {
        let evt = new UpdateInputHintMultipleEvent();
        evt.targetHintContainer = n"GameplayInputHelper";
        // if this.m_activeDelivery {
        //     this.m_player.RegisterInputListener(this, n"UIShop");
        //     this.m_player.UnregisterInputListener(this, n"UIJob");
        // } else {
        //     this.m_player.UnregisterInputListener(this, n"UIShop");
        //     this.m_player.RegisterInputListener(this, n"UIJob");
        // }
        evt.AddInputHint(CreateInputHint(n"Connect to server", n"UIConnectToServer", true), !this.m_connectedToServer && !this.m_serverListOpen);
        evt.AddInputHint(CreateInputHint(n"Disconnect from server", n"UIDisconnectFromServer", true), this.m_connectedToServer && !this.m_serverListOpen);
        evt.AddInputHint(CreateInputHint(n"Emote", n"UIEmote", true), this.m_connectedToServer && !this.m_emoteSelectorOpen);
        evt.AddInputHint(CreateInputHint(n"Cancel Job", n"UIShop", true), this.m_connectedToServer && !this.m_deliveryListOpen && this.m_activeDelivery);
        evt.AddInputHint(CreateInputHint(n"Start Job", n"UIJob", false), this.m_connectedToServer && !this.m_deliveryListOpen && !this.m_activeDelivery);

        // TALK, as a real input hint rather than the hand-drawn megaphone button it replaces.
        //
        // That button was a runtime-built box with a horn made of rotated rectangles. It sat
        // beside these hints without matching them, and the horn read as a diamond blob - and
        // being positioned in raw pixels it landed differently on zeldfep's 2K screen.
        //
        // A hint costs none of that: the game draws it in its own style, at its own place,
        // with the CURRENT binding rather than a hardcoded "Y" - which matters because the
        // key is rebindable in the launcher, and the old button always said Y whatever the
        // player had chosen. Live mic state is not lost either; the [ TALKING ] indicator
        // already covers that, and it is the thing that must be unmissable.
        //
        // Hold, because push-to-talk is the default mode. A player on toggle sees a hold
        // glyph on a key that toggles - cosmetic, and the mode lives launcher-side where
        // script cannot read it; worth revisiting if the mode ever crosses to the client.
        evt.AddInputHint(CreateInputHint(n"Talk", n"VoicePushToTalk", true), this.m_connectedToServer);

        this.m_uiSystem.QueueEvent(evt);
    }

    private final func PlayBackgroundAnim(opt deactivation: Bool) -> Void {
        if IsDefined(this.m_backgroundAnimProxy) {
            this.m_backgroundAnimProxy.Stop();
            this.m_backgroundAnimProxy = null;
        };
        if deactivation {
            this.m_backgroundAnimProxy = this.PlayLibraryAnimation(n"bg_hide");
        } else {
            this.m_backgroundAnimProxy = this.PlayLibraryAnimation(n"bg_show");
        };
    }

    protected func OnConnectedToServer(connected: Bool) -> Void {
        FTLog(s"[MultiplayerGameController] OnConnectedToServer");
        this.m_connectedToServer = connected;
        // RegisterInputListener does NOT deduplicate, and this runs on every connection
        // state change. Registering without unregistering first leaks a listener each time,
        // and the leak is self-feeding: every extra listener fires another Connect() on the
        // next keypress, each Connect() aborts the previous one, and every abort comes back
        // through here to register yet another. It doubles - 1, 2, 4, 8 - until hundreds of
        // connection attempts land in the same millisecond and none of them can survive
        // long enough to finish. Always unregister before registering.
        if (connected) {
            this.ShowServerList(false);
            // The callback form, deliberately. The HUD can only be positioned once the chat
            // widget actually exists - see OnChatSpawned.
            this.AsyncSpawnFromLocal(this.GetWidget(n"hud"), n"chat", this, n"OnChatSpawned");

            // Put the HUD where it belongs, NOW, instead of waiting for a car.
            //
            // This is the invisible-chat-box bug, and it was never a visibility problem.
            // The native ancestry walk added for it reported every ancestor as
            // visible=true opacity=1 with a layer, all the way up to Base Window - and
            // showed the 'hud' canvas sitting at pos=(0,0), then at pos=(47,1688) thirteen
            // seconds later, right after an OnVehicleEnter:
            //
            //   04:53:03  [1] 'hud' size=0x0 pos=(0,0)       <- chat not visible
            //   04:53:07      [VehicleSystem] OnVehicleEnter
            //   04:53:16  [1] 'hud' size=0x0 pos=(47,1688)   <- chat in place
            //
            // (0,0) is exactly how the asset authors it. The ONLY things that ever move it
            // are the to_vehicle / from_vehicle animations in OnPlayerEnteredVehicle below,
            // so until a player got into a car the whole custom HUD was drawing in the
            // top-left corner. "It appears when I get in a car" was the animation finally
            // running, nothing more.
            //
            // from_vehicle is the on-foot resting position, so playing it here is the same
            // instruction the game gives when somebody steps out of a car - the asset's own
            // idea of where this belongs, rather than a hardcoded offset that would drift
            // the moment the layout is edited.
            //
            // This matters more than a missing chat box. The server asks a new player to
            // choose their character name at spawn, and a name is chosen ONCE - so people
            // have been typing blind into a box they cannot see. Cam's character is called
            // "JulianJulian Vale" because of it.

            // Hardest difficulty, pinned for as long as they are connected.
            //
            // Armed here rather than at startup because it must NOT touch a singleplayer
            // session - somebody's own game is theirs. The poll stops itself the moment the
            // connection drops and leaves their setting exactly as they had it.
            let network = GameInstance.GetNetworkWorldSystem();
            if IsDefined(network) {
                MpQuestDebugDump(network);

                // Songbird cannot reach a character whose save still has the prologue in
                // it. Done HERE rather than with the server's world facts because those
                // arrive with RestorePossessions, once the world exists - and the hook can
                // fire before that. See MpSilenceStoryHolocalls in Quests.reds.
                MpSilenceStoryHolocalls(network);

                // PHASE 1 EXPERIMENT. Returns immediately unless -mod-local-puppet was passed.
                MpLocalPuppetExperiment(network);
                MpForceHardestDifficulty(network, true);

                // The lock owns the original list so it can hand it back on disconnect.
                let difficultyLock = new MpDifficultyLock();
                difficultyLock.originalValues = MpRestrictDifficultyToHardest(network, difficultyLock.originalValues);
                GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(difficultyLock, 10.0, false);
            }

            this.m_player.UnregisterInputListener(this, n"UIConnectToServer");

            this.m_player.UnregisterInputListener(this, n"UIDisconnectFromServer");
            this.m_player.RegisterInputListener(this, n"UIDisconnectFromServer");
            this.m_player.UnregisterInputListener(this, n"UIEmote");
            this.m_player.RegisterInputListener(this, n"UIEmote");
            this.m_player.UnregisterInputListener(this, n"UIJob");
            this.m_player.RegisterInputListener(this, n"UIJob");

            // Armed once per PROCESS, not once per connect - MpVoiceSpeakingPoll
            // reschedules itself forever (see its own note), so arming it again on a
            // reconnect would run two copies doing the same lookup twice a second.
            if !this.m_voicePollArmed {
                this.m_voicePollArmed = true;
                let poll = new MpVoiceSpeakingPoll();
                poll.controller = this;
                GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(poll, 0.3, false);
            }
        } else {
            // PARENTHESES REQUIRED. Without them REDscript 1.0 parses this as
            // `this.GetWidget(n"hud") as (inkCompoundWidget.RemoveChild(...))` and reports
            // both a SYNTAX_ERR and `RemoveChild is not defined` - the cast binds looser
            // than the member access, which 0.5.x let slide.
            (this.GetWidget(n"hud") as inkCompoundWidget).RemoveChild(this.GetWidget(n"hud/chat"));

            this.m_player.UnregisterInputListener(this, n"UIConnectToServer");
            this.m_player.RegisterInputListener(this, n"UIConnectToServer");

            this.m_player.UnregisterInputListener(this, n"UIDisconnectFromServer");
            this.m_player.UnregisterInputListener(this, n"UIEmote");
            this.m_player.UnregisterInputListener(this, n"UIJob");
        }
        this.UpdateInputHints();
    }

// Server List

    private final func ShowServerList(show: Bool) -> Void {
        if (show) {
            this.AsyncSpawnFromLocal(this.GetWidget(n"server_list_slot"), n"server_list", this, n"OnServerListSpawned");
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2ServerList");
            this.PlayBackgroundAnim();
        } else {
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            if this.m_isInVehicle == 1 {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Vehicle");
            } else {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Phone");
            }
            this.OnServerListClosed();
            this.PlayBackgroundAnim(true);
        }
        this.m_serverListOpen = show;
        this.UpdateInputHints();
    }

    protected cb func OnServerListSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        if IsDefined(widget) {
            this.m_serverListWidget = widget;
            // this.m_serverListWidget.RegisterToCallback(n"OnCloseServerList", this, n"OnCloseServerList");
            this.m_serverListLogicController = widget.GetController() as ServerListController;
            if IsDefined(this.m_serverListLogicController) {
                this.m_uiSystem.PushGameContext(UIGameContext.ModalPopup);
                this.m_uiSystem.RequestNewVisualState(n"inkModalPopupState");
                TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", true, true);
                PopupStateUtils.SetBackgroundBlur(this, true);
                this.m_audioSystem.Play(n"ui_phone_incoming_call_positive");
                this.m_serverListLogicController.Show();
                this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Slow, RumblePosition.Left);
                let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
                let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
                uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, true, true);
                this.EnableServerInput();
            } else {
                FTLog(s"[MultiplayerGameController] OnServerListSpawned - no logic controller");
            }
        } else {
            FTLog(s"[MultiplayerGameController] OnServerListSpawned - no widget");
        }
    }

    protected cb func OnServerListClosed() -> Bool {
        if IsDefined(this.m_serverListLogicController) {
            this.DisableServerInput();
            this.m_audioSystem.Play(n"ui_phone_incoming_call_negative");
            this.m_serverListLogicController.Hide();
            this.m_repeatingScrollActionEnabled = false;
            this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Fast, RumblePosition.Left);
            TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", false, false);
            PopupStateUtils.SetBackgroundBlur(this, false);
            this.m_uiSystem.PopGameContext(UIGameContext.ModalPopup);
            this.m_uiSystem.RestorePreviousVisualState(n"inkModalPopupState");
            this.m_serverListLogicController = null;
            (this.GetWidget(n"server_list_slot") as inkCompoundWidget).RemoveChild(this.m_serverListWidget);
            this.m_serverListWidget = null;
            let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
            let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
            uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, false, true);
        };
    }

    public final func EnableServerInput() -> Void {
        this.m_player.RegisterInputListener(this, n"popup_moveDown");
        this.m_player.RegisterInputListener(this, n"popup_moveUp");
        this.m_player.RegisterInputListener(this, n"popup_moveUp_left_stick_up");
        this.m_player.RegisterInputListener(this, n"popup_moveUp_left_stick_down");
        this.m_player.RegisterInputListener(this, n"popup_goto_messenger");
        this.m_player.RegisterInputListener(this, n"OpenPauseMenu");
        this.m_player.RegisterInputListener(this, n"proceed");
        this.m_player.RegisterInputListener(this, n"secondaryAction");
        this.m_player.RegisterInputListener(this, n"cancel");
        this.m_player.RegisterInputListener(this, n"popup_prior");
        this.m_player.RegisterInputListener(this, n"popup_next");
        this.m_player.RegisterInputListener(this, n"popup_moveLeft");
        this.m_player.RegisterInputListener(this, n"popup_moveRight");
    }

    public final func DisableServerInput() -> Void {
        this.m_player.UnregisterInputListener(this, n"popup_moveDown");
        this.m_player.UnregisterInputListener(this, n"popup_moveUp");
        this.m_player.UnregisterInputListener(this, n"popup_moveUp_left_stick_up");
        this.m_player.UnregisterInputListener(this, n"popup_moveUp_left_stick_down");
        this.m_player.UnregisterInputListener(this, n"popup_goto_messenger");
        this.m_player.UnregisterInputListener(this, n"OpenPauseMenu");
        this.m_player.UnregisterInputListener(this, n"proceed");
        this.m_player.UnregisterInputListener(this, n"secondaryAction");
        this.m_player.UnregisterInputListener(this, n"cancel");
        this.m_player.UnregisterInputListener(this, n"popup_prior");
        this.m_player.UnregisterInputListener(this, n"popup_next");
        this.m_player.UnregisterInputListener(this, n"popup_moveLeft");
        this.m_player.UnregisterInputListener(this, n"popup_moveRight");
    }

    protected cb func OnCloseServerList(target: wref<inkWidget>) -> Bool {
        // this.CloseContactList();
    }

    protected cb func OnServerListAction(action: ListenerAction, consumer: ListenerActionConsumer) -> Bool {
        let actionName: CName = ListenerAction.GetName(action);
        let actionType: gameinputActionType = ListenerAction.GetType(action);
        if Equals(actionType, gameinputActionType.REPEAT) {
            if !this.m_repeatingScrollActionEnabled {
                return false;
            };
            switch actionName {
                case n"popup_moveDown":
                this.m_serverListLogicController.NavigateDown();
                break;
                case n"popup_moveUp":
                this.m_serverListLogicController.NavigateUp();
                break;
                case n"popup_moveUp_left_stick_down":
                this.m_serverListLogicController.NavigateDown();
                break;
                case n"popup_moveUp_left_stick_up":
                this.m_serverListLogicController.NavigateUp();
            };
        } else {
            if Equals(actionType, gameinputActionType.BUTTON_PRESSED) {
                if !this.m_repeatingScrollActionEnabled {
                    this.m_repeatingScrollActionEnabled = true;
                };
                switch actionName {
                case n"popup_moveDown":
                    this.m_serverListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp":
                    this.m_serverListLogicController.NavigateUp();
                    break;
                case n"popup_moveUp_left_stick_down":
                    this.m_serverListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp_left_stick_up":
                    this.m_serverListLogicController.NavigateUp();
                    break;
                case n"proceed":
                    // this.AcceptAction();
                    let serverData: wref<ServerData>;
                    if IsDefined(this.m_serverListLogicController) {
                        serverData = this.m_serverListLogicController.GetSelectedServerData();
                        if IsDefined(serverData) {
                            FTLog(s"[MultiplayerGameController] Server selected: \(serverData.m_name)");
                            this.m_server = serverData.m_name;
                            if serverData.m_test {
                                this.GetUIBlackboard().SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerConnectedToServer, true, true);
                            } else {
                                GameInstance.GetNetworkWorldSystem().Connect();
                            }
                        } else {
                            FTLog(s"[MultiplayerGameController] No server selected");
                        }
                    }
                    break;
                case n"OpenPauseMenu":
                    ListenerActionConsumer.DontSendReleaseEvent(consumer);
                    break;
                case n"cancel":
                    this.ShowServerList(false);
                    break;
                case n"popup_moveRight":
                case n"popup_next":
                case n"popup_prior":
                case n"popup_moveLeft":
                    // this.SelectOtherTab();
                    break;
                };
            };
        };
        return true;
    }

// Chat

    // protected cb func OnChatSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
    //     FTLog(s"[MultiplayerGameController] OnChatSpawned");
    //     this.m_messageController = this.GetWidget(n"hud/chat/wrapper/chat/scrollarea/messages").GetController() as ListController;
    //     if !IsDefined(this.m_messageController) {
    //         FTLog(s"[MultiplayerGameController] OnChatSpawned - LIST CONTROLLER NOT FOUND");
    //     }
    //     this.m_scrollArea = this.GetWidget(n"hud/chat/wrapper/chat/scrollarea") as inkScrollArea;
    //     if !IsDefined(this.m_scrollArea) {
    //         FTLog(s"[MultiplayerGameController] OnChatSpawned - SCROLLAREA NOT FOUND");
    //     }
    //     // this.m_scrollArea.RegisterToCallback(n"OnScrollChanged", this, n"OnScrollChanged");
    //     // this.m_scrollController = this.GetWidget(n"hud/chat/wrapper/chat").GetController() as inkScrollController;
    //     // if !IsDefined(this.m_scrollController) {
    //         // FTLog(s"[MultiplayerGameController] OnChatSpawned - SCROLL CONTROLLER NOT FOUND");
    //     // }
    //     this.m_input = this.GetWidget(n"hud/chat/wrapper/input_box/input") as inkTextInput;
    //     if !IsDefined(this.m_input) {
    //         FTLog(s"[MultiplayerGameController] OnChatSpawned - INPUT WIDGET NOT FOUND");
    //     }

    //     this.m_messageController.Clear(true);

    //     let messageData = new ChatMessageUIEvent();
    //     messageData.m_author = "SERVER";
    //     messageData.m_message = "Connected to " + this.m_server;
    //     this.QueueEvent(messageData);

    //     if Equals(StringToName(this.m_server), n"test") {

    //         let message: ref<ChatMessageUIEvent>;

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "Wow, it works";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "yamashi";
    //         message.m_message = "Yeah";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "This is just static text though";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "yamashi";
    //         message.m_message = "Yeah";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "Ok, not from the server or anything";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "yamashi";
    //         message.m_message = "Yeah";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "Cool";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "yamashi";
    //         message.m_message = "Yeah";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "Neat";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "This is a long message to test the wrapping capabilities";
    //         this.QueueEvent(message);

    //         message = new ChatMessageUIEvent();
    //         message.m_author = "jackhumbert";
    //         message.m_message = "This is a really long message to make sure that we're actually testing the wrapping capabilities, since the box itself is currently 1000 wide";
    //         this.QueueEvent(message);
    //     }
    // }


// Emote Selector

    // Offer a HUD input action to each registered overlay in turn; the first to consume it
    // wins. This is what replaces the per-feature UIEmote (and, later, the other) branches in
    // OnAction - the controller no longer names the feature, it just walks the registry.
    private final func MpDispatchOverlays(actionName: CName, actionType: gameinputActionType) -> Bool {
        let i = 0;
        while i < ArraySize(this.m_overlays) {
            if this.m_overlays[i].HandleAction(this, actionName, actionType) {
                return true;
            }
            i += 1;
        }
        return false;
    }

    // Read by MpEmoteOverlay so the registry dispatch can gate open/close on the same state
    // the old inline OnAction branches used.
    public final func IsEmoteSelectorOpen() -> Bool {
        return this.m_emoteSelectorOpen;
    }

    // Public so a registry overlay (MpEmoteOverlay) can drive the wheel without the controller
    // hardcoding the UIEmote branch. The body is unchanged.
    public final func ShowEmoteSelector(show: Bool) -> Void {
        if (show) {
            this.AsyncSpawnFromLocal(this.GetRootWidget(), n"emote_selector", this, n"OnEmoteSelectorSpawned");
            // if IsDefined(this.m_phoneIconAnimProxy) {
            //     this.m_phoneIconAnimProxy.Stop();
            //     this.m_phoneIconAnimProxy = null;
            // };
            // this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2ServerList");
            this.PlayBackgroundAnim();
        } else {
            // if IsDefined(this.m_phoneIconAnimProxy) {
            //     this.m_phoneIconAnimProxy.Stop();
            //     this.m_phoneIconAnimProxy = null;
            // };
            // if this.m_isInVehicle == 1 {
            //     this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Vehicle");
            // } else {
            //     this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Phone");
            // }
            this.OnEmoteSelectorClosed();
            this.PlayBackgroundAnim(true);
        }
        this.m_emoteSelectorOpen = show;
        this.UpdateInputHints();
    }

    protected cb func OnEmoteSelectorSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        if IsDefined(widget) {
            this.m_emoteSelectorWidget = widget;
            // this.m_emoteSelectorWidget.RegisterToCallback(n"OnCloseServerList", this, n"OnCloseServerList");
            this.m_emoteSelector = widget.GetController() as EmoteSelector;
            if IsDefined(this.m_emoteSelector) {
                // The emote wheel used to stop the world while it was open. It is a menu
                // that only exists on a server, so that pause was always the wrong call:
                // everyone else keeps playing while this client sits frozen, and the
                // client comes back some seconds behind them.
                //
                // The matching UnpauseGame in OnEmoteSelectorClosed is left as it is -
                // unpausing something already running does nothing, and leaving it means
                // the close path ends in the same state regardless of this branch.
                if !MpTimeDilationBlocked() {
                    this.GetSystemRequestsHandler().PauseGame();
                }
                this.m_uiSystem.PushGameContext(UIGameContext.ModalPopup);
                this.m_uiSystem.RequestNewVisualState(n"inkModalPopupState");
                TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", true, true);
                PopupStateUtils.SetBackgroundBlur(this, true);

                // let cursorEvt: ref<inkMenuLayer_SetCursorType> = new inkMenuLayer_SetCursorType();
                // cursorEvt.Init(n"default", true);
                // this.QueueEvent(cursorEvt);

                this.m_audioSystem.Play(n"ui_phone_incoming_call_positive");
                this.m_emoteSelector.Show();
                this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Slow, RumblePosition.Left);
                let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
                let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
                uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIEmoteSelectionContextRequest, true, true);

                this.m_player.RegisterInputListener(this, n"mouse_x");
                this.m_player.RegisterInputListener(this, n"mouse_y");

                // this.EnableServerInput();
            } else {
                FTLog(s"[MultiplayerGameController] OnEmoteSelectorSpawned - no logic controller");
            }
        } else {
            FTLog(s"[MultiplayerGameController] OnEmoteSelectorSpawned - no widget");
        }
    }

    protected cb func OnEmoteSelectorClosed() -> Bool {
        if IsDefined(this.m_emoteSelector) {
            // this.DisableServerInput();

            this.m_player.UnregisterInputListener(this, n"mouse_x");
            this.m_player.UnregisterInputListener(this, n"mouse_y");

            this.m_audioSystem.Play(n"ui_phone_incoming_call_negative");
            this.m_emoteSelector.Hide();
            this.m_repeatingScrollActionEnabled = false;
            let emoteData = this.m_emoteSelector.GetSelectedEmoteData();
            if IsDefined(emoteData) {
                FTLog(s"[MultiplayerGameController] OnEmoteSelectorClosed: \(emoteData.m_name)");
                EmoteServer.TriggerEmote(emoteData.m_name);
            } else {
                FTLog(s"[MultiplayerGameController] OnEmoteSelectorClosed - no emote selected");
            }
            this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Fast, RumblePosition.Left);
            TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", false, false);
            PopupStateUtils.SetBackgroundBlur(this, false);
            this.m_uiSystem.PopGameContext(UIGameContext.ModalPopup);
            this.m_uiSystem.RestorePreviousVisualState(n"inkModalPopupState");
            this.GetSystemRequestsHandler().UnpauseGame();
            this.m_emoteSelector = null;
            (this.GetRootWidget() as inkCompoundWidget).RemoveChild(this.m_emoteSelectorWidget);
            this.m_emoteSelectorWidget = null;
            let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
            let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
            uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIEmoteSelectionContextRequest, false, true);
        };
    }

// Job List

    private final func ShowJobList(show: Bool) -> Void {
        if show {
            this.AsyncSpawnFromLocal(this.GetWidget(n"server_list_slot"), n"job_list", this, n"OnJobListSpawned");
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2ServerList");
            this.PlayBackgroundAnim();
        } else {
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            if this.m_isInVehicle == 1 {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Vehicle");
            } else {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Phone");
            }
            this.OnJobListClosed();
            this.PlayBackgroundAnim(true);
        }
        this.m_jobListOpen = show;
        this.UpdateInputHints();
    }

    protected cb func OnJobListSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        if IsDefined(widget) {
            this.m_jobListWidget = widget;
            // this.m_jobListWidget.RegisterToCallback(n"OnCloseDeliveryList", this, n"OnCloseDeliveryList");
            this.m_jobListLogicController = widget.GetController() as JobListController;
            if IsDefined(this.m_jobListLogicController) {
                this.m_uiSystem.PushGameContext(UIGameContext.ModalPopup);
                this.m_uiSystem.RequestNewVisualState(n"inkModalPopupState");
                TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", true, true);
                PopupStateUtils.SetBackgroundBlur(this, true);
                this.m_audioSystem.Play(n"ui_phone_incoming_call_positive");
                this.m_jobListLogicController.Show();
                this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Slow, RumblePosition.Left);
                let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
                let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
                uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, true, true);
                this.EnableServerInput();
            } else {
                FTLog(s"[MultiplayerGameController] OnJobListSpawned - no logic controller");
            }
        } else {
            FTLog(s"[MultiplayerGameController] OnJobListSpawned - no widget");
        }
    }

    protected cb func OnJobListClosed() -> Bool {
        if IsDefined(this.m_jobListLogicController) {
            this.DisableServerInput();
            this.m_audioSystem.Play(n"ui_phone_incoming_call_negative");
            this.m_jobListLogicController.Hide();
            this.m_repeatingScrollActionEnabled = false;
            this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Fast, RumblePosition.Left);
            TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", false, false);
            PopupStateUtils.SetBackgroundBlur(this, false);
            this.m_uiSystem.PopGameContext(UIGameContext.ModalPopup);
            this.m_uiSystem.RestorePreviousVisualState(n"inkModalPopupState");
            this.m_jobListLogicController = null;
            (this.GetWidget(n"server_list_slot") as inkCompoundWidget).RemoveChild(this.m_jobListWidget);
            this.m_jobListWidget = null;
            let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
            let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
            uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, false, true);
        };
    }

    protected cb func OnCloseJobList(target: wref<inkWidget>) -> Bool {
        // this.CloseContactList();
    }

    protected cb func OnJobListAction(action: ListenerAction, consumer: ListenerActionConsumer) -> Bool {
        let actionName: CName = ListenerAction.GetName(action);
        let actionType: gameinputActionType = ListenerAction.GetType(action);
        if Equals(actionType, gameinputActionType.REPEAT) {
            if !this.m_repeatingScrollActionEnabled {
                return false;
            };
            switch actionName {
                case n"popup_moveDown":
                this.m_jobListLogicController.NavigateDown();
                break;
                case n"popup_moveUp":
                this.m_jobListLogicController.NavigateUp();
                break;
                case n"popup_moveUp_left_stick_down":
                this.m_jobListLogicController.NavigateDown();
                break;
                case n"popup_moveUp_left_stick_up":
                this.m_jobListLogicController.NavigateUp();
            };
        } else {
            if Equals(actionType, gameinputActionType.BUTTON_PRESSED) {
                if !this.m_repeatingScrollActionEnabled {
                    this.m_repeatingScrollActionEnabled = true;
                };
                switch actionName {
                case n"popup_moveDown":
                    this.m_jobListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp":
                    this.m_jobListLogicController.NavigateUp();
                    break;
                case n"popup_moveUp_left_stick_down":
                    this.m_jobListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp_left_stick_up":
                    this.m_jobListLogicController.NavigateUp();
                    break;
                case n"proceed":
                    // this.AcceptAction();
                    if IsDefined(this.m_jobListLogicController) {
                        let jobType = this.m_jobListLogicController.GetSelectedJobData();
                        // FTLog(s"[MultiplayerGameController] Job selected: \(jobType.id)");
                        // JobsServer.SelectJob(n"Delivery driver");
                        if (Equals(ToName(jobType.m_name), n"Taxi Rider")) {
                            TaxiServer.CreateJob(Vector4(-2565.0, -5263.0, 94.25, 1.0));
                        } else {
                            JobsServer.SelectJob(ToName(jobType.m_name));
                            this.m_activeJob = true;
                        }
                        this.ShowJobList(false);
                        this.UpdateInputHints();
                    }
                    break;
                case n"OpenPauseMenu":
                    ListenerActionConsumer.DontSendReleaseEvent(consumer);
                    break;
                case n"cancel":
                    this.ShowJobList(false);
                    break;
                case n"popup_moveRight":
                case n"popup_next":
                case n"popup_prior":
                case n"popup_moveLeft":
                    // this.SelectOtherTab();
                    break;
                };
            };
        };
        return true;
    }

// Delivery List

    private final func ShowDeliveryList(show: Bool) -> Void {
        if (show) {
        } else {
            if IsDefined(this.m_phoneIconAnimProxy) {
                this.m_phoneIconAnimProxy.Stop();
                this.m_phoneIconAnimProxy = null;
            };
            if this.m_isInVehicle == 1 {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Vehicle");
            } else {
                this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2Phone");
            }
            this.OnDeliveryListClosed();
            this.PlayBackgroundAnim(true);
        }
        this.m_deliveryListOpen = show;
        this.UpdateInputHints();
    }

    public final func ShowDeliveryListCallback() -> Void {
        this.AsyncSpawnFromLocal(this.GetWidget(n"server_list_slot"), n"delivery_list", this, n"OnDeliveryListSpawned");
        if IsDefined(this.m_phoneIconAnimProxy) {
            this.m_phoneIconAnimProxy.Stop();
            this.m_phoneIconAnimProxy = null;
        };
        this.m_phoneIconAnimProxy = this.PlayLibraryAnimation(n"2ServerList");
        this.PlayBackgroundAnim();
        this.m_deliveryListOpen = true;
        this.UpdateInputHints();
    }

    protected cb func OnDeliveryListSpawned(widget: ref<inkWidget>, userData: ref<IScriptable>) -> Bool {
        if IsDefined(widget) {
            this.m_deliveryListWidget = widget;
            // this.m_deliveryListWidget.RegisterToCallback(n"OnCloseDeliveryList", this, n"OnCloseDeliveryList");
            this.m_deliveryListLogicController = widget.GetController() as DeliveryListController;
            if IsDefined(this.m_deliveryListLogicController) {
                this.m_uiSystem.PushGameContext(UIGameContext.ModalPopup);
                this.m_uiSystem.RequestNewVisualState(n"inkModalPopupState");
                TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", true, true);
                PopupStateUtils.SetBackgroundBlur(this, true);
                this.m_audioSystem.Play(n"ui_phone_incoming_call_positive");
                this.m_deliveryListLogicController.Show();
                this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Slow, RumblePosition.Left);
                let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
                let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
                uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, true, true);
                this.EnableServerInput();
            } else {
                FTLog(s"[MultiplayerGameController] OnDeliveryListSpawned - no logic controller");
            }
        } else {
            FTLog(s"[MultiplayerGameController] OnDeliveryListSpawned - no widget");
        }
    }

    protected cb func OnDeliveryListClosed() -> Bool {
        if IsDefined(this.m_deliveryListLogicController) {
            this.DisableServerInput();
            this.m_audioSystem.Play(n"ui_phone_incoming_call_negative");
            this.m_deliveryListLogicController.Hide();
            this.m_repeatingScrollActionEnabled = false;
            this.PlayRumble(RumbleStrength.SuperLight, RumbleType.Fast, RumblePosition.Left);
            TimeDilationHelper.SetTimeDilationWithProfile(this.m_player, "radialMenu", false, false);
            PopupStateUtils.SetBackgroundBlur(this, false);
            this.m_uiSystem.PopGameContext(UIGameContext.ModalPopup);
            this.m_uiSystem.RestorePreviousVisualState(n"inkModalPopupState");
            this.m_deliveryListLogicController = null;
            (this.GetWidget(n"server_list_slot") as inkCompoundWidget).RemoveChild(this.m_deliveryListWidget);
            this.m_deliveryListWidget = null;
            let blackboardSystem: ref<BlackboardSystem> = GameInstance.GetBlackboardSystem(GetGameInstance());
            let uiBlackboard: ref<IBlackboard> = blackboardSystem.Get(GetAllBlackboardDefs().UIGameData);
            uiBlackboard.SetBool(GetAllBlackboardDefs().UIGameData.UIMultiplayerContextRequest, false, true);
        };
    }

    protected cb func OnCloseDeliveryList(target: wref<inkWidget>) -> Bool {
        // this.CloseContactList();
    }

    protected cb func OnDeliveryListAction(action: ListenerAction, consumer: ListenerActionConsumer) -> Bool {
        let actionName: CName = ListenerAction.GetName(action);
        let actionType: gameinputActionType = ListenerAction.GetType(action);
        if Equals(actionType, gameinputActionType.REPEAT) {
            if !this.m_repeatingScrollActionEnabled {
                return false;
            };
            switch actionName {
                case n"popup_moveDown":
                this.m_deliveryListLogicController.NavigateDown();
                break;
                case n"popup_moveUp":
                this.m_deliveryListLogicController.NavigateUp();
                break;
                case n"popup_moveUp_left_stick_down":
                this.m_deliveryListLogicController.NavigateDown();
                break;
                case n"popup_moveUp_left_stick_up":
                this.m_deliveryListLogicController.NavigateUp();
            };
        } else {
            if Equals(actionType, gameinputActionType.BUTTON_PRESSED) {
                if !this.m_repeatingScrollActionEnabled {
                    this.m_repeatingScrollActionEnabled = true;
                };
                switch actionName {
                case n"popup_moveDown":
                    this.m_deliveryListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp":
                    this.m_deliveryListLogicController.NavigateUp();
                    break;
                case n"popup_moveUp_left_stick_down":
                    this.m_deliveryListLogicController.NavigateDown();
                    break;
                case n"popup_moveUp_left_stick_up":
                    this.m_deliveryListLogicController.NavigateUp();
                    break;
                case n"proceed":
                    // this.AcceptAction();
                    let jobEntry: ref<JobEntry>;
                    if IsDefined(this.m_deliveryListLogicController) {
                        jobEntry = this.m_deliveryListLogicController.GetSelectedDeliveryEntry();
                        if IsDefined(jobEntry) {
                            let delivery = jobEntry as DeliveryEntry;
                            let taxi = jobEntry as TaxiJobEntry;
                            if IsDefined(delivery) {
                                FTLog(s"[MultiplayerGameController] Delivery selected: \(delivery.id)");
                                DeliveryServer.AcceptDelivery(delivery.id);
                            } else if IsDefined(taxi) {
                                FTLog(s"[MultiplayerGameController] Taxi selected: \(taxi.id)");
                                TaxiServer.AcceptJob(taxi.id);
                            }
                            this.m_activeDelivery = true;
                            this.m_player.UnregisterInputListener(this, n"UIJob");
                            this.m_player.RegisterInputListener(this, n"UIShop");
                            this.ShowDeliveryList(false);
                            this.UpdateInputHints();
                        } else {
                            FTLog(s"[MultiplayerGameController] No jobs available");
                        }
                    }
                    break;
                case n"secondaryAction":
                    JobsServer.QuitJob();
                    this.m_activeJob = false;
                    this.UpdateInputHints();
                    this.ShowDeliveryList(false);
                    break;
                case n"OpenPauseMenu":
                    ListenerActionConsumer.DontSendReleaseEvent(consumer);
                    break;
                case n"cancel":
                    this.ShowDeliveryList(false);
                    break;
                case n"popup_moveRight":
                case n"popup_next":
                case n"popup_prior":
                case n"popup_moveLeft":
                    // this.SelectOtherTab();
                    break;
                };
            };
        };
        return true;
    }

    public func OnDeliveryComplete() -> Void {
        this.m_activeDelivery = false;
        this.UpdateInputHints();
        this.m_player.RegisterInputListener(this, n"UIJob");
        this.m_player.UnregisterInputListener(this, n"UIShop");
    }

    /**
     * Start or stop transmitting, according to the mode.
     *
     * HOLD: down transmits, up stops.
     * TOGGLE: down flips, up is ignored - so holding the key does not switch on and
     *         straight back off, which is what a naive toggle does to anyone who does not
     *         tap it cleanly.
     *
     * Voice activation ignores the key entirely; its trigger is the input level, which
     * needs the capture layer that does not exist yet.
     *
     * NOTHING HERE KNOWS WHICH KEY IT IS. The caller matched on the VoicePushToTalk
     * ACTION, and the binding for that lives in Inputs\CyberpunkMP.xml where IK_V is only
     * a starting value. Rebinding to Mouse4 or Caps Lock changes nothing in this method.
     */
    public func MpVoiceKey(down: Bool) -> Void {
        if Equals(this.m_voiceMode, MpVoiceMode.VoiceActivation) {
            return;
        }

        if Equals(this.m_voiceMode, MpVoiceMode.Toggle) {
            if down {
                this.m_voiceTransmitting = !this.m_voiceTransmitting;
                FTLog(s"[Voice] toggle -> \(this.m_voiceTransmitting)");
            }
            return;
        }

        if NotEquals(this.m_voiceTransmitting, down) {
            this.m_voiceTransmitting = down;
            FTLog(s"[Voice] push-to-talk -> \(down)");
        }

        this.MpVoicePushState();
    }

    /**
     * Hand the current state to the part that actually opens the microphone.
     *
     * Called from every path that can change it rather than only from the key handler -
     * toggle, the explicit stop, and a mode change can all end transmission, and this
     * script tracking one thing while the audio layer does another is precisely the bug
     * where somebody's microphone stays open after they think they let go.
     */
    private func MpVoicePushState() -> Void {
        let network = GameInstance.GetNetworkWorldSystem();
        if !IsDefined(network) {
            return;
        }

        network.VoiceSetTransmitting(this.m_voiceTransmitting);
        network.VoiceSetRange(Cast<Uint32>(EnumInt(this.m_voiceRange)));

        this.MpVoiceUpdateIndicator();
    }

    /**
     * The small "you are talking" indicator, bottom left.
     *
     * Deliberately minimal - a dot and the range, shown only while the microphone is open.
     * A voice indicator that is always on screen becomes furniture nobody reads, and the
     * one moment it has to be unmissable is when somebody is transmitting and does not
     * realise it.
     *
     * Built on first use rather than in OnInitialize: most sessions never press the key,
     * and a widget nobody sees should not cost anything to have.
     */
    private func MpVoiceUpdateIndicator() -> Void {
        if !this.m_voiceTransmitting {
            if IsDefined(this.m_voiceIndicator) {
                this.m_voiceIndicator.SetVisible(false);
            }
            return;
        }

        if !IsDefined(this.m_voiceIndicator) {
            let root = this.GetRootCompoundWidget();
            if !IsDefined(root) {
                return;
            }

            let text = new inkText();
            text.SetName(n"mp_voice_indicator");
            text.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
            text.SetFontStyle(n"Medium");
            text.SetFontSize(20);
            text.SetAnchor(inkEAnchor.BottomLeft);

            // Anchor point as well as anchor - without it the widget's top-left is placed at
            // the screen's bottom-left and it draws off the bottom edge. That exact mistake
            // put the character selector panel off the side of the screen.
            text.SetAnchorPoint(0.0, 1.0);
            text.SetMargin(inkMargin(60.0, 0.0, 0.0, 200.0));
            text.Reparent(root);

            this.m_voiceIndicator = text;
        }

        // The same yellow the game uses for its own prompts, so it reads as the game
        // speaking rather than as a mod drawing on top of it.
        this.m_voiceIndicator.SetTintColor(HDRColor(2.0, 1.75, 0.25, 1.0));
        this.m_voiceIndicator.SetText(s"[ TALKING ]  \(this.MpVoiceRangeName())");
        this.m_voiceIndicator.SetVisible(true);
    }

    /**
     * Who else is currently audible, listed by name - Mumble's "who is talking" readout.
     *
     * Polled rather than event-driven: a speaker starts and stops mid-frame on the AUDIO
     * thread (see VoiceClient's speaking-hold window), and there is no per-frame script
     * event for that. A few times a second is plenty for something read by eye.
     *
     * Called by MpVoiceSpeakingPoll, not scheduled here - see that class for why it lives
     * on its own rather than as a method this reschedules itself.
     */
    public func MpVoiceUpdateOthersTalking() -> Void {
        let network = GameInstance.GetNetworkWorldSystem();

        if !IsDefined(network) || !network.IsConnected() {
            if IsDefined(this.m_othersTalkingIndicator) {
                this.m_othersTalkingIndicator.SetVisible(false);
            }
            return;
        }

        let appearance = network.GetAppearanceSystem();
        let count = network.VoiceActiveSpeakerCount();
        let names: array<String>;
        let index: Uint32 = 0u;

        while index < count {
            let entityId = network.GetEntityIdByServerId(network.VoiceActiveSpeakerId(index));

            // Empty means "not a network player" (GetNetworkPlayerName's own contract - see
            // Scanner.reds) rather than an error. It also silently absorbs the one frame of
            // race between a speaker's audio arriving and their puppet finishing spawning.
            let name = appearance.GetNetworkPlayerName(entityId);
            if !Equals(name, "") {
                ArrayPush(names, name);
            }

            index += 1u;
        }

        if ArraySize(names) == 0 {
            if IsDefined(this.m_othersTalkingIndicator) {
                this.m_othersTalkingIndicator.SetVisible(false);
            }
            return;
        }

        if !IsDefined(this.m_othersTalkingIndicator) {
            let root = this.GetRootCompoundWidget();
            if !IsDefined(root) {
                return;
            }

            let text = new inkText();
            text.SetName(n"mp_voice_others_indicator");
            text.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
            text.SetFontStyle(n"Medium");
            text.SetFontSize(16);
            text.SetAnchor(inkEAnchor.BottomLeft);
            text.SetAnchorPoint(0.0, 1.0);

            // Sits just above the "you are talking" line rather than on top of it - both
            // can be visible at once, saying you and one other person are both on air.
            text.SetMargin(inkMargin(60.0, 0.0, 0.0, 225.0));
            text.Reparent(root);

            this.m_othersTalkingIndicator = text;
        }

        let line: String = names[0];
        let i = 1;

        // Built with interpolation, one name at a time, never with String + String or
        // String += String - neither has a proven working use anywhere else in this
        // codebase (the one place "+" was tried on a String, in ChatHotkeyController.reds,
        // is commented out), so this does not risk being the first thing to find out
        // whether that operator actually compiles.
        while i < ArraySize(names) {
            line = s"\(line), \(names[i])";
            i += 1;
        }

        // A cooler tint than the self-indicator's warm yellow - the two are readable apart
        // at a glance, which matters exactly when both are showing.
        this.m_othersTalkingIndicator.SetTintColor(HDRColor(0.4, 0.85, 1.0, 1.0));
        this.m_othersTalkingIndicator.SetText(s"[ ON AIR ]  \(line)");
        this.m_othersTalkingIndicator.SetVisible(true);
    }

    // Stop transmitting whatever the mode and whatever the key is doing.
    //
    // Toggle is why this exists: it latches, so without an explicit stop a player who
    // toggled on and then left would return still transmitting, with no key held down to
    // explain why.
    public func MpVoiceStop() -> Void {
        if this.m_voiceTransmitting {
            this.m_voiceTransmitting = false;
            FTLog(s"[Voice] stopped");
        }

        // Unconditionally, not inside the branch above. If this script and the audio layer
        // ever disagree, the safe direction to correct in is "closed".
        this.MpVoicePushState();
    }

    public func MpVoiceSetMode(mode: MpVoiceMode) -> Void {
        // Changing mode always stops. Leaving toggle while latched on would otherwise
        // leave the microphone open with the new mode's rules never closing it.
        this.MpVoiceStop();

        this.m_voiceMode = mode;
        FTLog(s"[Voice] mode -> \(EnumInt(mode))");
    }

    public func MpVoiceTransmitting() -> Bool {
        return this.m_voiceTransmitting;
    }

    /**
     * Step to the next voice range, wrapping forever.
     *
     * whisper -> local -> yell -> whisper
     *
     * DOES NOT TRANSMIT. Changing how far a voice would carry is not the same as talking,
     * and a key that opened the microphone as a side effect of changing range would put
     * somebody on air without them asking.
     *
     * Safe to press while already transmitting: the range is read when a voice packet is
     * sent, so a change mid-sentence simply applies to the rest of it.
     */
    public func MpVoiceCycleRange() -> Void {
        if Equals(this.m_voiceRange, MpVoiceRange.Whisper) {
            this.m_voiceRange = MpVoiceRange.Local;
        } else {
            if Equals(this.m_voiceRange, MpVoiceRange.Local) {
                this.m_voiceRange = MpVoiceRange.Yell;
            } else {
                this.m_voiceRange = MpVoiceRange.Whisper;
            }
        }

        FTLog(s"[Voice] range -> \(this.MpVoiceRangeName())");
        this.MpVoicePushState();
        this.MpShowVoiceRange();
    }

    public func MpVoiceRangeName() -> String {
        if Equals(this.m_voiceRange, MpVoiceRange.Whisper) {
            return "WHISPER";
        }

        if Equals(this.m_voiceRange, MpVoiceRange.Yell) {
            return "YELL";
        }

        return "LOCAL";
    }

    public func MpVoiceCurrentRange() -> MpVoiceRange {
        return this.m_voiceRange;
    }

    /**
     * Say the new range, briefly.
     *
     * Uses the game's own warning-message channel - the same one the autosave indicator
     * uses - rather than a widget of ours. It appears, it says one word, it goes away, and
     * it already looks like the game.
     *
     * Two seconds, and nothing persistent: a permanent readout for something that changes
     * a few times an hour is clutter, and the transmit indicator is where "what am I on
     * right now" belongs once it exists.
     */
    public func MpShowVoiceRange() -> Void {
        let message: SimpleScreenMessage;
        message.isShown = true;
        message.duration = 2.0;
        message.message = s"VOICE: \(this.MpVoiceRangeName())";

        GameInstance.GetBlackboardSystem(GetGameInstance())
            .Get(GetAllBlackboardDefs().UI_Notifications)
            .SetVariant(GetAllBlackboardDefs().UI_Notifications.WarningMessage, ToVariant(message), true);
    }

// Actions

    protected cb func OnAction(action: ListenerAction, consumer: ListenerActionConsumer) -> Bool {
        let actionName: CName = ListenerAction.GetName(action);
        let actionType: gameinputActionType = ListenerAction.GetType(action);

        // Voice, before anything else and regardless of connection state.
        //
        // Handled by ACTION NAME, never by key. The binding lives in the input XML where
        // IK_V is only a starting value, so a player who rebinds this to Mouse4 or Caps
        // Lock changes nothing here - which is the point of not writing `if V pressed`.
        //
        // Not consumed: push-to-talk should not swallow whatever else the key does. If
        // somebody binds it to a key the game already uses, both still happen, which is
        // usually what they wanted when they chose it.
        if Equals(actionName, n"VoicePushToTalk") {
            if Equals(actionType, gameinputActionType.BUTTON_PRESSED) {
                this.MpVoiceKey(true);
            } else {
                if Equals(actionType, gameinputActionType.BUTTON_RELEASED) {
                    this.MpVoiceKey(false);
                }
            }

            return false;
        }

        // Range, on a key of its own. Press only - the XML accepts nothing else, so a tap
        // advances once rather than twice.
        //
        // Never transmits. Changing how far a voice would carry is not talking, and a key
        // that opened the microphone as a side effect would put somebody on air without
        // them asking for it.
        if Equals(actionName, n"VoiceCycleRange") {
            if Equals(actionType, gameinputActionType.BUTTON_PRESSED) {
                this.MpVoiceCycleRange();
            }

            return false;
        }
        if !this.m_connectedToServer {
            if !this.m_serverListOpen {
                if Equals(actionName, n"UIConnectToServer") && Equals(actionType, gameinputActionType.BUTTON_HOLD_COMPLETE) {
                    // this.ShowServerList(true);
                    GameInstance.GetNetworkWorldSystem().Connect();
                    return true;
                } else {
                    return false;
                }
            } else {
                if IsDefined(this.m_serverListLogicController) {
                    return this.OnServerListAction(action, consumer);
                };
            }
        } else {
            if IsDefined(this.m_deliveryListLogicController) {
                return this.OnDeliveryListAction(action, consumer);
            }
            if IsDefined(this.m_jobListLogicController) {
                return this.OnJobListAction(action, consumer);
            };
            if Equals(actionName, n"UIDisconnectFromServer") && Equals(actionType, gameinputActionType.BUTTON_HOLD_COMPLETE) {
                GameInstance.GetNetworkWorldSystem().Disconnect();
                return true;
            } else if this.MpDispatchOverlays(actionName, actionType) {
                return true;
            } else if Equals(actionName, n"UIShop") && Equals(actionType, gameinputActionType.BUTTON_HOLD_COMPLETE) && this.m_activeDelivery {
                DeliveryServer.CancelDelivery();
                // this.m_activeDelivery = false;
                // this.m_player.RegisterInputListener(this, n"UIJob");
                // this.m_player.UnregisterInputListener(this, n"UIShop");
                // this.UpdateInputHints();
                return true;
            } else if Equals(actionName, n"UIJob") && Equals(actionType, gameinputActionType.BUTTON_PRESSED) && !this.m_deliveryListOpen && !this.m_activeDelivery {
                if !this.m_activeJob {
                    this.ShowJobList(true);
                } else {
                    DeliveryServer.LoadDeliveries();
                }
                return true;
            } else {
                // let value = ListenerAction.GetValue(action);
                // let name = ListenerAction.GetName(action);
                // FTLog(s"\(name): \(value)");
                if Equals(ListenerAction.GetName(action), n"mouse_x") || Equals(ListenerAction.GetName(action), n"mouse_y") {
                    this.m_emoteSelector.UpdateAxisIndicator(ListenerAction.GetValue(action), ListenerAction.GetName(action));
                    return true;
                };

                return false;
            }
        }
    }
}
