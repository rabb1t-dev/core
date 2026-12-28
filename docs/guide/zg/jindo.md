### Jin'do the Hexxer

Jin'do has 320,000 health and no enrage. The fight is lost to his invisible shades when
nobody kills them, and to his healing ward when nobody notices it. The full research is in
[docs/encounters/zg-jindo.md](../../encounters/zg-jindo.md).

**Before the pull**

- Clear everything in front of him first: ten elites within 20 yards, and four more Withered
  Mistresses behind those, one of them patrolling. Any left alive join the fight.
- Bring two tanks, six healers (four of them priests) and at least three mages. Only priests can
  dispel his Hex.
- Wait about 36 yards west of him, around (-11551, -1281). That spot has been checked against the
  server's path data but not walked. Do not wait further west: the pit full of Sacrificed Trolls
  begins there, and they respawn every ten seconds.
- The priests put Shadow Protection on the raid while it waits.
- Have everyone at full mana. `.raidguild status ready` says when they are.

**The pull.** Target him and type `.partybot pull Grav`, with your main tank's name.

**What the bots do**

- The damage dealers turn on a **Powerful Healing Ward** the moment one appears. It heals him 10,000
  every three seconds and has 1,000 health. A **Brain Wash Totem** comes next. It takes over
  one member until it dies, which the bots managed in one to three seconds on most.
- Nobody removes **Delusions of Jin'do**. It is a curse worth about 100 damage a second, and its
  carrier is the only one who can see and hurt a **Shade of Jin'do**. Damage dealers who have it
  leave everything else and kill shades, starting with any that is on a healer.
- Priests dispel **Hex** off the tank before any heal. The second tank stays next on his threat until
  the main tank is back.
- A bot he **Banishes** to the troll pit runs straight back without fighting. The mages burn down any
  trolls that follow it.

**What you do**

- **Never use Remove Lesser Curse in this fight**, on yourself or anyone else. The curse is what lets
  its carrier kill shades. On 2026-12-28 five removals left ten shades alive and wiped the raid with
  him at 28 percent.
- **If you are cursed, kill shades.** They are visible to you for 20 seconds.
- **If you land in the pit, run back** east to the raid, about 70 yards. Frost Nova the trolls first if
  they are on you.
- Help on the ward when it drops, two yards from him.

**What to watch.** Healers dying to Shadow Shock means shades are piling up. They never leave on their
own, so a raid that falls behind on them does not catch up: call it with more than three or four people
down and go again.
