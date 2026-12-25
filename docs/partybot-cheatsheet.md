# `.partybot` cheat sheet

Commands for the party bots. All of them require `SEC_ADMINISTRATOR` and are typed into chat like
any other GM command. The long form, with what the bots do on their own, is
[the party bots guide](guide/party-bots.md).

## The targeting rule that governs almost everything

Most of these commands read your current selection to decide their scope:

- **A bot selected** → the command applies to that bot alone.
- **Nothing selected, or yourself selected** → the command applies to every bot in your party.

`setrole`, `unequip` and `remove` are the exceptions: they always require a selected bot.
`attackstart`, `attackstop`, `pull`, `aoe` and `usegobject` read your selection as the
*subject* of the order (the mob or object), not as the bot to order.

## Spawning and removing

| Command | What it does |
| --- | --- |
| `.partybot add <class>` | Spawns a bot of that class at your level, in your party |
| `.partybot add <role>` | Spawns a random class suited to the role |
| `.partybot add <class> <role>` | Spawns that class in that role, e.g. `.partybot add shaman healer` |
| `.partybot add <class\|role> <level>` | Spawns at a specific level (GM accounts, or `PartyBot.SkipChecks = 1`) |
| `.partybot add <class\|role> <level> <spec>` | Forces a talent spec by name or entry |

The role argument accepts `tank`, `healer` (or `heal`), `meleedps` (or `melee`), `rangedps` (or
`ranged`, `caster`), and `dps`, which resolves to melee or ranged from the class. A class that
cannot fill the role is refused rather than spawned wrong, so `.partybot add mage healer` is an
error rather than a mage that never heals.

Role decides three separate things, and only two of them work at every level:

- **The AI**, always. The rotation, target selection and positioning all follow the role.
- **Gearing**, always. Stat weights are chosen from the class and role together.
- **Talents**, only where a template exists for that class, role and level. See below.
| `.partybot clone` | Spawns a bot copying the selected player's race and class |
| `.partybot load <name>` | Loads an existing character from the database as a bot |
| `.partybot remove` | Removes the selected bot |
| `.partybot removeall` | Removes every party bot in your group |
| `.partybot wipe` | Kills every living bot in your group on the spot |

Classes: `warrior`, `paladin` (Alliance only), `hunter`, `rogue`, `priest`, `shaman`
(Horde only), `mage`, `warlock`, `druid`.

Roles: `tank` (always a warrior), `healer` (random from priest, druid, and shaman or
paladin by faction), `dps` (random from warrior, hunter, rogue, mage, warlock).

The spec argument exists because a role can't express which of two builds sharing it you
want — `.partybot add mage fire-pve` is the only way to insist on one.

## The talent gap below level 60

`player_premade_spell_template` holds the talent builds, and **every template below level 60 is a
damage build**. There are twink specs at 19, 29, 39 and 49, and all of them are dps; no class has a
tank or healer template below 60.

This cannot be worked around by reaching for the level 60 build, because
`ApplyPremadeSpecTemplateToPlayer` drags a character *up* to an unordered template's level: giving a
level 20 bot the level 60 resto build would make it a level 60 bot.

So a low level bot asked for tank or healer gets the AI and the gearing it asked for, and somebody
else's talents. The mismatch is written to the server log when it happens, naming the class, the
level, the role wanted and the template used, rather than being left to be discovered from a fight
going badly. Closing it is data work: author the missing rows in
`player_premade_spell_template` and `player_premade_spell`.

## Roles

```
.partybot setrole tank | dps | meleedps | rangedps | healer
```

Requires a selected bot. `dps` picks melee or ranged automatically from the bot's class.
Changing role rebuilds the bot's spell data, so it takes effect immediately.

## Combat orders

| Command | What it does |
| --- | --- |
| `.partybot attackstart` | All bots attack your selected target |
| `.partybot attackstop` | Bots attacking your selected target stop, and their pets with them |
| `.partybot pull [bot]` | One bot pulls your target back to you; the rest hold until it arrives |
| `.partybot setpuller [bot\|none]` | Sets the bot that does every pull from now on |
| `.partybot hold` | Every bot holds where it stands |
| `.partybot release` | Ends a hold and any pull in progress |
| `.partybot aoe` | Bots use area damage centred on your selected target |
| `.partybot caststart` | Allows spellcasting again |
| `.partybot caststop` | Forbids spellcasting and interrupts anything in progress |

`pull` is the command for controlled pulls: the puller (named, set with `setpuller`, or chosen from
the tanks) brings the mob to you while everyone else holds.

## Target marks

```
.partybot focusmark <mark>     # bots prioritise this mark as a kill target
.partybot ccmark <mark>        # bots crowd-control this mark instead of killing it
.partybot clearmarks           # forget all mark assignments
```

Valid marks: `star`, `circle`, `diamond`, `triangle`, `moon`, `square`, `cross`, `skull`.

Marks accumulate — calling `focusmark` twice with different marks gives a kill order of
both, in the order you assigned them. `clearmarks` wipes focus and crowd-control
assignments together.

**Marks do not initiate combat.** A bot only consults its focus marks once it is already
in combat, or once the party leader has a target it is engaged with. Marking a skull on a
fresh pack and waiting will do nothing on its own — that is what `pull` and `attackstart`
are for. This is the usual reason a tank bot appears to work on the first pull and then
ignore every pull afterwards.

Raid icons themselves are set by the client, not by these commands. A macro per icon is
the practical way:

```
/script SetRaidTarget("target", 8)   -- skull
/script SetRaidTarget("target", 7)   -- cross
/script SetRaidTarget("target", 6)   -- square
/script SetRaidTarget("target", 5)   -- moon
/script SetRaidTarget("target", 4)   -- triangle
/script SetRaidTarget("target", 3)   -- diamond
/script SetRaidTarget("target", 2)   -- circle
/script SetRaidTarget("target", 1)   -- star
```

## Movement and utility

| Command | What it does |
| --- | --- |
| `.partybot cometome` | Bots move to your position |
| `.partybot usegobject` | Bots interact with your selected game object (in range only) |
| `.partybot pause [ms] [all]` | Freezes the selected bot, or every bot with `all`; defaults to 5 minutes |
| `.partybot unpause [all]` | Resumes the selected bot, or every bot with `all` |
| `.partybot unequip <item link>` | Destroys an item on the selected bot |

`unequip` takes an item link or ID and destroys the item outright rather than moving it to
a bag, which is how you get a bot to stop using a piece of gear you don't want it in.

## Durations are milliseconds, not seconds

`pause` takes its argument in **milliseconds**, while the confirmation
message they print divides by 1000 and calls the result "seconds". The message is only
accurate for the defaults:

- `.partybot pause` → 5 minutes, reported as "300 seconds". Correct.
- `.partybot pause 30` → 30 **milliseconds**, reported as "0 seconds". Almost certainly
  not what was intended.
- `.partybot pause 30000` → 30 seconds. This is the form to use.

## Gearing configuration

Bots gear themselves from random items when they spawn. These keys live in `mangosd.conf`; the
value shown is what `mangosd.conf.dist.in` ships, and the fallback is what the code uses when the
key is missing.

| Key | Shipped | Fallback | Meaning |
| --- | --- | --- | --- |
| `PartyBot.AutoEquip` | `1` | `1` | Gear bots automatically on spawn |
| `PartyBot.RandomGearLevelDifference` | `10` | `5` | How far *below* the bot's level items may be |
| `PartyBot.RandomGearRareRampStartLevel` | not listed | `35` | Blues begin appearing at this level |
| `PartyBot.RandomGearRareMaxChance` | not listed | `20` | Blue chance at max level, in percent |

Epics and greys are excluded while levelling. If no item exists at the quality rolled for a slot,
the selection falls back down a quality band rather than leaving the slot empty.

Other keys:

| Key | Shipped | Fallback | Meaning |
| --- | --- | --- | --- |
| `PartyBot.MaxBots` | `0` | `0` | Cap on simultaneous party bots; `0` is unlimited |
| `PartyBot.SkipChecks` | `0` | `0` | Bypass the level and party checks on `add` |
| `PartyBot.AutoRevive` | `1` | `0` | Whether dead bots come back on their own |
| `PartyBot.DeathRecoveryTimeout` | `60` | `60` | Seconds a dead bot waits for a resurrection before releasing, then as a ghost before the spirit healer |
| `PartyBot.LootCorpsesWithPlayers` | `0` | `0` | Bots empty corpses even with a real player in the group (bot-only groups always do) |
| `PartyBot.CombatLog` | `0` | `0` | Writes the `[BotCombat]` decision lines to the server log |
| `PlayerBot.AllowSaving` | `0` | `0` | **Set to 1 for the raid guild**: at 0 bots never save |
