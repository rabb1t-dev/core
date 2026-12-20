# The party bot update loop, and how to diagnose a bot that misbehaves

For finding *why* a bot did something without reading `PartyBotAI.cpp` front to back. The line
numbers drift with every change, so they are not written here: run the generator.

```
python3 contrib/tools/botloop.py                  # each loop function's exits, gates and dispatches, in order
python3 contrib/tools/botloop.py UpdateInCombatAI # one function
python3 contrib/tools/botloop.py --moves          # every place a bot is moved, by function
```

## Diagnosis, cheapest first

1. `~/cdb flags 30` on the Pi: which bots look wrong over the last half hour. One line per bot;
   nothing printed is good news.
2. `~/cdb why <bot>`: the bot's last fight in about ten lines. It covers damage dealt while in
   reach, stuck moves and the routine that issued them, the gates the tick took, its casts and
   results, a sample of each refusal, and the bot's own `fightsum` for that fight.
3. A targeted query on `bot_log` (`contrib/combatlog/README.md`) for anything the two do not cover.
4. Only then the source, starting from the function `moveby` or `gate` names, located with
   `botloop.py`.

If the answer is still ambiguous, add the field that settles it to the `tick` line and rerun,
rather than reasoning further from what is printed (see the root `AGENTS.md`).

## The shape of one tick (`PartyBotAI::UpdateAI`)

What `botloop.py` prints, and why each part is ordered the way it is:

1. **Guards that end the tick outright**: not in the world, teleporting, leader offline, a watched
   heal to interrupt, a group member to resurrect.
2. **The stalled-move check**: a point move with no progress for a second while the bot has a
   target is cancelled. It runs ahead of every early exit below on purpose. Placed further down,
   it sat behind them and never ran.
3. **Out of combat** (`UpdateOutOfCombatAI`) whenever the bot itself is not in combat, *even with
   a target*. It sets `gate` (usually `groupincombat`), so a tick line with a live target and
   `gate=groupincombat` means the bot has not landed anything yet. It does not mean the rotation
   was skipped.
4. **Target selection**: group focus, off-tank holds, self defence, swarm. A change of target calls
   `AttackStart` and ends the tick.
5. **Positional early exits**: held ground, stragglers, swarm stack, heal and ranged line of sight,
   unpulled neighbours, the leader's trail. Each returns when it moved the bot.
6. **Rear walk and facing**: a rogue or cat that has reached the rear stops, and a melee bot in
   reach facing away turns.
7. **Chase or follow**: runs only when the bot is not moving, or when it is following with a target
   to kill. Inside, the chase starts only from an idle or follow generator.
   - A **point** generator left on the stack therefore blocks the chase. That is the stall in step 2.
   - **Following counts as moving.** Before the exception above, a bot trailing a leader who was
     backing away never turned to fight.
8. **The rotation** (`UpdateInCombatAI`) if the bot is in combat or holds a valid hostile target.
   Its `PB_BAIL_IF` gates come first, then the class rotation. The gate a tick took is `gate=` on
   the next tick line.

`CombatBotBaseAI::BeginChasing` is the single door for chasing. In order, it refuses or adjusts:
- a pinned bot or a held line
- the tank-lead hold: the bot stands still until the tank reaches an unengaged target
- ranged standoff
- the fight anchor
- an ordered detour
- the rogue or cat rear walk: point moves to one yard off the target's edge, which is inside melee
  reach
- otherwise a plain `MoveChase`

## Reading a tick line

| Field | Meaning |
|---|---|
| `mgen` | Current movement generator: 0 idle, 6 chase, 9 point, 15 follow, 19 distancing. |
| `moving` | `!IsStopped()`, which is intent rather than motion. Use `moved`, the yards since the last tick. |
| `moveby` | The function that issued the current point, follow, chase or distancing move. Older logs have `pointby`, for point moves only. |
| `melee` | Auto attack is switched on. It does not mean the bot is in reach. |
| `vdist` | Distance to the victim. Melee reach is about five yards less the two bounding radii, so 4.6 against an ogre is out of reach. |
| `dmg` | Damage dealt since the previous tick line. |
| `gate` | The early return the previous tick took. `none` means the rotation ran. |
| `front` / `behind` | Standing in front by the pull-safety fallback / behind the target. |
| `skips` | Spells the rotation tried since the last line and why `CanTryToCastSpell` refused each: `power`, `immune`, `targetstate`, `casterstate`, `health`, `item`, `indoors`, `outdoors`, `creaturetype`, `effectimmune`, `form`. Spells on cooldown and global cooldown waits are not listed. |
| `path` / `pathshort` | For a point move only: `normal`, `shortcut`, `incomplete`, `nopath` or `nomesh`, and how many yards short of the destination the path ends. `-` otherwise. Also on melee/ranged lines only. |

## Other per-fight lines

- `fightsum`, once per bot per fight, **not throttled**, about three seconds after the bot and its
  group leave combat: duration, damage, healing, seconds with a victim and in melee reach, and the
  top entries of seconds per movement generator (`mgen`) and per gate, counted events (refusals,
  `pointstall`, `aggrogained`/`aggrolost`), cast results, `skips` and `tactics` (`rule@entry:count`).
  Start reading a fight here.
- `tactic`, the first time per fight a `DungeonTactics` rule changed what the bot did: `rule` is
  `nevercontrol`, `burngate`, `ignored`, `selfdefenceonly`, `keepfromaoe`, `anchor`, `standoff`,
  `interruptheals`, `secondthreat` or `healerspot`.
- `resistset`, when a bot dresses for or out of a resistance set near a boss in
  `GetResistGearWants()`: school, target, boss, and its resistance before and after.
- `aggro`, from the group's main tank only: each time a mob fighting the group changes victim, with
  `from`, `to`, the tank's and the new victim's threat and the top four of the threat list.
