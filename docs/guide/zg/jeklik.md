# High Priestess Jeklik

The bat priestess, on a ledge up the hill on the bat side of Zul'Gurub. This page assumes you have
read [the raiding guide](../raiding.md). It is written from the boss script and Classic Era combat
logs. The bots have not fought her yet.

## Before the pull

- **Clear the bats round her,** on the ledge and on the big floor below it. Anything left alive there
  joins the fight.
- **Bring two tanks and five healers,** three of them priests, with at least four of warriors and
  rogues to kick. Put a shaman in the main tank's party for Tremor Totem.
- **Fight on the floor below her ledge, not on it.** The ledge is about ten yards wide and the casters
  need twenty. The spot is about 45 yards from where she stands, down on the open floor. As an
  Administrator you can go straight to it:

```
.go xyz -12255 -1408 131 309
```

Let everybody catch up, buff and drink.

## The pull

Stand on the spot, target her, and type:

```
.partybot pull Grav
```

Grav goes up until there is a shot, shoots her, and comes back to you. Everyone else holds until she
arrives. Do not use `.partybot attackstart` here: it fights her up on the ledge.

Once Grav has her, step back. You want to be more than twenty yards from her until she is at half health.

## Above half health: the bat

- **Sonic Burst** (20 yards, 2,000 damage and ten seconds of silence) is why the casters and healers
  stand outside twenty yards in a ring.
- **Screech** fears everyone within five yards, 12 seconds in and every 30 after that. The tank she is
  not on walks out just before it and takes her when the other tank runs. **A tank walking away from
  her for a few seconds is meant to happen.** Shamans keep Tremor Totem down and a priest dispels the
  fear off a tank first.
- **Charge** goes to the nearest person more than about ten yards away. On this server it hits hard.
  Do not be the nearest.
- **Six bats** arrive at 40 seconds and go for random people. The mages burn them with area spells and
  the raid kills them before going back to her. If you are a mage, help.
- The tank faces her away from everyone for Swoop.

## Below half health: the priestess

She drops out of bat form and **forgets all her threat**. The bots stop until a tank has her again.
Stop with them.

- **Great Heal** gives her back about a third of her health and takes four seconds to cast. The first
  comes about 20 seconds in. Two bots with an interrupt wait on her for it.
- **Mind Flay** burns up to five people for ten seconds. The bots interrupt it too.
- **Fire** falls on the floor from bats overhead that cannot be targeted. The bots step out of it. A
  patch reaches ten yards from its middle, so go well clear.
- Shadow Word: Pain is dispelled. Curse of Blood does nothing worth a cast and is left on.

## What to watch

| You see | It means |
| --- | --- |
| She runs at a healer around 12 seconds | The second tank was not second on her threat. Give the tanks longer before you start casting |
| A second wave of bats, at 1:45 | Not enough damage. Bring fewer healers, or more casters |
| Her health jumps up by a third | A Great Heal landed. Bring more rogues and warriors |
| Healers out of mana below half | Bring a sixth healer |

After the fight, `~/cdb fights` on the server lists it, and the bots' reasons are in the same database.
How the bots decide all this is in [the encounter notes](../../encounters/zg-jeklik.md).
