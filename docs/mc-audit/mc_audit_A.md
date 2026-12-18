# Molten Core server-behaviour audit, part A: Lucifron, Magmadar, Gehennas, Garr

Research only. No repo file, database row or service was changed.

## Scope and method

- **Server code read:** `src/scripts/eastern_kingdoms/burning_steppes/molten_core/` (`boss_lucifron.cpp`, `boss_gehennas.cpp`, `boss_garr.cpp`, `instance_molten_core.cpp`).
- **Engine behaviour checked:**
  - `CreatureAI::DoCastSpellIfCan` leads to `Creature::TryToCast`, then `Spell::prepare` (range is checked there). See `src/game/AI/CreatureAI.cpp:83`, `src/game/Objects/Creature.cpp:3966`.
  - The spell-list scheduler is in `CreatureAI::DoSpellsListCasts` (`CreatureAI.cpp:126`). It ticks every 1.2 s. On a failed cast it leaves the cooldown at 0 and retries.
  - `creature_spells` delays are stored in seconds and multiplied by `IN_MILLISECONDS` in `ObjectMgr.cpp`.
  - `EventMap::ExecuteEvent` removes the event (`src/framework/Utilities/EventMap.h:227`).
  - Cast flags are in `Maps/ScriptCommands.h:385`: `CF_TRIGGERED=0x2` (no cast time) and `CF_AURA_NOT_PRESENT=0x20`.
  - Target types are in `ScriptCommands.h:1132`. Select flags are in `CreatureDefines.h:495`.
- **World database (Pi, read only):** `creature_template`, `creature_spells`, `creature_ai_events`/`creature_ai_scripts`, `creature_groups`, `spell_template` (highest build <= 5875), `spell_effect_mod`, `spell_mod`, `spell_script_target`, `gameobject_template`, `broadcast_text`.
- **DBC index values:** decoded directly from the 1.12.1 client DBCs on the Pi (`~/server/data/5875/dbc/`).
  - Cast time: idx1 = 0 ms, idx3 = 500 ms, idx5 = 2000 ms, idx6 = 5000 ms.
  - Duration: 1 = 10 s, 3 = 60 s, 5 = 300 s, 8 = 15 s, 9 = 30 s, 21 = infinite, 30 = 30 min, 31 = 8 s, 32 = 6 s, 35 = 4 s, 86 = 21 s.
  - Radius: 8 = 5, 9 = 20, 10 = 30, 11 = 45, 12 = 100, 13 = 10, 14 = 8, 18 = 15, 21 = 35 yd.
  - Range: 1 = self, 2 = melee, 3 = 20, 4 = 30, 5 = 40, 6 = 100, 13 = 50000 yd.
- **External sources (Classic 2019 ran 1.12 server logic, so its combat-log timers are the best measured data):**
  - BigWigs Classic: <https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/master/MoltenCore/Lucifron.lua>, `.../Magmadar.lua`, `.../Gehennas.lua`, `.../Garr.lua`, `.../TheMoltenCore.lua`
  - DBM-Vanilla, whose "v" var-timers are min-max observed: <https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/Lucifron.lua>, `.../Magmadar.lua`, `.../Gehennas.lua`, `.../Garr.lua`
  - cmangos classic: <https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/AI/ScriptDevAI/scripts/eastern_kingdoms/molten_core/boss_lucifron.cpp> (also `boss_magmadar.cpp`, `boss_gehennas.cpp`, `boss_garr.cpp`)
  - WoWWiki snapshots from June 2006 (patch 1.10/1.11 era), fetched raw via the Wayback `id_` form:
    - <http://web.archive.org/web/20060614143749/http://www.wowwiki.com:80/Lucifron>
    - <http://web.archive.org/web/20060614143805/http://www.wowwiki.com:80/Magmadar>
    - <http://web.archive.org/web/20060614143720/http://www.wowwiki.com:80/Gehennas>
    - <http://web.archive.org/web/20060614143441/http://www.wowwiki.com:80/Garr>
  - Current Warcraft Wiki: <https://warcraft.wiki.gg/wiki/Lucifron>, <https://warcraft.wiki.gg/wiki/Magmadar>, <https://warcraft.wiki.gg/wiki/Gehennas>, <https://warcraft.wiki.gg/wiki/Garr>
  - Wowhead and Icy Veins return 403 to automated fetches, so neither was used.

**Is there an Onyxia-class bug (cast-time or warning stripped)?** No ability in this scope has a DBC cast time that the server suppresses.
- Dominate Mind (2.0 s) is cast non-triggered, so its cast bar shows. BigWigs and DBM both key on `SPELL_CAST_START 20604`, which proves vanilla had a cast bar.
- Gehennas' Shadow Bolts (0.5 s) are cast non-triggered.
- Every other boss spell here is instant in the 1.12 DBC (cast time idx 1). Panic, Impending Doom, the curses, Rain of Fire, Antimagic Pulse, Magma Shackles and Lava Bomb have no cast bar or pre-warning in vanilla either. BigWigs and DBM time all of them off `SPELL_CAST_SUCCESS`, never `CAST_START`.

---

## Top findings (gameplay-affecting, most severe first)

1. **Magmadar is missing Magma Spit.** Confirmed MISMATCH.
   - Vanilla Magmadar carried a passive aura, 19449. When he is struck in melee it has a 20% chance (procFlags 0x28) to cast 19450 on the attacker: 93-107 Fire damage, then 75 Fire every 3 s for 30 s, stacking to 3.
   - The 2006 WoWWiki lists it, and cmangos applies it on Reset (`DoCastSpellIfCan(nullptr, 19449, CAST_TRIGGERED|CAST_AURA_NOT_PRESENT)`).
   - On this server `creature_template.auras` is NULL for 11982 (patch rows 0 and 6), `creature_addon` is empty, the spell list lacks it, and nothing in `src` references it.
   - Effect: the tank and all melee take extra Fire damage the server never deals.
   - Fix: `UPDATE creature_template SET auras='19449' WHERE entry=11982;` (both patch rows).
2. **Lucifron's Shadow Shock stops permanently after its first failed cast.** Server bug, confirmed in code.
   - At `boss_lucifron.cpp:89-95` the event is only re-queued on `CAST_OK`. `EventMap::ExecuteEvent` has already removed it, so any failure deletes Shadow Shock for the rest of the fight.
   - Failure is likely almost at once. The target is `SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0)` across a zone-wide threat list (`SetInCombatWithZone` at line 54), while 19460 has a 20 yd range (rangeIndex 3). Any pick farther than 20 yd returns OUT_OF_RANGE.
   - Effect: Lucifron deals far less damage (19460 is 419-485 Shadow, instant, every 6 s) and spends almost no mana. It is his only spell with a mana cost (135).
   - Fix: pick in-range targets with `SelectAttackingTarget(ATTACKING_TARGET_RANDOM, 0, SpellShadowShock, SELECT_FLAG_IN_LOS)`, or target the victim as cmangos does, and always `Repeat` (6 s on success, 1 s on failure).
3. **Garr's Massive Eruption ignores banished Firesworn.** Likely MISMATCH, inferred from DBC design.
   - `boss_garr.cpp:167` skips any Firesworn with `SPELL_AURA_MOD_STUN`. Banish (710/18647) is aura 12, MOD_STUN, so banished adds are never chosen. If the random pick is banished, nothing happens for that 20 s cycle.
   - The DBC trigger spell 20482 (Firesworn Eruption Trigger) has effect 2 = `DISPEL_MECHANIC` with misc 18 (banish) and effect 1 = mechanic immunity 18. It is designed to strip Banish from the add it hits before the add explodes.
   - cmangos does not filter.
   - Effect: on this server a raid that banishes the Firesworn never faces the 6-minute soft enrage.
   - Fix: remove the stun check at line 167, and remove the matching `m_bForceExplosion`/stun logic only if it is needed. 20482 already handles the unbanish.
   - The 6-minute start and 20 s interval are UNVERIFIED externally: neither BigWigs nor DBM tracks 20483. cmangos uses the same 6 min / 20 s. Broadcast text 8254, "%s forces one of his Firesworn minions to erupt!", is a vanilla-range id, so the mechanic is era-correct.
4. **Firesworn Eruption and Massive Eruption hit about 1.9x and 1.2x harder than the 1.12 DBC.** MISMATCH against DBC and the 2006 wiki; the override's source is unknown.
   - `spell_effect_mod` overrides 19497 eff0 to 3501-4300 (DBC 1850-2150, radius 15 yd, plus knockback). The 2006 WoWWiki Garr page states "1850 to 2150 Fire damage", which matches the DBC.
   - 20483 eff0 becomes about 4100-4249 (DBC 3325-3675, radius 30 yd).
   - The row comments say "damage fix". It comes from the base world dump, and no repo migration explains it.
   - Effect: melee or offtanks near a dying Firesworn take about 4 k instead of 2 k.
   - Fix if era-faithful values are wanted: `DELETE FROM spell_effect_mod WHERE Id IN (19497,20483) AND EffectIndex=0;`. Do this only after the provenance is checked, because vmangos may have log evidence.
5. **Magmadar's Panic comes too often.** MISMATCH against Classic logs.
   - Server, `creature_spells` 119820 slot 2: initial 10 s, repeat 30-35 s.
   - BigWigs: first 8.7 s, repeat "31-50, sometimes even higher". DBM: first 6.2-11.3 s, repeat 37.3-66.4 s.
   - Effect: about 20-40% more 8 s raid fears, and never a long gap.
   - Fix: `delayInitialMin_2=6, delayInitialMax_2=11, delayRepeatMin_2=31, delayRepeatMax_2=50`.
6. **Lucifron's Curse is first cast too late and then repeats faster than measured.** MISMATCH against Classic logs.
   - Server, `boss_lucifron.cpp:42,84`: first at 20 s, repeat 15 s.
   - BigWigs: 11 s, then 20 s. DBM: 11.2-16.3 s, then 21-25.9 s. cmangos: 10-15 s, then 20-25 s.
   - The 2006 WoWWiki says "every 15 seconds", so the vanilla-era player claim conflicts with the measured Classic timers.
   - Effect: about 33% more decurse load at steady state.
   - Fix: initial `urand(11,16)` s, repeat `urand(20,25)` s.
7. **Magmadar's first Frenzy is late.** Minor MISMATCH.
   - Server: initial 15 s, repeat 15-20 s.
   - BigWigs: 7.1 s, then 18-21 s. DBM: 6.4-11.3 s, then 16.1-21.1 s. cmangos: 30 s, then 15-20 s.
   - Fix: slot 1 `delayInitial 6/11`, `delayRepeat 16/21`.
8. **Smaller timer drifts** (Gehennas' Curse repeat, Garr's Antimagic Pulse and Magma Shackles openers, Impending Doom repeat) are in the tables. Each is a few seconds and low impact.

Cosmetic or minor (detail in the tables):
- Magmadar has no Frenzy emote. cmangos uses broadcast 7797, "%s goes into a killing frenzy!".
- Firesworn get Immolate both from the passive 15733 proc and from a scripted 20 s cast.
- Firesworn cast Thrash 3391 once on aggro on top of the 8876 aura.
- The Immolate magnitude is unresolved; see Garr.

Open question, not a code finding:
- **Panic and curse radius.** The 1.12 DBC radius idx 11 is 45 yd for Panic, both curses, Impending Doom, Antimagic Pulse and Magma Shackles.
- The 2006 and current wikis say Panic reaches 30 yd. They also give 40 yd for Lucifron's debuffs and Antimagic Pulse, but 45 yd for Gehennas' Curse and Magma Shackles, even though all of these share idx 11. The wiki radii are therefore internally inconsistent.
- The server uses 45 yd. Bot positioning should assume 45 yd, not the folk "stand at 40 yd" advice. Marked UNVERIFIED.

---

## Lucifron (12118) + Flamewaker Protector (12119)

`creature_template` 12118:
- `script_name=boss_lucifron`, rank 3, level 63, `health_multiplier` 132, `mana_multiplier` 15. Class 2, so mana is about 2620 x 15 = 39.3 k.
- Shadow resistance 186.

`creature_groups` leader 56605 has members 56606 and 56607 with flags 23 (formation, aggro together, evade together, respawn-all-on-master-evade). Protectors are 12119 with `spell_list_id` 121190, EventAI, a 2 h respawn, and an Aggro zone pulse (`creature_ai_scripts` 1211903, command 49).

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Impending Doom 19702 | `boss_lucifron.cpp:41,73-79`. Cast on self, non-triggered. DBC: instant (cti 1); aura 3 (periodic damage) with a single tick of 2000 Shadow after 10 s (amplitude 10000, dur idx 1 = 10 s); radius idx 11 = 45 yd; magic (dispel 1). First at 10 s, repeat fixed 20 s; retries every 100 ms on failure. | 2000 Shadow after 10 s, magic: 2006 WoWWiki Lucifron. BigWigs: first 7 s, CD 20 s. DBM: first 5.7-11.8 s, CD 21-27 s. cmangos: 5-10 s, then 20-25 s. | MATCH (values); timers MATCH within source spread (repeat at the short end) | Dispel load | Optional: repeat `urand(20,25)` s |
| Lucifron's Curse 19703 | `:42,81-88`. Self, non-triggered, instant. Aura 72 (`MOD_POWER_COST_SCHOOL_PCT`) +100%, all schools (misc 127); 300 s; curse (dispel 2); radius 45 yd. First 20 s, repeat 15 s fixed. | +100% cost, 5 min, curse: 2006 WoWWiki. Initial 11 s, CD 20 s: BigWigs. Initial 11.2-16.3 s, CD 21-25.9 s: DBM. 10-15 s, then 20-25 s: cmangos. "every 15 seconds": 2006 WoWWiki strategy text (player statement). | Effect MATCH; timers MISMATCH against measured Classic | Opening 9 s too late; then about 33% more curses than measured | `:42` `Seconds(urand(11,16))`; `:84` `Repeat(Seconds(urand(20,25)))` |
| Shadow Shock 19460 | `:43,89-95`. Random attacking target, any range, non-triggered. DBC: instant, single target (target A 6), range 20 yd, 419-485 Shadow, 135 mana. Every 6 s, but the event is **not re-queued on any failure**, so it dies after the first out-of-range pick. | 2006 WoWWiki: "Instantly lashes ... Shadow damage". The 1.12 DBC tooltip says "an enemy" (single target). cmangos: victim, every 3-6 s. No Classic addon tracks it. | MISMATCH (bug) | Lucifron loses a large share of his damage and his only mana sink. The 2006 strategy of waiting for "Luci's mana is depleted ... takes a few minutes" is impossible: even fixed, about 290 casts are needed | Choose an in-range target via the `SelectAttackingTarget(..., SpellShadowShock, SELECT_FLAG_IN_LOS)` overload (or the victim, as cmangos does). Add `else m_Events.Repeat(Seconds(1));` and also repeat when no target is found |
| Melee / zone combat | `:54` `SetInCombatWithZone`. | Standard raid boss | MATCH | none | none |
| Reset / guards respawn on wipe | `Reset()` sets `NOT_STARTED`. Group flag 0x10 respawns the Protectors when Lucifron evades. | "If Lucifron is not defeated before the group wipes, the guards will respawn": 2006 WoWWiki | MATCH | none | none |
| Protector: Dominate Mind 20604 | `creature_spells` 121190 slot 1: castTarget 4 (random hostile), castFlags 32 (`CF_AURA_NOT_PRESENT`, **not triggered**), initial 8-10 s, repeat 8-10 s. DBC (build 4297): cast time idx 5 = **2.0 s**; aura 6 (charm), 15 s; range 20 yd; mechanic 1 (charm); magic. `TryToCast` refuses charm spells when the threat list has only 1 entry. Each of the two Protectors casts independently. | 15 s, magic: 2006 WoWWiki and Warcraft Wiki. A cast bar exists: BigWigs and DBM both use `SPELL_CAST_START 20604`, and BigWigs uses a 15 s target bar. No source gives a cooldown. | Cast time and duration MATCH. Frequency UNVERIFIED | With 15 s duration and 8-10 s repeat per Protector, up to about 2 concurrent MCs per Protector are possible | None until a source gives the cadence. Flag for a log comparison |
| Protector: Cleave 20605 | Slot 2: victim, every 6 s fixed. DBC: weapon +30, 3 chain targets, melee range; `spell_mod` RecoveryTime 5000. | Warcraft Wiki: "up to two of its nearest allies (three targets total) ... plus 85". 2006 WoWWiki: "up to 5 targets". | Target count MATCH (DBC 3). Bonus damage UNVERIFIED (+30 DBC vs +85 wiki) | Minor | none |
| Protector zone pulse | EventAI 1211903 on aggro, command 49 (zone combat pulse) | Standard | MATCH | none | none |

## Magmadar (11982), EventAI, no C++ script

`creature_template`:
- `ai_name=EventAI`, `spell_list_id` 119820, rank 3, level 63, `health_multiplier` 248.
- `auras` NULL.
- Patch rows 0 and 6 are identical apart from `skinning_loot_id`.

EventAI rows 1198201-1198204:
- Instance data NOT_STARTED / IN_PROGRESS / DONE on evade, aggro and death.
- On spell hit by 19428, remove the Conflagration aura from himself.

`creature_spells` 119820:

| slot | spell | target | flags | initial | repeat |
|---|---|---|---|---|---|
| 1 | Frenzy 19451 | self (0) | 0 | 15-15 | 15-20 |
| 2 | Panic 19408 | victim (1) | 0 | 10-10 | 30-35 |
| 3 | Lava Bomb 19411 | random, `SELECT_FLAG_POWER_NOT_MANA` | 0 | 12-12 | 12-15 |
| 4 | Lava Bomb 20474 | random, `SELECT_FLAG_POWER_MANA` | 0 | 18-18 | 12-15 |

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Magma Spit 19449 / 19450 | **Not present.** No aura, addon, spell-list entry or code. | 2006 WoWWiki: "Deals 93-107 Fire damage and an additional 75 Fire damage every 3 seconds for 30 seconds. Stacks up to 3 times." cmangos `boss_magmadar.cpp`: `SPELL_MAGMASPIT 19449 // This is actually a buff he gives himself`, cast in Reset. Warcraft Wiki lists Magma Spit. DBC 19449: aura 42 proc, 20% chance, procFlags 0x28 (taken melee hit / melee spell hit), triggers 19450 (93-107 + 75/3 s, 30 s, stack 3). | MISMATCH | Tank and melee take a stacking fire DoT the server never applies; healing and fire-resistance needs are understated | `UPDATE creature_template SET auras='19449' WHERE entry=11982;` (both patch rows) |
| Frenzy 19451 | Slot 1. Self, instant. DBC: +150% melee haste (aura 138 bp 149), +20% scale, 8 s (idx 31); dispel type 9 (enrage, Tranquilizing Shot); `spell_mod` Custom=4 forces positive. First 15 s, repeat 15-20 s. | BigWigs: first 7.1 s, repeat 18-21 s, 8 s buff. DBM: first 6.4-11.3 s, repeat 16.1-21.1 s. cmangos: 30 s, then 15-20 s. Warcraft Wiki: "Attack speed increased by 150%". | Effect MATCH; initial MISMATCH (about 6 s late); repeat about MATCH | First frenzy arrives later than vanilla | Slot 1: `delayInitialMin_1=6, delayInitialMax_1=11, delayRepeatMin_1=16, delayRepeatMax_1=21` |
| Frenzy emote | None (no `scriptId`) | cmangos: `DoScriptText(EMOTE_GENERIC_FRENZY_KILL)` on Frenzy. Broadcast 7797, "%s goes into a killing frenzy!", exists in the DB. | MISMATCH (cosmetic) | Players lose their text cue; the aura is still visible | Add a `creature_spells_scripts` talk script (broadcast 7797) and set `scriptId_1` |
| Lava Breath 19272 | Not in the spell list. DBC 19451 effect 3 is aura 23 (periodic trigger) of 19272 every 4000 ms, so each 8 s Frenzy triggers 2 breaths. 19272: 1157-1343 Fire, cone (target 54), radius 35 yd. | 2006 WoWWiki: "1157 to 1343 Fire damage to enemies in front", radius 35 yd. cmangos comment: "Triggered by SPELL_FRENZY (19451)". | MATCH | none | none |
| Panic 19408 | Slot 2. Instant, non-triggered. Fear (aura 7), 8 s (idx 31); radius idx 11 = **45 yd**; magic; mechanic 5. First 10 s, repeat 30-35 s. | Duration 8 s: 2006 and current wikis. BigWigs: first 8.7 s, CD "31-50, sometimes even higher". DBM: first 6.2-11.3 s, CD 37.3-66.4 s. cmangos: 6-10 s, then 30-35 s. Radius: both wikis say 30 yd. | Effect MATCH; repeat MISMATCH (too frequent, too regular); radius UNVERIFIED (DBC 45 vs wiki 30) | More frequent raid fears than vanilla | Slot 2: `delayInitialMin_2=6, delayInitialMax_2=11, delayRepeatMin_2=31, delayRepeatMax_2=50` |
| Lava Bomb 19411 / 20474 | Slots 3 and 4. Instant dummy spell (`SpellEffects.cpp:892-906`) that makes the target cast 20494 (GO 177704 for 30 s) or 20495 (the same GO for 60 s on mana users). The GO is a trap, radius 5, casting Conflagration 19428: 400 Fire/s for 8 s, radius 5 (`spell_mod` Custom=1, no multi-stack). Range 100. 19411 goes to non-mana users at 12 s then every 12-15 s; 20474 to mana users at 18 s then every 12-15 s. | 2006 WoWWiki: "creating a fire that inflicts 3200 Fire damage over 8 sec ... Range 100 yards, Fire radius 5 yards". cmangos: identical spells, split, and timers (12 s / 18 s, repeat 12-15 s, same GO durations). Current wiki "4800 over 12 sec" does not match the 1.12 DBC. | MATCH | none | none |
| Conflagration self-removal | EventAI 1198204 | cmangos has no equivalent, but it is harmless | MATCH (harmless) | none | none |
| Evade / reset | EventAI sets instance data | standard | MATCH | none | none |

## Gehennas (12259) + Flamewaker (11661)

`creature_template` 12259: `script_name=boss_gehennas`, rank 3, `health_multiplier` 132. `creature_groups` leader 56737 has members 56738 and 56739 with flags 22 (aggro together, evade together, respawn on master evade). The Flamewakers (11661) use `spell_list_id` 116610 and a 2 h respawn.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Gehennas' Curse 19716 | `boss_gehennas.cpp:52,89-95`. Self, instant. Aura 118, -75% healing taken; 300 s; curse; radius 45. First 5-10 s, repeat 25-30 s; on failure retries next update. | 2006 WoWWiki: "-75% for 5 min, Radius 45 yards". BigWigs: first 6 s, CD 27 ("27-37"). DBM: first 6.4-14.5 s, CD 25.9-35.6 s. cmangos: 5-10 s, then 25-30 s. | Effect MATCH; repeat slightly short (MISMATCH, minor) | Slightly more decursing | `:92` `urand(26,36)*IN_MILLISECONDS` |
| Rain of Fire 19717 | `:53,80-86`. Random attacking target (no range filter; out-of-range picks fail and retry next update). DBC: instant; persistent area aura at the target location; 925-1075 Fire every 2 s for 6 s; radius 10 yd; range 40. Repeat 6-12 s. | 2006 WoWWiki: "925 to 1075 Fire damage every 2 sec. for 6 sec. Range 40, Radius 10". DBM CD timer 4.8 s (a minimum). cmangos: 6-12 s, players only. Current wiki "368 every 2 s" contradicts the 1.12 DBC. | MATCH | none | Optional: add `SELECT_FLAG_PLAYER` as cmangos does |
| Shadow Bolt (random) 19728 / (victim) 19729 | `:54-55,97-113`. Both non-triggered with a **0.5 s cast** (cti 3), 2250-2750 Shadow, 40 yd. Each repeats every 3-6 s. The IDs are swapped relative to cmangos, but the spells are identical. | Warcraft Wiki: 2250-2750. cmangos: same 3-6 s timers. No Classic addon tracks it. | MATCH (timers UNVERIFIED externally) | none | none |
| Flamewaker: Strike 19730 | Spell list slot 1: victim, every 5-7 s. Weapon +25, melee. | 2006 WoWWiki: "+35". Warcraft Wiki: "+200". | UNVERIFIED (wikis disagree; DBC +25) | Minor | none |
| Flamewaker: Fist of Ragnaros 20277 | Slot 2: every 9-10 s. Instant, AoE stun (aura 12), 4 s (idx 35), radius 8 yd. | 2006 WoWWiki: "4 sec ... Radius 8 yards". DBM tracks aura 20277. | MATCH | none | none |
| Flamewaker: Sunder Armor 15502 | Slot 3: every 4-5 s. DBC: AoE around caster, radius 10, stacks 5, duration idx 9 = 30 s. | 2006 WoWWiki: "1000 per Sunder ... 20 sec ... up to 20 times". Warcraft Wiki: "10% per application, up to 5, 20 sec". | Stacks MATCH the current wiki; duration UNVERIFIED (DBC 30 s vs wiki 20 s) | Minor | none |
| Group / respawn | Flags 22 | WoWWiki: guards are pulled away from Gehennas | MATCH | none | none |

## Garr (12057) + Firesworn (12099)

`creature_template`:
- 12057: `script_name=boss_garr`, `health_multiplier` 198.
- 12099: `script_name=mob_firesworn`, `auras='8876 15733'` (Thrash proc and Immolate proc), 8 spawns.

`creature_groups` leader 56609 has 8 members with flags 19 (formation, aggro together, respawn on master evade).

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Antimagic Pulse 19492 | `boss_garr.cpp:121,132-144`. Self, instant. Dispels 1 magic buff per enemy, radius 45. First 15 s, repeat 15-20 s; retries after 1 s on failure. | BigWigs: first 11.3 s, CD 17 s. DBM: first 11.2-16.2 s, CD 16.2-21.1 s. cmangos: 10-15 s, then 15-20 s. 2006 WoWWiki: "removing 1 beneficial spell effect". | Effect MATCH; timers about MATCH (repeat about 1 s short) | negligible | Optional: initial `urand(11,16)`, repeat `urand(16,21)` |
| Magma Shackles 19496 | `:122,145-157`. Self, instant. -60% movement speed (build 5464), 15 s, radius 45, magic. First 10 s, repeat 10-15 s. | DBM: first 5.9-11.3 s, CD 11.3-16.2 s. cmangos: 5-10 s, then 10-15 s. Warcraft Wiki: "-60% for 15 sec". | MATCH (initial within range) | none | Optional: repeat `urand(11,16)` |
| Enrage per add death 19515 to 19516 | Firesworn `JustDied` (`:237`) casts 19515 triggered on Garr. Garr's `SpellHit` (`:88-94`) casts 19516 triggered: +9% haste, +5% scale, 30 min, stacks 10. | cmangos: identical chain. Patch 1.3.0: "Garr will now lose his enrage buff when he leaves combat" (Warcraft Wiki). | MATCH | none | none |
| Separation Anxiety 23487 to 23492 | Aggro (`:64-75`): Garr casts 23487 (triggered) on each Firesworn within 150 yd. `SpellAuras.cpp:1677/6411` ticks every 5 s; an add more than 100 yd from Garr casts 23492 on itself (+300% damage, banish immunity). | Patch 1.5.0: "Firesworns that are moved too far away from Garr will now become quite enraged until they move closer". cmangos: 100 yd aura. | MATCH | none | none |
| Massive Eruption (Garr) 20482 to 20483 | `:123,158-175`. At 6 min, then every 20 s: emote 8254 plus triggered 20482 on a random living Firesworn, **skipped if the add has `MOD_STUN` (Banish)**. Firesworn `SpellHit` (`:252-259`) casts 20483 triggered (instant). DBC: 3325-3675 Fire, radius 30, knockback, self-instakill. `spell_effect_mod` raises it to about 4100-4249. | Broadcast 8254 is vanilla-era. cmangos: 6 min, then every 20 s, no banish filter. DBC 20482: effect 2 `DISPEL_MECHANIC` banish plus mechanic immunity to banish, so it is designed to work on banished adds. No addon or wiki gives timing. | Banish skip MISMATCH (DBC design and cmangos). Damage MISMATCH against DBC. Timing UNVERIFIED | Banish strategy fully bypasses the soft enrage; each eruption about 15% harder | Remove `!HasAuraType(SPELL_AURA_MOD_STUN)` at `:167`. Review `spell_effect_mod` for 20483 |
| Firesworn: Eruption on death 19497 | `:245-249`. Triggered self-cast on death unless Massive Eruption killed it. DBC: 1850-2150 Fire, radius 15, knockback. `spell_effect_mod` (comment "Firesworn: Eruption Eff[0] damage fix") raises it to **3501-4300**. | 2006 WoWWiki Garr: "1850 to 2150 Fire damage to nearby enemies. Radius: 15 yards". Current wiki: "22194", an obvious data error. | MISMATCH (against DBC and the 2006 wiki) | Nearly double damage to melee at every add death | `DELETE FROM spell_effect_mod WHERE Id=19497 AND EffectIndex=0;` after provenance review |
| Firesworn: Immolate | Passive aura 15733 (25% proc on melee, procFlags 20) triggers 15732. The script (`:276,285-296`) **also** casts 15732 on the victim at 10 s, then every 20 s. 15732: 72 Fire plus 21 every 3 s for 21 s, magic, range 30. | DBM Classic Garr module watches `SPELL_AURA_APPLIED 15732`, so Classic used 15732. cmangos: only the 15733 proc, no scripted cast. 2006 WoWWiki: "760 to 840 Fire ... 380 to 420 every 3 sec. for 21 sec. Range 40". Those values and wording match DBC spell **20294** exactly, which no creature on this server uses. Warcraft Wiki: 337 plus 168. | Spell ID MATCH against Classic. Magnitude UNVERIFIED (three sources, three values). Extra scripted cast is a minor MISMATCH against cmangos | If 20294 was the vanilla Immolate, the tank DoT is about 20x understated. Otherwise negligible | Needs a 1.12 combat-log source. Optionally drop the scripted cast (`:276`, `:285-296`) to match cmangos |
| Firesworn: Thrash | Aura 8876 (15% chance for 2 extra attacks). `Aggro` (`:220`) also casts 3391 (the extra-attack effect itself) once. | cmangos: aura only | Minor MISMATCH (one extra swing pair on pull) | negligible | Change `:220` to cast 8876 with `CF_AURA_NOT_PRESENT`, or remove it |
| Respawn / reset | Group flag 0x10. Instance removes Garr, Firesworn and Lava Surgers when Garr is DONE. | 2006 WoWWiki: "Lava Surgers will no longer spawn once Garr is killed" | MATCH | none | none |

---

## Not checked or out of scope

- HP, armour and resistances against vanilla (no reliable public 1.12 source was found).
- Trash outside the boss groups.
- Whether Tranquilizing Shot removes dispel type 9 on this core.
- The Core Hound packs.
