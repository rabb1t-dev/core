# Molten Core server-side audit (December 2026)

Goal: make every Molten Core boss and trash mob behave as it did on 1.12 servers, before any bot
tactics are written against it. This was prompted by Onyxia's Deep Breath, which the script cast
*triggered*: it went off at the same moment as its emote, with none of the five-second inhale
vanilla had, so it could not be avoided.

The detailed per-creature tables are in [mc-audit/](mc-audit/). Each one gives the server value
(file:line or database row), the reference value and its source URL, a verdict, and an exact fix.
- A: Lucifron, Magmadar, Gehennas, Garr
- B: Geddon, Shazzrah, Sulfuron, Golemagg
- C: Majordomo, Ragnaros, instance state
- D: Giants, Destroyers, Annihilators, Firelords and Lava Spawn, Imps, Lava Elementals, Reavers, Surgers
- E: Core Hounds, Ancient Core Hounds, Firewalkers, Flameguards

## Sources and how far to trust them

| Source | What it settles | Caveat |
|---|---|---|
| 1.12.1 client spell data (`spell_template` build 5302, plus DBC lookups on the Pi) | cast times, radii, durations, damage | Authoritative for spell values. Says nothing about timers or targeting. |
| DBM-Vanilla `DBM-Raids-Vanilla/MC/*.lua`, BigWigs_Classic `MoltenCore/*.lua` | ability intervals measured from real WoW Classic logs | Classic 2019 ran 1.12 server logic. Season of Discovery values are tagged separately in the files and were ignored. |
| cmangos `mangos-classic` ScriptDevAI and `classic-db` | targeting and sniff-derived EventAI | Another emulator: evidence, not ground truth. |
| warcraft.wiki.gg and archived 2005-2007 WoWWiki pages | era descriptions, patch history | Prose only, often vague on numbers. |

Wowhead, icy-veins and pretbc refuse automated fetches. Two DBM citations were re-checked against
the raw files and matched line for line (Massive Tremor 13.3-17.0 s, Shazzrah's Gate 41-50 s).

**No Onyxia-class bug was found.** Every Molten Core spell with a cast time is cast with its cast
bar intact: Dominate Mind, Shadow Bolt, Dark Mending, Arcane Explosion, Summon Ragnaros, Elemental
Fire, Magma Blast, Might of Ragnaros, Emerge, the Elite's Fireball. Everything else is instant in
the 1.12 data, and the addons time it on cast success, which confirms vanilla had no pre-warning
for it either.

## Tier 1: defects (confirmed in code or data)

**Status:** tiers 1 and 2 applied on 2026-12-17: the Molten Core scripts plus migration `20261217200000_world.sql`. Two exceptions: Majordomo's random-player teleport stays on a 40-60 s timer of its own (its rate under the old coin flip) until a log settles whether it existed; and Lucifron's Impending Doom and Garr's openers were left as they were (drift of a few seconds). Tier 3 is waiting on WarcraftLogs data.

| # | Creature | Defect | Fix |
|---|---|---|---|
| 1 | Golemagg | At 10% he casts Attract Rager (20544). It has no `spell_script_target` row, so it hits every unit within 100 yd, players included: 2 s damage immunity plus a debuff purge for the raid. Earthquake only starts if that cast succeeds. Verified in Spell.cpp: no script target means all area targets. | Add `spell_script_target` 20544 -> Core Rager 11672, and schedule Earthquake regardless of the cast result. |
| 2 | Lucifron | Shadow Shock is rescheduled only when the cast succeeds. Its random target comes from the whole zone, but its range is 20 yd, so it stops for good after the first failure. Verified at boss_lucifron.cpp:89-95. | Use an in-range target and retry in 1 s on failure. |
| 3 | Majordomo | Encouragement is cast once per *living add* on each add death, but it is already an area spell that reaches every add (target 7, radius 100). Each death therefore stacks it N times (+56% after the first death, capped at +80% after the second). Verified at boss_majordomo_executus.cpp:155-167. | Cast once per death. |
| 4 | Magmadar | Magma Spit (19449) is missing. It is a passive proc in 1.12 data (aura 42, 20% chance, triggers 19450: a stacking fire DoT on melee). `creature_template.auras` is NULL. | `auras='19449'` on both patch rows. |
| 5 | Baron Geddon | Armageddon at 5% (vanilla 2%). Living Bomb and Ignite Mana can still fire during Inferno. Inferno's first pulse lands on the cast itself. | 2%; gate the other abilities during Inferno; first tick after 1 s. |
| 6 | Sulfuron | Casts Dark Strike himself (it is the priests' spell). Inspire can be cast twice in one tick, and when the priest cast fails the AI stalls, melee included. | Remove Dark Strike from Sulfuron; one Inspire per tick, no early return. |
| 7 | Garr | Massive Eruption never picks a banished Firesworn, but in 1.12 the trigger spell removes Banish and grants immunity to it. A banish raid never meets the soft enrage. | Drop the stun/banish filter. |
| 8 | Ancient Core Hound | Breathes Cone of Fire 19630 (the Flameguard's spell) every 6-8 s. Classic logs and cmangos show Lava Breath 19272 every 10.9-19.4 s. Also applies the Core Hound bleed, which no source gives it. | Spell 19272, 8-12 s first, 11-19 s repeat; remove the bleed. |
| 9 | Firelord | Summons Lava Spawn with 19569 (Lava Spawn's own Split) instead of 19392. | 19392; first summon 10-14 s. |
| 10 | Molten Destroyer | An EventAI script wipes 30% of the current victim's threat every 7-10 s, whether or not Knockdown hit that victim. No source has this, and it bounces aggro onto DPS. | Delete that `creature_ai_scripts` row. |
| 11 | Ragnaros | Knockback and Might timers do not reset on emerge, so a knockback can land as he surfaces (Classic: 26-27 s after emerge). The Magma Blast grace timer accumulates, so a near-instant 6000-damage blast can follow a knockback. | Reset both timers on emerge; re-arm the grace timer whenever melee is in range. |
| 12 | Firewalker, Core Hound | A failed Fire Blossom cast keeps resetting its 6-hit counter. A Core Hound that takes a killing blow while it has no victim stays at 1 HP without playing dead. | Script fixes (report E). |

## Tier 2: timers wrong against Classic logs (DBM/BigWigs measured intervals)

| Creature | Ability | Server | Classic | Effect of the error |
|---|---|---|---|---|
| Shazzrah | Gate (blink + threat wipe) | first 25-30, then 25-35 s | first 30, then 41-50 s | 1.5x more threat wipes |
| Shazzrah | Counterspell first cast | 15 s | 9.7 s | late |
| Baron Geddon | Living Bomb / Ignite Mana / Inferno | 12-15 / 20-30 / 18-24 s | 11-30 / 26-44 / 21-37 s | everything runs fast |
| Magmadar | Panic first / repeat | 10 / 30-35 s | ~9 / 31-50 s | fears too often |
| Magmadar | Frenzy first | 15 s | 6-11 s | late |
| Lucifron | Curse first / repeat | 20 / 15 s | 11-16 / 20-26 s | 33% more decursing |
| Majordomo | Tank teleport + threat reset | shared coin flip, 20-30 s | its own timer, 16-21 then 26-31 s | tank teleport too rare |
| Ragnaros | Might of Ragnaros | 9-14 s | 20-30 s (wiki), 11-30 s (cmangos) | twice as many mana-user knockbacks |
| Molten Destroyer | Massive Tremor | 9-12 first, 8-11 repeat | 6.9 first, 13.3-17.0 repeat | 1.5x the AoE and interrupts |
| Molten Giant | Knock Away / Smash | 15 fixed / 7 fixed first | 5-10.5 then 10.7-14.8 / 3.3 then 7.2-9.9 | wrong rhythm |
| Lava Surger | Surge | 5-6 s | 7.1-14.5 s | 1.6x the charges |
| Flameguard | Cone of Fire | 10 s fixed | 13.5-15.9 s | 45% more cones on melee |
| Firewalker | Fire Blossom / Incite Flames | 12 / 20 s fixed | 11.1-19.6 / 17-18 s | 30% more blossoms |

## Tier 3: unsettled (no source pins the value, or the sources conflict)

| Creature | Question | Server now | Best evidence |
|---|---|---|---|
| Lava Spawn | Split timer | every 10 s, so they double every 10 s | cmangos: once, at 30 s. Vanilla prose says only "if not killed quickly". Highest impact of this tier. |
| Firelord | Soul Burn (16 s silence) | 3-4 s | cmangos 2-4 s; the server's own unused EventAI row says 15-22 s |
| Firesworn | Eruption / Massive Eruption damage | a `spell_effect_mod` override raises them to 3501-4300 / ~4100-4250 | 1.12 data and 2006 WoWWiki: 1850-2150 / 3325-3675. The override's origin is unknown. |
| Flame Imp | Fire Nova spell | 20602 (148-170 in 10 yd) | WoWWiki 600-700 damage fits 20203; cmangos ACID also uses 20602 |
| Giant, Destroyer, Lava Reaver | Double Attack / Thrash passives | absent | cmangos only |
| Flamewaker Elite | Fireball | every 4-5 s on a random player | cmangos 12-23 s on its target; the wiki doesn't list it |
| Shazzrah | Deaden Magic recast | 7-14 s (always up) | cmangos 35 s |
| Ragnaros | Targetable while submerged | yes (immune only) | cmangos adds stealth and makes him unselectable |
| Ragnaros | Lava Burst cadence | waves of 3 every 15-20 s, also while submerged | cmangos one per 5-25 s, stops while submerged |
| Flameguard | Fire patch on death (Summon Flames 19629) | absent | cmangos only |
| Lucifron | 39-point patrol through a Core Hound pack | yes | cmangos has him stationary |
| Majordomo | Random-player teleport alongside the tank one | yes | unsettled |

### Tier 3 against WarcraftLogs (Classic Era, 40-man)

Source: two Classic Era reports on vanilla.warcraftlogs.com, both 40 players and both full-clear kills:
- `3pLdJ6XKhnYT18aD` (2026-08-19): every boss and about 70 trash pulls.
- `P6RDVJ7nd4xTHNjf` (2026-03-18): every boss.

Neither report is Season of Discovery or any other seasonal mode:
- Their zones are 2000/2002. SoD MC is zone 2012.
- No enemy spell id is above 30000.
- The highest player spell id is 363880, a single cast. SoD rune spells are all above 400000.
- SoD's added MC bosses don't appear.

The 2019 Classic reports (zone 1000) are archived and their events can't be fetched.

| Item | What the logs show | Verdict |
|---|---|---|
| Lava Spawn split | 10 summons and 0 Split (19569) casts. Each spawn died 5-19 s after its summon, two of them after more than 10 s. | Server's 10 s split is wrong. Adopt cmangos: split once, at 30 s. |
| Firelord Soul Burn | 46 applications from three Firelords, recast every 3.2 s (gaps of 6.5 s are skipped casts). | Server's 3-4 s is correct. |
| Firesworn Eruption | 28 hits, mostly 1691-2152, peaking at 2364. | Matches DBC 1850-2150. Revert the `spell_effect_mod` override on 19497/20483. |
| Flame Imp Fire Nova | 20602, 130 hits up to 723 | Server's 20602 is correct. |
| Flamewaker Elite | Casts Fire Blast every 10-13 s (server: 9-12 s), and Blast Wave 20229 first at 11-21 s, then about 28 s later. Fireball (20420) hit only 7 times: one Elite that lived 76 s landed 2, 44 s apart. | Add Blast Wave. Fireball at 4-5 s is far too often; move it to about 20-45 s. |
| Flamewaker Healer | Shadow Shock 20603 and Shadow Bolt 21077 | Matches the server spell list. |
| Flameguard death fire | "Flames" 19628 hits players for 1-14.5 s after each of 9 Flameguard deaths, and never before one. | Real. Add Summon Flames 19629 on death. |
| Majordomo random teleport 20618 | Never logged as a cast. Round 3 showed that Era omits some spells from the cast log, and this one leaves no debuff or damage behind. | Unsettled; kept. |
| Ragnaros Might | Superseded by round 3: measured by Intense Heat damage, it goes off every 9.7-12.9 s. | Reverted to that. |
| Ragnaros Wrath | First at 27.5 s in both kills, then every 28-34 s | Server's 25-30 s is close enough. |
| Ragnaros Lava Burst | Waves of 3, 3.2 s apart, a wave every 19-23 s | Server's 15-20 s is slightly too frequent. |
| Ragnaros while submerged | Not in these logs, because Era kills end before the 180 s submerge. It is well documented that he can't be targeted while submerged. | Settled: make him unselectable while submerged, as cmangos does. |
| Lucifron patrol, Double Attack/Thrash, Deaden Magic | The v1 logs give no positions or passive procs, and Shazzrah's 26 s kill shows a single Deaden Magic. | Still unsettled. |

## Round 3: every boss against non-ranked Classic Era raids (applied 2026-12-17)

### Method

- **Sources.** Ranked kills are speed kills, so I didn't use them. I took raid names from the
  bottom page of the Ragnaros rankings and pulled their report histories through the guild
  reports endpoint. That gave 727 MC reports since 2025-09 from five pug and casual raid groups.
- **Sample.** For each boss I took the 8 longest fights from the 12 newest reports of each group,
  wipes included, plus the two full clears used above: about 9 fights and 400-1600 s of combat per
  boss.
- **Not SoD.** Every report is 40 players, zone 2000/2002, with no SoD spell ids.
- **Ranges.** Each range below is the 10th-90th percentile of the logged first-cast time or repeat
  interval, per caster.

### Era doesn't log every spell as a cast

Some spells never appear as cast events, yet their debuffs and damage show they happen:
- Dominate Mind
- Flame Spear
- Gehennas's victim Shadow Bolt (19729)
- Might of Ragnaros (its Intense Heat)
- Fireball

Those were timed from their debuff applications or damage hits instead.

This also overturns two earlier findings:
- Might of Ragnaros goes off every 9.7-12.9 s. The server's original 9-14 s was right, and the
  tier 2 change to 20-30 s was wrong. It has been reverted.
- Majordomo's random teleport (20618) leaves no debuff or damage behind. "Never cast" was an
  artifact of the cast log, so it stays unsettled and the server keeps it.

### Boss timers

First cast and repeat, in seconds.

| Boss | Ability | Era first | Era repeat | Server before | Applied |
|---|---|---|---|---|---|
| Lucifron | Shadow Shock | 3.2-6.5 | 4.3-6.5 | 6 / 6 | 3-6.5 / 4.3-6.5 |
| Lucifron | Impending Doom | 8.1-11.3 | 22.6-26 | 10 / 20 | 8-11.5 / 22.5-26 |
| Lucifron | Curse | 11.3-14.5 | 22.7-25.9 | 11-16 / 20-25 | 11-14.5 / 22.5-26 |
| Protector | Dominate Mind (debuff) | about 5 | 5-8 | 8-10 / 8-10 | 4-6 / 5-8 |
| Protector | Cleave | 3.6-6.8 | 6.8-11.7 | 6 / 6 | 4-7 / 7-12 |
| Magmadar | Frenzy | 6.5-9.8 | 16.2-21 | 6-11 / 16-21 | unchanged |
| Magmadar | Panic (casts and debuffs) | 6.5-9.8 | never a second in 9 kills up to 88 s | 6-11 / 31-50 | 6-11 / 80-90 (lower bound only) |
| Gehennas | Shadow Bolt 19728 (random) | 3.3-8.6 | 4.8-8.1 | 3-6 / 3-6 | 3.3-5.5 / 4.8-8.1 |
| Gehennas | Shadow Bolt 19729 (victim, damage) | 6.6-13.6 | 4.9-14.4 | 3-6 / 3-6 | 6.5-13.5 / 5-14.5 |
| Gehennas | Curse | 6.5-11.3 | 27.5-32.3 | 5-10 / 25-30 | 6.5-11.5 / 27.5-32.5 |
| Gehennas | Rain of Fire (damage clusters) | 8.5-13.3 | 6.5-11.3 | 6-12 / 6-12 | 8.5-13.5 / 6.5-11.5 |
| Flamewaker | Fist / Sunder | - | 9.4-11.3 / 4.8-8.4 | 9-10 / 4-5 | 9-11 / 5-8 |
| Garr | Magma Shackles | 6-9.7 | 11.3-15 | 10 / 10-15 | 6-9.7 / 11.3-15 |
| Garr | Antimagic Pulse | 14.5-16.2 | 16.2-21 | 15 / 15-20 | 14.5-16.2 / 16.2-21 |
| Geddon | Living Bomb | 11.3-20.9 | 12.9-22.8 | 15-20 / 12-30 | 11-21 / 13-23 |
| Geddon | Inferno | 11.3-18.2 | 22.8-32.5 | 21-29 / 21-29 | 11-18 / 23-32.5 |
| Geddon | Ignite Mana | 6.5-19.9 | 27.7-42.3 | 6-12 / 26-44 | 6.5-20 / 27.5-42.5 |
| Shazzrah | Arcane Explosion | 3.7-4.8 | 3.2-5.4 | 2 / 3-5 | 3.7-5 / 3.2-5.4 |
| Shazzrah | Deaden Magic | 8.1-13 | 6.5-8.1 | 5 / 7-14 | 8-13 / 6.5-8.5 |
| Shazzrah | Curse / Counterspell | 8.1-9.9 / 9.7-11.5 | 24.2 / 16.2-16.8 | 6-13 / 8-14.5 first | first 8-10 / 9.5-11.5 |
| Sulfuron | Inspire | 9.7-17.8 | 14.6-24.3 | 13 / 20-26 | 9.5-18 / 14.5-24.5 |
| Sulfuron | Hand of Ragnaros | 6.4-21.1 | 11.3-30.8 | 6 / 12-15 | 6.5-21 / 11.3-30.8 |
| Sulfuron | Demoralizing Shout | 5-17.8 | 19.4-40.4 | 15 / 15-20 | 5-18 / 19.5-40.5 |
| Sulfuron | Flame Spear (damage) | 16.9-31.6 | 9.2-36.8, median 14.7 | 2 / 12-16 | 17-31.5 / 12-16 |
| Priest | Shadow Word: Pain / Immolate | 3-6.5 / 3.2-9.7 | 3.2-11.2 / 4.8-9.7 | 2 / 18-26, 2-12 / 15-25 | 3-7 / 3-11, 3-10 / 5-10 |
| Priest | Dark Strike / Dark Mending | 5-14 / 8.5-20 | 4.5-10.4 / 6.5-12.9 | 4-6 / 5-10 | 5-14 / 5-10, 8-20 / 6-13 |
| Core Rager | Mangle | 6.5-9.7 | 6.5-11.3 | 7 / 10 | 6.5-9.7 / 6.5-11.3 |
| Majordomo | Teleport (tank) | 16.2-19.4 | 27.5-30.8 | 16-21 / 26-31 | unchanged |
| Majordomo | Shield, random Reflection or Damage Shield | 26-31 | 30.8 | 25-30 / 30 | unchanged |
| Elite | Fire Blast | 9.7-21 | 8-21 | 9-11 / 9-12 | 10-21 / 8-21 |
| Elite | Fireball (damage) | 14.7-40.7 | 13.3-44.7 | 0-5 / 4-5 at 60% | 15-40 / 13-45 |
| Elite | Blast Wave | 12.9-24.3 | 24.3-48.3 | missing | added, 13-24 / 24-48 |
| Healer | Shadow Shock | - | 12.9-29.1 | 8-12 | 13-29 |
| Ragnaros | Wrath | 27.5-35.6 | 26.9-33.6 | 25-30 / 25-30 | 27.5-35.5 / 27-33.5 |
| Ragnaros | Might (Intense Heat damage) | 9.9-13.1 | 9.7-12.9 | 10-15 / 20-30 | 10-13 / 9.7-12.9 |
| Ragnaros | Lava Burst waves | 12-17.5 | 17-25, bursts 3.2 s apart | 10-15 / 15-20, 2-4 s apart | 12-17.5 / 17-25, 3.2 s |

### Also applied

- Ragnaros can't be selected while submerged. The flag is cleared on emerge and on evade.
- Lava Spawn splits once, at 30 s.
- Flameguard casts Summon Flames on death.
- The Firesworn Eruption override is removed.

### Still unsettled

- **Golemagg's Pyroblast.** Only 17 direct hits in 610 s, none at all in one 77 s kill, and no cast
  events. The server's 7 s is probably too often, but the trigger isn't clear.
- **Magmadar's Panic.** No upper bound on the repeat yet.
- **Majordomo's random teleport.** See above.
- **Lucifron's patrol, and the Double Attack/Thrash passives.**

## Round 4: positions and procs (applied 2026-12-17)

### How

Era logs carry advanced combat logging on most events: x/y (yards × 100), facing (radians × 100,
with y inverted relative to the facing angle) and health. The fights now live in a local SQLite store,
`contrib/wcl/wcldb.py` (`~/.local/share/wcl/era.sqlite`):
- 43 fights
- about 470,000 events
- Magmadar, Lucifron, Garr, Golemagg, Majordomo, Onyxia and some trash

Each answer below is one query or short script over that store.

### Findings

| Item | Evidence | Applied |
|---|---|---|
| Majordomo random teleport | Never logged as a cast. Players arrive in the pit, apart from the tank teleports, first at 26-30 s and then every 25.5-32 s (29.5, 56.2, 81.8, 109.7 in one raid; 26.2, 52.0, 80.5 in another). That is 8-15 s after each tank Teleport. | First at 26-30 s, then 25.5-32 s (was 40-60 s). |
| Golemagg Pyroblast | 17 casts in 610 s, 0-6 a fight, gaps 3-55 s. Targets were 4-31 yd from him, melee range included, so range isn't a condition. | A roll every 3 s at 8%, not a fixed 7 s. |
| Onyxia Tail Sweep | 14 of 18 sweeps happened with nobody within 20 yd behind her (135° rear arc). Someone was behind only 3-11% of grounded time. | Unconditional timer: first 17-23 s, then 15-21 s; 7-17 s after the phase 3 landing (was 3.5 s). |
| Onyxia phase 3 whelps | New whelps first seen in phase 3: 11 (all in the first 40 s) and 12 (spread over 100 s). | One every 5-15 s from landing (was 1-10 s). |
| Onyxia phase 2 whelps | First-seen times come in waves of about 18-31, 90-110 s apart. | Waves of 18-28 (22 first), 75-90 s between waves, a pair every 1.8 s (was 6-8 every 30 s). |
| Core Rager, Lava Reaver | Thrash (3391) procs: 153 Core Rager procs over 911 base swings; Lava Reaver 5 procs. | Thrash 8876 added. |
| Molten Giant, Molten Destroyer | Same-instant extra swings on 24% and 28% of base swings, with no proc event. That is Golemagg's pattern (27%, with Double Attack). | Double Attack 18943 added. |
| Lucifron patrol | Across 8 raids he is first seen at the pull inside a 13 × 22 yd box. The server's path spans about 120 × 60 yd. | Stationary at his spawn point. |
| Garr Massive Eruption | Server: an add explodes every 20 s after 6 minutes. No Era fight reached 6 minutes, and no Firesworn died in 8 fights. | Unchanged. The 20483 damage override is still unsettled. |
| Magmadar Lava Bomb | Lava Bomb leaves no source in the log; only its fire (Conflagration) does, first at 12.5 s. | Unchanged (server 12 s). |

### Magmadar's Panic: the sources disagree

Era casts Panic exactly once per fight: 8 fights from 7 raids, first at 6-11 s. No second cast comes
in the remaining 52-82 s, and the cast and debuff events agree.

BigWigs ("31-50, sometimes even higher") and DBM (37-66 s) measured on 2019 Classic would put a
second Panic inside most of these fights. The server keeps 80-90 s, the Era behaviour. Settling it
needs a Magmadar fight longer than about 90 s, and Era pugs don't produce one.

**Decision (2026-12-17):** where the Era logs fall short, the 2019 Classic sources are the source of
truth. Panic now repeats every 37-66 s (DBM, the wider of the two trackers), with the first cast
still at 6-11 s. Migration 20261217230000.

## Confirmed correct (not exhaustive)

Core Hound packs (5x5, revive at full in 10 s unless all die, 60 min respawn); Ancient Core Hound
debuffs; Ragnaros submerge (3 min up, 90 s down, 8 Sons, early emerge when they are dead or
banished); Wrath of Ragnaros (25 yd, ~25-30 s); Magma Blast with nobody in melee; Majordomo's spawn
after 7 runes are doused; Separation Anxiety; Core Rager heal at 50% and death with Golemagg;
Golemagg's Trust; Living Bomb; Inferno's damage table; Lava Annihilator random aggro; Garr's
per-add enrage; Lava Bomb and Lava Breath.

## Notes for the bot work that follows

- A "dead" Core Hound is alive at 1 HP (aura 19951) until its pack is cleared, and must be skipped.
- Panic and both curses have a 45 yd radius in the 1.12 data, wider than the wikis' 30-40.
- Ragnaros stays targetable while submerged; bots must switch to the Sons.
- Core Hounds and Firewalkers put the whole zone into combat when they aggro.
