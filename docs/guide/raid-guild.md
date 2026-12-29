# The raid guild: user guide and command reference

The raid guild is a roster of real, saved characters that you summon as party bots to fill a
dungeon or raid group. Unlike the throwaway bots `.partybot add` creates, a roster member is a row
in the `characters` table: it keeps its level, talents, gear, bags, gold and guild between
sessions, rolls on loot, wears what it wins, and is there again the next time you summon it.

This page is the reference. For the evening-by-evening flow of a raid (forming the raid, clearing
trash, wipes, loot, putting the guild away) read [raiding.md](raiding.md). For the client addons
that put buttons on most of these commands (GuildManager for the roster and talent builds,
RaidBuilder for seating), read [addons.md](addons.md).

Everything here was checked against the handlers in `src/game/Commands/RaidGuildCommands.cpp`,
`src/game/PlayerBots/RaidGuildMgr.cpp` and the bot AI in `src/game/PlayerBots/`. Where the
source and the design document `docs/persistent-bot-raid-guild.md` disagree, this page follows
the source.

## Who can use it

Every `.raidguild` command requires **GM level 3 (Administrator)**. None is lowered by default,
and no migration changes their security in the `command` table.

All of them can be typed from the server console or sent over SOAP **except `.raidguild loot`**,
which needs you standing at a chest in game. Several more only make sense in game because they
act on "your group" or "your target"; each command's section says so. A few commands do their
work on the next world update and reply to you then (`gear`, `respec`, `rename`, `retire`,
`build save`, `build rename`, `build delete`). From the console or SOAP those print only
`RaidGuild: queued for the next world update.` and their result is not shown, so run them in game
when you want the answer.

Character names are normalised the usual way, so `aldric`, `ALDRIC` and `Aldric` are the same
member.

## Quick start

From nothing to a summoned raid, in game, on an Administrator account. Replace `Yourname` with
your own character's name where it appears.

```
.raidguild add Aldric 1 1 0 tank 1 protection-pve
.raidguild add Brenna 3 5 1 healer 1 holy-pve
.raidguild add Corwin 7 8 0 rangedps 2 frost-pve
.raidguild provision
.raidguild summon
.raidguild guild "Iron Vanguard"
```

1. `add` writes three roster rows: a human warrior tank, a dwarf priest healer and a gnome mage,
   seated in subgroups 1, 1 and 2. Repeat for as many members as you want, up to a full raid of
   thirty nine. `.raidguild list randomname` suggests an unused name.
2. `provision` creates a character for every row that has none yet.
3. `summon` brings every provisioned member to you, at your level, in your group. More than four
   members turns the group into a raid first.
4. `guild` founds the guild, with the first summoned member as its founder, and puts every
   provisioned member in it, online or not. Optional, and only needed once: members provisioned
   later join the roster's guild on their own. Founding needs a character in the world, which is
   why it comes after `summon`.

Then check them with `.raidguild status`, and when you are done, `.raidguild dismiss` logs them
all out and saves them.

<!-- screenshot: ![Chat output of .raidguild list and .raidguild status after a first summon](images/raidguild-list-status.png) -->
## Concepts

### A roster member is a real character

A roster row (table `raidguild_member`) describes a character that should exist: name, race,
class, gender, role, spec, subgroup and a loot group. It has no character behind it until it is
**provisioned**, at which point the server creates a level 1 character, records its `guid` and
`account` on the row, and from then on that character is the member.

- **Accounts.** Each member gets an account number of its own, counted up from 5,000,001. These
  accounts have no `realmd` row and cannot be logged into; they exist only so that no two members
  look like the same account online twice.
- **Adoption.** If a character with the member's name already exists when you provision, it is
  adopted rather than duplicated: the row takes that character's guid and account. This is what
  lets you rebuild the roster table without losing anyone, but it also means a roster row named
  after any existing character, including a player's, will adopt it. Pick unique names.
- **`remove` keeps the character; `retire` deletes it.** `remove` takes the row away and leaves
  the character and everything it carries in the database, so adding the same name back later and
  provisioning adopts it again, gear and all. `retire` deletes the character for good, through the
  server's own character delete, so the name can be made again as any race and class.
- **Adoption needs a match.** Provisioning refuses to adopt an existing character of another race
  or class than the row asks for, and says which character is in the way. Erase it with
  `.character erase <name>` or pick another name. The server also logs, at startup, any roster row
  whose character is already of another race or class.

`.partybot add` bots are different: they are generated, never saved, and gone when dismissed. The
`.partybot clone`, `.partybot load` and `.partybot setrole` commands belong to that family, not to
`.raidguild`; see `docs/partybot-cheatsheet.md`.

### The life of a member

| Step | Command | What changes |
| --- | --- | --- |
| Author | `add` | A roster row exists. No character yet. |
| Create | `provision` | A level 1 character exists on its own account, and joins the roster's guild if there is one. |
| Guild | `guild` | Every provisioned member is in the named guild, online or not. |
| Summon | `summon` | The character logs in next to you as a bot, at your level, in your group. |
| Play | (raid) | It fights, loots, equips what it wins, and sells what it never will wear. |
| Dismiss | `dismiss` | It leaves your group and logs out, which saves it. |
| Rename / retire | `rename`, `retire` | Only while it is not in the world. Retiring deletes the character. |

### Level matching

A member is set to **your level** each time it is summoned. The level is written to the database
before the character loads, so it arrives at the right level instead of changing in front of you.
Experience is reset to zero. On load the bot is brought current for that level: spells, weapon
skills and proficiencies, and talents re-spent from its spec. Gear is never part of this; what it
earned stays on.

Members do not level by playing. You level; the guild follows you.

### Roles

The role decides what the bot does in a fight. It is one of:

| Role word | Number in tables and `build list` | Meaning |
| --- | --- | --- |
| `auto` | 0 | Let the bot work its role out from its talents. |
| `meleedps` | 1 | Melee damage. |
| `rangedps` | 2 | Ranged or caster damage. |
| `tank` | 3 | Tank. |
| `healer` | 4 | Healer. |

A role change made with `.raidguild set <name> role ...` takes effect at the member's next summon,
not on a member already in the world. Dismiss and summon it to apply the change now.

**The main tank** is not a setting. In any group, it is the living tank with the lowest character
guid on your map. Every bot works it out the same way, so they always agree. The first tank you
provision is therefore normally the main tank. Main tank status matters for threat, healing
assignments, boss positioning and loot (see [Loot rules](#loot-rules)).

### Specs and talent builds

The **spec** is a name, such as `protection-pve` or `frost-pve`, and it does two jobs:

1. It names the **talent build** the member is given (a row in `player_premade_spell_template`
   with that name, for that class).
2. It names the **stat weight row** its gear is judged by (a row in `raidguild_stat_weight` with
   that class and spec).

A spec with no weight row still works, but gear is then scored against the alphabetically first
row for the class, which is rarely what you want. `add` and `spec` warn you when that happens. A
member with no spec at all uses the default for its class and role (see
[Default specs](#default-specs-by-class-and-role)).

A spec change takes effect at the member's next summon, or straight away with
`.raidguild respec <name>`, which re-spends talents and re-chooses gear by the new weights.

**Builds** come in two kinds:

- **Shipped builds** come with the fork's migrations. Their entries are below 1000 and they are
  read only: `build save` refuses their names and `build rename` and `build delete` refuse their
  entries.
- **Authored builds** are ones you write with `.raidguild build begin / add / save`, or with the
  GuildManager addon, which drives those same commands from a talent tree (see
  [addons.md](addons.md)). They are numbered from 1000 up.

A build is a list of talent points **in the order they are spent**, so the first N points are the
build for a character holding N talent points. That is why one authored build fits a member at
every level from 10 to 60: a level 30 member gets the first 21 points. `build save` checks every
prefix of the order against the talent tree rules (row depth, prerequisites, maximum rank), so a
build that is only legal once finished is refused.

A new build has no stat weights of its own. `build begin` therefore names an existing **gear
profile** (a weight row of the same class) to copy, or `keep` to keep the weights an authored
build already has. The copy is independent: tuning the new build's weights later does not change
the profile it started from.

### Groups and subgroups

`summon` makes the group before anyone arrives. If you are not in a group, one is created with you
as leader, set to **Group Loot** with an **Uncommon** threshold. If you already lead a group, its
loot settings are left alone. When the group is about to hold more than five, it is converted to a
raid first. You must be the leader of the group you are in.

The roster's subgroup (`0` for anywhere, `1` to `8`) is applied once a second while members are in
the world, so `subgroup` and `set ... subgroup` move a summoned member within about a second. A
member that asks for a subgroup that is already full stays where it is; nothing is reported.

<!-- screenshot: ![The raid panel after a summon, with tanks and their healers seated in group 1](images/raidguild-raid-subgroups.png) -->
**After a server restart.** A group keeps members who are offline, so when you log back in as the
leader of a group that still contains roster members, those members are summoned back to you
automatically. `dismiss` takes a member out of the group before logging it out, so members you
dismissed do not come back this way.

### Instance binds

A roster member should never hold an instance lock of its own; it follows the group's. Its
personal binds are cleared each time it is summoned, before it loads. `.raidguild resetbinds` does
the same on demand. A member already in the world keeps the bind for the map it is standing on and
any bind that matches the group's.

`.raidguild status` shows a `binds=` count for each summoned member, which should normally be 0.

### Attunement

`.raidguild attune` copies your instance attunements onto every summoned member. It reads what
each instance entrance actually requires from the world database (the condition on its
`areatrigger_teleport` row), and for each required quest you have completed or required item you
carry, it completes the quest for the member or gives it the item. Nothing is granted that you do
not have yourself, so you earn each attunement once and the guild inherits it. World state
conditions (patch, server-wide events such as the Ahn'Qiraj gates) cannot be copied.

Members must be summoned for this, since it changes the character.

### How gear is judged

Every bot with stat weights chooses what to wear with the same engine (`ItemEvaluator`):

- **Stats are resolved fully.** Item stats, armour, block, resistances, weapon damage and speed,
  and every "Equip:" effect (hit, crit, spell damage, healing and so on, read through the spell
  table) are added up into one set of numbers per item. Random suffixes ("of the Bear") are
  counted on items that exist; a drop being rolled on is judged without its suffix.
- **Weights are per class and spec**, from `raidguild_stat_weight`. Score is the sum of each stat
  times its weight. Rows are on their own scale, so a score from one row cannot be compared with a
  score from another.
- **The whole loadout is scored, not single items.** That makes two things possible:
  - **Caps.** Hit past `hit_cap`, spell hit past `sphit_cap` and weapon skill past
    `weapon_skill_cap` are worth nothing. The shipped rows use 9 (melee hit percent), 16 (spell
    hit percent) and 5 (weapon skill above 300) against a level 63 boss. Talent hit is not yet
    subtracted, so the caps are a little generous.
  - **Set bonuses.** Wearing enough pieces of a set adds the set's bonuses. Bonuses that are
    stats are scored as stats; bonuses that are effects (a proc, a longer totem) are worth 50
    points of the spec's most valued stat each. An individually weaker piece can win because it
    completes a bonus.
- **Armour class.** Except for healers, a bot only wears the heaviest armour class it is trained
  in, or one step below it. Costume pieces (dresses, shirts) are never worn.
- **Shields.** A tank of a class that can use a shield always wears one.
- **Weapons a class only carries.** A hunter's melee weapon, and a warrior's or rogue's bow or gun, count
  for their stats and a tenth of their damage. When one drops, the classes that fight with it come first:
  a hunter needs a dagger only if nobody else does, and gets a gun ahead of any warrior.
- **One hand against a two-hander.** A bot holding a two-hander weighs a one-hander together with the best
  other one it carries, or alone if it carries none, never against its empty off hand.
- **Nothing is destroyed by the equip pass.** Displaced gear goes to the bags.

The equip pass runs when a member is summoned, after it wins or is given an item, after a trade,
on `respec`, and when a resistance set is put on or taken off.

**Selling.** After the equip pass, a roster member sells what it will never wear, for the item's
vendor price, on the spot (no vendor needed). It sells grey junk, gear it cannot use, armour of the
wrong class, and white or green gear that is not worth wearing. It keeps anything rare (blue) or
better that it can use, legendaries, any gear with resistance on it (for resistance sets), gear it
will be able to wear at a later level, profession tools its recipes need, and everything that is
not a weapon or armour.

### Resistance sets

Some fights call for resistance gear. The fights that do, and who dresses, are fixed in the
source (`GetResistGearWants` in `src/game/PlayerBots/DungeonTactics.cpp`):

| Boss | School | Who dresses | Target (resistance from gear) |
| --- | --- | --- | --- |
| Ragnaros (Molten Core) | Fire | Tanks | 255 |
| Vaelastrasz (Blackwing Lair) | Fire | Tanks 255; healers, melee and ranged 100 | 255 / 100 |
| Firemaw (Blackwing Lair) | Fire | Tanks | 200 |

`.raidguild resist on` tells each bot in your group whether that fight wants a set from it. A bot
that does re-runs its equip pass with that school weighted heavily up to the target and worth
nothing past it, so it takes just enough resistance gear and keeps its best everyday gear in the
other slots. `.raidguild resist off` puts everyone back in their everyday gear. Bots out of combat
change at once; a bot in combat changes when the fight ends.

The order lives only in memory. After a dismiss, a restart or a re-summon it is gone, so give it
again before the fight. `resist off` always makes every bot re-dress, even one that has no order
on record, so it is the safe way to be sure.

Loot rolls already know about these sets: a bot rolls Need on a drop that is no better for
everyday use but is better for a resistance set it would wear. See
[Loot rules](#loot-rules).

<!-- screenshot: ![Chat reply to .raidguild resist on at Ragnaros, naming the tanks being dressed and their targets](images/raidguild-resist-on.png) -->
### Outfitting

`.raidguild outfit` dresses summoned members for their level from the whole game's item pool,
chosen by their stat weights. By default it only fills gaps: it removes white (common) gear, fills
every empty slot, and leaves anything green or better alone, so it is safe on a member that has
earned gear. It also puts a sixteen slot Traveler's Backpack in every empty bag slot, and applies
the enchants and consumables a bot gets at summon.

- **Below max level** the pool is limited to the member's own level, mostly greens with some
  blues.
- **At max level** the pool is the pre-raid set: blue at most and item level 64 at most (the five
  man dungeon blues).
- **`top`** lifts those limits and takes the best scoring item per slot. At max level that pool
  includes raid gear; use it for a member the raid leans on.
- **`reset`** destroys everything the member wears first, whatever its quality, then dresses it
  from scratch. Bags are not touched. Use it for a member whose gear was chosen by older rules;
  it cannot be undone.
- **`item <entry>`** puts one chosen item on one member, moving what was there to its bags.
- **`restock`** refills consumables and tops health, mana and fire protection potions up to a
  stack of five, and nothing else. It is the only form allowed in combat.

### Loot rules

Bots take part in group loot rolls exactly as players do. Each bot decides for itself, and the
rules are built so that exactly one bot ends up wanting any given item.

**People first.**

- While any person in the group has not voted on a roll and more than ten seconds remain on its
  timer, the bots wait.
- If any person rolls **Need**, every bot passes. Greed from a person does not stop the bots.
- A bot never rolls Greed on gear, so items nobody needs still go to whoever greeded.

**Then, for each item, in this order:**

1. **Thunderfury parts** (both Bindings of the Windseeker and the Essence of the Firelord) go to
   the main tank only. Here the main tank is the lowest guid tank in the group alive or dead,
   because the roll comes after the kill.
2. **Spell books** the bot can read and does not know: **Greed**, so a person who wants one
   always outranks the bots. The bot reads it on winning.
3. **Class quest items** for the bot's own class (an item with no slot, restricted to a few
   classes, such as the hunter's Mature Black Dragon Sinew): **Need**, while it does not already
   hold its limit.
4. **Eskhandar's set** (Pelt, Collar, Right Claw, Left Claw). Bots that already hold a piece and
   not this one Need, upgrade or not, and the roll decides between them; every other bot passes. Only
   a bot that dual wields and is not a tank counts, because the set's one bonus takes all four
   pieces, a claw in each hand. When no such bot is missing the piece, the rules below apply.
5. **Tank gear for the main tank.** If the main tank is in the roll, and the item is a shield
   without healer or caster stats or
   gets at least half of its value to the main tank from armour, stamina, defense, dodge, parry,
   block, block value and resistances, and it is an upgrade for the main tank, then the main tank
   Needs and every other bot passes. The main tank has **no** priority on anything else: a weapon
   or a damage piece goes by the rules below like any other drop.
6. **Class set pieces.** For a set tied to a class (by the items or by the quests that hand them
   out), every bot of that class that can wear it and does not have that piece yet Needs, upgrade
   or not, and the roll decides. If a person of that class is in the group, the bots weigh the
   piece by the normal rules instead.
7. **Upgrades.** Otherwise a bot Needs if the item would improve its loadout, or would once a
   set bonus is counted, or would improve a resistance set it wears (see above). A bot holding a
   two-hander judges a one-hander or a shield as a pair with the best partner it carries in its
   bags: a shaman with a shield in its bags weighs a healing mace as mace plus shield against its
   staff. Among the bots
   that want it, the best fit Needs and the rest pass: a set piece for the set's class, then armour
   that is the bot's heaviest class, then the main tank over another tank, then the larger
   upgrade relative to the item's value, then the lower guid.
8. **Nobody else can wear it.** A bot that does not want a piece of its own class's set still
   Needs it when no one else in the group can wear it, rather than let it go to waste.

**A bot never wants:** an item it cannot use; an off-hand when it wields a two-hander; a shield,
if it is a warrior that is not a tank; a costume piece; or, unless it is a healer, armour of the
wrong class. A bot with no stat weights at all passes on everything.

Every decision, including every pass and its reason, is written to the server log as a
`[BotCombat] roll` line when combat logging is on.

**Giving items by hand.** `.raidguild give` moves an item from one character's bags to another's,
soulbound items included, as if traded. `.raidguild loot` sends a member to an already opened chest
to take one item or everything, so a bind-on-pickup item from a chest lands on the member it is
for. A trade window also works: a bot accepts whatever you accept, and re-runs its equip pass
afterwards.

### Consumables

When summoned, a member is given whatever of its level's consumables it does not already carry:
class reagents, a stack of five health potions, five mana potions if it uses mana, five fire
protection potions, a mana rune for mana users, and at max level a flask. It drinks potions in the
fight. `.raidguild outfit restock` tops the potions back up mid-run.

### Death and resurrection

`.raidguild rez` revives every dead member of your group, you included, at full health and mana.
Where they come back depends on what is near:

- With **no living boss within 100 yards** of anyone dead, they come back where they died.
- With a boss nearby, they come back **beside you**, if you are alive, out of combat, at least 55
  yards from every such boss and within 200 yards of it.
- Otherwise, at the first point **at least 55 yards from every boss** along the walking path from
  the boss back to the instance entrance, which is ground the raid has already cleared.
- Failing that, at the instance entrance.

You can also name one of three regroup spots in Molten Core: `geddon` (the causeway north of
Shazzrah's plateau), `majordomo` (the approach west of Majordomo Executus) or `ragnaros` (north of
Ragnaros, out of his reach). Typed into party or raid chat, `rez` works while you are dead.

A member keeps the health and mana it logged out with, so dismissing and re-summoning is not a
free heal; dead members stay dead until revived. The `PartyBot.AutoRevive` server option, on by
default in this fork, also brings dead bots back after `PartyBot.DeathRecoveryTimeout`.

### Standing orders and boss starts

`.raidguild start ragnaros` sends every bot to its spot in the fixed Ragnaros plan and has it wait
there until Ragnaros can be attacked. Ragnaros is the only boss with such a plan today. Give the
order, wait for the walk to finish, then speak to Majordomo Executus to start the event. The bots
take up the plan on their own once Ragnaros is in the room, so `start` only buys them the walking
time. The order applies to bots within 250 yards of his spot (others go once they come in range)
and ends when he dies.

`.raidguild start off` cancels **every** standing order the bots hold, not only the formation:
the group's attack order, any pull or hold in progress, pack openers and the formation. The bots
stop attacking, stop their pets, interrupt their casts and stand still. Use it after a wipe, when a
boss order would otherwise send the revived raid straight back to the boss.

### Professions

Bots with professions can mine, smelt, smith and shop for you. These commands work on any party bot
in the world, not only roster members, and report progress to you in chat.

- **`gather`** has miners mine the deposits you walk near (see the reference for the limits).
- **`craft`** has a bot walk to the forge or anvil a recipe needs, within 100 yards, and make it.
  `smelt` is shorthand for Dark Iron Bar, which needs the Black Forge in Blackrock Depths.
- **`buy`** has a bot walk to the vendor you have targeted and buy an item with its own gold and
  under its own reputation. Plans and patterns are learned on the spot.
- **`offer`** puts an item in the bot's side of the next trade you open with it. Armour and weapons
  a bot crafted itself are offered without asking.
- **`mats`** counts the Molten Core crafting materials your group carries, and shows every miner
  and blacksmith's skills and Thorium Brotherhood standing.

### The guild

`.raidguild guild "<name>"` finds the guild, or founds it if it does not exist, and adds every
provisioned member at the Member rank, including members who are offline. Founding needs one
character in the world who is not already in a guild: by default the first summoned member
without a guild, or the character you name. You can also found the guild yourself with a charter:
roster members sign a charter offered to them.

Members provisioned after the guild exists join it on their own: provisioning puts a new member in
whichever guild most of the roster belongs to.

## Command reference

Arguments in `<angle brackets>` are required, `[square brackets]` optional, and `a|b` means one of
the words given. `<leader>` is the name of a character in the world; in game it can be left out
to mean you.

> **The leader is the first name.** `summon` and `attune` read their first name as the leader,
> not as a member. In game, `.raidguild summon Aldric` means "summon the whole roster to Aldric",
> not "summon Aldric to me". To summon or attune particular members in game, give your own name
> first: `.raidguild summon Yourname Aldric Brenna`.

### Roster

| Command | What it does |
| --- | --- |
| `.raidguild add <name> <race> <class> [gender] [role] [subgroup] [spec]` | Write a roster row. Creates no character. |
| `.raidguild list` | Every roster row and whether it is provisioned and online. |
| `.raidguild list randomname` | Suggest an unused, valid name for a new member. |
| `.raidguild provision [name]` | Create the character for one row, or for every row that has none. |
| `.raidguild set <name> role\|subgroup\|lootgroup <value>` | Change one field of a row. |
| `.raidguild spec <name> <spec\|->` | Change or clear a member's spec. |
| `.raidguild rename <name> <newname>` | Rename a member that is not in the world. |
| `.raidguild remove <name>` | Take a row off the roster. Keeps the character and its guild membership. |
| `.raidguild retire <name>` | Take a member off the roster and **delete its character for good**. |
| `.raidguild guild <name> [founder]` | Found or find the guild and put every provisioned member in it. |

#### `.raidguild add <name> <race> <class> [gender] [role] [subgroup] [spec]`

Writes a roster row and nothing else. Arguments are positional, so to give a role you must also
give a gender, and to give a spec you must give all of them.

| Argument | Values | Default |
| --- | --- | --- |
| `name` | A valid character name (up to 12 letters, passes the reserved and profanity checks), not already on the roster. | required |
| `race` | Race number, see [Race and class numbers](#race-and-class-numbers). | required |
| `class` | Class number. The race and class pair must be one the game allows. | required |
| `gender` | `0` male, `1` female. | `0` |
| `role` | `tank`, `healer`, `meleedps`, `rangedps` or `auto`. | `auto` |
| `subgroup` | `0` for anywhere, or `1` to `8`. | `0` |
| `spec` | A build and weight row name, such as `holy-pve`. | none (class and role default) |

Replies `added name=... race=... class=... gender=... role=... subgroup=... spec=...`, and warns if
the spec has no stat weight row for the class.

```
.raidguild add Aldric 1 1 0 tank 1 protection-pve
.raidguild add Elowen 4 11 1 healer 2 resto-swiftmend-pve
.raidguild add Garrick 3 3
```

#### `.raidguild list [randomname]`

With no argument, one line per row, then a summary:

```
member name=Aldric race=1 class=1 gender=0 role=tank subgroup=1 lootgroup=0 guid=4211 account=5000001 spec=protection-pve online=1
roster members=12 provisioned=12
```

`guid=0` means the row has not been provisioned. `online=1` means the member is summoned now.

With `randomname`, it prints one unused name (`randomname name=...`) from the same generator that
names party bots, already checked against the roster and the `characters` table.

#### `.raidguild provision [name]`

Creates the character for the named member, or for every row that does not have one. Running it
again is harmless: provisioned members are skipped. A character that already exists with the
member's name is adopted (see [A roster member is a real character](#a-roster-member-is-a-real-character)).
New members join the roster's guild if it has one.

Replies `provisioned name=... guid=... account=...` for one member, or
`provision created=N failed=N already=N` for the roster. A failure for one member is reported and
does not stop the rest.

```
.raidguild provision
.raidguild provision Elowen
```

#### `.raidguild set <name> role|subgroup|lootgroup <value>`

Changes one field of a row.

| Field | Values | When it takes effect |
| --- | --- | --- |
| `role` | `tank`, `healer`, `meleedps`, `rangedps`, `auto` | At the member's next summon. |
| `subgroup` | `0` to `8` | Within about a second if the member is summoned. |
| `lootgroup` | A number | Stored and shown by `list`. Nothing in the current loot rules reads it. |

```
.raidguild set Garrick role rangedps
.raidguild set Garrick subgroup 3
```

#### `.raidguild spec <name> <spec|->`

Sets the spec, or clears it with `-`. Warns when the class has no weight row of that name. A
summoned member keeps its current talents and gear until its next summon; use `respec` to apply
the change now.

```
.raidguild spec Corwin fire-pve
.raidguild respec Corwin
```

#### `.raidguild rename <name> <newname>`

Renames the character, the roster row, the name cache and the guild's member list together, and
tells clients to forget the old name. The member must not be in the world (dismiss it first), and
the new name must be valid and not used by any character. Runs on the next world update and
replies `renamed name=... newname=...`.

#### `.raidguild remove <name>`

Deletes the roster row. The character is untouched and stays in its guild. Add the same name and
provision again to bring it back.

#### `.raidguild retire <name>`

Takes the row off the roster and **deletes the character for good**: its gear, bags, bank, mail,
spells, guild membership and group place, through the same delete as `.character erase`. It cannot
be undone. Afterwards the name is free, and adding it again makes a brand new character of whatever
race and class the new row says. The member must not be in the world: dismiss it first. Runs on
the next world update, logs `retired '<name>' and deleted character <guid>`, and replies
`retired name=...`.

#### `.raidguild guild <name> [founder]`

Finds the guild called `name`, or founds it, then adds every provisioned member who is not in it
at the Member rank. Quote a name with spaces. A founder is needed only when the guild does not
exist yet: the named character, who must be in the world and in no guild, or by default the first
summoned member with no guild. Safe to run again whenever the roster grows.

Replies `guild name=... id=... added=N failed=N members=N`.

```
.raidguild guild "Iron Vanguard" Yourname
```

### Specs and builds

| Command | What it does |
| --- | --- |
| `.raidguild respec <name>` | Re-spend a summoned member's talents from its spec and re-choose its gear. |
| `.raidguild build list` | Every talent build, every gear profile, and a summary. |
| `.raidguild build show <entry>` | A build's talent points, in spend order. |
| `.raidguild build begin <class> <role> <weights\|keep> <name>` | Open a new draft build. |
| `.raidguild build add <talent> [talent...]` | Append points to the open draft. |
| `.raidguild build save` | Check the draft and save it. |
| `.raidguild build rename <entry> <newname>` | Rename an authored build, its weights and every member on it. |
| `.raidguild build delete <entry>` | Delete an authored build and its weights. |

The GuildManager addon writes builds through these same commands from a clickable talent tree;
see [addons.md](addons.md).

#### `.raidguild respec <name>`

For a summoned member out of combat: re-reads its spec from the roster, re-spends its talents from
that build, rebuilds its spell list and runs the equip pass with the spec's weights. Replies
`respec name=... summoned=1 spec=... unspent=N` on the next world update. For a member that is not
summoned it replies `summoned=0 (applies at the next summon)`: nothing needs doing, since talents
are re-spent from the spec on every summon.

`respec` does not change the member's role. A role change needs a dismiss and a summon.

#### `.raidguild build list`

Three kinds of line:

```
buildinfo entry=1003 class=8 role=2 level=60 ordered=1 points=51 weights=1 inuse=2 authored=1 name=frost-aoe
buildweights class=8 spec=frost-pve
builds count=48 weights=31
```

| Field | Meaning |
| --- | --- |
| `entry` | The build's id; `build show`, `build rename` and `build delete` take it. |
| `class` | Class number. |
| `role` | Role number (1 melee, 2 ranged, 3 tank, 4 healer). |
| `level` | The level the build was written for. Authored builds are always 60. |
| `ordered` | `1` if points have a spend order, so the build fits lower levels too. |
| `points` | Talent points it spends. |
| `weights` | `1` if a weight row of the same name exists for the class. |
| `inuse` | Roster members whose spec is this build. |
| `authored` | `1` for builds numbered 1000 and up, which you may change. |

`buildweights` lines list every gear profile (weight row) that `build begin` can copy from.

#### `.raidguild build show <entry>`

Prints the build's points as talent ids, twenty four to a line, then a closing `buildshow` line:

```
buildpoints entry=1003 talents=<up to 24 talent ids, comma separated>
buildpoints entry=1003 talents=<the next 24>
buildpoints entry=1003 talents=<the last 3>
buildshow entry=1003 class=8 role=2 ordered=1 points=51 name=frost-aoe
```

Talent ids are the `Talent.dbc` ids. A talent taken to rank three appears three times. For an
unordered shipped build the points are listed per rank but their order is arbitrary.

#### `.raidguild build begin <class> <role> <weights|keep> <name>`

Opens a draft, replacing any draft you already had open. Drafts are kept per account; the console
and SOAP share one.

| Argument | Values |
| --- | --- |
| `class` | Class number of a playable class. |
| `role` | `tank`, `healer`, `meleedps` or `rangedps` (not `auto`). |
| `weights` | The name of a gear profile of the same class to copy stat weights from, or `keep` to keep the weights an authored build of this name already has. |
| `name` | Lower case letters, digits, `-` and `_`, up to 48 characters. |

#### `.raidguild build add <talent> [talent...]`

Appends talent ids to the open draft, one per point, in spend order. A chat line holds 255
characters, so a 51 point build takes several `add` lines. Replies `buildadd points=N`.

#### `.raidguild build save`

Checks the draft one point at a time and saves it, then reloads all builds and stat weights.

It is refused if the draft has no points or more than 51, if a talent belongs to another class or
does not exist, goes past its maximum rank, sits on a row without enough points above it, or comes
before its prerequisite. The error names the offending point. The draft is closed either way.

A draft named like a shipped build of the same class is refused; save it under a new name. A draft
named like an authored build of the same class replaces that build in place, keeping its entry.
Unless you used `keep`, the named profile's weights are copied to a weight row with the build's
name, replacing any that was there. Replies `buildsaved entry=... class=... points=N name=...`.

Example: a frost mage build copying the frost profile's weights.

```
.raidguild build begin 8 rangedps frost-pve frost-aoe
.raidguild build add <talent id> <talent id> <talent id> ...
.raidguild build add <more talent ids> ...
.raidguild build save
.raidguild spec Corwin frost-aoe
```

#### `.raidguild build rename <entry> <newname>`

Renames an authored build, its weight row, and the spec of every roster member on it. The new
name must be usable and not taken by another build of the class. Replies
`buildrenamed entry=... members=N name=...`.

#### `.raidguild build delete <entry>`

Deletes an authored build and its weight row. Refused while any roster member is on it; move them
with `spec` first. Replies `builddeleted entry=...`.

### Groups and summoning

| Command | What it does |
| --- | --- |
| `.raidguild summon [leader] [name...]` | Bring members into the world around the leader, in the leader's group. |
| `.raidguild dismiss [name...]` | Take members out of the group and log them out, saving them. |
| `.raidguild status` | Who is in the world, where, and in which group and subgroup. |
| `.raidguild status ready` | Whether the raid can pull: YES, or the healers under 95% mana, other casters under 80%, the dead and anyone in combat. |
| `.raidguild subgroup <0-8> <name> [name...]` | Seat several members in one subgroup. |
| `.raidguild attune [leader] [name]` | Copy the leader's attunements onto summoned members. |
| `.raidguild resetbinds [name]` | Drop members' personal instance binds. |

#### `.raidguild summon [leader] [name...]`

Summons the named members, or with no names every provisioned member not already in the world, to
the leader. Before any member arrives the leader's group is created if needed, converted to a raid
if it will hold more than five, and given Group Loot at Uncommon if it is new. The leader must lead
the group it is in. Each member is set to the leader's level, has its personal binds cleared, then
loads near the leader and joins the group a few seconds later.

Replies `summon leader=... summoned=N failed=N`; failures name the member and the reason (not
provisioned, already in the world).

```
.raidguild summon
.raidguild summon Yourname Aldric Brenna Corwin
```

From the console, name the leader: `.raidguild summon Yourname`.

#### `.raidguild dismiss [name...]`

Takes the named members, or every summoned member, out of the group and logs them out, which saves
them. Replies `dismiss dismissed=N failed=N` with the number asked to go; logging out takes a
moment, so check `.raidguild status` if you need to know they have gone.

#### `.raidguild status`

One line per summoned member, then a summary:

```
summoned name=Aldric guid=4211 inworld=1 level=60 map=409 instance=3 group=1 raid=1 subgroup=1 wanted=1 guild=7 binds=0
status online=12 grouped=12
```

| Field | Meaning |
| --- | --- |
| `inworld` | `0` while still loading. |
| `map`, `instance` | Map id and instance id; members in one instance all show the same `instance`. |
| `group`, `raid` | In a group; the group is a raid. |
| `subgroup` / `wanted` | The subgroup it is in (0 outside a raid) and the one the roster asks for. |
| `guild` | Guild id the character carries, 0 for none. |
| `binds` | Personal instance binds; normally 0. |

#### `.raidguild subgroup <0-8> <name> [name...]`

Sets the roster subgroup of several members in one line, which is how a raid plan reads best.
Summoned members move within about a second. Replies `subgroup group=N set=N failed=N`.

```
.raidguild subgroup 1 Aldric Brenna Hollis Ivo Juna
.raidguild subgroup 2 Corwin Dagny Elowen Fenn Garrick
```

#### `.raidguild attune [leader] [name]`

Copies the leader's instance attunements onto every summoned member, or only the named one (in
game, give your own name first to name a member). See [Attunement](#attunement). Replies
`attune leader=... members=N granted=N offline=N`, where `offline` counts provisioned members that
were not summoned and so were skipped.

```
.raidguild attune
.raidguild attune Yourname Elowen
```

#### `.raidguild resetbinds [name]`

Drops the personal instance binds of every roster member, or the named one. Offline members lose
all of them; summoned members keep the bind for the map they are on and any that match the
group's. Summoning already does this, so you need it mainly after a weekly reset or when testing.
Replies `resetbinds members=N cleared=N`.

### Gear and loot

| Command | What it does |
| --- | --- |
| `.raidguild gear <name>` | What a member wears and carries, and its stats. |
| `.raidguild outfit [name] [reset] [top]` | Dress summoned members for their level. |
| `.raidguild outfit <name> item <entry>` | Put one chosen item on a member. |
| `.raidguild outfit [name] restock` | Refill consumables and potions. |
| `.raidguild resist on\|off [leader]` | Put on, or take off, the resistance set this fight calls for. |
| `.raidguild give <from> <to> <item>` | Move an item between two characters' bags. |
| `.raidguild give <from> auto <item>` | Give it to the bot that would Need it had it dropped (a boss chest you looted). |
| `.raidguild enchant <name> <their item> [your item]` | Put the enchant of an item you carry (an Argent Dawn mantle, a Zandalar signet) on a bot's item. In game only. |
| `.raidguild loot <name> [item]` | Send a member to an opened chest to take an item. In game only. |

#### `.raidguild gear <name>`

For a provisioned member, summoned or not. Prints, on the next world update:

- `gearitem name=... slot=N item=N enchant=N suffix=N`, one per equipped slot. Slots 0 to 18 are
  gear, 19 to 22 are bags.
- `gearstats` and `gearcombat`: health, power, primary stats, armour, attack power, crit, dodge,
  parry, block, spell damage, healing and resistances (fire, nature, frost, shadow, arcane).
  `live=1` means read from the summoned character. For an offline member these come from the
  stats saved at logout, which exist only if the server option `PlayerSave.Stats.MinLevel` is set;
  otherwise `saved=0` and only the level is shown.
- `carried name=... item=N count=N`, one per item in the backpack and equipped bags (not the bank).
- `gear name=... equipped=N carried=N` to close.

Run it in game; from the console its output is not shown.

#### `.raidguild outfit [name] [reset] [top]`

Dresses every summoned member, or the named one, as described in [Outfitting](#outfitting). Words
may come in any order. Members in combat, not summoned, or with no stat weights are skipped.
Replies per member `outfit name=... level=N cleared=N filled=N empty=N bags=N`, then
`outfit members=N skipped=N`. `empty` is slots still empty because nothing in the pool fit.

```
.raidguild outfit
.raidguild outfit Aldric top
.raidguild outfit Corwin reset
```

#### `.raidguild outfit <name> item <entry>`

Puts item `entry` on the named summoned member in the slot it is worn in, moving what was there to
its bags. Refused in combat, without bag room for the old item, or if the member cannot wear it.
Use it for a choice the optimiser would not make by itself, such as a main hand to go with an
off-hand just won. The next equip pass may still change it.

#### `.raidguild outfit [name] restock`

Gives every summoned member, or the named one, any consumable it is missing and tops health, mana
and fire protection potions up to five each. Allowed in combat. Replies
`outfit name=... level=N restocked=1 mana=N health=N fire=N` with the counts carried afterwards.

#### `.raidguild resist on|off [leader]`

See [Resistance sets](#resistance-sets). With `on`, the boss is the nearest living one on the
leader's map that calls for a set, or the map's first such boss when none is up yet (Ragnaros does
not exist until Majordomo summons him). Refused when the leader is not in a group, or when no boss
on the map calls for a set. Replies with the boss, the school, and each bot being dressed with its
target, for example `resist on: Ragnaros, fire resistance. Dressing 4: ...`.

```
.raidguild resist on
.raidguild resist off
```

#### `.raidguild give <from> <to> <item>`

Moves one item, the whole stack, from `from`'s bags to `to`'s bags, as a trade would. Both must be
characters in the world, and may be you or any bot. Soulbound items are allowed; worn items are
not. The item may be:

- an item entry: `.raidguild give Yourname Aldric 16835`
- a shift-clicked item link
- a name, quoted or as the rest of the line, matched against what the giver carries: exactly
  first, then as part of the name. `cenarion leg` finds Cenarion Leggings. If several different
  items match, they are listed and nothing moves.

Replies `give: '<item>' (...) from ... to ...`. Refused if the receiver has no room.

With `auto` in place of a name, every bot in the giver's group on the same map is asked how it
would roll had the item dropped, by the loot rules above, and the item goes to the one that Needs
(a tie is rolled). If none would, the giver keeps it. This is how a boss chest is handed out: loot
it yourself, then `.raidguild give Yourname auto <item>` for each piece. A bot handed an item by `give`, auto
or not, weighs it at once and puts it on if it is better.

#### `.raidguild enchant <name> <their item> [your item]`

In game only. Puts the permanent enchant of an item in your bags on an item the named bot wears or
carries, and uses up your item as using it would. It is for the Argent Dawn mantles (Flame Mantle
of the Dawn and the rest) and the Zandalar signets: these work only on your own items, and the
server refuses them on an item in the trade window's "will not be traded" slot, as 1.12 did.
Librams, arcanums and an enchanter's own spells do work through a trade, and this works for them
too.

Each item may be an entry, a shift-clicked link or a quoted name; the last one given may also be a
name as the rest of the line, matched exactly first and then as part of the name. Leave out your
item and the one enchant item you carry that fits the bot's item is used; if several fit, they are
listed and nothing happens. Of several copies of the bot's item, a worn one is enchanted first,
then one with no enchant yet. Refused when your item does not fit theirs (the same slot and armour
or weapon type rules as using it), and an enchant already on the item is replaced. The bot then
runs its equip pass. Replies `enchant: <enchant> on <bot>'s <item> (worn|in bags), <your item>
used`.

```
.raidguild enchant Grav "Fireguard Shoulders"
.raidguild enchant Grav 19139 "flame mantle"
```

#### `.raidguild loot <name> [item]`

In game only. Open a chest yourself first, stand within 10 yards of it, then give the order. The
member must be in your map, alive and out of combat; it is moved onto the chest and takes the named
item (a shift-clicked link or an entry), or everything including the gold when no item is named.
Bind-on-pickup items bind to the member, which is the point. It then runs its equip pass. Replies
`loot name=... chest=... matched=N taken=N`; `matched` more than `taken` means its bags were full
or the item was assigned to someone else.

### Crafting and economy

| Command | What it does |
| --- | --- |
| `.raidguild gather on\|off [bot]` | Turn mining along your path on or off. |
| `.raidguild craft <bot> <item it makes\|smelt> [count]` | Make an item at the forge or anvil it needs. |
| `.raidguild buy <bot> <item>` | Buy from your targeted vendor with the bot's gold. |
| `.raidguild offer <bot> <item> [count]` | Put an item in the next trade you open with the bot. |
| `.raidguild mats` | Molten Core crafting materials in the group, and the smiths' standing. |

These act on any party bot in the world, roster member or not.

#### `.raidguild gather on|off [bot]`

With no bot named, applies to every bot in your group with the Mining skill (in game only). A
gathering bot mines a deposit when you have walked within 30 yards of it, the bot is within 60
yards of it, nothing hostile is alive within 25 yards of it, and there is a walking path to it that
touches no lava. It follows your pace and never runs ahead into an uncleared pack. Replies
`gather on: <bot> (Mining N), ...`; refused when no bot in your group has Mining.

```
.raidguild gather on
.raidguild gather off Dagny
```

#### `.raidguild craft <bot> <item it makes|smelt> [count]`

The recipe is found by what it makes: an item entry, a link, or a name matched against everything
the bot's known recipes create. `smelt` means Dark Iron Bar. The count, if any, goes last; with no
count the bot makes as many as its reagents allow. The bot walks to the forge or anvil the recipe
needs if there is one within 100 yards, and reports what it made and why it stopped. Refused if the
bot does not know a matching recipe or is short of reagents.

```
.raidguild craft Dagny smelt
.raidguild craft Dagny Dark Iron Bar 4
```

#### `.raidguild buy <bot> <item>`

In game, with the vendor targeted and within 60 yards of the bot. The item is matched against what
the vendor sells. The bot walks to the vendor and buys one with its own money, under its own
reputation; a plan or pattern is learned at once. Refused when the bot cannot afford it or lacks
the profession skill the recipe asks for. If the vendor refuses (reputation, money or bag space),
the bot tells you.

```
.raidguild buy Dagny Plans: Fiery Chain Girdle
```

#### `.raidguild offer <bot> <item> [count]`

Matches the item against what the bot carries and queues it, all of it or `count`, for the next
trade a person in its group opens with it. Open the trade, the bot fills its side, and it accepts
when you accept. Replies `offer: <bot> will put <count> <item> in the next trade ...`.

#### `.raidguild mats`

In game only. For your group, one line per material with the total and who carries it: Dark Iron
Ore, Dark Iron Bar, Fiery Core, Lava Core, Core Leather and Blood of the Mountain (your own count
includes your bank). Then, for every member with Mining or Blacksmithing, their skill levels and
Thorium Brotherhood standing.

<!-- screenshot: ![Chat reply to .raidguild mats listing materials by carrier and each smith's Thorium Brotherhood standing](images/raidguild-mats.png) -->
### Raid orders and recovery

| Command | What it does |
| --- | --- |
| `.raidguild start ragnaros [leader]` | Send the bots to their Ragnaros spots to wait for the fight. |
| `.raidguild start shazzrah [leader]` | Ranged and healers to their slots on a ring round Shazzrah, held until the pull. |
| `.raidguild start off [leader]` | Cancel every standing order the bots hold. |
| `.raidguild rez [spot] [member]` | Revive the dead of a group at full health and mana. |

#### `.raidguild start <boss|off> [leader]`

`ragnaros` (or `rag`) is the only boss accepted today. See
[Standing orders and boss starts](#standing-orders-and-boss-starts). Replies
`start ragnaros: N bots walking to their spots ...`, and lists any bot more than 250 yards away.
`off` replies `start off: the bots fight the ordinary way again ...`. The leader must be in a
group.

```
.raidguild start ragnaros
.raidguild start off
```

#### `.raidguild rez [spot] [member]`

Revives every dead member of your group (from the console, the group of the named member). `spot`
is `geddon`, `majordomo` or `ragnaros`, the Molten Core regroup spots, and is refused if the group
is on another map. See [Death and resurrection](#death-and-resurrection) for where the dead come
back without a spot. Replies `rez: N of M brought back <where>.`

```
.raidguild rez
.raidguild rez majordomo
.raidguild rez Aldric
```

### Maintenance

| Command | What it does |
| --- | --- |
| `.raidguild reload` | Re-read `raidguild_member` after editing it by hand. |
| `.raidguild resetbinds [name]` | See [Groups and summoning](#raidguild-resetbinds-name). |
| `.raidguild status` | See [Groups and summoning](#raidguild-status). |

#### `.raidguild reload`

Re-reads the roster table and replies `reloaded members=N`. A row that claims a character which no
longer exists is loaded as unprovisioned and logged as an error; provision it again to recreate
the character.

`reload` does not re-read stat weights or builds. Hand edits to `raidguild_stat_weight` or the
build tables are picked up at the next server start, or by any `build save`, `build rename` or
`build delete`, each of which reloads both.

## Database tables

You rarely need to touch these; the commands write them. They are listed for reading, for backups,
and for tuning weights.

### `raidguild_member` (characters database)

One row per roster member.

| Column | Meaning |
| --- | --- |
| `name` | Character name, the key. |
| `race`, `class`, `gender` | As given to `add`. |
| `role` | Role number: 0 auto, 1 melee, 2 ranged, 3 tank, 4 healer. |
| `spec` | Build and weight row name, or empty for the class and role default. |
| `loot_group` | Set with `set ... lootgroup`; not read by the current loot rules. |
| `subgroup` | 0 for anywhere, 1 to 8. |
| `guid` | The character's guid; 0 until provisioned. |
| `account` | The member's own account number (5,000,001 and up); 0 until provisioned. |

If you edit it by hand while the server runs, follow with `.raidguild reload`.

### `raidguild_stat_weight` (world database)

One row per class and spec: what a point of each stat is worth to that spec. Keyed on `class` and
`spec`. Weights only mean something relative to the other weights in the same row; the shipped
warrior tank row, for example, values a point of stamina at 4.

| Column | Stat |
| --- | --- |
| `avg_hit`, `dps`, `speed` | Weapon average damage per swing, damage per second, swing time in seconds. |
| `armor`, `stam`, `spi`, `intellect`, `str`, `agi` | Armour and primary stats. |
| `ap`, `ranged_ap` | Attack power, ranged attack power. |
| `hit`, `crit` | Melee and ranged hit and crit, per percent. |
| `weapon_skill` | Skill with the weapon being used. |
| `defense`, `dodge`, `parry`, `block`, `block_value` | Defense skill, avoidance percents, block value (shield base block included). |
| `spdmg` | Spell damage. Damage to one school counts as `spdmg` when the spec casts that school. |
| `sppen`, `sphit`, `spcrit`, `spheal`, `mp5` | Spell penetration, spell hit and crit per percent, healing, mana every five seconds. |
| `fire_res`, `nat_res`, `frost_res` | Everyday value of resistance; resistance sets override these. |
| `hit_cap`, `sphit_cap`, `weapon_skill_cap` | Total from all worn gear past which that stat is worth nothing; 0 for no cap. |

### `player_premade_spell_template` and `player_premade_spell` (world database)

The talent builds. `player_premade_spell_template` has one row per build: `entry`, `class`, `level`,
`role` (role number) and `name`. `player_premade_spell` has one row per talent rank in the build:
`entry`, `spell` (the talent rank's spell id) and `spend_order` (1, 2, 3, ... for an ordered
build). Entries below 1000 are shipped and read only to the commands; 1000 and up are authored.

## Reference tables

### Race and class numbers

| Race | Number | | Class | Number |
| --- | --- | --- | --- | --- |
| Human | 1 | | Warrior | 1 |
| Orc | 2 | | Paladin | 2 |
| Dwarf | 3 | | Hunter | 3 |
| Night Elf | 4 | | Rogue | 4 |
| Undead | 5 | | Priest | 5 |
| Tauren | 6 | | Shaman | 7 |
| Gnome | 7 | | Mage | 8 |
| Troll | 8 | | Warlock | 9 |
| | | | Druid | 11 |

The pair must be one the game allows: `add` refuses, for example, a gnome paladin.

### Default specs by class and role

What a member with no spec is geared as, and the names the bots' role defaults use. Run
`.raidguild build list` for every build and gear profile on your server.

| Class | Tank | Healer | Melee | Ranged |
| --- | --- | --- | --- | --- |
| Warrior | `protection-pve` | | `fury` | |
| Paladin | `protection-pve` | `holy-pve` | `retribution-pve` | |
| Hunter | | | | `mm-sv-pve` |
| Rogue | | | `combat-swords-pve` | |
| Priest | | `holy-pve` | | `shadow-pve` |
| Shaman | | `resto-pve` | `enhancement-pve` | `elemental-pve` |
| Mage | | | | `frost-pve` |
| Warlock | | | | `sm-ruin-pve` |
| Druid | `feral-bear-pve` | `resto-swiftmend-pve` | `feral-cat-pve` | `balance-pve` |

## Troubleshooting

- **`summon Somename` summoned everyone to the wrong character, or said "not in the world".** The
  first name is the leader. Put your own name first.
- **A member gears like the wrong spec.** Check `add`/`spec` warnings, or `build list` for
  `weights=0` on its build. Without its own weight row it is scored against another row of its
  class.
- **A role or spec change did nothing.** Both wait for the next summon. Use `respec` for the spec;
  dismiss and summon for the role.
- **`gear`, `respec` or a `build` command printed only "queued".** It was run from the console or
  SOAP. Run it in game to see the result.
- **A bot passed on an item it obviously wants.** A person rolled Need, another bot was a better
  fit, it is tank gear and the main tank wanted it, or the bot has no stat weights. With combat
  logging on, the `[BotCombat] roll` line for that bot gives the reason.
- **Bots keep running back to a boss after a wipe.** `.raidguild start off`, then `.raidguild rez`.
- **A member will not enter an instance with the raid.** Check `binds=` in `status`; run
  `resetbinds` for it, and `attune` if the entrance needs a quest or key you have and it does not.
