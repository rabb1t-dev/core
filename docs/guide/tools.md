# Tools for understanding fights and running the server

This fork ships tooling for three kinds of question:

- **What happened in that fight?** The combat event log writes every cast, hit, heal, aura and
  death to a file, and `contrib/combatlog` loads it into SQLite so you can ask in SQL.
- **How does that compare with the real thing?** `contrib/wcl` loads Classic Era WarcraftLogs
  reports into the same schema, so the same query runs against both.
- **Why did that bot do that?** The bots can log their decisions, which land in the same database,
  and `contrib/tools/botloop.py` maps a decision back to the code.

Plus an admin web panel, a simulated auction house market, and the test harness the developers use
to drive the server from scripts.

- [The combat event log](#the-combat-event-log)
- [Querying it: `cdb`](#querying-it-cdb)
- [The schema in brief](#the-schema-in-brief)
- [Bot decisions (`bot_log`)](#bot-decisions-bot_log)
- [Worked examples](#worked-examples)
- [Comparing with Classic Era (WarcraftLogs)](#comparing-with-classic-era-warcraftlogs)
- [Encounter fidelity tools (`contrib/fidelity`)](#encounter-fidelity-tools-contribfidelity)
- [Finding the code behind a bot decision (`botloop.py`)](#finding-the-code-behind-a-bot-decision-botlooppy)
- [The admin panel](#the-admin-panel)
- [The simulated auction house market](#the-simulated-auction-house-market)
- [The test harness (for developers)](#the-test-harness-for-developers)

Where an example runs over SSH, `$VMANGOS_HOST` stands for your server's `user@host`. The
reference for everything combat-database related is
[`contrib/combatlog/README.md`](../../contrib/combatlog/README.md); this page is the guided tour.

## The combat event log

### Turning it on

In your `mangosd.conf` (all options are described in [installing.md](installing.md#combat-event-log)):

```
CombatEventLog.Enable = 1
CombatEventLog.Path = ""          # default: CombatEvents.tsv in LogsDir
CombatEventLog.Maps = ""          # "" dungeons and raids; "all" every map; "409,249" only those
CombatEventLog.MaxSizeMB = 128    # rotate to .1, .2, ... at this size
CombatEventLog.Keep = 4           # rotated files kept
```

The setting is read again on `.reload config` (Administrator), so you can switch it on just before
a raid without restarting. The writer runs on a background thread; switched off, it costs next to
nothing.

If you also want to know **why** the bots did what they did, turn on their decision log for the
fights you care about:

```
.server set botcombatlog on
```

and `.server set botcombatlog off` afterwards. That is the run-time switch for
`PartyBot.CombatLog`; it lasts until the next restart. It is verbose (a line per bot per second), so
it is meant for a few fights at a time, not for leaving on.

### Installing the query tool

`contrib/combatlog/ingest.py` loads the event file into SQLite and answers queries.
`contrib/combatlog/cdb` is a thin wrapper meant to be symlinked somewhere convenient on the server
host:

```bash
ln -s "$PWD/contrib/combatlog/cdb" ~/cdb      # run from the repository root
~/cdb fights
```

It needs only Python 3 and its standard library. Things it assumes, which you may need to adapt:

| What | Where it looks | How to change it |
|---|---|---|
| The database | `~/combatlog/server.sqlite` | `CDB=/path/to/file.sqlite` in the environment |
| Your server config, to find `CombatEventLog.Path` and `LogsDir` | `~/server/etc/mangosd.conf` | Edit the `CONF =` line near the top of `ingest.py` |
| The event files, if the config cannot be read | `~/server/logs/CombatEvents.tsv` and its rotations | as above |
| `Server.log` and `logs/archive/Server-*.log`, for bot decisions | `LogsDir` from the config | as above |
| Spell and map **names** | a helper script `~/wq` that takes one SQL statement and prints tab-separated rows from the world database | Not shipped; see below |

Without `~/wq`, everything still loads, but `spell_name` is empty for spells other than melee and
report titles say `map 409` rather than the instance name. A minimal helper, using a MySQL option
file so the password stays out of the command line (an example, not part of the repository):

```bash
#!/bin/bash
# ~/wq: run one query against the world database, tab-separated, no header
exec mysql --defaults-extra-file="$HOME/.my-world.cnf" -N -B "$1"
```

with `~/.my-world.cnf` (mode 600) holding `[client]` `user=`, `password=`, `host=` and
`database=` lines.

## Querying it: `cdb`

```
cdb ingest                 load what is new in the event files and the server logs
cdb fights [CODE]          ingest, then list the most recent fights (all of them, or one report's)
cdb sql "SELECT ..."       ingest, then run a query and print at most --limit rows (default 40)
cdb why BOT                ingest, then summarise BOT's most recent fight from its decision log
cdb flags [MINUTES]        ingest, then list bots whose last MINUTES (default 10) of fighting look wrong
  --limit N                rows to print for sql and fights
  --no-ingest              skip the ingest step for sql and fights
```

From your workstation:

```bash
ssh -T "$VMANGOS_HOST" '~/cdb fights'
ssh -T "$VMANGOS_HOST" '~/cdb sql "SELECT name, kill, dur_s FROM fights ORDER BY start_ms DESC LIMIT 5"'
```

Inside `sql`, `dist(x1, y1, x2, y2)` gives the distance in yards between two event positions.

Ingest is incremental: each run reads only what was written since the last one, and a fight still
in progress is stored with `ingested = 0` and completed on the next run. To start over, delete the
database file and run `cdb ingest`; it reloads whatever raw files are still on disk.

Output is tab-separated with a header row. A query that would print more than `--limit` rows says
so on its last line; aggregate rather than raising the limit when you can.

`fights` prints:

```
code    fight   name    boss    kill    size    dur_s   boss_pct        ingested
```

- `code` is the report: `srv-YYYYMMDD-<map>-<instance>`, one per instance per day.
- `fight` is the fight number within it.
- `boss` is the boss's creature entry, `0` for trash.
- `kill` is whether the fight's named creature died; `boss_pct` is its health at the end.

## The schema in brief

Five tables and a view, identical to the WarcraftLogs store:

| Table | One row per | Key columns |
|---|---|---|
| `reports` | instance per day | `code`, `title`, `zone` (the map id here) |
| `fights` | fight | `code`, `fight`, `name`, `boss`, `kill`, `size`, `start_ms`, `end_ms`, `dur_s`, `boss_pct` |
| `actors` | player, pet, or creature entry within a report | `code`, `id`, `name`, `kind` (`Player`/`NPC`/`Boss`/`Pet`/`Object`), `npc_id` (creature entry) |
| `events` | event | `code`, `fight`, `t` (seconds from fight start), `type`, `src`, `tgt`, `spell`, `amount`, `hit`, `x`, `y`, `hp` |
| `spells` | spell id | `id`, `name` (1 is Melee) |
| view `ev` | event, with names joined in | adds `src_name`, `src_npc`, `tgt_name`, `tgt_npc`, `spell_name`, `fight_name`, `fight_kill` |

Server-only additions: `overheal` (the part of each heal that landed on full health) and `bot_log`
(below).

Things that trip people up:

- Event `type` uses WarcraftLogs' names: `begincast`, `cast`, `damage`, `heal`, `resourcechange`,
  `applybuff`/`applydebuff`, `removebuff`/`removedebuff`, `refreshbuff`/`refreshdebuff`,
  `applybuffstack`/`applydebuffstack`, `death`, `encounterstart`/`encounterend`, plus the
  server's own `combatstart`/`combatend` for creatures.
- A miss is a `damage` row with `amount = 0`; `hit` says what kind (0 miss, 1 hit, 2 crit,
  7 dodge, 8 parry, 10 immune, 14 resist, 16 partial resist, and so on: the full list is in the
  combatlog README).
- Heal `amount` is effective healing; overheal is only in `overheal`.
- `hp` is the health percent of the actor the position belongs to: the caster for casts, the
  target for everything else.
- Several creatures of one entry share one actor, told apart by `src_inst`/`tgt_inst`.
- Bots are `Player` actors, like you.
- `resourcechange` rows record mana, rage or energy *gained* (from a spell or a tick), not the
  current level. For a healer's mana over a fight, use `bot_log` (example below).

## Bot decisions (`bot_log`)

With the bot decision log on (`PartyBot.CombatLog = 1` or `.server set botcombatlog on`), every
bot writes `[BotCombat]` lines to `Server.log`. `cdb` loads them, from the live log and every
rotated one in `logs/archive`, into

```
bot_log(t, run, kind, bot, f, line)
```

- `t` is Unix seconds taken from the log's timestamp (server local time).
- `run` is the log file the line came from, which is one server run.
- `kind` is the word after `[BotCombat]`: `tick`, `cast`, `fightsum`, `tactic`, `aggro`, and
  refusal kinds.
- `f` is the line's `key=value` fields as JSON: `json_extract(f, '$.mana')`.
- `line` is the raw text.

The lines worth knowing:

| Kind | When | What it tells you |
|---|---|---|
| `fightsum` | Once per bot per fight, about three seconds after combat ends. **Never throttled.** | Duration, damage, healing, DPS, seconds with a target and in melee reach, time per movement type and per "gate" (the reason a tick stopped early), refusals, cast results, spells the rotation could not cast and why (`skips`), and which tactic rules fired. **Start reading a fight here.** |
| `tick` | About once per bot per second | Where the bot is, what it targets, how far away, what moved it, and for healers `mana`, the worst-hurt ally and why it did or did not heal. |
| `cast` | Every ability a bot attempts | The spell and its result code. |
| `tactic` | First time per fight a `DungeonTactics` rule changed what a bot did | The rule name. |
| `aggro` | Main tank only, each time a mob changes target | From whom, to whom, and the threat. |

The field meanings for tick lines are in [`docs/bot-update-loop.md`](../bot-update-loop.md).

**Most refusal lines are throttled per bot**, and the throttle is shared between kinds, so a
missing line does not prove a thing did not happen. `fightsum` is the exception, which is why it is
the place to start.

Two summaries that need no SQL:

```
cdb why Healbot       # one bot's last fight in about ten lines
cdb flags 30          # every bot whose last 30 minutes look wrong; no output is good news
```

`why` prints the bot's role, class and level, the fight's time span and targets, how often it dealt
damage while in reach, stuck moves and which routine issued them, the gates it took, its casts and
results, a sample of each refusal kind, and its `fightsum`. `flags` looks for three patterns: a
melee bot in reach but not dealing damage on more than half of its ticks, five or more stuck point
moves, and four or more ticks spent moving away from its target.

## Worked examples

Each of these runs as `cdb sql "..."` and looks at the most recent fight. To look at a different
fight, replace `(SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1)` with
`(SELECT 'srv-20261224-409-3' AS code, 7 AS fight)`, using a code and fight number from
`cdb fights`. Long queries are easier kept in a file:

```bash
ssh -T "$VMANGOS_HOST" "~/cdb sql \"$(cat why-wipe.sql)\""
```

### "Why did we wipe?"

Start broad. Which recent fights were wipes, how long they lasted and how many of you died:

```sql
SELECT f.code, f.fight, f.name, f.kill, f.dur_s, f.boss_pct,
       (SELECT COUNT(*) FROM events e JOIN actors a ON a.code=e.code AND a.id=e.tgt
        WHERE e.code=f.code AND e.fight=f.fight AND e.type='death' AND a.kind='Player') AS player_deaths
FROM fights f ORDER BY f.start_ms DESC LIMIT 10
```

Then what did the damage. Damage the raid took in the fight, by spell and source:

```sql
SELECT spell_name, src_name, COUNT(*) AS hits, SUM(amount) AS total, MAX(amount) AS biggest
FROM ev WHERE (code, fight) = (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1)
  AND type='damage' AND friendly_tgt=1
GROUP BY spell, src_name ORDER BY total DESC
```

A ground effect or a cleave near the top of that list usually means the raid stood in something;
a boss melee line far above the rest usually means the tank lost aggro or the healers fell
behind. The next three examples tell those apart. Finally, ask the bots:

```
cdb flags 10
cdb why <the tank's name>
```

### "Who died first, and to what?"

Every player death in order, with the last hit each one took:

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1)
SELECT ROUND(e.t) AS t, a.name AS died,
       (SELECT ev.src_name || ' / ' || ev.spell_name || ' ' || ev.amount FROM ev
        WHERE ev.code=e.code AND ev.fight=e.fight AND ev.tgt=e.tgt AND ev.type='damage' AND ev.t<=e.t
        ORDER BY ev.t DESC LIMIT 1) AS last_hit
FROM events e JOIN f USING(code, fight)
JOIN actors a ON a.code=e.code AND a.id=e.tgt
WHERE e.type='death' AND a.kind='Player'
ORDER BY e.t
```

The six seconds before the first death, every hit and heal on that player, with their health after
each:

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1),
d AS (SELECT e.code, e.fight, e.tgt, e.t FROM events e JOIN f USING(code, fight)
      JOIN actors a ON a.code=e.code AND a.id=e.tgt
      WHERE e.type='death' AND a.kind='Player' ORDER BY e.t LIMIT 1)
SELECT ROUND(ev.t, 1) AS t, ev.tgt_name AS who, ev.type, ev.src_name AS by_whom,
       ev.spell_name AS spell, ev.amount, ev.hit, ev.hp AS hp_after
FROM ev JOIN d ON ev.code=d.code AND ev.fight=d.fight AND ev.tgt=d.tgt
WHERE ev.type IN ('damage', 'heal', 'death') AND ev.t BETWEEN d.t - 6 AND d.t
ORDER BY ev.t
```

The output has this shape (illustrative values, not from a real fight):

```
t       who     type    by_whom   spell   amount  hit     hp_after
10.00   Tankbot damage  Garr      Melee   1500    1       40
12.00   Tankbot damage  Firesworn Eruption 3000   1       0
12.00   Tankbot death   Firesworn                         0
```

No `heal` rows in the window means nobody was healing the player who died; check what the healers
were doing (next example) before blaming the damage.

### "Healer mana over the fight"

This needs the bot decision log on for the fight. Each healer's lowest mana in each 30-second
slice of the last five minutes of healer activity:

```sql
WITH h AS (SELECT t, bot, json_extract(f, '$.mana') AS mana FROM bot_log
           WHERE kind='tick' AND json_extract(f, '$.role')='healer'),
last AS (SELECT MAX(t) AS end_t FROM h)
SELECT h.bot, time(h.t - h.t % 30, 'unixepoch') AS at, CAST(MIN(h.mana) AS INT) AS lowest_mana_pct
FROM h, last WHERE h.t > last.end_t - 300
GROUP BY h.bot, at ORDER BY h.bot, at
```

That is several rows per healer, so add `--limit 200` for a raid. The short version, one line per
healer with when each first dropped under 10 percent:

```sql
WITH h AS (SELECT t, bot, json_extract(f, '$.mana') AS mana FROM bot_log
           WHERE kind='tick' AND json_extract(f, '$.role')='healer'
             AND t > (SELECT MAX(t) FROM bot_log) - 300)
SELECT bot, MAX(mana) AS highest, MIN(mana) AS lowest,
       time(MIN(CASE WHEN mana < 10 THEN t END), 'unixepoch') AS first_under_10
FROM h GROUP BY bot ORDER BY first_under_10 IS NULL, first_under_10
```

`bot_log` times are the server's local clock, as written in `Server.log`; the combat events use
seconds from the fight's start, so line the two up by wall-clock time rather than by joining them.

How much of each healer's output was wasted:

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1),
o AS (SELECT o.src, SUM(o.amount) AS over FROM overheal o JOIN f USING(code, fight) GROUP BY o.src),
h AS (SELECT e.src, SUM(e.amount) AS eff FROM events e JOIN f USING(code, fight)
      WHERE e.type='heal' GROUP BY e.src)
SELECT a.name, h.eff AS effective, COALESCE(o.over, 0) AS overheal,
       ROUND(100.0 * COALESCE(o.over, 0) / (h.eff + COALESCE(o.over, 0)), 1) AS overheal_pct
FROM h JOIN f JOIN actors a ON a.code=f.code AND a.id=h.src LEFT JOIN o ON o.src=h.src
ORDER BY h.eff DESC
```

Healers who ran dry early while overhealing heavily point at spell choice or gear (mana
regeneration), not at the damage.

### "Which bot never cast?"

Every player present in the fight who completed no cast (melee swings are not casts on this
server):

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1),
present AS (SELECT e.src AS id FROM events e JOIN f USING(code, fight) WHERE e.friendly_src=1
            UNION SELECT e.tgt FROM events e JOIN f USING(code, fight) WHERE e.friendly_tgt=1)
SELECT a.name AS never_cast
FROM actors a JOIN f ON a.code=f.code JOIN present p ON p.id=a.id
WHERE a.kind='Player'
  AND NOT EXISTS (SELECT 1 FROM events e WHERE e.code=f.code AND e.fight=f.fight
                  AND e.src=a.id AND e.type='cast' AND e.spell<>1)
ORDER BY a.name
```

Or the whole raid, quietest first, with casts, damage and healing:

```sql
WITH f AS (SELECT code, fight FROM fights ORDER BY start_ms DESC LIMIT 1),
s AS (SELECT e.src AS id, SUM(e.type='cast' AND e.spell<>1) AS casts,
             SUM(CASE WHEN e.type='damage' AND e.friendly_tgt=0 THEN e.amount ELSE 0 END) AS damage,
             SUM(CASE WHEN e.type='heal' THEN e.amount ELSE 0 END) AS healing
      FROM events e JOIN f USING(code, fight) GROUP BY e.src),
present AS (SELECT e.src AS id FROM events e JOIN f USING(code, fight)
            UNION SELECT e.tgt FROM events e JOIN f USING(code, fight))
SELECT a.name, COALESCE(s.casts, 0) AS casts, COALESCE(s.damage, 0) AS damage,
       COALESCE(s.healing, 0) AS healing
FROM actors a JOIN f ON a.code=f.code JOIN present p ON p.id=a.id LEFT JOIN s ON s.id=a.id
WHERE a.kind='Player'
ORDER BY casts, damage
```

Then ask the bot itself why. With the decision log on, each bot's `fightsum` says what its
rotation tried and why each spell was refused. Bots that cast nothing in the last ten minutes of
fights:

```sql
SELECT bot, json_extract(f, '$.role') AS role, json_extract(f, '$.dur') AS dur,
       json_extract(f, '$.skips') AS skips, json_extract(f, '$.gates') AS gates
FROM bot_log
WHERE kind='fightsum' AND json_extract(f, '$.casts')=''
  AND t > (SELECT MAX(t) FROM bot_log) - 600
```

`skips` lists spells as `name:reason` (for example `power` for not enough mana or rage, `immune`,
`form`); `gates` lists where its ticks stopped early and for how long. `cdb why <bot>` prints both
in context.

### More

The combatlog README has further examples: a boss's casts per spell with the first cast and the
median gap between casts, and who stood in a cone or ground effect and how far from the boss.

## Comparing with Classic Era (WarcraftLogs)

`contrib/wcl/wcldb.py` downloads WarcraftLogs reports from Classic Era into a local SQLite database
with the same tables, so the queries above run against real Classic raids unchanged.

```
python3 contrib/wcl/wcldb.py ingest CODE [FIGHT ...]       every boss fight in the report if no fights are given
python3 contrib/wcl/wcldb.py guild "NAME" SERVER REGION    list a guild's reports: code, zone, date, title
python3 contrib/wcl/wcldb.py fights [CODE]                 list stored boss fights
python3 contrib/wcl/wcldb.py sql "SELECT ..."              at most --limit rows (default 40)
```

`CODE` is the report code from a WarcraftLogs URL (`.../reports/<CODE>`).

**The API key.** `wcldb.py` uses the WarcraftLogs v1 API and reads its key from
`docs/.wclogskey`, a file that is listed in `.gitignore` so it is never committed. Put one line in
it:

```
client key: <your v1 client key>
```

The key comes from your WarcraftLogs account's settings (the exact page is not verified here).
The script never prints it, and replaces it with `<key>` in error messages. Requests are paced
1.5 seconds apart, and the script stops if you hit the hourly points limit.

Environment overrides: `WCLDB` for the database path (default
`~/.local/share/wcl/era.sqlite`) and `WCLHOST` for the site (default
`vanilla.warcraftlogs.com`).

**Comparing.** Run the same query on both and compare the outputs. Filter by fight name or creature
entry, never by `fights.boss` or the report code: `boss` is the creature entry on this server and
WarcraftLogs' encounter id in Era. For example, what Garr casts, how often, and when first:

```bash
Q="SELECT spell_name, COUNT(*) AS casts, MIN(t) AS first FROM ev WHERE fight_name='Garr' AND type='cast' AND src_npc=12057 AND spell<>1 GROUP BY spell ORDER BY casts DESC"
ssh -T "$VMANGOS_HOST" "~/cdb sql \"$Q\""
python3 contrib/wcl/wcldb.py sql "$Q"
```

Differences to allow for:

- Era usually has several fights of one boss (one per report): divide by
  `COUNT(DISTINCT code)` or group by `code` for per-fight numbers.
- WarcraftLogs records every melee swing as a `cast` of spell 1; this server does not. Leave
  `spell<>1` in cast counts.
- `reports.zone` is the map id here and WarcraftLogs' zone id there.
- On this server, `removebuff`/`removedebuff` rows carry the reason the aura ended in `amount`
  (3 dispel, 4 death, 7 expired, and so on); Era rows carry 0.
- `aoe` is always 0 here.

## Encounter fidelity tools (`contrib/fidelity`)

For checking what a boss does on this server before trusting a guide, or before writing tactics
for it.

### `extract_behavior.py`

Prints a creature's complete behaviour as the world database defines it: template (rank,
immunities, which sources apply), timed spell rotation (`creature_spells`), EventAI events and the
actions they fire (`creature_ai_events`, `creature_ai_scripts`), with spell ids resolved. When a
creature has a `script_name`, it says so loudly, because C++ scripted behaviour is invisible to
the database and an empty rotation would otherwise read as "does nothing".

```bash
python3 contrib/fidelity/extract_behavior.py --map 409              # every creature above normal rank spawned in Molten Core
python3 contrib/fidelity/extract_behavior.py --entry 11982 12057     # specific creatures
python3 contrib/fidelity/extract_behavior.py --map 409 --check       # only consistency findings, one line each
python3 contrib/fidelity/extract_behavior.py --map 409 --json        # machine-readable
```

Other options: `--min-level N` to skip low-level creatures with `--map`, and `--conf PATH` for your
`mangosd.conf` (default `~/server/etc/mangosd.conf`), from which it reads `WorldDatabase.Info`.
It needs the `mysql` command-line client and passes the password through the environment, never
on the command line.

`--check` reports database mistakes such as an event with a repeat timer that is not flagged
repeatable (so it fires once), a friendly-target spell aimed at the victim (so the cast fails), a
combat timer with every delay at zero, and a rotation spell with no delays.

### `wcl_client.py`

A small Python library for the WarcraftLogs **v2** API, for scripts that measure what a boss does
in real Classic kills. It is not a command; you import it. It reads `WCL_CLIENT_ID` and
`WCL_CLIENT_SECRET` from the environment (create a v2 client at
`https://www.warcraftlogs.com/api/clients/`; any redirect URL will do), caches every response under
`contrib/fidelity/cache/` (ignored by git) so re-runs cost no API points, and reduces events to
counts at download time. `WCL_HOST` (default `https://classic.warcraftlogs.com`) and
`WCL_CACHE_DIR` override the defaults. Methods: `rate_limit()`, `zones()`,
`find_encounter(name)`, `reports_for_zone(zone_id)`, `report_overview(code, encounter_id)`,
`casts(code, fight_id, source_id, start, end)` and `ability_names(spell_ids)`.

Note the two WarcraftLogs tools use different API versions and different credentials: `wcldb.py`
the v1 key file, `wcl_client.py` the v2 client id and secret.

## Finding the code behind a bot decision (`botloop.py`)

`PartyBotAI.cpp` is tens of thousands of lines. `contrib/tools/botloop.py` reads the source as it
stands and prints the bot's update loop in order: for each loop function, every step that can end
the tick early (an `if (X()) return;`, a `PB_BAIL_IF` gate, a dispatch) with its line number, then
every place a bot is moved.

```bash
python3 contrib/tools/botloop.py                    # the whole loop
python3 contrib/tools/botloop.py UpdateInCombatAI   # one function
python3 contrib/tools/botloop.py --moves            # only the movement sites
```

Use it after `cdb why`: the `gate` and `moveby` names in a tick line are the names this prints, so
you can go straight from "the healer spent 40 seconds on gate X" to the line that gate is on.
[`docs/bot-update-loop.md`](../bot-update-loop.md) walks through the order of a tick and the
diagnosis steps.

## The admin panel

`contrib/admin` is a small web front end for running the server, written in Python (Flask). Full
setup is in [`contrib/admin/README.md`](../../contrib/admin/README.md). In short:

- **Pages:** Dashboard, Console, Accounts, Characters, Bans, Realms, World config and Realmd
  config.
- **Dashboard:** `.server info` output, account and character counts, who is online, the realm
  list, the state of the `vmangos-mangosd` and `vmangos-realmd` systemd services with
  start/stop/restart buttons (these run `sudo -n systemctl`, so they need passwordless sudo for
  exactly those commands), and buttons to save all players, announce or notify, set the MOTD,
  set the player limit, and schedule a shutdown or restart with a delay.
- **Console:** runs any GM command over SOAP, with a browsable command reference that shows each
  command's required level as **this** realm enforces it (it reads overrides from the world
  `command` table, so a house rule's lowered levels show up).
- **Accounts and Characters:** list, create, change GM level, lock, delete, ban and unban accounts;
  kick, ban and unban characters.
- **Config pages:** search and edit `mangosd.conf` and `realmd.conf`; each save writes a backup
  first.

Requirements: `SOAP.Enabled = 1` in `mangosd.conf`, a GM account for the panel to send commands as
(`VMA_SOAP_USER`, `VMA_SOAP_PASSWORD`), and a password hash for the panel login
(`VMA_ADMIN_HASH`). Database credentials are read from your `mangosd.conf`
(`VMA_MANGOSD_CONF`).

**It can create accounts and restart the server. Do not expose it to the internet.** Bind it to
`127.0.0.1` and put a TLS reverse proxy in front if other machines on your LAN need it
(`contrib/admin/nginx-vmangos-admin.conf` is an example).

<!-- screenshot: ![The admin panel dashboard, showing server info, counts, online characters and service controls](images/admin-dashboard.png) -->
<!-- screenshot: ![The admin panel console, with a command's output and the command reference beside it](images/admin-console.png) -->
## The simulated auction house market

A one-player realm has an empty auction house. The market fills it with simulated sellers and
buyers calibrated to vanilla: you can buy materials and consumables at believable prices, and what
you list sells at about the rate it would have on a live realm.

### What you see as a player

- **Every house is stocked** with what a live Classic Era realm trades, up to
  `AHBot.Market.ListingsPerHouse` listings (2,500 by default) per faction house, drawn at random by
  how much each item sells. The neutral house gets a tenth of that. A fresh start fills over a
  while: at most 150 new listings per house per minute.
- **Staples are always there.** Materials and consumables every 1.12 house had (Devilsaur Leather,
  for example) are kept at two listings each in each faction house, even when the house is full.
- **Prices are vanilla prices,** not today's Classic Era inflation. Sellers price around the
  item's current market figure, and usually undercut the cheapest listing by up to 5 percent when
  it is near the going rate. Nobody lists below 1.1 times what a vendor would pay. Simulated
  listings run 2, 8 or 24 hours and have both a bid and a buyout.
- **Prices move.** Each item's price in each house drifts from its reference: buyers push it up
  (harder when they find nothing to buy), your listings push it down by their share of a day's
  trade, and it relaxes back over a few days. It never strays more than `MaxSwing` (40 percent by
  default) either way. Busy evenings and raid nights run dearer, because demand follows the hour of
  the day and, for consumables, the raid week from the Tuesday reset.
- **Your listings sell.** Simulated buyers arrive at each item's sales rate, each willing to pay a
  price drawn around the current market price. A buyer takes the cheapest listing per unit and
  walks away if even that is too dear. When your item sells you get the usual auction-won mail
  with the money, less the house's cut. Anything listed below the vendor price sells at once.
  **Only buyouts are taken**: a listing without a buyout runs to expiry.
- **Raid loot appears only after you clear the raid.** Items that come only from raids stay off the
  house until that raid's last boss (Onyxia, Ragnaros, Hakkar, Ossirian, Nefarian, C'Thun or
  Kel'Thuzad) dies with a real player in the instance. Crafted items that need a raid material
  wait for that raid too. Onyxia's Lair is seeded as already unlocked by the migration.

### Setting it up

1. Fill the price table. `contrib/auctionhouse/market_prices.py` downloads TradeSkillMaster's public
   Classic Era region pricing, calibrates it to 2005-2006 prices from
   `contrib/auctionhouse/vanilla_prices_2006.csv`, works out which raid each item needs, and writes
   `auction_market_price` in the world database:

   ```bash
   python3 contrib/auctionhouse/market_prices.py --report    # calibrate and print the fit; write nothing
   python3 contrib/auctionhouse/market_prices.py             # download if newer, write the table, reload the server
   python3 contrib/auctionhouse/market_prices.py --offline   # use the last download; do not fetch
   ```

   Run it on the machine with the world database, at most once a day. It needs the `mysql`
   command-line client and internet access, reads database credentials from
   `~/server/etc/mangosd.conf` (fixed in the script's `CONF =` line), and caches the download in
   `~/.cache/auction-market`. After writing, it sends `.ahbot reload` over SOAP if
   `VMANGOS_SOAP_USER` and `VMANGOS_SOAP_PASSWORD` are set; otherwise it prints `reload skipped`
   and the server reads the table at its next start. TradeSkillMaster's terms: download at most
   once per update, attribute "Pricing data from TradeSkillMaster" when you show the data to
   others, and do not republish it in bulk.
2. Set `AHBot.Market.Enable = 1` and restart (or `.ahbot reload`). The other `AHBot.Market.*`
   options are in [installing.md](installing.md#simulated-auction-house-market).
3. Check it: `.ahbot update` (Administrator) runs a tick now and prints a summary like

   ```
   [AHBot] Market: <n> priced items; <n> running over 10% dear, <n> over 10% cheap. Since start:
   <n> listed by sellers, <n> sold for <g>g, of which <n> player listings for <g>g. Last tick <ms> ms,
   slowest <ms> ms; <n> price states. Raids unlocked: 249.
   ```

   `[AHBot] Market off (AHBot.Market.Enable = 0, or no prices loaded).` means it is not running.

Price state per house is saved to the characters database (`auction_market_state`) every ten
minutes, so a restart does not reset the market. If you cleared a raid before turning the market
on, add its map id to `auction_market_unlock` in the characters database by hand.

<!-- screenshot: ![The in-game auction house browsing a material category, with simulated listings at vanilla prices](images/auction-house-market.png) -->
## The test harness (for developers)

`contrib/harness` drives the server from Python scripts, without a game client, so a change to the
bots can be tested by running them through an instance. It is a developer tool; you do not need it
to play. [`contrib/harness/README.md`](../../contrib/harness/README.md) is the full reference.
What it contains:

- **The `.harness` chat commands** (Administrator, and only with `Harness.Enable = 1`): run a chat
  command in a logged-in character's session (`.harness exec <character> <command>`), log a
  character in (`login`), create one (`createchar`), read a character's state, group, gear and
  movement (`info`), its threat table (`threat`), its spells and talents, query paths, graveyards
  and ground, despawn and respawn creatures, read door and object state (`gobject`), and set up gear
  (`items`, `wear`, `stow`, `equipnew`, `loadout`).
- **The Python client** `contrib/harness/vmangos_harness.py`, which talks SOAP. It reads
  `VMANGOS_SOAP_USER` and `VMANGOS_SOAP_PASSWORD` (an Administrator account) and
  `VMANGOS_SOAP_URL` (default `http://127.0.0.1:7878/`) from the environment. It also works as a
  one-off command line:

  ```bash
  python3 contrib/harness/vmangos_harness.py server info
  python3 contrib/harness/vmangos_harness.py --as-character Harnessbot partybot add rogue
  ```

- **Test suites**, `test_*.py`, run from the repository root on the server host (SOAP binds to
  loopback): corpse runs in every instance, raid wipe recovery, Maraudon boss by boss, Zul'Farrak's
  pyramid event, Shadowfang Keep's last wing, combat resurrection, threat throttling, talent builds,
  the raid guild roster and summoning, gear evaluation and gear preservation.
- **Traps and method.** The README's "Traps" and "Testing a dungeon end to end" sections are the
  accumulated lessons: restart only through systemd and check that SOAP is listening, scope
  creature searches to the pack, re-issue the attack order every poll, and read the encounter from
  the database before writing a test.

`Harness.Enable` lets anyone who can reach SOAP act as any character, so leave it off on a server
you play on unless you are using it.
