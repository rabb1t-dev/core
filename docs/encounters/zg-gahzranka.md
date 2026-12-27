# Gahz'ranka (Zul'Gurub)

Status: server audited, strategy; bot logic in progress.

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
| Slam, damage | 24326 effect 58, weapon damage + 250, all enemies within 30 yd of his centre (radius index 10) | **A full melee swing plus 250: ~2,810 physical before armour** on everyone in 30 yd, instant, cannot miss or crit | 275 hits: 140-284, median 233, **max 309**. That is the flat 250 less armour, with no swing in it. Victims out to 29.0 yd | script's own note: "normal damage plus 250 to nearby enemies" | Radius matches. **Damage: server wrong**, about ten times Era |
| Slam, timer | - | 17 s, then 12-20 s | First 17.8-23.1 s, then 24-48 s, median 28, shortest 22.8 (17 gaps) | - | **Server wrong**: about twice as often |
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
| Slam carries his full melee swing: ~2,810 before armour, against Era's 250 | 275 Era hits, none above 309 | **open** | |
| Slam comes every 12-20 s, against Era's 24-48 s | 17 Era gaps, none under 22.8 s | **open** | |
| Frost Breath does 128-172, against Era's 508-697 | 130 Era hits | **open** (server is the easier one) | |
| His kill is not saved: `GenSaveData` and `LoadSaveData` are given 11 entries and `TYPE_GAHZRANKA` is the twelfth (index 11), so once the instance unloads he can be summoned and looted again | `instance_zulgurub.cpp`, `SetData` / `Load` | **open** (in the raid's favour) | |
