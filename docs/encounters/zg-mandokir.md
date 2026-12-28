# Bloodlord Mandokir and Ohgan (Zul'Gurub, map 309)

Status: **killed on 2026-12-28**, third pull (see Pulls). The server decisions below are open.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 11382 | Bloodlord Mandokir | 3 | 63 | 466,340 (3,331 x 140) | `boss_mandokir` | 0, all in the script | 127.7 x 21.25 = ~2,714 a swing before armour, every 2.5 s. Armour 3,625. Resists 15 in every school. Run speed 2.14 |
| 14988 | Ohgan | 3 | 60 | 91,560 (3,052 x 30) | `mob_ohgan` | 0, all in the script | 120.9 x 13.6 = ~1,644 a swing before armour, every 1.6 s. Armour 3,813 |
| 11391 | Vilebranch Speaker | 0 from patch 9 | 61 | 3,144 | EventAI | 113910: Demoralizing Shout 13730, Cleave 15663 | Killing him starts the encounter |
| 15117 | Chained Spirit | 0 | 60 | 3,052 | `mob_chained_spirit` | 0 | Friendly (faction 35). 19 of them, summoned on the pull |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_mandokir.cpp`. `TYPE_OHGAN` in `instance_zulgurub.cpp` records the raptor.
- Spawn: Mandokir guid 49286 at (-12167.8, -1927.3, 153.7), on the platform, respawn 259,200 s. Speaker guid 49288 at (-12196.3, -1948.4, 130.4), at the foot of the stairs, respawn 7,200 s. No `creature_linking` rows.
- **How it starts.** While the Speaker lives, Mandokir is pacified, unselectable and immune to players. When the Speaker dies those flags go, his home moves to (-12195, -1948, 130), and he runs there and attacks the first player he sees within 40 yards. There is no quiet moment between the two: **killing the Speaker is the pull.**
- Ohgan is summoned on Mandokir's first update in combat and attacks Mandokir's victim, so both arrive on the same person.
- **After a wipe** with the Speaker dead, Mandokir waits at the foot of the stairs and takes anyone he sees within 40 yards.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Era values are 10th percentile / median / 90th over 12 kills.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Threatening Gaze | 24314, 2 s cast, 6 s dummy aura, 100 yd, ignores line of sight | First at 33 s, then every 20 s. Random player except whoever is top of his threat list. When the aura ends the watched player is killed if their threat **on Mandokir** rose at all, or if they moved more than 2 yd | First 0.9 / 14.9 / 23 s, repeat 12.9 / 16.2 / 34 s. 62 gazes, 9 killed. Ten of the 62 moved 8 to 27 yd and seven of those lived. Players with one or two DoT ticks and no direct damage mostly lived; several who landed heals lived | wiki: "If the player takes any action while watched". Period comments: do nothing that creates threat; "You may move, you may jump" | **Server differs:** later and rarer, but it kills for moving and for any DoT, HoT or heal threat |
| Guillotine | 24315 charge, then 24316 | Killed outright (`DoKillUnit`) whatever the spell does. The victim's threat is first set to the main tank's plus 2,000 | 24316 lands as the aura ends, 3,594 to 5,824 after mitigation, sometimes fully avoided | wiki: ~15,000 physical | Server harsher |
| Charge | 24408, weapon damage +75, 2 s stun | First at 15 s, then every 30-35 s, on the **farthest** unit 8 to 40 yd off, pushed back 9 s by a Gaze. No threat change | First 20.6 / 40 / 71 s, repeat 32 / 40 / 55 s. In 11 of 18 charges the next swing landed on someone other than the tank | wiki: wipes his threat. Comments: "this charge reduces his aggro on the MT"; goes to the farthest | **Server easier:** no threat loss |
| Intimidating Shout | 19134, triggers 29544 (stun) on the target, fear and slow on enemies within 8 yd (radius index 14), 8 s | Once after each Charge, when he is within 4 yd of the charged player | 0 to 2 victims a kill | wiki: fears all nearby for 6 s | Matches |
| Whirlwind | 13736, triggers 15589 at 2 s: weapon damage +300, 8 yd | First at 20 s, then every 18 s, not during a Gaze | First 9 / 20.5 / 29 s, repeat 19 / 26 / 32 s. 4 to 9 players hit, ~1,450 each, 2,499 at most | wiki: ~2,500 in melee range | Matches, a little more often |
| Mortal Strike | 16856, weapon +200, healing -50%, 5 s | On his victim under 50% health, at most every 15 s | Repeat 21 / 26 / 45 s | wiki: 200% weapon damage | Matches |
| Overpower | 24407 | In the enum, never cast | 20 repeats seen, ~800 each | wiki: on each dodge | **Missing on the server** (easier) |
| Enrage | 24318: +50% damage, +65% attack speed, 90 s | When Ohgan dies while he fights | Two of 12 kills | wiki: the same numbers, 1.5 min | Matches |
| Level Up | 24312: +20% damage, +10% size, stacks | On **every** player kill, his or Ohgan's, plus one real level | Not in the logs | wiki: every 3 kills | **Server harsher** (one source) |
| Sunder Armor (Ohgan) | 24317: -1,000 armour, 20 stacks, 20 s | 5 s, then every 10-15 s | Repeat 6.5 / 9.7 / 19.5 s | wiki: the same | Matches |
| Thrash (Ohgan) | 3391: two extra attacks | Every 5-9 s | Repeat 13 / 17 / 29 s | wiki: 2 extra attacks | **Server harsher:** about twice as often |
| Execute (Ohgan) | 7160 | On his victim under 20% health, every 10 s | None seen | wiki lists it under Mandokir | Accepted |
| Chained Spirits | 24341, revive | The nearest free spirit walks to the corpse, waits 2.5 s and offers the resurrection. One use each | 0 to 6 a kill | wiki: back at full health and mana, a limited number | Matches |

**What "threat rose" covers on this server** (`CheckWatchedPlayer` compares his threat list, not actions): damage of any kind including DoT ticks (`Unit::DealDamage`), heals and HoT ticks through the healed player's attackers (`HostileRefManager::threatAssist`), non-mana energize ticks, and the flat threat of shouts and buffs (`Spell::HandleThreatSpells`). Mana ticks make none. Pets and totems hold threat of their own.

**A softness.** If the watched player dies during the Gaze, `m_uiWatchTarget` is not cleared until they are resurrected, and he casts no Gaze, Charge or Whirlwind until then.

Era fights used (all kills, 20-player):

| Report | Fight | Length | Deaths |
|---|---|---|---|
| F6YVr2cDtmjLzP1C | 33 | 116 s | 0 |
| fqYpB6mRHWNJFzw7 | 60 | 87 s | 0 |
| b7JF8fAndzVGWjQx | 40 | 137 s | 2 |
| d8LzxcPT1f6bnrGv | 20 | 160 s | 3 |
| RvyGcpb64gXF83Dq | 60 | 93 s | 2 |
| hgdn6k1LfQqMAZ9F | 16 | 102 s | 3 |
| 9K14XGVQhajydRv8 | 13 | 89 s | 0 |
| dfnX7Dq8RPpCcLgV | 12 | 107 s | 4 |
| 7W4VfZwamqjgAr3v | 103 | 92 s | 0 |
| Wk8FJTQ2hfBq6y3Z | 24 | 106 s | 2 |
| FkjRZy6GAc4gMXP3 | 40 | 107 s | 1 |
| BrkaP7whp1Q2GLN3 | 19 | 124 s | 0 |

No wipe was read: the rankings only list kills, and most older reports are archived.

Sources:

- https://warcraft.wiki.gg/wiki/Bloodlord_Mandokir_(Classic) -- abilities, both kill orders.
- https://www.wowhead.com/classic/npc=11382/bloodlord-mandokir -- comments from 2005-2006: Gaze rules, charge goes to the farthest, kill order, spirits.
- https://www.wowhead.com/classic/spell=24314/threatening-gaze -- 2 s cast, 6 s, 100 yd, ignores line of sight.
- DBM-Vanilla `VanillaZG/Bloodlord.lua` and BigWigs_Classic `ZulGurub_Classic/Mandokir.lua` -- neither has timers; DBM's Gaze warning is "stopcast", not "stop moving", and is read from his yell because that is 1.5 to 2 s ahead of the aura.

## Strategy

**Vanilla** raids split. Better geared ones held Ohgan on an off-tank and killed Mandokir first, so the Enrage never happened; weaker ones killed Ohgan at once, put every heal on the main tank for 90 s and then fought Mandokir alone. Everyone agreed on the rest: stop dead when watched, keep the raid just outside Whirlwind so a charge does not run far, and do not feed him kills.

**Era** raids kill Mandokir first: Ohgan was still alive at the end of at least 10 of the 12 kills, on a tank of his own for nearly every swing.

**Ours: Mandokir first, Ohgan held.** The Enrage is x2.5 damage for 90 s against a tank whose healing Mortal Strike halves.
Unenraged, a tank survives any run of swings the healers miss for three seconds; enraged, about 6,500
can land in that time on Grav's ~6,000 to 7,000 health. Ohgan alive costs a second tank and two
healers for the length of the fight, which the budget below affords.

**Composition (the user's choice).** Recommended: Nox, three tanks (Grav on Mandokir, Vexa and Patch
sharing Ohgan), seven healers (four priests, three shamans, so that three of the four parties have a
Tremor Totem), and nine damage dealers: the five rogues and four frost mages. Reasons:

- **No damage warriors.** All ten carry Deep Wounds, a bleed from their own critical strikes that no
  rule can hold back. One tick while a warrior is watched kills it. Ragnar has it too, so he is the
  fourth choice of tank here.
- **Warlocks lose their damage over time spells** in this fight and are down to Shadow Bolt. Hunters
  lose Serpent Sting only, and are the next choice after the mages.
- Two off-tanks rather than one, because of Ohgan's sunders (Budgets).

**The pull.** Clear the raptor packs and Gurubashi patrols round the foot of the stairs first: about
fifteen Razzashi Raptors and two Gurubashi groups stand within about 60 yards of it. Stage the raid about 45 yards from the Speaker, out of
the 40 yards in which Mandokir takes anyone he sees. Grav pulls the Speaker and is the closest when
Mandokir comes down. If he takes somebody else, Grav taunts: neither he nor Ohgan is immune to it.

## Server defects and decisions

None of these has been changed. Each is for the user to decide.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Gaze kills for moving more than 2 yd | Script `CheckWatchedPlayer`. Era: 10 of 62 watched players moved 8 to 27 yd and 7 of them lived; period comments say "You may move, you may jump". Harsher than Era | open | |
| Gaze kills for a single DoT or HoT tick, or any heal | Script compares threat. Era: players with one or two ticks mostly lived. Harsher than Era | open | |
| Gaze first at 33 s, then every 20 s | Era first 14.9 s, repeat 16.2 s (medians). Easier | open | |
| Charge does not lower the tank's threat | wiki "wipes his threat"; in 11 of 18 Era charges the next swing was not on the tank. Easier | open | |
| Overpower (24407) is in the enum and never cast | 20 repeats in 12 Era kills. Easier | open | |
| Level Up on every player kill | wiki: every 3 kills. One source. Harsher | open | |
| Ohgan's Thrash every 5-9 s | Era 13 / 17 / 29 s. About twice as often | open | |
| A watched player who dies mid-Gaze stops all his Gazes, Charges and Whirlwinds until revived | `m_uiWatchTarget` is only cleared for a living target. Easier. Era: after a watched player was killed at the end of a Gaze he went on with Gaze, Charge and Whirlwind without a revive, but nobody died inside one, and no guide covers it | open | |

The bots are written for the server as it is. If the first two were relaxed the same behaviour would
still be right. If Charge were given its threat drop, `HoldPackBoss` already taunts him back.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots did before this | Plan |
|---|---|---|---|---|---|
| Threatening Gaze | A random player but the tank, every 20 s | That player, and Level Up: +20% damage and a level | Stops everything, stands still | Carried on: every watched bot died | `HoldWhileWatched` |
| Ticks during a Gaze | The watched player | The same | Has no DoT on him; cancels | DoTs, Renew, Rupture, Deadly Poison as normal | `TicksIntoWatch`, the cancel and Feint in `HoldWhileWatched`, Instant Poison |
| Whirlwind | Everyone within 8 yd, every 18 s | ~1,450 on each of 4 to 9 | Steps out | Nothing: the aura was unknown | `GetBossPulseAuras`, `EscapeBossPulse` |
| Charge and Shout | The farthest player from 8 to 40 yd, then a fear 8 yd round them | A hit of up to ~2,800 on cloth, 2 s stun, 8 s fear | Tremor Totem | No Tremor here | `wantsTremorTotem` |
| Ohgan's sunders and Thrash | His tank | Armour gone in about a minute; then ~1,600 a swing | Off-tanks swap | A tank would hold him by chance | AWAY hold and `GetHolderSwapAura` |
| Ohgan dying first | The main tank | Mandokir at x2.5 for 90 s | Leaves him alone | Bots killed whatever attacked them | `ignoreEntries`, `IsKilledAfterBoss` |
| Mortal Strike | The tank, under half health | Healing halved for 5 s | Keeps the tank above half | Tank healing | Accepted, in the healing budget |

## Budgets

- **Damage.** 466,340 health at 2,600 to 2,800 raid damage per second is 170 to 180 s, against 87 to
  160 s in the Era kills. Ohgan's 91,560 is about 35 s more. The recommended nine dealers did 230 to
  350 each on Kazzak. There is no enrage timer.
- **Healing.** About 1,215 taken a second with Whirlwind avoided: Grav ~440, Ohgan's tank ~700 at an
  average of three sunders, the rest Charge and leaks. Over 175 s that is ~212,000, plus ~24,000 while
  Ohgan dies. Seven healers have ~90,000 mana with a rune and a potion each; at 2.7 healing per mana
  that is ~243,000. **It closes on paper with only about 3 percent spare over both stages**, 15
  percent over Mandokir alone. Six healers do not close it.
- **What widens the margin.** Drinking potions and runes early; Mana Tide; each second off the kill.
  Player deaths are not all lost: a spirit returns them at full mana.
- **Sunder.** Ohgan sunders every 10 to 15 s for 1,000 a stack. One tank for 175 s passes ten stacks
  and has no armour left. A swap at five stacks, about every 50 to 60 s, keeps the average near three.
- **Threat.** Mandokir never resets or drops threat. Ohgan's off-tanks each build on him in turn, and
  nobody else touches him before Mandokir is dead.
- **Resistances.** All of it is physical. No resistance gear.

## Bot logic

Keyed on map 309 and these entries. Other instances behave as before.

| Threat | Bot response | Tactic line | Where |
|---|---|---|---|
| Gaze | Named by the cast, the bot stops attack, casts, wand, next swing and movement until the aura ends. Everyone else fights on | `gazehold` | `PartyBotAI::HoldWhileWatched`, first thing in `UpdateAI` after the dead branch |
| HoT and Bloodrage ticks | Every bot cancels a heal over time cast on it by the watched player; a watched warrior cancels Bloodrage | `gazehotcancel` | same |
| Deadly Poison already on him | The watched rogue casts Feint at him once, if in reach | `gazefeint` | same |
| Thorns | Not cast within 120 yd of him, and a watched bot cancels any damage shield it wears | `gazethorns` | `TicksIntoWatch`, `HoldWhileWatched` |
| Both on one off-tank at the pull | It does not walk Ohgan off until the main tank has Mandokir | `awaywait` | `UpdatePackHold` |
| DoTs | No non-channelled damage over time on Mandokir. No heal over time on a real player while he is fighting | skip reason `gazedot` | `PartyBotAI::TicksIntoWatch`, from `CanTryToCastSpell` |
| Poisons | In Zul'Gurub rogues put Instant Poison on both weapons, once the old one runs out | `poison` line | `UpdateOutOfCombatAI_Rogue` |
| Whirlwind | Melee walk out to 13 yd and come straight back; his victim stays | `pulse`, `pulsewait` | `GetBossPulseAuras` with the new `singleHit`, `FindPulsingBoss`, `IsPulsing` |
| Fear | Tremor Totem | none | `AddZGMandokir` |
| Ohgan | An off-tank taunts him and holds him 14 to 22 yd from Mandokir, on the healers' side; two healers are assigned | `packhold`, `packtaunt` | `GetAddHoldStyle`, `GetAddHoldBoss`, `GetAddHoldAwayBand` |
| Sunders | At five stacks the other off-tank, once clear of the debuff, taunts him | `sunderswap` | `GetPackHoldAssignment`, `GetHolderSwapAura` |
| Kill order | Ohgan is ignored while Mandokir lives, and killed after | `ignored`, `bossdeadkill` | `IsIgnoredByParty`, `FindWatchBoss` |
| Spirits | A dead bot already accepts an offered resurrection | none | existing |

The off-tank stops too when it is watched. Ohgan stays on it, because nobody else has threat on him.

**Positions.** The logic uses no fixed coordinates. The hold band is found at run time with the usual
liquid and route checks. The foot of the stairs has not been checked with `.harness ground` or
`.harness path`, which need a character inside the instance.

**Verification.** All changed files pass `clang++ -std=c++14 -fsyntax-only` against the project's
headers on the workstation. Nothing has been built, deployed or run.

## Timeline walk

From the script's timers and the code. Zero is Mandokir entering combat.

- **Before.** Grav pulls the Speaker (3,144 health), who dies in a few seconds. Mandokir runs down and
  Ohgan appears on whoever he is attacking.
- **0-5 s.** Both are on Grav. He attacks Mandokir (`HoldPackBoss`). The free off-tank with the
  lowest guid (Vexa in this walk) taunts Ohgan and walks him 18 yd off. Everyone else ignores Ohgan. Grav takes
  both for two to four seconds: ~2,000 after armour, survivable.
- **5 s.** First sunder on Vexa, then one every 10 to 15 s.
- **15 s.** First Charge, on the farthest player up to 40 yd: a mage or healer. A hit, a stun, then
  the fear on everyone within 8 yd; Tremor breaks it. Mandokir runs back to Grav, whose threat is
  intact. Grav chases him meanwhile. Ohgan's tank is nearer than the casters and is not chosen.
- **20 s.** First Whirlwind. The aura shows for 2 s before the hit. Melee have up to 1.75 s after
  their next tick to cover about 5 yd, which takes 0.7 s. Grav stays. They are back by 24 s.
- **33 s.** First Gaze: a 2 s cast, aura from 35 to 41 s. The named bot has stopped by 33.25 s, and a
  Frostbolt in the air lands before the measure is taken at 35 s. Bots carrying its Renew drop it.
  No Charge or Whirlwind until 41 s. It starts again the tick the aura goes: his verdict is already
  in.
- **41-42 s.** The Whirlwind due at 38 s. The bot that was watched may be a rogue in melee range: free
  since 41 s, it walks out like the others.
- **45-50 s.** Second Charge. A bot feared here may be watched at 53 s. A feared player is allowed to
  move, and the hold takes over the moment the fear ends.
- **53 s.** Second Gaze, to 61 s. Vexa is at five stacks about now; Patch, who has none, taunts Ohgan.
  If either of them is the one watched, the swap waits or Ohgan stays where he is.
- **60 s on.** The cycle repeats: Gaze every 20 s, Whirlwind between them, Charge every 30 to 35 s.
  About eight Gazes before he dies.
- **170-180 s.** Mandokir dies. No Enrage, because Ohgan outlived him. Within a second the raid stops
  ignoring Ohgan and kills him, in about 35 s, while his tank swaps go on.

**Interaction found by the walk.** The main tank walking out of a Whirlwind would drag him over the
raid; `singleHit` exempts whoever he is attacking. The usual two second wait after a pulse would
have cost melee a fifth of the fight; the same flag drops it.

## Review

Not done yet. The independent review and the build belong to whoever integrates the Zul'Gurub
branches. Against the first-pull bar:

- Met: a response for every mechanic, the timeline walk, the guide, the residual risks.
- **Not met: the healing budget with margin** (above). An eighth healer in place of a dealer only moves it to
  about 5 percent, because the kill takes longer. Raid buffs, a potion and a rune on every healer and
  Mana Tide are what would close it.
- Not met: the independent review and the build.
- Not met: the ground at the foot of the stairs, unverified.

## Pulls

All on 2026-12-28, instance 104, server database fights 53, 55 and 56.

| Pull | Raid | Result | Why |
|---|---|---|---|
| 1 | Tanks Grav and Ragnar, 5 healers, 5 damage warriors | Wipe, 326,000 of 466,340 done | Both bosses on Ragnar, who walked off with them: dazed, dead at 5 s. Gaze killed Rattle at 44 s on Deep Wounds ticks. Ohgan killed Ragnar again at 49 s and there was no third tank |
| 2 | Grav, Vexa and Ragnar, 6 healers, 4 damage warriors | Wipe, 342,000 done | Gaze killed Grav at 41 s. He had stopped, but he wore Thorns: his threat went 10,173, 10,228, 10,285, 10,339, one step for each swing that landed |
| 3 | Grav, Vexa and Ragnar, 6 healers, 5 rogues, no damage warriors | Kill, 149 s, Ohgan at 179 s, no player died | Six Gazes, nobody killed. Biggest swing 1,804. Every healer touched 0 to 1 percent mana |

The main tank can be watched: the Gaze leaves out only the head of the threat list, and in pull 2 a mage
had passed Grav a second before. The Thorns and opening fixes came after the kill and are untested.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| Healers run dry in the third minute | `fightsum` mana near 0 for several healers with Mandokir above 15 percent |
| A watched bot still dies: a rogue's leftover Deadly Poison ticking before Feint, or out of reach of him | A 24315 or 24316 death on a bot whose `gazehold` count is above 0; read its damage events on 11382 inside the aura |
| Nox is watched and a spell of theirs is ticking | The same on Nox. Ignite, Fireball and Pyroblast all tick |
| Deep Wounds, if a damage warrior is brought | The same on a warrior, with 12721 ticks |
| Whirlwind catches melee whose route out is blocked by an uncleared pack | 15589 damage on rogues; `pulsestuck` lines |
| Both off-tanks are lost and Ohgan runs loose | Ohgan's swings on healers with no `packhold` line |
| A death early on: each Level Up is +20 percent damage for the rest of the fight | 24312 on Mandokir |
| Deaths outrun the 19 spirits' walk | Resurrections (24341) more than 10 s after a death |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
