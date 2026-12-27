// NetworkWorldSystem lives in module CyberpunkMP.World. This file has no module of its
// own, so without this import the type is simply not in scope and
// GameInstance.GetNetworkWorldSystem() fails to resolve - taking every other script in
// the mod down with it, because redscript aborts all compilation on one bad file.
import CyberpunkMP.World.*

// Adds a MULTIPLAYER entry to the main menu, beside Continue / New Game / Load Game.
//
// Written against the game's own script source, which ships at
// <game>\tools\redmod\scripts\ and is authoritative for the installed patch:
//
//   cyberpunk/UI/fullscreen/pregame/singleplayerMenu.script:843
//       SingleplayerMenuGameController.PopulateMenuItemList()
//   cyberpunk/UI/fullscreen/pregame/singleplayerMenu.script:1001
//       HandleMenuItemActivate() - where Continue actually loads a save
//   cyberpunk/UI/menus/menuItemListGameController.script:56
//       AddMenuItem(label, spawnEvent: CName) -> pushes PauseMenuListItemData
//
// Everything lives on the CONTROLLER on purpose. The first attempt put the handler on
// MenuScenario_SingleplayerMenu and failed to compile with UNRESOLVED_FN on
// GetSystemRequestsHandler - that is a method declared on widgetController
// (core/ui/baseControllers/widgetController.script:84), not a free function, so it only
// resolves on classes that inherit it. The controller does; the scenario does not.

/**
 * Waits for the server to say what character this account owns, then acts on it.
 *
 * THE SELECTOR'S STATE MACHINE, in the one place the game gives us to put it. The brief's
 * own instruction is to make the states work before making them pretty, and this is that:
 * CHARACTER_SELECT is the interval between pressing MULTIPLAYER and the answer arriving.
 *
 * Polls rather than listens because the answer lands on the network thread into native
 * state - there is no script-side event to subscribe to. Ten attempts at a quarter second
 * is two and a half seconds, which is generous for a round trip on a tailnet and short
 * enough that a dead server does not leave somebody staring at a menu that never responds.
 *
 * Giving up says so. Failing silently here would be indistinguishable from the button not
 * working, which is the single most expensive bug shape this project has had.
 */
public class MpSelectorPoll extends DelayCallback {
    public let controller: wref<SingleplayerMenuGameController>;
    public let attempts: Int32;

    /**
     * Whether landing the roster should go straight into the world.
     *
     * TWO CALLERS, TWO ANSWERS, and conflating them was a real bug. CONNECT wants the
     * roster ON SCREEN so somebody can choose; PLAY wants the world. Both polls look
     * identical - wait for the server to say who this account is - so both used this class,
     * and this class always entered the world. Pressing CONNECT therefore loaded you
     * straight in as whoever happened to be active, which is exactly the thing a character
     * selection screen exists to prevent.
     */
    public let enterWhenKnown: Bool;

    public func Call() -> Void {
        let network = GameInstance.GetNetworkWorldSystem();

        if !IsDefined(network) || !IsDefined(this.controller) {
            return;
        }

        if network.IsCharacterStatusKnown() {
            // Panel first either way, so the answer is on screen before anything else
            // happens - otherwise the only feedback for a press is a load, or nothing.
            this.controller.MpUpdatePanel();

            if this.enterWhenKnown {
                this.controller.MpEnterWithCharacter();
            } else {
                // CONNECT: rebuild the menu so it now offers PLAY and DELETE, and open the
                // selection screen, against a roster that has actually arrived.
                this.controller.MpRefreshMenu();
            }

            return;
        }

        /*
         * LOADING IS A STATE, AND IT WAS WRITTEN AND NEVER SHOWN.
         *
         * MpUpdatePanel draws "signing in..." for exactly this - the server has been asked
         * and has not answered - but the only call to it was inside the branch above, which
         * is the branch where the answer has ALREADY arrived. So the one moment the line
         * exists to cover was the one moment nothing asked for it, and pressing CONNECT
         * showed nothing at all for up to two and a half seconds before either the selector
         * appeared or MpConnectFailed said it had given up.
         *
         * Every tick rather than once at the press: the press itself happens before this
         * poll is scheduled, and a line set once could be cleared by any menu rebuild in
         * between. Re-asserting it costs a SetText on a string that is already there.
         */
        this.controller.MpUpdatePanel();

        this.attempts += 1;

        if this.attempts >= 10 {
            MpCsLog(s"the server never said what character this account has");

            if !this.enterWhenKnown {
                /*
                 * CONNECT that could not connect SAYS SO, and goes nowhere.
                 *
                 * The old fallback loaded the world anyway, which was right when the button
                 * meant "play now" - a slow server cost a pause rather than a session. It is
                 * wrong for CONNECT: dropping somebody into a singleplayer world they did not
                 * ask for, because the multiplayer server is down, is worse than telling them
                 * the server is down. There is nothing to do in that world.
                 */
                this.controller.MpConnectFailed();
                return;
            }

            /*
             * NO SERVER CHARACTER, NO WORLD. Cam's rule, 2026-09-03: "make sure it uses
             * ONLY the characters THEY made through this, nothing else, only their server
             * owned characters."
             *
             * This used to load the last save and enter anyway. That was the right call
             * when one button meant "play now" - a slow server cost a pause rather than a
             * session - but it is the exact hole the rule closes: it puts somebody in the
             * world as whoever their singleplayer save happens to contain, with a name and
             * a face the server never issued, and the server then has a player it cannot
             * identify.
             *
             * Removing it is safe now in a way it was not before, and the menu is why. PLAY
             * is only DRAWN once IsCharacterStatusKnown() is true, so by the time anybody
             * can press it the roster has already arrived and this poll returns on its
             * first tick. Reaching this line means the connection died between the menu
             * being built and the button being pressed - which is not a case for entering
             * a singleplayer world, it is a case for saying so.
             */
            this.controller.MpConnectFailed();
            return;
        }

        let again = new MpSelectorPoll();
        again.controller = this.controller;
        again.attempts = this.attempts;
        again.enterWhenKnown = this.enterWhenKnown;

        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(again, 0.25, false);
    }
}

/**
 * Waits for the server's answer to a delete, then redraws the panel from it.
 *
 * Same shape as MpSelectorPoll and for the same reason: the reply lands on the network
 * thread into native state with no script event to hang off. Redrawing from the SERVER's
 * list rather than assuming the delete worked - it can be refused, and a panel that
 * cleared itself would claim a character was gone while it was still there.
 */
public class MpDeletePoll extends DelayCallback {
    public let controller: wref<SingleplayerMenuGameController>;
    public let attempts: Int32;

    public func Call() -> Void {
        if !IsDefined(this.controller) {
            return;
        }

        let network = GameInstance.GetNetworkWorldSystem();
        if !IsDefined(network) {
            return;
        }

        // Either outcome is an answer: the character is gone, or the server said why not.
        if !network.HasCharacter() || NotEquals(network.GetCharacterError(), "") {
            this.controller.MpUpdatePanel();
            return;
        }

        this.attempts += 1;

        if this.attempts >= 10 {
            MpCsLog(s"the server never answered the delete");
            return;
        }

        let again = new MpDeletePoll();
        again.controller = this.controller;
        again.attempts = this.attempts;

        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(again, 0.25, false);
    }
}

/**
 * Rebuild the menu now that the server has answered.
 *
 * CONNECT changes what the other entries should be - before it there is nothing to play as
 * and nothing to switch between, after it there is - and the list is only built when the
 * screen opens. Without this, connecting would fill the panel with a roster while the menu
 * beside it still offered nothing but CONNECT.
 *
 * CALLS THE GAME'S OWN REBUILD, and the distinction is not academic - it is the difference
 * between this working and reproducing the bug it was written for.
 *
 * PopulateMenuItemList does NOT clear the list. Read it in the shipped source
 * (singleplayerMenu.script:843) and it is nothing but a run of AddMenuItem calls, so
 * calling it a second time APPENDS a whole second menu - Continue, New Game, Load Game,
 * Settings, Credits and every one of ours, twice. That is exactly the duplicate-entries
 * symptom this change exists to fix, and I had written precisely that before checking.
 *
 * ShowActionsList is the engine's own answer (menuItemListGameController.script:79):
 * Clear(), then PopulateMenuItemList(), then Refresh(). Using it rather than composing
 * those three here means the rebuild stays correct if CDPR ever changes what a rebuild
 * involves.
 */
@addMethod(SingleplayerMenuGameController)
public func MpRefreshMenu() -> Void {
    this.ShowActionsList();
}

/**
 * CONNECT could not reach the server. Say so on the panel and go nowhere.
 *
 * Deliberately NOT the old fallback of loading the world anyway. That was right while the
 * button meant "play now" - a slow server cost a pause rather than a session. It is wrong
 * for CONNECT: dropping somebody into a singleplayer world because the multiplayer server
 * is down leaves them somewhere there is nothing to do, having asked for the opposite.
 */
@addMethod(SingleplayerMenuGameController)
public func MpConnectFailed() -> Void {
    if IsDefined(this.m_mpDetail) {
        this.m_mpDetail.SetText("Could not reach the server. Try again in a moment.");
    }
}

@addMethod(SingleplayerMenuGameController)
public func MpEnterWithCharacter() -> Void {
    let network = GameInstance.GetNetworkWorldSystem();
    if !IsDefined(network) {
        return;
    }

    // The selection screen comes down BEFORE the load starts. It is a full-screen
    // interactive canvas parented to the menu's root, and leaving it up over a loading
    // world would put an invisible click-eater between the player and the game.
    this.MpCsClose();

    if network.HasCharacter() {
        MpCsLog(s"playing as '\(network.GetCharacterName())' (level \(network.GetCharacterLevel()))");

        // An existing character is NOT a new one, whatever was clicked before. A click on a
        // slot that only looked empty (the roster had not arrived yet) arms NEW CHARACTER, and
        // left armed it retired the character at spawn and saved the body into an empty slot -
        // the loop that moved zeldfep off Pajeet every session.
        network.ClearNewCharacter();

        // Arm the in-world half. The world still has to be loaded to have somewhere to
        // stand; what changed is that the server already knows who is arriving.
        network.RequestJoin();

        // The world template, ALWAYS. Identity comes from the server, never from a save.
        //
        // This was LoadLastCheckpoint(false) once - save index 0, whatever is newest - and
        // then briefly "the newest save that is not the template", which sounded like an
        // identity and was not: it loaded whichever character happened to have the newest
        // file, including a probe run's throwaway Corpo. That coin flip is why this looked
        // like an appearance bug for weeks.
        //
        // See OwnSave.reds for the full reasoning, including why the planned fix - naming a
        // save per character - was dropped: it needs the mod to write saves, and the save
        // lock (343b912) forbids that on purpose.
        this.MpLoadMultiplayerWorld();
        return;
    }

    // No character on this account - the CREATE branch.
    //
    // Routed through the game's own New Game flow for the reason spelled out below: the
    // customization system is native-only and cannot be opened on demand, so New Game is
    // the only real character creation that exists.
    MpCsLog(s"this account has no character - starting creation");

    network.RequestJoin();
    network.MarkNewCharacter();

    // The menu's own New Game event, not a call on the requests handler - RequestNewGame
    // does not exist there, as the NEW CHARACTER path below already established. This is
    // the event the vanilla New Game item spawns, so it is the real flow with the real
    // lifepath and creator screens.
    this.m_menuEventDispatcher.SpawnEvent(n"OnNewGame");
}

/**
 * The character panel: who the server says you are, drawn on the main menu.
 *
 * Built in script rather than authored into an .inkwidget, the same way ChatController
 * builds its CHARACTER NAME label. That is the only route available here - the menu's own
 * assets are compiled, and adding to them is WolvenKit work rather than code.
 *
 * EVERY step is guarded and says what it could not find. A widget path that is wrong
 * produces nothing at all on screen, which is indistinguishable from the selector never
 * running, and that ambiguity has cost this project more time than any actual bug. If this
 * lands somewhere invisible the log still says it was built.
 *
 * Informational only. The interactive parts are menu ITEMS, which are the game's own
 * mechanism and work reliably; a hand-built clickable button would need its own input
 * handling and hover states to feel like it belonged.
 */
@addField(SingleplayerMenuGameController)
let m_mpPanel: wref<inkVerticalPanel>;

@addField(SingleplayerMenuGameController)
let m_mpDetail: wref<inkText>;

// First press of DELETE arms, second confirms. A character is hours of somebody's evening
// and the store keeps a retired copy, but neither is a reason to delete on one click.
@addField(SingleplayerMenuGameController)
let m_mpDeleteArmed: Bool;

// Cold-start guard. On the first launch after starting the game, the mod's
// NetworkWorldSystem can still be undefined when the main menu first populates, so the wrap
// falls through to the vanilla menu with no CONNECT and nothing ever rebuilds it (a relaunch
// "fixes" it because the system is up by then). Set while a poll is waiting for the system to
// come up, so only one poll is ever in flight across the many menu rebuilds.
@addField(SingleplayerMenuGameController)
let m_mpMenuReadyArmed: Bool;

@addMethod(SingleplayerMenuGameController)
public func MpBuildPanel() -> Void {
    if IsDefined(this.m_mpPanel) {
        return;
    }

    let root = this.GetRootCompoundWidget();
    if !IsDefined(root) {
        MpCsLog(s"no root widget to hang the character panel on");
        return;
    }

    let panel = new inkVerticalPanel();
    panel.SetName(n"mp_character_panel");
    panel.SetAnchor(inkEAnchor.TopRight);

    // Anchor point as well as anchor. SetAnchor alone puts the widget's own top-LEFT
    // corner at the screen's top-right, so a fit-to-content panel grows off the edge and
    // only its first characters stay visible - which is exactly what it did. (1,0) means
    // "line up MY top-right with that corner", so it grows inwards instead.
    panel.SetAnchorPoint(1.0, 0.0);
    // 120 put this on top of the expansion logo - the panel's first line rendered straight
    // through "PHANTOM LIBERTY". 260 clears it on 1080p and above.
    panel.SetMargin(inkMargin(0.0, 260.0, 90.0, 0.0));
    panel.SetFitToContent(true);
    panel.SetHAlign(inkEHorizontalAlign.Right);
    panel.Reparent(root);

    let detail = new inkText();
    detail.SetName(n"mp_character_detail");
    detail.SetText("");
    detail.SetFontFamily("base\\gameplay\\gui\\fonts\\raj\\raj.inkfontfamily");
    detail.SetFontStyle(n"Regular");
    detail.SetFontSize(32);
    detail.SetHorizontalAlignment(textHorizontalAlignment.Right);
    detail.SetHAlign(inkEHorizontalAlign.Right);

    // The same yellow the game uses for prompts, so it reads as the game speaking.
    detail.SetTintColor(HDRColor(2.0, 1.75, 0.25, 1.0));
    detail.Reparent(panel);

    this.m_mpPanel = panel;
    this.m_mpDetail = detail;

    MpCsLog(s"status line built");
}

@addMethod(SingleplayerMenuGameController)
public func MpUpdatePanel() -> Void {
    /*
     * THE SELECTION SCREEN IS THE PANEL NOW.
     *
     * Every caller of this - the connect poll, the switch poll, the delete poll - means
     * "the server answered, show the answer". When the screen is up that means rebuilding
     * it against the roster that just landed, which is the whole reason it rebuilds
     * wholesale rather than mutating in place.
     *
     * The old top-right text panel is kept below only as the not-yet-connected status
     * line; once the screen is open it owns the display.
     */
    if this.m_csOpen {
        // THE SCREEN OWNS THE DISPLAY, so the status line gets out of its way rather than
        // leaving "signing in..." floating in the top-right corner of it. Clearing rather
        // than hiding: the panel is fit-to-content, so an empty text draws nothing, and the
        // next not-connected message puts it straight back with no visibility flag to get
        // wrong. The selector says everything from here on, on its own status line.
        if IsDefined(this.m_mpDetail) {
            this.m_mpDetail.SetText("");
        }

        this.MpCsOpen();
        return;
    }

    if !IsDefined(this.m_mpDetail) {
        return;
    }

    let network = GameInstance.GetNetworkWorldSystem();
    if !IsDefined(network) {
        return;
    }

    // A refusal outranks everything - it is the answer to the button they just pressed.
    let error = network.GetCharacterError();
    if NotEquals(error, "") {
        this.m_mpDetail.SetText(error);
        return;
    }

    if !network.IsCharacterStatusKnown() {
        this.m_mpDetail.SetText("signing in...");
        return;
    }

    /*
     * NOTHING TO SAY IS THE NORMAL STATE, and it says nothing.
     *
     * This used to draw the whole roster - four slot lines, a used/total count and a hint -
     * top-right, where it rendered straight through the expansion logo. That list is now
     * the MENU: one full-width item per slot, which is the game's own surface and is
     * clickable, focusable and controller-navigable, none of which a widget built at
     * runtime gets for free.
     *
     * Keeping a second copy beside the menu would be two places to read the same fact, and
     * the one on the right could not be pressed. So this is a status line now: blank unless
     * there is a refusal to show or an action in flight.
     */
    if !network.HasCharacter() {
        // The one state the rows cannot explain by themselves. Four EMPTY SLOT lines say
        // what is missing but not what to do about it, and NEW CHARACTER is destructive
        // enough that it should be named rather than guessed at.
        this.m_mpDetail.SetText("No character yet - NEW CHARACTER makes one.");
        return;
    }

    this.m_mpDetail.SetText("");
}



/*
 * Cold-start recovery: wait for the mod's NetworkWorldSystem to come up, then rebuild the
 * menu so CONNECT appears - without the player having to relaunch. See the Atlas issue
 * "on a cold start the main-menu injection is not ready, so CONNECT is missing".
 *
 * Bounded on purpose. A genuine vanilla launch - plain Cyberpunk, never through the launcher -
 * has NO NetworkWorldSystem at all, ever, so the poll must give up and leave the vanilla menu
 * exactly as it drew it. ~5s of ticks is far longer than the sub-second the system needs on a
 * real cold start and short enough not to churn a menu nobody is waiting on.
 *
 * Only rebuilds; it does not itself add anything. The rebuild re-runs PopulateMenuItemList,
 * which now sees a defined system and takes the mod branch - and does not re-arm, because the
 * arm condition is "undefined" and the system is no longer undefined.
 */
public class MpMenuReadyPoll extends DelayCallback {
    public let controller: wref<SingleplayerMenuGameController>;
    public let attempts: Int32;

    public func Call() -> Void {
        if !IsDefined(this.controller) {
            return;
        }

        let network = GameInstance.GetNetworkWorldSystem();
        if IsDefined(network) {
            this.controller.m_mpMenuReadyArmed = false;
            this.controller.MpRefreshMenu();
            return;
        }

        this.attempts += 1;

        if this.attempts >= 20 {
            this.controller.m_mpMenuReadyArmed = false;
            MpCsLog("cold-start: NetworkWorldSystem never came up - leaving the vanilla menu (not a mod client)");
            return;
        }

        let again = new MpMenuReadyPoll();
        again.controller = this.controller;
        again.attempts = this.attempts;
        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(again, 0.25, false);
    }
}

@addMethod(SingleplayerMenuGameController)
public func MpArmMenuReadyPoll() -> Void {
    // One poll at a time. PopulateMenuItemList runs on every menu rebuild, so without this
    // guard a cold start would spawn a fresh poll each rebuild until the system came up.
    if this.m_mpMenuReadyArmed {
        return;
    }
    this.m_mpMenuReadyArmed = true;

    let poll = new MpMenuReadyPoll();
    poll.controller = this;
    poll.attempts = 0;
    GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(poll, 0.25, false);
}

// ungated: this ADDS the MULTIPLAYER entry to the main menu, so it has to run before
// anybody is connected - a session gate here would remove the only way to start a session.
@wrapMethod(SingleplayerMenuGameController)
private func PopulateMenuItemList() -> Void {
    let network = GameInstance.GetNetworkWorldSystem();

    // Unconditional, so a first-launch log answers "did this wrap run at all". If this line is
    // ABSENT from a cold-launch log, the mod's scripts had not compiled when the menu first
    // drew - a load-order problem in the C++ layer, not here, and the poll below cannot help
    // (it lives in the same scripts that did not load). If the line is PRESENT with
    // defined=false, this is the cold-start timing case the poll below fixes.
    MpCsLog(s"PopulateMenuItemList - network defined=\(IsDefined(network))");

    /*
     * BUILD THE STATUS LINE. IT HAD NO CALLER AT ALL, so none of it has ever been on screen.
     *
     * MpBuildPanel is the only thing that assigns m_mpPanel and m_mpDetail, and nothing
     * called it - so m_mpDetail was permanently undefined and every message written against
     * it was unreachable behind its own IsDefined guard. Seven of them, all on the path a
     * returning player takes:
     *
     *   "signing in..."                                    the server was asked, no answer yet
     *   the server's own refusal sentence                  GetCharacterError, verbatim
     *   "Could not reach the server. Try again in a moment." CONNECT gave up
     *   "No character yet - NEW CHARACTER makes one."       an empty account
     *   "Press DELETE again to confirm" / "deleting..."     the trash can's two presses
     *
     * This is the root of Atlas a-refused-connect-at-the-main-menu-shows-the-player-nothing,
     * which filed it as INFERRED against the HUD popup and noted nobody had rendered it. The
     * HUD popup is a second problem; THIS is why the menu itself said nothing. zeldfep's
     * thirty-plus denied connects across four sessions were each reported as "connect does
     * nothing" because, as far as the screen was concerned, it did.
     *
     * Here because PopulateMenuItemList is the one wrap that runs on every menu rebuild, and
     * MpBuildPanel returns immediately once the panel exists, so calling it every time costs
     * a field read. A rebuild that happens before the root widget exists logs and leaves the
     * panel unbuilt, and the next rebuild makes it - so an early menu heals itself instead of
     * stranding the status line for the session.
     *
     * BELOW THE VANILLA GUARD, not above it. An empty text draws nothing, but the rule for a
     * plain Cyberpunk launch is "no trace of the mod on it" and a widget parented to the menu
     * root is a trace whether or not it has pixels in it. So the build sits after that branch
     * has returned, and only a launcher client ever gets one.
     */

    /*
     * NOT LAUNCHED THROUGH NIGHT CITY ONLINE: the mod is not here.
     *
     * Cam's rule, 2026-09-03 - a plain Cyberpunk launch must not be able to connect, play,
     * or create a character. The C++ half already honoured that (Core::Application::Update
     * returns early every frame without --online), but redscript is compiled into the game
     * and runs either way, so the menu was still offering to do all three against a client
     * that could do none of them.
     *
     * wrappedMethod() and nothing else: the vanilla menu, exactly as CDPR built it, with no
     * trace of the mod on it.
     */
    if !IsDefined(network) || !network.IsModEnabled() {
        // Cold start vs genuine vanilla: an UNDEFINED system might still be coming up (a
        // launcher client whose menu drew a beat early), so arm the recovery poll to rebuild
        // once it lands. A system that is defined but not mod-enabled is an honest vanilla
        // launch and will never change - no poll.
        if !IsDefined(network) {
            this.MpArmMenuReadyPoll();
        }
        wrappedMethod();
        return;
    }

    // A launcher client, so it gets a status line. See the banner at the top of this
    // function for what had never been on screen without this call.
    this.MpBuildPanel();

    /*
     * LAUNCHED THROUGH THE LAUNCHER: this is a multiplayer client, so the singleplayer
     * entries go.
     *
     * wrappedMethod() is deliberately NOT called. It is the only thing that adds Continue,
     * New Game and Load Game (singleplayerMenu.script:843), and on this server those are
     * three ways to end up playing somebody who is not your character - Continue and Load
     * Game open a local save directly, and New Game starts a story nobody here is in.
     *
     * Settings and Credits are re-added below by hand, because they are the game's and
     * removing them would be taking something away rather than replacing it. Their labels
     * and events are copied from the same shipped source, so they behave identically.
     *
     * NEW CHARACTER still runs the game's own New Game FLOW - it dispatches OnNewGame
     * directly - so removing the menu item costs nothing. The flow was never reached
     * through that button.
     */

    /*
     * CONNECT FIRST, THEN CHOOSE, THEN PLAY. Cam's flow, 2026-09-03.
     *
     * The old single MULTIPLAYER entry did all three at once: opened the connection, waited
     * for the roster, and loaded the world as whoever happened to be active. With one
     * character that is indistinguishable from correct. With four it means the selection
     * screen can never be reached, because the only entry that connects also leaves the menu.
     *
     * So the entry that connects STOPS at the roster, and playing is a second press against
     * a screen showing who you are about to be.
     *
     * NEW CHARACTER carries its warning IN THE LABEL. Making one replaces the character the
     * server holds - hours of somebody's evening - and "NEW CHARACTER" alone reads as ADDING
     * one, which is the misreading that costs people their character. By the time anything
     * in game could warn them, the replacement has happened. A confirmation dialog would be
     * better and needs an API this menu does not obviously have; a label that cannot be
     * misread works today and cannot fail to show.
     *
     * DELETE is a menu ITEM rather than a hand-built button, because menu items are the
     * game's own mechanism and are reliably clickable, focusable and controller-navigable -
     * none of which a widget built at runtime gets for free.
     */
    if IsDefined(network) {
        if network.IsCharacterStatusKnown() {
            /*
             * CONNECTED - so the SELECTION SCREEN opens, and the menu behind it shrinks to
             * the three verbs that act on whatever the screen has the caret on.
             *
             * zeldfep, 2026-09-07, on the row list that briefly stood in for this: "idc
             * about this row nonsense its old news". The rows were a misread of "just a
             * full line menu item after hitting connect" - he was describing the shape of
             * a row INSIDE the selector, not asking for the selector to be replaced by
             * menu entries. CharacterSelect.reds is the screen that was actually approved.
             *
             * The verbs stay as menu ITEMS rather than becoming buttons on the screen,
             * because menu items are focusable and controller-navigable and a runtime
             * widget is not. Choosing WHO is a click on a card; doing something to them is
             * the game's own list. The screen draws the verbs in the mockup's positions so
             * the composition still reads.
             */
            // Not if they backed out. PopulateMenuItemList runs on every menu rebuild,
            // including the one ESC itself triggers, so without this the screen reopens in
            // the same frame it closes and ESC looks broken.
            if !this.m_csDismissed {
                this.MpCsOpen();
            }

            /*
             * A WAY BACK TO THE SELECTOR. zeldfep, 2026-09-08: "esc worked but it removed
             * the connect button after and replaced it with Play".
             *
             * That was correct and incomplete. Backing out of the screen leaves the account
             * CONNECTED, so the menu draws its connected form - and CONNECT, the only entry
             * that reopens the selector, exists solely in the disconnected branch. Pressing
             * ESC therefore closed the screen for good until the game was restarted.
             *
             * Drawn only when the screen has actually been dismissed, so it never appears
             * next to a selector that is already on top of it.
             */
            if this.m_csDismissed {
                this.AddMenuItem("CHARACTER SELECT", n"OnMultiplayerCharacters");
            }

            this.AddMenuItem("PLAY", n"OnMultiplayerContinue");
            this.AddMenuItem("CREATE NEW CHARACTER", n"OnMultiplayerNewCharacter");

            // The trash can.
            //
            // Only offered while a character exists to delete - drawing it against an empty
            // account would be a button whose only possible outcome is a refusal.
            if network.HasCharacter() {
                this.AddMenuItem("[ TRASH ]  DELETE CHARACTER", n"OnMultiplayerDeleteCharacter");
            }
        } else {
            // NOT CONNECTED YET. Exactly one multiplayer entry, so there is no question
            // about which one starts things - and the selection screen is not on top of
            // it, because there is nothing yet to select between.
            this.MpCsClose();

            this.AddMenuItem("CONNECT", n"OnMultiplayerCharacters");

            // Creation stays reachable without a connection, because it runs the game's own
            // New Game flow and arms the join on the way through - somebody with no
            // character can still make one while the server is being slow.
            this.AddMenuItem("CREATE NEW CHARACTER", n"OnMultiplayerNewCharacter");
        }

        /*
         * Settings and Credits, put back by hand.
         *
         * wrappedMethod() is not called on this branch, and it is what normally adds these
         * along with Continue / New Game / Load Game. Dropping the first three is the point;
         * dropping these two would be taking away the game's own screens - and Settings in
         * particular is how somebody fixes their resolution or their controls, which they
         * need at least as much in multiplayer as out of it.
         *
         * Labels and events copied from the shipped source (singleplayer_menu.script:843),
         * so they resolve and behave exactly as the vanilla entries do.
         */
        this.AddMenuItem(GetLocalizedText("UI-Labels-Settings"), n"OnSwitchToSettings");
        this.AddMenuItem(GetLocalizedText("UI-Labels-Credits"), n"OnCreditsPicker");
    }

    // PopulateMenuItemList refreshes at its end, before our item existed. Without
    // refreshing again the entry is in the data but never drawn, which looks exactly
    // like the hook silently doing nothing.
    this.m_menuListController.Refresh();

    /*
     * HIDE AFTER THE REFRESH, NOT BEFORE.
     *
     * MpCsOpen hides the menu list, and this Refresh ran afterwards and put it straight
     * back - so the list has been visible under the selector the whole time. zeldfep's
     * screenshot shows LOAD CHARACTER, SETTINGS and EXIT reading through the panels, which
     * is exactly that.
     *
     * Same shape as the ESC bug: the thing worked and something later in the same frame
     * undid it. Ordering, not logic, for the third time today.
     */
    if this.m_csOpen {
        this.MpCsHideMenuList();
    }
}

// NOTE THE ref<>. The game's own source declares this as `data : PauseMenuListItemData`,
// and copying that signature across breaks the ENTIRE mod: redscript requires class types
// to be reached through ref or wref, and it aborts all compilation on one bad file. The
// game then starts with no scripts at all - no menu entry, no chat, no HUD - while looking
// like the mod simply did nothing. The .script dialect the game ships is not redscript.
// ungated: handles the click on our own MULTIPLAYER entry, which only exists before a
// session - gating it on a session would make the entry unclickable.
@wrapMethod(SingleplayerMenuGameController)
protected func HandleMenuItemActivate(data: ref<PauseMenuListItemData>) -> Bool {
    // Straight back in - no save picker.
    //
    // The most recent save is loaded purely as a vehicle to get into the world; the
    // server replaces the position on arrival with wherever you actually were. That is
    // what makes this "continue from the server" rather than "continue singleplayer".
    if Equals(data.eventName, n"OnMultiplayerContinue") {
        MpCsLog(s"MULTIPLAYER selected from the main menu");

        let network = GameInstance.GetNetworkWorldSystem();
        if !IsDefined(network) {
            MpCsLog(s"No NetworkWorldSystem in the menu - cannot arm the join");
            return true;
        }

        // THE CHARACTER SELECTOR IS ON (2026-08-26).
        //
        // Ask the server WHICH character this account owns before loading anything, then
        // route accordingly: play as it if there is one, run creation only if there is not.
        //
        // Why this had to change. The old path went straight to LoadLastCheckpoint, which
        // loads the player's last SINGLEPLAYER save purely as a vehicle into the world. For
        // someone who has never played singleplayer there is no save to load, so MULTIPLAYER
        // did nothing useful and the only entry that worked was MULTIPLAYER - NEW CHARACTER
        // - which is why players were creating a fresh character every session instead of
        // keeping the one they made. The server has known who they are the whole time; the
        // menu simply never asked.
        //
        // It was switched off in v0.3.92 for a good reason: it had never been exercised
        // live, and this is the one screen where being wrong means nobody can play at all.
        // That risk is now covered rather than avoided - MpSelectorPoll falls back to this
        // exact old behaviour if the server has not answered within 2.5 seconds, so a down
        // or slow server costs a short pause instead of a session.
        if !network.IsConnected() {
            network.ConnectFromMenu();
        }

        let poll = new MpSelectorPoll();
        poll.controller = this;
        poll.attempts = 0;
        poll.enterWhenKnown = true;

        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(poll, 0.25, false);
        return true;
    }

    // Real character creation, via the game's own New Game.
    //
    // This is the answer to something that looked unsolvable for most of a day: the
    // character creator cannot be opened mid-session, because the customization system is
    // native-only - verified against the 2.31 type hierarchy, which has no open event, no
    // mirror class and no creator controller. So it cannot be brought to the player.
    //
    // The player can be brought to IT. New Game runs the creator as part of its normal
    // flow, including body gender, which is the one thing no ripperdoc can change. Pick
    // Phantom Liberty's start on the way through and it lands post-Act-1 at level 15 -
    // the same state the shipped world templates were made from.
    //
    // The join is armed BEFORE the flow starts, on the game system that survives the load,
    // so the connection happens once there is a real world to arrive in. Same mechanism as
    // PLAY; only the route through the menus differs.
    // DELETE, in two presses.
    //
    // The store retires rather than destroys, and the server refuses outright while the
    // character is being played - but neither is a reason to delete on one click. The
    // first press arms and says so on the panel; the second sends it. Walking away from
    // the menu disarms, because the arm lives on the controller and the controller does
    // not survive leaving the screen.
    // "Show me my characters." Opens the connection so the server can say who this account
    // is, then polls until the roster lands and rebuilds the menu with the panel on it.
    //
    // A deliberate press rather than something the menu does by itself: connecting is not
    // free, and most visits to this screen are somebody loading a singleplayer save.
    if Equals(data.eventName, n"OnMultiplayerCharacters") {
        // Asking for the roster is asking for the screen, so this is what un-dismisses it.
        this.m_csDismissed = false;

        let network = GameInstance.GetNetworkWorldSystem();

        if !IsDefined(network) {
            return true;
        }

        if !network.IsConnected() {
            network.ConnectFromMenu();
        }

        let poll = new MpSelectorPoll();
        poll.controller = this;
        poll.attempts = 0;
        poll.enterWhenKnown = false;

        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(poll, 0.25, false);
        return true;
    }

    if Equals(data.eventName, n"OnMultiplayerDeleteCharacter") {
        let network = GameInstance.GetNetworkWorldSystem();

        if !IsDefined(network) || !network.IsConnected() {
            MpCsLog(s"delete pressed with no connection");
            return true;
        }

        if !this.m_mpDeleteArmed {
            this.m_mpDeleteArmed = true;

            if IsDefined(this.m_mpDetail) {
                this.m_mpDetail.SetText("Press DELETE again to confirm");
            }

            MpCsLog(s"delete armed - waiting for a second press");
            return true;
        }

        this.m_mpDeleteArmed = false;

        MpCsLog(s"delete confirmed - asking the server");
        network.DeleteCharacter();

        if IsDefined(this.m_mpDetail) {
            this.m_mpDetail.SetText("deleting...");
        }

        // The server answers with the list, which is what the panel redraws from. Polling
        // for it rather than assuming success: the delete can be refused, and a panel that
        // cleared itself optimistically would show NO CHARACTER for one that still exists.
        let poll = new MpDeletePoll();
        poll.controller = this;
        poll.attempts = 0;

        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(poll, 0.25, false);
        return true;
    }

    if Equals(data.eventName, n"OnMultiplayerNewCharacter") {
        MpCsLog(s"MULTIPLAYER - NEW CHARACTER selected from the main menu");


        let network = GameInstance.GetNetworkWorldSystem();
        if IsDefined(network) {
            // DELIBERATELY DOES NOT CONNECT HERE. RequestJoin only arms the join.
            //
            // Connecting at this point was tried on 2026-08-26 and reverted the same
            // session. Unlike MULTIPLAYER, which loads straight into the world, this branch
            // runs the game's ENTIRE character creator first - lifepath, appearance, the
            // Phantom Liberty start prompt. Being connected through all of that put a live
            // multiplayer session behind the creation UI: the player list drew on top of
            // the lifepath screens and the game froze on the Phantom Liberty prompt.
            //
            // The connection belongs after the creator, when a world exists to arrive in.
            network.RequestJoin();

            /*
             * POINT AT A FREE SLOT FIRST, so the character that comes out of the creator is
             * an ADDITION. zeldfep, 2026-09-07: "new character (replaces yours) should not
             * be a thing anymore".
             *
             * The server writes an appearance save into whichever slot the account is
             * pointed at, so aiming that pointer is the whole of it. Without this the
             * account stays pointed at the character in play and the creator's output lands
             * on top of them - which is exactly the "the new player deletes the new
             * character created" report.
             *
             * Only while connected, because SelectCharacterSlot is a request and there is
             * nothing to send it down otherwise. That case is a brand-new account making its
             * first character, where the server's own default of slot 0 is already right.
             *
             * A full account changes nothing and says so. Replacing somebody silently
             * because they have no room is the behaviour being removed, not a fallback.
             */
            if network.IsConnected() {
                /*
                 * THE SLOT YOU CLICKED IS THE SLOT YOU GET. zeldfep, 2026-09-08: "the main
                 * thing is 'empty slot' adds new character per slot".
                 *
                 * If the account is ALREADY pointed at an empty slot, leave it alone. That
                 * is the case where somebody clicked a specific empty card on the selector,
                 * and re-picking here would silently move their character to the lowest free
                 * slot instead - click slot 3 with slot 2 free and the character appears in
                 * slot 2, which is not what anybody asked for.
                 *
                 * Auto-picking still covers the other entry: pressing CREATE NEW CHARACTER
                 * from the menu without choosing a card first, where there is no intent to
                 * honour and the lowest free slot is the sensible answer.
                 */
                let current = this.MpCsCursorSlot();
                let free = this.MpCsRosterIndex(current) < 0 ? current : this.MpCsFirstFreeSlot();

                if free >= 0 {
                    MpCsLog(s"new character will be created in slot \(free + 1)");
                    network.SelectCharacterSlot(free);
                } else {
                    MpCsLog(s"every unlocked slot is full - creation not armed");
                    this.MpCsSay("Every slot you have is full. Delete one first.");
                    return true;
                }
            }

            // Arms the appearance capture. Without it the client only captures for a player
            // who has none, so somebody with an existing character went through the whole
            // creator and had the result silently discarded.
            network.MarkNewCharacter();
        } else {
            MpCsLog(s"No NetworkWorldSystem in the menu - cannot arm the join");
        }

        // Handed to the game's own New Game entry rather than starting one ourselves.
        // RequestNewGame does not exist on the requests handler - checked - and this is the
        // event the menu's own New Game item spawns, so it is the real flow with the real
        // lifepath and creator screens.
        this.m_menuEventDispatcher.SpawnEvent(n"OnNewGame");

        return true;
    }

    return wrappedMethod(data);
}
