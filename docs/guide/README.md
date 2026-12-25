# User guide

How to set up this fork and use what it adds: party bots, the raid guild, the client addons, and
the tools for reading fights. Start with installing, then read party bots and the raid guild; the
raiding walkthrough ties them together.

| Guide | What it covers |
|---|---|
| [Installing](installing.md) | Building, the database and its migrations, the optional house rules, and every config option the fork adds |
| [Party bots](party-bots.md) | Spawning bots and giving them orders: roles, pulls, marks, following, mounting, looting, death |
| [The raid guild](raid-guild.md) | The persistent roster of saved bot characters, and the full `.raidguild` command reference |
| [Raiding](raiding.md) | A raid night from start to finish, with Molten Core and Onyxia as the worked examples, plus five-man dungeons |
| [Addons](addons.md) | GuildManager, RaidBuilder, PartyBuilder and ItemFinder for the 1.12.1 client |
| [Tools](tools.md) | The combat event log and its queries, WarcraftLogs comparison, the admin panel, the auction house market and the test harness |

Quick references:

- [`.partybot` cheat sheet](../partybot-cheatsheet.md): every party bot command on one page.
- [House rules](../../sql/house-rules/README.md): the optional database changes for a one-player raid realm.

For developers changing the bots, the design documents sit beside this folder:
[bot update loop](../bot-update-loop.md), [encounter awareness](../bot-raid-encounter-awareness.md),
[raid guild design](../persistent-bot-raid-guild.md), the [test harness](../../contrib/harness/README.md),
and [CONTRIBUTING](../../CONTRIBUTING.md).
