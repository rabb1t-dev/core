# High Priest Venoxis (Zul'Gurub)

Status: strategy written; bot logic in progress.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14507 | High Priest Venoxis | 3 (world boss) | 63 | 213,200 (2,665 x 80) | `boss_venoxis` | none (script) | Armour 3,625-class caster row (2,920). Melee multiplier 14.05, 2.0 s swing. Detection 20 yd. Run speed 2.14. `mechanic_immune_mask` 650854235 |
| 11373 | Razzashi Cobra (four) | 1 (elite) | 60 | 15,260 (3,052 x 5) | spell list | 113730 | Melee multiplier 6. Beasts |
| 14884 | Parasitic Serpent (summoned) | 0 | 1 | ~5 | none; aura 23867 | none | Run speed 0.57. Its melee hit triggers 23865 on the victim |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_venoxis.cpp`. The instance script only tracks his state; his death takes one stack of Hakkar's Power off (24693).
- Spawn: guid 49194, map 309, (-12029.8, -1707.9, 39.4), on the landing at the head of the stairs, facing down into the lower court. He stands still. Patches 5-10.
- The cobras (guids 49195-49198) stand 7 to 16 yards from him and are in his `creature_groups` group (flags 14), so any pull brings all five. On an evade they despawn, and respawn when he is home.
- **He evades and resets if he stands above z 43 or below z 27** (`UpdateAI`, "Prevent exploit"). He spawns at 39.4. The ground west of him, towards guids 49745 and 49743, is at 44 to 45, and the ground south-west is at 52. **Never tank him west or uphill.** The lower court to the east is at 32.4 and safe.
- Trash that has to be dead first: the lower court (eleven Razzashi Adders and Serpents, a Hakkari Priest, an Axe Thrower and a Speaker between x -12009 and -11977, y -1673 to -1715, z 32.4) and the Priest pack at (-12057, -1681).

## Mechanics

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Holy Wrath | 23979, 300 holy, chain of 50, x1.3 a jump, instant | On his victim. 30 s, then every 15-25 s, phase 1 only. A jump goes to the nearest unit within 10 yd plus both bounding radii (~10.8) | First 8-26 s, repeats 11-21 s. Hits of 270, 390, 507, 725, 942, 1225, 1592, 2071, 2692, 3499 on ten people; **twenty people linked took up to 6,741 and six died at once** | | Matches in damage; the first one is later here |
| Holy Nova | 23858, 875-1,125 holy to enemies and 1,750-2,250 healing to his side, radius index 18 (15 yd) | 7.5 s, then every 14-16 s, phase 1 only | First 6-31 s, repeats 13-19 s, 1 to 16 hit | | Matches |
| Holy Fire | 23860, 2,203-2,797 holy, then 125 every 2 s for 8 s, magic; 3.5 s cast | On his victim. 10 s, then every 8-12 s | First 15-29 s, repeats 15-21 s; largest hit 2,490. Never interrupted in eight kills | | Server faster |
| Renew | 23895, 2,000 every 3 s for 15 s on himself, magic | 30.5 s, then every 20-22 s | First 3-44 s; 3,700 to 14,000 healed a fight, dispelled off him in four of eight | | Matches |
| Dispel Magic | 23859, up to 9 magic effects off himself and friends | 35 s, then every 16-18 s | Seen in half the kills | | Matches |
| Snake Form | 23849 at 50% | Resets all threat (`DoResetThreat`), phase 2 begins | Same | | Matches |
| Poison Cloud | 23861, a DynamicObject on his own position: 500 nature a second for 10 s, radius index 14 (8 yd) | Phase 2: 2 s in, then every 7-10 s. Also cast as he dies | First at the change, repeat 16 s in the one kill that saw two; 226 ticks in eight kills, the second-largest damage source | | Server about twice as often |
| Venom Spit | 23862, 1,500-2,500 nature, then 200 every 2 s for 10 s, poison; 30 yd | Random target. 5.5 s into phase 2, then every 15-20 s | One seen, 1,627 | | Matches |
| Thrash | 3391, extra attacks | 5 s into phase 2, then every 10-20 s | Seen in three of eight | | Matches |
| Parasitic Serpent | 23865, 300 every 2 s for 10 s, no dispel; 5 yd range | Random target, retried until one is within 5 yd, so it lands on melee. Summons 14884, whose hits put it on again | First 10-13 s into phase 2 | | Matches |
| Enrage | 8269 under 20% | Attack speed and damage | Same, at 80-90% of the kill's length | | Matches |
| Cobra Poison | 24097, 36 every 3 s, stacks to 10, poison | On its victim, 5-8 s, then every 7-11 s | 120 to 480 a tick | | Matches |
| Cobra Spit | 27919, nature, 30 yd | Random target | 1,623 and 1,673 | | Server weaker (85-115) |

Era fights used (all kills, 57 to 85 s, ingested into a private database because the shared one was locked by the other agents):

| Report | Fight | Kill | Length | Raid size |
|---|---|---|---|---|
| X1rfqZ2yRWQC8m6c | 9 | yes | 43 s | 20 |
| 4vgTMBJNFfCRmZrp | 75 | yes, 6 deaths at 11.4 s to one Holy Wrath | 85 s | 20 |
| 9RTjVavp1mzGwnbA | 24 | yes | 72 s | 20 |
| RfQgcJdkaA9NrKzX | 16 | yes | 68 s | 20 |
| CaL6FRp8qx1vGzM7 | 60 | yes, 1 death | 68 s | 20 |
| FkjRZy6GAc4gMXP3 | 22 | yes | 59 s | 20 |
| dfnX7Dq8RPpCcLgV | 17 | yes | 57 s | 20 |
| F6YVr2cDtmjLzP1C | 17 | yes | 58 s | 20 |

The slower kills and the one wipe found (NRrQBZCknG8z4gb7) are archived and cannot be read.

Damage to players over those eight kills: his melee 150,000, Poison Cloud 107,000, Holy Wrath 95,000,
Holy Nova 90,000, the cobras 82,000, Holy Fire 31,000.

## Strategy

**Era raids** pull him off the landing and down the stairs into the cleared lower court: seven of
eight held him within a few yards of (-11985 to -11997, -1707 to -1722) through phase 1. One or two
others hold the cobras, which are killed first, dead by 15 to 34 s. In phase 2 he is walked 10 to
25 yards off each cloud. Ranged and healers stand 20 to 40 yards out through phase 1; the melee
that stay in are five to eight, so Holy Wrath ends there.
