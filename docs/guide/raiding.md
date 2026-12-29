# Raiding with the bot guild

This guide walks through running a raid with bots, using Molten Core and Onyxia's Lair, the two
raids this fork clears, as the worked examples. It ends with a short section on the five and ten
man dungeons.

It assumes you have read [`party-bots.md`](party-bots.md), which explains the `.partybot` commands
and what every bot does on its own (following, eating, looting, dying), and that you have a raid
guild roster. Building and managing the roster is in [`raid-guild.md`](raid-guild.md); this guide
uses only the parts of `.raidguild` a raid night needs.

All commands here need an Administrator account.

## Before the first raid

- **A roster at level 60.** Thirty nine members fill a forty-person raid with you in it. You can
  raid with fewer; the tactics scale to who is there.
- **At least two tanks, and a ranged weapon on the main tank.** The main tank is the living tank
  with the lowest character id, normally the first tank you created. Several openers rely on the
  main tank shooting the pull, and Garr's opener is skipped entirely if the main tank has nothing to
  shoot (see [Garr](#garr)).
- **The classes the fights lean on.** Warlocks banish Garr's adds. Mages polymorph Majordomo's
  healers and remove curses. Priests (and shamans' Purge, on Horde) free a raid member from Dominate
  Mind. On Horde, a shaman healer in the main tank's party carries the totem the main tank stands in
  on Ragnaros and the Tremor Totem on Onyxia.
- **Fire resistance gear for the tanks,** in their bags, for Ragnaros. See
  [Resistance gear](#resistance-gear).
- **Consider the house rules.** Several make solo raiding practical. See [House rules](#house-rules).

## Assembling the raid

Stand somewhere safe outside the instance and type:

```
.raidguild summon
```

With no names, every provisioned member not already in the world is summoned to you. The group is
made first, promoted to a raid if it will hold more than five, and set to group loot with an
uncommon threshold (a group you already lead keeps its own loot settings). Members arrive over the
next few seconds.

To summon only some members, **put your own name first**, because the first name is read as the
character to summon to:

```
.raidguild summon Yourname Grav Vexa Patch Moxy
```

To check who has arrived, type `.raidguild status`. Each line shows a member, whether it is in the
world, its map, and the subgroup it is in against the one it is rostered for.

To seat members in raid subgroups, give one line per group:

```
.raidguild subgroup 1 Grav Patch Rook Aethis Jasmine
.raidguild subgroup 2 Vexa Slam Thorn Ember Sorrel
```

The roster remembers it, and summoned members are moved within a second. A member whose wanted
subgroup is full stays where it is, without an error. Party makeup matters for buffs and totems, so
put each tank with a healer, and on Horde, a shaman in the main tank's party.

When the night is over, `.raidguild dismiss` logs every summoned member out, which also saves them.

<!-- screenshot: ![The raid frames after .raidguild summon, eight subgroups filled](images/raidguild-summon-raid-frames.png) -->
## Attunement

Entry conditions are checked for every character that walks through the door, bots included. You
do the attunement once; the guild copies it from you:

```
.raidguild attune
```

Every summoned member is given each quest and item an instance doorway asks for that you have and
it lacks. Run it after your own attunement and with the raid summoned (offline members are counted
and skipped).

| Raid | What the door checks |
| --- | --- |
| Molten Core | Quest 7848 or 7487 completed (Attunement to the Core) |
| Onyxia's Lair | Drakefire Amulet (item 16309) in your bags |

Entering a raid instance also needs a raid group, attuned or not.

## Getting in

Walk into the instance. Bots on another map are fetched to you at once, so the raid follows you in
within a moment. Inside, they trail you in formation and are fetched only if they stall more than
100 yards behind (see [the leash](party-bots.md#catching-up-the-leash)).

Each summoned member is cleared of personal instance binds, so the whole raid lands in your copy of
the instance.

## Resistance gear

For a fight where raids changed into resistance gear, tell the bots to put theirs on:

```
.raidguild resist on
.raidguild resist off
```

`on` picks the nearest boss on your map that calls for a resistance set (or the map's first, if none
is up yet). Bots out of combat change at once; a bot in a fight changes when it ends, since armour
cannot be changed in combat. The reply lists who is dressing and their resistance target.

| Boss | School | Who dresses | Target from gear |
| --- | --- | --- | --- |
| Ragnaros | Fire | Tanks | 255 |
| Vaelastrasz (Blackwing Lair) | Fire | Everyone | 255 for tanks, 100 for the rest |
| Firemaw (Blackwing Lair) | Fire | Tanks | 200 |

The targets leave room for a Fire Resistance Aura or Totem, which adds 60 on top. Onyxia has no
entry, because no source showed raids changing clothes for her.

While a set is on, a bot wears resistance pieces of any armour weight, so a warrior tank puts on
leather or cloth fire resistance if it scores higher for the set. A bot can only wear what it carries. Put fire resistance pieces in the tanks' bags first, with
`.raidguild give` or a trade (see [`raid-guild.md`](raid-guild.md)). `off` puts everyone back in
their everyday gear.

## Pulling trash

Clear trash one pack at a time:

1. Stand where you want to fight, back from the pack.
2. Target a mob in it and type `.partybot pull`.
3. The puller (the main tank, if it has a gun or bow) shoots it and runs back. Everyone else holds
   where they stand until the pack arrives, then fights.
4. When it is dead, wait for the bots to eat and drink before the next pull.

`.partybot attackstart` sends everyone straight at the target instead. It suits a pack that is
already coming, or a fight you want to take where it stands.

What the bots do with Molten Core's trash, without being told:

| Trash | What the bots do |
| --- | --- |
| Elite packs (Molten Giants and Destroyers, Lava Annihilators, Firewalkers, Flameguards, Firelords, Lava Elementals, Lava Reavers, Lava Surgers, Ancient Core Hounds, Flamewaker Protectors) | The main tank keeps the kill target; each other tank takes one of the rest and keeps it |
| Flamewaker Priest | Killed first and interrupted from the first cast: it heals the pack |
| Firewalker | Killed early; Fire Resistance Totem down for its Fire Blossom |
| Flameguard, Lava Elemental, Ancient Core Hound, Lava Reaver, Flamewaker Protector | Faced away from the raid by the tank; everyone else keeps off the front |
| Flameguard, Molten Giant, Molten Destroyer, Flame Imp | Casters and healers stand outside the mob's area pulse |
| Core Hound packs | Piled on one tank and brought down together with area spells, so none stands back up |
| Flame Imp packs | Killed with area spells (Blizzard and the like) from outside Fire Nova's ten yards |

Shamans keep a Fire Resistance Totem down for the whole instance where it helps, and Tremor Totem
where a fear is coming.

## Starting a boss

Most bosses start like trash: target the boss and type `.partybot pull` (or `.partybot attackstart`).
The tactics for each boss switch on by themselves once the fight starts. Three things are
different:

- **Garr** starts with a planned opener when you use `attackstart`. See [Garr](#garr).
- **Baron Geddon and Shazzrah** patrol near each other. An attack order is refused while one is
  within 80 yards of the other (Geddon also checks Golemagg), with a reply telling you to wait.
- **Ragnaros** has a formation the raid walks into before he can be hit, started with
  `.raidguild start ragnaros`.
- **Shazzrah** has a pre-pull ring, started with `.raidguild start shazzrah`.

### `.raidguild start`

```
.raidguild start ragnaros
.raidguild start shazzrah
.raidguild start off
```

`start ragnaros` (or `rag`) sends every bot to its spot in the Ragnaros plan and has it wait there
until he can be fought. The plan would be taken up anyway once he is fighting, but the opening gives
no time to walk: he is summoned immune, kills Majordomo, and turns on the raid seconds later. Giving
the order first means everyone is in place before that.

- Bots more than 250 yards from his spot are named in the reply and go when they come inside it.
- The order ends when Ragnaros dies.
- `start off` cancels it, and with it every other standing order (attack orders, holds, openers).
  The automatic plan is then off as well until the next `start`.
- `.partybot cometome` also cancels it. Give `start ragnaros` again afterwards.

`start shazzrah` (or `shaz`) sends every ranged bot and healer to its own slot on a ring 37 yards
round Shazzrah, just outside Arcane Explosion, and holds it there until he is pulled. Melee and tanks
stay with you. Each bot picks ground it can reach without walking into his aggro range. Buff first:
a bot holding its slot does not buff. When they have stopped, send the tanks in with an attack
order, not `.partybot pull`: he should be fought where he stands, in the middle of the ring. In the
fight each bot keeps to the same slot, so the decursers and healers stay spread round him.

Ragnaros is the only boss with a fixed formation so far.

## Molten Core, boss by boss

What follows is what the bots do. It is read from `src/game/PlayerBots/DungeonTactics.cpp` and the
bot AI, which were written from the boss scripts, the world database and Classic Era combat logs.

**On every fire fight,** shamans put down Fire Resistance Totem. **On every boss,** anything a boss
puts on the raid that can be dispelled is dispelled by whoever can (curses by mages and druids,
magic by priests and paladins, and so on).

### Lucifron

- His curses and Impending Doom are removed by whichever bots can.
- A raid member under his Flamewaker Protectors' Dominate Mind is freed with Dispel Magic or Purge.
  Tremor does not break a charm.
- The Protectors' cleave is a frontal cone the tank turns away.

### Magmadar

- Shamans keep Tremor Totem down for Panic, his area fear, and Fire Resistance Totem for the rest.
- Lava Bomb leaves fire on the floor as a trap object; bots see it and step out. A wipe here used to
  be the raid standing in it.
- Hunters fire Tranquilizing Shot at any target carrying an enrage effect. Whether his Frenzy is
  that dispel type was not checked for this guide.

### Gehennas

- His two Flamewakers die before he does.
- Rain of Fire is on the floor; bots step out of it.

### Garr

Garr walks a patrol with eight Firesworn in a ring around him, and touching any of them brings
nearly the whole pack at once. So the pack is brought to the raid.

To start it, gather the raid on the side you came from, target Garr, and type:

```
.partybot attackstart
```

The reply is: "Opening on Garr: tanks and warlocks take their places, the main tank pulls the pack
back to them, warlocks banish as it comes. Stay where you are."

1. The off-tanks and warlocks take places, every pet held.
2. The main tank goes to a spot 30 yards from the nearest point of Garr's patrol and shoots him when
   he pauses there, then walks back. Garr arrives first; the Firesworn follow into the tanks.
3. Each warlock banishes one Firesworn on its way in and keeps it banished, chaining the next
   Banish as the last runs out.
4. The off-tanks take the free Firesworn off the main tank, one each.
5. The raid, which never moved, joins once the pack is pulled.

During the fight:

- Firesworn die one at a time, before Garr, with no area spells on them. Each explodes on death
  (Eruption, 15 yards), and two dying together on the same melee was the wipe.
- Casters and healers stand 19 yards from any Firesworn that is not banished.
- The parties in Garr's melee get Fire Resistance Totem.
- With Garr dead, warlocks release their banished adds one at a time.

**The opener needs a main tank with a gun, bow or crossbow.** Without one it is skipped and the
order becomes a plain attack, which this pack punishes. Giving the order a second time during the
opening does not restart it.

<!-- screenshot: ![The Garr opener: the main tank shooting Garr, off-tanks and warlocks waiting behind](images/mc-garr-opener.png) -->
### Baron Geddon

- Casters and healers stand outside Inferno and Armageddon (20 yards from him). When Inferno is up,
  bots inside it walk out.
- The Living Bomb carrier runs out of the raid; everyone else keeps 18 yards from the carrier.
- Shamans put down Fire Resistance Totem.
- His patrol passes Shazzrah. An attack order on Geddon is refused while he is within 80 yards of
  Shazzrah or Golemagg, which allows the pull for roughly two minutes of every three and a bit.

### Shazzrah

- Casters and healers stand outside Arcane Explosion's 30 yards, each on its own slot of the ring
  round him, so decursers and healers reach every side. `.raidguild start shazzrah` sets the ring
  up before the pull.
- Healers cast instants (Renew, Power Word: Shield, Rejuvenation) while walking out or along the ring.
- Counterspell (45 yards, every 16 to 21 seconds) locks out whatever is being cast. Priests and
  druids, and half the shamans and paladins, keep cast-time spells out of the window it is due in.
- His curse doubles magic damage taken, and the melee standing in Arcane Explosion die to it. Mages
  walk to cursed melee to remove it.
- Shamans Purge Deaden Magic off him.
- Gate of Shazzrah wipes his threat. After each one, nobody but the tank touches him until the tank
  has him back.
- An attack order is refused while he is within 80 yards of a living Baron Geddon.

### Golemagg the Incinerator

- **Core Ragers are ignored.** They cannot be killed while Golemagg lives, and dragging one more
  than 100 yards from him resets the fight.
- Tanks hold the Ragers 35 to 45 yards from Golemagg, past the 30 yards at which his aura buffs them,
  on the healers' side of him, one either side of the line to the healers. The main tank holds
  Golemagg.
- Two healers are assigned to each Rager holder and walk to within 30 yards of it if it is out of
  reach.
- `.tele golemagg` (a GM teleport added to the world database) puts you at the raid's waiting spot,
  59 yards east of him; the bots follow you in.
- Shamans put down Fire Resistance Totem.

### Sulfuron Harbinger

- His four Flamewaker Priests die first, even if the order you gave was on Sulfuron. Their Dark
  Mending heals faster than a raid on him can hit.
- Each off-tank takes one priest; the main tank takes Sulfuron. Priests are immune to Banish.
- Dark Mending is interrupted from the first cast.
- The off-tanks walk their priests 20 to 30 yards from Sulfuron, so the melee killing them are out
  of Hand of Ragnaros (ten yards round him, a stun).
- Ranged and healers keep 11 yards from each other, so Flame Spear's splash finds one of them.

### Majordomo Executus

Majordomo cannot be killed. The encounter is won when his eight adds, four Flamewaker Healers and
four Flamewaker Elites, are dead. An attack order on him is treated as an order on them.

- The main tank holds Majordomo.
- Healers die first. Mages polymorph the Healers waiting their turn.
- Pull at full mana: run `.raidguild status ready` and wait for YES. The fight is a healer-mana
  race; pulled at 75% the healers ran dry at 60 seconds, against 140 on a kill pulled at 86%.
- Warriors hold the Elites at four fixed spots on the raid's side of the room, far enough apart that
  no Blast Wave reaches a second holder.
- Casters and healers stand 21 yards from the Healers (Shadow Shock) and outside the Elites' ten
  yards. Nobody uses area spells on the adds.
- Bots keep out of the coal pit in the middle of the room, where nothing can be seen from the floor,
  and step out of Hot Coal.

When the adds are dead he leaves for Ragnaros's lair, and his chest appears. Bots do not open
chests; to hand an item to a bot, open the chest and use `.raidguild loot <member> [item]` (see
[`raid-guild.md`](raid-guild.md)).

### Ragnaros

Ragnaros never moves, so the fight is where everyone stands.

To start it:

1. Walk the raid into his lair.
2. Type `.raidguild resist on` (the tanks put on fire resistance) and `.raidguild start ragnaros`.
3. Wait for the bots to reach their spots.
4. Talk to Majordomo to summon Ragnaros.

The plan:

- **Tanks** stand on an arc 20.3 yards from his centre, the main tank at its own slot. That is
  inside his melee reach and outside Wrath of Ragnaros (18 yards), so the knockback throws nobody.
- **Melee damage dealers** stand behind him on the same arc, where nothing is parried or blocked,
  on ground clear of the lava behind them.
- **Healers and ranged** stand on fixed, spread spots 28 to 50 yards out, chosen so Intense Heat
  catches as few as possible. When it throws them, they walk back. On Horde, the shaman in the main
  tank's party heals from a spot where its Fire Resistance Totem reaches him.
- **Wrath of Ragnaros wipes his threat.** The tank holding him taunts him back, and everyone else
  waits for that. The other tanks stand by on the arc without attacking, and take over only if the
  holding tank dies or is thrown out of reach.
- **Sons of Flame**, while he is submerged: each burns mana from everyone within ten yards, so a
  warrior takes each one off the casters and brings it to the main tank, who waits on his spot. They
  are fought the ordinary way, piled on him.
- **Lava Burst** erupts at one of nine fixed points and splashes 35 yards. Every spot in the room
  is in reach of one to three of them, so it cannot be stood out of; it is healed through. It was
  the largest damage source on the first kill (190,000).
- **Lava.** The bots' paths avoid lava, and walks that the navigation mesh would route through the
  shallow lava on the west side go by checked waypoints instead.
- **Potions.** The tank holding him drinks Greater Fire Protection at the pull and again whenever the
  absorb has been used up and the potion is ready.

<!-- screenshot: ![The bot raid in formation on Ragnaros: tanks on the arc, healers and ranged spread](images/mc-ragnaros-formation.png) -->
**After a wipe on Ragnaros,** he stays up, out of combat and attackable, and pulls anyone within about
23 yards. `.raidguild rez ragnaros` brings the raid back 77 yards north of him. With a start order
still standing, the bots wait at spots outside his reach until the tank who holds him is told to go:
target him and give `.partybot attackstart`. That tank pulls; the rest follow once he is fought. This
re-pull is how the code is written to work; it has seen less testing than the first pull.

## Onyxia's Lair

### Before the pull

- Clear the warders in the tunnel. On this server, pulling Onyxia no longer respawns dead warders,
  so a cleared tunnel stays cleared. A warder that wanders into the fight is killed before anyone goes
  back to her.
- Gather the raid inside the room at the tunnel end (the south end), about seventy yards from her and
  clear of the egg pit on that side.
- Bots carry Greater Fire Protection Potions (any bot of level 48 or more is handed them).

### The pull

Target Onyxia and type:

```
.partybot pull Grav
```

with your main tank's name (or with no name, if the main tank is your standing puller or has a ranged
weapon). The main tank opens and takes her to the north rim of the platform, so her front faces the
wall and her tail faces the middle. Nobody else damages her until the main tank has built up threat
(about three Sunders and a few swings); after twelve seconds the raid goes to its places regardless.

### What the bots do

The whole fight runs from one plan shared by every bot: where each one stands in the phase the fight
is in. A bot walks to its spot, stands on it and fights from it, and moves only when the phase
changes, she moves somewhere new, or its spot becomes dangerous.

**Phase 1 (above 65%).**

- The main tank holds her on the north rim. Melee stand on her flanks, outside Flame Breath's front
  cone and Tail Sweep's rear cone. Rogues get the side nearest her back. Hunters stand past Auto
  Shot's minimum range.
- Casters stand 28 yards or more from her, healers about 32.
- Damage cooldowns are saved for phase 3. Phase 1 damage only builds threat against a tank whose
  threat Knock Away keeps cutting.

**Phase 2 (in the air, 65% to 40%).**

- Ranged and healers spread nine yards apart, because her Fireball splashes eight yards, within
  range of where she hovers and as far as possible from the lane she would breathe down.
- When she starts a Deep Breath, anyone in its lane moves out of it.
- Tanks and melee kill whelps from two camps, one by each egg cave, out of the breath lane. Anyone
  her Fireball sets alight walks away from the others until it burns out.
- Ranged pay no attention to threat on her in the air; Fireball wipes its target's threat anyway.
- Mages keep Fire Ward up; everyone drinks Greater Fire Protection when its absorb is gone.

**Phase 3 (below 40%, landed).**

- Bellowing Roar fears the room. On Horde, the shaman in the main tank's party keeps Tremor Totem in
  reach of the main tank.
- Bots keep clear of the lava fissures her roar wakes.
- She is fought in the north, where she was in phase 1. If she lands in the south, or a fear sends the
  main tank off and she follows, he walks her back and the raid waits for her there. She cannot be
  taunted, so he goes to where she will land before she comes down.
- Off-tanks take the whelps that keep coming. All the melee fight her; for any whelp loose on a healer
  or caster, the two nearest melee kill it and go back to her.
- There is no need to give the attack command again. Each one pulls every bot off its spot for a moment.
- Damage cooldowns go now. Warriors hold Death Wish, which makes them easier to fear.

<!-- screenshot: ![Onyxia airborne, ranged and healers spread out of her breath lane](images/onyxia-phase2-spread.png) -->
### Loot

The Head of Onyxia drops as usual. With the house rule
`sql/house-rules/20261224000000_world.sql`, its turn-in can be repeated, so every kill gives you the
reward choice and Rallying Cry of the Dragonslayer. Hunter bots need the Mature Black Dragon Sinew,
which only a hunter can loot.

## Zul'Gurub

A twenty player raid. The bots have rules for every boss and for the trash, written from the server's
scripts and Classic Era combat logs. **Nobody has fought any of it with them yet**, so expect the first
pull of each boss to teach us something. Each page says what to bring, how to start and what to watch.

| Fight | Notes |
|---|---|
| [Trash](zg/trash.md) | One pack at a time, and Gurubashi Berserkers on their own |
| [High Priestess Jeklik](zg/jeklik.md) | The bat. Interrupts in the second half |
| [High Priest Venoxis](zg/venoxis.md) | The snake. The tank moves him out of his poison |
| [High Priestess Mar'li](zg/marli.md) | The spider. Clear her hollow first |
| [Bloodlord Mandokir](zg/mandokir.md) | If he watches **you**, stop everything until it ends |
| [Edge of Madness](zg/edge-of-madness.md) | Needs an item to open. Which boss it is changes every two weeks |
| [Gahz'ranka](zg/gahzranka.md) | Fished up |
| [High Priest Thekal](zg/thekal.md) | The tiger. He and his two zealots die together |
| [High Priestess Arlokk](zg/arlokk.md) | The panther. Everyone inside before the gong |
| [Jin'do the Hexxer](zg/jindo.md) | Priests for his Hex |
| [Hakkar](zg/hakkar.md) | Last, after all five high priests |

One group does for most of it, with you as the twentieth:

```
.raidguild summon Yourname Grav Vexa Patch Slam Rattle Astra Hylix Jasmine Pris Humbug Crumble Scribble Null Crackle Trix Ping Plox Etti Void
```

That is three tanks, two damage warriors (Slam carries a shield), six healers, two rogues, four mages and
two warlocks. Trade the melee for ranged at Hakkar, and the damage warriors for rogues and
a seventh healer at Mandokir.

## World bosses

### Lord Kazzak

Kazzak stands in the Tainted Scar, the crater in the south-east of the Blasted Lands. He respawns 3 to 7
days after a kill. He has 366,000 health and **enrages three minutes after the pull**: from then on
his Shadow Bolt Volley comes every second and the raid dies, so the fight is a race. The full
research is in [docs/encounters/lord-kazzak.md](../encounters/lord-kazzak.md).

**Before the pull**

- Bring the whole forty. Everyone in a hundred yards of him takes his Volley every four to six
  seconds, about 750 shadow each.
- He patrols a loop. Its south half runs within a few yards of elite demon camps (Dreadlords,
  Felguards, Manahounds, Doomguard Commanders). Pull him where he stops for two minutes, about 35
  yards south of the spot he spawns on (-12260, -2442). The nearest demon is more than a hundred
  yards from there. Wait with the raid about 55 yards south-west of it, around (-12295, -2400)
  (`.go xyz -12295 -2400`), which is out of his 20 yard aggro radius wherever he is on the loop.
  That spot has not been walked yet: if it is uneven or in water, move along the same line.
- Have everyone at full mana. `.raidguild status ready` says when they are.
- Within 110 yards of him the bots stand down their pets and totems themselves: shamans recall
  their totems and drop none, hunters and warlocks dismiss their pets. Every pet or totem he kills
  heals him 70,000. **Do not bring a pet or a totem yourself.**
- The priests put Shadow Protection on the raid while it waits there.
- Seat one priest in each party. Prayer of Healing heals only the caster's party, and healer mana
  is what this fight runs out of first. Bring the druid (decurse) and a second tank if you can.

**The pull.** Target him and type `.partybot pull Grav`, with your main tank's name, once he has
stopped at the north end.

**What the bots do**

- Healers dispel **Twisted Reflection** before any heal. Each hit its carrier takes heals him
  25,000, and on the tank that is every swing.
- Mages and the druid decurse **Mark of Kazzak**. It drains a caster's mana and, once the mana is
  gone, blows up for 4,000 on everyone within 15 yards.
- Nobody dispels his Thunderclap. It is only a slow, and dispelling it is mana the healers need.
- Everyone but the main tank stays behind him, out of his Cleave.
- A priest walks to anyone with Twisted Reflection who is out of dispel range.
- Someone carrying the Mark drinks a potion or rune when their mana runs low, and walks clear of
  everyone if it gets close to empty.
- Nobody uses Reincarnation, a soulstone or Rebirth while he is alive; each death in his reach heals
  him. Off-tanks stay second on his threat in case Grav dies.

**What to watch.** Anyone who dies heals him 70,000 too. If he is still above a third at two
minutes, the enrage is close: pull the raid out of a hundred yards before 3:00 rather than lose
everyone.

### Azuregos

See [his own page](world-bosses/azuregos.md).

## Wipes and recovery

### Calling it

If a fight is lost, type `.partybot wipe`. Every living bot dies on the spot, without using a
soulstone or Ankh, and recovery starts at once instead of after the last bot falls.

### `.raidguild rez`

The fastest way back after a wipe:

```
.raidguild rez
.raidguild rez geddon
.raidguild rez majordomo
.raidguild rez ragnaros
.raidguild rez hakkar
```

Every dead member of your group comes back at full health and mana.

- **With no spot named,** they come back where they died, unless a living boss is within 100 yards
  of one of the dead. Then they come back beside you, if you are alive, out of combat, at least 55
  yards from the boss and within 200 of it; otherwise at the first point 55 yards clear of the boss along the path back
  towards the entrance (ground the raid has already cleared); otherwise at the entrance.
- **After a wipe on Hakkar,** they come back at the south end of his platform, 46 yards from where he
  stands, without naming a spot. He has to have stopped fighting first; until then the rule above applies.
- **With a spot named,** they come back there. The spots are places a raid has waited between pulls
  in Molten Core: `geddon` (the causeway north of Shazzrah's plateau), `majordomo` (the approach to
  his room) and `ragnaros` (77 yards north of him); and in Zul'Gurub, `hakkar`.
- **If you are dead too,** type it into raid or party chat. A ghost cannot speak, but the server reads
  the command first. You are revived with everyone else.

The reply says how many were brought back and where: `rez: 39 of 40 brought back on the way in,
clear of the boss.`

<!-- screenshot: ![Chat after a wipe: the .raidguild rez reply and the raid standing up clear of the boss](images/raidguild-rez-after-wipe.png) -->
### Releasing and running back

You do not have to use `rez`. Release your spirit as normal: the bots release with you, walk back
behind your ghost, and wait at their bodies until you are alive again, so the raid stands up
together. A bot that cannot get back takes the spirit healer after a timeout. The full order of what
a dead bot does is in [`party-bots.md`](party-bots.md#death-and-recovery).

### After any wipe

- **Standing orders can outlive a wipe.** A boss resets alive, so an attack order on it would send the
  raid straight back in. `.partybot cometome` cancels every order and gathers the raid on you.
- **Let them drink** before the next pull.
- **Durability.** Bots lose durability on death and do not repair. See
  [`party-bots.md`](party-bots.md#durability-and-repair).

## Loot

The summon sets group loot with an uncommon threshold. Bots roll on everything at or above it:

- **You come first.** Bots wait for your roll, and if you roll Need they all pass.
- **Main tank priority for tank gear only.** An item that is tank gear and an upgrade for the main
  tank goes to the main tank; every other bot passes. A weapon or a piece that is mostly damage is
  rolled for like anything else.
- **Thunderfury parts** (both Bindings of the Windseeker, from Garr and Baron Geddon, and the Essence
  of the Firelord from Ragnaros) go to the main tank only.
- **Set pieces** are rolled for by every bot of that class that does not have the piece yet.
- **Everything else** goes by need: a bot needs an item only if its stat weights say it is an
  upgrade and no other bot in the roll gains clearly more. Otherwise it passes.

Bots wear what they win once they are out of combat, and keep it. Full detail is in
[`party-bots.md`](party-bots.md#looting-and-loot-rolls).

## House rules

A few optional database changes depart from 1.12 to make one player with a bot raid practical. None
is applied by `sql/migrations`; apply the ones you want from `sql/house-rules/`. The full list, with
what each changes against real 1.12, is in
[`sql/house-rules/README.md`](../../sql/house-rules/README.md). The ones that matter most here:

| File | What it changes | Why it helps |
| --- | --- | --- |
| `20261224000000_world.sql` | Head of Onyxia turn-ins are repeatable | Every kill gives the reward choice and the Rallying Cry buff, not only the first |
| `20261224010000_world.sql` | Eternal Quintessence on a five minute cooldown, not one hour | Dousing Molten Core's runes does not wait on an hour-long cooldown |
| `20261001024500_world.sql` | Moderator accounts can use most `.partybot` commands | Command a raid without an account that can also ban players and shut the server down |
| `20261127201100_world.sql` | General Drakkisath gains a frontal Flame Breath | A deliberate departure in Upper Blackrock Spire; the bots handle it as a frontal cone |

The rest raise Argent Dawn reputation gains.

## Five and ten man dungeons

All of the five and ten man content has been cleared with bots. The same commands run a dungeon: a
party of bots instead of a raid, and `.partybot pull` one pack at a time.

### Making a party

From `.partybot add`, at your level:

```
.partybot add tank
.partybot add healer
.partybot add dps
.partybot add dps
```

Name classes if you want a particular makeup: `.partybot add priest healer`,
`.partybot add mage`, `.partybot add shaman healer` (Horde). Or summon specific raid guild members:
`.raidguild summon Yourname Grav Aethis Thorn Ember`.

Then:

1. Walk in. The party is fetched to you as you zone.
2. Pull with `.partybot pull`, one pack at a time, from a spot you have cleared.
3. Let them eat and drink between pulls.
4. Pull bosses the same way. The tactics below switch on by themselves.
5. If the party disengages from a fight for any reason (the mob resets, a summon takes aggro), give
   the order again. An order is not repeated for you.

### Instances with tactics

These instances have an entry in `DungeonTactics.cpp`. Elsewhere bots fight with their ordinary rules,
which handle most dungeons.

| Instance | What the bots handle |
| --- | --- |
| Wailing Caverns | Druids of the Fang killed first and interrupted; the Disciple of Naralex protected during his event; Tremor Totem for the fears |
| Shadowfang Keep | Archmage Arugal: bots answer Void Bolt by breaking line of sight, and do not chase his teleports back up to his platform |
| Razorfen Downs | Belnistrasz protected through his four minute channel and the waves; Geomancers killed first |
| Zul'Farrak | The pyramid event held at the top of the stairs; Sergeant Bly and his group protected; Zum'rah's ward and totems killed |
| Maraudon | Ranged positions outside the ten yard cones and Princess Theradras's Dust Field; Noxious Cloud on the floor avoided; kill order for the Lashers, Vines and Noxxion's Spawn |
| Sunken Temple | Totems and healing wards killed first; mob healers interrupted; Nightmare Suppressors intercepted in the Avatar of Hakkar event |
| Blackrock Depths | Anvilrage Medics killed first; Commander Gorshak protected; Ambassador Flamelash's Burning Spirits intercepted; Lord Incendius's Fire Storm avoided; Princess Moira left alone (she is interrupted, not killed) so the quests that need her alive work |
| Stratholme | Baron Rivendare's skeletons and the Broken Cadavers intercepted and never crowd-controlled; Crypt Scarabs ignored; healers placed out of Unholy Aura |
| Blackrock Spire | Upper Blackrock Spire: positions outside Pyroguard Emberseer's and The Beast's novas and roars, breath cones for Gyth and Drakkisath, the Rookery eggs avoided. Bots join the Blackrock Altar ritual when you click it |
| Scholomance | Per-boss positions and kill orders; Jandice Barov's illusions ignored |

Two things no tactic makes safe, because they are pulls you have to plan: in Sunken Temple, aggro on
Jamma'lan or the Shade of Eranikus pulls the rest of their room, and in Blackrock Depths, Emperor
Thaurissan calls the throne room for help every twenty seconds. Clear those rooms first.
