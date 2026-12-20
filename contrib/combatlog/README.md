# Server combat event store

mangosd can write every cast, damage, heal, aura change, death and creature combat edge to a
structured file, and `ingest.py` loads that file into SQLite **in the same schema as the Classic Era
WarcraftLogs store** (`contrib/wcl/wcldb.py`). After a wipe, ask the database, not `Server.log`.

| | Our server | Classic Era (WarcraftLogs) |
|---|---|---|
| Where | the Pi, `~/combatlog/server.sqlite` | the workstation, `~/.local/share/wcl/era.sqlite` |
| Load | `~/cdb ingest` (also run by `sql`/`fights`) | `python3 contrib/wcl/wcldb.py ingest CODE` |
| Query | `ssh ... '~/cdb sql "SELECT ..."'` | `python3 contrib/wcl/wcldb.py sql "SELECT ..."` |
| Fights | `~/cdb fights [CODE]` | `python3 contrib/wcl/wcldb.py fights [CODE]` |

Both print at most `--limit` rows (default 40) and both define `dist(x1, y1, x2, y2)` in yards.

## Turning it on

In `~/server/etc/mangosd.conf` (documented in `src/mangosd/mangosd.conf.dist.in`):

```
CombatEventLog.Enable = 1        # read again on .reload config
CombatEventLog.Path = ""         # default LogsDir/CombatEvents.tsv
CombatEventLog.Maps = ""         # "" dungeons and raids; "all" (the dev server); "409,249"; "-489" excludes
CombatEventLog.MaxSizeMB = 128   # rotate at this size to .1, .2, ...
CombatEventLog.Keep = 4          # rotated files kept; the oldest is deleted
```

The writer lives in `src/game/CombatEventLog.{h,cpp}`. Hooks fill a fixed-size record and queue
it under a mutex; a background thread formats and writes once a second. Disabled, each hook is
one relaxed atomic load.

## Schema (shared with wcldb.py)

```
reports(code, title, zone, start_ms, owner, guild)   code srv-YYYYMMDD-<map>-<instance>; zone = map id
fights(code, fight, name, boss, kill, size, start_ms, end_ms, dur_s, boss_pct, ingested)
actors(code, id, name, kind, npc_id, owner_id)       kind Player/NPC/Boss/Pet/Object; npc_id = creature entry
events(code, fight, t, type, src, src_inst, tgt, tgt_inst, spell, amount, hit, tick, aoe,
       friendly_src, friendly_tgt, pos_of, x, y, facing, hp)
spells(id, name)
ev = events + src_name, src_npc, tgt_name, tgt_npc, spell_name, fight_name, fight_kill
```

- `t` is seconds from the fight's start. `type` uses WarcraftLogs' names: `begincast` (amount = cast
  time ms), `cast`, `damage`, `heal`, `resourcechange`, `applybuff`/`applydebuff`,
  `removebuff`/`removedebuff`, `refreshbuff`/`refreshdebuff`, `applybuffstack`/`applydebuffstack`
  (amount = stacks), `death` (tgt died, src = killer where known), `encounterstart`/`encounterend`.
  The server adds `combatstart`/`combatend` for creatures (src = the creature).
- `hit` is WarcraftLogs' hitType: 0 miss, 1 hit, 2 crit, 3 absorb, 4 block, 5 crit block, 6
  glancing, 7 dodge, 8 parry, 9 deflect, 10 immune, 12 reflect, 13 evade, 14 resist, 15 crushing,
  16 partial resist, 17 crit partial resist. A miss is a `damage` row with amount 0.
- On a `removebuff`/`removedebuff` row from this server, `amount` is the AuraRemoveMode: 0 default
  (removed by code), 1 stack, 2 cancel, 3 dispel, 4 death, 6 shield break, 7 expire, 8 channel,
  9 range, 10 group. WarcraftLogs rows carry 0.
- Melee is spell 1. Heal `amount` is effective healing (no overheal), as in WarcraftLogs.
- `x, y` are WarcraftLogs' frame, `x = -worldY*100`, `y = worldX*100`, `facing = -(o + pi/2)*100`;
  checked against Magmadar's spawn in the Era data. `pos_of` 1 = source, 2 = target; `hp` is that
  actor's health percent. Casts carry the caster's position, everything else the target's.
- NPCs share one actor per creature entry per report, told apart by `src_inst`/`tgt_inst`, as in
  WarcraftLogs. Players and pets are one actor each.

### Differences from the Era store, so a comparison does not trip on them

- `fights.boss` is the boss's **creature entry** here and WarcraftLogs' **encounter id** in Era
  (Lucifron is 12118 here, 50663 there). Compare boss fights by `fights.name` or `actors.npc_id`.
- `reports.zone` is the map id here (409 = Molten Core) and the WCL zone id there (2000).
- Fights are cut on creature combat: a fight opens when a hostile creature enters combat and closes
  when none is left in combat; an instance script's encounter going in progress starts a new fight.
  Events outside fights are dropped, as WarcraftLogs drops them. `kill` is whether the fight's named
  creature (its boss, else its largest creature) died, also for trash.
- `aoe` is always 0. `hp` is always a percent (WCL sometimes puts raw health there).
- Heals are effective healing in both. The server also keeps the overheal, in a table of its own so
  `events` stays comparable: `overheal(code, fight, t, src, tgt, spell, amount)`, one row per heal
  that overhealed, keyed like `events`. Overheal by healer for a fight:
  `SELECT a.name, SUM(o.amount) FROM overheal o JOIN actors a ON a.code=o.code AND a.id=o.src
  WHERE o.code=? AND o.fight=? GROUP BY 1 ORDER BY 2 DESC`.
- Casts include triggered and hidden spells, which Classic's combat log also shows.
- Instance ids are repacked at a server restart, so `srv-<day>-<map>-<id>` can cover two different
  instances on one day; the fights stay separate.

## Example queries

Run on the Pi as `~/cdb sql "..."`. The same SQL runs against Era with `wcldb.py sql`.

The most recent fights:

```
~/cdb fights
```

What killed each player in the last fight (the last damage taken before each death):

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1),
d AS (SELECT e.code, e.fight, e.tgt, e.t FROM events e JOIN f USING(code, fight) WHERE e.type='death')
SELECT d.t, a.name AS died, (SELECT ev.src_name || ' / ' || ev.spell_name || ' ' || ev.amount FROM ev
        WHERE ev.code=d.code AND ev.fight=d.fight AND ev.tgt=d.tgt AND ev.type='damage' AND ev.t<=d.t
        ORDER BY ev.t DESC LIMIT 1) AS last_hit
FROM d JOIN actors a ON a.code=d.code AND a.id=d.tgt WHERE a.kind='Player' ORDER BY d.t
```

Casts per spell per creature in a boss fight, with the first cast and the median gap:

```sql
WITH c AS (SELECT src_name, spell_name, t,
                  t - LAG(t) OVER (PARTITION BY code, fight, src, src_inst, spell ORDER BY t) AS gap
           FROM ev WHERE fight_name='Magmadar' AND type='cast' AND friendly_src=0),
r AS (SELECT src_name, spell_name, gap, ROW_NUMBER() OVER (PARTITION BY src_name, spell_name ORDER BY gap) rn,
             COUNT(*) OVER (PARTITION BY src_name, spell_name) ng FROM c WHERE gap IS NOT NULL)
SELECT c.src_name, c.spell_name, COUNT(*) n, MIN(c.t) first,
       (SELECT gap FROM r WHERE r.src_name=c.src_name AND r.spell_name=c.spell_name AND r.rn=(r.ng+1)/2) median_gap
FROM c GROUP BY c.src_name, c.spell_name ORDER BY n DESC
```

WarcraftLogs records each melee swing as a `cast` of spell 1 ("Melee"); this server does not, so
leave spell 1 out of cast counts when comparing (`AND spell<>1`).

Damage the raid took, by spell, in the last fight:

```sql
SELECT spell_name, src_name, COUNT(*) hits, SUM(amount) total, MAX(amount) biggest
FROM ev WHERE (code, fight) = (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1)
  AND type='damage' AND friendly_tgt=1 GROUP BY spell, src_name ORDER BY total DESC
```

Who stood in what: players hit by a ground or cone effect, with how far they stood from the caster:

```sql
SELECT e.tgt_name, COUNT(*) hits, ROUND(AVG(dist(e.x, e.y, c.x, c.y)), 1) yards_from_boss
FROM ev e JOIN ev c ON c.code=e.code AND c.fight=e.fight AND c.type='cast' AND c.spell=e.spell
                    AND c.t BETWEEN e.t - 3 AND e.t
WHERE e.fight_name='Onyxia' AND e.type='damage' AND e.spell_name='Flame Breath' AND e.friendly_tgt=1
GROUP BY e.tgt_name ORDER BY hits DESC
```

Deaths per fight and how long each fight lasted, to spot the wipe:

```sql
SELECT f.code, f.fight, f.name, f.kill, f.dur_s,
       (SELECT COUNT(*) FROM events e JOIN actors a ON a.code=e.code AND a.id=e.tgt
        WHERE e.code=f.code AND e.fight=f.fight AND e.type='death' AND a.kind='Player') AS player_deaths
FROM fights f ORDER BY f.start_ms DESC LIMIT 10
```

## Bot decisions (`bot_log`)

The same ingest also loads every `[BotCombat]` line party bots write to `Server.log`, from the live
log and each rotated one in `logs/archive`, into `bot_log(t, run, kind, bot, f, line)`. `f` holds
the line's `key=value` fields as JSON, numbers as numbers. This is the record of why a bot did or
declined something; the event tables are the record of what happened. Server only: Era has no
equivalent.

```sql
-- Was a rogue swinging once it was in melee, per server run?
SELECT run, COUNT(*) ticks, SUM(json_extract(f,'$.dmg') > 0) hit
FROM bot_log WHERE kind='tick' AND bot='Slick' AND json_extract(f,'$.vdist') < 6
GROUP BY run ORDER BY MIN(t)

-- Which routine issued the point moves bots were standing still on?
SELECT COALESCE(json_extract(f,'$.moveby'), json_extract(f,'$.pointby')), COUNT(*) FROM bot_log
WHERE kind='tick' AND json_extract(f,'$.mgen') = 9 AND json_extract(f,'$.moved') = 0 GROUP BY 1
```

Two summaries cover the common questions without writing SQL:

```
~/cdb why Slick      # his last fight: damage in reach, stuck moves and who issued them, gates, casts, refusals, fightsum
~/cdb flags 30       # every bot whose last 30 minutes look wrong, one line each
```

Per-fight lines worth querying directly: `fightsum` (one per bot per fight, unthrottled; fields
`dur dmg heal dps victim_s reach_s mgen gates events casts skips tactics`), `tactic` (which
`DungeonTactics` rule fired, once per rule and creature per fight) and `aggro` (main tank only:
victim changes with threat). Tick lines carry `skips` and, for point moves, `path`/`pathshort`.

## Comparing with Era

The two databases live on different machines (the Pi cannot connect into the LAN), so run the same
query on each and compare the outputs, filtering by `fight_name` or `src_npc` rather than by code
or `boss`:

```bash
Q="SELECT spell_name, COUNT(*) n, MIN(t) first FROM ev WHERE fight_name='Magmadar' AND type='cast' AND src_npc=11982 GROUP BY spell ORDER BY n DESC"
ssh -T rabb1t@192.168.1.10 "~/cdb sql \"$Q\""
python3 contrib/wcl/wcldb.py sql "$Q"
```

Era has several fights per boss (one per report); divide by `COUNT(DISTINCT code)` or group by
`code` to get per-fight numbers.

## Files and disk

- Raw events: `~/server/logs/CombatEvents.tsv` plus at most `Keep` rotated files of `MaxSizeMB`
  each. The defaults (128 MB × 4) suit small disks. The Pi runs 1024 × 20 (about 20 GB, or about
  400 hours of raid combat) because `~/server` is on the 256 GB NVMe at `/srv`.
- Database: `~/combatlog/server.sqlite`. `~/combatlog` is a symlink to `/srv/vmangos/combatlog`
  on the NVMe; keep it off the SD card the Pi boots from. Bookkeeping tables start with `_`; leave
  them alone.
  Ingest is incremental (per-file inode and offset), so re-running only adds what is new, and a
  fight still in progress is stored with `ingested = 0` and finished on the next run.
- To start over: delete the database and run `~/cdb ingest`, which reloads whatever raw files
  are still on disk.
