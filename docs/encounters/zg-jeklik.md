# High Priestess Jeklik (Zul'Gurub)

Status: server audited; strategy and logic in progress.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14517 | High Priestess Jeklik | 3 (world boss) | 63 | 333,125 (2,665 x 125) | `boss_jeklik` | 0, all in the script | Armour 1.3 x 2,920; 15 resistance in every school but holy; melee ~1,780 per 2.0 s swing before armour; run speed 2.14 (15 yd/s); detection 20 yd. Mechanic immune to charm, fear, root, silence, sleep, snare, stun, polymorph, banish; **not** to interrupt |
| 11368 | Bloodseeker Bat | 0 | 60 | 5,341 (3,052 x 1.75) | EventAI: Charge (24023) on aggro | 0 | Six at a time in phase 1; ~150 per 1.0 s swing. The same entry is trash in the room and on the way up |
| 14965 | Frenzied Bloodseeker Bat | 0 | 60 | 6,104 (3,052 x 2) | `mob_batrider` | 0 | Phase 2 bombers here: not selectable, 15 yd overhead, never killed |
| 14750 | Gurubashi Bat Rider | 1 | 61 | 31,440 | `npc_guru_bat_rider` | 147500 | Trash only on this server; not part of the fight |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_jeklik.cpp`.
- Spawn: guid 49199, map 309 (-12291.9, -1380.1, 144.9), respawn 3 days, patches 5-10. No `creature_linking` rows.
- Trash that must be dead first: bat 91555 idles 14 yd from her, 91554 32 yd, 91556-91560 (five bats) about 35-40 yd.
- On death she removes one Hakkar power stack (24693). On evade she respawns at home at full health.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Era values are
from the seven kills listed below (80 to 104 s, casual guilds).

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Phase 1, bat form | 23966 | From the pull to 50 percent | Same shape | | matches |
| Swoop | 23919, weapon damage + 500 and 2 s stun, 5 yd cone in front | 8 s, then every 12-15 s | First 12-31 s; 0-2 casts a kill; avg 1,042, max 1,705 | | server earlier |
| Pierce Armor | 12097, armour -75 percent, 20 s, physical, not dispellable | 9 s, then every 16-18 s, on her victim: nearly always up | 1-2 casts a kill | | server more often |
| Charge | 24408, charge, weapon damage + 75, 2 s stun | 10 s, then every 15-30 s, on the **nearest** target between 10 and 40 yd | 22911, first at 18-29 s, avg damage **89** | | server harder: ours should land about 1,850 before armour (derived from the spell row; not measured) |
| Screech | 6605, fear 4 s, 5 yd round her, dispel magic | 12 s, then every 30 s, **phase 1** | Psychic Scream 22884, once, 13-30 s after the change, in **phase 2** | | server differs: fear in the wrong phase |
| Sonic Burst | 23918, 1,750-2,250 physical and 10 s silence, 20 yd round her | 12 s (after Screech, so ~13), then every 20-24 s | 7-13 s, then 20-27 s (first in one kill at 40); 1-16 victims, avg ~1,220 | | matches |
| Blood Leech | 22644 | Declared, never cast | 1-4 casts a kill, ~136 a victim | | server easier, trivial |
| Bat wave | 11368 x 6 | 40 s, then every 65 s while over 50 percent; each on a random target | 14965 x 8 (48,832 damage in every kill that killed them), first swings at 40-48 s, one wave | | server easier: 6 x 5,341 = 32,046 |
| Phase 2 | below 50 percent | Bat form off, **DoResetThreat** | Same change | | matches |
| Mind Flay | 23953, 750 shadow a second for 10 s, chains to 5 | 2 s into phase 2, then every 25-30 s, random target. She does nothing else while it runs | One cast a kill, up to 5 victims, 675-825 a tick, broken after 1-4 ticks | | matches |
| Shadow Word: Pain | 23952, 422-478 every 3 s, 18 s, magic | 9 s, then every 8-12 s, random | 1-3 a kill, ~483 a tick | | matches |
| Great Heal | 23954, 4 s cast, 92,500-107,500 (about 30 percent of her) | 20 s, then every 20-25 s | 10 s-20 s into phase 2, again ~21-23 s later; interrupted in most kills, 2 of 8 seen casts landed | | matches |
| Curse of Blood | 16098, +2 physical damage taken, 10 yd, curse | 26 s, then every 25-30 s | 0 damage effect | | matches; harmless |
| Bombers | 14965, one every 10 s from 10 s into phase 2, never leave | Each throws Liquid Fire (23970, 875-1,125 fire) at a random raider every 5-10 s | Bat Riders 14750, one or two throws seen a kill in the last 5-15 s | | same idea; entry differs |
| Fire on the floor | 23970 leads the script to 19629, trap gameobject **177764** casting 19628: 750 fire, 10 yd | 15 s a patch, about every 3 s to everyone within 10 yd | "Blaze" 23972 from object 180125: 875-1,125 in 5 yd | | server differs: twice the radius |

Era fights used:

| Report | Fight | Kill | Length | Raid size |
|---|---|---|---|---|
| F6YVr2cDtmjLzP1C | 10 | yes | 82 s | 20 |
| qzGKhp8rR7kAf13Z | 10 | yes, 1 death | 93 s | 20 |
| BmJnvZchDqVNLHaR | 6 | yes, 1 death | 81 s | 20 |
| fqYpB6mRHWNJFzw7 | 43 | yes, 3 deaths | 80 s | 20 |
| RfQgcJdkaA9NrKzX | 10 | yes, 1 death | 84 s | 20 |
| CaL6FRp8qx1vGzM7 | 69 | yes, 1 death | 91 s | 19 |
| dGAXvqN3rtWMnLPj | 84 | yes, 1 death | 104 s | 16 |

WarcraftLogs holds no Jeklik wipe longer than a two second false start in these reports.
