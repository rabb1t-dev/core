# Party bots: the complete guide

This guide covers `.partybot`, the commands that put bot companions in your group and tell them
what to do, and the behaviour you can rely on once they are there. It is the long form of
[`docs/partybot-cheatsheet.md`](../partybot-cheatsheet.md); where the two disagree, this guide was
checked against the code more recently.

For a saved roster of up to thirty nine bot characters that level, keep their loot and fill a
raid, see [`raid-guild.md`](raid-guild.md). For running Molten Core, Onyxia and the dungeons with
bots, see [`raiding.md`](raiding.md). Everything here applies to raid guild members too: once a
roster member is summoned, it is a party bot like any other.

## Before you start

- **Account level.** Every `.partybot` command needs an Administrator account (GM level 3) by
  default. The optional house rule `sql/house-rules/20261001024500_world.sql` lowers most of them to
  Moderator; see [`sql/house-rules/README.md`](../../sql/house-rules/README.md).
- **Where to type.** Commands go in the chat box like any other GM command, starting with a dot.
- **Your selection matters.** Most commands read what you have targeted. The next section explains
  the rule, and the command tables say what the selection means for each command.
- **Durations are milliseconds.** Wherever a command takes a time, `30000` is thirty seconds.

## The targeting rule

Your current target decides who a command is for, or what it is about.

**Commands that act on bots** (`caststart`, `caststop`, `focusmark`, `ccmark`, `clearmarks`,
`cometome`, `usegobject`):

- **A bot selected:** the command applies to that bot only.
- **Nothing selected, or yourself selected:** the command applies to every bot in your group.

**Commands that need one bot** (`setrole`, `remove`, `unequip`, and `pause`/`unpause` without
`all`): select the bot first. With nothing selected the command reads you as the target and
replies "Target is not a party bot."

**Commands about an enemy** (`attackstart`, `attackstop`, `pull`, `aoe`): your selection is the
*mob*, not a bot. The order always goes to the whole group.

**Commands that ignore your selection** (`add`, `load`, `removeall`, `wipe`, `hold`, `release`):
these always act on the whole group, or need no target.

**Two that use a name instead:** `pull` and `setpuller` take a bot's name, because your selection
is already spoken for by the mob. `setpuller` also accepts a selected bot.

| Command | What your selection means |
| --- | --- |
| `add` | Ignored |
| `clone` | The player to copy (required) |
| `load` | Ignored; takes a character name |
| `setrole`, `remove`, `unequip` | The bot to change (required) |
| `removeall`, `wipe`, `hold`, `release` | Ignored; every bot in the group |
| `attackstart`, `pull`, `aoe` | The enemy (required) |
| `attackstop` | The enemy; only bots attacking it stop |
| `setpuller` | A bot to make the puller, if no name is given |
| `caststart`, `caststop`, `focusmark`, `ccmark`, `clearmarks`, `cometome` | One bot, or nothing/yourself for all |
| `usegobject` | One bot, or nothing/yourself for all; the object is chosen separately |
| `pause`, `unpause` | One bot; add `all` for every bot |

## Spawning bots

### `.partybot add`

To add a bot, type `.partybot add` followed by a class or a role.

```
.partybot add priest
.partybot add healer
.partybot add shaman healer
.partybot add mage 60 fire-pve
```

The bot appears next to you, joins your group (one is made if you have none), and is promoted to a
raid when the party fills. It is a new character made for the occasion: it does not belong to the
raid guild roster and, with the default settings, nothing about it is saved when you remove it.

The full form is:

```
.partybot add <class | role> [role] [level] [spec]
```

| Argument | Values | Notes |
| --- | --- | --- |
| class | `warrior`, `paladin`, `hunter`, `rogue`, `priest`, `shaman`, `mage`, `warlock`, `druid` | `paladin` only for Alliance, `shaman` only for Horde |
| role on its own | `tank`, `healer`, `dps` | `tank` is always a warrior. `healer` picks priest, druid, and paladin or shaman by faction. `dps` picks warrior, hunter, rogue, mage or warlock |
| role after a class | `tank`, `healer` or `heal`, `meleedps` or `melee`, `rangedps` or `ranged` or `caster`, `dps` | `dps` resolves to melee or ranged from the class |
| level | a number | Defaults to your level. Accepted from GM accounts, or from anyone when `PartyBot.SkipChecks = 1` |
| spec | a talent template name or entry | Only needed to choose between two builds that share a role |

A class that cannot do the role is refused rather than spawned wrong:
`.partybot add mage healer` replies "That class cannot fill the mage role" and spawns nothing.

**Why give a role after a class.** Without it, the role is guessed from the bot's talents, and the
low level talent templates are all damage builds, so a shaman would arrive as enhancement rather
than as a healer. Naming the role sets the bot's AI and its gear choices.

**The talent gap below 60.** Every talent template below level 60 is a damage build. A low level
tank or healer gets the tank or healer AI and gear, but somebody else's talents. The server log
names the mismatch when it happens. At 60 every role has a template.

**Gear.** A bot made with `add` dresses itself according to `PartyBot.AutoEquip` (see
[Configuration](#configuration)), enchants what it wears, and arrives with potions, elixirs and
scrolls for its level in its bags.

**Where it appears.** The spawn point is chosen so the bot does not land inside a mob's aggro
radius: rings at five, seven and nine yards around you are tried before it gives up and uses the
first spot. This is why a bot sometimes appears a few yards further away than you expect.

**Limits.** `add`, `clone` and `load` are refused while you are on a flight path or in a
battleground, when the group already has forty members, when the instance you are in is at its
player cap, and when `PartyBot.MaxBots` is reached. Accounts below GM level are also refused while
dead, in combat or inside an instance, unless `PartyBot.SkipChecks = 1`.

### `.partybot clone`

To make a bot of the same race and class as another player, select that player and type:

```
.partybot clone
```

The bot is made at your level and its role is worked out from its talents. The player must be on
your faction. Accounts below GM level cannot clone someone who is dead, in combat, or more than ten
levels above them.

### `.partybot load`

To bring an existing character into your group as a bot, type its name:

```
.partybot load Brannoc
```

The character keeps its own gear and level; nothing is re-equipped. It must not already be online.
Its progress is written back when you remove it only if `PlayerBot.AllowSaving = 1`. For bots you
want to keep and grow, use the raid guild instead ([`raid-guild.md`](raid-guild.md)).

<!-- screenshot: ![A party of four bots joining, with the chat replies from .partybot add](images/partybot-add-party.png) -->
## Removing bots

| Command | What it does | Example |
| --- | --- | --- |
| `.partybot remove` | Removes the selected bot | Select the bot, then `.partybot remove` |
| `.partybot removeall` | Removes every party bot in your group | `.partybot removeall` |
| `.partybot wipe` | Kills every living bot in your group on the spot | `.partybot wipe` |

A bot that is removed while dead is revived first, so it leaves no permanent corpse.

`wipe` is for a fight you have already lost. Left alone, bots fight to the last one, which is the
slow way to the same result. `wipe` also cancels any soulstone or Reincarnation the deaths would
offer, since standing up inside a lost fight helps nobody. The bots then recover the way they do
from any wipe (see [Death and recovery](#death-and-recovery)). `wipe` needs an Administrator
account even with the house rule applied.

## Roles

A bot has one of four roles: tank, healer, melee damage, ranged damage. The role decides its
rotation, what it targets, where it stands and which gear it prefers.

To change a bot's role, select it and type:

```
.partybot setrole tank
.partybot setrole healer
.partybot setrole dps
.partybot setrole meleedps
.partybot setrole rangedps
```

`dps` picks melee or ranged from the class. The change takes effect at once. It does not change the
bot's talents or gear.

**The main tank.** When a group has more than one tank, the bots agree on one main tank: the
living tank on your map with the lowest character id, which in practice is the one created first.
The others are off-tanks. Every bot works this out on its own and they always agree, so nobody has
to be told. If the main tank dies, the next one takes over.

## Combat orders

| Command | What it does | Example |
| --- | --- | --- |
| `.partybot attackstart` | Every bot attacks your target | Target a mob, `.partybot attackstart` |
| `.partybot attackstop` | Bots attacking your target stop, and their pets with them | Target the mob, `.partybot attackstop` |
| `.partybot pull [bot]` | One bot pulls your target back to you; the rest hold until it arrives | `.partybot pull`, `.partybot pull Grav` |
| `.partybot setpuller [bot \| none]` | Sets the bot that does every pull from now on | `.partybot setpuller Grav` |
| `.partybot hold` | Every bot holds where it stands | `.partybot hold` |
| `.partybot release` | Ends a hold and any pull in progress | `.partybot release` |
| `.partybot aoe` | Each bot casts one area spell at your target, if it has one in range | Target the pack's centre mob, `.partybot aoe` |
| `.partybot caststop` | Bots stop starting new spells | `.partybot caststop` |
| `.partybot caststart` | Bots may cast again | `.partybot caststart` |

### Attacking

To send the group in, target the mob and type `.partybot attackstart`. Every bot attacks it, and
it stays the group's kill target until it dies or you stop it. An attack order outranks a hold or a
pull: both are cancelled for that bot.

Two exceptions keep a fight together. A tank holding a boss the instance wants held stays on it,
and a tank holding an add stays on its add while another tank takes the ordered mob. The damage
dealers go where you said.

Some bosses get a planned opening instead of a plain charge; `attackstart` on Garr in Molten Core
is one. Some refuse: `attackstart` on Baron Geddon while he is within 80 yards of Shazzrah replies
"Not pulling ... wait until it is at least 80 yards away", because the raid gathered on one would
pull both. See [`raiding.md`](raiding.md).

To call it off, target the mob and type `.partybot attackstop`. Only bots currently attacking that
mob stop. They drop the standing order too, so they do not walk straight back in on the next tick.

### Pulling

To pull a pack to the group rather than charging it, target a mob and type:

```
.partybot pull
```

One bot, the puller, goes to shooting range, opens on the mob and comes back to where you were
standing when you gave the order. Every other bot holds where it stands until the mob reaches
them, then fights. The reply tells you who is pulling and how many are holding:

```
Grav is pulling Molten Giant (at range); 38 other party bots are holding until it arrives.
```

The puller is chosen in this order:

1. A bot named in the command: `.partybot pull Grav`. This is a one-off and does not change the
   standing choice.
2. The bot set with `setpuller`, if it is alive. If it is dead, the pull goes to somebody else and
   the choice is kept for when it comes back.
3. Otherwise the best available: a tank with a gun, bow or crossbow (the main tank first), then a
   hunter, then anyone with something to shoot (a wand counts), then a tank with nothing to shoot.

A puller with no ranged weapon has to walk up and hit the mob. The command says so, because a bow or
gun with ammo is one item away. If the puller is out of range, the reply tells you how many yards
it has to walk first.

`pull` no longer takes a duration. The group waits until the mob arrives, however long that takes.
Typing a number gets a reminder rather than a pull.

To set a standing puller, type `.partybot setpuller Grav`, or select the bot and type
`.partybot setpuller`. To go back to automatic choice, type `.partybot setpuller none` (`clear`,
`off` and `auto` also work). With no name and no bot selected, it tells you who the puller is.

<!-- screenshot: ![A tank bot shooting a mob while the rest of the party holds behind the player](images/partybot-pull-hold.png) -->
### Holding

To make the group wait, type `.partybot hold`. Every bot stops where it stands and stays there,
spread out as it was rather than piling onto you. A held bot still heals, still casts at whatever is
already in range, and fights whatever reaches it. It does not close on a mob or follow you.

Use it when you want to pull yourself and keep the group from running out to meet the mob. Type
`.partybot release` to let them go. `release` also abandons a pull in progress, so one command undoes
any hold.

Holding is not pausing: a paused bot does nothing at all (see [Pause](#pause-and-unpause)).

### Area damage

`.partybot aoe` is a one-off, not a mode. Each bot looks through its spells for a harmful area spell
that reaches your target, interrupts a single-target cast if it has to, and casts it once. Bots
that have no such spell in range do nothing.

Bots already use area spells on their own where it suits the fight. Molten Core's Flame Imps and
Core Hound packs, for instance, are treated as area targets.

### Stopping spellcasting

`.partybot caststop` forbids bots from starting new spells; `.partybot caststart` allows them again.
With one bot selected, only that bot changes, and its current cast is interrupted. With nothing,
yourself or a mob selected, every bot in your group changes and every current cast is interrupted.

## Target marks

Marks let you set kill order and crowd control by raid icon.

```
.partybot focusmark skull       # bots kill this mark first
.partybot focusmark cross       # then this one
.partybot ccmark moon           # bots crowd-control this mark instead of killing it
.partybot clearmarks            # forget every mark assignment
```

Valid marks: `star`, `circle`, `diamond`, `triangle`, `moon`, `square`, `cross`, `skull`.

- Marks add up. Two `focusmark` commands give a kill order of both, in the order you gave them.
- `clearmarks` clears focus and crowd-control marks together.
- With a bot selected, the command applies to that bot only.
- Marks set priorities in a fight; they do not start one. Marking a fresh pack and waiting does
  nothing. Use `pull` or `attackstart` to begin.

The `.partybot` commands do not place icons. Place them from the client, for example with a macro
per icon:

```
/script SetRaidTarget("target", 8)   -- skull
/script SetRaidTarget("target", 7)   -- cross
/script SetRaidTarget("target", 5)   -- moon
```

## Movement and utility

| Command | What it does | Example |
| --- | --- | --- |
| `.partybot cometome` | Bots come to you, dropping every standing order | `.partybot cometome` |
| `.partybot usegobject` | Bots within 5 yards of the selected object use it | `.gobject select`, then `.partybot usegobject` |
| `.partybot pause [ms] [all]` | Freezes a bot, or every bot with `all`; default 5 minutes | `.partybot pause 30000 all` |
| `.partybot unpause [all]` | Unfreezes a bot, or every bot with `all` | `.partybot unpause all` |
| `.partybot unequip <item link>` | Destroys every copy of that item on the selected bot | Select the bot, `.partybot unequip [Shield]` |

### Come to me

`.partybot cometome` is the reset button. Every bot that is alive, on your map and able to move:

- stops attacking (and stops its pet),
- stands up if it was sitting,
- **drops every standing order**: the group's attack order, any hold or pull, a boss opener, and a
  boss formation order such as `.raidguild start ragnaros`,
- walks to you, round anything in the way if it can, straight through if it cannot.

On arrival it falls back into its place behind you. Use it to break off a fight that is going
wrong, to collect a group that has strayed, or to clear an order that outlived a wipe.

If you used it after `.raidguild start ragnaros`, give that command again: `cometome` also turns off
the automatic Ragnaros plan until the next start.

### Using objects

`usegobject` acts on a game object you have selected with `.gobject select` (the nearest object
within 10 yards of you). Every bot within 5 yards of it uses it, or only the selected bot.

You often do not need it. When you click certain objects yourself, nearby bots follow your lead:

- **Buff shrines and buttons** whose effect is a spell other than a teleport: every bot within 20
  yards uses it too, so the whole group gets the buff. Chests and teleporters are never copied.
- **Summoning rituals with no owner**, such as the Blackrock Altar that starts Pyroguard
  Emberseer: the nearest bots within 30 yards join until the ritual has enough participants.

### Pause and unpause

`.partybot pause` stops a bot's AI completely: it does not move, heal, fight back or notice it is
being attacked. Its pet is called off too. This is for parking bots, not for waiting out a pull
(use `hold` for that).

```
.partybot pause                 # the selected bot, for 5 minutes
.partybot pause 30000           # the selected bot, for 30 seconds
.partybot pause all             # every bot, for 5 minutes
.partybot pause 60000 all       # every bot, for 60 seconds
.partybot unpause all           # every bot, now
```

The time and `all` can go in either order. The time is in milliseconds:
`.partybot pause 30` is 30 milliseconds, which the reply rounds to "0 seconds".

### Taking an item off a bot

To stop a bot using an item, select the bot and shift-click the item into the command:

```
.partybot unequip [Fire Resistant Shield]
```

This **destroys** every copy of the item the bot carries, worn or in its bags. It does not move the
item to a bag. To move items between characters without losing them, use `.raidguild give` (see
[`raid-guild.md`](raid-guild.md)).

## What bots do on their own

### Following and formation

Out of combat, bots follow you in a loose formation behind you. Each bot's place comes from its
character id, so it is stable: the same bot is in the same place every time, and no two pick the
same spot.

- Melee and tanks trail about 4 yards behind, on the inner lanes.
- Healers trail about 8 yards behind and ranged about 9, on the outer lanes.
- Bots spread across the back rather than walking beside or ahead of you, so they do not drag a
  second aggro radius along a corridor wall.
- A place that would put a bot inside a mob's aggro radius is pulled in closer behind you until it
  is safe.

In combat each bot takes up the position its role and the fight call for.

<!-- screenshot: ![A party trailing the player in formation through open ground](images/party-follow-formation.png) -->
### Catching up: the leash

A bot that falls behind is teleported to you, but not straight away. Out of combat (and not in a
duel), a bot is fetched:

- **after 10 seconds more than 100 yards away without gaining 5 yards on you**,
- **at once if it is more than 250 yards away**, or
- **at once if it is on another map**, for example when you zone into an instance.

A bot that is far behind but still closing keeps walking. The wait exists because a raid strung out
behind you in Molten Core, walking round lava you jumped, used to be fetched onto you one bot after
another every few seconds.

A bot in combat is never fetched. It is also fetched before it sits down to drink, so a straggler
catches up first and then rests with everyone else.

### Mounting

When you mount, every bot out of combat with no target mounts too: its own race's (or class's)
mount, at your speed, falling back to your mount spell where its own will not work. When you
dismount, they dismount.

While you ride:

- **Mounted bots ignore attackers.** You cannot fight from the saddle, so riding is travel. A bot
  that is hit drops its target, calls off its pet, stays mounted and keeps its place behind you.
  One knocked off its mount (dazed) gets back on. When you dismount, normal fighting resumes.
- **Mounted bots walk on water.** A bot cannot jump a pond the way you do, and swimming would
  dismount it, so while you and it are both mounted it walks across the surface. If you swim out
  into a lake yourself (and are dismounted doing it), they follow you into the water as normal.

A `pull` or `hold` still overrides all of this.

<!-- screenshot: ![Mounted bots crossing a pond on the water's surface behind a mounted player](images/mounted-party-water-walk.png) -->
### Eating and drinking

Out of combat, a bot below full health eats and a mana user below full mana drinks, until both are
full. It uses a free conjured meal, so it needs no food or water in its bags. The moment anyone in
the group enters combat, every bot stands up, whatever is left on its bar.

Give bots time to drink between pulls. A group that walks from one pack into the next on no mana
loses fights it wins rested.

Out of combat, bots also use the elixirs and scrolls in their bags, and are handed a new one when
an effect has worn off and none is left. Hunters' ammunition is topped up between pulls. In combat,
bots drink health and mana potions when they need them.

### Buffs

Out of combat, bots cast their class buffs on the group: the long-duration buffs a player of that
class would keep up, totems from shamans, and so on. Buffing stops the moment there is something to
fight. Warlocks make a soulstone and place it on a healer. Shamans with Reincarnation are given
the Ankh it needs.

### Looting and loot rolls

**Corpses.** When there is a real player in the group, bots leave every corpse to you. Rolls for
items at or above the loot threshold still run when you open the corpse. To have bots empty corpses
you are not allowed to loot (so they become skinnable), set `PartyBot.LootCorpsesWithPlayers = 1`.

**Rolls.** Bots take part in group-loot rolls like players and decide by evaluating the item:

- **You come first.** While you have not voted, the bots wait (until shortly before the roll
  expires). If you roll Need, every bot passes. Greed is not a claim.
- **The main tank first for tank gear.** An item that is tank gear and an upgrade for the main tank
  is the main tank's: it needs, every other bot passes.
- **Thunderfury parts** (both Bindings of the Windseeker and the Essence of the Firelord) go to the
  main tank only.
- **Set pieces** go to the one bot of that class already collecting the set, upgrade or not, so the
  set bonuses build up on one character. A set piece nobody else in the group can wear is needed by
  its class even if it scores lower than what the bot wears now.
- **Class quest items** (Mature Black Dragon Sinew, for example) are needed by a bot of that class
  that does not already hold one.
- **Spell books** a bot can learn and does not know get a Greed, never a Need.
- **Everything else** is needed only if it is an upgrade by the bot's stat weights, and only if no
  other bot in the roll gains clearly more from it. Otherwise the bot passes.

A bot that receives an item checks it as soon as it is out of combat, and wears it if it is an
upgrade.

For chests, which bots do not open, see `.raidguild loot` in [`raid-guild.md`](raid-guild.md).

### Resurrection by bots

Out of combat, a bot with a resurrection spell (priest, paladin, shaman, druid) resurrects dead
group members. In combat, druids use Rebirth. Bots accept a resurrection the moment it is offered.

## Death and recovery

What a dead bot does depends on who is still standing. In order:

1. **While anyone in the group is still in combat,** a dead bot waits. If it has a soulstone or
   Reincarnation, it uses it now, during the fight, which is the only time it is worth spending.
2. **After the fight, if a healer is alive,** it waits for a resurrection. The clock
   (`PartyBot.DeathRecoveryTimeout`, 60 seconds by default) only runs while that healer is not
   casting, so a healer working through a row of bodies is given the time.
3. **If you are dead too and have not released,** it waits for you. When you release, it releases
   with you.
4. **Auto-revive.** With `PartyBot.AutoRevive = 1` (the default), a bot stands up on the spot at
   half health if nobody in the group is in combat, no healer-class member is alive, a living group
   member is within 15 yards, and no unengaged mob would aggro on the spot it is lying.
5. **A self-resurrection held through a wipe** (soulstone or Ankh) is used now.
6. **Otherwise it releases** and runs back to its corpse as a ghost. If your ghost is going to the
   same place, it walks behind you rather than finding its own way. At its corpse it waits, as a
   ghost, until you are back on the map and alive, so the group stands up together. After five
   timeouts of waiting (5 minutes by default) it rises without you.
7. **A ghost that cannot get back** (no route, a corpse in an unreachable spot) takes the spirit
   healer's resurrection after a timeout of no progress, with the usual durability cost and
   resurrection sickness. A run that keeps moving is still cut off after ten timeouts.

**Why the timeouts exist.** They break deadlocks rather than express a preference. A healer who
survived a wipe out of mana, or a ghost that cannot reach its body, would otherwise keep the group
down for good. Set `PartyBot.DeathRecoveryTimeout = 0` to have bots wait indefinitely at every
stage.

**After a raid wipe,** `.raidguild rez` brings the whole group back at full health and mana, clear of
the boss. See [`raiding.md`](raiding.md#wipes-and-recovery).

## Durability and repair

Bots do not repair themselves, and nothing in the bot AI visits a vendor. With the default
`DurabilityLoss.Enable = 1`, a bot loses 10% durability on every death like a player, and more from
a spirit healer.

If you would rather not manage bot repairs, set `DurabilityLoss.Enable = 0` in `mangosd.conf`. Gear
then never wears out, and every character, bots included, is repaired free whenever it logs in
(a raid guild member logs in each time it is summoned). Without that, take a damaged bot's gear off
it and repair it yourself, or accept the loss.

## Configuration

These keys live in `mangosd.conf`. The defaults below are what `src/mangosd/mangosd.conf.dist.in`
ships with.

| Key | Default | What it does |
| --- | --- | --- |
| `PartyBot.MaxBots` | `0` | The most party bots a group can hold, counting every member but you. `0` is no limit. Applies to every account |
| `PartyBot.SkipChecks` | `0` | `1` lifts the extra restrictions on accounts below GM level (dead, in combat, inside an instance, clone limits) and lets them choose a bot's level |
| `PartyBot.AutoEquip` | `1` | Gear for bots made with `add`: `0` starting items, `1` random items suited to the bot's level, class and role, `2` the premade gear template. Characters brought in with `load` and raid guild members keep their own gear |
| `PartyBot.RandomGearLevelDifference` | `10` | How far an item's level may sit below the bot's level for random gear, and, while levelling, how far above |
| `PartyBot.AutoRevive` | `1` | A dead bot revives itself after a fight when no healer is left to do it (see [Death and recovery](#death-and-recovery)). `0` makes bots release and run back like a player. A full wipe releases either way |
| `PartyBot.DeathRecoveryTimeout` | `60` | Seconds a dead bot waits for something better before settling for something worse. `0` waits forever |
| `PartyBot.CombatLog` | `0` | Writes what tanks and healers decide, and every ability any bot attempts, to the server log under `[BotCombat]`. Verbose; turn it on for a few fights with `.server set botcombatlog on` and off again |
| `PartyBot.LootCorpsesWithPlayers` | `0` | `1` lets bots empty corpses no real player in the group may loot. Bot-only groups always loot |

Two more keys are read by the server but are not in the distributed config. Add them if you want to
change them:

| Key | Default | What it does |
| --- | --- | --- |
| `PartyBot.RandomGearRareRampStartLevel` | `35` | Below this level, random gear has no blue items |
| `PartyBot.RandomGearRareMaxChance` | `20` | From that level, the percent chance an armour slot rolls a blue. Weapons take a blue outright when one is available |

If a key is missing from your `mangosd.conf`, the server's built-in default applies, and two of
those differ from the shipped file: `PartyBot.AutoRevive` is off and
`PartyBot.RandomGearLevelDifference` is `5`. An old config carried over from VMaNGOS may lack them.

Related keys outside the `PartyBot` section:

| Key | Default | What it does |
| --- | --- | --- |
| `PlayerBot.AllowSaving` | `0` | Saves a `.partybot load` character's progress when it is removed |
| `PlayerBot.UpdateMs` | `1000` | How often bot AI is updated, in milliseconds. Larger makes bots less responsive |
| `DurabilityLoss.Enable` | `1` | `0` turns off durability loss for everyone and repairs gear free on login |
