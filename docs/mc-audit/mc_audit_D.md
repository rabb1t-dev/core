# Molten Core trash audit D: Giants, Destroyers, Annihilators, Firelords and Lava Spawns, Imps, Lava Elementals, Reavers, Surgers

Research only: no repo file, database row or service was changed. The world DB was queried read-only on vmangos-host.
Spell values come from `spell_template` at the highest build <= 5875. That was build 5302 for every spell here, except 19392/19569/19570, which only exist at build 4297.
Cast times, durations, radii and ranges were decoded from the server's own 1.12.1 DBCs (`/srv/vmangos/server/data/5875/dbc/SpellCastTimes|SpellDuration|SpellRadius|SpellRange.dbc`).

## How the server runs these mobs (needed to read the tables)

- **Spell lists** (`creature_spells`, used by `BasicAI` or `CreatureEventAI`) are polled every 1.2 s (`CREATURE_CASTING_DELAY 1200`, `src/game/AI/CreatureAI.cpp:111`). A spell list timer is therefore effectively its value rounded up to the next 1.2 s poll. `castTarget` uses the `TARGET_T` enum (`src/game/Maps/ScriptCommands.h:1132`): 0 = provided target/self, 1 = victim, 4 = random hostile.
- **EventAI**: event 0 = in-combat timer (initialMin, initialMax, repeatMin, repeatMax), 9 = victim range (minDist, maxDist, repeatMin, repeatMax), 17 = summoned unit. In `event_flags`, 1 = repeatable, 4 = not while casting and 8 = no cooldown if the action fails. Script command 15 is a cast (`datalong2` holds cast flags: 1 = interrupt previous, 2 = triggered). Command 29 is modify threat (`datalong` = target type, `x` = percent).
- **When a C++ script is set, its EventAI rows never run.** `script_name` takes precedence over `ai_name`, and Firelord (11668) and Lava Surger (12101) have an empty `ai_name` plus a `script_name`. Their `creature_ai_events` rows 1166801, 1166802 and 1210101 are dead data, and **their timers disagree with the script** (see those sections).
- **Firelord and Lava Annihilator swap at random.** `instance_molten_core.cpp:237-255` flips every Firelord or Annihilator spawn to the other entry with 50% chance (36 slots, 18 of each). cmangos does the same thing with `creature_spawn_entry` (`Updates/Instances/409_molten_core.sql:842-843`), and archived WoWWiki confirms the two "share their respawn spots". **MATCH.**

## External sources used

- [S1] DBM Classic MC trash module, built from Classic Era (1.13+) Transcriptor logs. It contains initial and repeat timers and raw per-mob timestamps: https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/MCTrash.lua (lines 47-57 are the timers with min-max comments, 62-140 are the raw logs, 176-200 are the initial timers). **This is the strongest timing source.** Classic Era runs Blizzard's reconstruction of the 1.12 server, so it is not literally 2005, but it is the only log-derived data available.
- [S2] cmangos classic-db ACID EventAI (hand-maintained, still curated in 2025): https://raw.githubusercontent.com/cmangos/classic-db/master/ACID/acid_classic.sql lines 17719-17797.
- [S3] cmangos classic-db MC instance data (auras, linking, spawns, respawn times): https://raw.githubusercontent.com/cmangos/classic-db/master/Updates/Instances/409_molten_core.sql. Also the full dump https://raw.githubusercontent.com/cmangos/classic-db/master/Full_DB/ClassicDB_1_12_1_z2815.sql.gz (`creature_template_addon`, `creature_template_spells`, `creature_linking_template`).
- [S4] Archived vanilla-era WoWWiki pages (2006-2007):
  - Lava Annihilator: https://web.archive.org/web/20070324214127/http://www.wowwiki.com:80/Lava_Annihilator
  - Molten Giant: https://web.archive.org/web/20061114223333/http://wowwiki.com:80/Molten_Giant
  - Molten Destroyer: https://web.archive.org/web/20061127143817/http://wowwiki.com:80/Molten_Destroyer
  - Lava Surger: https://web.archive.org/web/20070819173554/http://www.wowwiki.com:80/Lava_Surger
  - Lava Reaver: https://web.archive.org/web/20070806112942/http://www.wowwiki.com:80/Lava_Reaver
  - Flame Imp: https://web.archive.org/web/20070809123902/http://www.wowwiki.com:80/Flame_Imp
  - Lava Elemental: https://web.archive.org/web/20061211001741/http://www.wowwiki.com:80/Lava_Elemental
  - Lava Spawn: https://web.archive.org/web/20070805031405/http://www.wowwiki.com:80/Lava_Spawn
- [S5] Warcraft Wiki:
  - https://warcraft.wiki.gg/wiki/Firelord_(mob)
  - https://warcraft.wiki.gg/wiki/Lava_Spawn
  - https://warcraft.wiki.gg/wiki/Lava_Surger
  - https://warcraft.wiki.gg/wiki/Molten_Giant
  - https://warcraft.wiki.gg/wiki/Lava_Reaver
  - https://warcraft.wiki.gg/wiki/Flame_Imp
- [S6] Engadget "WoW Archivist", on the classic MC experience:
  - https://www.engadget.com/2014/08/15/wow-archivist-the-classic-molten-core-experience/
  - https://www.engadget.com/2014/08/26/wow-archivist-the-classic-molten-core-experience-part-2/
- [S7] classicdb.ch NPC page for the Flame Imp, abilities tab: https://classicdb.ch/?npc=11669. Its data appears to share lineage with the cmangos tables, so it is not independent of S3.
- BigWigs_Classic `MoltenCore/TheMoltenCore.lua` was checked. It is a Season of Discovery module only, with nothing for 1.12 trash.
- cmangos `molten_coreScripts.cpp` was checked. cmangos runs all of these mobs from the DB and has no C++ script for them.

---

## Top findings (gameplay-affecting MISMATCHes, most severe first)

1. **Molten Destroyer Massive Tremor fires about 50% too often.**
   - Server: `creature_spells` 116590 repeats every 8-11 s, which is about 8.4-12 s after the 1.2 s polling.
   - Classic logs: 13.3-17.0 s [S1 line 49]. Raw log "pull:114.6, 17.0".
   - The ability is 900-1100 physical damage to everyone within 13 yd, plus a spell interrupt. Melee and healers near the Destroyer take about 1.5x the intended AoE damage and interrupts.
   - Fix: 116590 `delayRepeatMin_1/Max_1` 8000/11000 -> 13000/17000, and `delayInitialMin_1/Max_1` 9000/12000 -> 6000/8000 (Classic first cast 6.9 s [S1 line 192]).
2. **Lava Surger Surge fires too often.**
   - Server: `molten_core.cpp:535` repeats `urand(5000, 6000)`.
   - Classic logs: 7.1-14.5 s [S1 line 51]. Raw log "9.7, 7.2, 7.4, 14.5, 7.5, 11.9, 13.5, 7.5, 5.9, 11.0" [S1 line 72].
   - Each Surge is a charge, a knockback and 1000 damage to everyone within 10 yd of the farthest player. The server runs about 1.6x as many as intended.
   - Fix: `molten_core.cpp:535` `urand(5000, 6000)` -> `urand(7000, 14000)`.
   - One 5.9 s gap appears in the log. A 7 s floor still holds for 10 of the 11 samples.
3. **Firelord summons Lava Spawn with the wrong spell.**
   - Server: `molten_core.cpp:418` `SPELL_LAVASPAWN = 19569`. 19569 is the Lava Spawn's own "Split" (summon at `TARGET_LOCATION_CASTER_FRONT` 47, 2 yd radius).
   - Vanilla: Firelord casts **19392 "Summon Lava Spawn"** (target 32 `TARGET_LOCATION_UNIT_MINION_POSITION`). The Classic log shows "Summon Lava Spawn-19392-npc:11668" [S1 lines 64-66], and the ACID row 1166803 [S2] also uses 19392.
   - Impact:
     - Combat-log and addon detection keyed on 19392 never fires. That includes DBM and any bot logic keyed on that spell id.
     - The cast is named "Split" in the combat log.
     - The summon position differs.
   - The first-summon timer is also early: server `urand(7500, 12500)` (`:437`), Classic 10-14 s [S1 line 188].
   - Fix: `:418` 19569 -> 19392, and `:437` -> `urand(10000, 14000)`. The repeat `urand(15000, 20000)` (`:461`) MATCHES Classic 16.8-19.5 s.
4. **Molten Giant Knock Away is slow and fixed, and Smash starts late.**
   - Knock Away, server: `creature_ai_events` 1165802 is fixed at 15 s initial and 15 s repeat.
   - Knock Away, Classic: initial 5.3-10.5 s, repeat 10.7-14.8 s [S1 lines 48 and 182].
   - Smash, server: `creature_spells` 116580 first cast is fixed at 7 s. Classic: 3.3 s [S1 line 181].
   - Smash repeat (server fixed 8 s, about 8.4 s after polling) is within Classic's 7.2-9.9 s.
   - Impact: the tank is punted and loses threat less often than intended. Every Giant behaves identically, with no variance.
   - Fixes:
     - 1165802 `event_param1..4` 15000,15000,15000,15000 -> 5000,10500,10700,14800.
     - 116580 `delayInitialMin_1/Max_1` 7000/7000 -> 3000/4000.
     - 116580 `delayRepeatMin_1/Max_1` 8000/8000 -> 7000/10000.
5. **Flame Imp Fire Nova is probably the wrong spell rank.** This is a MISMATCH at moderate confidence.
   - Server: `creature_spells` 116690 uses **20602**, a level-20 spell doing 148-170 fire in 10 yd.
   - Vanilla WoWWiki says "Fire Nova - deals 600-700 fire damage" [S4 Flame Imp].
   - cmangos `creature_template_spells` lists **20203** for 11669 [S3 full dump], and so does classicdb.ch [S7]. 20203 is 464-596 fire in **20 yd** (radius index 9).
   - cmangos ACID [S2] also uses 20602, so the sources disagree.
   - Impact: if 20203 is right, imps currently deal about 1/3.5 of the intended damage in half the radius. The imp pack is much easier than vanilla, and the ranged and healer layout differs (20 yd).
   - Fix (pending confirmation): 116690 `spellId_1` 20602 -> 20203.
   - Timers are UNVERIFIED. Server: 3-12 s initial, 7-18 s repeat. ACID: 5-15 s initial, 4-7 s repeat. There is no Classic log.
6. **The Molten Destroyer's 30% threat drop has no source and does not match its own cast.**
   - Server: `creature_ai_scripts` 1165901 casts Knockdown 20276 on a **random hostile** (`target_type` 4). It then unconditionally reduces the **current victim's** threat by 30% (command 29, `datalong` 1, `x` -30). This runs every 7-10 s while the victim is within 10 yd, even when Knockdown hit someone else, missed, or was out of range.
   - No source gives Knockdown a threat effect: WoWWiki says "Knocks a target down for a few seconds" [S4], and ACID has no threat change [S2]. DBM treats Knockdown as a tank ability [S1 line 57].
   - Impact: the Destroyer tank loses 30% threat about every 8.5 s, so aggro bounces onto DPS.
   - Fix: delete the command-29 row of 1165901 (`id`=1165901, `command`=29). Also consider `target_type` 4 -> 1 (victim) for the Knockdown cast. That change is UNVERIFIED: ACID also casts it on a random target.
7. **Lava Annihilator respawn is 3 h; vanilla was 2 h.**
   - Server: 18 `creature` rows for 11665 on map 409 have `spawntimesecsmin/max` 10800. The Firelord rows use 7200.
   - WoWWiki: "These are on a 2 hour respawn timer. Lava Annihilators share their respawn spots with the Firelords" [S4]. Warcraft Wiki says the same for Firelord [S5].
   - Fix: `UPDATE creature SET spawntimesecsmin=7200, spawntimesecsmax=7200 WHERE map=409 AND id=11665`.
   - Impact is low: it only matters on raids longer than 2 h.

**High-impact items that stay UNVERIFIED** (no source settles them; they need a Classic log or sniff before changing):

- **Lava Spawn split timer.**
  - Server: `creature_ai_events` 1226502 fires **10 s** after each spawn enters combat. Each spawn becomes two, so the number doubles every 10 s.
  - cmangos ACID: **30 s**, not repeatable [S2 1226502].
  - Vanilla sources only say "if it is not killed quickly" [S4 Lava Spawn, S5].
  - If 30 s is right, the server is about 3x harsher and a Firelord pull can snowball. **This is the most important thing to settle.**
- **Firelord Soul Burn repeat.**
  - Server script: 3-4 s (`molten_core.cpp:471`), initial 4-6 s.
  - ACID: 2-4 s.
  - The server's own dead EventAI row 1166801: 6 s initial, 15-22 s repeat.
  - Soul Burn is a 16 s silence, 250 fire per second (4000 total), and -50% physical damage done on a random player. At 3-4 s, about four or five players are silenced at once.
- **Missing passive auras.**
  - cmangos gives Molten Giant and Molten Destroyer `18943` Double Attack (50% chance, 3 s cooldown), and gives Lava Reaver `12787` Thrash (35% chance, 4 s cooldown) [S3 lines 466-485].
  - The server has `auras` NULL for 11658, 11659 and 12100.
  - Ability lists in S4 and S5 don't mention passives, so neither side can be confirmed.

---

## Molten Giant (11658)

Server: `ai_name` EventAI, `spell_list_id` 116580, `auras` NULL. 13 spawns at 21600 s respawn. Paired with `creature_groups` (aggro together, some respawn together). Level 62.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Smash 18944 | creature_spells 116580 slot 1: castTarget 4, flags 0, initial 7000/7000, repeat 8000/8000. Spell: instant (ct 1), self range, 810-990 physical (BP 809 + d181) to enemies within 10 yd (radius 13), `dmgClass` 3 | Classic: initial 3.3 s, repeat 7.2-9.9 s [S1 lines 47, 181]. ACID 6-10 / 7-10 [S2]. "Smash ... AOE melee range attack" [S4] | Repeat MATCH. Initial MISMATCH | First Smash about 4 s late. No timer variance | 116580 `delayInitialMin_1/Max_1` 7000/7000 -> 3000/4000. `delayRepeatMin_1/Max_1` 8000/8000 -> 7000/10000 |
| Knock Away 18945 | creature_ai_events 1165802: in-combat timer 15000,15000,15000,15000, flags 1. Script: cast 18945 on victim, then threat -30% on victim | Classic: initial 5.3-10.5, repeat 10.7-14.8 s [S1 lines 48, 182]. "Since the Knockback is threat reducing" [S4] | Timer MISMATCH. Threat drop MATCH in kind; the 30% size is UNVERIFIED | Fewer knockbacks and threat drops than vanilla | `event_param1..4` -> 5000,10500,10700,14800 |
| Knock Away spell data | 18945: weapon damage +30 (eff 58 BP 29), knockback (eff 98, BP 110, misc 75), script effect 77 that the core does not handle (only 10101 is, in `SpellEffects.cpp:3663`) | Warcraft Wiki "Inflicts normal damage plus 54 ... knocks it back" is a retail tooltip [S5] | UNVERIFIED (the +54 is retail) | none known | none |
| Threat drop not gated on a hit | Command 29 runs even if Knock Away is dodged or parried (flags 1, no CHECK_RESULT) | none | UNVERIFIED | Small | Optional: drop the command-29 row and rely on 18945's script effect, which would mean implementing 18945 in SpellEffects |
| Double Attack passive | `auras` NULL | cmangos `creature_template_addon` 11658 '18943' [S3 line 466]. Not in S4/S5 ability lists | UNVERIFIED | If real, tank damage is about 15-20% low | If confirmed: `creature_template.auras`='18943' for 11658 |
| Melee damage | `damage_multiplier` 15, `base_attack_time` 2000. vmangos migration 20231011030405 tuned armor from hit logs | "Normally hits a tank for 600 - 800" [S4] | UNVERIFIED (formula differs between cores) | n/a | none |
| Respawn | 21600 s | cmangos 43200. "do not respawn during a raid" [S4] | MATCH in effect | none | none |
| Pairing | `creature_groups` with aggro together (flag 2/14) | "always come in pairs, impossible to pull alone" [S4] | MATCH | n/a | none |

## Molten Destroyer (11659)

Server: EventAI, `spell_list_id` 116590, `auras` NULL. 9 spawns, 21600 s respawn. Level 63.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Massive Tremor 19129 | 116590 slot 1: castTarget 0, flags 0, initial 9000-12000, repeat 8000-11000. Spell: instant, 900-1100 physical to enemies within 13 yd (radius 17), plus interrupt (eff 68) | Classic: first 6.9 s, repeat 13.3-17.0 s [S1 lines 49, 192]. ACID 9-12 / 8-11, the same as the server [S2]. "Massive trample - 1000 damage AOE" [S4] | MISMATCH | About 1.5x intended melee-area damage and interrupts | Repeat -> 13000/17000. Initial -> 6000/8000 |
| Knockdown 20276 | creature_ai_events 1165901: range event 0-10 yd, repeat 7000-10000, flags 1. Cast on **random hostile** (target_type 4). Spell: instant, 10 yd range, 2 s stun plus 463-537 damage | Classic: first 3.9 s, repeat 7.2+ (8.3, 8.6) s [S1 lines 57, 191]. ACID random target, 4-6 / 7-10 [S2]. "Knocks a target down for a few seconds" [S4] | Repeat MATCH. Initial about 0 s vs 3.9 s (minor). Target UNVERIFIED | A random target out of 10 yd makes the cast fail while the repeat timer still runs, so Knockdown lands less often than intended | Optional: initial delay through an in-combat timer event |
| Threat -30% on victim | 1165901 command 29 (`datalong` 1 = victim, `x` -30) on every trigger | No source has Destroyer threat reduction [S4, S2] | MISMATCH (unsupported) | Tank loses 30% threat about every 8.5 s | Delete the row `creature_ai_scripts` id=1165901 AND command=29 |
| Double Attack passive | `auras` NULL | cmangos '18943' [S3 line 467] | UNVERIFIED | as for the Giant | as for the Giant |
| Respawn and pairing | 21600 s, grouped with Giants | [S4] | MATCH | none | none |

## Lava Annihilator (11665)

Server: no AI name, no spell list, no script. `auras` '19194 19195'. 18 spawns at 10800 s. Randomly swaps with Firelord.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Random aggro | Aura 19195 "Hate to 90%": proc on melee hit, 100% chance, no proc cooldown. It triggers 9204 "Hate to Zero", which `SpellEffects.cpp:690` handles as `modifyThreatPercent(target, -100)`. Each hit wipes the victim's threat | "does not have a standard threat chart, but instead randomly attacks targets which have generated threat ... Can be taunted, but won't hold aggro for long" [S4] | MATCH | Intended: the raid stacks on it | none |
| Double Attack 19194 | Aura: 100% proc on melee hit, `spell_proc_event` cooldown 3000 ms, extra attack 18941 | ACID applies the same 19194+19195 [S2 1166501]. "no special attack" [S4] | MATCH (same as cmangos) | n/a | none |
| Banish | `mechanic_immune_mask` has no banish bit, so it can be banished | "These can be Banished by Warlocks" [S4] | MATCH | n/a | none |
| Fire resistance | `fire_res` 93, `nature_res` 93, no school immunity | n/a | UNVERIFIED | n/a | none |
| Melee | dmg mult 14.3, 1600 ms | "Hits a tank for 900 - 1100" [S4] | UNVERIFIED | n/a | none |
| Respawn | **10800 s** | "2 hour respawn timer ... share their respawn spots with the Firelords" [S4]. cmangos 9000 [S3] | MISMATCH | Low (raids over 2 h) | `creature` map 409, id 11665: spawntimesecsmin/max 10800 -> 7200 |
| Packing | 12 of 36 Annihilator/Firelord slots in aggro-together groups | n/a | UNVERIFIED | n/a | none |

## Firelord (11668), `script_name` mob_firelord

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Summon Lava Spawn | `molten_core.cpp:418,437,458-463`: casts **19569 "Split"** on self (not triggered). Initial `urand(7500,12500)`, repeat `urand(15000,20000)`. `JustSummoned` makes the spawn attack a random threat-list unit (`:446-449`) | Classic casts **19392 Summon Lava Spawn**, first at 10-14 s, repeat 16.8-19.5 s [S1 lines 53, 64-66, 188]. ACID 19392 at 10-15 / 15-20 [S2]. 2007 WoWWiki says "every 30 seconds or so" [S4 Lava Spawn]. The retail 2014 hotfix "less frequently" [S5] does not apply | Spell id MISMATCH. First timer MISMATCH. Repeat MATCH (Classic) | Wrong spell id in the combat log (addons and bot detection miss it), and a different spawn position. First add about 2 s early | `:418` 19569 -> 19392. `:437` -> `urand(10000,14000)` |
| Soul Burn 19393 | `:466-474`: random **player**, cast with `CF_TRIGGERED`. Initial `urand(4000,6000)`, repeat `urand(3000,4000)`. Spell: instant, 40 yd, 16 s: 250 fire per second (4000), silence, -50% physical damage done; magic | ACID 4-6 / 2-4 s [S2]. DBM warns per aura applied, with no timer [S1]. Dead server EventAI 1166801: 6 s / 15-22 s. Wiki: "dispel ... as soon as possible" [S5] | UNVERIFIED (sources conflict) | Possibly far too many silences if 15-22 s is right | Needs a Classic log. Note the dead row 1166801 |
| Soul Burn triggered | Instant anyway. Triggered skips cast checks and GCD | n/a | UNVERIFIED | Negligible | Optional: drop `CF_TRIGGERED` |
| Incinerate aura 19396 | `Aggro()` casts 19396 (`CF_TRIGGERED` and `CF_AURA_NOT_PRESENT`). A 100% melee proc then applies 19397: +25 fire damage taken for 60 s | ACID casts 19396 on spawn [S2 1166801] | MATCH (applied at aggro instead of spawn, harmless) | n/a | none |
| Fire melee | `damage_school` 2 | "Melee attacks deal about 1000-1200 Fire damage" [S5] | MATCH | n/a | none |
| Immunities | `school_immune_mask` 4 (fire). Mechanic mask includes banish and stun | "The Firelord and its spawns cannot be banished" [S5] | MATCH | n/a | none |
| Dead EventAI rows | `creature_ai_events` 1166801 and 1166802 (6 s/15-22 s Soul Burn, 10 s/18-20 s summon via 19392) never run | n/a | n/a | Misleading for anyone reading the DB | Delete them, or remove the script so the DB is the single source |
| Respawn | 7200 s | 2 h [S5] | MATCH | n/a | none |

## Lava Spawn (12265), summoned

Server: EventAI, `spell_list_id` 122650, level 60. Fire `school_immune`. Banish and stun immune.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Split timing | `creature_ai_events` 1226502: in-combat timer **10000/10000**, repeatable. Casts 19569 (interrupt previous) and emote text 7570. Then 1226503 (summoned 12265) casts 19570 triggered and despawns. Net effect: each spawn becomes 2 every 10 s | ACID: **30000/30000, non-repeatable** [S2 1226502-1226503]. "Will split into two Lava Spawns if it is not killed quickly" [S4]. "If not killed quickly enough, they will split into two" [S5] | UNVERIFIED (high impact) | At 10 s, an unattended spawn is 8 spawns after 30 s. At 30 s it is 2 | Get a Classic or sniff timing. If none exists, ACID's 30 s is the only numeric source |
| Fireball 19391 | 122650: castTarget **4 (random)**, initial 1000/1000, repeat 3000/3000, flags 0. Spell: **2.0 s cast** (ct 5), 40 yd, 192-258 fire | ACID: 19391 on **victim**, 0-1 s / 3 s [S2 1226501]. classicdb also lists 18108 (Fireball, level 60, 270-330) [S7] | Target UNVERIFIED (ACID disagrees). Spell UNVERIFIED | Random targeting spreads fire damage onto healers. Without a ranged flag it chases its victim while casting | none until confirmed |
| Melee | Fire school, dmg mult 3.75 | "Hits for 400 - 500 fire damage" [S4] | UNVERIFIED | n/a | none |
| Banish immunity | yes | "spawns cannot be banished" [S5] | MATCH | n/a | none |

## Flame Imp (11669)

Server: no AI name (BasicAI with spell list 116690). 50 spawns, 300-480 s respawn, 45 in aggro/respawn-together groups (flag 14). Stun, snare, root and bleed are allowed.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Fire Nova spell | 116690: **20602** (level 20, instant, 148-170 fire, **10 yd**), castTarget 0 | "Fire Nova - deals 600 - 700 fire damage" [S4]. cmangos `creature_template_spells` 11669 = **20203** (464-596 fire, **20 yd**) [S3]. classicdb lists 20203 [S7]. ACID uses 20602 [S2] | MISMATCH (moderate confidence) | About 3.5x less damage and half the radius | 116690 `spellId_1` 20602 -> 20203 |
| Fire Nova timers | initial 3000-12000, repeat 7000-18000 | ACID 5-15 / 4-7 s [S2]. No Classic log | UNVERIFIED | Possibly 2x fewer novas | none until a log exists |
| Respawn | 300-480 s | "may respawn" [S4]. "respawn quickly" [S5]. cmangos 420 s [S3] | MATCH | n/a | none |
| Pack linking | 45 imps grouped (aggro together, respawn together) | "the whole tunnel will chain aggro" [S4]. cmangos links imps to pack leaders [S3 lines 536-553] | MATCH | n/a | none |
| Fire resistance | `fire_res` 186 | "extremely resistant to fire" [S4] | MATCH | n/a | none |

## Lava Elemental (12076)

Server: no AI name, spell list 120760, `auras` '19640'. 14 spawns at 7200 s, all grouped under Firewalker packs (aggro together).

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Pyroclast Barrage 19641 | 120760: castTarget 0, initial 6000-9000, repeat 9000-14000. Spell: instant, 20 yd cone (target 24, radius 9), 6 s stun plus 250 fire per second for 6 s (1500) | Classic: first 6.5-13.5 s, repeat 8.3-20.7 s [S1 lines 56, 193]. "1500 fire damage over 6 seconds and stuns the target ... cone" [S4] | MATCH | n/a | none |
| Pummel 19640 | Aura: 100% melee proc, triggers 19639 interrupt | cmangos '19640' [S3 line 482] | MATCH (vs cmangos) | n/a | none |
| Strike | none | WoWWiki lists "Strike - 800-1000" [S4]. ACID none | UNVERIFIED | n/a | none |
| Banish | allowed | "These mobs are banishable" [S4] | MATCH | n/a | none |

## Lava Reaver (12100)

Server: EventAI, no spell list, `auras` NULL. 6 spawns at 7200 s, grouped under Firewalker.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Cleave 19642 | `creature_ai_events` 1210002: timer 8000-11000 / 12000-15000, flags 13. Cast 19642 on victim (interrupt previous). Spell: weapon +40, chain to 5 targets (`effectChainTarget` 5) | "Cleaves for 600 - 700 ... a chain cleave ... anyone within appx. 5 yards" [S4]. "affecting up to 5 targets" [S5]. ACID 4-12 / 3-8 s [S2] | Spell MATCH. Timer UNVERIFIED (ACID about 2x more frequent) | n/a | none until a log exists |
| Strike 19644 | 1210001: range event 0-5 yd, repeat 5000-7000. Victim. Weapon +30 | ACID 3-12 / 3-10 s [S2] | UNVERIFIED | n/a | none |
| Thrash passive | `auras` NULL | cmangos '12787' (35%, 4 s cooldown) [S3 line 485] | UNVERIFIED | n/a | If confirmed: `auras`='12787' |
| Banish | allowed | "These mobs are banishable" [S4] | MATCH | n/a | none |

## Lava Surger (12101), `script_name` mob_lava_surger

Server: 12 spawns at 1680 s, patrolling (`movement_type` non-zero), run speed 2.29.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Surge targeting | `molten_core.cpp:530-536`: farthest attacking player in line of sight, only if more than 7 yd away | "Charges toward the player on his threat list who is farthest away ... IF NO ONE IS FAR HE WILL NOT DO A KNOCKBACK" [S4]. "furthest down the threat list" [S5] | MATCH | n/a | none |
| Surge spell 19196 | Instant, 40 yd: charge (eff 96), knockback (BP 90, misc 50) plus 1000 physical to enemies within 10 yd of the target | "dealing 1000 damage to all players in melee range of that player and knocking them back" [S4] | MATCH | n/a | none |
| Surge timer | initial `urand(1000,2000)`, repeat **`urand(5000,6000)`** (`:507, :535`). Timers freeze while stunned or banished (`:524`) | Classic 7.1-14.5 s [S1 lines 51, 72]. Near-instant on some pulls [S1 line 190]. ACID 0-5 / 6-18 [S2]. Dead server EventAI 1210101: 3-6 s | Repeat MISMATCH. Initial MATCH | About 1.6x more charges and knockbacks | `:535` -> `urand(7000,14000)` |
| Respawn | 1680 s. On create, removed if Garr is DONE (`instance_molten_core.cpp:215-223`). `JustDied` sets a 7-day respawn once Garr is dead | "28 minutes respawn timer. Once Garr is killed they no longer respawn" [S4]. 1.4.0 note [S5]. Engadget agrees [S6]. cmangos `FLAG_CANT_SPAWN_IF_BOSS_DEAD` [S3 line 604] | MATCH | n/a | none |
| Patrol speed | `speed_run` 2.28571, all spawns moving | "patrolled at a blistering pace" [S6] | MATCH | n/a | none |
| Banish | allowed (and timers freeze while banished) | "Banishable by Warlocks" [S4] | MATCH | n/a | none |

---

## What was checked and could not be settled

- Wowhead was not fetched: it returns 403 to automated requests.
- classicdb.ch rate-limited after two NPC pages.
- No source found with a numeric 1.12 split timer for Lava Spawn, Soul Burn cadence, Flame Imp nova cadence, or Lava Reaver Cleave/Strike cadence.
- One Classic-era wiki was summarised by a search engine as "more than 20 seconds" for the split, but the page could not be located and read, so it is not cited.
- Melee damage multipliers cannot be compared across cores: vmangos and cmangos use different base damage tables. vmangos tuned several of these from hit logs (migrations 20231011030405 and 20231121204641).
