# Onyxia server-side audit against Classic Era logs (December 2026)

Source: two Classic Era kills on vanilla.warcraftlogs.com, both from 2026, that log Onyxia's
own casts and begin-casts:

| Report | Fight | Length |
|---|---|---|
| `X6Nqak3QPKTb8DnA` | 4 | 580 s |
| `X1rfqZ2yRWQC8m6c` | 79 | 373 s |

Neither is Season of Discovery:
- No player spell id is at or above 400000; SoD rune spells all are.
- Every Onyxia spell is the 1.12 id.

The longest ranked kills, which are older, are archived and their events can't be fetched. Raid
size on Era is usually 15-30, but no Onyxia timer depends on raid size.

Script: `src/scripts/kalimdor/dustwallow_marsh/onyxias_lair/boss_onyxia.cpp`.

## Matches

| Mechanic | Era logs | Server |
|---|---|---|
| Deep Breath cast | 5.0 s begincast (18564) with no damage before it; Heated Ground 22191 1.5 s after it ends | 5 s cast, Heated Ground after it (the fix made in November) |
| Fireball | 3.0 s cast, chained back to back | 3 s repeat, 3 s cast |
| Flame Breath | 2.0 s cast | 2 s cast |
| Wing Buffet | 1.0 s cast. First at 15-17 s, then every 19-32 s | 10-20 s, then 15-30 s |
| Knock Away | First at 11-21 s, then every 19-29 s, in phases 1 and 3 | 15-25 s, then 15-30 s |
| Bellowing Roar repeat | Every 16-29 s (one gap of 68 s). Eruption (17731) hits land at the same timestamp as each Roar | 15-30 s |

## Differences

| # | Mechanic | Era logs | Server | Impact |
|---|---|---|---|---|
| 1 | Phase 3 whelps | 11-13 whelps die in phase 3 in each kill. Some of them may be from the last phase 2 wave. | One every 1-10 s: about 25 over a 140 s phase 3 | Corrected: there are whelps in phase 3, but probably about half the server's rate. Still unsettled. |
| 2 | Phase 3 opening Bellowing Roar | Every Roar, the first included, has a 1.5 s begincast | Cast triggered (`CastSpell(..., true)` at the phase 3 landing), so the fear lands with no cast bar | Same class of bug as the Deep Breath one |
| 3 | Tail Sweep | First at 18-23 s, then every 16-21 s. Every cast hit someone in one kill (8 of 8) and 6 of 10 did in the other, so Blizzard may only sweep when someone is behind her. | Every 3.5 s, but the spell only hits players behind her | Only matters while someone is behind her |
| 4 | Cleave | First at 6.0 s in both kills, then every 7-15 s (median about 8 s) | 2-5 s, then 2-5 s | About 2.5x as many cleaves on the tank |
| 5 | Phase 2 whelps | Whelp deaths run at about 28-33 per 100 s, the same as the server. The earlier 'waves every 90 s' reading counted only whelps that dealt damage. | 10-14 every 30 s | Retracted: matches |
| 6 | Deep Breath frequency | 1 breath in about 15 phase 2 repositions across both kills | 30% of repositions | About 4x as many breaths. With 30%, seeing 1 or fewer in 15 has odds of about 3.5%. |
| 7 | Phase 2 reposition interval | Fireball stops (moves) about 23-42 s apart, one of 63 s | 15-25 s | Moves about 1.5x as often |
| 8 | Wing Buffet in phase 3 | Never cast, in about 240 s of phase 3 across both kills (about 10 expected) | Cast in phase 3, because `PhaseThree` runs `PhaseOne` | Extra knockback and threat drop in phase 3 |
| 9 | Flame Breath interval | First at 13-23 s, then every 14.5-23 s (four gaps of 19.3-19.4 s) | 10-20 s | Slightly too often |

## Not settled by these logs

- Phase thresholds of 65% and 40%. The v1 events give no boss health per cast.
- Fireball target choice, and Knock Away's 25% threat cut.
- Summon Player (20311). On Era, Onyxia casts it on her tank several times in phase 1. The server teleports silently, and only once the victim is more than 90 yards away. The trigger condition is unknown.

## Fixes (applied 2026-12-17, except items 1 and 3, which are unsettled)

1. Phase 3 whelps: unsettled. Possibly halve the rate.
2. Phase 3 landing Roar: cast with its 1.5 s cast time, not triggered.
3. Tail Sweep: give it a cooldown of about 15 s.
4. Cleave: first 6 s, repeat 7-12 s.
5. Phase 2 whelps: no change.
6. Deep Breath: about 10% of repositions instead of 30%.
7. Reposition interval: 22-40 s.
8. No Wing Buffet in phase 3.
9. Flame Breath: repeat 14-22 s.

## Why the server differs

The script came from ScriptDev2 (2006-2009). Those authors had no timestamped combat logs, and
their numbers are estimates. The only tuning commit in the history is #610 in 2017. It moved Deep
Breath from 33% to 30% and cites no source.

Classic Era runs Blizzard's own 1.12 encounter data on a modern engine. No published Classic
change touches Onyxia's abilities. On that basis these differences are server errors, not an Era
nerf. That can't be proven from logs alone.

## Round 4 (2026-12-17): settled with positions

- **Tail Sweep is a timer.** 14 of 18 sweeps went off with nobody behind her. Applied: first at
  17-23 s, then 15-21 s, and 7-17 s after the phase 3 landing.
- **Phase 3 whelps.** 11-12 new whelps per phase 3. Applied: one every 5-15 s from landing.
- **Phase 2 whelps come in waves** of about 18-31, 90-110 s apart. Applied: waves of 18-28,
  75-90 s between waves.

Method: `contrib/wcl/wcldb.py` and the MC audit's round 4 section.

## Kill of 2026-12-29 (296 s, 4 deaths) and the wipe before it

Server database, `srv-20261229-249-130`, fights 7 (wipe) and 13 (kill).

| Finding | Evidence | Answer |
|---|---|---|
| Phase 3 damage on her fell from 9,100 a second to 3,100 | She landed in the south and was fought at (-43, -214): 184 casts refused for sight, against none in the three fights where she was at (-9, -213). Era has her at about (9, -203) in both phases | `P3_SPOT`: the main tank walks her north |
| Melee at the caves hit nothing | Four posted there did 16 to 34 a second each on her (190 to 330 in phase 1); the group focus put every whelp peeler back on her each tick | No posts; `KeepsOnyxiaWhelp` |
| Two mages did nothing | They stood by whelps for Arcane Explosion, which is refused near her | `OnyxiaAreaWouldHitHer` is asked first |
| 18 s until the main tank had her | He was 60 yards off when she landed, and damage over time spells outlived the threat wipe. She is immune to taunt (`immunity_flags` 14) | He goes to the landing point below 43%; `OnyxiaDotOutlastsLanding` |
| Wipe: 31% back to 65% | The plan put the main tank at (43, -200), inside the north wall. A creature that cannot reach its target for 3 s regenerates | `OnFloorFrom` |
| 4 melee dead in phase 2, both fights | Engulfing Flames, below | The burning walk apart |

**Era sample for the two items below.** 53 fights from 48 reports: 48 kills of 79 to 664 s, spread over the
whole speed ranking, and 5 wipes. 5,306 s of air phase, median 89 s (ours 62 to 81 s). A move is a gap of more
than 6.5 s between Fireballs. The one known breath was the control for the spell searches.

**Engulfing Flames (corrected 2026-12-29, migration 20261229000000).** `spell_effect_mod` changed Fireball (18392) from about
1,700 to 2,300 damage to 400 to 1,200, and made it trigger 20019: 250 a second for six seconds to the
target and to everybody within five yards. The row's comment dates it to patch 1.2, and the 1.3.0 patch
notes on warcraft.wiki.gg (read as a summary) drop the effect and raise the impact damage. In Era: 2,504
Fireball hits, 5th to 95th percentile 1,696 to 2,328, and no Engulfing Flames.

**Deep Breath.** Era: 1 breath in 100 moves, or one in 88 minutes of air phase. More than 5% of moves
is unlikely (1 or fewer in 100 has odds of 3.7% at 5%, 0.03% at 10%). Here she breathes on 10% of moves (30% until
2026-12-17, item 6 above): none in the 9 moves of the four recorded fights, which has odds of 39%.
