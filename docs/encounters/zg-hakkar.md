# Hakkar (Zul'Gurub)

Status: logic written, not compiled, not independently reviewed, never pulled.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14834 | Hakkar | 3 | 63 | 719,550 (2,665 x 270) with all five priests dead | `boss_hakkar` | 0 (everything is in the script) | Armour 2,920, 15 resistance in every school but holy. 2.0 s swing, aura 19818 Double Attack. Detection 20 yd, call for help 5 yd. `mechanic_immune_mask` 617299803 |
| 11357 | Son of Hakkar | elite | 60 | 15,260 (3,052 x 5) | EventAI 1135701 (its C++ script is not registered) | 16790 Knockdown, 3391 Thrash | Runs at about 12 yd/s. Its death is the only source of Poisonous Blood |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_hakkar.cpp`, instance data in
  `instance_zulgurub.cpp`.
- Spawn: guid 49678, map 309, (-11787.4, -1649.3, 54.1). Respawn 259,200 s. He evades if his own z goes
  above 57.28 or below 45.8, so he cannot be fought off his platform.
- **The Sons that matter:** two single patrollers on a **60 s respawn**, guid 49033 (east ledge, x about
  -11740, y -1590 to -1698, z 34-41) and guid 49034 (west ledge, x about -11836, y -1594 to -1701). They
  are the fight's supply of poison. Every other Son is on the 7,200 s trash respawn.
- The same two ledges carry one pack each on the 7,200 s respawn: Soulflayer 51427 with Sons 51428 and
  51429 (east), Soulflayer 51424 with Sons 51425 and 51426 (west). Priests, Blood Priests, Soulflayers and
  Champions stand on the platform just south of him (z 52.9, near (-11787, -1674)). All of it is cleared
  before the pull.

## What the raid did before the pull

Read from the instance data when he is engaged. Only these five priests matter; Jin'do, Mandokir,
Gahz'ranka and the Edge of Madness change nothing here.

| Living priest | What Hakkar gains |
|---|---|
| Each of the five | One stack of Hakkar Power (24692): +10% health, +20% damage |
| Jeklik | 24687, every 10-14 s: 1,313-1,687 shadow and a 5 s silence on everybody within 45 yd (magic) |
| Venoxis | 24688, every 8 s: 438-562 nature and 263 per tick for 10 s, everybody within 45 yd (poison) |
| Mar'li | 24686, every 10 s: a 6 s stun on his victim |
| Thekal | 24689, every 15 s: +150% attack speed for 8 s (Tranquilizing Shot) |
| Arlokk | 24690, every 10-15 s: a 2 s stun on his victim, then he drops off her threat |

**The plan assumes all five are dead.** With all five alive he has +50% health and +100% damage, a
silence that covers every healer, and a poison that cannot be told apart from Poisonous Blood by a
Cure Poison (one cast can take either). It is not a fight for this raid.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875, with the
`spell_mod` and `spell_effect_mod` overrides applied. Era values from the three kills below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Blood Siphon | 24324, everybody within 100 yd, no line of sight needed | Every 90 s, first at 90. 8 s; he stuns himself with it, so he does not swing | 90.2-90.5 s, then 180.4. 8 s, no melee inside it | Matches |
| Siphon, target without the poison | 24322 | Heals him 1,000/s for 8 s, target stunned and takes 200/s | 1,000/s | Matches |
| Siphon, target with the poison | 24323 | Damages him 200/s for 8 s, target stunned | 200/s | Matches |
| Siphon and pets | 24324 | A pet is a target like a player: an unpoisoned one heals him 8,000. Totems are skipped | Not measured | Accepted as is |
| Poisonous Blood | 24321, poison | 100 nature every 3 s, 90 s. Removed when the siphon ends | 90 s, same tick | Matches |
| Poison cloud on a Son's death | 24320, persistent area 8 yd | 10 s (3 s until 2026-12-28) | Applied for **10.0 s** after each Son dies | Matches, corrected |
| Corrupted Blood | 24328 | 875-1,125 shadow, then 200 per tick for 10 s, everybody within 10 yd of a random target. Not dispellable. First 15 s, then every 14-16 s | First 16.1-20.9 s, then every 16-27 s, mean 18.6. Hits 4.4-10 people | Damage matches. **Repeat is about 20% faster, harder** |
| Cause Insanity | 24327, charm 10 s, +100% melee haste | On his victim. First 17 s, then every 20-25 s. Threat is zeroed for the charm, then given back | First 20.8-22.5 s, then about every 21 s. 10 s | Matches but for the first cast, 4 s early |
| Taunt | `immunity_flags` 14: taunt, stat and cast-speed effects | Immune | Immune: four Taunts and a Growl, all in one fight. The other two raids did not try | Matches |
| Melee | 2.0 s swing | Not measured here | 624-920 a hit, 385-550 damage per second on the tank, 3,017 largest | Not compared |
| Berserk | 27680 at 600 s | +500% damage, +150% speed | Never reached | Not checked |

Nothing is cast below 5% health.

**Tremor Totem does not free a charmed tank.** The totem picks friendly targets, and a charmed tank is
hostile to it, so the tank is skipped. The charm has no dispel type either: it runs its 10 s.

Era fights used (zone encounter 50793):

| Report | Fight | Kill | Length | Raid size |
|---|---|---|---|---|
| F6YVr2cDtmjLzP1C | 63 | yes | 206 s | 20 |
| qzGKhp8rR7kAf13Z | 79 | yes | 173 s | 20 |
| XYkPzdvyHKrh2w4A | 41 | yes | 168 s | 20 |

Three more reports were refused as archived. Three fights are a small sample: the intervals above are
ranges, not percentiles. No period guide was read; the external check is these logs.

## Server defects and decisions

Nothing has been changed. Each needs the user's decision.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Poison cloud lasts 3 s, Era 10 s | `spell_mod` 24320 set DurationIndex 27 (3 s). In Era Poisonous Blood is still being applied exactly 10.0 s after a Son dies (7 of 10 deaths, six fights; never later), and Wowhead lists 10 seconds for 24319 Summon Poison Cloud | **corrected** 2026-12-28 | `20261228000000_world.sql` |
| Corrupted Blood repeats every 14-16 s, Era mean 18.6 s | `boss_hakkar.cpp` against 3 fights | open | |
| First Cause Insanity at 17 s, Era 20.8-22.5 s | `boss_hakkar.cpp` against 3 fights | open | |

## Strategy

Era raids run it as a 90 s cycle. The raid stands spread for Corrupted Blood with two or three tanks on
his threat list; when the tank is charmed, the next one has him. One Son is fetched before each siphon,
held on the platform 12-20 yd from him, and killed 7-16 s before the siphon with the whole raid in its
cloud (kills at 73.9, 80.1, 83.4 and 166.8 s). Twenty of twenty were poisoned in some siphons, 12-14 in
others, and those raids still killed him. Only one raid polymorphed the charmed tank.

(Written for a 3 s cloud. It is 10 s now, and the raid stays in it past 3.5 s only while more than one in ten is unpoisoned.) A cloud of 3 s changes one thing for us: the raid has to be standing in the Son's 8 yd **before** it dies,
where an Era raid can walk in afterwards.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots did before | Plan |
|---|---|---|---|---|---|
| Blood Siphon without poison | Everybody | 8,000 healed per person, 152,000 for 19 | Stands in a Son's blood just before it | Nothing: no Son fetched | `UpdateHakkarPlan`, `UpdateHakkarFight` |
| Poisonous Blood cured | Its carrier | 9,600 a person: 8,000 healed instead of 1,600 dealt | Leaves it on | Cured it on sight, and dropped Poison Cleansing Totem at two carriers | `SelectDispelTarget`, totem audience |
| A pet in the siphon | Him | 8,000 healed per pet | Dismisses it | Kept it out | `UpdatePetCombat`, `SummonPetIfNeeded` |
| Cause Insanity | His tank | He turns on whoever is second. No taunt can fix it | A second tank is second on threat | Off-tanks held themselves under the main tank's threat; casters were let up to 120% of it | `IsAssignedTankFor`, `GetHakkarThreatReference`, `GetThreatPullRatio` |
| Corrupted Blood on a crowd | All within 10 yd | ~2,000 each, 38,000 on the whole raid | Spreads; gathers just after one lands | No spread here | `allySpreadRadius` 11, gather timed on a fresh one |
| The Son killed early | The siphon | No poison this cycle | Holds it at full | Execute-range focus and area spells would kill it | `SelectHakkarTarget`, `IsKeptFromAreaDamage` |
| The charmed tank's swings | Whoever is near, 10 s | Not measured | Some raids sheep, most do not | Bots do not attack a charmed member | Accepted: ~100 damage a second averaged, in the budget below |
| Berserk at 600 s | Everybody | Wipe | Kills him first | | Far off: see the budget |

## Budgets

Raid: 20 with Nox. **Recommended:** Nox; tanks Grav, Vexa, Patch; healers Astra, Hylix, Jasmine, Pris,
Humbug, Crumble; mages Crackle, Snap, Trix, Ping, Plox; warlocks Etti, Void; hunter Berry; warriors Roll,
Shake. **Three tanks are not optional**: two alternate on him and the third fetches the Son. Ranged over
melee because melee cannot spread out of Corrupted Blood.

- **Damage.** Those damage dealers did about 3,700 a second together on Ragnaros. Here they are held to
  93% of the *second* tank's threat (`PB_HAKKAR_THREAT_HEADROOM`, the user's number; it was 95% and 90%). The only measurement of a second tank is
  Vexa on Magmadar: 18,100 threat at about 66 s, 275 a second, without the boss on her. The threat cap may
  therefore cost some of that damage; 3,000 a second is used here, an estimate and not a measurement.
  719,550 at 3,000 is 240 s, plus about 30 s lost to siphons and gathers: **about 270 s, with siphons at
  90, 180 and possibly 270.** Berserk is at 600.
- **Siphon arithmetic.** A carrier deals him 1,600 and a non-carrier heals him 8,000, so one missed person
  cancels five. All 20: 32,000 to him. 17 of 20: about nothing either way. None: 160,000 healed.
- **Healing.** Estimated intake: tank 450 a second (Era's was 385-550), Corrupted Blood ~470 (3-4 people
  a cast), poison ~150 averaged over the cycle, the Son and the charmed tank ~200. About 1,270 a second,
  ~343,000 over 270 s. Era raids took 965-1,300. At 3.5 healing per mana that is ~98,000 mana against
  ~110,000 from six healers (about 18,000 each with regeneration, a potion and a rune). **It closes by
  about a tenth, which is thin.** The Kazzak attempts got 3.3 per mana, which would leave about 5%.
- **What would widen it:** Shadow Protection on the raid (Corrupted Blood is shadow; the priests' rule is
  in `GetResistBuffSchool`, outside this encounter's function, so it is not wired up here); a potion and a
  rune on every healer; a shorter fight.

## Bot logic

Every block is marked `ZG Hakkar: begin` / `end`. Nothing runs unless he is alive and in combat within
150 yards on map 309.

- **Tactics entry** (`AddZGHakkar`): `offTankSecondOnThreat`, `allySpreadRadius` 11. No tremor flag.
- **The cycle** (`UpdateHakkarPlan`, one plan per group, moved on by whichever bot ticks first):

| Step | When | What | Log line `[BotCombat] hakkar step=` |
|---|---|---|---|
| Fetch | 62 to 18 s before the siphon, from 82 s after the first siphon, fewer than 75% poisoned | Picks a lone Son at z 30-46 and a puller: the spare tank with least threat on him; with fewer than three tanks a hunter, then a warrior. The puller runs the ordinary pull sequence and walks home to whoever has Hakkar | `fetch`, `noson`, `fetchfailed`, `sonlost` |
| Hold | Until the gather | The puller holds it at full health. Damage dealers stay on Hakkar, area spells stay off the Son | |
| Gather | From 30 s, within 3 s of a Corrupted Blood landing and with nobody charmed; forced at 14 s | Everybody walks to within 5.5 yd of the Son, tanks included. Chases and spreads are pinned | `gather`, `gatherlate` |
| Kill | 90% within 7 yd, or 6 s after the gather | Damage dealers switch to the Son, no threat cap | `kill` |
| Cloud | 3.5 s from its death | Nobody moves | `cloud`, `spread` |
| Siphon | His aura 24324 appears | Resets the clock to 90 s | `siphon`, with `poisoned=` and `living=` |

- **Threat.** `GetHakkarThreatReference`: the best tank within 30 yd of him who does not have him, or, while somebody is
  charmed, the tank who does. Every tank on him is uncapped. A second tank below half the holder's threat
  is ignored (`hakkarlaggard`) once the holder has 20,000, and the raid stays under the holder instead.
- **Tanks and the Son.** One that is not its puller neither attacks nor taunts a Son that is not up on the
  platform (`IsHakkarSonOnItsWay`), and goes back to Hakkar when it has no target (tactic `hakkartank`).
- **Evocation.** Not started with a siphon due inside nine seconds (`IsHakkarSiphonDue`).
- **Crowd control.** Nothing that confuses or fears is cast on a Son while he is fought
  (`CanTryToCastSpell`, refusal `hakkarson`).
- **Healers.** The one with the most mana goes with the puller, down and back (`PickHakkarEscort`,
  `UpdateHakkarEscort`), as long as four are up. The rest do not follow (`SelectHealTargetOutOfReach`).
- Tactic lines: `hakkarpull`, `hakkarescort`, `hakkargather`, `hakkarson`, `nopet`, `allyspread`, `secondthreat`.
- **Positions.** Whoever has him walks him to the open floor at (-11790, -1671, 52.9) and back to it past
  7 yd (`dragSpots`, tactic `bossdrag`), except during the gather. The railing by the stairs, near
  (-11773, -1653), blocks line of sight from every side. The platform top
  is x -11825 to -11750, y -1685 to -1605, z 53-54.5, read from the navmesh offline. The only way up is by
  the south stairs, east and west. From his spot to the ledges is 88 to 210 yards of path.
  `.harness ground` round the tank's spot: level floor at 52.9 for 14 yards, no liquid. The ledge paths
  have not been checked with the harness.

## Timeline walk

From the code, for a pull with the trash and both ledge packs dead.

- **0 s.** `.partybot pull Grav`. The clock starts at 90. Hunters and warlocks dismiss their pets. Vexa and
  Patch go on him uncapped; damage dealers hold for 8 s, then stay under Vexa or Patch.
- **15 s.** First Corrupted Blood. Ranged and healers have been stepping 11 yd apart since the pull; if some
  have not finished, two or three share it. Melee and tanks always share theirs.
- **17 s.** First Cause Insanity, on Grav. Hakkar goes to the top of his list: the second tank if they are
  ahead of every damage dealer. **This is the tightest moment of the fight**: nine seconds of damage against
  seventeen of tank threat. Four seconds later than this in Era.
- **27 s.** Grav is back with his threat. Hakkar returns to him only past 110% of the second tank.
- **28 s.** Fetch: the tank with the least threat who is not holding him goes down the nearer stairs.
- **40-70 s.** The Son comes home on the puller and stands beside whoever has Hakkar. If the puller is late,
  the gather waits for the Son to be within 12 yards; at 76 s it goes to within 30.
- **60-76 s.** The next Corrupted Blood with nobody charmed starts the gather. About 4 s of walking, then
  15,260 health at about 3,000 a second is 5 s. Dead at about 70-85 s, cloud 3 s, spread again.
- **Worst case here:** a charm from 57 to 77 s blocks the early gather, so it is forced at 76 s and the
  charmed tank gets no poison: 8,000 healed. A Corrupted Blood during the ten seconds together costs about
  38,000; the forced gather can meet one, the timed gather should not.
- **90 s.** Siphon. Everybody is stunned, healers included; he does not swing. The bots' plan is updated
  before the stun check, so all of them see it.
- **98 s.** The poison is gone from everybody. Fetch opens at 118 s: the first Son is back 60 s after it
  died, and the other ledge has one anyway. The cycle repeats to 180 s and 270 s.
- **Phase changes:** none. Below 5% nothing changes.

## Review

- Self-review only. The independent review is left to the coordinator.
- **Not met:** it has not been compiled; the harness ground and path checks were not run; the healing margin
  is about a tenth, not comfortable; the second tank's threat rate rests on one number from another boss.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| A damage dealer is second on threat at 17 s and Hakkar goes for them | `aggro` lines on Hakkar with `to=` somebody who is not a tank, just after a 24327 cast |
| The puller cannot path down the stairs, or loses the patrol | `hakkar step=fetchfailed`, `pathshort` on the puller |
| Ledge trash left alive, so no Son counts as alone | `hakkar step=noson` repeating |
| The puller has too much threat and Hakkar follows them down, evading below z 45.8 | Boss health back to full; the puller his victim just before |
| Too few in the cloud | `hakkar step=siphon` with `poisoned` below `living` |
| Healers dry before 270 s | `overheal` table and healer mana in `bot_log` |
| Nox is over the second tank's threat: the cap only binds bots | `aggro` with `to='Nox'` |
| Another encounter's entry or the ZG trash rules pull damage dealers onto the held Son | `hakkar step=sonlost` |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
| 2026-12-28 04:03 | Wipe, he was at 24% at best | 306 s | 21, all 20 of the raid (Ragnar twice) | One siphon worked (17 poisoned, 8,000 healed). The west ledge's Soulflayer pack was alive, so `noson` from 118 to 131 s until the east Son was back. Ragnar fetched it and died at 161 s with no heals. Nobody was poisoned at 180 s: 144,000 healed, 24% to 43%. Then Grav died and healers were under 20% mana | Later fetches open 20 s sooner; a healer goes with the puller |
| 2026-12-28 04:15 | **Kill** | 220 s | 1 | 19 and 18 poisoned at the two siphons, 8,000 healed in all. The spare (Ragnar, least geared) fetched; Grav and Vexa shared him | |
| 2026-12-28 04:25 | Wipe, he was at 34% at best | about 306 s | 20 | Vexa fetched, so Ragnar (4,539 health) shared him with Grav and died at 144 s. Raid damage stalled under Vexa's low threat. Plix polymorphed the second Son at 155 s: full health, nobody attacked it, nobody poisoned at 180 s, 120,000 healed. No Demonic Runes left | No confuse or fear on a Son; a far-behind second tank is not the threat reference |
| 2026-12-28 04:39 | Wipe, he was at 56% at best | 165 s | the raid | Vexa left to fetch at 29 s and stayed the threat reference, and `hakkarlaggard` let the raid past Grav from 9 s. Ragnar was charmed at 37 s and Hakkar killed Plix, Nox and Grime. The chase ended with Grav in the stair railing, out of every healer's sight (43 `healsight` lines for him): 9,400 taken and 3,900 healed from 60 to 85 s, dead at 98 s. The Son was held 41 yd away, so no gather and nobody poisoned at 90 s | Only a tank near him is the reference; no laggard rule in the opening; he is tanked on the open floor |
| 2026-12-28 04:55 | Wipe, he was at 32% at best | 285 s | the raid | Grav was charmed at 41 s with Midnight (9,796) and then Nox (12,194) ahead of Vexa (9,437 to 11,007), and he killed both. First siphon good: 17 of 17 poisoned. Plox's Evocation was cut off by it in the same instant. Grav's charm at 107 s carried him down to the west ledge; he came out of it beside the second Son, taunted it off Thorn and tanked it there from 118 s until he died at 171 s. Vexa had Hakkar alone, and nobody was poisoned at 180 s: 32% to 48% | 7% under the second tank for everyone; no Evocation with a siphon due; tanks leave a Son alone until it is on the platform |
