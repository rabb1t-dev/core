---
name: boss-logic
description: The full cycle for making the party-bot raid able to kill one boss on the first pull -- establish whether the vmangos script is correct against Classic sources and WarcraftLogs, learn how real raids fought it, author the DungeonTactics entry and any new bot code, review it to a first-pull bar, deploy, and run the post-pull loop. Use when the user says "write the boss logic for <boss>", "get the bots ready for <boss>", "boss tactics for <boss>", "can we do <boss>", or names a raid or world boss the bots have no tactics entry for.
---

# Boss logic: from an unknown boss to a first-pull kill

The bar is **a kill on the first pull**. Every phase below exists because an earlier boss was
attempted without it and the attempt only restated what the table did not say yet. A wipe should
be information about something nobody could have known, never about something a query would have
shown.

Read `CLAUDE.md` first if it is not in context; its rules (Pi access, never reading raw logs, the
combat databases, deploy and restart, shell style) all apply and are not repeated here.

The work produces four things, each a step towards the next:

1. **A dossier**, `docs/encounters/<boss-slug>.md`, from `dossier-template.md` in this folder. It is
   the record of what the fight is, on this server and on Blizzard's, and why each bot decision was
   made. Write it as the work goes; do not write it at the end from memory.
2. **Server corrections**, if the script is wrong -- only with the user's decision, see Phase 1.
3. **The bot logic**: a `DungeonTactics` entry, and new code only where the table cannot say it.
4. **The raid guide section** in `docs/guide/raiding.md`: what the user types and what the bots do.

Tell the user at the start which boss, which entries, and that the dossier is the first output.
Report at the end of each phase in a few lines: what was found, what was decided, what is next.

## Phase 0: identify the encounter

- Enumerate from `creature_template`, never from the set of script files that happen to exist: the
  boss, every creature it summons or is linked to, and every creature in the room that joins the
  fight. A boss with no script is invisible to a grep of `src/scripts` (Magmadar's Panic).
- For each entry: `rank`, `level_min/max`, `ai_name`, `script_name`, `spell_list_id`, health, armor,
  resistances, `mechanic_immune_mask`, `flags_extra`, `faction`.
- Find the script: `src/scripts/**/boss_<name>.cpp`, the instance script (`instance_*.cpp`), and
  for EventAI bosses `creature_ai_events` / `creature_ai_scripts`. A `spell_list_id` of 0 means the
  spells live in the script.
- Spawn: `creature` row (map, position, `spawntimesecsmin/max`, `patch_min/max`) and
  `creature_respawn` in the characters database. World bosses: note the respawn window and whether
  it is up now.
- Record all of it in the dossier's Identity section before reading a single guide.

## Phase 1: establish the correctness of the server

Build the **mechanics table**: one row per thing the boss or its adds do. For each row, four
columns: what the server does, what Classic Era logs show, what period sources say, and a verdict.

**The server, script first and database second, always both.**
- Read the whole script, not a grep of it. Timers, phase transitions, target selection
  (`SELECT_TARGET_*`, which threat position), evade and reset conditions, health triggers, immunity
  and heal-to-full tricks (Golemagg's Core Ragers), leash and distance checks, summon positions.
- `creature_spells` for each list: timers and `castFlags` (0x40 only in melee, 0x80 only out of melee
  -- two timers for one spell is a tactic).
- **Resolve every spell by its effect, never its name.** `spell_template` effects, aura names
  (`effectApplyAuraName`: 7 fear, 6 charm, 12 stun, 26 root, 33 slow...), radius index, cast time
  index, range, dispel type, mechanic, `attributes`. **Use the row the server uses**, the newest
  `build` for this patch: rows differ between builds (Lava Burst is 25 yards in build 4222 and 35
  in 5302; the server uses 5302).
- Anything that ends up on the floor: a `DynamicObject` (persistent area aura), a trap
  `gameobject` (`gameobject_template` type 6, `data3` is the spell it casts), or a summoned
  creature. Magmadar's Lava Bomb is a trap object and the hazard scan never saw it.
- `spell_target_position` for teleports, `creature_linking` for pulls that bring friends.

**Classic Era logs** (primary external source, user decision 2026-12-17).
- `python3 contrib/wcl/wcldb.py`: find reports with `guild "NAME" SERVER REGION`, `ingest CODE`,
  then `sql`. Use casual and pug guilds' ordinary kills and wipes, never ranked speed kills, which
  end before the mechanics repeat. Classic Era only, never Season of Discovery (any player spell id
  at or above 400000 means SoD).
- Pool several fights. Report 10th to 90th percentile timer ranges, not single values.
- **Era's cast log omits some spells.** Never call a spell absent or rare from casts alone; confirm
  with its aura applications or its damage events.
- Measure distances with positions (`x`, `y` are yards x 100 in WCL's frame). This is how the Lava
  Burst radius was settled: nearest-burst-point distances of its victims, quantiles, both servers.
- Pull what the raid did, not only what the boss did: deaths and their killing blows, damage taken
  by spell, raid size and composition, kill length, who tanked (the target of the boss's melee),
  how many tanks were used, where the raid stood.

**Period sources** (second external source).
- Wowhead classic comments and guides, 2004-2006 strategy write-ups (Elitist Jerks, guild sites,
  the archived Thottbot and Allakhazam pages), DBM and BigWigs timer files from 2019 Classic.
  Fetch them with the web-fetch agent or WebSearch; cite each by URL in the dossier.
- Where Era is too short to show a repeat, 2019 Classic DBM/BigWigs timers are the authority.
- A modern guide that disagrees with Era logs is wrong for this purpose.

**Verdicts.** `matches`, `server wrong`, `server differs, sources conflict` or `unknown`.
- **A server defect is never fixed silently.** It changes the difficulty the user plays against.
  List them with the evidence and ask, in one message, which to correct. (The user kept Lava Burst
  at 35 yards against Era's 25.) An approved correction is its own commit, separate from the bot
  logic, with the evidence in the message.
- Corrections that only fix a crash, a stuck evade or a script that cannot complete are defects of
  the server, not of difficulty, and can be proposed as plainly necessary.

## Phase 2: understand the fight

Write the dossier's Strategy section: how vanilla raids fought it (2005-2006) and how Era raids
fight it now, and where they differ and why (consumables, world buffs, gear, raid size).

Then turn each mechanic row into a **threat to the raid**, with its cost if ignored:
- who it hits (tank, random, farthest, melee, everyone in N yards, highest threat),
- what it does (damage per second against the raid's healing, a wipe on its own, a reset),
- what a player does about it (moves, dispels, interrupts, tanks it elsewhere, kills an add,
  stands somewhere, resists, outlasts it with cooldowns or consumables),
- **what our bots do about it today**, with the file and function that does it, or "nothing".

Run the **budget numbers** before any code. Each one has broken a fight:
- **Healing**: raid damage taken per second (from Era, scaled to 40 bots and our gear) against
  healer throughput and **mana over the expected fight length**. Majordomo wiped three times on
  healer mana. Use our own server's healing per mana from the overheal and heal events of a
  recent raid fight.
- **Threat**: does anything reset or drop threat (Wrath of Ragnaros calls DoResetThreat, Shazzrah
  blinks)? Who is the threat reference for damage dealers on each target (an add held by a warrior
  is not the main tank's)? Majordomo was lost for runs to casters gated on the wrong reference.
- **Damage**: enrage timers, heal-to-full, adds that must die by a time. Our raid's damage per
  second on a comparable boss is in the server database.
- **Resistances**: what share of incoming damage is a school a resistance set reduces, and what the
  sets reach with what the bots carry (`.raidguild resist on` reports it).

## Phase 3: write the bot logic

**The table first.** `src/game/PlayerBots/DungeonTactics.{h,cpp}`. The admission test: a fact
goes in the table if it cannot be computed from data the server already has (where to stand, kill
order, which add to ignore), and into a rule if it can (aggro radius, what is being cast). Read
the vocabulary in `docs/bot-raid-encounter-awareness.md`, "The dungeon tactics table", and the
existing raid entries for Molten Core and Onyxia before adding a field -- most of what a boss
needs already has a field: `focusFirst`, `ignoreEntries`, add holds (`DungeonAddHold`),
`groundHazardSpellIds`, `spreadAuras`, `pulseAuras`, boss rings, `DungeonBossFormation` (spots,
rear angles, waypoints, staging, the re-pull), resist gear wants, tremor totem, interrupt and heal
watch, lockouts, frontal cones, trap fields.

**Then code only where the table cannot say it.** Prefer extending an existing mechanism over a
boss-specific branch. Every new behaviour:
- consumes the table through the existing virtual hooks, so an instance without the entry behaves
  as before;
- writes a `tactic` line to the bot log when it changes what a bot does, with the fields that would
  explain a failure (the first pull has to be diagnosable from `~/cdb` alone);
- carries a comment saying which encounter forced it and what failed without it, in the style of
  the code around it.

**Per-mechanic completion checks** (each one has cost a raid):
- Every **debuff**: which class removes it, and does the filter that gates the removal accept it
  (`IsWorthDispelling` rejected Lucifron's Curse while every mage had Remove Lesser Curse).
- Every **floor effect**: which object type carries it and does the hazard scan see that type.
- Every **add**: kill, hold, crowd-control or ignore, who does it, and what happens when it dies
  (the fourth Majordomo Elite's death made every sheeped Healer immune at once and the
  Elites-first order wiped the raid).
- Every **position** (formation spots, staging, rez and teleport points): probed with
  `.harness ground <char> x y x y 1 <probeZ>`, `liquid=0`, and pathable with `.harness path`.
  A path endpoint can sit on lava.
- Every **pull**: how the raid gets into position without pulling early (aggro radius against the
  wait spots), and how the encounter is re-pulled after a wipe.
- Every **cooldown or consumable** the strategy depends on: is it in the bots' bags, and does a
  bot use it (`raidguild` consumables, Demonic Runes, potions, resist potions).

Commands the user types belong in `RaidGuildCommands.cpp` only if the fight needs a staged start
(`.raidguild start <boss>` exists for Ragnaros and Shazzrah). Wide headers are batched (CLAUDE.md).

## Phase 4: review to the first-pull bar

Do not ask to deploy until all of these hold. State each in the final report.

1. **Every mechanics-table row has a bot response**, pointing at a file and function, or an
   explicit "accepted: costs X healing, within budget".
2. **The budgets close** with margin: healing and mana over the 90th-percentile Era fight length,
   threat references per target, damage against any timer.
3. **A timeline walk.** Write out the fight second by second for the first two cycles of every
   timer and each phase change, against what each role's bots will do at that moment, from the
   code, not from intent. Most first-pull failures are an interaction (a fear during a move, an add
   arriving during a reset), and only a timeline shows them.
4. **An independent review.** Start a fresh agent with the dossier, the diff and the script, and
   no conclusions. Ask it to find how the raid wipes, ranked by likelihood. Fix what it finds that
   holds up, and say what was rejected and why. Repeat after any substantial change.
5. **It builds** on the Pi (`make -j4 mangosd`), and the change is committed and pushed.
6. **The guide is written**: `docs/guide/raiding.md` gets the boss's section (what to type, what the
   bots do, what to watch for), in the voice of the sections around it.
7. **Residual risks are named**, each with what would show it in the first pull's data.

If any item cannot be met (a budget does not close with this roster's gear), say so plainly and say
what would close it (gear, consumables, a different composition), rather than presenting a plan
that needs luck.

## Phase 5: deploy, pull, learn

- Ask before restarting. Then deploy per CLAUDE.md (md5 of built and installed equal, SOAP bound,
  `NRestarts`, `.server info`). Do not revive or move bots after a restart unless asked.
- Give the user a pre-pull checklist: consumables, `.raidguild status ready`, resist sets, the
  start command, who pulls.
- **After the pull, query the combat database first**, never `Server.log`: `~/cdb fights`, damage
  taken by spell, deaths with killing blows and positions, `fightsum` per bot, `tactic` lines,
  `~/cdb flags` and `why <bot>`. Compare against the Era fights in the same SQL.
- A wipe gets a root cause before any change, in one paragraph with numbers. Fixes go back through
  Phase 4's bar, scaled to the change.
- On a kill, record in the dossier: length, deaths, damage taken by source against Era, what
  worked, and what to watch next time.

## Where things live

| What | Where |
|---|---|
| Dossiers | `docs/encounters/<boss-slug>.md` |
| Tactics table | `src/game/PlayerBots/DungeonTactics.{h,cpp}` |
| Bot behaviour | `src/game/PlayerBots/PartyBotAI.cpp`, `CombatBotBaseAI.cpp`; map with `docs/bot-update-loop.md` and `python3 contrib/tools/botloop.py` |
| Staged starts, resist sets, give | `src/game/Commands/RaidGuildCommands.cpp` |
| Earlier audits, worked examples | `docs/molten-core-server-audit.md`, `docs/onyxia-server-audit.md`, `docs/mc-audit/` |
| Encounter-awareness plan and table vocabulary | `docs/bot-raid-encounter-awareness.md` |
| Harness commands (ground, path, enemy, dynobj) | `contrib/harness/README.md` |
| Combat databases | `contrib/combatlog/README.md` (server, `~/cdb`), `contrib/wcl/wcldb.py` (Era) |
| Player-facing guide | `docs/guide/raiding.md`, `docs/guide/raid-guild.md` |
