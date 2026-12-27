# Azuregos (Azshara, world boss)

Status: logic written and checked by its author; not built on the Pi, not reviewed independently, not
pulled. The liquid and path probes at the pull spot are also still to do (see Positions).

**Can we kill him? On these estimates, yes, with a thin margin.** 916,025 health is about 2.5 Kazzaks. He
has no enrage and nothing heals him, so our damage only has to outlast our healers. Estimated kill: 200-220
seconds at 4,200-4,650 damage a second. Estimated healing needed: 340,000-400,000, against 421,000
delivered on Ragnaros. Healer mana closes with about ten percent to spare. That assumes the bot changes
below: without them the casters stand inside Arcane Vacuum, frost mages lose three quarters of each
Frostbolt, and nobody steps out of Manastorm. **A wipe costs fifteen minutes**, see Mark of Frost.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 6109 | Azuregos | 3 (world boss) | 63 | 916,025 (3,331 x 275) | EventAI, no C++ script | 61090 | Mana 47,350. Armour 4,712 (x1.3). Melee 127.7 x 20.45 = ~2,610 per 2.0 s swing before armour. Resistances: frost 300, arcane 300, fire/nature/shadow 126. `school_immune_mask` 64: immune to arcane. `immunity_flags` 8 (cast speed only), so **he can be taunted**. `mechanic_immune_mask` 651116543: immune to interrupts, stuns, snares, fears, silences and more |

- **No C++ script.** `creature_spells` 61090, `creature_ai_events` 610900 (aggro yell) and 610901 (kill yell), aura 23184 from `creature_template`. Core code: Arcane Vacuum and Aura of Frost in `SpellEffects.cpp`, Mark of Frost in `SpellAuras.cpp`.
- **He is neutral** (faction 7) and does not aggro on sight. Any attack starts the fight. His gossip (menu 6626) also starts it, by turning him to faction 14 and onto the talker. **Every `IsHostileTo` test in the bot code answers no for him** unless he was started by the gossip.
- **He is huge**: combat reach 17.5, bounding radius 1.75 (`creature_display_info_addon` 11460). A thirty yard spell reaches him from 49 yards of his centre, and he hits from about 20.
- **Spawn:** creature guid 52349, map 1, (2680.7, -6159.5, 98.2). Walks a 75-point loop without pauses (`creature_movement_template`). Respawn 259,200-604,800 s (3-7 days). Patches 1-10.
- **Up now:** yes, no `creature_respawn` row on 2026-12-27: never killed on this server.
- **Linked or summoned creatures:** none in his data. Spirit of Azuregos (15481) walks the same loop and is a quest NPC. Elite Cliff Breakers and Cliff Walkers (level 55, detection 20 yd, wander up to 70 yd) and non-elite Mosshoof Coursers share the ground.

## Mechanics

Server values from `creature_spells` 61090 and the newest `spell_template` row at or below build 5875. Radii, cast times and durations from the 5875 DBCs. Areas are measured from his centre to the player's, with no combat reach (`SpellNotifierCreatureAndPlayer`).

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Arcane Vacuum | 21147, dummy, 45 yd (radius 11), instant | Everyone within 45 yd: threat to zero, then teleported to his feet (21150). First at 20 s, then every 30-45 s | No data | wiki and Thottbot guide: ~30 yd, about every 45 s, threat wiped, players out of range keep their threat and he goes to them. Classic client: 45 yd. DBM: first 6-12 s, 16-35 s apart | Radius: sources conflict, client data agrees with the server. Timer: near |
| Chill | 21098, frost damage, 25 yd (radius 20), instant | 744-956 frost, time between swings x4 (aura 138, -301), movement -41%, 30 s, **magic**. 14 s, then every 22-29 s | No data | 25 yd, same numbers, about every 30 s, "can be dispelled" | Matches |
| Frost Breath | 21099, frost damage and stun, 30 yd cone (target 24), 2 s cast | 850-1,150 frost and a **5 s stun** on everyone in front, tank included. No dispel type. 12 s, then every 10-20 s | No data | ~900, wide cone, ~5 s freeze, about every 30 s. DBM 10-40 s | Matches; more often than the guide says, inside DBM's range |
| Manastorm | 21097, persistent area (DynamicObject), 2 s cast, 60 yd range | On a random attacker, 8 yd (radius 14), 10 s: about 448 frost and 576 mana every 2 s at level 63 (7 and 9 per caster level). 16 s, then every 11-22 s | No data | ~400 frost a second and a heavy drain; 8 yd, 10 s | Period per-second figure is about double |
| Reflection | 22067, aura 28 at 100%, 10 s, on himself | Every reflectable spell comes back. Dispel type magic, but Purge and Dispel Magic are reflectable themselves. 21 s, then every 20-35 s | No data | 10 s, 100%. Raids wand through it. No source says it was purged | Matches |
| Cleave | 19983, weapon damage +50, chain 10 | His victim and up to nine near them. 7 s, then every 7 s | No data | +100, "one extra target" | Target count harder than the one period claim, spell data agrees with the server |
| Mark of Frost | 23183 every 10 s on everyone within 100 yd; on death 23182, 15 min, persists through death | Whoever dies near him is marked for fifteen minutes | No data | 15 min on players he kills | Matches |
| Aura of Frost | 23185 every 3-5 s in combat, 100 yd | Anyone with the Mark is stunned 90 s (23186). Also ends bandages, sitting and stealth for everyone | No data | Freezes the marked; pulse and length conflict (20 s and 45 s, or 5 s) | Same outcome: a marked player is out of the fight |
| Summon Player | 21150, only when he cannot reach his target | Pulls his target to him | No data | not mentioned | Unknown |
| Melee | 2.0 s | ~2,610 before armour | No data | 500-800 on a tank, crushing 1,000-1,200 | Consistent: Kazzak's 2,300 did 577 a landed swing to Grav |
| Enrage | none | none | | none; kills took over half an hour early on | Matches |

**Classic Era logs: none.** WarcraftLogs has no world boss encounter in any vanilla zone (zone list read 2026-12-27).

Sources:

- https://warcraft.wiki.gg/wiki/Azuregos_(tactics) -- strategy, 1.4 and 1.8 changes, neutral start, stop damage and healing for about 5 s after a teleport.
- https://warcraft.wiki.gg/wiki/Talk:Azuregos -- an undated player guide copied from Thottbot; the only period source with numbers.
- https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Azeroth/Azuregos.lua -- timer samples, version not stated.
- https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/HEAD/World_Classic/Azuregos.lua -- Era module.
- https://www.wowhead.com/classic/spell=21147 (and 21098, 21099, 21097, 22067, 23182, 23186) -- Classic client spell data.
- https://blizzardwatch.com/2016/08/30/wow-archivist-world-bosses-mon/ -- early kill lengths.
- Not readable: icy-veins and warcrafttavern (403), fandom (402). No raid size was found in any page that opened.

## Server defects and decisions

Nothing was changed. These differences are for the user to decide. None is a proven defect: the only
period source with numbers is one player's guide.

| Difference | Here | Sources |
|---|---|---|
| Aura of Frost's stun on the marked | 90 s, pulsed every 3-5 s over 100 yd: permanent | ~45 s every 20 s within ~45 yd (guide); 5 s (client data) |
| Mark of Frost out of combat | Anyone who dies within 100 yd, to anything, is marked; the code has a TODO for it | players he kills |
| Cleave targets | up to 10, every 7 s | one extra target (guide) |
| Frost Breath interval | 10-20 s | about 30 s (guide), 10-40 s (DBM) |
| Arcane Vacuum interval | 30-45 s | about 45 s (guide), 16-35 s (DBM) |
| Manastorm tick | ~448 frost every 2 s | ~400 every second (guide) |

## Strategy

**Vanilla.** One tank, everybody at his sides, all damage and healing stopped for about five seconds after each teleport so that the tank is first back on an empty threat list. Casters run out of the pile, wand through Reflection, and drink in turns after a teleport. The guides insist that nobody stands outside the teleport, because whoever does keeps their threat and he runs to them.

**What we do instead, and why.** He can be taunted here, and a taunt puts the tank level with the top of the list. So damage dealers at range stand *outside* the vacuum (46-48 yards of his centre, still inside spell range because of his size), keep their threat, and hold fire until a tank has him. They then never run in and out, never stand in the pile for a Cleave, and are never in Chill or the breath. Our bots already recover a boss this way: after each of Shazzrah's threat wipes on 2026-12-26 he hit nobody but a tank.

Healers cannot stand that far out and reach the tank all round him. They stand outside 30 yards, which clears Chill and the breath, and accept being vacuumed.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | Before this change | Now |
|---|---|---|---|---|---|
| Arcane Vacuum: no threat, pile at his feet | Everyone in 45 yd | He turns on whoever acts first | Stops ~5 s, runs out | Every caster stood inside it | Ranged stand outside (`GetBossRings`). Damage holds until a tank has him (`IsWaitingForTankAfterWipe`). Healers walk out round his front (`EscapeBossPulse`) |
| A caster is top threat after it | One caster | ~2,000 a swing on cloth | Kept inside the Vacuum on purpose | The tank would have walked out of his front before taunting | Taunt is the tank's first act (`TauntSplitRingBoss`); another tank covers a stunned one (`CoversStunnedMainTank`) |
| Chill | Everyone in 25 yd | ~850, and quarter-speed swings | Dispel, or melee step out | Dispelled (`IsWorthDispelling`, world boss rule) | Same; ranged and healers are outside it |
| Frost Breath | Everyone in front, 30 yd | ~1,000 and 5 s stunned | Stands at his sides | Nothing | Melee and off-tanks behind (`StayOutOfFrontalCone`). The tank takes it: accepted, ~70 a second |
| Manastorm | 8 yd round a random attacker | 2,240 frost, 2,880 mana | Walks out | Never seen: the scan asked `IsHostileTo` | `ReadGroundHazard` takes a fighting neutral creature's patch |
| Reflection | Whoever finishes a cast | A Fireball back on the mage | Stops, wands | A cast in progress finished; the wand was cancelled on a full mana bar | `StopCastIntoReflection`, `IsWandHeldBackByMana` |
| Frost resistance 300 | Frost mages | ~75% of a Frostbolt | Casts fire | Frostbolt only | Fireball, then Scorch (`IsFrostWastedOn`) |
| Mark and Aura of Frost | The dead, once raised | A soulstone or Ankh on a stunned body | Stays dead | Used them | Refused near him in combat (`FindNoCombatResurrectionBoss`) |
| Cleave | His victim and up to 9 near | ~1,500 each | Stands behind | Nothing | Same step as the breath, 170 degree front |
| Summon Player | His unreachable victim | One player at his feet | n/a | n/a | Accepted: open ground |

## Budgets

Estimates, scaled from measured fights: Kazzak (6,630 damage a second for 55 s), Ragnaros (491,000 taken,
421,000 healed, 148 s, six of eleven healers dry at the end), Shazzrah (176 s, threat wiped every 42 s).

- **Damage.** Armour as Kazzak's. Frost mages move to fire, which costs ~31% to resistance. Casters lose
  about a third of their casting time to Reflection. 4,200-4,650 a second, **200-220 s**. No timer to beat.
- **Healing.** Tank ~400 a second, Chill on ~17 melee ~480, Manastorm 110-300, Vacuum piles and Cleave up to
  ~270: ~1,500 a second, **~340,000**, or ~400,000 with mishaps.
- **Mana.** ~94,000 for that healing at 3.3 a point, ~25,000-28,000 to dispel ~8 Chills, ~5,000 drained:
  **~124,000 needed, ~135,000-140,000 available** (twelve healers ~84,000, runes and potions ~32,000, the
  rest regeneration and totems). Leaving Chill on would cost 1,000-1,500 damage a second and a fight
  past 300 s, which is dearer.
- **Threat.** Zeroed every 30-45 s inside 45 yards. Taunt gives the tank his current victim's threat. The
  reference is the tank holding him (`MeasuresThreatAgainstHolder`): against a main tank with a sliver, the
  raid would be capped at the sliver.
- **Resistances.** Every spell is frost. Frost Resistance Totem per party; no gear set is planned.

If mana runs short, the levers are runes, potions and Greater Frost Protection Potions, which bots do not
drink on their own.

## Bot logic

- **Tactics entry** (`AddAzuregos`, map 1): front 22 yd and 170 degrees; standoff 46 ranged, 31 healers;
  second tank on threat; Frost Resistance Totem; Manastorm as a ground hazard.
- **Lookups** (`DungeonTactics.cpp`): `GetBossRings` (45 ranged, 30 healers, new `healerRadius`),
  `HoldsForTankAfterThreatWipe`, `MeasuresThreatAgainstHolder`, `GetNoCombatResurrectionEntries`.
- **`PartyBotAI.cpp`**: every block between `// Azuregos: begin` and `// Azuregos: end`.

**Engaging a neutral boss.** Nothing in the pull asks `IsHostileTo`. `BeginPull` and target choice use
`IsAttackableHostileTarget`, which rests on `WorldObject::IsValidAttackTarget`: neutral both ways is allowed
because his faction (7, "Creature") has no reputation entry (`reputation_list_id` -1). Enemy scans use
"not friendly". The puller's shot puts him in combat; the rest pick him up as an attacker of a group member
(`SelectPartyAttackTarget`). The pull hold ends when he can hit whoever he is on (`ShouldBreakHold`),
because he stops ~20 yards short and the ordinary twelve yard test might not come true before its
45 s timeout.

**During Reflection.**

| Who | What |
|---|---|
| Mage, warlock | Cast in progress dropped (`StopCastIntoReflection`), new ones refused (`CanTryToCastSpell`), wand instead (`WandIntoReflection`). A cast that ends before the bot's next tick still comes back |
| Hunter | Shots carry on: a ranged attack is not reflected. Reflectable spells are refused |
| Warrior, rogue | Carry on. A poison proc is a spell and can come back on the rogue: small, accepted |
| Healers | Heal and dispel friends as normal. Purge is refused: it would be reflected |
| Pets | Never sent at him: `UpdatePetCombat` keeps the pet of a ranged owner passive while the ring applies |

**The ten seconds after Arcane Vacuum.**

| Who | What |
|---|---|
| Main tank (Grav) | At his feet, target kept. Taunts on its next tick, then builds threat. If he is out of reach, chases and taunts on arrival |
| Off-tanks | If the main tank is stunned, the lowest guid not stunned taunts. Otherwise to his back, then second on threat |
| Melee | Swings and abilities held until a tank has him (12 s at most); walk to his back meanwhile |
| Ranged outside 45 yd | Not moved, keep their threat, hold fire until a tank has him, then are throttled under its threat. The one he turns on moves to the tank once he can hit it |
| Healers | Walk ~30 yards out in ~4-5 s, round his front, to where the tank is in reach. Instants only on the way, then normal healing |

`tactic` lines to read: `vacuumtaunt`, `covertaunt`, `holderthreat`, `pulse`, `ringspread`, `reflectstop`,
`reflectwand`, `firenotfrost`, `noselfres`.

**Positions.** The ring follows him; the only fixed spot is where to wait. His patrol crosses
**(2465, -6140), about z 104**, repeatedly (points 13-14, 28-30, 51, 64-67). From the server's map files the
ground stays within about 5 yards of level out to 48 yards. Two to four elites spawn within 80 yards.
**Not checked: liquid, trees and rocks, and the path.** The probes need a character on map 1:

```
.harness ground <char> 2415 -6190 2515 -6090 10 104
.harness path <char> 2465 -6140 104
```

Every point should report liquid=0. If not, wait at another crossing of the loop.

## Timeline walk

From the code, with the raid together at the spot and the elites cleared.

- **0 s.** Grav shoots; everyone else is held. He runs in at ~12 yd/s and the hold ends when he can hit Grav.
  Ranged (~7 s) and healers walk out to their rings.
- **0-8 s.** Opening hold on all damage. Off-tanks close; melee go to his back.
- **7 s, then every 7.** Cleave on Grav and whoever is beside him.
- **12 s.** First Breath. Grav is stunned 5 s and still has the threat.
- **14 s.** First Chill, on melee and tanks. Six priests need ~4-5 s for ~17 dispels.
- **16 s.** First Manastorm, on a random attacker; everyone within 8 yards steps out.
- **20 s.** First Vacuum: the table above.
- **21 s.** First Reflection, 10 s: the table above.
- **22-32 s.** Second Breath. **The bad overlap:** a Vacuum pile not yet clear of his front is stunned
  with Grav, and an off-tank has to taunt.
- **27-38 s** second Manastorm; **36-43 s** second Chill; **41-56 s** second Reflection; **50-65 s** second
  Vacuum. Taunt is ready for each one.
- **To the end.** 5-7 Vacuums, ~8 Chills, ~7 Reflections. Healer mana is lowest from ~150 s.
- **A death** is out for the fight. **A wipe** marks everyone for fifteen minutes.

## Review

Author's pass only. It found and fixed: a pull hold that might not lift; the tank walking out of his front
before taunting; nobody taunting while the main tank is stunned; the reflection wand cancelled every tick; a
standoff search failing every tick at 46 yards. `clang++ -std=c++14 -fsyntax-only` passes on the changed files
with a stub `mysql.h`. An independent review and the Pi build have not been done.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| He reaches a caster before the taunt, or Taunt is resisted | Melee hits on a non-tank within 5 s of a 21147 cast |
| Healer mana | `fightsum` mana at 0 for several healers before he is under 30 percent |
| Tank under-healed while healers walk out | Tank deaths 1-6 s after 21147 |
| Ranged stand 47.5-48 yards out with a 49 yard limit | Cast refusals for range |
| Raid throttled after each Vacuum | Threat refusals in `skips`; damage under ~4,000 a second |
| Ring routes refused near wandering elites | `pulsestuck` lines; Breath or Chill damage on healers |
| Manastorm still not left | More than two ticks of 21097 on one player; no `cloudstep` lines |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
