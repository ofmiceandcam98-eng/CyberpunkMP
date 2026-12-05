module CyberpunkMP

import CyberpunkMP.World.*

/*
 * Quests do not intrude on a roleplay server.
 *
 * The world is the setting; the story is whatever the people in it decide to do. Being
 * pulled into Act 2 by a phone call from a fixer nobody in the session knows is the
 * opposite of that - it interrupts a scene players are running with a scene the game
 * wrote, and it does it to one person while everyone else stands there.
 *
 * WHAT THIS DOES AND DOES NOT DO
 *
 * It silences everything quests use to REACH a player: the "new quest" popup, objective
 * updates, and the incoming calls that start most gigs. It does not disable the quest
 * engine, and cannot from here - quest phase graphs are native, and the journal's own
 * ChangeEntryState is an imported function with no script body to wrap.
 *
 * So quests still technically progress in the background. Nothing announces them, nothing
 * tracks them on screen, and nobody is telephoned into one. For a server where players
 * write their own stories that is the whole of the problem; if the engine itself ever
 * needs stopping, that is native work and a different piece.
 *
 * Singleplayer is untouched. Every check here asks whether we are connected, per call, so
 * disconnecting gives the game back exactly as it was.
 */

// The "NEW QUEST" / quest-updated popup.
@wrapMethod(JournalNotificationQueue)
private final func PushQuestNotification(questEntry: wref<JournalQuest>, state: gameJournalEntryState) -> Void {
  if MpQuestsSilenced() {
    return;
  }

  wrappedMethod(questEntry, state);
}

// Objective updates - "objective completed", "new objective". Same reasoning: it is the
// game narrating a story at somebody in the middle of theirs.
@wrapMethod(JournalNotificationQueue)
private final func PushObjectiveQuestNotification(entry: wref<JournalEntry>) -> Void {
  if MpQuestsSilenced() {
    return;
  }

  wrappedMethod(entry);
}

/*
 * Incoming calls.
 *
 * This is the one that actually matters. Most gigs and main-story beats begin with the
 * phone ringing, and a call takes over the screen and the audio whether or not the player
 * wanted it. Suppressing the popup while still letting the call arrive would be worse than
 * doing nothing - the player would be in a conversation they could neither see nor end.
 *
 * Refused at SetCallInfo, before the controller is told who is calling, so the call is
 * never presented rather than being presented and then dismissed.
 */
@wrapMethod(IncomingCallLogicController)
public final func SetCallInfo(contactName: script_ref<String>, contactEntry: wref<JournalContact>, journalMgr: wref<JournalManager>, isRejectable: Bool) -> Void {
  /*
   * OUR OWN CALL GOES THROUGH. Everything else is still refused.
   *
   * MpPhoneCall.IsPresenting() is true only inside the blackboard write in Phone.reds, set
   * by our network handler and by nothing else in the mod or the game. A story call has no
   * way to turn it on, so this is not a heuristic about what a call LOOKS like - it is the
   * difference between a call we are making and a call somebody else is.
   *
   * That distinction is why player calls were not built by relaxing the gate below on
   * request.isPlayerTriggered. That field means "the player triggered this QUEST call" -
   * ringing a fixer back from the journal - and gating on it would let a whole class of
   * singleplayer story calls back in. See CallStore.h on the server for the full argument.
   */
  if MpQuestsSilenced() && !MpPhoneCall.Active() {
    return;
  }

  wrappedMethod(contactName, contactEntry, journalMgr, isRejectable);
}

/*
 * The phone itself. THIS is the one that actually stops calls.
 *
 * SetCallInfo above only refuses the incoming-call WIDGET. By the time it runs,
 * PhoneSystem.OnTriggerCall has already played 'ui_phone_incoming_call', written
 * PhoneCallInformation to the UI_ComDevice blackboard, and - for a player-triggered
 * call - asked PhoneManager for ApplyPhoneCallRestriction(true). So the call is live,
 * the player is restricted, and the only thing missing is the part that would have let
 * them see it. That is precisely the "in a conversation they can neither see nor end"
 * failure the comment above warns about, and it is why Cam still got the Songbird
 * prologue with that wrap already shipping.
 *
 * PhoneSystem.OnTriggerCall (phoneSystem.script:155) is the single entry point the quest
 * system uses to reach the phone. Its private TriggerCall - which is what sets the
 * blackboard, the talking state and the restriction - is called from nowhere else.
 * Refusing the request here means no sound, no blackboard entry, no restriction, no HUD:
 * the call never happens rather than happening invisibly.
 *
 * This is deliberately EVERY call, not just incoming ones. Player-initiated calls are
 * how gigs are accepted and how fixers are called back, which is the same singleplayer
 * story arriving by a different door. Nothing on the server needs the phone - chat is a
 * separate widget entirely, and the contacts list is already filtered by Phone.reds.
 *
 * Per-call connected check, like everything else here, so disconnecting restores the
 * phone completely.
 */
@wrapMethod(PhoneSystem)
private final func OnTriggerCall(request: ref<questTriggerCallRequest>) -> Void {
  if MpQuestsSilenced() {
    return;
  }

  wrappedMethod(request);
}

/*
 * Songbird, for characters whose save already has the prologue running.
 *
 * The clean start stops the story being CREATED, but it only governs character creation.
 * Anyone who made a character before it shipped is carrying a save with q301 live inside
 * it, and loading that save re-arms the hook however current their mod is. Cam, on a
 * friend's report: "make sure it never re-arms Songbird when playing through the launcher".
 *
 * Suppressing the call cannot fix it - PhoneSystem.OnTriggerCall above already stops every
 * call and the conversation still played, because the conversation is a scene the quest
 * drives. So this stops the quest reaching the scene at all.
 *
 * ep1\quest\holocalls\songbird\songbird_holocall.questphase gates EVERY variant of the
 * call - holo, audio, incoming, outgoing - behind a compound pause condition:
 *
 *     holo_<call>_activate  > 0
 *     holo_setup_active     < 1      <- this one
 *     holo_setup_started    < 1
 *
 * holo_setup_active appears in every one of those groups, so holding it at 1 is enough on
 * its own. It is CDPR's own "a holocall is being set up, do not start another" interlock;
 * we simply never let it clear. A pause condition is exactly the kind of thing a fact DOES
 * control - unlike q301_failed and friends, which the graph WRITES and does not read, and
 * which is why setting those changed nothing.
 *
 * The same flag gates all twenty-odd Phantom Liberty holocalls - Reed, Myers, Alex, Kurtz,
 * the courier spot - so this is also the "no NPC calls" the server wants, at the quest
 * level rather than as a UI suppression. Nothing in the shipped EP1 graphs clears it while
 * it holds: every setter sits behind the gate this closes, and the cleanup phases
 * (songbird_cleanup, holocall_cleanup_ep1) do not touch it.
 *
 * Set at CONNECT, which is earlier than the world facts the server sends - those arrive
 * with RestorePossessions, after the world exists, and the hook can fire before then.
 *
 * NOT reverted on disconnect, deliberately. SetFact writes into the save, so a revert
 * would only matter to somebody taking this character back to singleplayer - and leaving
 * a story call armed on the way out is the worse of the two mistakes.
 */
public func MpSilenceStoryHolocalls(network: ref<NetworkWorldSystem>) -> Void {
  let quests = GameInstance.GetQuestsSystem(GetGameInstance());

  if !IsDefined(quests) {
    network.ScriptLog("[Holocall] no quest system - story calls NOT silenced");
    return;
  }

  quests.SetFact(n"holo_setup_active", 1);

  // Read back rather than trusting the write - the whole point is that this one is load
  // bearing, and a fact that silently did not take would look exactly like a fixed bug
  // until somebody's phone rang.
  let held = quests.GetFact(n"holo_setup_active");

  network.ScriptLog(s"[Holocall] holo_setup_active = \(held) - Phantom Liberty holocalls held closed");
}

/**
 * Are we on a server right now?
 *
 * Asked per call rather than cached. Somebody can connect and disconnect inside one
 * session, and a cached answer would leave quests silenced in singleplayer afterwards -
 * taking the game away from somebody who is no longer on the server, which is worse than
 * the thing being fixed.
 *
 * False when the system is missing, so a failure here leaves the game behaving exactly as
 * it does without the mod.
 */
public static func MpQuestsSilenced() -> Bool {
  let network = GameInstance.GetNetworkWorldSystem();

  return IsDefined(network) && network.IsConnected();
}

/*
 * The male world template pays out a Phantom Liberty reward its own story already earned.
 *
 * zeldfep gained exactly 25,000 eddies in some sessions, standing at the spawn point with no
 * trade running (Atlas: zeldfep-gained-25000-eddies-with-no-trade-or-pickup-the-serv), and
 * the server stored it, because saves take the client's balance. test.115's journal log named
 * the payer on 2026-12-05: 9-47 ms before the money, the cfana phone conversation
 * q302_reward_oath_money_accepted fired. The shipped quest graph (q302.questphase) ends that
 * conversation in questGiveReward QuestRewards.q302_reward_oath_money_accepted, a 25000-eddy
 * currencyPackage (main_quests.tweak in the game's REDmod tweak sources).
 *
 * The template (ManualSave-122) was saved after q302 with that chain still waiting: 12 game
 * hours, then a side-content token, then 3 seconds. Every world load starts it again, which
 * is why it paid in some sessions and not others - the token is the variable part. No node in
 * the chain reads a fact we could set, so the reward itself is refused here, ONLY while
 * connected. Singleplayer still pays it. The texts still arrive online; they just pay nothing.
 *
 * DO NOT widen this into "no quest rewards online" without a decision. Players can earn money
 * on the server, and the map's money decree holds the client authoritative over its own
 * balance. This list is rewards the TEMPLATE carries, not rewards a player earns. The declined
 * twin pays 12000 from the same chain and is listed so a template that took the other answer
 * is covered too. A refreshed template would make both moot - parked behind
 * a-republished-world-template-never-reaches-a-player-who-alre on the Atlas.
 *
 * Wrapped at GiveReward because every script route lands here: the quest node sends a
 * RewardEvent, PlayerPuppet.OnRewardEvent calls GiveReward, and the overload without an
 * amount forwards to this one.
 */
@wrapMethod(RPGManager)
public final static func GiveReward(gi: GameInstance, rewardID: TweakDBID, amount: Int32, opt target: StatsObjectID, opt moneyMultiplier: Float) -> Void {
  let refused = MpTemplateRewardRefused(rewardID);

  if NotEquals(refused, "") && MpQuestsSilenced() {
    GameInstance.GetNetworkWorldSystem().ScriptLog(s"[Reward] refused the template's pending reward \(refused) - connected, so it pays nothing; singleplayer still pays it");
    return;
  }

  wrappedMethod(gi, rewardID, amount, target, moneyMultiplier);
}

// A label for a reward the world template carries, or "" for every other reward. Labels,
// because TDBID.ToStringDEBUG returns "" on a release build.
public func MpTemplateRewardRefused(rewardID: TweakDBID) -> String {
  if rewardID == t"QuestRewards.q302_reward_oath_money_accepted" {
    return "q302_reward_oath_money_accepted (25000 eddies)";
  }
  if rewardID == t"QuestRewards.q302_reward_oath_money_declined" {
    return "q302_reward_oath_money_declined (12000 eddies)";
  }
  return "";
}
