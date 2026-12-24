module CyberpunkMP

import CyberpunkMP.World.*

/**
 * Reads what the player is carrying and hands it to the server.
 *
 * Identity was already server-owned - name, face, body, progression. Possessions were not,
 * and that is the half that decides whether a character really belongs to the server.
 * Everything a player carried came off their own disk: their guns, their eddies, their
 * cyberware. Two people with the same character name walked around with whatever their
 * singleplayer file happened to contain, and nothing the server knew could contradict it.
 *
 * WHY THE READING HAPPENS HERE
 *
 * The item API is script-side - GetItemList, GetItemQuantity, GiveItemByTDBID are all
 * declared on TransactionSystem in the game's own scripts. C++ can reach them only through
 * RTTI, by hand, with no compiler checking any of it. Doing it here means the game's own
 * type system verifies every call, and the only thing crossing into native is a pair of
 * numbers at a time.
 *
 * WHAT IS DELIBERATELY NOT SENT
 *
 * Equipped clothing is already synchronised by the appearance path, and money is kept
 * separate because the game models it as an item and a balance is not a stack - counting
 * it as one is how somebody duplicates eddies.
 */
// Lives on the body on purpose: a new world means a new body, which is what resets it.
@addField(PlayerPuppet)
public let m_mpMoneyRestored: Bool;

// The moment money arrives. The save reads the balance every 90 seconds, which can say that
// 25,000 eddies appeared and cannot say when, and it happened twice to zeldfep on 2026-11-10
// with nothing in the log to explain it. Costs a comparison per item added.
@wrapMethod(PlayerPuppet)
protected cb func OnItemAddedToInventory(evt: ref<ItemAddedEvent>) -> Bool {
    if ItemID.GetTDBID(evt.itemID) == ItemID.GetTDBID(MarketSystem.Money()) {
        let network = GameInstance.GetNetworkWorldSystem();

        if IsDefined(network) {
            let where = this.GetWorldPosition();

            network.ScriptLog(s"[MONEY] 0 added: event says \(evt.currentQuantity), silent \(evt.flaggedAsSilent), holding \(GameInstance.GetTransactionSystem(this.GetGame()).GetItemQuantity(this, MarketSystem.Money())), at \(where.X), \(where.Y), \(where.Z)");

            // What the journal did just before - which quest, objective or message paid it.
            if IsDefined(this.m_mpJournalLog) {
                this.m_mpJournalLog.Replay(network);
            } else {
                network.ScriptLog("[QuestLog] no journal log on this body - nothing to replay");
            }
        }
    }

    return wrappedMethod(evt);
}

// 0 not decided yet, 1 the perk restore landed, 2 it fell short. Also one per body.
@addField(PlayerPuppet)
public let m_mpPerkGuard: Int32;

public class MpInventory {

  /**
   * Everything the player is carrying, as TweakDBIDs and counts.
   *
   * Returns false when it could not read - a missing player or transaction system - and
   * the caller must then send nothing rather than sending an empty list. Empty means
   * "owns nothing" to the server, and telling it that because a lookup failed would empty
   * somebody's pockets on their next login.
   */
  public static func Capture(network: ref<NetworkWorldSystem>) -> Bool {
    let game = GetGameInstance();
    let player = GetPlayer(game);

    if !IsDefined(player) || !IsDefined(network) {
      return false;
    }

    let transaction = GameInstance.GetTransactionSystem(game);
    if !IsDefined(transaction) {
      network.ScriptLog("capture: no transaction system - sending nothing");
      return false;
    }

    let items: array<wref<gameItemData>>;
    if !transaction.GetItemList(player, items) {
      network.ScriptLog("capture: could not read the inventory");
      return false;
    }

    network.BeginInventoryCapture();

    let money = transaction.GetItemQuantity(player, MarketSystem.Money());
    let counted = 0;

    // [MONEY] boundary 1 of 4: what the game says this player is holding, right now.
    //
    // The money-persistence bug has survived three rounds of reasoning from logs and it is
    // not going to be solved by a fourth. Every capture across four sessions read exactly
    // 20000 - which is both "money is pinned" and "he only ever had the starter kit", and
    // nothing recorded so far can tell those apart.
    //
    // So each boundary now says what it saw, and the WHICH-PLAYER question is answered
    // rather than assumed: if the entity being read is not the entity being played, then
    // eddies picked up in the world land on one and the capture reads the other, and every
    // figure downstream is honestly reported and about the wrong body. That would also
    // explain why the number never moves rather than moving late.
    //
    // Trace the four together. If boundary 1 already reads 20000 after a pickup, the loss is
    // upstream of the mod entirely and the entity id says whether we are even looking at the
    // right player. If it reads 20084 and the stored figure is 20000, it is ours.
    network.ScriptLog(s"[MONEY] 1 capture: GetItemQuantity=\(money) on entity \(EntityID.GetHash(player.GetEntityID()))");

    // Written with nested ifs rather than `continue`, which redscript does not support in
    // a for-loop - it fails with UNRESOLVED_REF, which reads like a missing symbol rather
    // than an unsupported keyword.
    let moneyId = ItemID.GetTDBID(MarketSystem.Money());

    for item in items {
      if IsDefined(item) {
        let id = item.GetID();
        let tdbid = ItemID.GetTDBID(id);

        // Money is read separately above. Left in here it would be stored twice - once as
        // a balance and once as a stack of eddies - and restored twice with it.
        if tdbid != moneyId {
          let quantity = transaction.GetItemQuantity(player, id);

          if quantity > 0 {
            network.AddInventoryItem(TDBID.ToNumber(tdbid), Cast<Uint32>(quantity));
            counted += 1;
          }
        }
      }
    }

    // Skills, street cred and level.
    //
    // All three are gamedataProficiencyType entries, so one loop covers what would
    // otherwise be three separate features. Walked by index up to Count rather than by a
    // hand-written list, so a proficiency added in a game patch is picked up without
    // anybody remembering to add it here.
    let development = PlayerDevelopmentSystem.GetData(player);

    if IsDefined(development) {
      let profType = 0;

      while profType < EnumInt(gamedataProficiencyType.Count) {
        let level = development.GetProficiencyLevel(IntEnum<gamedataProficiencyType>(profType));

        if level > 0 {
          network.AddProficiency(Cast<Uint32>(profType), level);
        }

        profType += 1;
      }
    } else {
      network.ScriptLog("capture: no development data - skills not captured");
    }

    // Attributes: the five that everything else is built on.
    //
    // Walked as an explicit list rather than by enum index. gamedataStatType holds
    // hundreds of entries - every stat in the game - and only these five are attributes;
    // sweeping the whole enum would store armour and carry-capacity as if a player had
    // chosen them.
    if IsDefined(development) {
      let attrs = [gamedataStatType.Strength, gamedataStatType.Reflexes,
                   gamedataStatType.TechnicalAbility, gamedataStatType.Intelligence,
                   gamedataStatType.Cool];

      for attr in attrs {
        let value = development.GetAttributeValue(attr);
        network.AddAttribute(Cast<Uint32>(EnumInt(attr)), Cast<Int32>(value));
      }

      // Perks. Stored now, handed back later - see Restore.
      //
      // A RESTORE THAT FELL SHORT DOES NOT BECOME THE RECORD. Buying a build back costs perk
      // points, and a world template at a lower level cannot afford it: 35 asked for on the
      // level 18 male template, 19 landed, and the next save replaced the 35 with the 19.
      if MpInventory.PerksFellShort(network, player, development) {
        let stored: Uint32 = 0u;

        while stored < network.GetRestorePerkCount() {
          network.AddPerk(network.GetRestorePerkType(stored), network.GetRestorePerkLevel(stored));
          stored += 1u;
        }
      } else {
        let perkType = 0;

        while perkType < EnumInt(gamedataNewPerkType.Count) {
          let level = development.IsNewPerkBought(IntEnum<gamedataNewPerkType>(perkType));

          if level > 0 {
            network.AddPerk(Cast<Uint32>(perkType), level);
          }

          perkType += 1;
        }
      }
    }

    MpVehicles.Capture(network);

    // Where they are standing, for the roster's "last seen". The same system the police
    // radio asks - the district stack the game maintains as the player moves. Read by
    // direct call rather than off the UI_Map blackboard, which is only written when a
    // district CHANGES and so can be stale on the first save after a load.
    let prevention = GameInstance.GetScriptableSystemsContainer(game)
        .Get(n"PreventionSystem") as PreventionSystem;

    if IsDefined(prevention) {
      let district = prevention.GetCurrentDistrict();

      if IsDefined(district) {
        let record = district.GetDistrictRecord();

        if IsDefined(record) {
          // The map's own display name, resolved to the player's language; the enum name
          // (a String on District_Record, unlike most records) is the fallback so a
          // missing localisation still says something readable.
          let location = GetLocalizedText(record.LocalizedName());

          if StrLen(location) == 0 {
            location = record.EnumName();
          }

          if StrLen(location) > 0 {
            network.ReportLocation(location);
          }
        }
      }
    }

    network.EndInventoryCapture(Cast<Int64>(money));

    // Counted separately and only for the log.
    //
    // Cyberware is not a separate system - it is ordinary items carrying the 'Cyberware'
    // tag, which is how the game itself finds it (player.script reads it with
    // GetItemListByTag). So GetItemList above already returns it and it is already being
    // stored. Reporting the number proves that rather than assuming it, because "is
    // cyberware included" is exactly the sort of thing that reads as obviously-yes and
    // turns out to be no.
    //
    // Worth being precise about what this does and does not buy: the chrome is STORED and
    // will be given back, but given back into the inventory, not re-installed into its
    // slots. Installing is the equipment system's job and is a separate piece of work.
    let chrome: array<wref<gameItemData>>;
    transaction.GetItemListByTag(player, n"Cyberware", chrome);

    // The lifepath, read here because this already runs on every save and needs no new
    // hook of its own.
    //
    // PlayerDevelopmentSystem.GetLifePath(owner) is the game's own accessor - see
    // tools/redmod/scripts/cyberpunk/systems/playerDevelopmentSystem.script - and it
    // returns gamedataLifePath { Corporate, Nomad, StreetKid, Count, Invalid }. Note the
    // order: Nomad is 1 and StreetKid is 2, and the game says Corporate, not Corpo. The
    // raw enum value goes over the wire so the server maps it once and nobody translates
    // a name back and forth.
    //
    // If the system is missing the call is simply skipped, which leaves the native at its
    // unknown sentinel and grants no kit - better than sending a plausible wrong number.
    let devSystem = GameInstance.GetScriptableSystemsContainer(GetGameInstance())
        .Get(n"PlayerDevelopmentSystem") as PlayerDevelopmentSystem;

    if IsDefined(devSystem) {
        let lifePath = devSystem.GetLifePath(player);

        /*
         * ONLY A REAL LIFEPATH IS REPORTED.
         *
         * The FIRST save out of the creator reads gamedataLifePath::Invalid, because
         * PlayerDevelopmentSystem has not been populated at that instant - measured
         * 2026-09-14, where it arrived at the server as 4294967295 and the starter kit was
         * skipped for that save. It self-heals on the next one, so the cost is a briefly
         * unarmed character and an alarming "unsupported lifepath" line in the log.
         *
         * Sending it is worse than saying nothing, and not only cosmetically: 4294967295 is
         * bit-for-bit the native's kLifepathUnknown sentinel, so "the creator answered
         * Invalid" and "script never reported one" arrive identical. Skipping keeps the two
         * apart and leaves any value already captured alone - BeginInventoryCapture
         * deliberately does not clear the lifepath, so a good one survives a later save
         * that happens to read Invalid.
         *
         * Compared against the enum MEMBERS rather than a numeric range: Invalid reaches
         * script as -1 while the declaration lists it last, so a range check would be
         * reasoning about an encoding nobody promised.
         */
        let real = Equals(lifePath, gamedataLifePath.Corporate)
                || Equals(lifePath, gamedataLifePath.Nomad)
                || Equals(lifePath, gamedataLifePath.StreetKid);

        if real {
            network.SetLifepath(Cast<Uint32>(EnumInt(lifePath)));
            network.ScriptLog(s"capture: lifepath \(EnumInt(lifePath))");
        } else {
            network.ScriptLog(s"capture: lifepath not chosen yet (\(EnumInt(lifePath))) - not reported, so a good one is not overwritten");
        }
    } else {
        network.ScriptLog("capture: PlayerDevelopmentSystem missing - no lifepath reported");
    }

    network.ScriptLog(s"capture DONE: \(counted) stack(s), \(ArraySize(chrome)) cyberware, \(money) eddies");

    // Say so on screen.
    //
    // The autosave has been running every ninety seconds and telling nobody. The chat
    // message was removed on purpose - it was noise - but nothing replaced it, so a working
    // save and a broken one looked identical from the player's side, and the save got
    // reported as broken while the log showed sixteen of them ninety seconds apart.
    //
    // Shown from here rather than from the C++ timer because this function already runs on
    // every save, automatic or not. Doing it in script needs no new native, and a native
    // declared on one side and not the other takes the whole mod down - which has already
    // happened once.
    MpShowSaved();

    return true;
  }

  /**
   * Puts back what the server says this character owns.
   *
   * Called on spawn, and only when the server actually has a record - see has_possessions
   * on the spawn response. A character created before any of this existed has an empty
   * record, and applying it would take everything they own.
   *
   * Additive rather than replacing. Clearing the inventory first is the "correct" version
   * and it is not worth the risk yet: RemoveItem on the wrong thing destroys somebody's
   * gear with no undo, and until the capture side has been watched for a while, the
   * failure mode of giving too much is far kinder than the failure mode of deleting.
   */
  public static func Restore(network: ref<NetworkWorldSystem>) -> Void {
    let game = GetGameInstance();
    let player = GetPlayer(game);

    // Both of these used to return in silence, which is how a restore that never ran
    // looked identical to one that had nothing to do.
    if !IsDefined(player) {
      network.ScriptLog("restore: no player");
      return;
    }

    if !IsDefined(network) {
      FTLogError(s"[MpInventory] restore asked for with no network system");
      return;
    }

    let transaction = GameInstance.GetTransactionSystem(game);
    if !IsDefined(transaction) {
      network.ScriptLog("restore: no transaction system");
      return;
    }

    // What the player already holds, read ONCE and indexed by TweakDBID.
    //
    // GetItemQuantity takes an ItemID and there is no way to build one from a TweakDBID,
    // so the only way to answer "how many of this do they have" is to enumerate what is
    // there and look it up. Read once rather than per stack: 124 stacks against 124 held
    // items is fifteen thousand comparisons either way, but one enumeration instead of
    // 124 of them.
    let heldIds: array<Uint64>;
    let heldCounts: array<Int32>;

    let existing: array<wref<gameItemData>>;
    transaction.GetItemList(player, existing);

    for item in existing {
      if IsDefined(item) {
        ArrayPush(heldIds, TDBID.ToNumber(ItemID.GetTDBID(item.GetID())));
        ArrayPush(heldCounts, transaction.GetItemQuantity(player, item.GetID()));
      }
    }

    let count = network.GetRestoreCount();
    let restored = 0;
    let index: Uint32 = 0u;

    while index < count {
      // Rebuilt in native: TDBID has ToNumber and no inverse.
      let tdbid = network.TdbidFromNumber(network.GetRestoreId(index));
      let quantity = network.GetRestoreQuantity(index);

      if TDBID.IsValid(tdbid) && quantity > 0u {
        // Give the DIFFERENCE, never the total.
        //
        // Adding the stored amount to whatever is already held duplicates everything the
        // player still has - which is exactly what happened on 19 Aug: connecting from
        // inside the world (where the puppet already exists, so this actually ran) handed
        // back all 124 stacks on top of the 124 already there, and doubled the lot.
        //
        // Making it a difference also makes it idempotent, which matters more than the
        // duplication: this can now run twice, or run after a partial restore, and the
        // result is the same. The server's number is the answer rather than an increment.
        let want = Cast<Int32>(quantity);
        let have = MpInventory.HeldCount(heldIds, heldCounts, network.GetRestoreId(index));
        let owed = want - have;

        if owed > 0 {
          transaction.GiveItemByTDBID(player, tdbid, owed);
          restored += 1;
        }
      }

      index += 1u;
    }

    // Money, which the first version of this logged and never actually granted - the
    // figure appeared in the log and nothing reached the player, which reads exactly like
    // it worked.
    //
    // Granted as the difference, not the total. Money is an item the player already holds
    // some of, so giving the stored amount on top of what they have doubles it every
    // single spawn.
    let stored = network.GetRestoreMoney();
    let held = transaction.GetItemQuantity(player, MarketSystem.Money());
    let owed = stored - held;

    /*
     * Has this character ever been in the world before?
     *
     * Read off the ROSTER, which already carries spawned_before for every character and
     * marks the active one - so this needs no new native and no wire field. It is the
     * server's own answer, captured at sign-in, before this spawn: false on the very first
     * spawn of a character and true forever after.
     */
    // ASKED THREE WAYS, AND THE DEFAULT IS NOW THE SAFE ONE.
    //
    // This used to be: firstSpawn = true, then walk the roster and correct it from the
    // ACTIVE entry. Every way of finding no active entry - a roster that never arrived, a
    // list where the server flagged nobody active - therefore left firstSpawn TRUE and sent
    // the branch below into the one that TAKES MONEY OFF THE PLAYER. A missing answer chose
    // the destructive reading, which is backwards: Cam's rule is that what a player has must
    // never vanish, and any strip is one-shot at creation.
    //
    // HasCharacterSpawnedBefore() is the better source and was already exposed: the client
    // stores it at sign-in from the ACTIVE character summary (NetworkService, which falls
    // back to the first row when the server flags none), before the spawn request goes out.
    // So it is answered for a returning player whether or not the selector ever ran.
    //
    // The roster is kept as corroboration rather than the source - either saying "this
    // character has played before" is enough to protect the money.
    let spawnedBefore = network.HasCharacterSpawnedBefore();
    let rosterIndex = 0u;

    while rosterIndex < network.GetRosterCount() {
      if network.IsRosterActive(rosterIndex) && network.HasRosterSpawnedBefore(rosterIndex) {
        spawnedBefore = true;
      }

      rosterIndex += 1u;
    }

    /*
     * Stripping needs POSITIVE evidence that this is the creating spawn, not merely the
     * absence of evidence that it is not.
     *
     * ShouldEquipRestored() is true only for a starter-kit grant, which only a character
     * being created receives - it is the one unambiguous "this is creation" signal the
     * client has, and it is still set here because the kit block that clears it runs later
     * in this function.
     *
     * Otherwise: only when the server has actually told us who this character is
     * (IsCharacterStatusKnown) AND it says they have never spawned. Status unknown means
     * the client cannot tell a new character from one whose roster simply did not arrive,
     * and in that case it keeps the money.
     */
    let firstSpawn = network.ShouldEquipRestored()
                  || (network.IsCharacterStatusKnown() && !spawnedBefore);

    // [MONEY] boundary 4 of 4: what the restore is about to overwrite, and with what.
    // The INPUTS as well as the verdict. firstSpawn alone could not be argued with after
    // the fact, and it is the flag that decides whether money is taken.
    network.ScriptLog(s"[MONEY] 4 restore: holding \(held), server says \(stored), adjusting by \(owed), firstSpawn \(firstSpawn)" +
      s" (spawnedBefore \(spawnedBefore), statusKnown \(network.IsCharacterStatusKnown()), starterKit \(network.ShouldEquipRestored()), roster \(network.GetRosterCount()))");

    // What this pass EXPECTS to be holding when it is done, decided before it acts.
    //
    // Needed because the honest outcome is not always the server's figure: money the server
    // has not heard about yet is deliberately KEPT after the first spawn (below), so the
    // expected balance there is what the player already had. Without this the summary at the
    // end would report that correct case as a failure, and a summary that cries wolf is one
    // nobody reads - which is how the blind spot this fixes lasted three days.
    let expectedMoney = stored;
    let puppet = player as PlayerPuppet;

    if owed > 0 {
      transaction.GiveItem(player, MarketSystem.Money(), owed);
    } else {
      /*
       * MONEY IS ONLY EVER TAKEN AT CREATION. Cam's rule: what a player picks up must
       * never vanish, and any strip must be one-shot at creation.
       *
       * This line was the one place in the mod that could DESTROY money rather than merely
       * fail to record it. owed < 0 means the player is holding more than the server last
       * heard - and after creation that is the NORMAL state of anyone who has earned
       * anything, because the server's figure came from an earlier capture and everything
       * since is more recent. Confiscating the difference is precisely the shape of "I
       * found 84 eddies and they did not save": the money arrived, the capture had not run
       * yet, and the next spawn took it straight back off them.
       *
       * At creation it IS correct, and it is the only thing that strips the shared world
       * template's balance - MpSettleStarterLoadout deliberately never touches money,
       * because the restore was already doing it. So the removal stays, gated to the one
       * spawn where the template's contents are not the player's.
       *
       * NOTE this does not by itself make money persist. If the capture is reading a stale
       * or wrong figure, it is still stale - the boundaries above are still the way to find
       * that out. What it does is stop the bug being DESTRUCTIVE while that is settled: a
       * balance that fails to save can be repaired from the ledger, and eddies taken off a
       * player on every spawn cannot be noticed at all.
       */
      if owed < 0 {
        if firstSpawn {
          transaction.RemoveItem(player, MarketSystem.Money(), -owed);
          network.ScriptLog(s"[MONEY] 4 restore: first spawn, stripped \(-owed) template eddies");
        } else if !puppet.m_mpMoneyRestored {
          // The first restore on this body. Everyone spawns into the shared world template, so
          // what a brand-new body holds came from the world under it. Nothing can have been
          // earned yet. Keeping it as "earnings" handed returning players the template's 121994
          // on every session, and the next capture would have reported it as theirs (test.69).
          // A reconnect inside the same world keeps the same body, so real earnings still land
          // in the branch below.
          transaction.RemoveItem(player, MarketSystem.Money(), -owed);
          network.ScriptLog(s"[MONEY] 4 restore: first restore on this body, stripped \(-owed) eddies that came with the world");
        } else {
          // Kept on purpose, so the balance that SHOULD be there afterwards is the one the
          // player already had, not the server's older figure.
          expectedMoney = held;
          network.ScriptLog(s"[MONEY] 4 restore: KEPT \(-owed) eddies the server had not heard about yet");
        }
      }
    }

    // Set after the money is settled, so only a restore that reached this point counts.
    puppet.m_mpMoneyRestored = true;

    // Take back what the server does NOT say you own.
    //
    // This is what makes the restore AUTHORITATIVE instead of additive, and it is the half
    // that was missing. The loop above only ever hands items out, so anything the shared
    // world template happened to carry stayed with the player forever - every account
    // inherited the template's weapons, clothing, ammo and consumables, and the server's
    // "130 stacks" arrived as "0 stacks given" because the template had already supplied
    // them. The template is meant to be the technical shell the game boots into, not a
    // source of anybody's belongings.
    //
    // Money already worked this way (it gives OR removes the difference, just below), so
    // this brings items into line with the rule money has followed all along.
    //
    // GUARDED ON THE SERVER HAVING ANSWERED, not on the list being non-empty.
    //
    // The distinction matters and the first version got it wrong. Guarding on "the server
    // sent at least one item" protects against a failed read, but it also means a BRAND NEW
    // character - whose record is legitimately empty - keeps everything the template gave
    // them. That is precisely the player this whole change is for: a fresh character should
    // start with what they chose in creation and nothing else, not the template's weapons
    // and ammo.
    //
    // IsCharacterStatusKnown() answers the real question - did the server tell us who this
    // character is - and it is true for an empty inventory as readily as a full one. So a
    // fresh character is stripped to their own belongings, while a client that never heard
    // back still touches nothing.
    let removed = 0;

    // Set when the equipped half could not run at all - read again when the settlement is
    // armed, so the miss is retried rather than becoming permanent.
    let equipStripSkipped = false;

    if network.IsCharacterStatusKnown() {
      let moneyTdbid = ItemID.GetTDBID(MarketSystem.Money());

      // DECIDE FIRST, REMOVE AFTER. Never both in the same loop.
      //
      // `existing` holds wref<gameItemData> - weak references INTO the inventory. Calling
      // RemoveItem while walking them destroys the very objects being dereferenced, and
      // the next iteration reads freed memory. That crashed the game immediately after the
      // restore on 2026-08-26, with the log ending right after "restore DONE" and no TDR
      // to blame it on.
      //
      // The server already had this lesson written down - RemoveOwnedVehicles collects into
      // a vector before destroying, "destroying entities from inside the iteration would
      // invalidate it" - and this is the same mistake on the script side.
      // AND RE-READ THE LIST FIRST. The half the note above missed.
      //
      // `existing` was filled in at the top of this function, and by the time we get here
      // it is stale: the give pass above has called GiveItemByTDBID, and the money pass has
      // called GiveItem or RemoveItem on the eddies stack. Both mutate the very inventory
      // these weak references point into, so walking the old array afterwards dereferences
      // entries the item system has already moved or destroyed.
      //
      // Not deferring the removals - that part was right and stays. This is the earlier
      // mistake in the same function: deciding not to touch the list WHILE removing, but
      // still trusting a snapshot taken before two other passes rearranged it.
      //
      // It fits what the crashes actually show. The client dies two to four seconds after
      // "restore DONE" reading a tiny bogus pointer (0x11, 0x13) inside our own DLL, which
      // is freed-and-reused memory rather than a missing null check, and the 02:25 run went
      // through the money path - "money 300 -> 0" - so a mutation definitely happened
      // between the snapshot and this loop.
      let current: array<wref<gameItemData>>;
      transaction.GetItemList(player, current);

      // CYBERWARE IS STRIPPED TOO. A new character starts with none and earns it.
      //
      // Zeldfep's call on 27 August, and it overrides the previous reading of this. It had
      // briefly been kept, because stripping it coincided with Cam coming out of the
      // creator with no head and no arms - but that link was never actually confirmed, and
      // "you start with nothing and buy your own chrome" is the design decision, not an
      // inference for me to make.
      //
      // If the head and arms go missing again, this is the first suspect and the strip log
      // below is how to check it: it prints the equipment AREAS the removal touched, and
      // ArmsCW appearing there while the arms are gone would settle it. Do NOT quietly
      // re-protect cyberware to fix that - narrow it to the specific body-critical pieces
      // and say so, because "no cyberware at start" is a rule about the game, not a bug.
      let chrome: array<wref<gameItemData>>;
      transaction.GetItemListByTag(player, n"Cyberware", chrome);

      // Nothing is protected. Kept as an empty list rather than deleting the mechanism,
      // so re-protecting a specific piece later is one ArrayPush rather than a rewrite.
      let protectedIds: array<ItemID>;

      let doomedIds: array<ItemID>;
      let doomedCounts: array<Int32>;

      // What the strip actually takes, by equipment area.
      //
      // Names cannot be logged - TDBID.ToStringDEBUG returns empty strings on 2.31 - and
      // the raw ids are unreadable, but the equipment AREA is an enum and says plainly
      // whether something being removed belongs on the character rather than in a pocket.
      // Two guesses at what took the head and arms have already been wrong; this stops the
      // third from being a guess.
      let removedAreas: array<Int32>;

      for item in current {
        if IsDefined(item) {
          let heldId = item.GetID();
          let heldTdbid = ItemID.GetTDBID(heldId);

          // Nested rather than an early `continue` - redscript has no continue statement,
          // and using one fails the whole compilation with UNRESOLVED_REF, which takes
          // every script in the mod down with it rather than just this file.
          let isProtected = ArrayContains(protectedIds, heldId);

          // BODY SLOTS ARE NOT LOOT.
          //
          // The strip was taking whatever sat in the RightArm slot, which the area log
          // caught red-handed: "removed from equip areas: ... 33" with 33 = RightArm.
          // That is a body slot, not an inventory item and not cyberware - and it fits
          // exactly what Cam saw, arms gone and a pistol floating where his hands were.
          //
          // Deliberately NOT the cyberware areas. Zeldfep's rule stands: a new character
          // starts with no chrome, so ArmsCW, HandsCW, EyesCW, LegsCW and the rest are
          // still stripped. RightArm and LeftArm are separate equipment areas from those,
          // so protecting them hands nobody an implant.
          //
          // Head is NOT on this list on purpose. It holds headgear - hats and the like -
          // which is ordinary clothing and should be stripped, and the area log shows it
          // was never removed anyway, so whatever happened to the head is a different
          // question from whatever happened to the arms.
          let bodySlot = false;
          let itemRecord = RPGManager.GetItemRecord(heldId);
          if IsDefined(itemRecord) && IsDefined(itemRecord.EquipArea()) {
            let itemArea = itemRecord.EquipArea().Type();
            bodySlot = Equals(itemArea, gamedataEquipmentArea.RightArm)
                    || Equals(itemArea, gamedataEquipmentArea.LeftArm)
                    || Equals(itemArea, gamedataEquipmentArea.BaseFists);
          }

          // Money is settled separately below as a balance. Removing it here would fight
          // that and double-count the difference.
          if heldTdbid != moneyTdbid && !isProtected && !bodySlot {
            let owned = MpInventory.ServerWants(network, TDBID.ToNumber(heldTdbid));
            let excess = transaction.GetItemQuantity(player, heldId) - owned;

            if excess > 0 {
              ArrayPush(doomedIds, heldId);
              ArrayPush(doomedCounts, excess);

              let record = RPGManager.GetItemRecord(heldId);
              if IsDefined(record) && IsDefined(record.EquipArea()) {
                let area = EnumInt(record.EquipArea().Type());
                if !ArrayContains(removedAreas, area) {
                  ArrayPush(removedAreas, area);
                }
              }
            }
          }
        }
      }

      // The iteration is over; `existing` is no longer touched, so removing is safe.
      let doomed = 0;
      while doomed < ArraySize(doomedIds) {
        transaction.RemoveItem(player, doomedIds[doomed], doomedCounts[doomed]);
        removed += 1;
        doomed += 1;
      }

      let areaList = "";
      let a = 0;
      while a < ArraySize(removedAreas) {
        areaList += s"\(removedAreas[a]) ";
        a += 1;
      }

      network.ScriptLog(s"strip: body slots kept; \(ArraySize(chrome)) cyberware piece(s) present, \(ArraySize(protectedIds)) kept; removed from equip areas: \(areaList)");

      // NOW THE EQUIPPED HALF. Everything above only touched the backpack.
      //
      // GetItemList enumerates carried items. Equipped weapons and INSTALLED cyberware
      // live in equipment slots and are invisible to it, which is why Cam finished a
      // "stripped" character still holding an assault rifle, a shotgun, an SMG and three
      // pieces of chrome - and why the log cheerfully reported "0 cyberware piece(s)
      // present" while he was wearing three. The strip was doing exactly what it was
      // written to do and only half of what it needed to.
      //
      // Read through the paperdoll, the same way AppearanceSystem.reds already reads what
      // a player is wearing, then unequip before removing: RemoveItem on something still
      // in a slot leaves the slot pointing at an item that no longer exists.
      // The pass itself is StripEquipped below, because the settlement has to be able to
      // run it a second time - see the skip case.
      let equippedStripped = MpInventory.StripEquipped(network, player, transaction);

      if equippedStripped >= 0 {
        network.ScriptLog(s"strip: \(equippedStripped) equipped item(s) removed from slots");
      } else {
        /*
         * THE SKIP IS NOW REMEMBERED, because it used to be permanent.
         *
         * Measured in zeldfep's 2026-09-14 log at 13:18:47, on a spawn right after a world
         * reload: "strip: no equipment system - equipped items left alone". The restore
         * carried on, the settlement armed and later marked the character INITIALIZED, and
         * nothing ever took the template's equipped gear off them - the one pass that could
         * have was skipped, and the flag that says "this character is done" does not care.
         *
         * So the settlement retries it. It already polls seconds later, waiting for the
         * engine's own grant, by which time the equipment system is up.
         */
        equipStripSkipped = true;
        network.ScriptLog("strip: no equipment system - equipped items left alone, the settlement will retry");
      }
    }

    // A starter kit is meant to be WORN.
    //
    // GiveItemByTDBID puts things in the inventory and stops, so a new character arrived
    // with the right clothes and gun in a bag and had to dress themselves first. Only the
    // kit does this - a returning player's restore must not re-equip a hundred items and
    // overwrite whatever they chose to wear.
    //
    // Same EquipRequest/QueueRequest shape as EquipCyberware below, which is how this
    // project already asks the equipment system for something.
    if network.ShouldEquipRestored() {
      let equipment = EquipmentSystem.GetInstance(player);
      if IsDefined(equipment) {
        let wearable: array<wref<gameItemData>>;
        transaction.GetItemList(player, wearable);

        let dressed = 0;
        for candidate in wearable {
          if IsDefined(candidate) {
            let candidateId = candidate.GetID();
            if MpInventory.ServerWants(network, TDBID.ToNumber(ItemID.GetTDBID(candidateId))) > 0 {
              let request = new EquipRequest();
              request.itemID = candidateId;
              request.owner = player;
              equipment.QueueRequest(request);
              dressed += 1;
            }
          }
        }

        network.ScriptLog(s"starter kit: queued \(dressed) item(s) to equip");
      } else {
        network.ScriptLog("starter kit: no equipment system - items left in the inventory");
      }

      // Arm the one-shot settlement.
      //
      // HERE and nowhere else. ShouldEquipRestored() is true only for a starter kit, which
      // means only for a character being created - so this cannot arm on a reconnect, on an
      // ordinary restore, or on an admin grant. That is the whole safety property: a
      // cleanup that could arm twice would eventually delete something a player bought.
      //
      // The engine grants its own vanilla loadout up to a minute and a half after this
      // point (see MpStarterSettlement). Nothing here can see it yet, which is exactly why
      // the strip above keeps missing it.
      let settle = new MpStarterSettlement();
      let settleList: array<wref<gameItemData>>;
      transaction.GetItemList(player, settleList);
      settle.baseline = ArraySize(settleList);
      settle.stable = 0;
      settle.sawGrant = false;
      settle.attempts = 0;
      // Carried so the one pass that could not run gets a second chance before this
      // character is marked done forever.
      settle.equipStripPending = equipStripSkipped;
      GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(settle, 2.0, false);

      network.ScriptLog(s"settlement: armed, watching for the engine's starting loadout (baseline \(ArraySize(settleList)) stack(s))");

      network.ClearEquipRestored();
    }

    MpInventory.RestoreAttributes(network, player);
    MpInventory.RestorePerks(network, player);
    MpVehicles.Restore(network);
    MpInventory.EquipCyberware(network, player, transaction);
    MpInventory.RestoreWorn(network, player, transaction);

    /*
     * WHAT IT ACTUALLY DID - measured after the fact, not what it set out to do.
     *
     * This line used to read "money \(held) -> \(stored)", and both numbers were read
     * BEFORE anything was applied: `held` at the top, `stored` straight off the wire. So a
     * restore applied into a world that quietly refused it printed exactly what a working
     * one printed. That is the starter-kit money bug: the server granted 20000, this line
     * said 300 -> 20000, the player had 300, and the map recorded the grant as "fictional"
     * for three days. It was applied into a world that was not ready (the settle latch, see
     * NetworkWorldSystem.cpp), and no log could tell the two apart.
     *
     * So the balance and the stack count are READ AGAIN here, and the summary reports the
     * difference plus what was expected. A restore that changes nothing can no longer look
     * like one that worked.
     *
     * The caveat, stated rather than hidden: unequip is a QUEUED request, so items removed
     * from slots may still be counted here. The backpack, the strip and the money are all
     * immediate, which is where the bugs have been.
     */
    let moneyAfter = transaction.GetItemQuantity(player, MarketSystem.Money());

    let afterList: array<wref<gameItemData>>;
    transaction.GetItemList(player, afterList);

    let stacksBefore = ArraySize(existing);
    let stacksAfter = ArraySize(afterList);

    network.ScriptLog(s"restore DONE: \(restored) stack(s) given, \(removed) taken back, stacks \(stacksBefore) -> \(stacksAfter), money \(held) -> \(moneyAfter) (expected \(expectedMoney), server said \(stored))");

    if moneyAfter != expectedMoney {
      network.ScriptLog(s"restore MISMATCH: money should be \(expectedMoney) and is \(moneyAfter) - the adjustment did NOT land. The world was probably not ready to accept it; compare with [MONEY] 4 above.");
    }

    if count > 0u && restored == 0 && removed == 0 && moneyAfter == held {
      network.ScriptLog(s"restore NO-OP: the server listed \(count) stack(s) and nothing changed - neither given, taken nor money. Treat this as a FAILED restore, not a tidy one.");
    }
  }

  /**
   * Takes off everything EQUIPPED that the server does not say this character owns.
   *
   * Its own function because two callers need it: the restore, and the settlement when the
   * restore could not run it. GetItemList enumerates carried items only - equipped weapons
   * and installed cyberware live in slots and are invisible to it, which is why a
   * "stripped" character once finished holding an assault rifle, a shotgun, an SMG and
   * three pieces of chrome while the log reported no cyberware present.
   *
   * Returns the number of slots cleared, or -1 when the equipment system was not available
   * - a genuinely different answer from "nothing to remove", and the caller must be able to
   * tell them apart or a skipped pass reads as a clean one.
   */
  public static func StripEquipped(network: ref<NetworkWorldSystem>, player: ref<GameObject>,
                                   transaction: ref<TransactionSystem>) -> Int32 {
    let equipData = EquipmentSystem.GetData(player);
    let equipment = EquipmentSystem.GetInstance(player);

    if !IsDefined(equipData) || !IsDefined(equipment) {
      return -1;
    }

    // Read through the paperdoll, the same way AppearanceSystem.reds reads what a player is
    // wearing, then unequip BEFORE removing: RemoveItem on something still in a slot leaves
    // the slot pointing at an item that no longer exists.
    let areas: array<gamedataEquipmentArea> = [gamedataEquipmentArea.Outfit];
    let paperdoll: array<SEquipArea> = equipData.GetPaperDollEquipAreas();

    let p = 0;
    while p < ArraySize(paperdoll) {
      ArrayPush(areas, paperdoll[p].areaType);
      p += 1;
    }

    let stripped = 0;
    let q = 0;

    while q < ArraySize(areas) {
      let area = areas[q];

      // The body is not loot - same three slots the backpack pass protects. Taking what
      // sits in RightArm is what left Cam with no arms and a floating pistol.
      let isBody = Equals(area, gamedataEquipmentArea.RightArm)
                || Equals(area, gamedataEquipmentArea.LeftArm)
                || Equals(area, gamedataEquipmentArea.BaseFists);

      if !isBody {
        let equipped = equipData.GetVisualItemInSlot(area);
        let equippedTdbid = ItemID.GetTDBID(equipped);

        // ServerWants covers the starter kit, so the clothes and gun just handed over are
        // not stripped straight back off again.
        if TDBID.IsValid(equippedTdbid)
           && MpInventory.ServerWants(network, TDBID.ToNumber(equippedTdbid)) <= 0 {
          let unequip = new UnequipRequest();
          unequip.owner = player;
          unequip.areaType = area;
          unequip.slotIndex = 0;
          equipment.QueueRequest(unequip);

          let held = transaction.GetItemQuantity(player, equipped);
          if held > 0 {
            transaction.RemoveItem(player, equipped, held);
          }

          stripped += 1;
        }
      }

      q += 1;
    }

    return stripped;
  }

  /**
   * Puts the five attributes back to what the server holds.
   *
   * SetAttribute rather than BuyAttribute: this is restoring a build that was already
   * paid for, not spending points again. Buying would fail the moment the player had no
   * points left, which is exactly the case for anybody who had finished spending them.
   *
   * PERKS ARE DELIBERATELY NOT RESTORED HERE, only stored. Handing them back means
   * UnlockNewPerk and BuyNewPerk in dependency order while points allow - and getting
   * that order wrong does not fail cleanly, it rebuilds somebody's character wrongly and
   * then saves that as the truth. Storing them costs nothing and loses nothing; the
   * restore side is worth doing carefully, on its own, with a character nobody minds
   * breaking.
   */
  public static func RestoreAttributes(network: ref<NetworkWorldSystem>, player: ref<GameObject>) -> Void {
    let count = network.GetRestoreAttributeCount();

    if count == 0u {
      return;
    }

    let index: Uint32 = 0u;
    let applied = 0;

    while index < count {
      let request = new SetAttribute();
      request.Set(player, Cast<Float>(network.GetRestoreAttributeValue(index)),
                  IntEnum<gamedataStatType>(Cast<Int32>(network.GetRestoreAttributeType(index))));

      PlayerDevelopmentSystem.GetInstance(player).QueueRequest(request);

      applied += 1;
      index += 1u;
    }

    network.ScriptLog(s"restore: \(applied) attribute(s) set from the server");
  }

  /**
   * Buys back every perk the server holds.
   *
   * Attributes go first, deliberately - see the call order in Restore. A perk usually
   * requires an attribute level to be available at all, so buying perks before the
   * attributes are back means every gated one is refused. Restoring in the order the
   * player originally built in is the only order that works.
   *
   * UnlockNewPerk then BuyNewPerk, once per level. Unlock makes it available regardless of
   * whether the prerequisite tree is satisfied yet; Buy is what actually applies it, and a
   * multi-level perk needs buying once per level rather than being set to a level.
   *
   * Requests are queued, not executed - the development system processes them in order, so
   * this cannot check whether each one succeeded. That is the honest limit here: it asks
   * for the build back and does not verify it arrived. Worth watching the first few times
   * with a character nobody minds losing.
   */
  public static func RestorePerks(network: ref<NetworkWorldSystem>, player: ref<GameObject>) -> Void {
    let count = network.GetRestorePerkCount();

    // NOT `if count == 0 then return`. A character with no perks on record is the exact
    // case that needs the wipe most: a brand new player should face a BLANK perk tree and
    // spend their points on what they want, not inherit whatever build the shared template
    // was saved with. Returning early here left them with the template's perks and no way
    // to refund them.
    //
    // The wipe below runs whenever the server has answered; the buy-back loop after it
    // simply has nothing to do when the list is empty, which is the correct outcome.
    if !network.IsCharacterStatusKnown() {
      return;
    }

    let development = PlayerDevelopmentSystem.GetInstance(player);

    if !IsDefined(development) {
      network.ScriptLog("restore: no development system - perks not restored");
      return;
    }

    let index: Uint32 = 0u;
    let asked = 0;

    // Clear first, so what the server holds REPLACES what the save happened to carry.
    //
    // Two problems, one fix. The shared world template comes with its own perks, and
    // nothing took them away - so every account inherited them on top of their own. Worse,
    // the buy loop below starts at level 0 and buys `wanted` times no matter what the
    // player already has, so a perk the template had ALREADY bought got bought again: the
    // template did not merely persist, it compounded.
    //
    // RemoveAllPerks.Set(owner, unequip, free) - verified against
    // playerDevelopmentSystemRequests.script:150. Free, because this is a restore and not
    // a respec the player paid for; unequipping too, so perk-granted items go with it
    // rather than lingering as orphans.
    //
    // Guarded above on the server having ANSWERED, not on the list being non-empty - a
    // character with no perks on record is exactly the one who most needs the blank tree.
    let wipe = new RemoveAllPerks();
    wipe.Set(player, true, true);
    development.QueueRequest(wipe);

    while index < count {
      let perkType = IntEnum<gamedataNewPerkType>(Cast<Int32>(network.GetRestorePerkType(index)));
      let wanted = network.GetRestorePerkLevel(index);

      let unlock = new UnlockNewPerk();
      unlock.Set(player, perkType);
      development.QueueRequest(unlock);

      // Once per level. There is no "set to level N" request - the game models a perk as
      // something bought repeatedly, so restoring level three means asking three times.
      let level = 0;
      while level < wanted {
        let buy = new BuyNewPerk();
        buy.Set(player, perkType);
        development.QueueRequest(buy);
        level += 1;
      }

      asked += 1;
      index += 1u;
    }

    network.ScriptLog(s"restore: asked for \(asked) perk(s) back");
  }

  /**
   * Did the perk restore leave this body with less than the record asked for?
   *
   * Decided once, at the first capture after the restore, and then held for the session. Asked
   * at every capture it would treat a respec on a body that took the whole build as a failed
   * restore and undo it. The cost when it does fall short is that perks bought this session
   * are not saved, which is far better than losing the ones that were.
   */
  public static func PerksFellShort(network: ref<NetworkWorldSystem>, player: ref<PlayerPuppet>,
                                    development: ref<PlayerDevelopmentData>) -> Bool {
    if player.m_mpPerkGuard == 0 {
      let count = network.GetRestorePerkCount();
      let index: Uint32 = 0u;
      let short = 0;

      while index < count {
        let perkType = IntEnum<gamedataNewPerkType>(Cast<Int32>(network.GetRestorePerkType(index)));

        if development.IsNewPerkBought(perkType) < network.GetRestorePerkLevel(index) {
          short += 1;
        }

        index += 1u;
      }

      player.m_mpPerkGuard = short > 0 ? 2 : 1;

      if short > 0 {
        network.ScriptLog(s"capture: \(short) of \(count) restored perk(s) did not land on this body - the stored build is kept and perks bought this session are not saved");
      }
    }

    return player.m_mpPerkGuard == 2;
  }

  /** Is this item on the list of what the character was last wearing? */
  public static func WornOnRecord(network: ref<NetworkWorldSystem>, wanted: Uint64) -> Bool {
    let count = network.GetRestoreWornCount();
    let index: Uint32 = 0u;

    while index < count {
      if Equals(network.GetRestoreWornId(index), wanted) {
        return true;
      }

      index += 1u;
    }

    return false;
  }

  /**
   * Puts back on what this character was last wearing.
   *
   * Not the thing the starter-kit gate above refuses for a returning player, which is equipping
   * everything they own and overwriting what they chose. This is exactly what they chose, read
   * off the record, once per item however many copies are in the bag.
   */
  public static func RestoreWorn(network: ref<NetworkWorldSystem>, player: ref<GameObject>,
                                 transaction: ref<TransactionSystem>) -> Void {
    let count = network.GetRestoreWornCount();
    let equipment = EquipmentSystem.GetInstance(player);

    if count == 0u {
      network.ScriptLog("restore: nothing on record as worn");
    } else if !IsDefined(equipment) {
      network.ScriptLog("restore: no equipment system - worn items left in the inventory");
    } else {
      let carried: array<wref<gameItemData>>;
      let done: array<Uint64>;

      transaction.GetItemList(player, carried);

      for candidate in carried {
        if IsDefined(candidate) {
          let candidateId = candidate.GetID();
          let number = TDBID.ToNumber(ItemID.GetTDBID(candidateId));

          if MpInventory.WornOnRecord(network, number) && !ArrayContains(done, number) {
            let request = new EquipRequest();
            request.itemID = candidateId;
            request.owner = player;
            equipment.QueueRequest(request);
            ArrayPush(done, number);
          }
        }
      }

      network.ScriptLog(s"restore: queued \(ArraySize(done)) of \(count) worn item(s) to put back on");
    }

    network.MarkWornRestored();
  }

  /** How many of this TweakDBID the player already holds, from the snapshot above. */
  /**
   * How many of this item the SERVER says you own. Zero means it does not own it at all.
   *
   * The inverse of HeldCount, and the thing that makes the restore authoritative rather
   * than additive: without it the restore could only ever hand items OUT, so anything the
   * template save happened to include stayed forever. Same linear scan for the same
   * reason - the restore list is the server's whole inventory for this character, walked
   * once per held stack, which is the same order of comparisons the give loop already does.
   */
  public static func ServerWants(network: ref<NetworkWorldSystem>, wanted: Uint64) -> Int32 {
    let count = network.GetRestoreCount();
    let index: Uint32 = 0u;

    while index < count {
      if Equals(network.GetRestoreId(index), wanted) {
        return Cast<Int32>(network.GetRestoreQuantity(index));
      }

      index += 1u;
    }

    return 0;
  }

  /**
   * Moves a COMPLETED trade's items in this game - what this player gave goes, what they got
   * arrives.
   *
   * WHY THE CLIENT DOES THIS. The server already moved the items in its record (ApplyTrade),
   * but inventory is still taken FROM the client: every capture sends the whole inventory and
   * the server keeps it. Leave the game as it was and the giver's next capture puts the item
   * back in their record while the receiver's drops it - the trade reverses itself ninety
   * seconds later. Eddies already work this way (NotifyMoney, ApplyServerMoney); this is the
   * same correction for items, from the same server message that says the trade happened.
   *
   * Exactly once per trade: NetworkWorldSystem.TakeTradeCompletion is the latch. Running it
   * twice would hand over a second copy and take a second one.
   *
   * Given items are unequipped first, the strip code's rule: RemoveItem on something still in a
   * slot leaves the slot pointing at an item that no longer exists. Body slots are never
   * touched, and the panel never offers cyberware (MpTrNotTradeable) - taking chrome out of a
   * body is not what a trade means.
   */
  public static func ApplyTrade(network: ref<NetworkWorldSystem>) -> Void {
    let player = GetPlayer(GetGameInstance());
    let transaction = GameInstance.GetTransactionSystem(GetGameInstance());

    if !IsDefined(player) || !IsDefined(transaction) {
      network.ScriptLog("trade: cannot move the items - no player or transaction system. The next capture will undo this trade's items.");
      return;
    }

    let gave = 0;
    let missing = 0;
    let n = network.GetTradeItemCount(true);
    let i: Uint32 = 0u;

    while i < n {
      let id = network.GetTradeItemId(true, i);
      let quantity = Cast<Int32>(network.GetTradeItemQuantity(true, i));
      let tdbid = network.TdbidFromNumber(id);

      if TDBID.IsValid(tdbid) && quantity > 0 {
        MpInventory.UnequipIfWorn(player, tdbid);

        if transaction.RemoveItemByTDBID(player, tdbid, quantity, true) {
          gave += 1;
        } else {
          // The server's record said this player had it and the game does not. Said plainly:
          // it is the one way this can disagree, and the next capture settles it.
          missing += 1;
          network.ScriptLog(s"trade: could not take \(quantity) of \(id) out of the game - not held");
        }
      }

      i += 1u;
    }

    let got = 0;
    n = network.GetTradeItemCount(false);
    i = 0u;

    while i < n {
      let tdbid = network.TdbidFromNumber(network.GetTradeItemId(false, i));
      let quantity = Cast<Int32>(network.GetTradeItemQuantity(false, i));

      if TDBID.IsValid(tdbid) && quantity > 0 {
        transaction.GiveItemByTDBID(player, tdbid, quantity);
        got += 1;
      }

      i += 1u;
    }

    network.ScriptLog(s"trade: items moved - gave \(gave) stack(s), received \(got), \(missing) not found");
  }

  // Takes an item off if this player is wearing or wielding it - every slot of every area, not
  // just the first, so a weapon in a second holster counts. Body slots are never touched.
  public static func UnequipIfWorn(player: ref<GameObject>, tdbid: TweakDBID) -> Void {
    let equipData = EquipmentSystem.GetData(player);
    let equipment = EquipmentSystem.GetInstance(player);

    if !IsDefined(equipData) || !IsDefined(equipment) {
      return;
    }

    let paperdoll: array<SEquipArea> = equipData.GetPaperDollEquipAreas();
    let p = 0;

    while p < ArraySize(paperdoll) {
      let area = paperdoll[p].areaType;
      let isBody = Equals(area, gamedataEquipmentArea.RightArm)
                || Equals(area, gamedataEquipmentArea.LeftArm)
                || Equals(area, gamedataEquipmentArea.BaseFists);

      if !isBody {
        let slots = equipData.GetNumberOfSlots(area);
        let s = 0;

        while s < slots {
          let equipped = equipData.GetItemInEquipSlot(area, s);

          if ItemID.IsValid(equipped) && Equals(ItemID.GetTDBID(equipped), tdbid) {
            let unequip = new UnequipRequest();
            unequip.owner = player;
            unequip.areaType = area;
            unequip.slotIndex = s;
            equipment.QueueRequest(unequip);
          }

          s += 1;
        }
      }

      p += 1;
    }
  }

  public static func HeldCount(ids: array<Uint64>, counts: array<Int32>, wanted: Uint64) -> Int32 {
    let i = 0;

    while i < ArraySize(ids) {
      if Equals(ids[i], wanted) {
        return counts[i];
      }

      i += 1;
    }

    return 0;
  }

  /**
   * Puts every held piece of cyberware back into its slot.
   *
   * The equipment system decides which slot each piece belongs in - EquipRequest carries
   * an optional slotIndex and leaving it unset means "wherever this goes". That is what we
   * want: the server stores what you own, and the game decides where it fits, so a game
   * patch moving slots around costs nothing here.
   */
  public static func EquipCyberware(network: ref<NetworkWorldSystem>, player: ref<GameObject>, transaction: ref<TransactionSystem>) -> Void {
    let chrome: array<wref<gameItemData>>;
    transaction.GetItemListByTag(player, n"Cyberware", chrome);

    let equipment = EquipmentSystem.GetInstance(player);
    if !IsDefined(equipment) {
      network.ScriptLog("cyberware: no equipment system");
      return;
    }

    let slotted = 0;
    for item in chrome {
      if IsDefined(item) {
        let request = new EquipRequest();
        request.itemID = item.GetID();
        request.owner = player;

        equipment.QueueRequest(request);
        slotted += 1;
      }
    }

    network.ScriptLog(s"cyberware: queued \(slotted) piece(s) for installation");
  }
}

/** One item and how many of it. Mirrors ItemStack in the protocol. */
public struct MpItemStack {
  public let id: Uint64;
  public let quantity: Uint32;
}

/**
 * A brief on-screen confirmation that the character was saved.
 *
 * The same SimpleScreenMessage path Death.reds uses for FLATLINED - proven to work on 2.31,
 * which matters more here than finding something prettier.
 *
 * Short and quiet on purpose. This fires every ninety seconds for as long as somebody is
 * playing, so anything longer or louder becomes the thing they notice instead of the game.
 * Two seconds is enough to catch out of the corner of an eye and short enough to ignore.
 */
public func MpShowSaved() -> Void {
  let message: SimpleScreenMessage;
  message.isShown = true;
  message.duration = 2.0;
  message.message = "SAVED";

  GameInstance.GetBlackboardSystem(GetGameInstance())
    .Get(GetAllBlackboardDefs().UI_Notifications)
    .SetVariant(GetAllBlackboardDefs().UI_Notifications.WarningMessage, ToVariant(message), true);
}

/**
 * Removes the loadout the ENGINE hands a brand new character, once, and never again.
 *
 * The problem this exists for, measured on 2026-08-28:
 *
 *   04:51:08  strip: 0 cyberware present; starter kit: queued 5 item(s) to equip
 *   04:51:08  restore DONE: money 121994 -> 20000     <- correct: 5 items, no chrome
 *   04:52:36  capture DONE: 124 stack(s), 14 cyberware, 20000 eddies
 *
 * Our strip runs, the kit lands correctly, and then EIGHTY-EIGHT SECONDS LATER the game
 * grants its own vanilla Phantom Liberty starting loadout - three guns, fourteen pieces of
 * chrome, a wardrobe. The possessions autosave then captures that and writes it to the
 * server as the character's real inventory, which is why it survives every reconnect.
 *
 * The strip cannot catch it by running earlier or more often. It has to WAIT for it.
 *
 * WHY THIS IS ONE-SHOT, AND WHY THAT MATTERS MORE THAN THE FEATURE
 *
 * Cam's rule, verbatim: "make sure any new weapon, clothing, cyberware, money or any item a
 * person grabs or buys stays on them, it shouldnt disappear."
 *
 * So the obvious implementation - "remove anything the server does not know about" on a
 * timer, or on every inventory change, or on every reconnect - is FORBIDDEN. It would
 * delete the gun somebody just bought, every time, and it would look exactly like the
 * server eating their money. This runs during the creating session only, stops the moment
 * it has acted, and is never armed again for that character. After it, the server follows
 * the player; it never leads.
 *
 * WHY IT DETECTS RATHER THAN SLEEPS
 *
 * Eighty-eight seconds is an observation, not a contract - it is whatever that machine did
 * once. So this watches the stack count instead: it waits for the count to GROW past what
 * the kit left, then waits for it to stop moving, and only then acts. A slower machine gets
 * the same result, and a grant that never comes costs nothing but a few polls.
 */
public class MpStarterSettlement extends DelayCallback {
    // What the kit left behind. Growth past this is the engine's grant arriving.
    public let baseline: Int32;

    // Consecutive polls with no change. Two in a row means the grant has finished landing
    // rather than still being written.
    public let stable: Int32;

    public let sawGrant: Bool;

    // The restore could not run the equipped-slot strip - no equipment system at that
    // moment. Seen live 2026-09-14 13:18:47 after a world reload. Retried in Call() below,
    // because this character is about to be marked INITIALIZED and never cleaned again.
    public let equipStripPending: Bool;

    // Hard stop. Three minutes of polling, then give up quietly - an armed cleanup that
    // never fires is a bug; one that fires an hour into a session is a disaster.
    public let attempts: Int32;

    public func Call() -> Void {
        let network = GameInstance.GetNetworkWorldSystem();

        if !IsDefined(network) || !network.IsConnected() {
            return; // session gone - do not reschedule, do not clean
        }

        let player = GetPlayer(GetGameInstance());
        let transaction = GameInstance.GetTransactionSystem(GetGameInstance());

        if !IsDefined(player) || !IsDefined(transaction) {
            this.Reschedule();
            return;
        }

        let items: array<wref<gameItemData>>;
        transaction.GetItemList(player, items);
        let count = ArraySize(items);

        this.attempts += 1;

        if this.attempts > 90 {
            network.ScriptLog(s"settlement: gave up after \(this.attempts) polls - the engine never granted a starting loadout (count stayed \(count))");
            return;
        }

        if count > this.baseline {
            this.sawGrant = true;
        }

        // Still moving? Wait. The grant arrives over several frames and cleaning halfway
        // through would leave part of it behind for the autosave to store.
        if count != this.baseline {
            this.stable = 0;
            this.baseline = count;
            this.Reschedule();
            return;
        }

        this.stable += 1;

        if !this.sawGrant || this.stable < 2 {
            this.Reschedule();
            return;
        }

        /*
         * THE RETRY, before the character is marked done forever.
         *
         * If the restore could not reach the equipment system, the equipped half of the
         * strip never ran and the template's gear is still being worn. MpSettleStarterLoadout
         * below ends with "this character is now INITIALIZED and will never be cleaned
         * again", so this is the last moment anything can put that right.
         *
         * By now the systems are up: this callback has been polling for seconds, waiting for
         * the engine's own grant. Still reported either way - a retry that also fails is
         * something somebody needs to see, not swallow.
         */
        if this.equipStripPending {
            let again = MpInventory.StripEquipped(network, player, transaction);

            if again >= 0 {
                network.ScriptLog(s"settlement: equipped strip retried - \(again) slot(s) cleared that the restore could not reach");
            } else {
                network.ScriptLog("settlement: equipped strip retried and the equipment system is STILL missing - template gear may remain equipped on this character");
            }
        }

        MpSettleStarterLoadout(network, player, transaction);
    }

    private func Reschedule() -> Void {
        GameInstance.GetDelaySystem(GetGameInstance()).DelayCallback(this, 2.0, false);
    }
}

/**
 * The one cleanup. Called by MpStarterSettlement once the engine's grant has landed and
 * stopped moving; never called from anywhere else, and never twice.
 *
 * Removes exactly what the server does not know this character owns. At this instant the
 * server's record IS the starter kit, so that is a precise statement rather than a guess -
 * and it is only true for this moment, which is why nothing else may reuse it.
 *
 * Collect-then-remove, in two passes, for the reason the strip documents: RemoveItem
 * mutates the very list being walked, and destroying the objects being dereferenced
 * mid-iteration is how that goes wrong.
 */
public func MpSettleStarterLoadout(network: ref<NetworkWorldSystem>, player: ref<PlayerPuppet>, transaction: ref<TransactionSystem>) -> Void {
  let items: array<wref<gameItemData>>;
  transaction.GetItemList(player, items);

  let moneyTdbid = ItemID.GetTDBID(MarketSystem.Money());

  let doomedIds: array<ItemID>;
  let doomedCounts: array<Int32>;

  for item in items {
    if IsDefined(item) {
      let heldId = item.GetID();
      let heldTdbid = ItemID.GetTDBID(heldId);

      // Money is never taken here. The restore has already set the balance the server
      // wants, and removing eddies as "unrecognised" would read as the server robbing them.
      if heldTdbid != moneyTdbid {
        // Body slots stay. Arms and fists are the player's own limbs, not equipment - the
        // strip learned this the hard way when Cam ended up a floating torso with a pistol.
        let bodySlot = false;
        let itemRecord = RPGManager.GetItemRecord(heldId);
        if IsDefined(itemRecord) && IsDefined(itemRecord.EquipArea()) {
          let itemArea = itemRecord.EquipArea().Type();
          bodySlot = Equals(itemArea, gamedataEquipmentArea.RightArm)
                  || Equals(itemArea, gamedataEquipmentArea.LeftArm)
                  || Equals(itemArea, gamedataEquipmentArea.BaseFists);
        }

        if !bodySlot {
          let owned = MpInventory.ServerWants(network, TDBID.ToNumber(heldTdbid));
          let excess = transaction.GetItemQuantity(player, heldId) - owned;

          if excess > 0 {
            ArrayPush(doomedIds, heldId);
            ArrayPush(doomedCounts, excess);
          }
        }
      }
    }
  }

  let doomed = 0;
  let removed = 0;
  while doomed < ArraySize(doomedIds) {
    transaction.RemoveItem(player, doomedIds[doomed], doomedCounts[doomed]);
    removed += 1;
    doomed += 1;
  }

  // Chrome the engine installed with its loadout. Cam's rule is that nobody starts with
  // cyberware - "they have to get it on their own" - and the vanilla corpo start hands over
  // fourteen pieces.
  let chrome: array<wref<gameItemData>>;
  transaction.GetItemListByTag(player, n"Cyberware", chrome);

  let chromeIds: array<ItemID>;
  for piece in chrome {
    if IsDefined(piece) {
      let pieceId = piece.GetID();
      if MpInventory.ServerWants(network, TDBID.ToNumber(ItemID.GetTDBID(pieceId))) <= 0 {
        ArrayPush(chromeIds, pieceId);
      }
    }
  }

  let c = 0;
  let pulled = 0;
  while c < ArraySize(chromeIds) {
    transaction.RemoveItem(player, chromeIds[c], 1);
    pulled += 1;
    c += 1;
  }

  network.ScriptLog(s"settlement: removed \(removed) engine-granted stack(s) and \(pulled) cyberware piece(s) - this character is now INITIALIZED and will never be cleaned again");
}
