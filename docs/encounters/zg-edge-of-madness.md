# The Edge of Madness (Zul'Gurub): Gri'lek, Hazza'rah, Renataki, Wushoolay

Status: logic written, syntax-checked, not built or run. No independent review yet.

One of four bosses, chosen by the calendar, summoned at the Brazier of Madness.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 15082 | Gri'lek | 3 | 63 | 333,100 | EventAI, no C++ script | 150820 | Melee 127.7 x 22.5 = ~2,870 per 2.5 s before armour. `immunity_flags` 10: **immune to taunt** (2) and to slowed casting (8) |
| 15083 | Hazza'rah | 3 | 63 | 266,500 | EventAI, no C++ script | 150830 | Melee 118.8 x 22.5 = ~2,670 per 2.5 s |
| 15084 | Renataki | 3 | 63 | 333,100 | `boss_renataki` | none (0) | Melee 127.7 x 15.05 = ~1,920 per 1.5 s, plus Thrash. Can be taunted |
| 15085 | Wushoolay | 3 | 63 | 293,150 | EventAI, no C++ script | 150850 | Melee ~2,670 per 2.5 s. `mechanic_immune_mask` 650854235 adds **interrupt immunity**, which the other three do not have |
| 15163 | Nightmare Illusion | 0 | 60 | ~460 (3,052 x 0.15) | EventAI | none | Hazza'rah's summon. Melee 120.9 x 51.95 = **~6,280 per 3.0 s**. Runs at 0.714 (5 yd/s, slower than a player). Immune to fear |

- **Spawn:** none of the four has a `creature` row. Brazier of Madness, gameobject 180327, at (-11887.1, -1889.8, 63.5) on map 309. Its `gameobject_scripts` summon the boss 19 s after it is used, at **(-11901.3, -1906.5, 65.4)**, 21 yards away, for 900,000 ms (despawn type 1: 15 minutes out of combat, or when the corpse goes). The brazier respawns after 7,200 s.
- **Which one:** four brazier spawns on the same spot, each tied to a game event (`game_event_gameobject`), and each guid's script summons its own boss. The events are 14 days long on a 56-day cycle.

| Event | Boss | Brazier guid |
|---|---|---|
| 29 | Gri'lek | 28704 |
| 30 | Hazza'rah | 21608 |
| 31 | Renataki | 21609 |
| 32 | Wushoolay | 21610 |

- **Active on 2026-12-27: event 31, Renataki** (`.event list`). By the table's start times Wushoolay follows on 2026-12-28 at 19:00 server time, Gri'lek on 2027-01-12, Hazza'rah on 2027-01-25 and Renataki again on 2027-02-08.
- The instance script's own boss choice (`GenerateRandomBoss`, `SpawnRandomBoss`) is dead code: `SpawnRandomBoss` returns before it summons. It neither helps nor harms.
- **Key:** the brazier's lock (1619) is opened by Gurubashi Mojo Madness (item 19931, spell 24264). Alchemy makes three for Blood of Heroes, Massive Mojo, 6 Powerful Mojo and a Black Lotus (spell 24266), learned from the Tablet of Madness in the same room. **Nobody in the characters database has alchemy at 250 or above, the recipe, or the item.**
- **Neighbours:** two Hakkari Blood Priests and nine Mad Servants stand within 25 yards of the brazier. The room has to be cleared first.

## Mechanics

Server values from the spell lists, EventAI and the newest `spell_template` row at or below build 5875. Era values are ranges over the fights listed below.

### Gri'lek

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Avatar | 24646: +500% damage, -75% speed, 15 s. With it 24647, a 2 s self stun, and a full threat wipe | First 24-28 s, **then every 24-28 s** | First 16-26 s, then every 42-49 s | **Server differs:** almost twice as often, so 15 s of every 26 instead of 15 of 45 |
| Entangling Roots | 24648: root and 219-281 nature per 3 s, 10 s, dispel type magic, 30 yd, on his victim | 10-15 s, then every 10-15 s | First 10-23 s, then every 11-26 s | Server more often |
| Ground Tremor | 6524: 2 s stun, 20 yd round him | Every 18-20 s | First 13-15 s, then every 13-24 s | Matches |
| Sweeping Strikes | 18765 | **Not cast** | First 12-34 s, then every 29-38 s | Server easier |

### Hazza'rah

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Sleep | 24664: stun aura, mechanic sleep, 6 s, 100 yd (radius index 12), broken by damage, **not dispellable** | First 12-15 s, then every 17-33 s | First 10-17 s, then every 23-38 s | Matches, a little more often |
| Nightmare Illusions | 24728, 24681, 24729: three summons, 20 yd out | First 20-25 s, then every 20-25 s | First 16-18 s, then every 16-37 s | Matches |
| Chain Burn | 24684: burns 1,313-1,687 mana, half of it as damage, 3 targets, from his victim | Every 20-26 s | First 18-32 s, then every 12-34 s | Matches |
| Earth Shock | 24685: 1,094-1,406 nature and an interrupt, on his victim | Every 9-15 s | First 7-15 s, then every 6-35 s | Matches |

### Renataki

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Vanish | Scripted (`EnterVanish`): invisible, unselectable, threat to zero, 20 s | First 28-32 s, then 30-42 s after he is back | First 31 s, then every 35-43 s | **Server differs:** in Era he is hitting somebody again 0.5-2.1 s after each Vanish |
| Ambush | 24337: weapon damage +300, from behind, on a random attacker | As the vanish ends; he then attacks that player | No Ambush in the four logs | Server harder on whoever it lands on |
| Thousand Blades | 24649: 1,094-1,406 physical | On his victim only, 4-8 s, then every 7-12 s | First 11-15 s, then every 17-35 s. Bounces for about 4 s: 10-14 hits a cast, avg 803 | **Server easier:** its script effect has no handler for 24649, so one hit instead of about eleven |
| Gouge | 24698: 4 s stun, 8 yd round him, broken by damage | Every 9-11 s | First 11-15 s, then every 13-17 s | Server more often |
| Thrash | 3391: 2 extra attacks | One swing in three | About every 5 s | Matches |
| Threat drop | Script: his victim's threat -50% and a swing to a random other player | 15-25 s, then every 7-20 s | Not in a combat log; his melee does move between players | Unverified |
| Enrage | 8269 under 30%: +60% attack speed, +50 damage | Same | Once, late in every kill | Matches |

### Wushoolay

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Lightning Cloud | 24683: DynamicObject, 10 yd, 15 s, 463-537 at once and 875-1,125 per 5 s, laid under his victim | Every 12-15 s | First 13-24 s, then every 11-32 s | Matches |
| Forked Lightning | 24682: 1,157-1,343 nature, 120 degree cone (`spell_cone`), 100 yd | Every 7-11 s | First 9-22 s, then every 7-39 s | Matches, more often |
| Chain Lightning | 24680: 1.5 s cast, 875-1,125 nature, 10 targets, on a random player who is not top on threat | Every 15-19 s | First 15-21 s, then every 22-37 s | Matches, more often |

Era fights used (Classic Era zone 2003, 13-20 players, kills only; many older reports are archived and refuse their events):

| Boss | Report, fight, length |
|---|---|
| Gri'lek | CDTpv2qYN4FAc7bd 30 (113 s), 3DMFLpZaW4J6XHRC 96 (112 s), 7w1Bftp2WzT8mLxh 80 (131 s), xZN3frhTKR6ntCXw 16 (102 s) |
| Hazza'rah | nzTCp27PFrfDqWbG 97 (102 s), QGRK9LvpqBAchtaT 14 (159 s), hVkgCMRt9HxXBfwL 26 (106 s), dLbTXJDmPr6nCVtq 72 (95 s) |
| Renataki | F6YVr2cDtmjLzP1C 37 (98 s), tJw3vRzgcnWpZ81H 37 (116 s), N4P2pR8zxbw7GyZf 41 (92 s), yTJRLfHAbP8YNa2x 21 (85 s) |
| Wushoolay | akTLJVKRXnpcHYWv 7 (76 s), 8JdkTgGrM4tpLZKc 47 (70 s) |

What landed in those fights:

| Boss | Era damage and deaths |
|---|---|
| Gri'lek | Melee avg 2,104. 0-4 hits land in each Avatar, the largest 8,769. The raid keeps doing 1,250-3,900 a second through Avatar. 3-6 deaths a kill |
| Hazza'rah | Sleep takes 10-16 players a cast. An illusion hits for avg 3,197, max 5,803; 1-10 of the 9-24 illusions seen in a kill land a hit. Earth Shock avg 1,154, Chain Burn 631, melee 1,277. 1-5 deaths |
| Renataki | Melee avg 758, Thousand Blades 803 (max 1,252). 2-4 deaths |
| Wushoolay | Forked Lightning avg 1,074 on 2-3 players a cast, Chain Lightning 803 on about 3, Cloud 667. No deaths |

Sources:

- https://us.millenium.gg/guide/6831.html?page=9 (2019 Classic guide, read in full): kite Gri'lek while he is powered up; the illusions die in one hit; Renataki backstabs a random target after each vanish; the tank holds Wushoolay away from the raid.
- Search extracts only, the pages themselves refused the fetch: https://wowwiki.fandom.com/wiki/Gri%27lek_(original) (a priest assigned to dispel roots from Gri'lek's target; from patch 1.10.2 he does not fixate while enraged), https://wowwiki-archive.fandom.com/wiki/Hazza'rah_(original) (one Multi-Shot or Fire Blast kills an illusion; three hunters or mages assigned), https://www.toxicgaming.us/forums/topic/edge-off-madness/ (illusions hit for about 5,000 with about 500 health), https://www.wowhead.com/classic/guide/edge-of-madness-zul-gurub-strategy (everyone runs from Gri'lek during Avatar).
- The wowhead page returned its title and comments only when fetched, so nothing here rests on its body.

## Server defects and decisions

None changed. Each needs the user's decision.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Gri'lek's Avatar repeats every 24-28 s | Era 42-49 s, four kills. Harder: melee and tanks are out for 15 s of every 26 | Open | |
| Gri'lek has no Sweeping Strikes | Era casts 18765 every 29-38 s. Easier | Open | |
| Renataki is gone 20 s per Vanish | Era 0.5-2.1 s. Lengthens the fight by about 80 s | Open | |
| Thousand Blades hits one player | Era 10-14 hits a cast. Easier | Open | |
| **Possible server crash:** `boss_renataki.cpp` asserts a target when the vanish ends | `ASSERT(pTarget)` after a pick with `SELECT_FLAG_NO_TOTEM`; a threat list holding only totems gives none. Read from the code, not reproduced | **Corrected** 2026-12-28: null check | |
| `LeaveVanish` (ScriptedAI) passes `UNIT_FIELD_FLAGS` where a flag belongs in `RemoveFlag` | Read from the code. No visible effect found; Arlokk uses it too | Open | |

## Strategy

- **Gri'lek.** Tanked normally. When Avatar starts everyone in melee leaves, whoever he follows walks away from him (he moves at about 2 yards a second), and the ranged keep shooting. A priest dispels Entangling Roots from the one he is after. He cannot be taunted, so the tank has to win him back on threat each time.
- **Hazza'rah.** Tanked normally, ranged out of Chain Burn's jumps. The three illusions die to any one hit and have to die before they arrive. Sleep is waited out, or removed by Tremor Totem.
- **Renataki.** Tanked normally with a second tank close. After each vanish he goes for a random player and is taunted off.
- **Wushoolay.** Faced away from the raid, raid spread, tank moved out of the cloud.

Era raids do the same; they are 13-20 players and kill in 70-160 s, faster than we will.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | Our bots | Where |
|---|---|---|---|---|
| Avatar (about 17,000 a swing; reaches 13.6 yd) | Whoever he follows | A death every few seconds | Everyone stays 21 yd or more away and steps out again as he closes; back in when the aura ends | `GetBossPulseAuras`, `EscapeBossPulse` |
| Roots under Avatar | His victim | A death | Priests dispel it ahead of heals, only while he has Avatar | `GetUrgentDispelCasterAura`, `CarriesUrgentDispel` |
| Threat wipe on a boss that cannot be taunted | Top damage dealer | 1-2 hits on cloth | 1,000 threat each at most during Avatar, the next spell included, then up to 12 s of waiting for the tank | `GetPulseThreatCap`, `IsWaitingForTankAfterWipe` |
| Ground Tremor (20 yd) | Melee, tanks | 2 s of stun | Casters stand at 25 yd; accepted for melee | tactics entry |
| Nightmare Illusions | Anyone | One hit kills cloth | Damage dealers divide them up | `SelectSplitKillAdd` |
| Sleep | Most of the raid | 6 s without heals | Tremor Totem, for the parties that have a shaman | `wantsTremorTotem` |
| Chain Burn | Mana users near his victim | 1,500 mana each | Casters at 20 yd | tactics entry |
| Earth Shock | Tank | 1,250 per 12 s | Accepted: within budget | |
| Vanish, Ambush | Random player | A cloth death (about 2,200, then 1,500 a swing) | Raid gathers on the main tank while he is gone, so a Taunt reaches him | `GatherWhileBossVanished` |
| His threat drops | Main tank | He turns on somebody else | Second tank on his list; raid waits for a tank | `offTankSecondOnThreat`, `HoldsForTankAfterThreatWipe` |
| Gouge (8 yd) | Melee, tanks | 4 s stun, broken by damage | Casters at 12 yd | tactics entry |
| Thousand Blades, Thrash, Enrage | Tank | Tank healing | Accepted: in the budget below | |
| Forked Lightning (120 degree cone) | Everyone in front | About 1,250 each | All but his victim stay out of the front | `ConeTactic`, `StayOutOfFrontalCone` |
| Lightning Cloud | Tank, melee | About 1,000 per 5 s | Step out | `groundHazardSpellIds` |
| Chain Lightning | Up to 10 players | About 1,000 each | 11 yd spread; Nature Resistance Totem | `allySpreadRadius`, `wantedTotems` |

## Budgets

These are estimates. Damage per bot (about 177 a second) and healing per healer (about 258 a second effective, 2.5 per mana) come from our 40-player Ragnaros kill; tank damage assumes 60 percent armour reduction and a quarter of swings avoided.

**Recommended 20:** 3 warrior tanks, 6 healers (3 priests, 3 shamans, one shaman in the main tank's party), 11 damage dealers: Nox, 4 mages, 2 warlocks, 2 hunters and 2 melee. Ranged is favoured because melee stand out for more than half of Gri'lek.

| Boss | Expected kill | Damage to heal | Healers can supply |
|---|---|---|---|
| Gri'lek | about 215 s | about 75,000 | about 170,000 |
| Hazza'rah | about 140 s | about 90,000 | about 150,000 |
| Renataki | about 250 s (170 s of it active, 4 vanishes) | about 145,000 | about 175,000 |
| Wushoolay | about 150 s | about 135,000 | about 155,000 |

- **Supply** is 6 healers at about 6,200 mana, one mana potion and one Demonic Rune each, plus regeneration. Without the potion and rune it falls by about 45,000 and **Renataki and Wushoolay do not close**.
- **Threat:** wiped by each Avatar and each vanish, halved on Renataki's victim every 7-20 s. The main tank is the reference otherwise.
- **Damage:** no enrage timer. Illusions have about 460 health and must die within about 4 s.
- **Resistances:** Wushoolay's spells are all nature; the totem is the only lever planned.

## Bot logic

All in blocks marked `ZG Edge of Madness: begin` / `end`, and off outside Zul'Gurub except two shared changes: the "step back past the cone" exit is dropped for cones of 40 yards or more (only Wushoolay's reaches that code; Onyxia is skipped earlier), and `CarriesUrgentDispel` has the extra caster-aura test.

| Function | What it does | Tactic line |
|---|---|---|
| `AddZGEdgeOfMadness` | Standoffs, totems, cone, spread, cloud, no crowd control on illusions | |
| `FindPulsingBoss` | No 2 s linger after Avatar, so the tank goes straight back | `pulsewait` |
| `IsWaitingForTankAfterWipe`, `IsOverThreatCeiling`, `PickRankForThreat` | Threat cap during Avatar, wait after it; no limit on illusions | |
| `SelectSplitKillAdd`, `IsLeftToDamageDealers` | Illusions dealt out in guid order; tanks leave them alone | `splitadd` |
| `FindVanishedBoss`, `RefreshVanishPin`, `GatherWhileBossVanished` | Gather on the main tank during a vanish | `vanishgather` |

- Arlokk uses the same vanish code. Her entry can be added to `GetVanishingBosses` if gathering suits her fight.
- **Positions:** no fixed spots are used, so none were probed. The room's floor has not been checked with `.harness ground`; that needs a character on map 309.

## Timeline walk

From the code, not from a run.

**Gri'lek.** 0 s: tank opens, damage waits out the opening ramp (8 s). 10-15 s: roots on the tank, no urgent dispel. 18-20 s: Tremor stuns melee. **24-28 s: Avatar.** He is stunned 2 s; tanks and melee walk to about 25 yd; casters at 25 yd keep casting up to 1,000 threat. He follows the first to hurt him or heal, who steps away each time he is inside 21 yd. 39-43 s: Avatar ends, damage stops, the tank runs in and builds threat; he may reach a caster first, for one or two hits. Damage resumes when a tank has him with threat, or after 12 s. 48-56 s: second Avatar. That leaves the tank about 11 s per cycle.

**Hazza'rah.** 9-15 s: Earth Shock on the tank. **12-15 s: Sleep.** Parties with Tremor Totem wake on its next pulse, others after 6 s or when hit. **20-25 s: three illusions**, 20 yd out, arriving in about 4 s; each damage dealer in range turns to its share and kills it in one cast. 20-26 s: Chain Burn on the tank. 29-48 s: second Sleep. 40-50 s: second illusions. **Worst case: Sleep and illusions together**, possible from the second cycle on.

**Renataki.** 4-11 s: Thousand Blades and Gouge on the tank. 15-25 s: first threat drop, he swings at another player, a tank takes him back. **28-32 s: vanish.** The raid walks to the main tank; healers top up. 48-52 s: Ambush on a random player, who is within a few yards of the tank; damage waits for a tank to have him; casters walk back out to 12 yd. 78-94 s: second vanish. Under 30 percent he swings 60 percent faster.

**Wushoolay.** 7-11 s: Forked Lightning on the tank alone. 12-15 s: cloud under the tank, who steps out; he turns with the tank and the raid moves out of the new front. 15-19 s: Chain Lightning at a random player. Repeats at 14-22 s, 24-30 s and 30-38 s. Nothing changes phase.

## Review

Not done here; the coordinator arranges it. All three changed `.cpp` files pass a syntax-only compile with clang on the workstation (with a stand-in `mysql.h`). They have not been built on the Pi.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| Sleep and illusions overlap and nobody is awake to kill them | Deaths to 15163 within 6 s of a 24664 cast |
| A caster is hit as Avatar ends, before the tank has him | Deaths to Gri'lek's melee 0-5 s after 24646 fades |
| Stepping out of Avatar runs somebody into a wall or an uncleared pack | `pulsewait` missing; `path`/`pathshort` lines; new creatures in the fight |
| Ambush kills a cloth wearer before the Taunt | Death within 3 s of 24337 |
| The gather does not happen (tank dead, no path) | No `vanishgather` line during a vanish |
| Cone and spread rules pull casters back and forth on Wushoolay | High moving time and low cast counts in `fightsum` |
| Healers run dry on Renataki or Wushoolay | Healer `mana` in `bot_log` under 10 percent before 30 percent boss health |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
