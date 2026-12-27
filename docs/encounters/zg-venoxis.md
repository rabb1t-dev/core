# High Priest Venoxis (Zul'Gurub)

Status: logic written; not compiled, not independently reviewed, not pulled.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14507 | High Priest Venoxis | 3 (world boss) | 63 | 213,200 (2,665 x 80) | `boss_venoxis` | none (script) | Armour 2,920 (caster class row). Melee multiplier 14.05, 2.0 s swing. Detection 20 yd. Run speed 2.14. `mechanic_immune_mask` 650854235 |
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
| Holy Wrath | 23979, 300 holy, chain of 50, x1.3 a jump, instant | On his victim. 30 s, then every 15-25 s, phase 1 only. A jump goes to the nearest unit within 10 yd plus both bounding radii (~10.8) | First 8-26 s, repeats 11-21 s. Hits of 270, 390, 507, 725, 942, 1225, 1592, 2071, 2692, 3499 on ten people; **twenty people linked took up to 6,741 and six died at once** | 300, +30% a jump [1] | Matches in damage; the first one is later here |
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
| Cobra Poison | 24097, 36 every 3 s, stacks to 10, poison | On its victim, 5-8 s, then every 7-11 s | 120 to 480 a tick | | Server weaker (36 a stack) |
| Cobra Spit | 27919, nature, 30 yd | Random target | 1,623 and 1,673 | ~1,850, knockback [1] | Server weaker (85-115) |
| Virulent Poison | 22412, poison | Not cast by the script | In 6 of 8 kills: ticks averaging 376, up to 565 | 25% on hit in phase 2, 210 every 3 s for 30 s, stacks to 3 [1] | **Missing on the server** |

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

Period advice [1] agrees on most of it: clear the room, tank him by the bonfire in the lower court,
kill or control the cobras first, keep everybody not in melee well out, and walk the tank out of each
cloud. It differs on two points. It has no melee on him at all in phase 2, and it drains his mana in
phase 1 so that Holy Wrath stops. The Era kills do neither, and nor do we.

What our raid does:

1. The lower court is cleared. The main tank pulls him down to the foot of the stairs, (-11994, -1711).
2. One warrior takes each cobra and walks it 19 to 27 yards off him; the raid kills those first.
3. Ranged and healers stand on a ring 20.5 yards from his centre until he is at 50%.
4. At 50% damage stops until the tank has him back. Then the tank walks him between three spots, a
   new one for each cloud.

Sources (URL, what it was used for):

- [1] https://warcraft.wiki.gg/wiki/High_Priest_Venoxis_(Classic) -- abilities, cobra spells, both strategies.
- Icy Veins' Classic guide refused the fetch (403). No boss-mod timer file was found, so the timers rest on the script and the Era logs alone.

## Server defects and decisions

Nothing here has been changed.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Virulent Poison (22412) is never cast in phase 2 | 6 of 8 Era kills; [1] | open | |
| Poison Cloud every 7-10 s | Era repeat 16 s, but from the one kill that saw two | open | |
| Holy Fire repeats after 8-12 s | Era 15-21 s | open | |
| First Holy Wrath at 30 s | Era 8-26 s | open | |
| Cobra Spit 85-115, Cobra Poison 36 a stack | Era 1,623 and 1,673; ticks of 120-480; [1] 1,850 and 133 | open | |

The first and last make him easier here than in Era, the second and third harder.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots did before | Plan |
|---|---|---|---|---|---|
| Holy Wrath chain | Tank, then nearest to nearest | 20 linked: 6,741 on the last | Stay a jump off the melee | Casters stood where they liked | Ring (`GetBossRings`), few melee |
| Holy Nova | All within 15 yd | ~1,000 each, and ~2,000 healed to him and each cobra | Fight the cobras away from him | Cobras piled on the main tank | `GetAddHoldAwayBand` 19-27 |
| Poison Cloud | Anyone in 8 yd | 500 a second, 10 s | Tank walks him off it | Spell not in the hazard list | Hazard list, `DragBossToSpot` |
| Threat reset at 50% | Whoever hits him next | He runs at a caster | Stop until the tank has him | No hold | `HoldsForTankAfterThreatWipe` |
| Renew | -- | 10,000 health a cast | Purge or dispel | Not in the purge list | `IsPurgeableBossBuff` |
| Venom Spit | Random | ~2,000 and 1,000 over 10 s | Cure poison | Cured already | No change |
| Parasitic Serpent | Melee | 150 a second for as long as it bites | The bitten player kills it | Raid would turn for it | `selfDefenceOnlyEntries` |
| Uphill evade | -- | Full reset | Fight in the court | Nothing | Tank spots at z 32.4 |

## Budgets

Raid damage of 2,500 to 3,500 a second is an assumption for twenty of our bots, not a measurement.

- Damage: cobras 61,000, him to 50% 107,000, him to dead 107,000. At 3,000 a second that is 20 s, 36 s and 36 s, about 90 s with walking. The cobras are then dead before the first Holy Wrath at 30 s; at 2,000 a second they just are not.
- Clouds: 36 s of phase 2 is four or five. Era raids saw two at most.
- Holy Wrath on a tank and six melee: 300 rising to 1,448, 5,275 in all. The Era raid that linked twenty lost six people to one cast, so the ring matters more than anything else here.
- Mana: 90 s is a little past the ~70 s our healers have run dry at under constant casting. Not measured for this fight.
- Composition (Nox and 19 bots): 3 tanks, 2 damage warriors, 1 rogue, 6 healers of whom 2 are shamans, 7 ranged. Every cobra needs a warrior other than the main tank, so four of them. Shamans are the only ones who Purge Renew.
- Resistances: holy cannot be resisted with gear. Nature would help in phase 2 only; not worth a set.

## Bot logic

- Tactics entry (`AddZGVenoxis`): `dragSpots` on 14507, `focusFirst` 11373, `selfDefenceOnlyEntries` 14884, `groundHazardSpellIds` 23861.
- Lookups with a Zul'Gurub branch: `GetAddHoldStyle`, `GetAddHoldBoss`, `GetAddHoldAwayBand`, `GetKillFirstAddBoss`, `GetBossRings`, `IsPurgeableBossBuff`, `HoldsForTankAfterThreatWipe`, `IsNeverDispelAura` (Holy Fire's leftover 500).
- `DungeonBossRing::untilHealthPercent`: the ring ends at 50%.
- `PartyBotAI::DragBossToSpot`, called just ahead of `StepOutOfGroundHazard`. The bot he is hitting walks him to its spot, and to the nearest spot clear of every cloud by 5 yards when one reaches it. Melee in a cloud leave towards the tank's spot. Log: `bossdrag` line, and `tactic` rules `bossdrag` and `bossdragfollow`.

Positions, checked against the navigation mesh tile only. `.harness ground` and `.harness path` need a
character inside the instance and none was, so **the liquid and path checks are still to do**:

| Spot | Position | Mesh |
|---|---|---|
| A, first | (-11994, -1711, 32.4) | Floor to 5 yd all round; edge at 6 yd on one bearing |
| B | (-11990, -1692, 32.4) | Floor to 8 yd all round |
| C | (-11974, -1702, 32.4) | Floor to 8 yd all round |

A-B is 19.4 yards, B-C 18.9, C-A 21.9. A-B and B-C are clear in a straight line; C-A runs into the
bonfire at (-11985, -1703), which burns whoever is beside it, so the path bends round it.

## Timeline walk

From the code and the script timers, for a pull ordered from spot A. Not observed.

| Time | He does | Bots |
|---|---|---|
| 0-6 s | Runs to the tank with four cobras | Raid holds at A; the tank is within 12 yd of A, so stays |
| 6-10 s | Holy Nova at 7.5 s | Warriors taunt a cobra each and walk it out (`awayhold`). This Nova probably catches some of them. Casters take the ring |
| 10-30 s | Holy Fire on the tank, 2,500, every 8-12 s; a second Nova | All damage on the cobras, even under an order on Venoxis |
| 30 s | Holy Wrath, Renew | Chain ends in the melee; a shaman Purges |
| 35 s | Dispel Magic, then every 16-18 s | Nothing to do |
| 50% | Snake, threat gone | Ring released; swings held until the tank has him |
| +2 s | First cloud, at the tank's spot | Tank walks 19 yd to the next, ~3 s; out of the cloud after ~1 s. Melee follow |
| +5 s | Thrash, Venom Spit | Poison cured |
| +9-12 s | Second cloud | Third spot. The first cloud is about gone |
| +10 s | Parasitic Serpent on a melee | That bot kills it, then returns |
| +16-22 s | Third cloud | Nearest clear spot of the other two |
| 20% | Enrage | Tank healers only; nothing removes it |
| Dead | One more cloud | Everybody in it steps out |

## Review

Independent review and the build are the integrator's, on the merged code.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| The tank pulls away faster than he follows, or walks without him | `bossdrag` lines with Venoxis more than 10 yd from the tank |
| Tank takes too long to leave a cloud | Damage taken from 23861 by the tank over ~1,500 a cloud |
| Ring slots on the stairs or against the south wall leave casters bunched | `ringspread` count, caster positions in phase 1 |
| Cobras alive at 30 s, their warriors 19+ yd out but a jump from casters | Targets hit by one 23979 cast above 8 |
| Nova reaches cobras still being walked out | Healing from 23858 on 11373 |
| Phase 2 walks him over the casters, and the next cloud lands on them | 23861 damage on ranged and healers |
| Fewer than four spare warriors leaves a cobra on the main tank or loose | Cobra melee on healers |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
