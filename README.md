# VMaNGOS with raid bots

A fork of [VMaNGOS](https://github.com/vmangos/core) for playing vanilla WoW's dungeons and raids
with a guild of bots. One player leads, and up to thirty nine party bots fill the raid: real
characters that are saved, level, gear up from what they loot, and know what the bosses do.

VMaNGOS aims to recreate the game exactly, patch by patch. This fork keeps that engine and
follows it closely, and builds something on top that VMaNGOS does not set out to be: a server
where one person can clear Molten Core.

**Status:** developed and played on one server, a Raspberry Pi 5 running the 1.12.1 client
(patch 1.12). Molten Core and Onyxia are cleared with a full bot raid. Everything else is less
tested, and only the 1.12.1 client is tested at all. Expect rough edges.

## What this fork adds

- **Party bot AI, rebuilt for raids.** Tanks hold aggro and position bosses; healers triage
  and manage mana; ranged keep standoff distances; everyone handles interrupts, dispels,
  curses, fears and ground effects. `src/game/PlayerBots/`.
- **Encounter tactics.** Per-boss and per-instance rules in `DungeonTactics.cpp` covering all
  of Molten Core and Onyxia (positioning, add handling, banishes, resistance gear, phases),
  plus rules for several five-man and ten-man instances. Written from the boss scripts, the
  world database and Classic combat logs, not from guides.
- **A persistent raid guild.** `.raidguild` provisions a roster of saved bot characters, seats
  them in raid groups, summons and dismisses them, resurrects them, and runs boss starts.
  They roll on loot by need, wear what they win, and keep it.
- **Gear evaluation.** Per-spec stat weights, set bonuses, caps and resistance sets, so a bot
  knows which item is an upgrade and the main tank does not take a dagger.
- **Combat event log.** mangosd can write every cast, hit, heal, aura and death to a file,
  which `contrib/combatlog` loads into SQLite in the same schema as a WarcraftLogs import
  (`contrib/wcl`). A wipe on this server can be compared line by line with Classic logs.
- **Encounter corrections.** Molten Core and Onyxia timers, abilities and spawns checked against
  Classic Era logs. The evidence is in `docs/molten-core-server-audit.md`,
  `docs/onyxia-server-audit.md` and `docs/mc-audit/`.
- **Tools:**
  - `contrib/harness`: a SOAP-driven test harness that runs bots through instances.
  - `contrib/admin`: a LAN-only web admin panel.
  - `contrib/addons`: 1.12 client addons for building parties and raids and editing the guild.
  - `contrib/auctionhouse`: a simulated auction house market.

## House rules

Some world database migrations here change the game on purpose, because this realm is one
player and a raid of bots. They are not accurate to 1.12, and they apply when you run
`sql/migrations`:

| Change | Migration |
|---|---|
| Head of Onyxia turn-ins are repeatable | `20261224000000_world.sql` |
| Eternal Quintessence (Douse Rune) has a five minute cooldown, not an hour | `20261224010000_world.sql` |
| Argent Dawn reputation raised: kills, repeatable turn-ins, Scourgestones and Valor Tokens | `20261011120000`, `20261011130000`, `20261119030000`, `20261205084019` |
| General Drakkisath has a frontal Flame Breath | `20261127201100_world.sql` |
| Moderators can spawn and control party bots | `20261001024500_world.sql` |

Most config options the fork adds are off by default: `CombatEventLog.*`, `Harness.Enable`,
`Rest.AlwaysFull` and the auction house market (`AHBot.Market.*`). Two are on, and differ from
VMaNGOS:

- `PlayerSave.ProgressDelay` saves character progress (quests, experience) within 30 seconds rather
  than at the next 15 minute save.
- `PartyBot.AutoRevive` brings dead bots back after `PartyBot.DeathRecoveryTimeout`.

See `src/mangosd/mangosd.conf.dist.in` for all of them.

## Getting started

Building and installing work exactly as in VMaNGOS, so follow the
[VMaNGOS wiki](https://github.com/vmangos/wiki). Start from the VMaNGOS database dump, then apply
everything in `sql/migrations`, which includes this fork's migrations. There are no prebuilt
releases of this fork.

Then, in game, on a GM account:

- `docs/partybot-cheatsheet.md`: spawning and commanding party bots.
- `docs/persistent-bot-raid-guild.md`: the raid guild, its roster, loot and gear.
- `docs/bot-raid-encounter-awareness.md`: how the bots understand encounters, and what is left.
- `docs/bot-update-loop.md`: how a bot decides what to do each tick, for anyone changing it.

## Relationship to VMaNGOS

This is VMaNGOS plus the work above. VMaNGOS's development branch is merged in regularly (most
recently on 2026-12-25), so engine and content fixes arrive here too.

- **Report bugs** in bots, raid guild commands, tactics, the tools or the house rules **here**.
- Bugs that also happen on an unmodified VMaNGOS server belong
  [upstream](https://github.com/vmangos/core/issues). Please don't send this fork's bot or
  tooling bugs to the VMaNGOS tracker or Discord.
- Fixes here that apply to VMaNGOS itself are offered upstream as small, separate pull requests
  with evidence, the way VMaNGOS asks for them.

## How it was made

Most of this fork's code was written with AI coding assistants (Claude and Cursor) and directed,
tested and played by one person. Commits say so in their trailers. Changes are tried on a
running server, usually with a fight or a harness run behind them, and judged against the combat
logs in the tooling above.

## License

GPL-2.0, the same as VMaNGOS; see `LICENSE`. The code this fork is built from belongs to the
VMaNGOS contributors and the projects VMaNGOS continues (Elysium, Light's Hope, and the MaNGOS
family before them).
World of Warcraft is a trademark of Blizzard Entertainment; this project is not affiliated with
Blizzard, and you need your own game client.
