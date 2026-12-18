# Molten Core server-behaviour audit, part B: Geddon, Shazzrah, Sulfuron (+ Priests), Golemagg (+ Core Ragers)

Research only. No repo file, service or database row was changed.

## Sources used

- Local scripts: `src/scripts/eastern_kingdoms/burning_steppes/molten_core/boss_baron_geddon.cpp`, `boss_shazzrah.cpp`, `boss_sulfuron_harbinger.cpp`, `boss_golemagg.cpp`. Engine code: `src/game/Spells/SpellEffects.cpp`, `src/game/Spells/Spell.cpp`, `src/game/Spells/SpellAuras.cpp`, `src/game/Objects/Creature.cpp` (`TryToCast`, `LoadDefaultAuras`) and `src/game/ScriptMgr.cpp`.
- World DB on vmangos-host: `creature_template`, `creature_spells` (116620), `creature_groups`, `creature_addon`, `spell_script_target`, `spell_template` (highest build <= 5875), `broadcast_text`. `creature_ai_events` has no rows for any of these six entries. `spell_cone`, `spell_threat` and `spell_disabled` have no rows for any spell involved.
- DBC index values were decoded from `/home/rabb1t/server/data/5875/dbc/*.dbc` on the Pi, which are the files the server itself loads:
  - Cast time: 1=0 ms, 3=500 ms, 5=2000 ms.
  - Radius: 9=20 yd, 10=30 yd, 11=45 yd, 12=100 yd, 13=10 yd, 19=18 yd.
  - Duration: 1=10 s, 5=300 s, 9=30 s, 21=infinite, 29=12 s, 31=8 s, 39=2 s, 85=18 s, 86=21 s.
  - Range: 1=self, 4=30 yd, 5=40 yd, 7=10 yd, 13=50000 yd, 14=60 yd, 36=45 yd.
- BigWigs Classic (timers measured on Classic 1.13 and Era servers): https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/master/MoltenCore/BaronGeddon.lua, `.../Shazzrah.lua`, `.../Sulfuron.lua`, `.../Golemagg.lua`
- DBM Vanilla (measured variance timers, "v<min>-<max>"): https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/MC/Geddon.lua, `.../Shazzrah.lua`, `.../Sulfuron.lua`, `.../Golemagg.lua`
- cmangos classic ScriptDev: https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/AI/ScriptDevAI/scripts/eastern_kingdoms/molten_core/boss_baron_geddon.cpp (and `boss_shazzrah.cpp`, `boss_sulfuron_harbinger.cpp`, `boss_golemagg.cpp`). Also https://raw.githubusercontent.com/cmangos/mangos-classic/master/src/game/Spells/SpellEffects.cpp, cases 18947 and 23138.
- Warcraft Wiki: https://warcraft.wiki.gg/wiki/Baron_Geddon, https://warcraft.wiki.gg/wiki/Shazzrah, https://warcraft.wiki.gg/wiki/Sulfuron_Harbinger, https://warcraft.wiki.gg/wiki/Golemagg_the_Incinerator, https://warcraft.wiki.gg/wiki/Flamewaker_Priest
- Era guides (Ten Ton Hammer, Byron Mudry, 27 June 2005, i.e. patch 1.5/1.6):
  - https://www.tentonhammer.com/guides/mc-boss-guide-boss-5-baron-geddon
  - https://www.tentonhammer.com/guides/mc-boss-guide-boss-6-shazzrah
  - https://www.tentonhammer.com/guides/mc-boss-guide-boss-7-golemagg
- Other: classicdb issue https://www.github.com/classicdb/database/issues/253, which cites the 2014 wowwiki Baron Geddon page. Search-result snippets from https://www.wowhead.com/tbc/npc=12056/baron-geddon (Armageddon at 2%) and https://cn.wowhead.com/?npc=12056 / https://www.wowhead.com/classic/news/wow-classic-molten-core-raid-strategy-guides-and-boss-tips-295175 (fire immunity). Wowhead itself was not fetched: it returns 403.
- Not reachable: web.archive.org (blocked by the fetch tool), pretbc.fandom.com (HTTP 402) and icy-veins (HTTP 403).

### Caveats on the sources

- BigWigs and DBM timers come from Classic 1.13 and Era logs. Those servers ran 1.12 game data on a modern engine. For these four bosses no 1.12 to 1.13 behaviour change is documented, apart from the Season of Mastery and Season of Discovery changes, which are ignored here.
- cmangos timers are not sniff-derived in most cases. Its own comments say "These times are probably wrong" and "need confirmation". It is used as corroboration only.
- **Spell data (cast times, radii, damage) comes from the client 1.12 DBC and is treated as authoritative.**

### How casts work on this server

`Creature::TryToCast` (src/game/Objects/Creature.cpp:3950) creates `Spell(this, info, flags & CF_TRIGGERED)`. A non-triggered cast plays the DBC cast time. Every boss spell in this scope has `castingTimeIndex` 1 (instant) except two:
- Arcane Explosion 19712: index 3, 500 ms.
- Dark Mending 19775: index 5, 2000 ms.

So the Onyxia class of bug, where a triggered cast skips a real cast bar, cannot occur here. I checked every cast: none of them suppresses a DBC cast time.

---

## Top findings: mismatches that affect gameplay, most severe first

1. **Golemagg's 10% transition casts Attract Rager (20544) on everyone within 100 yd, players included.**
   - `boss_golemagg.cpp:142` casts 20544. Its effects use target type 7 (`TARGET_ENUM_UNITS_SCRIPT_AOE_AT_SRC_LOC`), and there is no `spell_script_target` row for 20544.
   - `Spell.cpp:2318-2325` therefore falls back to `FillAreaTargets(..., SPELL_TARGETS_ALL)` with radius 100 yd. Every unit in range is hit, players and pets included.
   - The spell applies 2 s `SCHOOL_IMMUNITY` for all schools (mask 127) and taunt immunity, plus a 4000 threat effect. Its attributesEx 0x10008000 includes the "immunity purges effect" bit, so `SpellAuras.cpp:4078-4100` strips negative auras.
   - Expected result: at 10% the whole raid gets 2 s of total immunity, and Magma Splash stacks, Pyroblast DoTs and Mangle are cleansed. Golemagg himself may also get 2 s of immunity.
   - Earthquake is only scheduled if this cast returns CAST_OK (`:142-146`), so the Earthquake phase depends on a spell no vanilla source mentions. cmangos does not cast it.
   - This is inferred from code and DB rows. It has not been observed in game.
   - **Fix:** drop the 20544 cast and schedule Earthquake directly at <10%. Alternatively add `spell_script_target (20544, 1, 11672)` so the spell only hits Core Ragers.
2. **Shazzrah's Gate (blink plus threat wipe) fires about 1.5 times too often.**
   - Server: first at 25-30 s, then every 25-35 s (`boss_shazzrah.cpp:58,127`).
   - Classic: first at 30-34 s, then every 42-49 s (DBM `v30.3-34.1` / `v42.1-48.6`; BigWigs 30 s / 41-50 s). Wiki and the 2005 guide both say "roughly 45 s".
   - Each Gate is a full threat wipe, so the tank re-establishes threat roughly twice as often as in vanilla.
3. **Baron Geddon's Armageddon starts below 5% health; vanilla is 2%.**
   - Server: `boss_baron_geddon.cpp:94` (`< 5.0f`).
   - Sources: cmangos uses `<= 2.0f`, Wowhead TBC (search snippet) says "2% health", and the classicdb issue citing the wowwiki page says 2%.
   - At 5% the raid loses about 3% of the boss's health in melee DPS window, and any melee who stay take 7600-8400 Fire damage (20 yd).
4. **Living Bomb and Ignite Mana can be cast during Inferno.**
   - The Living Bomb and Ignite Mana timers run before the Inferno block (`boss_baron_geddon.cpp:106-158`). Inferno's pacify does not stop them, because Living Bomb has `preventionType` 0 and Ignite Mana has 1 (silence).
   - The wiki says that during Inferno Geddon "cannot move or use his other abilities".
   - A bomb on a melee player during Inferno is a raid-damage spike that vanilla did not have.
5. **Inferno's first pulse lands at t=0, the moment it is cast.**
   - The server sets `Tick = 1000` at the cast (`:152`), and the same `UpdateAI` pass then deals 500 damage immediately. Pulses run at t=0..7 and the root clears at about 7 s.
   - The DBC aura 19695 (periodic 1000 ms, 8 s) pulses at t=1..8, and cmangos drives the same 500/500/1000/1000/2000/2000/3000/5000 table off those aura ticks.
   - Melee therefore get no grace second to start running, and every escalation step comes 1 s early. This is the same kind of bug as the Onyxia one, at small scale.
   - **Fix:** at `:152` set `Tick = 0` instead of `1000`.
6. **Sulfuron casts Dark Strike (19777), which belongs to the Flamewaker Priests.**
   - Server: Sulfuron casts it on his victim every 15-18 s (`boss_sulfuron_harbinger.cpp:31,54,133-138`), adding about 600 Shadow damage to the tank.
   - cmangos gives Dark Strike only to the priests. The Sulfuron wiki page does not list it, while the Flamewaker Priest wiki page does.
   - The priests already cast it from `creature_spells` 116620, slot 4.
7. **Sulfuron's Inspire can be applied twice in one tick, and a failed cast stalls the AI.**
   - `:102-109`: if a priest lacks the buff, Inspire is cast on the priest and then cast again on Sulfuron in the same tick. If the priest cast fails, `return` skips everything else, including melee, and retries every tick.
   - Sources (wiki, cmangos, BigWigs/DBM tracking "on an ally") describe one target per cast. Two Inspired units at once means +100% attack speed and +25% damage on two hitters.
8. **Geddon timers run somewhat fast.**
   - Living Bomb: server first at 15-20 s, then every 12-15 s. Classic observed every 11.3-30.1 s (DBM). The server sits at the bottom of the observed range, so bombs come more often.
   - Ignite Mana: server first at 10-15 s, then every 20-30 s. Classic first at about 6 s (BigWigs) or 6.3-27.5 s (DBM), then every 27 s (BigWigs) or 25.9-44 s (DBM).
   - Inferno: server every 18-24 s from cast. Classic every 21-29 s (BigWigs) or 21-37.2 s (DBM).
9. **Shazzrah's Deaden Magic (19714) is effectively permanent.**
   - Server: first at 5 s, then every 7-14 s, for a 30 s buff that halves magic damage taken (`boss_shazzrah.cpp:56,101`). A purge buys at most 7-14 s.
   - cmangos uses 24 s first and 35 s repeat. BigWigs and DBM track only the buff, not a cooldown, so this is **unverified**. It is a likely DPS-loss mismatch.

Smaller items (first Counterspell late, Gate not followed by an Arcane Explosion, Shazzrah's Curse gated on the tank, Flamewaker Priest DoTs only on the victim) are in the tables below.

---

## Baron Geddon (12056)

From `creature_template`:
- Rank 3, health_multiplier 176, damage_multiplier 14.05.
- `school_immune_mask` 4 (Fire).
- `script_name` boss_baron_geddon; `spell_list_id` 0, so all spells come from the script.
- `creature_addon` has no auras. Spawn guid 56655.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Fire immunity | `school_immune_mask`=4 | Geddon "completely immune" to Fire (cn Wowhead Classic guide, via search snippet: https://www.wowhead.com/classic/news/wow-classic-molten-core-raid-strategy-guides-and-boss-tips-295175) | MATCH (weakly sourced) | Fire mages do nothing | none |
| Zone combat | `SetInCombatWithZone()` on aggro (:74) | not documented | UNVERIFIED | Whole raid in combat at pull | none |
| Inferno: cast | 19695 via `DoCastSpellIfCan(self)` (:148). Instant (ct idx 1, not triggered). Aura 8 s (dur 31): periodic trigger 18947 every 1000 ms, root, pacify | BigWigs: SPELL_CAST_SUCCESS, then an 8 s bar (BaronGeddon.lua). No emote or warning in any source | MATCH (no warning exists in vanilla; instant is correct) | n/a | none |
| Inferno: damage per pulse | Script ticks 19698 manually: 500, 500, 1000, 1000, 2000, 2000, 3000, 5000 (:165-189). 18947 has no handler on this server, so the aura's own tick is a no-op. Radius 20 yd (19698 radius idx 9) | cmangos: identical table, driven off aura ticks (SpellEffects.cpp case 18947). 2005 guide: "first 2 pulses 500, next 2 1000, last 2 2000" (tentonhammer boss-5) | MATCH for the first six; last two (3000/5000) UNVERIFIED beyond cmangos | Lethal last pulses for melee who stay | none |
| Inferno: pulse timing | First pulse at t=0 (`Tick=1000` at :152, consumed in the same update). Pulses about 1 s apart, t=0..7. Root cleared at the 8th pulse (~7 s) | Aura amplitude 1000 ms, so the first tick is at t=1 s and the last at t=8 s (DBC 19695; cmangos uses the aura ticks) | **MISMATCH** | No reaction time before the first pulse; escalation 1 s early | `boss_baron_geddon.cpp:152` `Tick = 1000;` -> `Tick = 0;`. Better: drop the manual tick and handle 18947 like cmangos does |
| Inferno: other abilities during it | Living Bomb and Ignite Mana timers keep running and casting (:106-158 run before the Inferno block). Only melee is suppressed (`return` at :194) | "While active, he cannot move or use his other abilities" (https://warcraft.wiki.gg/wiki/Baron_Geddon) | **MISMATCH** | Bomb or Ignite Mana during Inferno | Move the `if (m_bInferno) {...}` block above the Living Bomb timer and `return` before it (keep the timers counting down, or defer them) |
| Inferno: timer | First 18-24 s, repeat 18-24 s from cast (:58,150) | DBM first v11.3-33.4, CD v21-37.2 (Geddon.lua:59,128). BigWigs next = 21 s after cast, "21-29" | MISMATCH (minor, a little frequent) | Slightly more Infernos | :58/:150 -> `urand(21000, 29000)` |
| Ignite Mana | 19659, instant. AoE all enemies within 45 yd (radius idx 11). Burns 400 mana every 3 s for 300 s, 1 damage per mana burned (`SpellAuras.cpp` power-burn handler). Magic, dispellable | Wiki: "Burns 400 mana from nearby enemies every 3 sec. for 5 min"; 2005 guide: "400 mana into 400 damage" | MATCH (spell) | n/a | none |
| Ignite Mana: timer | First 10-15 s, repeat 20-30 s (:56,141) | BigWigs first 6 s, CD 27 s; DBM first v6.3-27.5, CD v25.9-44 | MISMATCH (minor) | More frequent mana burn | :141 -> `urand(26000, 44000)`; :56 -> `urand(6000, 12000)` |
| Living Bomb: target | Random player on the threat list, tank included (`SELECT_FLAG_PLAYER`, :108). No filter against re-bombing (repeat is longer than the 8 s fuse, so it never overlaps) | "Pets can no longer be made the bomb" (wiki). 2005: "chosen at random" | MATCH | n/a | optional: pass `SPELL_LIVINGBOMB` as the spell filter, as cmangos does |
| Living Bomb: spell | 20475, instant. Aura 8 s (dur 31), periodic 8000 ms triggers 20476 Explosion: 3200 Fire + knockback, radius 18 yd, hits the carrier's allies | Wiki: "After 8 sec ... 3200 Fire damage to the target and its nearby allies". BigWigs/DBM 8 s bar | MATCH | n/a | none |
| Living Bomb: timer | First 15-20 s, repeat 12-15 s (:57,114) | DBM first v11.3-30.7, CD v11.3-30.1 (Geddon.lua:61,129) | MISMATCH (partial: inside the observed range but pinned to its low end) | About 1.5x as many bombs as a Classic average | :114 -> `urand(12000, 30000)` |
| Armageddon: threshold | HP < 5% (:94) | 2%: cmangos `<= 2.0f`; Wowhead TBC NPC page (search snippet); classicdb issue #253 citing wowwiki ("at 2% ... explodes") | **MISMATCH** | Explosion starts 3% earlier; melee lose DPS time | `boss_baron_geddon.cpp:94` `< 5.0f` -> `<= 2.0f` |
| Armageddon: mechanics | 20478 cast triggered (instant per DBC anyway, ct 1). Aura 8 s with root and pacify. A periodic tick at 8000 ms triggers 20479: kills Geddon and deals 7600-8400 Fire within 20 yd. Emote 8253 "%s performs one last service for Ragnaros..." in the same tick (:99-100) | BigWigs/DBM 8 s cast bar on SPELL_CAST_SUCCESS; wiki "8000 Fire damage" | MATCH (the emote coincides with the start of an 8 s countdown, so warning time is intact) | n/a | none |
| Melee while bomb-targeting | `SetTargetGuid` on the bomb target for 800 ms (:112-136) | cosmetic | MATCH/cosmetic | none | none |

## Shazzrah (12264)

From `creature_template`:
- Rank 3, health_multiplier 132, damage_multiplier 16.
- `school_immune_mask` 0; fire_res 93, arcane_res 186.
- `script_name` boss_shazzrah. Spawn guid 56608.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Arcane Explosion: spell | 19712, **500 ms cast** (ct idx 3), cast non-triggered, so the cast bar plays. 925-1075 Arcane, all enemies within 30 yd (radius idx 10), interruptible flags 15 | Wiki: 925-1075, "20 yards". 2005 guide: "Large radius Instant ... extended range of 20 yards" | MATCH to 1.12 DBC (the guide's 20 yd and "instant" are player estimates; DBC radius idx 10 is 30 yd) | n/a | none |
| Arcane Explosion: cadence | First 2 s, repeat 3-5 s (:54,85) | cmangos 6 s / 5-9 s; BigWigs/DBM have no timer | UNVERIFIED | Ranged positioning | none until logs |
| Arcane Explosion after Gate | Not cast on teleport; AE stays on its independent 3-5 s timer | cmangos casts AE immediately on a successful teleport (AI_EVENT_CUSTOM_A). 2005 guide describes a "blink/arcane explosion combo" | MISMATCH (minor) | Players he lands on get up to ~5 s of grace | After Gate (:123) add `DoCastSpellIfCan(m_creature, SPELL_ARCANEEXPLOSION, CF_INTERRUPT_PREVIOUS)` and reset `ArcaneExplosion_Timer` |
| Shazzrah's Curse | 19713, instant, AoE 45 yd. +100% magic damage taken for 300 s. Curse, so decursable. Timer 10 s then 20 s, but only cast if the **victim** lacks the aura (`CF_AURA_NOT_PRESENT`, :92) | Wiki: 100% for 5 min. DBM first v6.1-13, CD v21-26.4; BigWigs first 6.4, CD 22.6-25 | MISMATCH (minor) | If the tank is not decursed, the curse is never recast | :92 drop `CF_AURA_NOT_PRESENT`; :55 -> 6000-13000; :93 -> `urand(21000, 26000)` |
| Deaden Magic / Magic Grounding | 19714 on self, instant. -50% magic damage taken for 30 s (dur 9), magic, purgeable. First 5 s, repeat 7-14 s (:56,101) | Wiki: "Magic Grounding ... 50% for 30 sec"; DBM 30 s buff bar; cmangos first 24 s, repeat 35 s | UNVERIFIED (suspect MISMATCH) | Buff effectively permanent; halves caster DPS | :56 -> 24000; :101 -> 35000 (cmangos) pending a Classic log |
| Counterspell | 19715, instant. All enemies within 45 yd (DBC targets 22/15). Custom flag 0x80 FACE_TARGET. 10 s lockout | Wiki: 10 s lockout, "AoE of about 35 yards". BigWigs labels it "Frontal Cone" | MATCH to DBC; cone UNVERIFIED (no cone in DBC or `spell_cone`) | n/a | none |
| Counterspell: timer | First 15 s, repeat 16-18 s (:57,109) | DBM first v8.1-14.5, CD v15.7-21.1; BigWigs first 9.7, CD 15-19 | MISMATCH (minor: first too late) | First lockout about 5 s later than vanilla | :57 -> `urand(8000, 14500)`; :109 -> `urand(15700, 21100)` |
| Gate of Shazzrah: cadence | First 25-30 s, repeat 25-35 s (:58,127) | DBM first v30.3-34.1, CD v42.1-48.6; BigWigs 30 / 41-50; wiki "about every 45 seconds"; 2005 "roughly 45 second intervals" | **MISMATCH** | About 1.5x as many threat wipes | :58 -> `urand(30000, 34000)`; :127 -> `urand(41000, 49000)` |
| Gate of Shazzrah: effect | 23138 cast triggered (instant anyway). The spell script limits it to 1 target among enemies within 100 yd, pets included. The dummy (SpellEffects.cpp:1060-1070) casts 23139, which teleports Shazzrah to that target (`EffectTeleportUnits` CASTER_DEST). Then the script picks a **second** random player and `NearTeleportTo`s there (:120-124): a double teleport. Then `DoResetThreat()` | Wiki: blinks to a random target, "causing a wipe of the threat list"; DBM "aggro wipe, needs fresh taunt"; cmangos: one teleport, then threat reset, then AE | MATCH on threat wipe; double teleport is cosmetic | Possible visual double-hop | Remove the manual `NearTeleportTo` (:120-125) and do `DoResetThreat()` + AE after the spell |

## Sulfuron Harbinger (12098)

From `creature_template`:
- Rank 3, health_multiplier 132, damage_multiplier 16.
- `script_name` boss_sulfuron; no spell list.
- `creature_groups` leader 56677 with the four priests (56678/79/81/82), flags 22: aggro together, evade together, respawn all on master evade.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Pull and adds | Four Flamewaker Priests grouped, aggro and evade together; `SetInCombatWithZone` | Wiki: "flanked by four" priests; DBM `guardsRemaining = 4` | MATCH | n/a | none |
| Demoralizing Shout | 19778, instant. -300 AP / RAP within 45 yd for 30 s. 15 s, then 15-20 s (:55,86) | Wiki: 300 AP for 30 s; cmangos same timers; no Classic timer | MATCH (spell); timer UNVERIFIED | n/a | none |
| Inspire | 19779, instant, ally within 45 yd. +100% melee haste, +25% damage for 10 s. **Cast on a random priest missing it, then also on Sulfuron in the same tick** (:102-109). If the priest cast fails, `return`s and stalls the rest of `UpdateAI`. First 13 s, repeat 20-26 s | Wiki: "an ally ... 10 sec"; BigWigs/DBM track it per target, 10 s; cmangos casts one target (priest, else self), first 3 s, repeat 10 s | **MISMATCH** (double cast). Timer UNVERIFIED | Two Inspired hitters at once | Replace :102-109 with: `Unit* t = target ? target : m_creature; if (DoCastSpellIfCan(t, SPELL_INSPIRE) == CAST_OK) Inspire_Timer = urand(...)` |
| Hand of Ragnaros ("Knockdown") | 19780, instant. 300-400 Fire + knockback + 2 s stun, radius 10 yd around the caster. 6 s, then 12-15 s (:57,117) | Wiki: "300 to 400 Fire ... knocking back and stunning 2 sec"; cmangos same timers | MATCH (spell); timer UNVERIFIED | n/a | none |
| Flame Spear | 19781, instant, range 45 yd. 850-1150 Fire, 10 yd splash at the target. Any random threat-list target, pets included. 2 s, then 12-16 s (:58,127) | Wiki: 850-1150 + scorches nearby; cmangos same timers, players only | MATCH (target set differs slightly) | n/a | optional: add `SELECT_FLAG_PLAYER` |
| Dark Strike | 19777 on the victim. First 10 s, repeat 15-18 s (:54,135) | Not a Sulfuron ability: cmangos gives it only to the priests; https://warcraft.wiki.gg/wiki/Sulfuron_Harbinger does not list it; https://warcraft.wiki.gg/wiki/Flamewaker_Priest does | **MISMATCH** | Extra ~570-630 Shadow damage on the tank every ~16 s | Delete the Dark Strike block (:132-138) and its timer |

### Flamewaker Priest (11662)

From `creature_template`:
- `ai_name` empty, `script_name` empty.
- `spell_list_id` 116620; no `creature_ai_events`.
- Health_multiplier 30. Respawn 7200 s.

| Mechanic | Server behaviour (`creature_spells` 116620) | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Dark Mending | Slot 1: 19775, **2.0 s cast**, castFlags 0 (not triggered), interruptible. Heals 27750-32250. Target type 17 FRIENDLY_INJURED: lowest-HP ally within 60 yd (range idx 14) missing at least 1%. First 10-15 s, repeat 5-10 s | Wiki: heal 27750-32250; DBM 2 s cast bar + interrupt warning; BigWigs per-priest nameplate CD 6.5 s; cmangos 15-30 s / 15-20 s | MATCH (cast and repeat match Classic's 6.5 s CD) | Must be kicked | none |
| Shadow Word: Pain | Slot 2: 19776 on the **current victim** (castTarget 1). 120 per 3 s for 18 s. 2 s, then 18-26 s | Wiki 18 s; DBM announces targets; cmangos casts it on a random player | UNVERIFIED (target rule) | DoT on the priest's tank only rather than spread out | if logs confirm: `castTarget_2` 1 -> 4 (random), `targetParam1_2` = 1 (players) |
| Immolate | Slot 3: 20294 on the victim. Instant here (ct 1). 760-840 + 380-420 per 3 s for 21 s. 2-12 s, then 15-25 s | Wiki: 760-840 + 380-420 / 3 s / 21 s; cmangos random player | UNVERIFIED (target rule) | as above | as above, slot 3 |
| Dark Strike | Slot 4: 19777 on the victim. 6-8 s, then 4-6 s | Flamewaker Priest wiki lists it; cmangos 10 s, then 15-18 s | MATCH (ability); timer UNVERIFIED | n/a | none |

## Golemagg the Incinerator (11988)

From `creature_template`:
- Rank 3, health_multiplier 248, damage_multiplier 20.05.
- `auras` "13879 20556 18943" (Magma Splash, Golemagg's Trust, Double Attack). `creature_addon` has no override.
- `script_name` boss_golemagg.
- Group leader 56684 with Core Ragers 56685/56699, flags 22.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Magma Splash | Template aura 13879 procs 13880 (stacking armour reduction + Fire DoT) | Wiki; BigWigs stack warnings on 13880; 2005: "50 dmg/3 s, 250 armor ... stacks" | MATCH | n/a | none |
| Double Attack | Template aura 18943 | cmangos applies the same aura | MATCH | n/a | none |
| Pyroblast | 20228, instant, range 40 yd. 1388-1612 Fire + 200 per 3 s for 12 s. Random threat-list target, pets included. First 7 s, repeat 7 s (:166,184) | Wiki: DoT every 3 s for 12 s; cmangos same 7 s (players only); BigWigs/DBM no timer | MATCH (timer UNVERIFIED) | n/a | optional `SELECT_FLAG_PLAYER` |
| Golemagg's Trust | Template aura 20556 (spell script): every 1 s casts 20553 on each Core Rager within 30 yd. **Also** an EventMap cast of 20553 every 2 s (:167,207). 20553: +500 physical damage, +50% haste, +20% scale for 2 s, radius 30 yd, script target 11672 | Wiki and 2005 guide: "physical damage +500, attack speed +50%". Range not given by any source | MATCH (the duplicate cast is redundant but harmless) | Keep Ragers more than 30 yd from the boss | optional: delete EVENT_GOLEMAGG_TRUST (:167,:205-215) |
| 10% transition: Attract Rager | At HP < 10% (checked in `DamageTaken`), casts **20544 Attract Rager**, and only on CAST_OK schedules Earthquake (:140-146). 20544: radius 100 yd, targets of type 7 with **no** `spell_script_target`, so `SPELL_TARGETS_ALL` (Spell.cpp:2318-2325) hits players too. Effects: threat 4000; taunt immunity; school immunity 127 for 2 s; attrEx 0x8000 purges negative auras (SpellAuras.cpp:4078) | No vanilla source mentions Attract Rager; cmangos does not cast it | **MISMATCH** (inferred from code + DB; confirm in game) | Raid gets 2 s total immunity and is cleansed of Magma Splash/Pyroblast/Mangle at 10%; Earthquake depends on this cast succeeding | Remove :142-147's dependency: `m_bEnraged = true; m_CombatEvents.ScheduleEvent(EVENT_EARTHQUAKE, Seconds(0));` and drop the 20544 cast (or add `spell_script_target` 20544 -> 11672) |
| Earthquake | 19798, instant. 1388-1612 physical to all enemies within 18 yd (radius idx 19). First 5 s after 10%, repeat 5 s (:145,197) | Wiki: "only when below 10% health", 1388-1612; 2005 guide: at 10% "AoE Earthquake"; cmangos immediately, then every 3 s; DBM announce only | MATCH (trigger); interval UNVERIFIED | Melee leave at 10% | optional: first at 0 s (cmangos) |
| 10% attack speed | None | 2005 guide: at 10% "he will begin attacking much faster"; cmangos has a commented-out "SPELL_ENRAGE 19953 // unconfirmed" | UNVERIFIED | Possible missing tank-damage spike | none without a better source |
| Death | `KillAdds(false)`: Ragers `DisappearAndDie()` (:113-131) | 2005: "Once Golemagg is downed, the Ragers immediately die"; cmangos casts Quiet Suicide 3617 | MATCH (despawn instead of a corpse is cosmetic) | n/a | optional |
| Evade / reset | Evade kills and respawns the Ragers; Reset respawns any Rager within 250 yd | not documented | UNVERIFIED | n/a | none |

### Core Rager (11672)

From `creature_template`:
- Health_multiplier 25, damage_multiplier 14.
- `auras` 20553: Golemagg's Trust, only 2 s, so it is a spawn flash.
- `script_name` mob_core_rager.

| Mechanic | Server behaviour | Vanilla reference | Verdict | Gameplay impact | Proposed fix |
|---|---|---|---|---|---|
| Refuses to die | While Golemagg is not DONE, any hit that takes it below 50% is zeroed. It emotes 7865 "%s refuses to die while its master is endangered!" and casts Full Heal 17683 (fallback `SetHealth(max)`) (:263-285) | 2005: "below 50% ... emote ... regenerate to full health", "refuses to die while its master is in trouble"; wiki "dogs can't die" | MATCH | Do not DPS the Ragers | none |
| Mangle | 19820 on the victim. -50% speed and 300 per 2 s for 18 s. First 7 s, repeat 10 s | Wiki: 300 per 2 s, slow 50%; cmangos 7 s / 10 s ("probably wrong") | MATCH (spell); timer UNVERIFIED | n/a | none |
| Thrash | Commented out (:229,302,313-324) | cmangos applies Thrash 12787 on reset; no other source | UNVERIFIED | Possibly lower Rager melee | none without a source |
| Leash | Every 3 s: if a Rager is more than 100 yd (2D) from Golemagg, Golemagg evades (:337-350) | Not in cmangos or any source | UNVERIFIED (custom) | Kiting Ragers far away resets the boss | none |

## Items checked and found consistent (no action)

- No spell in scope is cast triggered in a way that suppresses a DBC cast time. The only non-instant spells are Arcane Explosion (500 ms) and Dark Mending (2 s), and both are cast non-triggered.
- Emotes: Geddon 8253 and the Core Rager emote 7865 fire at the right moment relative to their effects.
- No `spell_disabled`, `spell_threat` or `spell_cone` overrides affect these spells.
- `creature_ai_events` is empty for all six entries, so there are no hidden EventAI casts.
