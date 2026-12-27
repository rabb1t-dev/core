# High Priestess Jeklik (Zul'Gurub)

Status: logic written, passes a local syntax check; not built on the Pi, not reviewed, not deployed, not pulled.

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
| Phase 1, bat form | 23966 | From the pull to 50 percent | Same shape | 100 to 50 percent | matches |
| Swoop | 23919, weapon damage + 500 and 2 s stun, 5 yd cone in front | 8 s, then every 12-15 s | First 12-31 s; 0-2 casts a kill; avg 1,042, max 1,705 | Same numbers, 2 s stun | server earlier |
| Pierce Armor | 12097, armour -75 percent, 20 s, physical, not dispellable | 9 s, then every 16-18 s, on her victim: nearly always up | 1-2 casts a kill | 75 percent, 20 s, on the tank | server more often |
| Charge | 24408, charge, weapon damage + 75, 2 s stun | 10 s, then every 15-30 s, on the **nearest** target between 10 and 40 yd | 22911, first at 18-29 s, avg damage **89** | The closest player at about 8-40 yd, ~1,000 and a 5 s silence | server harder: ours should land about 1,850 before armour (derived from the spell row; not measured) |
| Screech | 6605, fear 4 s, 5 yd round her, dispel magic | 12 s, then every 30 s, **phase 1** | Psychic Scream 22884, once, 13-30 s after the change, in **phase 2** | Psychic Scream, phase 2, up to 5 people, 4 s | server differs: fear in the wrong phase |
| Sonic Burst | 23918, 1,750-2,250 physical and 10 s silence, 20 yd round her | 12 s (after Screech, so ~13), then every 20-24 s | 7-13 s, then 20-27 s (first in one kill at 40); 1-16 victims, avg ~1,220 | 1,750-2,250, 10 s | matches |
| Blood Leech | 22644 | Declared, never cast | 1-4 casts a kill, ~136 a victim | ~150, heals her for 3x | server easier, trivial |
| Bat wave | 11368 x 6 | 40 s, then every 65 s while over 50 percent; each on a random target | 14965 x 8 (48,832 damage in every kill that killed them), first swings at 40-48 s, one wave | 8 bats, about once a minute from about 1 min | server easier: 6 x 5,341 = 32,046 |
| Phase 2 | below 50 percent | Bat form off, **DoResetThreat** | Same change | 50 percent | matches |
| Mind Flay | 23953, 750 shadow a second for 10 s, chains to 5 | 2 s into phase 2, then every 25-30 s, random target. She does nothing else while it runs | One cast a kill, up to 5 victims, 675-825 a tick, broken after 1-4 ticks | 750 a second, chains since 1.12 | matches |
| Shadow Word: Pain | 23952, 422-478 every 3 s, 18 s, magic | 9 s, then every 8-12 s, random | 1-3 a kill, ~483 a tick | 422-478 every 3 s, 18 s | matches |
| Great Heal | 23954, 4 s cast, 92,500-107,500 (about 30 percent of her) | 20 s, then every 20-25 s | 10 s-20 s into phase 2, again ~21-23 s later; interrupted in most kills, 2 of 8 seen casts landed | 92,500, 4 s, from about 10 s into the phase | matches |
| Curse of Blood | 16098, +2 physical damage taken, 10 yd, curse | 26 s, then every 25-30 s | 0 damage effect | +2, 10 min | matches; harmless |
| Bombers | 14965, one every 10 s from 10 s into phase 2, never leave | Each throws Liquid Fire (23970, 875-1,125 fire) at a random raider every 5-10 s | Bat Riders 14750, one or two throws seen a kill in the last 5-15 s | Bat Riders from 35 percent, more and more often | same idea; entry differs |
| Fire on the floor | 23970 leads the script to 19629, trap gameobject **177764** casting 19628: 750 fire, 10 yd | 15 s a patch, about every 3 s to everyone within 10 yd | "Blaze" 23972 from object 180125: 875-1,125 in 5 yd | 875-1,125 on the ground | server differs: twice the radius |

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

Raid damage taken in those kills was 361 to 1,206 a second. The average kill took 20,800 from her
melee, 20,800 from Sonic Burst, 5,000 from the bats, 4,700 from Mind Flay, 4,000 from Swoop, 2,000
from the floor fire and 800 from Shadow Word: Pain. All seven interrupted her (Kick, Pummel, Shield
Bash, Counterspell). In all seven she was fought 16 to 67 yards north (+x) and 11 to 33 yards east
(-y) of her spawn: off her ledge, on the big floor below it.

Sources (URL, what it was used for):

- https://warcraft.wiki.gg/wiki/High_Priestess_Jeklik_(tactics): the "Period sources" column, the pull
  off the ledge, the interrupt rotation, the soak for Charge, the wave count by her health.
- https://www.icy-veins.com/wow-classic/high-priestess-jeklik-guide-strategy-abilities-loot refused
  the fetch (403); nothing here rests on it.

## Server defects and decisions

None of these was changed. Each is a question for the user.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Charge hits far too hard | Script casts 24408, whose row adds weapon damage; Era casts 22911, average 89. Ours is derived at about 1,850 raw, about 1,600 on cloth; not measured | open | |
| The fear is in the wrong phase | Script casts Screech (6605) in phase 1 every 30 s; Era and the wiki have Psychic Scream (22884) in phase 2 only | open | |
| Pierce Armor and Swoop come sooner and more often | 9 s and 16-18 s, 8 s and 12-15 s, against 1-2 and 0-2 casts an Era kill | open | |
| Bat wave is 6 x 11368 | Era: 8 x 14965 | open | |
| Bombers are 14965 from 10 s into phase 2 | Era: Bat Riders 14750, from about 35 percent | open | |
| Floor fire is 177764 / 19628, 750 in 10 yd | Era: 180125 / 23972, 875-1,125 in 5 yd | open | |
| Blood Leech never cast | Declared in the script, no timer | open | |

## Strategy

Vanilla raids and Era raids do the same thing. The main tank shoots her, brings her down off the ledge,
and holds her facing away. Casters and healers stand outside Sonic Burst. The bats are burned with area
spells. Below half, every Great Heal is kicked and Mind Flay is broken at once, and people step out of
the fire. The period page keeps melee to a minimum and has at least three interrupters in rotation.

Ours differs in one place, because the server does: her fear comes in phase 1, a second before Sonic
Burst. A second tank therefore has to be standing outside it (see Bot logic).

**Where.** World (-12255, -1408, 131), 37 yards north and 28 east of her spawn, 14 yards below it.
From the navmesh tile, all 24 bearings have floor at 12.5 yards and 23 of 24 at 21.5, 23.5 and 27.
On her ledge, about 10 yards wide, a 20 yard ring does not fit.

**Composition for 20 (Nox and 19 bots).**

| Role | Who | Why |
|---|---|---|
| 2 tanks | Grav, Vexa | One on her, one out of the fear |
| 5 healers | Omnia, Astra, Shaba (priests), Buttercup, Mogrim (shamans) | Three priests dispel the silence, the fear and Shadow Word: Pain. One shaman in Grav's party for Tremor. A sixth, Hylix, if the first pull runs healers dry |
| 5 melee | Slam, Rattle (Pummel), Midnight, Slick, Smoke (Kick) | Two heal guards, three spare for Mind Flay |
| 7 ranged | Thorn, Berry, Plix, Plox, Orbit, Pong, Moxy | Mages for the bats and Counterspell |

Party 1: Grav, Vexa, Slam, Rattle, Buttercup. Party 2: the three rogues, Thorn, Mogrim. The rest fill 3 and 4.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots did (file:function) | Plan |
|---|---|---|---|---|---|
| Screech at 12 s, then Sonic Burst at 13 s | Everyone in 5 yd, then 20 yd | Both tanks run, she turns to a healer, and silences the healers round her | Off-tank stands out, taunts | Both tanks stood in it; `IsBossTankFor` waited for the feared one | `StepClearOfTimedFear`, and a feared tank is passed over |
| Sonic Burst | 20 yd | 1,750-2,250 and 10 s without heals | Stand out | Ring lookup had no ZG entry | Ring of 20 yd, phase 1 only |
| Charge | Nearest at 10-40 yd | ~1,600 on cloth and a stun | A tough soaker nearest | Nothing | The spare tank is the nearest while it stands out; otherwise healed |
| Great Heal | Her, 30 percent | About 30 s of raid damage each | Kick rotation | Nothing: her book is all script | `interruptEveryHeal`, two guards |
| Mind Flay | Up to 5, 750 a second for 10 s | Up to 37,500 | Kick | `ScoreSpellForInterrupt` scored it as nothing | `IsChannelToInterrupt` |
| Threat wipe at 50 percent | Whoever casts first | She runs through the casters | Stop until the tank has her | Rule was Molten Core only | `HoldsForTankAfterThreatWipe` |
| Six bats | Six random people | ~150 a second each | Area spells | Area spells held by the threat check; the order on her outranked them | Free area target, killed first |
| Fire on the floor | 10 yd | 750 every 3 s | Step out | Spell not in the hazard list | 19628 listed |
| Swoop | 5 yd in front | ~1,000 and a stun | Stand behind | No cone | Cone of 8 yd |

## Budgets

Estimates from the script's timers and the roster's Molten Core figures; none is measured here.

- **Damage.** 333,125 health at about 3,400 a second from 13 damage dealers (Nox included), the opening hold and the bats
  included: 100 to 125 s. Phase 1 is about 55-60 s, so one bat wave and two Screeches. Phase 2 is
  about 55 s: about 5 bombers, 20 throws, two or three Great Heals. One landed Great Heal adds about 30 s.
- **Healing.** About 650 a second on the tank in phase 1 with Pierce Armor up, about 1,300 a second for
  the raid. With the raid's own health as a buffer, about 143,000 to heal, about 34,000 mana. Five
  healers with potions close it; six do so comfortably.
- **Threat.** One full wipe at half health. Otherwise the main tank is the reference. The second tank
  must be the next name on the list at every Screech.
- **Resistances.** Phase 1 is physical. Phase 2 is shadow and fire in small amounts. No sets.

## Bot logic

Tactics entry, `AddZGJeklik`:

| Field | Value | Why |
|---|---|---|
| `frontalConeRange` | 8 | Swoop |
| `rangedStandoff`, `healerStandoff` | 22 | Outside Sonic Burst, inside 30 yd spells |
| `wantsTremorTotem`, `tremorForTankParty` | true | Screech, melee only |
| `offTankSecondOnThreat` | true | Someone for her to turn to |
| `healsBelowPercent`, `interruptEveryHeal` | 50, true | Great Heal |
| `groundHazardSpellIds` | 19628 | Bomber fire |
| `focusFirst` | 11368, then 14517 | A boss-sized target only yields to an add ranked above it. This also ranks 11368 first in the trash packs it belongs to |

Lookups: the ring (new field `abovePercent`), `HoldsForTankAfterThreatWipe`, `IsFreeAreaDamageTarget`,
`GetKillFirstAddBoss`, `IsNeverDispelAura` for Curse of Blood, and three new ones: `GetTimedFear`,
`IsChannelToInterrupt`, `IsTankOnlyDispelAura`.

New code, each inside `// ZG Jeklik` markers:

| Where | What | How it shows in the log |
|---|---|---|
| `PartyBotAI::StepClearOfTimedFear` | A tank she is not on walks to 12.5 yd three seconds before a Screech is due and waits there until it lands or is three seconds late | `fearstep`, tactic `fearstep`, gate `timedfear` |
| `PartyBotAI::IsBossTankFor` | A feared tank is passed over, so the other one takes and taunts her. Applies to every boss | `bosstank`, `secondtank` |
| `PartyBotAI::CoverPackBoss` | Stands aside for her, so no damage warrior taunts her off the spare tank during the bats | no `packcover` on her |
| `PartyBotAI::FindPulsingBoss` | Ring ends at its health percent | ring steps stop in phase 2 |
| `ScoreSpellForInterrupt` | Mind Flay ranks with a heal | interrupt lines on 23953 |
| `CombatBotBaseAI::IsWorthDispelling` | No dispel for a silence on someone without mana (every fight), nor for Screech on a non-tank | dispel counts |
| `CombatBotBaseAI::CarriesUrgentDispel` | Screech off a tank before any heal | Dispel Magic on a tank within a second or two of the fear |

Left out on purpose: Fire Resistance Totem and Shadow Protection (too little damage to matter), and the
lockout window (the ring keeps healers out of the silence).

Position: (-12255, -1408, 131). **Not** checked with `.harness ground` or `.harness path`: nobody was
on map 309. The navmesh shows ordinary ground there, which does not rule out shallow water.

## Timeline walk

| Time | Event | What the raid does |
|---|---|---|
| 0 | Grav shoots from the spot, or walks up until he can, and comes back | Raid holds at the spot |
| 0-8 | She arrives, bat form | Opening hold; ranged go to the ring; Vexa builds threat beside Grav |
| 8 | Swoop | Grav stunned 2 s; the rest are out of the cone |
| 9 | Pierce Armor | Grav takes full hits from here on. Vexa starts walking out |
| 10 | Charge | Vexa, at 12.5 yd, is the nearest past 10. If still walking, a caster takes ~1,600 |
| 12 | Screech | Grav and the melee run. Tremor and a priest's Dispel shorten it. She turns to Vexa if Vexa is second on threat; if she turns to a damage dealer or healer, Vexa taunts |
| 13 | Sonic Burst | Melee take 2,000. Healers are outside, unless she has just run to one |
| 16 | Grav is back | Vexa keeps her until Grav passes the threat margin; the two have swapped jobs |
| 20-23, 25-40 | Swoop, Charge, Sonic Burst at 33-37 | As before |
| 39-45 | Bats at 40, second Screech at about 42 | Mages area the bats, melee turn to them; the tank she is not on steps out, even if it was on a bat |
| ~55-60 | Half health, threat wiped | Everyone but tanks stops until a tank has her, 12 s at most; the tank with her keeps hitting |
| P2 +2 | Mind Flay on someone random | First free Kick or Pummel; two or three ticks |
| P2 +9 | Shadow Word: Pain | Priests dispel |
| P2 +10, +12 | First bomber, first fire | People inside 10 yd step out |
| P2 +20 | Great Heal, 4 s | A guard interrupts, the second covers |
| P2 +26 | Curse of Blood | Ignored |
| P2 +27-32 | Second Mind Flay | Kicks are back since +12 |
| P2 +40-45 | Second Great Heal | As the first; about 5 bombers up by now |

The weakest moment is 12 to 13 s: Vexa has had nine seconds at most to
become second on her threat list.

## Review

Not done here. The integrator runs the independent review and the build. A local
`clang -fsyntax-only -std=c++14` pass over the three changed sources found no errors, with a stub for
`mysql.h`.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| Vexa is not second on threat at the first Screech | Her melee target after the first 6605 is not a tank |
| Screech comes later than the window | `fearstep` with no 6605 within six seconds |
| Charge hits as hard as derived | Damage of 24408 on cloth; compare with 22911 in Era |
| The off-tank stands idle for up to six seconds a Screech | Gate time `timedfear` in its `fightsum` |
| Fifty percent never reached before the second wave at 105 s | A second bat wave; damage is the problem |
| Guards spend their kick on Mind Flay just before Great Heal | 23954 completes with interrupts used under 10 s before |
| Healers dry in phase 2 | `$.mana` of healers below 10 percent before 100 s |
| The spot is wet or the walk back fails | `path` or `pathshort` lines, or `.harness ground` once someone is inside |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
