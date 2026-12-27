# Hakkar (Zul'Gurub)

Status: server audited, strategy decided, bot logic in progress.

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
| Poison cloud on a Son's death | 24320, persistent area 8 yd | **3 s** | Aura keeps being refreshed for **9-10 s** after each Son dies | **Server differs, harder** |
| Corrupted Blood | 24328 | 875-1,125 shadow, then 200 per tick for 10 s, everybody within 10 yd of a random target. Not dispellable. First 15 s, then every 14-16 s | First 16.1-20.9 s, then every 16-27 s, mean 18.6. Hits 4.4-10 people | Damage matches. **Repeat is about 20% faster, harder** |
| Cause Insanity | 24327, charm 10 s, +100% melee haste | On his victim. First 17 s, then every 20-25 s. Threat is zeroed for the charm, then given back | First 20.8-22.5 s, then about every 21 s. 10 s | Matches but for the first cast, 4 s early |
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
| Poison cloud lasts 3 s, Era about 10 s | `spell_mod` 24320 sets DurationIndex 27 (3 s). In all three Era fights Poisonous Blood is still being applied 9-10 s after a Son dies | open | |
| Corrupted Blood repeats every 14-16 s, Era mean 18.6 s | `boss_hakkar.cpp` against 3 fights | open | |
| First Cause Insanity at 17 s, Era 20.8-22.5 s | `boss_hakkar.cpp` against 3 fights | open | |

## Strategy

Era raids run it as a 90 s cycle. The raid stands spread for Corrupted Blood with two or three tanks on
his threat list; when the tank is charmed, the next one has him. One Son is fetched before each siphon,
held on the platform 12-20 yd from him, and killed 7-16 s before the siphon with the whole raid in its
cloud (kills at 73.9, 80.1, 83.4 and 166.8 s). Twenty of twenty were poisoned in some siphons, 12-14 in
others, and those raids still killed him. Only one raid polymorphed the charmed tank.

A cloud of 3 s changes one thing for us: the raid has to be standing in the Son's 8 yd **before** it dies,
where an Era raid can walk in afterwards.

