# Client addons

This fork ships four addons for the 1.12.1 client, in `contrib/addons/`:

| Addon | What it is for | Open it with |
|---|---|---|
| **GuildManager** | The raid guild's roster: add, summon, dismiss, rename and retire members, set their role, raid group and talent build, gear them, see what they wear and carry, and author talent builds | `/guildmanager` or `/gman` (also adds `/rally`) |
| **RaidBuilder** | Seat the raid guild in eight groups of five, save the seating to the server, and summon or dismiss the raid in one click | `/raidbuilder` or `/rb` |
| **PartyBuilder** | Build a five-man: either generated party bots by class, role, talent build and level, or named raid guild members | `/partybuilder` or `/pb` |
| **ItemFinder** | Search items by name, read their item ids, and put them in your bags (or a target's) | `/itemfinder` or `/itemid` |

**They need this fork's server and a GM account.** None of them has a channel of its own to the
server. Each one types GM chat commands (`.raidguild ...`, `.partybot add ...`, `.lookup item ...`)
for you and reads the system messages that come back. GuildManager, RaidBuilder and PartyBuilder's
guild mode drive `.raidguild`, which exists only on this fork, and they read machine-readable reply
lines (`member name=... class=... role=...`) that only this fork's server sends. On a stock VMaNGOS
server they do nothing useful. ItemFinder and PartyBuilder's class mode use commands VMaNGOS also
has; whether they work against stock VMaNGOS has not been verified.

For what the raid guild is and the full command reference, read [The raid guild](raid-guild.md).
For party bot commands, see [Party bots](party-bots.md) and the
[`.partybot` cheat sheet](../partybot-cheatsheet.md).

## Contents

- [Installing](#installing)
- [Account rights each addon needs](#account-rights-each-addon-needs)
- [How the addons talk to the server](#how-the-addons-talk-to-the-server)
- [GuildManager](#guildmanager)
- [RaidBuilder](#raidbuilder)
- [PartyBuilder](#partybuilder)
- [ItemFinder](#itemfinder)
- [Troubleshooting](#troubleshooting)
- [Screenshots to capture](#screenshots-to-capture)

## Installing

1. Close the game client.
2. Copy each addon folder from `contrib/addons/` into your client's `Interface/AddOns/` folder, so
   you end up with `Interface/AddOns/GuildManager/GuildManager.toc`,
   `Interface/AddOns/RaidBuilder/RaidBuilder.toc` and so on. The folder name must match the `.toc`
   file name inside it, so copy the folders as they are rather than their contents.
3. Start the client. At the character select screen, click **AddOns** (bottom left) and make sure
   the addons you want are ticked. If the client says an addon is out of date, tick **Load out of
   date AddOns**; every `.toc` declares `## Interface: 11200`, which is the 1.12 client's number,
   so this should not be needed on 1.12.1.
4. Log in and type the slash command for the addon.

The four addons are independent: none needs another, and you can install only the ones you want.
They are written for the 1.12 client's Lua 5.0 and will not load on later clients.

**Updating:** replace the folder and restart the client. Reloading the interface with `/console reloadui`
picks up changed `.lua` files but not a changed `.toc` file list; GuildManager says so on its status line if its character sheet
file did not load.

### What each addon saves

| Addon | Saved variable | What is in it |
|---|---|---|
| GuildManager | `GuildManagerTrace` | The last 400 commands and replies of the current session, for debugging. Cleared every time the addon loads. Written to `WTF/Account/<account>/SavedVariables/GuildManager.lua` on logout or an interface reload |
| RaidBuilder | `RaidBuilderPlan` | Your seating plan, per account |
| PartyBuilder | none | Rows reset to the default every session |
| ItemFinder | none | |

Everything else (roster, roles, builds, raid groups, gear) lives on the server, so it is the same
on every client and every character you log in with.

## Account rights each addon needs

Commands are checked against your account's GM level. These are the levels compiled into this
fork's command table (`src/game/Chat/Chat.cpp`). A row in the world database's `command` table
overrides them; the only override this repository ships is the optional house rule described
below.

| Command the addon sends | Used by | Level needed |
|---|---|---|
| `.raidguild ...` (every subcommand) | GuildManager, RaidBuilder, PartyBuilder guild mode | 6, Administrator |
| `.partybot add`, `.partybot removeall` | PartyBuilder class mode | 6, Administrator (1, Moderator, with the house rule) |
| `.group revive here` | GuildManager's `/rally` | 3, Game Master |
| `.lookup item` | ItemFinder | 2, Ticket Master |
| `.additem` | ItemFinder | 3, Game Master |

In practice: **play on an Administrator account** (GM level 6) to use everything. See
[Installing](installing.md) for setting an account's GM level.

The house rule `sql/house-rules/20261001024500_world.sql` lets Moderator accounts (level 1) use the
`.partybot` commands without the rest of what Administrator carries (bans, `.server shutdown`). It
does not cover `.raidguild`, `.lookup` or `.additem`, so on a Moderator account only PartyBuilder's
class mode works. See [the house rules](../../sql/house-rules/README.md).

## How the addons talk to the server

Knowing this makes every failure easy to read.

- **Commands go out as `/say`.** The server reads a line that starts with `.` as a command and does
  not broadcast it, so nobody nearby sees it. GuildManager switches to the raid or party channel
  while you are dead, because a ghost cannot `/say`; RaidBuilder, PartyBuilder and ItemFinder always
  use `/say` (whether they work while you are a ghost is not verified).
- **Commands are queued.** GuildManager sends one every 0.2 seconds and RaidBuilder one every 0.25
  seconds, so a long burst (saving a 51-point build, seating 39 members) takes a few seconds to go
  out. Do not close the window to "cancel"; the queue keeps sending.
- **Replies are `key=value` system lines,** for example
  `member name=Brakka race=2 class=1 gender=0 role=tank subgroup=1 lootgroup=0 guid=... spec=protection-pve online=1`.
  While an addon is waiting for a reply (a six second window, renewed by each reply line), it
  takes those lines out of your chat frame because they are for the addon, not for you. Outside
  that window they show up in chat as normal, so typing `.raidguild list` yourself still prints
  the roster.
- **Errors stay visible.** Every `.raidguild` error starts with `RaidGuild: ` and is never hidden.
  GuildManager and RaidBuilder also show it in red on their status line. `.partybot` and
  `.additem` replies are never hidden either.

## GuildManager

GuildManager is the raid guild's management window. One window, **Guild Manager**, with two tabs,
**Roster** and **Talent builds**, plus a character sheet that opens beside it and an **Add a guild
member** dialog.

Open and close it with `/guildmanager` or `/gman`. Escape also closes it. Drag it by any empty
part of the window. Each time it opens it asks the server for the roster (`.raidguild list`) and
the talent builds (`.raidguild build list`). The line along the bottom of the window is the
status line: it reports what was just sent, what the server answered, and errors in red.

GuildManager also adds one slash command that works without the window open:

| Command | Sends | What it does |
|---|---|---|
| `/rally` | `.group revive here` | Revives the whole group, you included, at full health and mana, and moves everyone to where you died (your corpse, if you have released). Members are moved whether or not they were dead. Needs you to be in a group |

### Roster tab

<!-- screenshot: ![GuildManager Roster tab with a summoned member selected](images/guildmanager-roster.png) -->
The left side is the member list; the right side is the selected member in full.

**The list**

| Element | What it does |
|---|---|
| **Show** button | Filters the list: Everyone, Summoned, Tanks, Healers, Melee DPS, Ranged DPS, or one class. Opens a menu; scroll it with the mouse wheel when it is longer than the screen space |
| Count (next to Show) | `<shown> of <roster size>` |
| Columns | **Name** (class-coloured, with a class icon), **Role**, **Build** (the talent build, or `default`), **Status** |
| Status values | `summoned` (in the world), `offline`, `not created` (on the roster but no character yet, see *Provisioning* in [The raid guild](raid-guild.md)), `arriving` / `leaving` (a summon or dismiss is in progress) |
| Scrolling | Mouse wheel, or the arrows at the top and bottom right of the list. 21 rows are visible |
| Order | Tanks, then healers, melee, ranged and auto, then by name |
| Click a row | Selects that member, reads its gear from the server (`.raidguild gear <name>`) and opens its character sheet beside the window |
| **Add member** | Opens the *Add a guild member* dialog |
| **Refresh** | Reads the roster and the builds again |

The list also refreshes itself: after any edit, and whenever your party or raid changes (members
joining as they arrive, leaving as they are dismissed), it asks the server who is in the world
(`.raidguild status`).

**The detail pane** (with no member selected it says *Choose a member on the left.*)

The title is the member's name; under it, race, class and status.

| Control | What it does | Sends |
|---|---|---|
| **Role** | Menu: *Auto (from talents)* and the roles the class can fill. Takes effect from the member's next summon | `.raidguild set <name> role <tank\|healer\|meleedps\|rangedps\|auto>` |
| **Raid group** | Menu: *Any group* or *Group 1* to *Group 8*. A summoned member moves at once | `.raidguild set <name> subgroup <0-8>` |
| **Build** | Menu: *Default for role* and every level 60 build for the member's class, with its role. A build marked *(level 60 only)* has no spend order, so it only suits a level 60 member. If the member is summoned it respecs at once; otherwise it arrives with the build at the next summon | `.raidguild spec <name> <build\|->`, then `.raidguild respec <name>` if summoned |
| **Rename** box and button | Type a new name (up to 12 letters) and click **Rename**. Only for a member that is not summoned. Renames the character, the roster row and the guild entry together | `.raidguild rename <name> <newname>` |

The action buttons, three columns of three. A button is greyed out when the member is in the wrong
state for it, and all of them grey out while a member is arriving or leaving.

| Button | Needs the member | What it does | Sends |
|---|---|---|---|
| **Summon** | created and offline | Brings the member into the world beside you and into your group | `.raidguild summon <you> <name>` |
| **Dismiss** | summoned | Logs the member out, which saves it | `.raidguild dismiss <name>` |
| **Retire** | offline | After a confirmation, takes the member off the roster and **deletes the character for good**, gear and all. The name is then free to make again as any race and class | `.raidguild retire <name>` |
| **Character sheet** | | Opens or closes the character sheet | none |
| **Respec now** | summoned | Re-spends talents from the member's build now and re-chooses its gear by that build's stat weights | `.raidguild respec <name>` |
| **Restock** | summoned | Refills potions and any missing consumables. Touches nothing worn and works in combat. The status line reports how many mana, health and fire protection potions it got | `.raidguild outfit <name> restock` |
| **Gear up** | summoned | Fills every empty equipment slot with the best item in the member's level band for its spec, and every empty bag slot with a bag. Never replaces anything better than white, so it is safe to press more than once. At level 60 this is the pre-raid set: blue at most, item level 64 at most | `.raidguild outfit <name>` |
| **Reset gear** | summoned | After a confirmation, destroys everything the member wears and dresses it again from the same rules as Gear up. Bags and their contents stay. For a member whose gear was chosen by older, worse rules | `.raidguild outfit <name> reset` |
| **Refresh items** | created | Reads again what the member wears and carries. Changes nothing | `.raidguild gear <name>` |

Below the buttons:

| Element | What it shows |
|---|---|
| **Bags** | The member's four bag slots |
| **Carried** | One icon per kind of item in the backpack and bags, with stack counts, up to 48 kinds (the note says how many more are not shown). For an offline member the note adds *(as of the last save)* |
| Item tooltips | Hover any icon. Item set sections are recounted against what **the member** wears, not what you wear, so `(3/8)` and the active set bonuses are the member's |

### Add a guild member dialog

<!-- screenshot: ![The Add a guild member dialog](images/guildmanager-add-member.png) -->
Click **Add member** on the Roster tab.

| Control | What it does |
|---|---|
| **Name** | Up to 12 letters |
| **Random** | Asks the server for an unused name from the same generator party bots are named by, already checked against the roster and existing characters (`.raidguild list randomname`). If no name comes back it tells you so; click again |
| **Race** | Only your own faction's races |
| **Class** | Only the classes the chosen race can be. Choosing a class sets the role to that class's first role |
| **Gender** | Click to switch between Male and Female |
| **Role** | The roles the class can fill |
| **Create** | Adds the roster row and creates the character: `.raidguild add <name> <race id> <class id> <gender> <role>` then `.raidguild provision <name>`. All four of name, race, class and role are required |
| **Cancel** | Closes the dialog |

The new member has no gear. The status line tells you the next steps: summon it, then press
**Gear up**.

### Character sheet

<!-- screenshot: ![The member character sheet open beside the Guild Manager window](images/guildmanager-character-sheet.png) -->
The client's own character frame, drawn for the selected member. It opens beside the Guild
Manager window, on whichever side has room, when you select a member, and closes when the manager
closes. Toggle it with **Character sheet** or its close button.

| Area | What it shows |
|---|---|
| Header | Name, `Level <n> <race> <class>`, and `<build> - <role>` |
| Equipment slots | All 19 slots in the paper doll layout. Hover for the tooltip (set bonuses counted for the member). **Shift-click** an item while the chat input is open to link it in chat |
| Centre, top | **Live** for a summoned member, **As last saved** for an offline one |
| Centre, left | Melee attack power and crit, ranged attack power and crit |
| Centre, right | Spell damage, healing and crit; dodge, parry and block |
| Resistances | Fire, Nature, Frost, Shadow and Arcane, with values; hover for the name |
| Bottom | Strength, Agility, Stamina, Intellect, Spirit, Armor; Health, Mana (or Rage or Energy), Items worn |

The stats come from the server, because the client only knows its own. An offline member's stats
are the ones recorded when it was last dismissed; a member that has never been dismissed shows
*No saved stats yet* until you summon it.

### Talent builds tab

<!-- screenshot: ![GuildManager Talent builds tab with a build loaded and a talent tooltip showing](images/guildmanager-talent-builds.png) -->
A talent build here is a spend order, not just a set of ranks. The server hands a member the first
N points of the order at N talent points, so a member on its way to 60 always has a legal prefix
of the build. That is why every click is checked against the points before it, by the same rules
the server applies when it saves.

The tab opens on your own class. The trees come from data generated from the server's DBC files
(`TalentData.lua`), because the 1.12 client can only describe talents for the class you are
logged in as.

**Top row**

| Control | What it does |
|---|---|
| **Class** | Menu of the nine classes. Switching class clears the trees and starts a new build |
| **Build** | Menu: *New build*, then every level 60 build for the class with tags: its role, `ours` if it was authored here rather than shipped with the server, and `<n> on it` when roster members use it. Choosing one loads it (`.raidguild build show <entry>`) |
| **Name** | The build's name: lower case letters, digits, `-` and `_`, up to 48 characters |
| **Role** | The role the build is for: the roles the class can fill |
| **Stat weights** | How members on this build score gear. A build is scored under its own name, so a new build starts by copying an existing gear profile (*Copy from <profile>*). A saved authored build can keep its own (*Its own weights (keep)*) |
| **Undo** | Takes back the last point spent |
| **Reset** | Clears every point |
| **Save** | Validates and saves the build (see below) |
| **Rename** | Renames the authored build you loaded to the name in the **Name** box, together with its stat weights and every roster member on it. Only enabled for an authored build |
| **Delete** | After a confirmation, deletes the authored build and its stat weights. The server refuses while any roster member is on it. What is on screen is kept, so you can still save it again |

Under the top row: `Points <spent>/51 (<tree 1>/<tree 2>/<tree 3>) reached at level <n>`.

**The trees**

| Action | Effect |
|---|---|
| Left-click a talent | Learns one rank |
| Shift-left-click | Learns as many ranks as are legal, up to the top rank |
| Right-click | Unlearns the latest point in that talent. Refused, with the reason on the status line, when a later point depends on it |
| Hover | Rank, this rank's and the next rank's text, *Not yet: <reason>* when it cannot be learned, and *Taken at level <n>* for each point already in it |

A talent's ring is green while a point can go in, gold once it has points and cannot take more,
and grey (with a greyed icon) when it is locked. Points are reached one per level from level 10,
so point 1 is level 10 and point 51 is level 60.

**The spend strip** along the bottom shows the order: one icon per point, left to right. Hover an
icon for `Point <n>, level <n+9>`, the talent and rank, and its tree.

**Loading builds that ship with the server:** a shipped build cannot be overwritten. Loading one
puts `<name>-custom` in the **Name** box and copies its weights, so **Save** writes a new authored
build. A shipped build with no spend order on the server is given one a tree at a time when it
loads; the status line says so, and saving it under a new name keeps that order.

**What Save sends:** `.raidguild build begin <class id> <role> <weights|keep> <name>`, then the
points as talent ids, 24 per line, with `.raidguild build add <id> <id> ...`, then
`.raidguild build save`. The server checks the order point by point again. On success the status
line reads *Saved <name> with <n> points. Members on it pick it up at their next summon or
respec.* and the Build menu refreshes. Saving under the name of an authored build of the same
class overwrites it in place.

### GuildManager tasks

**Create a member and get it raid-ready**

1. `/gman`, **Roster** tab, **Add member**.
2. Type a name or click **Random**. Choose race, class, gender and role. **Create**.
3. Select the new member in the list (its status changes from `not created` to `offline` once the
   server has made the character).
4. Click **Summon**. The status shows `arriving`, then `summoned`. Members arrive at your current
   level.
5. Click **Gear up**. The status line reports how many slots were filled and how many were left
   empty because nothing suitable was in range.
6. Optionally pick a **Build** and a **Raid group**.

**Author a talent build and put members on it**

1. **Talent builds** tab. Pick the **Class**.
2. Either start from *New build* in the **Build** menu or load an existing build to adapt.
3. Type a **Name**, for example `fury-prot-mc`. Pick the **Role**.
4. Pick **Stat weights**: for a new build, *Copy from* the gear profile closest to what this build
   should value (the profile's names are the server's spec names, for example `fury-dw-pve`).
5. Spend the points in the order a levelling character should take them. Left-click for one rank,
   shift-click to fill a talent. Watch the strip at the bottom and the *reached at level* figure.
6. Click **Save** and wait for the *Saved ...* line.
7. Go to the **Roster** tab, select a member of that class, open **Build** and choose the new
   build. A summoned member respecs at once and re-chooses its gear by the build's weights; an
   offline one picks it up at its next summon.

**Change a build that members already use:** load it, change the points, **Save** under the same
name. Members on it pick up the change at their next summon, or select each and press **Respec
now**.

**Rename or retire a member:** both need the member offline. **Dismiss** first, wait for
`offline`, then type the new name and click **Rename**, or click **Retire** and confirm. Retiring
deletes the character for good; to bring the name back as another class, add it again afterwards.

**Look at a member's gear without summoning it:** select it. The character sheet and the Bags and
Carried rows fill in from the database, marked *As last saved*.

**Rally after a wipe:** `/rally` (you must be in the group).

Things GuildManager does not do, which you do with `.raidguild` directly (see
[The raid guild](raid-guild.md)): the loot priority group (`.raidguild set <name> lootgroup <n>`),
`top` outfitting (`.raidguild outfit <name> top`), putting a specific item on a member
(`.raidguild outfit <name> item <entry>`), founding the guild, attunements, resistance sets,
resurrecting at a regroup spot (`.raidguild rez`) and boss starts.

## RaidBuilder

<!-- screenshot: ![Raid Builder with a seating plan and one member held](images/raidbuilder.png) -->
RaidBuilder is a seating plan for the raid guild: eight groups of five, filled from the roster,
then written to the server as each member's raid group (its subgroup) and summoned in one go. The
server keeps each member in the group it was given, so the plan outlives the raid, and a member
summoned later still finds its seat. RaidBuilder works without GuildManager installed.

Open and close it with `/raidbuilder` or `/rb`. Escape also closes it. Opening it reads the
roster (`.raidguild list`).

### The window

| Element | What it is |
|---|---|
| **Group 1** to **Group 8** | Five seats each. Group 1's first seat is always you, shown as `<your name> (you)`, and cannot be changed |
| A seated member | Class-coloured name, `here` in green if summoned, `new` in orange if it has no character yet, and a role letter on the right: `T` tank, `H` healer, `M` melee, `R` ranged, `?` auto |
| **Bench** | Every roster member without a seat, tanks first, then healers, melee, ranged, auto, then by name. 30 are visible; scroll with the mouse wheel when it says `(scroll)` |
| Counter (beside Bench) | `Planned <n>/40   Summoned <n>   Bench <n>`. Planned includes you |
| Hint line | How to move people, or who you are holding |
| Status line (bottom) | What was sent, or a `RaidGuild:` error in red |

**Moving people:**

| Action | Effect |
|---|---|
| Click a seated member | Picks it up (highlighted gold) |
| Click another seat while holding | Places it there; whoever was there swaps into the seat it came from |
| Click a bench member | Picks it up from the bench; then click a seat to place it |
| Click the bench while holding a seated member | Returns it to the bench |
| Click the same member again | Puts it down where it was |
| Right-click a seat | Empties it (the member goes back to the bench) |

### Buttons

| Button | What it does | Sends |
|---|---|---|
| **Load saved** | Rebuilds the plan from the raid groups the server has for each member | none |
| **Auto-fill** | Fills empty seats from the bench: tanks and healers spread so each group has as few of the same role as possible, melee from Group 1 down, ranged from Group 8 up, so each kind shares group buffs with its own. Only members that have a character are seated | none |
| **Clear** | Empties every seat (you stay in Group 1) | none |
| **Save plan** | Writes the plan to the server. Only members whose group changed are sent, one line per group; members no longer seated are set to *any group* | `.raidguild subgroup <1-8> <name> <name> ...`, `.raidguild subgroup 0 <name> ...` |
| **Summon raid** | Saves the plan, then summons every seated member that has a character and is not already here, to you | Save plan's commands, then `.raidguild summon <you> <name> <name> ...` |
| **Dismiss others** | Dismisses every summoned member that is not in the plan | `.raidguild dismiss <name> ...` |
| **Dismiss all** | Dismisses every summoned member | `.raidguild dismiss` |

Long name lists are split so no command line passes 200 characters.

**Where the plan is kept:** in `RaidBuilderPlan`, saved per account. The first time the roster
arrives in a session, RaidBuilder restores the saved plan; if there is none, it loads the seating
from the server. Members who have left the roster (retired or renamed) drop out of the plan
automatically.

### RaidBuilder tasks

**Seat a raid and summon it**

1. Make sure you are not in a group with strangers. The summon makes or uses your group and
   promotes it to a raid.
2. `/rb`. The plan from last time is restored, or the server's seating loaded.
3. Click **Auto-fill** to fill the empty seats, then adjust by hand: click a member, click a seat.
4. Put a healer in every group, and the main tank's healers with the main tank if you want them
   to share group buffs.
5. Click **Summon raid**. The plan is saved, then everyone seated and offline is summoned to you.
   The status line reads *Summoning <n>*; errors appear in red.
6. Members appear in the raid over the next seconds and are moved into their groups by the
   server. RaidBuilder does not poll while it is open, so to see the `here` tags update, close and
   reopen it (`/rb` twice), which reads the roster again.

**Swap a member out between bosses**

1. Click the bench member you want (it is held), then click the seat of the member it replaces.
   The new member takes the seat and the old one goes to the bench.
2. **Summon raid** brings in the new member. **Dismiss others** sends home whoever was benched.

**Change seats without summoning anyone:** rearrange, then **Save plan**. Summoned members move
groups at once.

**End the night:** **Dismiss all**. Every summoned member logs out, which saves it.

## PartyBuilder

PartyBuilder builds a five-man: you and up to four companions. It has two modes, switched by the
**Guild members** checkbox at the top left:

- **Class mode** (unticked): generated party bots, made with `.partybot add`. You choose class,
  role, talent build and level. They are not saved, and they leave when dismissed.
- **Guild mode** (ticked): named raid guild members, summoned with `.raidguild summon`. Their role
  and build come from the roster, and they arrive at your level with their own gear.

Open and close it with `/partybuilder` or `/pb`. Escape also closes it. Opening it also fetches the
guild roster in the background, so guild mode is usually ready by the time you tick it.

### Class mode

<!-- screenshot: ![PartyBuilder in class mode with the Standard party](images/partybuilder-classes.png) -->
| Element | What it does |
|---|---|
| **Party of <n>** (top right) | You plus the ticked rows |
| Row checkbox | Bring this companion or not. Ticking a row with no class opens the class menu. An unticked row is greyed out but keeps its choices |
| Class icon | One icon per class, framed in the class colour when the row is on |
| **Class** button | Menu of your faction's classes (no Paladin for Horde, no Shaman for Alliance). Changing class resets the role to the class's first role and the build to default |
| **Role** button | The roles the class can fill: Tank, Healer, Melee DPS, Ranged DPS. Changing role resets the build |
| **Talent build** button | *Default for role*, or a named build from the server's premade builds for this class at the bracket the level falls in (19, 29, 39, 49 or 60). Below level 19 there are no builds |
| **Lvl** box | 1 to 60. Blank means your own level, at the time you click Create Party. Changing the level drops a build that is not in the new bracket |
| **Create Party** | Sends one `.partybot add <class> <role> [level] [build]` per ticked row. The server reports each bot in chat |
| **Standard** | Fills the four rows with a tank, a healer, a melee and a ranged, all ticked, skipping your own class and the other faction's (tank: warrior, druid, paladin; healer: priest, shaman, druid, paladin; melee: rogue, warrior, druid, shaman; ranged: mage, hunter, warlock, priest, druid; the first that fits) |
| **Clear** | Unticks every row without forgetting the choices |
| **Disband** | `.partybot removeall`: removes every party bot in your group |

The window opens with the Standard party filled in but only the first row ticked, so a duo is one
click and a full five-man is three more ticks or one **Standard**.

Note that the below-60 builds the server ships are all damage builds; a tank or healer below 60
gets the AI and gear of its role but a damage build's talents. See *The talent gap below level 60*
in the [cheat sheet](../partybot-cheatsheet.md). Spawning at a level other than your own needs a GM
account or `PartyBot.SkipChecks = 1`, per the cheat sheet.

### Guild mode

<!-- screenshot: ![PartyBuilder in guild mode with roster members chosen](images/partybuilder-guild.png) -->
| Element | What it does |
|---|---|
| **Member** column (was Class) | Click to choose a roster member: a menu of every member not already in another row, with its role and `(here)` if summoned. The menu runs on into extra columns for a long roster. Enabled only when the row is ticked |
| **Role**, **Talent build** | Read only: what the roster says |
| **Lvl** | Disabled: members always arrive at your level |
| **Create Party** | Sends `.raidguild summon <you> <member>` for each ticked row |
| **Standard** | Fills the rows with the first roster member holding each of tank, healer, melee DPS and ranged DPS, and ticks them. Members with the role `auto` are never picked |
| **Clear** | Unticks every row |
| **Disband** | `.raidguild dismiss`: sends home **every** summoned guild member, not only the ones in these rows. What they earned is saved |

Until the roster arrives every row says *Loading roster...* and cannot be clicked. The first time
it arrives, the rows are filled tank, healer, melee, ranged and only the first is ticked.

### PartyBuilder tasks

**Build a five-man of generated bots**

1. `/pb`. Leave **Guild members** unticked.
2. Click **Standard**, or tick rows and choose a class for each.
3. For each row, check the **Role**. Pick a **Talent build** if you want a particular one, such as
   `fire-pve` for a level 60 mage; leave *Default for role* otherwise.
4. Leave **Lvl** blank to match your level.
5. **Create Party**. Each bot announces itself in chat.
6. When you are done, **Disband**.

**Take four guild members to a dungeon**

1. `/pb`, tick **Guild members**.
2. Tick the rows you want and click each name to choose a member, or click **Standard**.
3. **Create Party**. They arrive at your level in their own gear, and keep what they loot.
4. When you are done, **Disband** (remember it dismisses every summoned guild member).

## ItemFinder

<!-- screenshot: ![ItemFinder showing search results with quality borders](images/itemfinder.png) -->
ItemFinder searches items by name, shows each result as an icon with its real tooltip and its item
id, and delivers any number of them with one click. Use it to find an item id for a command (for
example `.raidguild outfit <name> item <entry>`), or to hand yourself or a bot an item.

Open it with `/itemfinder` or `/itemid`. Add text to search at once: `/itemid onyxia`. Escape or
**Close** closes it.

| Element | What it does |
|---|---|
| Search box | Type part of an item name and press Enter |
| **Search** | Same as Enter. Sends `.lookup item <text>` |
| Result rows | Eight visible. Icon framed in the item's quality colour; the name in its quality colour; the item id in grey; a count box; an **Add** button |
| Scrolling | Mouse wheel over the list, or the slider at its right when there are more than eight results |
| Icon | Hover for the item's tooltip. Click to deliver the count in the box |
| Count box | How many to deliver, up to 4 digits (sent as at most 1000). Press Enter in it to deliver |
| **Add** | Delivers the count in the box. **Shift-click** sets the count to a full stack first |
| Status line | Progress, then `<n> match(es) for "<text>"`, or `<shown> of <total> matches ... narrow the search to see the rest`, or `Sent: <count> x <item> (id <id>)` after a delivery |

**Delivering** sends `.additem <id> <count>`. The item goes to **your target if you have a player
targeted**, and to you otherwise. That is how to give an item to a bot: target it, then click
**Add**. Clear your target first if you meant it for yourself. Failures (bags full, not enough GM
rights) come back as ordinary chat messages and are not hidden.

**Search limits:** this fork's server sends at most 50 matches and then a line saying how many it
withheld, so a short search like `e` shows 50 and asks you to narrow it. Results appear as they
arrive. Items your client has never seen show a question mark for a moment while the client
fetches them; the icons fill in by themselves.

### ItemFinder tasks

**Find an item id**

1. `/itemid devilsaur`.
2. Read the id in the grey column, or hover the icon for the tooltip to be sure it is the right
   item. The id is plain text in the window, so type it where you need it.

**Give a bot a stack of potions**

1. Target the bot.
2. `/itemid major mana potion`.
3. Shift-click **Add** on the right row for a full stack, or type a count and press Enter.

## Troubleshooting

| What you see | Why, and what to do |
|---|---|
| A line in chat saying the command is unavailable, and the addon window stays empty | Your account's GM level is too low for that command. See [Account rights](#account-rights-each-addon-needs). (With `PlayerCommands = 0` in `mangosd.conf`, a level 0 account's commands are not treated as commands at all and are spoken aloud in `/say` instead.) |
| GuildManager's roster stays empty, PartyBuilder says *Loading roster...* forever, RaidBuilder shows only you | No `member` lines came back. Check for a `RaidGuild:` error or an unavailable-command line in chat. Type `.raidguild list` yourself: on this fork's server it prints the roster; on stock VMaNGOS the command does not exist |
| *Random names need the updated server* in the Add member dialog | The server answered `.raidguild list randomname` with the roster instead of a name, which means it is older than the feature |
| Red `RaidGuild: cannot summon '<name>', ...` | The server refused that member; the reason is in the line. The member stops showing `arriving` |
| A member stays `arriving` | GuildManager polls `.raidguild status` every 1.5 seconds for up to 15 seconds and then gives up waiting. Click **Refresh** |
| `GuildManager error in <place>: ...` on the status line | A Lua error inside the addon. The client hides Lua errors by default, so GuildManager shows them itself. Reproduce it, `/console reloadui`, and read `GuildManagerTrace` in `WTF/Account/<account>/SavedVariables/GuildManager.lua` |
| *The character sheet did not load; restart the game...* | The `.toc` file list changed under a running client. Restart the client |
| Gear up or Restock says the member *must be summoned* | Armour cannot be changed on an offline character. Summon first |
| ItemFinder lists every result twice | Not verified in game: ItemFinder reads results in the chat frame's event handler, which runs once per chat frame showing system messages. If you have two such chat frames, turn system messages off in one |
