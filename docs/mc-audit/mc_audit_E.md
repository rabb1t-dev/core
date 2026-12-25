# Molten Core trash audit (E): Core Hounds, Ancient Core Hounds, Firewalker, Flameguard, other molten_core.cpp trash

Research only. Nothing in the repo or database was changed.

## Sources and method

**Server side (authoritative for this server)**
- `src/scripts/eastern_kingdoms/burning_steppes/molten_core/molten_core.cpp`: all line numbers below refer to this file unless stated. Also `instance_molten_core.cpp` and `molten_core.h`.
- World DB on the development server, read only: `creature_template`, `creature`, `creature_groups`, `creature_spells`, `creature_ai_events`, `creature_ai_scripts`, `spell_template` (highest build <= 5875), `gameobject_template`, `creature_onkill_reputation`.
- Cast times, durations, ranges and radii were decoded from the 1.12.1 client DBCs `SpellCastTimes`, `SpellDuration`, `SpellRange` and `SpellRadius`, found in the shared scratchpad `dbc/`.
- Engine semantics I checked before judging any row:
  - `CreatureAISelector.cpp:43-46`: script_name AI wins over ai_name. Firewalker has both, so its EventAI and `creature_spells` rows are **dead data**.
  - `CreatureAI.cpp:113-200`: spell-list delays are in seconds and multiplied by 1000 (`ObjectMgr.cpp:2041`).
  - `CreatureEventAI.cpp:793-812`: AURA and MISSING_AURA events run only in combat.
  - `SpellAuras.cpp:1508-1557`: a periodic trigger aura casts its spell from the aura holder at the aura holder unless something special-cases it.
  - `Unit.cpp:810-835`: `CREATURE_STATIC_FLAG_UNKILLABLE` clamps a unit at 1 HP.

**External**
- DBM-Vanilla MC trash module, which holds real Classic (1.13/Era) combat-log cast intervals per NPC id: https://github.com/DeadlyBossMods/DBM-Vanilla/blob/master/DBM-Raids-Vanilla/MC/MCTrash.lua (raw: https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/MCTrash.lua). The timer lines are 46-56 and the log comments 68-141.
- cmangos classic-db, a full DB dump of sniff-derived EventAI (`creature_ai_scripts` 1166601-1167310) and `creature_template`: https://github.com/cmangos/classic-db
- cmangos mangos-classic MC script, which has the `FireBlossom` AuraScript: https://github.com/cmangos/mangos-classic/blob/master/src/game/AI/ScriptDevAI/scripts/eastern_kingdoms/molten_core/molten_core.cpp
- Warcraft Wiki:
  - https://warcraft.wiki.gg/wiki/Core_Hound_(Molten_Core)
  - https://warcraft.wiki.gg/wiki/Ancient_Core_Hound_(Molten_Core)
  - https://warcraft.wiki.gg/wiki/Firewalker
  - https://warcraft.wiki.gg/wiki/Flameguard
  - https://warcraft.wiki.gg/wiki/Molten_Core
- Sources that could not be used:
  - web.archive.org (vanilla-era WoWWiki snapshots) cannot be fetched by the fetch tool, so no 2005-2007 snapshot was read.
  - Wowhead was not attempted (403 policy).
  - BigWigs Classic `TheMoltenCore.lua` is the Season of Discovery "The Molten Core" boss module, not trash, so it has no relevant data.

**Caveat on DBM timers.** These are Classic 2019 / Era logs, built from 1.12 data, so they are the best public measurement of 1.12-era cadence. The `pull:` value in each comment counts from the start of the trash session, so it says nothing about first-cast timers. Only the intervals between casts are usable.

## Scope: which creatures are really trash

Map 409 spawns (`creature`) were enumerated, and every entry below was accounted for:

| Entry | Spawns | Where | Trash? |
|---|---|---|---|
| 11671 Core Hound | 25, as 5 groups of 5 (`creature_groups` leaders 56629/56634/56639/56644/56650, flags 46) | Magmadar cave | yes |
| 11673 Ancient Core Hound | 15, waypoint patrols, 1080 s respawn | throughout | yes |
| 11666 Firewalker / 11667 Flameguard | 13 each, in 13 "lava packs" (Firewalker + Flameguard + a Lava Reaver or 2 Lava Elementals, group flag 2 = aggro together, 7200 s respawn) | Geddon/Shazzrah area | yes |
| 11661 Flamewaker | 2 (56738/56739), grouped with Gehennas 56737 | Gehennas only | no, boss add |
| 11662 Flamewaker Priest | 4, grouped with Sulfuron 56677 | Sulfuron only | no, boss add |
| 12119 Flamewaker Protector | 2, grouped with Lucifron 56605 | Lucifron only | no, boss add |
| 11672 Core Rager | 2, grouped with Golemagg 56684 | Golemagg only | no, boss add |
| 11663 Flamewaker Healer / 11664 Flamewaker Elite | 0 static spawns | summoned by Majordomo | no |

Other trash scripts in `molten_core.cpp`, covered briefly at the end:
- `mob_firelord` (11668)
- `mob_lava_surger` (12101)

## Top findings (gameplay-affecting MISMATCHes, most severe first)

1. **Ancient Core Hound breathes the wrong spell, about twice as often** (`molten_core.cpp:125,176,215-219`).
   - The script casts **Cone of Fire 19630**, which is the Flameguard's spell: 1388-1612 Fire in a 20 yd cone. The first cast comes at 4-7 s, then it **repeats every 6-8 s**.
   - Classic combat logs show npc 11673 casting **Lava Breath 19272** instead: 1157-1343 Fire in a 35 yd cone, at intervals of 12.1-19.4 s (DBM `MCTrash.lua:50,81-83`).
   - cmangos sniff EventAI agrees: Lava Breath, 8-12 s initial, 9-14 s repeat (classic-db `creature_ai_scripts` 1167304).
   - Net result: roughly 2.3x the breath frequency and about 20% more damage per breath. The cone is shorter (20 yd instead of 35 yd), so the hit pattern differs too.
   - This is the most damaging trash divergence found. Cone of Fire never appears against 11673 in any source.
2. **Ancient Core Hound applies Core Hound's stacking Serrated Bite bleed** (19771: 50/s for 30 s, stacks to 10) to its victim every 6 s (`:127,229-237`).
   - Neither cmangos sniff EventAI (rows 1167301-1167310) nor the Warcraft Wiki ACH ability list mentions a bleed for ACH. The bleed belongs to 11671.
   - Up to +500 DPS on the ACH tank.
   - Verdict: likely MISMATCH. No source shows 11673 casting 19771.
3. **Flameguard Cone of Fire is too frequent.**
   - Server: `creature_spells` 116670 slot 1, a fixed 12 s initial cast then a **fixed 10 s** repeat.
   - Classic logs: 13.5-15.9 s (DBM `MCTrash.lua:52,141`). cmangos: 8-16 s initial, 12-14 s repeat.
   - That is about 45% more frontal 1.5k Fire hits on the melee.
4. **Lava Surger Surge is too frequent** (`:535`).
   - Server: a fixed 5-6 s repeat.
   - Classic logs: 5.9-14.5 s, mean about 9.6 s (DBM `:49,76`). cmangos: 12-15 s.
   - Surge does 1000 damage plus a knockback to the target and everyone within 10 yd.
5. **Firewalker Fire Blossom cadence is fixed at 12 s** (`:76-85`).
   - Classic logs: 11.1-19.6 s, observed 13.2/13.4/19.5/19.6 (DBM `:54,120-121`).
   - About 30% more blossoms. Each blossom is 6 x ~3000 Fire on random raid members.
   - The server's own dead `creature_spells` row 116660 (11-19 s) was right but is unused, because script_name wins.
6. **Firewalker Incite Flames timing is slightly slow:** 20 s first cast and a fixed 20 s repeat (`:62,87-93`), against 17.0-18.2 s in the Classic logs (DBM `:53,127`). Low impact (less fire-resistance shred).
7. **Flameguard death effect is UNVERIFIED but possibly missing.**
   - cmangos casts **Summon Flames 19629** on death (classic-db 1166704). It places GO 177764 "Inferno", a 15 s trap that fires **Flames 19628** (750 Fire, 10 yd) on a 2 s cooldown.
   - Server: the death event only removes Fire Shield (`creature_ai_events` 1166704).
   - The spell ids 19626-19631 form one contiguous Flameguard family, and GO 177764 exists in the 1.12 data. That points toward the cmangos version, but no vanilla or Classic text source confirming a death fire patch was found.

Non-mismatch notes that matter for bot work (implementation divergences, no vanilla source contradicts them):
- **A feign-dead Core Hound remains a live, attackable unit pinned at 1 HP.** It has `UNKILLABLE` (`static_flags1` 0x8), `UNIT_DYNFLAG_DEAD`, Pacify Self and stand state dead (`:301-319`). It stays on threat lists, and any damage done to it is wasted. Vanilla presents it as a corpse.
  - Bots must skip hounds that carry aura 19951 (Pacify Self) or `UNIT_DYNFLAG_DEAD`. The way to kill a pack is still to bring all five to "dead" within 10 s.
- **Core Hound and Firewalker call `SetInCombatWithZone()` on aggro** (`:68,338`). The whole instance enters combat and lands on their threat lists.
  - For Firewalker this means a Fire Blossom tick can roll a far-away player, fail the 40 yd range check, and be silently wasted.
  - cmangos does not do this. No vanilla source either confirms or denies it, so it is UNVERIFIED.

## 11671 Core Hound

Template:
- Level 61, health multiplier 15, armor x1.15, damage x10, physical melee at 2.0 s.
- `script_name` mob_core_hound, `spell_list_id` 0.
- Fire res 93; immune to stun, fear, root, snare, banish, polymorph and others (mask 646135647).
- `static_flags1` = NO_XP | NO_LOOT | UNKILLABLE | DO_NOT_PLAY_WOUND_ANIM | LARGE_AOI.
- `loot_id` and `skinning_loot_id` are 0. 3600 s respawn.
- cmangos `creature_template` 11671: health 47160, Loot 0, Skin 0, the same immunity set with minor bit differences.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Pack composition | 5 packs x 5 (`creature_groups`, flags 46 = AGGRO_TOGETHER, EVADE_TOGETHER, RESPAWN_TOGETHER, RESPAWN_ALL_ON_ANY_EVADE) | "There are five packs" (https://warcraft.wiki.gg/wiki/Core_Hound_(Molten_Core)) | MATCH | - | - |
| Respawn | 3600 s; removed on respawn once Magmadar is DONE (`instance_molten_core.cpp:206,392`) | "They respawn in 60 minutes" (same URL). The post-Magmadar removal is not stated for 11671 | MATCH (respawn time); UNVERIFIED (removal) | - | - |
| Revive rule | When lethal damage lands, `DamageTaken` (`:341-350`) calls `FeignDeath`: HP 1, auras cleared, Pacify Self 19951, dead stand state and dynflag, 10 s timer. When the timer expires (`:358-384`), the hound scans **all** 11671 within 100 yd that are in combat with HP > 1. If any exist it revives (`ResurrectSelf` `:288-299`: Full Heal 17683, triggered Fire Nova Visual 19823, emote 7867). Otherwise `Kill_Self` (`:321-326`) | "must be defeated within ten seconds of each other or their corpse will be reignited by the living hounds"; "come back to life, with full health, if they are dead for over 10 seconds and there is still a member of their pack alive"; "If you pull a second pack while the first pack is still on the ground, the second pack WILL revive the first one" (same URL) | MATCH, including cross-pack revive | - | - |
| "Dead" hound representation | Still a unit at 1 HP, unkillable, on threat lists, selectable by AI and spells; it only looks dead | A corpse (wiki wording) | DIVERGENCE (implementation; vanilla internals unknown) | AoE and bots waste damage on it; bot targeting can lock onto it | Bot side: skip units with aura 19951 or `UNIT_DYNFLAG_DEAD`. Optional server change: add `UNIT_FLAG_NOT_SELECTABLE` in `FeignDeath` and remove it in `ResurrectSelf` |
| Edge case: lethal hit with no victim | `FeignDeath` returns early if `SelectHostileTarget()` fails (`:303-304`); UNKILLABLE then leaves the hound alive at 1 HP and not feigned | - | Server bug (rare) | A 1 HP hound that can only die through the feign path on its next hit | Move the victim check after the feign, or always feign |
| Final death | `Kill_Self` deals 1 self-damage and then `ForcedDespawn()`, so the corpse vanishes instantly and the kill is credited to itself | No loot or skin in cmangos either; corpse persistence not documented | UNVERIFIED (cosmetic) | None with no loot | - |
| Serrated Bite 19771 | `DoCastSpellIfCan(victim)`, not triggered; 19771 is instant, 10 yd, bleed 50/s for 30 s, stacks to 10, mechanic bleed. First cast at 4-7 s, then 4-7 s regardless of stacks (`:330,392-398`) | Wiki: 50/s for 30 s, stacks 10 times. cmangos 1167101: cast only when the target lacks 10 stacks, 5-9 s repeat | MATCH on spell; minor timing difference (UNVERIFIED which is right) | Negligible | Optional: `urand(5000,9000)` |
| Melee | Physical, 2.0 s, damage x10 | "Hits most tanks for about 300-400" (wiki) | UNVERIFIED (not measured) | - | - |
| Aggro | `SetInCombatWithZone()` (`:336-339`) | Not in cmangos; no vanilla text | UNVERIFIED | Whole raid in combat on every pack pull | - |
| Immunities | Stun, fear, root, snare, polymorph, banish, silence, disarm, interrupt, daze, sap; not bleed | cmangos is essentially the same (also pacify and fumble) | MATCH (within noise) | - | - |
| Detection range | 20 yd | cmangos 18 | UNVERIFIED | Minor | - |

## 11673 Ancient Core Hound

Template:
- Level 62, health x35, damage x16, `damage_school` 2 (Fire), 2.0 s attack.
- Aura 18950 (stealth and invisibility detection). Fire res 93.
- `script_name` mob_ancient_core_hound, loot and skinning 11673, 1080 s respawn, 15 waypoint patrollers, `SetNoCallAssistance(true)` (`:180`).
- Hydraxian Waterlords rep: 40 per kill up to Honored (`creature_onkill_reputation`, faction 749).
- cmangos is the same on health, damage, loot and skin. Its detection range is 30 (server: 20).

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Breath | `CastSpell(self, 19630 Cone of Fire, false)`: instant, tgt 24, 20 yd, 1388-1612 Fire. First cast 4-7 s, repeat 6-8 s (`:125,176,215-219`) | Lava Breath 19272 (instant, tgt 54, 35 yd, 1157-1343 Fire) cast by npc 11673 at intervals of 16.0/13.8/18.3/12.1 and 19.4/12.4/15.7 s (DBM `MCTrash.lua:50,81-83`). cmangos 1167304: Lava Breath 8-12 s initial, 9-14 s repeat. Wiki: "Long Range AE dealing about 800 fire damage" (https://warcraft.wiki.gg/wiki/Ancient_Core_Hound_(Molten_Core)) | **MISMATCH** | About 2.3x the breath casts, about 20% more per hit, wrong range | `:125` SPELL_CONE_OF_FIRE: 19630 to 19272; `:176`: `urand(4000,7000)` to `urand(8000,12000)`; `:218`: `urand(6000,8000)` to `urand(12000,19000)` |
| Serrated Bite 19771 | Cast on the victim every 6 s when in melee range (`:127,178,229-237`) | Not in cmangos EventAI for 11673; not listed by the wiki | **Likely MISMATCH** | Stacking bleed up to 500/s on the tank | Remove the `SPELL_BITE` block at `:229-237` |
| Melee | Auto-attack replaced: every swing casts **triggered** Vicious Bite 19319 (weapon damage +0, physical) (`:239-247`). Fire `damage_school` is therefore never used | cmangos: Vicious Bite on a 1 s timer (1167303). Wiki: "Normally hits a tank for 200-300 damage"; "Frontal bite attack that will hit everyone in melee range in the front 180 degrees" | UNVERIFIED (school and frontal-hit nature are unclear; 19319 DBC target is single-target 6) | - | - |
| Random debuff | One of 19364/19365/19366/19367/19369/19372, chosen with `urand(0,5)` in `Reset()` (`:155-175`). Self-centred AoE, 45 yd radius. First cast 12-15 s, then 14-24 s (`:177,222-227`) | cmangos: a random phase 0-5 chosen on aggro, with per-debuff timers: Stomp 5-10/8-12, Dread 9-14/17-24, Despair 10-17/13-18, Cauterizing 11-16/13-18, Withering 7-11/14-18, Hysteria 6-10/14-19 (1167302, 1167305-1167310). Wiki lists the same six, one per hound | MATCH (set and one-per-hound); timers UNVERIFIED | Ground Stomp (5 s AoE stun) would come up to about 2x as often in cmangos | - |
| Debuff values (DBC b5302+) | Stomp: 5 s stun. Dread: -50% cast speed, +100% attack time, 15 min, magic. Cauterizing: -200 fire res, 15 min. Withering Heat: -35% max HP, 15 min. Despair: 5 s confuse. Hysteria: -50% Int and Spi, 15 min, curse (dispel 2) | Wiki: Withering 15%, Despair 3 s (the wiki values look like recollection; the client DBC is primary data) | MATCH (DBC) | - | - |
| Respawn | 1080 s; removed once Magmadar is DONE | "18 minute respawn timer"; "They no longer respawn once Magmadar is killed" (wiki) | MATCH | - | - |
| Stealth detection aura 18950 | Template `auras` | cmangos casts 18950 on spawn | MATCH | - | - |

## 11666 Firewalker

Template:
- Level 61-62, health x25, damage x9.95, Fire melee.
- `school_immune_mask` 4 (Fire). Immune to banish, stun, fear and others; **not** immune to interrupt or disarm (Flameguard is).
- `ai_name` EventAI **and** `script_name` mob_firewalker; the script wins.
- Rows that are therefore dead: `creature_spells` 116660 (Fire Blossom 14-18/11-19 s, Incite 8-12/12-15 s) and `creature_ai_events` 1166602/1166603.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Fire Blossom | Casts 19636 on self (root plus a 1 s periodic trigger of 19637 for 6 s). The periodic trigger targets the Firewalker itself (no special case in `SpellAuras.cpp`), so it hits its own fire immunity. Damage instead comes from 6 script casts of 19637 (2775-3225 Fire, 40 yd) on `ATTACKING_TARGET_RANDOM` at 1 s intervals (`:76-85,95-107`). First at 6 s, then a fixed 12 s | cmangos `FireBlossom` AuraScript sends each periodic tick to a random attacking target (mangos-classic `molten_core.cpp`), which gives the same 6 random hits. DBM: 19636 cast intervals 19.5, 19.6, 13.2, 13.4 s; CD 11.1-19.6 (`MCTrash.lua:54,120-121`). cmangos 1166602: 5-8 s initial, 12-17 s repeat | Mechanics MATCH; **cadence MISMATCH** | About 30% more blossoms | `:79`: `12000` to `urand(11000,19000)`; `:59`: `6000` to `urand(5000,8000)` |
| Fire Blossom retry bug | If the 19636 cast fails, `:81-82` resets `m_uiNbBlossom=6` and the prepare timer on every tick, so no ticks fire until the cast succeeds | - | Server bug (low) | Delays blossoms | Move `m_uiNbBlossom=6` and the prepare timer inside the CAST_OK branch |
| Melee during Blossom | Melee continues while rooted | Dead EventAI 1166602 disabled melee during the aura; no vanilla text | UNVERIFIED | Minor | - |
| Incite Flames 19635 | Cast at the victim, but the spell is self-centred AoE 30 yd: -50 fire res, stacks 5, 60 s, magic. First 20 s, fixed 20 s repeat (`:62,87-93`) | DBM: intervals 18.2/17.1/17.0, CD 12.1-18.2 (`:53,127`). cmangos 1166601: 7-11 s initial, 8-15 s repeat | **MISMATCH (minor)** | Less fire-resist shred | `:62` to `urand(7000,11000)`; `:90` to `urand(12000,18000)` |
| Aggro | `SetInCombatWithZone()` (`:66-69`) | Not in cmangos | UNVERIFIED | Fire Blossom picks among every player in the instance; out-of-range picks are wasted ticks | - |
| Pack link | Group flag 2 with Flameguard and a Lava Reaver or 2 Lava Elementals; 13 packs | Wiki: linked with a Flameguard and two Lava Elementals or a Lava Reaver (https://warcraft.wiki.gg/wiki/Flameguard search summary) | MATCH | - | - |
| Respawn | 7200 s | - | UNVERIFIED | - | - |

## 11667 Flameguard

Template: same as Firewalker on stats. EventAI with `creature_spells` 116670 (live).

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Fire Shield 19626 | EventAI MISSING_AURA (1166703), cast with flags 3 (triggered, interrupt previous) on self. Permanent aura that triggers 19627 every 2 s: 250 Fire to enemies within 10 yd. Applied only once in combat (`CreatureEventAI.cpp:806-812`) | cmangos casts it on spawn (1166701) | MATCH (effect); applied later than cmangos (UNVERIFIED) | Negligible | - |
| Cone of Fire 19630 | `creature_spells` 116670 slot 1: victim, `castFlags` 4 (force), instant, 20 yd cone, 1388-1612 Fire. Initial 12 s, repeat fixed **10 s** | DBM: 15.9/13.5/15.8, CD 13.5-15.9 (`MCTrash.lua:52,141`). cmangos 1166702: 8-16 s initial, 12-14 s repeat. Wiki lists Cone of Fire | **MISMATCH** | About 45% more frontal 1.5k hits | `creature_spells` 116670: `delayInitialMin_1/Max_1` 12/12 to 8/16; `delayRepeatMin_1/Max_1` 10/10 to 13/16 |
| Melt Armor 19631 | Slot 2: initial 8 s, repeat 15 s. Self-centred 30 yd AoE, -1000 armor, stacks 10, 60 s, not dispellable | cmangos 1166703: 5-8 s initial, 7-11 s repeat. Wiki: "Reduces the armor of nearby enemies for 1 min." No Classic log timer | UNVERIFIED (cmangos is about 1.7x more frequent) | Tank armor loss | Optional: repeat to 7-11 if adopting cmangos |
| Death effect | Removes Fire Shield (1166704) | cmangos 1166704: Summon Flames 19629, which places GO 177764 "Inferno" (trap, spell 19628 Flames 750 Fire, 10 yd, 2 s cooldown) for 15 s. Spell ids 19626-19631 are one Flameguard family. No vanilla or Classic text found | UNVERIFIED | Possibly missing a 15 s fire patch where melee stand | If adopted: add `creature_ai_scripts` command 15, `datalong` 19629, flags 2 to script 1166704 |
| Immunities | Includes interrupt and disarm | cmangos similar | MATCH | - | - |

## Other trash in molten_core.cpp (brief)

| Creature / mechanic | Server | Reference | Verdict | Fix |
|---|---|---|---|---|
| Firelord 11668: Summon Lava Spawn | Casts **19569 "Split"** (the Lava Spawn's own split spell, summon 12265) at 7.5-12.5 s, then 15-20 s (`:418,437,458-463`) | DBM logs **19392 Summon Lava Spawn** from 11668 at 18.1/18.4/18.1/16.8/17.1/19.5/18.2 s (`MCTrash.lua:51,68-70`). cmangos 1166803 also uses 19392 | Timing MATCH; spell id MISMATCH (both summon 12265 for 60 s; combat-log name differs) | `:418` 19569 to 19392 (low impact) |
| Firelord: Soul Burn 19393 | Triggered (`CF_TRIGGERED`) on a random player, 3-4 s (`:466-474`). The spell is instant anyway, so no cast bar is lost. 250/s for 16 s, pacify (blocks spellcasting per the spell description), -50% physical damage, magic | cmangos 1166802: 4-6 s initial, 2-4 s repeat | MATCH (within range) | - |
| Firelord: Incinerate 19396 | Aura on aggro (proc: stacking +25 Fire damage taken, 60 s, 100 stacks) | cmangos casts it on spawn | MATCH | - |
| Lava Surger 12101: Surge 19196 | Farthest player in line of sight beyond 7 yd. 1-2 s initial, **fixed 5-6 s** repeat (`:507,530-536`) | DBM: 9.7, 7.2, 7.4, 14.5, 7.5, 11.9, 13.5, 7.5, 5.9, 11.0 s (`:49,76`). cmangos 1210101: random target, 12-15 s | **MISMATCH** | `:535` `urand(5000,6000)` to `urand(7000,14000)` |

## Cross-scope observation (for whoever audits Lucifron)

Lucifron (guid 56605) has `movement_type` 2, with a 39-node `creature_movement` path spanning x 1000-1120, y -1018 to -958. That path runs through the Core Hound pack area, and pack 56629 spawns about 12 yd from Lucifron's spawn point.

cmangos classic-db spawns Lucifron at (1000.2, -955.4) with no movement. Whether vanilla Lucifron patrolled through the hound packs should be checked in the boss audit, because a patrol there causes boss-plus-pack pulls.
