# Molten Core server-behaviour audit C: Majordomo Executus, Flamewakers, Ragnaros, Sons of Flame

Scope: Majordomo Executus (12018), Flamewaker Elite (11664), Flamewaker Healer (11663), Ragnaros (11502), Son of Flame (12143), Flame of Ragnaros (13148), and the matching `instance_molten_core.cpp` state handling.
Research only. Nothing in the repo or databases was changed.

## How the values were established

- **Scripts:** `src/scripts/eastern_kingdoms/burning_steppes/molten_core/` (abbreviated `domo.cpp`, `rag.cpp` and `inst.cpp` below).
- **World DB:** queried read-only on the development server.
  - `spell_template` rows use the highest build at or below 5875.
  - Cast-time, duration, radius and range indices were decoded from the server's own 1.12.1 DBCs (`~/server/data/5875/dbc/SpellCastTimes|SpellDuration|SpellRadius|SpellRange|Lock.dbc`):
    - cast 1=0 ms, 3=500 ms, 4=1000 ms, 7=10000 ms, 25=2900 ms
    - radius 9=20 yd, 12=100 yd, 20=25 yd, 21=35 yd
    - duration 1=10 s, 5=300 s, 21=infinite, 28=5 s, 30=30 min, 31=8 s, 39=2 s
    - range 34=25 yd, 35=35 yd, 36=45 yd
- **Engine semantics checked:**
  - `CF_TRIGGERED` skips the cast time (`ScriptCommands.h:388`).
  - `CF_AURA_NOT_PRESENT` checks only the explicit target (`Creature.cpp` TryToCast).
  - Creatures get no GCD on these spells (`StartRecoveryTime` is 0 and `SpellCaster::AddGCD` returns early).
  - Aura stacking adds a stack for each application when `StackAmount` is non-zero (`Unit.cpp:3399-3402`).
  - Separation Anxiety ticks every 5 s and range-checks against the caster (`SpellAuras.cpp:1676, 6410`).
  - Majordomo carries `CREATURE_STATIC_FLAG_UNKILLABLE` (static_flags1 0xC089100C), so he stops at 1 HP.
  - Ragnaros carries `SESSILE` (0xC0891160), so he is rooted.
- **External references:**
  - **BigWigs Classic** ([Majordomo.lua](https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/master/MoltenCore/Majordomo.lua), [Ragnaros.lua](https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/master/MoltenCore/Ragnaros.lua)) and **DBM-Vanilla** ([Majordomo.lua](https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/Majordomo.lua), [Ragnaros.lua](https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/Ragnaros.lua)).
    - Their timers come from WoW Classic 2019 (1.13, running 1.12 server logic).
    - They only time spells that show in the combat log, so a spell they do not log is not evidence that the spell is absent.
  - **cmangos-classic** ([boss_majordomo_executus.cpp](https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/AI/ScriptDevAI/scripts/eastern_kingdoms/molten_core/boss_majordomo_executus.cpp), [boss_ragnaros.cpp](https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/AI/ScriptDevAI/scripts/eastern_kingdoms/molten_core/boss_ragnaros.cpp)) and **cmangos classic-db** ([Full_DB ClassicDB_1_12_1_z2815](https://github.com/cmangos/classic-db/tree/master/Full_DB)).
    - This is another emulator. It is used as a second opinion and is not proof.
  - **Warcraft Wiki** ([Ragnaros (tactics)](https://warcraft.wiki.gg/wiki/Ragnaros_(tactics)), [Majordomo Executus](https://warcraft.wiki.gg/wiki/Majordomo_Executus)).
    - These pages include the 1.x patch-note history.
  - Not usable here:
    - web.archive.org could not be fetched by this tool.
    - Wowhead and icy-veins return 403.

---

## Top findings (gameplay-affecting MISMATCHes, most severe first)

1. **Encouragement over-stacks on the adds** (`domo.cpp:155-167`).
   - Spell 21086 is a 100 yd AoE: target A 22 / B 7, filtered to 11663/11664 by `spell_script_target`. It gives +8% damage done per stack, with `stackAmount`=10.
   - The script casts it once *per living add* on every add death. Each of those casts lands on every add, so each add gains N stacks per death, where N is the number of living adds.
     - After the 1st kill, all 7 survivors have 7 stacks (+56%).
     - After the 2nd kill they are at the cap of 10 (+80%).
   - The code comment and cmangos both apply it once per death.
   - **Fix:** cast it once per death, `DoCastSpellIfCan(m_creature, SPELL_ENCOURAGEMENT, CF_TRIGGERED)`, outside the per-add loop.
2. **Teleport cadence** (`domo.cpp:115, 506-527`).
   - The server uses one shared timer: first 10-30 s, then 20-30 s. Each time it is a coin flip between the current-target teleport (20534) and a random-target teleport (20618).
   - Classic logs show 20534 on the tank:
     - first at 15.8-21.1 s (DBM `timerTeleportCD:Start("v15.8-21.1")`) or ~20 s (BigWigs `CDBar(20534, 20)`)
     - then every 25.9-30.8 s (DBM) or 25-30 s (BigWigs)
     - each one followed by a threat reset
   - On the server the tank teleport therefore comes half as often and irregularly (gaps of 40-60 s or more), and random raid members are teleported instead.
   - **Fix:** run 20534 on its own timer, initial 16-21 s and repeat 26-31 s. The existence of the random teleport 20618 in 1.12 is UNVERIFIED: cmangos keeps it on a separate timer, and neither addon logs it.
3. **Might of Ragnaros fires about twice as often as it should** (`rag.cpp:140, 458`).
   - The server uses first 10-15 s, repeat 9-14 s.
   - Wiki: "targets a random player with a mana bar and knocks back all players ... within ~20 yards. Cooldown 20-30 seconds". cmangos uses 11 s, then 11-30 s.
   - Each cast drops Intense Heat (21155): 2000 Fire damage plus a 20 yd knockback, centred on a healer or caster.
   - **Fix:** change the repeat to `urand(20000, 30000)`.
4. **Wrath and Might timers do not re-arm on emerge** (`rag.cpp:330-337`).
   - Both timers freeze during submerge and resume with whatever was left, so a knockback can land the moment he emerges.
   - Classic: knockback 26 s after emerge (DBM `timerWrathRag:Start(26)`, BigWigs `CDBar(20566, 27)`). cmangos uses 20 s.
   - **Fix:** in the emerge block, set `m_uiWrathOfRagnarosTimer = urand(25000,30000)` and `m_uiMightOfRagnarosTimer = urand(20000,30000)`.
5. **Flamewaker Elite Fireball is far more frequent, and hits random targets** (`creature_spells` 116640 slot 2: 20420, prob 60, castTarget 4 (random), repeat 4-5 s).
   - That is roughly one 1275-1725 damage Fireball per Elite every ~7 s, on random raid members.
   - cmangos classic-db uses 11-24 s initial, 12-23 s repeat, on the current victim. The wiki lists only Fire Blast and Blast Wave for the Elites.
   - Verdict: MISMATCH against cmangos and UNVERIFIED against retail. The extra pressure on healers is substantial.
6. **Ragnaros stays targetable and attackable while submerged** (`rag.cpp:366-370`).
   - The server applies only the visual aura 20567 and the immunity/pacify aura 21859 (all schools immune). There is no stealth aura (21107) and no `UNIT_FLAG_NOT_SELECTABLE`.
   - Players and bots can keep auto-attacking a 0-damage target instead of the Sons.
   - cmangos adds 21107 plus the uninteractible flag.
   - **Fix:**
     - On submerge, add `m_creature->AddAura(21107)` and `SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE)`.
     - Remove both on emerge and in `Reset()`.
7. **Magma Blast grace timer accumulates** (`rag.cpp:472-507`).
   - The 2000 ms timer only counts down while nobody is in melee, and it only re-arms to 3000 after a blast has happened.
   - So short no-melee windows add up: after a knockback the tank returns at 1.5 s and leaves 500 ms on the timer, and the next knockback produces a 6000-damage blast after 0.5 s.
   - **Fix:** set `m_uiMagmaBlastTimer = 3000` whenever `m_bInMelee` is true, not only when `HasYelledMagmaBlast` is set.
   - The exact grace in 1.12 is UNVERIFIED. cmangos uses about 1-1.5 s of continuous no-melee.
8. **Aegis of Ragnaros is re-cast every update tick below 50%** (`domo.cpp:481-482`).
   - There is no aura or cooldown check, so the 30000 absorb refreshes every tick.
   - Low impact, because Majordomo is unkillable by static flag anyway. cmangos casts it on aggro, then every 25-30 s only when the aura is absent.
   - **Fix:** add `CF_AURA_NOT_PRESENT`.
9. **Magic Reflection / Damage Shield: first cast at 30 s fixed** (`domo.cpp:114`).
   - Classic: 25.6-30.7 s (DBM) or 27 s (BigWigs). Minor.
   - **Fix:** initial `urand(25000, 30000)`.
10. **Lava Burst frequency** (`rag.cpp:142, 224-255`).
    - The server fires waves of 3 bursts every 15-20 s (2-4 s apart). Each burst is GO 178088 → spell 21158: 925-1075 Fire damage in a 35 yd radius. Bursts also continue while Ragnaros is submerged.
    - cmangos fires a single burst every 5-25 s and stops during submerge. Patch 1.5: "these lava eruptions occur less frequently, do less damage".
    - Verdict: UNVERIFIED. It is likely heavier than retail, but no 1.12 timing source was found.

Verified MATCHes that matter:

- **Submerge cycle:** 3 min / 90 s, 8 Sons. He emerges early when every Son is dead *or banished*; the wiki confirms banished Sons count as defeated.
- **Melee priority:** the server's `CheckForMelee` matches the wiki: "will always attack players who are in melee range first, regardless of their position on his hatelist".
- **Wrath:** instant cast, 25 yd, 1000 damage, ~25-30 s.
- **Magma Blast:** 1 s cast, 6000 damage, random target when nobody is in melee.
- **Summon Ragnaros:** a real 10 s cast.
- **Domo kill to Ragnaros active:** exactly 10 s, matching BigWigs.
- **Runes and Majordomo spawn:** 7 runes, Lucifron optional, opened only with Aqual or Eternal Quintessence. The Ragnaros 2 h despawn (patch 1.4) and the Sons despawning on a wipe (patch 1.3) both match.

The Onyxia class of bug (a warning cast fired *triggered*, so its cast time never plays) was checked for every non-instant spell in scope and **not found**. Every cast-time spell here is cast without `CF_TRIGGERED`:

| Spell | Cast time |
|---|---|
| Summon Ragnaros 19774 | 10 s |
| Elemental Fire (kill) 19773 | 0.5 s |
| Magma Blast 20565 | 1 s |
| Might of Ragnaros 21154 | 0.5 s |
| Ragnaros Emerge 20568 | 2.9 s |
| Majordomo Teleport Visual 19484 | 1 s, cast `CF_FORCE_CAST` only |
| Elite Fireball 20420 | 1 s, spell list castFlags 0 |
| Healer Shadow Bolt 21077 | 0.5 s, castFlags 0 |

---

## Majordomo Executus (12018)

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Spawn condition | `inst.cpp:737-831`: each rune's `GOHello` requires its boss DONE (else blocked). When all 7 rune states are DONE, he is summoned at 758.1,-1176.7 with yell 7566. Lucifron has no rune. Rune lock 1459 (Lock.dbc) needs item 17333 Aqual Quintessence or 22754 Eternal Quintessence (both spell 21358). | Wiki: spawned "after the raid has deactivated the runes"; Lucifron "not linked to any runes"; Aqual Quintessence with Honored Hydraxian ([link](https://warcraft.wiki.gg/wiki/Majordomo_Executus)) | MATCH | - | - |
| Adds | `domo.cpp:68-78, 347-367`: 4 Elites + 4 Healers summoned `TEMPSUMMON_DEAD_DESPAWN`. Pulling any one links all of them (`inst.cpp:260-288`, 150 yd). | Wiki: four Healers and four Elites | MATCH | - | - |
| Aggro | `domo.cpp:228-252`: yell 7612, Separation Anxiety on the adds, Aegis triggered on self | cmangos same | MATCH | - | - |
| Aegis of Ragnaros 20620 | Instant, 300 s, absorbs 30000 (all schools), 250 damage shield. Cast on aggro, then `domo.cpp:481-482` re-casts it **every tick** while HP < 50% with no aura check. Majordomo is also `UNKILLABLE` (stops at 1 HP). | Wiki: absorbs 30000, 5 min. cmangos: on aggro + every 25-30 s if absent, plus death prevention | MISMATCH (minor) | Low: he cannot die either way, and below 50% damage on him is fully absorbed | `domo.cpp:482` → `DoCastSpellIfCan(m_creature, SPELL_AEGIS_OF_RAGNAROS, CF_AURA_NOT_PRESENT)` |
| Magic Reflection 20619 / Damage Shield 21075 | `domo.cpp:114, 485-503`: first at 30 s, then every 30 s, picking one at random. Both are instant, 10 s, 100 yd AoE on the adds only (script target 11663/11664). Reflection reflects 50% of spells; Damage Shield deals 100 Arcane. Cast once per living add, which only refreshes the same AoE, so harmless. | BigWigs: first 27 s, then 30 s, 10 s duration. DBM: first 25.6-30.7 s, repeat 30.7 s, 10 s | Repeat and duration MATCH. First cast MISMATCH by about 3 s | Minor | `domo.cpp:114` `Reflection_Timer = urand(25000, 30000)` |
| Teleport (tank) 20534 | `domo.cpp:115, 506-527`: one timer, first `10000+rand%20000` (10-30 s), repeat 20-30 s. 50% chance it is 20534 on the current victim, 50% 20618 on a random attacker. Both are instant, 45 yd, to the coals at 736.5,-1176.4 (`spell_target_position`). | DBM: 20534 (tank icon) first 15.8-21.1 s, repeat 25.9-30.8 s. BigWigs: first 20 s, repeat 25-30 s. Wiki: "usually teleports the closest player" | MISMATCH | High: halves and randomises tank teleports, and moves random raid members into the pit | Give 20534 its own timer, `urand(16000,21000)` initial and `urand(26000,31000)` repeat |
| Teleport (random) 20618 | As above, 50% of procs | Neither addon logs 20618. cmangos keeps it on a separate timer (first 30 s, 25-30 s) | UNVERIFIED | Medium | If kept, give it its own independent timer (cmangos pattern) |
| Threat reset after teleport | `DoResetThreat()` after a successful teleport | BigWigs comment: "Stupid threat reset" after Teleport. cmangos casts Hate to Zero 20538 (100 yd AoE) | MATCH | - | - |
| Hot coals damage | GO 177000 "Hot Coal" is type 0 (door), visual only. No damage source in the pit. | Spell text: "Teleports an enemy into the midst of burning coals". No damage number in any source found. cmangos also has no damage source. | UNVERIFIED | Possibly high if retail burned the teleported player | Research needed before changing |
| Encouragement 21086 | `domo.cpp:155-167`: on each add death, cast once per living add. The spell is a 100 yd AoE on the adds: +8% damage done and +scale, `stackAmount` 10, 30 min. Each cast stacks on every add, so N stacks per death. | Code comment and cmangos: one cast per death | MISMATCH | High: the adds reach +56% to +80% damage after 1-2 kills | Replace the loop with a single `DoCastSpellIfCan(m_creature, SPELL_ENCOURAGEMENT, CF_TRIGGERED)` per death |
| Polymorph immunity (21087) | `domo.cpp:169-184`: when 4 or fewer adds are alive, Immunity is cast (polymorph immunity, script target Healers only). Healers' `mechanic_immune_mask` lacks polymorph; Elites have it. | Wiki: patch 1.3 "make the Flamewaker Healers immune to polymorph at the appropriate time"; "sheeping is disabled after 4 of the adds die". cmangos same. | MATCH | - | - |
| Separation Anxiety 21094 → 21095 | Cast on aggro onto the adds (100 yd). Ticks every 5 s; an add further than 100 yd from Majordomo gets 21095: +200% damage done and polymorph immunity for 5 s. | Wiki: patch 1.3 "Bringing Flamewaker Healers too far away ... immune to Polymorph". cmangos same. | MATCH | - | - |
| Last add | `domo.cpp:185-201`: yell 8545 plus Champion 21090 (+50% haste, scale) on the survivor | Wiki quote "You think you've won already?..." at the seventh add death. cmangos same. | MATCH | - | - |
| Submit / end | `domo.cpp:202-210, 214-218, 370-459`: when all 8 are dead he becomes DONE, evades, turns friendly, plays the defeat lines at about +2.4 s, +7.7 s and +8.6 s, then teleports to Ragnaros about 17.6 s later and enables gossip. The Cache of the Firelord respawns (`inst.cpp:449-452`). | Wiki: "submit ... when all the adds are dead". cmangos dialogue timings 0 / 7.5 / 8 / 21.5 s | MATCH (timings within about 3 s, cosmetic) | Cosmetic | - |
| Wipe / reset | `SelectHostileTarget` evades, `Reset()` despawns and re-summons the adds, and TYPE_MAJORDOMO returns to NOT_STARTED | Standard | MATCH | - | - |
| Ragnaros summon RP | `domo.cpp:290-341`, one step per second after gossip: Summon Ragnaros 19774 cast normally (10 s cast bar) at +6 s, Ragnaros spawned at +28 s, lines at +36, +50 and +60 s, Elemental Fire 19773 (0.5 s cast, instakill) at +76 s. Ragnaros goes active 10 s after the hit (`rag.cpp:179-184, 272-303`). Total from the summon cast start to active is about 80.5 s. | BigWigs: `warmupTimer` 83 s from the Summon cast start ({73,83} at cast success); "exactly 10 seconds for combat to start after Majordomo dies". DBM 83 s. | Kill to active MATCH. Total MISMATCH by about 2.5 s early | Cosmetic / minor | Optionally stretch the DomoEvent steps by about 3 s |

## Flamewaker Elite (11664) and Flamewaker Healer (11663)

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Elite Fire Blast 20623 | `creature_spells` 116640 slot 1: random target, 9-11 s initial, 9-12 s repeat. Instant, 20 yd, 1080-1320 Fire. | cmangos classic-db: 9-11 s / 9-12 s. Wiki tooltip "841 Fire damage" (different value, source era unknown) | Timers MATCH (vs cmangos). Damage UNVERIFIED | - | - |
| Elite Fireball 20420 | Slot 2: probability 60, random target, 0-5 s initial, 4-5 s repeat. 1 s cast (not triggered), 1275-1725 Fire. | cmangos classic-db: 11-24 s initial, 12-23 s repeat, on current victim. The wiki does not list Fireball for Elites. | MISMATCH vs cmangos, UNVERIFIED vs retail | High (constant random-target Fireballs) | `creature_spells` 116640: `castTarget_2` 4→1, `probability_2` 60→100, `delayInitialMin/Max_2` 11/24, `delayRepeatMin/Max_2` 12/23 |
| Elite Blast Wave 20229 | `creature_ai_events` 1166401: when the victim is within 0-8 yd, every 11-14 s. Instant, 693-806 Fire, 50% snare for 8 s. | Wiki: 694-806 damage, 50% for 8 s. cmangos: timer 17-31 s / 22-37 s | Damage MATCH. Timer UNVERIFIED (more frequent than cmangos) | Low to medium (melee and tank damage) | Optionally set the repeat to 22-37 s |
| Healer Shadow Bolt 21077 | Slot 1: random target, 6-8 s / 6-17 s, 0.5 s cast (not triggered), 1350-1650 Shadow | cmangos: same timers, on current victim | Timer MATCH. Target MISMATCH (random vs victim) | Medium (ranged and healers take bolts) | `castTarget_1` 4→1 if cmangos is right |
| Healer Shadow Shock 20603 | Slot 2: 9-14 s / 8-12 s, instant AoE around the caster | cmangos same; wiki description matches | MATCH | - | - |
| Healer heal | No heal spell. Dark Mending appears only in SoD modules. | cmangos: no heal either | MATCH | - | - |
| CC rules | Healers: polymorph and stun not immune. Elites: immune to polymorph, stun and interrupt. | Wiki: healers sheepable until 4 adds die | MATCH | - | - |

## Ragnaros (11502)

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Rooted, fire immune | static flag SESSILE, `SetCombatMovement(false)`, `school_immune_mask` 4 (Fire) | Wiki patch 4.2 "No longer immune to fire damage" (so immune in vanilla) | MATCH | - | - |
| Lifetime | `domo.cpp:309-313`: `TEMPSUMMON_TIMED_OR_DEAD_DESPAWN`, 2 h when the patch setting is 1.4 or later | Patch 1.4.0: "stays up 2 hours rather than 1" | MATCH | - | - |
| Intro to active | 7 s after the Elemental Fire hit: yell 7685 and zone combat. 3 s later: remove the immune and unselectable flags | BigWigs: 10 s from Majordomo's death | MATCH | - | - |
| Elemental Fire 20563 → 20564 | Template aura; procs on melee: 2160-2640 Fire plus a DoT for 8 s | Wiki: "2160 to 2640 Fire damage and 600 Fire damage every 1 sec for 8 sec", on the primary target | MATCH (DBC) | - | - |
| Melt Weapon 21387 → 21388 | Template aura, 15% proc chance, durability damage | Wiki: "Randomly deals 1 point of durability damage" | MATCH | - | - |
| Wrath of Ragnaros 20566 | `rag.cpp:139, 426-436`: first 25-30 s, repeat 25-30 s. Instant (not triggered). 1000 Fire plus knockback in 25 yd. Yell 9427. Then `DoResetThreat()` on the **whole** threat list. | BigWigs: 26 s, then 27 s. DBM: 26 s (or 25.9-33.8), repeat 25.9-34.7. Wiki: every 25 s, 25 yd. cmangos: -100% threat only on the targets hit. | Timer, cast and radius MATCH. Threat scope UNVERIFIED | Low: melee priority (below) decides his target anyway; ranged threat is also wiped | Optionally move the reset to `SpellHitTarget` with `modifyThreatPercent(target,-100)` |
| Melee target selection | `rag.cpp:511-593`: current victim if in melee; otherwise the top-threat *player* in melee range gets +100% threat and the old victim -100% | Wiki: "will always attack players who are in melee range first, regardless of their position on his hatelist" | MATCH | - | - |
| Magma Blast 20565 | `rag.cpp:479-508`: after the grace timer (2000 ms at start, 3000 ms after a blast and a melee return), casts on a random non-GM player (pet as fallback) every 2.5 s. 1 s cast (not triggered), 6000 Fire. The grace timer only counts down out of melee and is not re-armed by a melee return unless a blast has already happened, so separate windows accumulate. | Wiki: "6000 Fire damage. 1 sec cast. Cast on random units if Ragnaros cannot melee anyone". cmangos: about 1-1.5 s of continuous no-melee, then every 2.5 s | Behaviour MATCH. Grace accumulation MISMATCH (bug). Grace length UNVERIFIED | Medium: sometimes an instant 6000-damage blast after a knockback | `rag.cpp:472-476`: when `m_bInMelee`, always set `m_uiMagmaBlastTimer = 3000` |
| Might of Ragnaros 21154 → Flame of Ragnaros 13148 → Intense Heat 21155 | `rag.cpp:140, 439-467`: first 10-15 s, repeat 9-14 s, random living mana user on the threat list. 0.5 s cast (not triggered) summons the Flame at the target, which casts Intense Heat on spawn (EventAI 1314801): 2000 Fire plus knockback, 20 yd, target included. Yell 9426 half the time. | Wiki ("ranged" Wrath): "targets a random player with a mana bar and knocks back all players (excluding the target) within ~20 yards", cooldown 20-30 s. cmangos: 11 s, then 11-30 s | Targeting and radius MATCH. Frequency MISMATCH. Target exclusion UNVERIFIED | High: ranged and healer groups are knocked about twice as often | `rag.cpp:458` → `urand(20000, 30000)`; initial `urand(11000, 20000)` |
| Lava Burst (GO 178088 → spell 21158) | `rag.cpp:142, 221-267`: a wave every 15-20 s of 3 bursts 2-4 s apart, each at a random one of 9 fixed points. GO trap spell 21158: 925-1075 Fire, **35 yd** radius. Continues while submerged (`rag.cpp:372`). | Patch 1.5: eruptions "occur less frequently, do less damage, and ... now resistible" (school Fire: resistible, MATCH). cmangos: one burst every 5-25 s via 21908, none while submerged | UNVERIFIED (likely too frequent) | Medium to high (raid-wide Fire damage) | Consider one burst every 5-25 s and none while submerged (cmangos) pending a better source |
| Submerge | `rag.cpp:146-147, 402-423`: 180 s after engage (and after each emerge), triggered 21859 (pacify plus all-school immunity) and visual 20567. Yell 8572 the first time, 8573 after. Stand state custom. 8 Sons. | Wiki, DBM and BigWigs: 3 min, 8 Sons, 90 s submerged | MATCH | - | - |
| Targetable while submerged | No stealth or `NOT_SELECTABLE` while submerged, so Ragnaros can still be targeted and auto-attacked (immune). | cmangos: Ragnaros Submerge 21107 (stealth) plus `UNIT_FLAG_UNINTERACTIBLE` | MISMATCH (vs cmangos) | Medium for bots and players wasting attacks; misleads targeting | Add 21107 and `UNIT_FLAG_NOT_SELECTABLE` at submerge; remove both at emerge and in `Reset()` |
| Emerge | `rag.cpp:322-375`: after 90 s, or when no living Son remains unbanished, casts Emerge 20568 (2.9 s, not triggered) and pauses 2.9 s. | Wiki: "After 90 seconds or once they are defeated ... Ragnaros considers Banished sons as defeated and can resurface prematurely". DBM: "After all 8 die he emerges immediately" | MATCH | - | - |
| Timers after emerge | Wrath and Might keep their frozen remainder. Magma grace is reset to 3 s. Submerge re-armed to 180 s. | DBM and BigWigs: knockback 26-27 s after emerge. cmangos: Wrath 20 s, Might 11-30 s | MISMATCH | Medium (knockback can land on emerge) | Re-arm both in the emerge block (`rag.cpp:330-337`) |
| Threat on emerge | No reset | No source found | UNVERIFIED | - | - |
| Enrage | None | No source mentions an enrage | MATCH | - | - |
| Wipe while submerged | The Sons despawn 10 s out of combat (`rag.cpp:207`); with none left Ragnaros emerges and then evades. Evade reloads the addon (stand state) and strips the auras. | Patch 1.3: "Sons of Flame now despawn when everyone wipes"; "reset properly if the raid wipes while submerged" | MATCH (about a 13 s delay before he evades) | Low | - |
| Wipe / re-engage | Evade, then `Reset()` sets TYPE_RAGNAROS to NOT_STARTED. He stays up (2 h) and is attackable again. | Patch 1.4 note (stays up 2 h) | MATCH | - | - |
| After the 2 h despawn | Majordomo is dead (corpse despawned) and `DATA_DOMO_SPAWNED` is DONE in memory, so nothing can re-summon Ragnaros until the instance or server reloads. | Wiki: "you have 2 hours to defeat him, after which he submerges" (no re-summon rule stated). cmangos respawns Majordomo after 2-3 h next to the lava with the gossip. | UNVERIFIED | Low (only after 2 h of failure) | - |

## Son of Flame (12143)

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Count and positions | 8 at fixed points (`rag.cpp:78-88, 200-219`) | 8 (wiki, BigWigs, DBM) | MATCH | - | - |
| Lava Shield 21857 | Template aura: every 3 s, 21858 burns mana in an area; half the burned mana is dealt as Fire damage | Wiki: "AoE mana burn"; "purely fire-based damage" | MATCH | - | - |
| Double Attack 19818 | Not applied | cmangos classic-db EventAI casts Double Attack plus Lava Shield on spawn | MISMATCH (vs cmangos), UNVERIFIED vs retail | Medium (melee damage from the Sons) | Add 19818 to `creature_template.auras` for 12143, if accepted |
| Initial target | Copies Ragnaros' threat list, then adds +90% threat to one random target and chases it | cmangos: `AttackClosestEnemy` | UNVERIFIED | Medium (Sons run at random players, often casters) | - |
| Summon Player 21727 | EventAI 1214301: when the victim is 15-100 yd away **and** the Son cannot path to it (condition 84 = `CANT_PATH_TO_VICTIM`), it teleports the victim to itself, every 5 s | No source | UNVERIFIED (anti-exploit) | Low (only for unreachable positions) | - |
| Immunities | Fire school immune. Not immune to banish. | Wiki: Sons are banished in common strategy | MATCH | - | - |
| Despawn | `TEMPSUMMON_TIMED_DESPAWN_OUT_OF_COMBAT`, 10 s | Patch 1.3 despawn on wipe | MATCH | - | - |

## Instance state (`instance_molten_core.cpp`) for these bosses

| Mechanic | Server behaviour | Reference | Verdict | Impact | Fix |
|---|---|---|---|---|---|
| Boss state persistence | `Save()` (`inst.cpp:510-521`) persists 10 encounter states and 7 rune states. `Load()` turns IN_PROGRESS into NOT_STARTED. | Standard | MATCH | - | - |
| Rune-state replay on Load | `inst.cpp:711-714` calls `SetData(DATA_RUNE_ACTIVE_0 + 16, i)`, which is type 32 and hits no case. Harmless, because the rune states were already streamed in directly. | - | Bug, no effect | None | Remove or correct the loop |
| `DATA_DOMO_SPAWNED` not persisted | After a reload, the DONE runes are auto-`Use`d (`inst.cpp:612-678`), so Majordomo is re-summoned: in the hall if not yet DONE, otherwise in the Ragnaros chamber with gossip (`inst.cpp:833-844`). | Intended crash recovery | MATCH (by design) | - | - |
| Majordomo respawn | Summoned `TEMPSUMMON_MANUAL_DESPAWN`. There is no respawn after Ragnaros kills him. | cmangos respawns after 2-3 h | UNVERIFIED | Low | - |

## Not verifiable with the sources reachable here

- The vanilla Fireball, Blast Wave and Shadow Bolt rules for the Flamewakers.
- Lava Burst cadence.
- Whether the random-target teleport 20618 existed.
- Hot-coal damage in the teleport pit.
- Sons' Double Attack and initial targeting.
- Ragnaros threat on emerge.

These rest on cmangos alone (another emulator) or on no source at all. Wowhead, icy-veins and the Wayback Machine were unreachable. A 1.12-era combat log, or the archived 2005-2006 WoWWiki pages, would settle them.
