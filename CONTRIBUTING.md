# Contributing

## Where a bug belongs

- **Here:** anything about party bots, the raid guild, encounter tactics, the combat event log,
  the harness, the admin panel, the addons, or the house rules listed in the README.
- **Upstream ([vmangos/core](https://github.com/vmangos/core/issues)):** anything that also
  happens on an unmodified VMaNGOS server. Check that first; their tracker and Discord are not
  the place for this fork's bots.

A useful bug report says what happened, what should have happened, and how to make it happen
again: the instance, the boss or pack, the raid's make-up, and the command that started it. For
bot behaviour, the combat event database (below) usually holds the answer, so a query result or
the `fightsum` lines for the fight are worth more than a description.

## How work on the bots is done

These rules come from mistakes that each cost a build, a test run or a raid night.

### Know the encounter before you run it

Don't run an experiment whose outcome you can predict. An attempt is the most expensive thing in
this loop; know the encounter first, so the attempt teaches you something.

- **The script is authoritative, then the database, and you read both.**
  - `src/scripts/**/boss_*.cpp` is what a boss does on this server.
  - `creature_template` gives rank, level and `spell_list_id`.
  - `creature_spells` gives its casts and their `castFlags`.
  - `creature_ai_events` gives summons and phases.
  - A `spell_list_id` of 0 means the spells live in the script.
- **A boss with no script is invisible to a search of the scripts.** Magmadar is driven from a
  spell list, so grepping the Molten Core scripts for a fear finds nothing, yet his Panic is an
  area fear on a thirty second repeat. List the instance's bosses from `creature_template` first,
  then account for each one.
- **Identify a spell by its effect, never by its name.** `spell_template.effectApplyAuraName1` of
  7 is a fear and 6 is a charm. "Panic" sounds like flavour text and is a fear.
- **Follow every boss debuff into the bot's response, not just the server's.** Ask which class
  removes it, and whether the filter that gates removal (`IsWorthDispelling`) accepts it.
- **Do the same for anything a boss leaves on the floor.** Note which object type carries it, and
  confirm the hazard scan sees it.
- **A boss with no `DungeonTactics` entry is not ready to be attempted.** Write the entry first,
  so a wipe tells you something the table didn't already.

### After a wipe, query the combat databases first

With `CombatEventLog.Enable = 1`, mangosd writes every event in dungeons and raids to
`CombatEvents.tsv`. `contrib/combatlog/ingest.py` (installed as `~/cdb`) loads it into SQLite,
in the same schema `contrib/wcl/wcldb.py` uses for Classic Era WarcraftLogs reports. The same
query then answers the same question for this server and for retail. See
`contrib/combatlog/README.md`.

- Start with `cdb fights`, then `cdb sql "SELECT ..."` against the `ev` view.
- For a bot that misbehaves, use `cdb flags 30` and `cdb why <bot>`, then
  `docs/bot-update-loop.md` and `contrib/tools/botloop.py`, before reading `PartyBotAI.cpp`.
- Read a fight from its `fightsum` lines first, one per bot per fight, then the narrower kinds:
  - `skips`: why the rotation cast nothing.
  - `path`: a move that cannot get there.
  - `tactic`: which rule fired.
  - `aggro`: who took a mob, and with what threat.

### Don't read raw logs

A 39-bot fight is megabytes of text. Aggregate where the log is (`grep -c`, `sort | uniq -c`, a
query) and look at counts. When you need detail, take one kind of event and its first and last few
lines.

### A missing log line is not a missing event

- **Bot telemetry is throttled per bot, and the throttle is shared between kinds.** One noisy
  refusal can hide every other kind behind it. Find the throttle before concluding a path never
  runs.
- **An old log is only a baseline if the line existed when it was written.**
  `git log -S "<log text>"` dates it.
- When a refusal is ambiguous, add the field that settles it and run again, rather than reasoning
  further from what is printed.

### Builds

- **Batch changes to widely included headers.** `Log.h`, `SharedDefines.h` and `Unit.h` force a
  near-full rebuild; a two-file change builds in under a minute.
- **Adding a `.cpp` to a `CMakeLists.txt` is a full rebuild too.** Put small new code in an
  existing file.
- **Deploy by stopping the service, copying the binary, then starting it.** Copying over a running
  binary fails with `Text file busy` while the restart brings the old one back. Prove the deploy
  with `md5sum` of the built and installed binaries.
- **Wait for SOAP to bind** (`ss -ltn | grep 7878`) before driving the harness. A start too soon
  after a stop loses the port, and mangosd never retries it.
- **Never `kill` mangosd by hand under systemd.** The unit restarts it and the two fight over the
  SOAP port.

`contrib/harness/README.md` covers driving instances from scripts, restarting without losing what
the session killed, and the traps that each cost a run.

## Style

- Match the code around you.
- Comments in the bot code say *why*, usually with the fight or bug that made a rule necessary.
  Keep doing that: the next person to touch a rule needs to know what breaks if it goes.
- Database changes go in `sql/migrations/` as a new file, named and wrapped like the others.
  Anything that deliberately departs from 1.12 is a house rule: it goes in `sql/house-rules/`
  instead, with a header comment saying so and a line in that folder's README.

## Sending fixes upstream

A fix to VMaNGOS itself (a crash, a script, a spell) is worth offering upstream. Do it as a small,
separate pull request against `vmangos/core`, with the evidence their template asks for, written
in their style rather than this fork's.
