# Gahz'ranka (Zul'Gurub)

Status: logic written, not compiled or run; awaiting the merged build, the independent review and the first pull.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 15114 | Gahz'ranka | 3 (world boss) | 63 | 333,100 (3,331 x 100) | `boss_gahzranka` | 0 (script) | Melee 127.7 x 20.05 = ~2,560 per 2.0 s swing before armour. Armour 3,625. Resists 15 in every school but holy. Combat reach 15, bounding radius 3 (display 15288): a tank or rogue swings at him from 17.8 yd of his centre. Detection 20 yd, walks and swims (`inhabit_type` 3) |
| 14122 | Massive Geyser | 0 | 60 | - | EventAI 1412201 | 0 | Summoned by his Massive Geyser on a random player, casts Water (22422) at once, despawns after 1 s |

- Scripts: `boss_gahzranka.cpp`; `instance_zulgurub.cpp` (`event_summon_gahzranka`, event 9104).
- Spawn: guid 302411, map 309, (-11675.7, -1728.9, -7.1), on the bottom of the lake under Pagle's Pointe. Patches 5-10. Dead until summoned: `CheckSpawnStatus` despawns him unless the encounter is in progress.
- Linked creatures: none. In the lake round him: seven Hooktooth Frenzies (11374, elite, level 60; the nearest at (-11676, -1728), (-11714, -1759), (-11725, -1807) and (-11743, -1788)). On the west bank 50-60 yd from the beach: four Zulian Crocolisks (15043), and past them two Sons of Hakkar and a Soulflayer.

### How he is summoned here

1. **Mudskunk Lure** (19974): Nat Pagle (12919, Dustwallow Marsh) sells it, 1 gold, unlimited, no quest needed on this server.
2. **Five Zulian Mudskunks** (19975): fished from Muddy Churning Waters (pool 180369, seven spawns, ten minute respawn; the nearest to the beach is (-11700, -1746)). They are the lure spell's reagent (24325). The zone's base fishing skill is 330.
3. Use the lure. It has no spell focus requirement here, so it works from anywhere in the instance, not only on the Pointe.
4. He respawns on the lake bottom at the next tick, swims to (-11709, -1750, 8.7) and on to his home on the beach, **(-11689, -1777, 12.6)**. The walk is about 75 yd, at his walking speed.

From the moment the lure is used the encounter counts as in progress, so nobody can zone in until he is dead or has reset. After a wipe he goes back to the beach and stays there, alive: **a re-pull needs no second lure** while the instance stays loaded.

### The ground

Read from the server's own map files (`309*.map`: height and liquid), not from a guide. The lake surface is at 10.46.

- The Pointe is one dry beach: x -11700 to -11660, y -1750 to -1795, flat at 12-14, with cliffs to 40 on the east and south-east and water everywhere else.
- The only dry way in is the ramp on its north side: from the upper ground at (-11630, -1760, 39) down through (-11655, -1757, 24) to the sand, 71 yd to his home. The west bank reaches it only by swimming.
- The water off the south-west tip is 10-27 yd deep.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Era values pooled over the fights listed below, 10th to 90th percentile.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Slam, damage | 24326, all enemies within 30 yd of his centre (radius index 10) | 321-356 physical before armour, instant, cannot miss or crit (a full melee swing plus 250, ~2,810, until 2026-12-28) | 509 hits in eleven fights: 90-318 after armour, median 226. Before armour 301-356 (469 hits). No difference by distance or by angle to him; everyone inside 30 yd is hit (441 of 442 seen), nobody outside (0 of 42) | wiki: "normal damage plus 250 to nearby enemies". The normal damage is 71-106, his level's swing without the boss multiplier | Matches, corrected |
| Slam, timer | - | First 18-23 s, then 23-35 s (17 s and 12-20 s until 2026-12-28) | First 17.8-52 s, median 21; gaps 22.8-60 s, median 27.5 (27 gaps) | - | Matches, corrected |
| Slam, knock | 24326 effect 98, 20 yd (radius index 9), 2 yd/s out and 31-39 yd/s up | Thrown 24-40 yd straight up | Falling damage 830-2,053, max 2,268 (18 falls), on those who did not land in water | - | Matches. **Bots are not thrown**: a knock back is a packet to a client, and a bot has none (`Unit::KnockBack`); it only cancels their cast. It is the player's problem |
| Massive Geyser | 22421 summons 14122 on a random player within 40 yd, 1.5 s cast; 22422 "Water": 463-537 frost, 10 yd round the geyser, small knock (3-4 yd up) | 25 s, then 16-24 s | 476-536, max 588. First cast start 14.5-25.9 s, then 15-29 s, median 21 | - | Damage matches; first cast a little late, repeat matches |
| Threat reset | `DoResetThreat` as the Geyser cast **starts** | Every threat entry to zero | His target changes across about half the Geysers | script's note: "temporary aggro wipe" | Matches |
| Frost Breath | 16099, cone in front, 20 yd from his centre, 90 degrees (`spell_cone`), 2 s cast on his victim. Slow 51 percent for 10 s, magic | 128-172 frost, and 128-172 mana drained. 8 s, then 8-20 s | **508-697 frost**, median 598. First cast start 8-18 s, then 11-36 s, median 18 | - | **Damage: server wrong**, about a quarter of Era (easier). Timer a little fast |
| Melee | 2.0 s swing | ~2,560 before armour | 638-2,173 on whoever he was hitting, median 1,111, max 4,031 | - | Consistent |
| Enrage | none | none | none seen in 192 s | - | Matches |

That a weapon-damage boss spell really adds the swing on this server was checked against Lord Kazzak's Cleave (weapon damage + 50) in `srv-20261227-0-0`: 73 hits averaging 1,612.

Era fights used (WarcraftLogs encounter 50790, ordinary kills from the slow end of the rankings, and one wipe):

| Report | Fight | Kill | Length | Raid size | Deaths |
|---|---|---|---|---|---|
| qzGKhp8rR7kAf13Z | 54 | yes | 83 s | 20 | 1 |
| BgHRzbCadw2WJpck | 28 | yes | 88 s | 20 | 3 |
| dQCfmxX7DBrtkzTn | 53 | yes | 100 s | 20 | 1 |
| wpnPGHXQf4y9tTB2 | 47 | yes | 115 s | 20 | 4 |
| GCBcLbH2NYM6hf3p | 80 | yes | 158 s | 20 | 6 |
| RfQgcJdkaA9NrKzX | 49 | no, 37 percent left | 192 s | 20 | 19 |

Era raids fought him **in the lake**, mostly round (-11704, -1757), where a Slam drops the raid back into water and nobody takes falling damage. Most of the raid stood within 20 yd of him; the farthest casters at 27-34.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Slam carried his full melee swing: ~2,810 before armour, against 321-356 in Era | Unmitigated amounts of 469 Era hits; his Era melee, 2,202-2,910, is the same as here, so only the spell was wrong. It agrees with the guides too: normal damage (71-106) plus 250 | **corrected** 2026-12-28 | `20261228010000_world.sql` |
| Slam came every 12-20 s, against Era's 23 s and more | 27 Era gaps, none under 22.8 s | **corrected** 2026-12-28 | `boss_gahzranka.cpp` |
| Frost Breath does 128-172, against Era's 508-697 | 130 Era hits | **open** (server is the easier one) | |
| ~~His kill is not saved~~ | Wrong, corrected 2026-12-28: `GenSaveData` and `LoadSaveData` take the last index, not a count (`i <= maxIndex`), so 11 covers `TYPE_GAHZRANKA` (index 11) and the kill is saved | not a defect | |


**The strategy, budgets and timeline below were worked out for the 2,810 Slam.** At 337 every half minute it
is a nuisance: any composition works. The bots still keep ranged and healers outside it, which costs nothing.

## Strategy

**Era raids** (the six fights above) fight him in the lake where he surfaces, everyone close, one tank with a second ready. The water is there for the player's sake: Slam throws the raid 24-40 yards up. Slam itself is a 250 damage nuisance to them, so nobody keeps out of it, and the deaths are people he turned on after a Geyser. No 2005-2006 guide was found or read for this fight; the logs, the script's own notes and the spell data are the sources.

**Here** two things are different, and they decide the plan:

- **Slam is the fight.** At ~2,810 before armour every 12-20 s, it takes ~2,100 off a rogue and ~2,400 off a mage (3,000-3,500 health), and everyone inside 30 yd takes it together. Ranged and healers have no reason to be inside: his combat reach is 15, so a 30 yd spell reaches him from 46.5 yd of his centre, and a 40 yd heal reaches a tank beside him from the ring.
- **Bots are not thrown,** so they gain nothing from the water, and lose from it (pathing, the Hooktooth Frenzies). They fight him on the beach.

So: the raid waits on the ramp, he comes ashore, the tanks go down to him, and everyone with a ranged spell stays more than 30 yd out on the ramp.

**Recommended twenty:** 2 tanks (Grav and Patch or Vexa), 5 healers (3 priests, 2 shamans), 13 ranged (Nox, mages, warlocks, hunters). Leave rogues and damage warriors out of this one while Slam is as it is; two or three can be carried, more cannot (Budgets). If the user corrects Slam, any composition works.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots did before | Now |
|---|---|---|---|---|---|
| Slam | Everyone within 30 yd of his centre | ~2,400 on cloth every 12-20 s: two in a row kill, twenty people is ~40,000 at a time | Stands out of it | Casters settle 20-45 yd out, many inside | Ring of 30 yd for ranged and healers (`GetBossRings`, `EscapeBossPulse`); standoff 17 |
| Threat reset | Whoever is first back on the list | He runs at a caster and Slams the ramp | Stops until the tank has him | Nothing here | `HoldsForTankAfterThreatWipe`: nobody but a tank casts or swings at him until a tank has threat; second tank keeps threat too |
| He is moved up the ramp | Ranged and healers | They back away in front of him to the upper ground and its packs | Tank takes him back | Nothing: with 15 yd of reach he does not follow a tank within 17.8 | `LeadRingBossHome` |
| Massive Geyser | A random player and everyone within 10 yd of them | ~500 each, a cancelled cast | Loosely spread | Heals it | Accepted, within budget: the dry ground is too narrow (about 20 by 11 yd) to spread ten yards apart |
| Frost Breath | Tank, anyone in his front within 20 yd | ~150 and a slow | Ignores it | Priests would dispel the slow (world boss rule) | Never dispelled (`IsNeverDispelAura`). No frontal cone entry: melee stand behind him already, and walking round him costs more than 150 damage |
| Melee | Tank | ~240 per second on Grav | Heals | Heals | Same |
| Falling | The player only | 20-48 percent of health when Slam is taken inside 20 yd | Stays out, lands in water, or Slow Fall | - | In the guide |
| Hooktooth Frenzies | Swimmers | An elite on the raid | Kills them first or stays dry | - | Bots leave the ring to dry ground only |

## Budgets

**Damage.** 333,100 health. Damage dealers did about 250 per second each on Lord Kazzak (39 attackers, ~6,500 in all, 55 s). Thirteen make ~3,250: 102 s, and ~130 s with a fifth lost to waiting after each Geyser. There is no enrage. Planned for **140 s**; the slowest Era kill read was 158 s.

**Healing**, over 140 s.

| Source | Basis | Per second |
|---|---|---|
| Melee on Grav | Kazzak's swings averaged 426 on him over 43 swings, misses included; x 2,560/2,300, every 2.0 s | 237 |
| Slam on two tanks | 2,810 x ~0.32, every 16 s | 114 |
| Geyser | 4-8 people x 500 every 20 s | 100-200 |
| Frost Breath | | 10 |
| **With no melee damage dealers** | | **~510** |
| Each rogue or fury warrior | ~2,080 every 16 s | +130 |

At 3.3 healing per mana (Kazzak): 510 per second is ~71,000 healing, **~22,000 mana, against ~35,000 in five healers** plus potions and runes. It closes with a third to spare. Three melee damage dealers make it ~38,000, which is break even. Six do not fit. With Slam at Era's 250 every 24-48 s, a melee damage dealer costs ~6 per second and none of this matters.

**Threat.** Reset at 25 s and every 16-24 s after. The cast takes 1.5 s and he does not move during it, which is the tanks' head start: two of them, against heals already in flight and damage over time already ticking.

**Tank spike.** Crushing blow ~1,350 + Slam ~900 + Geyser 500 + Breath 150 inside two seconds is ~2,900 of Grav's 6,330.

**Resistances.** Under a tenth of the damage is frost. No set.

## Bot logic

Tactics entry, `AddZGGahzranka` in `DungeonTactics.cpp`: `rangedStandoff` and `healerStandoff` 17 (net of both combat reaches: 33.5 yd from his centre), `offTankSecondOnThreat`.

| What | Where | Log line |
|---|---|---|
| 30 yd ring, dry ground only, up to 14 yd of climb, no spreading round the circle | `GetBossRings` and the new `DungeonBossRing` fields; `EscapeBossPulse`, `SpreadOnRing` in `PartyBotAI.cpp` | `tactic` rule `pulse`; `pulsestuck` when nowhere was found |
| Hold for the tank after each Geyser | `HoldsForTankAfterThreatWipe` (existing behaviour, his entry added) | as Shazzrah |
| Tank brings him home, then stands on the raid's side of him | `PartyBotAI::LeadRingBossHome`, after `coneturn` in the combat loop | rules `ringlead`, `ringstance`; the `ringlead` line has how far off his spot he was |
| Frost Breath not dispelled | `IsNeverDispelAura` | - |

`LeadRingBossHome` in numbers: more than 11 yd off (-11689, -1777), the tank holding him walks to (-11696, -1782) if that is more than 18 yd from him, which is out of his reach, and he follows. Back within 11 yd, a tank more than 6 yd out on the far side steps to 5 yd from his centre on the raid's side (bearing 35 degrees), because from the ring to the far edge of his reach is 50 yd and a heal is 40.

A ring without the new fields, Shazzrah's, behaves as before.

**Positions**, from the map files. `.harness ground` and `.harness path` need a character standing on the map and nobody is in Zul'Gurub, so **the walk itself is not verified on the navigation mesh**:

| Spot | Height | Dry | Slope |
|---|---|---|---|
| Raid waits, (-11656, -1758) | 23.8 | yes | 22 degrees; 38 yd from his home, 34 (flat) from where he appears |
| His home, (-11689, -1777) | 12.6 | yes | flat |
| Lead spot, (-11696, -1782) | 12.6 | yes | flat |
| Ring at 33 yd, bearings 20-50 | 21-22 | yes | under 45, he is in sight from all of it |

Dry ground on the ring runs only from about bearing 10 to 55. A route with no step steeper than 40 degrees joins the upper ground, the waiting spot and his home, 71 yd from top to bottom.

## Timeline walk

From the code, raid waiting at (-11656, -1758), ordered in with `.partybot attackstart` once he is standing on the beach.

- **-20 s.** Lure used. He appears on the lake bottom 46 yd away through the slope, outside his 23 yd aggro range, and walks to the beach. Nobody has an order, so nobody moves.
- **0 s.** Order. Grav and the second tank run down, 20 yd to his reach. Ranged are already inside 46.5 yd of him and stay where they are, holding fire through the opening.
- **2-5 s.** Grav hits from the north, at the edge of his reach, on the raid's side: 16 yd from the nearest healers. No `ringstance` needed. Damage opens.
- **8 s.** Frost Breath on Grav, 20 yd of cone up the ramp; the nearest caster is past 30.
- **17 s.** Slam: two tanks, ~900 each. Any caster it hits is a caster the ring failed to move.
- **25 s.** Geyser starts: threat to zero, damage stops. Grav's next swing or Sunder is inside the 1.5 s cast, and damage resumes against his new total. The Geyser lands on a random player: 4-8 casters lose ~500 and a cast.
- **If a healer beats Grav to it:** he runs at the healer once the cast ends, about 16 yd up the ramp. The healer runs to Grav (`RunToTankFrom`); the others walk out of the new ring, up the ramp. Grav taunts. He is now more than 11 yd off, so Grav walks to the lead spot, he follows, and Grav steps back to the raid's side.
- **28-37 s.** Second Breath. **29-37 s.** Second Slam. **41-49 s.** Second Geyser, as the first.
- **100-140 s.** Dead. Healers at about 40 percent mana if no melee damage dealers came.

## Review

Independent review and build are the integrator's, on the merged result. In my own walk: a frontal cone entry was tried and dropped (it turns the tank to the emptiest side, against `ringstance`, for 150 damage); a fixed tank anchor was dropped (the tank would walk back to it while he was on somebody else, and with his reach it cannot move him).

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| The ramp is not walkable on the navigation mesh | Bots standing at the top, `path`/`pathshort` lines. Test before the lure: walk the raid down to the beach and back |
| A caster beats the tanks after a Geyser more than once or twice | His melee on anyone but the two tanks; `ringlead` lines; Slam hits on casters |
| Ring finds nowhere dry | `pulsestuck` for him |
| Pets: hunters' and warlocks' pets stand in Slam and die | Pet deaths; damage only, he gains nothing |
| Healer mana with melee along | `fightsum` mana at zero before he is under 30 percent |
| The player is thrown | Falling damage on Nox |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
