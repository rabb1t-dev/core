# High Priestess Arlokk (Zul'Gurub)

Status: logic written (2026-12-27); not compiled, not independently reviewed, not deployed.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14515 | High Priestess Arlokk | 3 (world boss) | 63 | 279,825 (2,665 x 105, class 2); the same number in every Era kill | `boss_arlokk` | 0 (all in the script) | Melee 118.8 x 15 = ~1,780 per 2.0 s swing before armour, x1.35 in panther form. Armour 2,920. Resists 15 in each school but holy. Detection 20 yd. `immunity_flags` 12 (stat and cast speed): she can be taunted |
| 15101 | Zulian Prowler | 0 (non-elite) | 60 | 3,052 | `mob_prowler` | 0 | Melee ~97 per 1.6 s before armour, Thrash (3391) every 5-9 s, Sneak (22766) |

- **Script:** `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_arlokk.cpp`; encounter slot `TYPE_ARLOKK` in `instance_zulgurub.cpp`. Her death casts 24693 and takes a stack of power off Hakkar.
- **How she is summoned:** she has no spawn row. The **Gong of Bethekk** (gameobject 180526, guid 28667, at -11569.2 -1627.9 41.3) runs event 9066, which summons her at (-11540.7, -1627.7, 41.3), 28 yards east of the gong, for 15 minutes. The gong does nothing while the encounter is in progress or done. She then waits for somebody inside her aggro range, about 23 yards for a level 60.
- **The door:** a Forcefield (180497) at (-11501.9, -1614.8, 44.6) shuts when she is pulled and opens when she dies or evades. Anybody still outside is locked out.
- **After a wipe** she walks home, the gong respawns, the door opens and she despawns: ring it again.
- **Prowlers:** two every 5 s from the pull, from (-11532.8, -1649.7) and (-11533.0, -1606.5), 22 yards either side of her, for as long as fewer than 30 are alive, in all of her forms and while she is gone. They despawn 15 s after leaving combat.
- **Neighbours:** Zulian Panthers, Hakkari Shadow Hunters and Blood Drinkers (elite) stand on the terraces round the court, 8 to 30 yards above its floor (z 41). Clear what can be reached before ringing.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Troll form, first | | 0-35 s | 0-34 s in all seven kills | [1]: she vanishes "about one minute" in | Matches |
| Vanish | `EnterVanish`: invisible, not selectable, **every threat entry to zero** | 35 s in, for 35-50 s; again 75 s after each return | Gone at 34-35 s, back at 78-86 s (44-52 s) | [1] [2]: vanishes, several times a fight | Matches |
| Return | `Ambush`: teleports 4 yd behind a **random** player, casts Backstab (15582) on them and attacks them | In panther form | Returns in panther form on somebody other than the tank | [1]: her opener can kill a cloth healer | Matches |
| Panther form | 24190, melee +35% | 45 s | 27-40 s (last panther cast at +26 to +38 s, first troll cast at +40 to +46 s) | [1]: returns as a panther | Matches |
| Troll form, second | | 30 s, and she keeps the panther form's +35% melee until she resets | Not separable: kills end here | | Server slightly harder |
| Shadow Word: Pain | 24212, magic, 704-796 shadow every 3 s for 18 s | On her victim, troll form. 8 s, then every 15 s | 5-10 s first, 7-15 s apart, tank | [1]: priest form | Matches |
| Mark of Arlokk | 24210; every Prowler attacks the marked player | Random player, troll form. **First at 35 s, the tick she vanishes**, then every 15 s of troll form | First at 13-27 s, then 15-17 s later | [1] [2]: panthers go for the marked player; no timer given | **Server differs:** the first troll form has no Mark, so for 35 s the Prowlers run at random players instead of one |
| Backstab | 15582, weapon damage +30 | On her victim every 6-12 s in troll form | Never logged | | Server extra; about one more swing |
| Gouge | 12540, stun 4 s, and the script takes **80% of the victim's threat** | Panther form only: 14 s in, then every 17-27 s | **Troll form only:** 18-24 s after the pull and 5-15 s into the second troll form | [1]: up to 3 s; form not given | **Server differs in form.** Same effect, other minute |
| Whirlwind | 15589, weapon damage +300 to everyone within 8 yd (radius index 14) | One hit, 4 s after she returns, then every 16 s | 24236, a 2 s channel that casts 15589 twice, soon after she returns, then every 13-17 s. Median hit 1,299, 4-13 players hit | [1]: a 2 s spin. [3]: high damage, soon after she reappears | Server casts the triggered half only: one hit where Era has two |
| Ravage | 24213, weapon damage +500 and a 2 s stun | On her victim, 15 s into panther form, then every 16 s | 13-32 s into panther form, 13-19 s apart | [1]: 2 s stun | Matches |
| Thrash | 3391, two extra attacks | 5-9 s, panther form | 8-13 s apart, panther form | | Matches |
| Prowler stream | | 2 every 5 s, cap 30 alive | 48-56 in 128-141 s, two every 5-7 s | [1]: about one every 5 s, endless; rate slowed in 1.8.0 | Matches |
| Prowler targeting | `UpdateAI`: every 2 s the victim's threat goes to zero and the marked player is attacked again | A tank cannot hold one | | | As scripted |

Era fights used (all kills, 20 players, 27 to 141 s; the fast ones end before she vanishes and are not used):

| Report | Fight | Length | Prowlers seen / killed | Most alive at once | Deaths |
|---|---|---|---|---|---|
| RfQgcJdkaA9NrKzX | 45 | 138 s | 54 / 48 | 6 | 5, all to Whirlwind |
| cdHJAMVGYxXPB8FT | 62 | 141 s | 56 / 46 | 12 | 0 |
| b7JF8fAndzVGWjQx | 52 | 128 s | 48 / 44 | 8 | 0 |
| d8LzxcPT1f6bnrGv | 30 | 109 s | 36 / 28 | 8 | 0 |
| ZtYragmVT2XzWcJp | 74 | 131 s | 53 / 47 | 7 | 2 |
| jZvg3JdXMB9p8fnA | 57 | 130 s | 50 / 46 | 10 | 3 |
| t73KYzWbXrDm4GxH | 29 | 128 s | not separable (two actors) | | 0 |

What those raids did: 2,900 to 3,500 damage per second in all, 100,000 to 154,000 of it (a third)
on the Prowlers, mostly area damage (Arcane Explosion, Hellfire, Blizzard, Cone of Cold, Whirlwind).
A Prowler lived 5.8 s in the median and 12.9 s at the ninetieth percentile. One tank took 70 to 95
percent of her swings. The raid healed 280 to 784 per second. She was held within about ten yards of her spawn.

Sources:

- [1] https://warcraft.wiki.gg/wiki/High_Priestess_Arlokk : abilities, panther stream, five raid strategies.
- [2] https://www.tentonhammer.com/guides/zul-gurub-boss-guide-boss-6-high-priestess-arlokk : tanks at the
  cages, damage on her first and on the panthers while she is gone.
- [3] https://icy-veins.com/wow-classic/high-priestess-arlokk-guide-strategy-abilities-loot : two tanks, panthers
  only while she is gone. The page refuses automated reading; this is from a search result's summary of it.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| No Mark in the first troll form (first Mark at 35 s) | Era: first Mark at 13-27 s in seven of seven kills | Open | |
| Gouge in panther form instead of troll form | Era: eight Gouges in six kills, all in troll form, none in panther form | Open | |
| Whirlwind casts 15589 once instead of 24236 (two hits) | Era: 24236 cast and 15589 twice, one second apart. A correction makes her harder | Open | |
| Backstab in troll form | Never logged in Era | Open | |
| +35% melee kept after she turns back | `RemoveAurasDueToSpell` only; the damage is reset nowhere but `Reset` | Open | |

## Strategy

**Vanilla.** The guides put the main tank on her in the middle, one or two tanks on the panthers at
the cages, all damage on her while she is visible and on the panthers while she is gone, and area
damage and Frost Nova for the pile on the marked player.

**Era.** The seven kills hold her near her spawn on one tank. A third of all damage goes into the
Prowlers throughout, mostly area damage, and no more than 6 to 12 are alive at once.

**Ours.** No cage tanks: on this server a Prowler drops its threat every two seconds and runs back to
the marked player, so a tank cannot hold one, and the second and third tank are worth more second on
her threat list. Ranged damage dealers kill Prowlers whenever one is within 30 yards and hit her
otherwise. Melee and tanks stay on her while she is there and take Prowlers while she is gone.

**Recommended raid (20, the user's choice):** 3 tanks (Grav main, Vexa, Patch), 5 healers (3 priests,
2 shamans), Nox and 4 mages, 2 warlocks, 1 hunter, 4 melee. Mages and warlocks are what she asks for.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots do today (file:function) | Plan |
|---|---|---|---|---|---|
| Prowler stream | The marked player, or random players before the first Mark | 24 a minute, ~1,220 health per second to kill; 30 alive at the cap | Area damage where they arrive | One focus for everybody (`PartyBotAI::SelectGroupFocusTarget`); casters capped by the tank's sliver of threat (`IsOverThreatCeiling`) | Ranged take them, no threat ceiling, mages explode a pile of two |
| Tanks chasing Prowlers | The raid | No tank on her, taunts gone | Leaves them | Peels, fetches and taunts (`SelectPeelTarget`, `CollectLooseEnemies`) | Never for a Prowler |
| Vanish, threat to zero | Whoever she returns on | A caster tanks a panther | Waits for the tank's taunt | Holds only for Shazzrah and Ragnaros (`HoldsForTankAfterThreatWipe`) | Add her; at most 12 s |
| Invisible but still in the enemy lists | Everybody | Area spells refused near her, ranged walk off, tanks flip target each tick | Nothing | `GetEnemyListInRadiusAround` returns her | Skipped in all three places |
| Gouge | Her tank | 4 s stun, 80% of its threat; she turns to the next | Second tank ready | Spare tanks idle or on adds; ceiling follows the main tank by name | Tanks second on threat; ceiling follows the tank holding her |
| Whirlwind | Everyone within 8 yd | ~1,300 each per 16 s, two or three deep on cloth | Ranged stay out, melee step back | Ranged stand wherever they were (`HoldTacticalStandoff` needs an entry) | 12 yd standoff for ranged and healers. Melee take it |
| Backing away from Prowlers | Casters, healers | Healers run to the tank, into Whirlwind | Stands and is healed | `RunAwayFromTarget`, `BackOutOfMeleeRange`, `RunToTankFrom` | Not from a Prowler |
| Shadow Word: Pain | Her tank | 4,200-4,800 over 18 s | Dispel | World-boss debuffs are dispelled (`IsWorthDispelling`) | Nothing new |
| Ravage and Thrash | Her tank | ~5,100 in the worst second | Tank healing | Tank healing | Budget below |
| Polymorph on a Prowler | Mages, warlocks | Heals it and blocks area spells around it | Does not | `CanUseCrowdControl` allows it | `neverControlEntries` |

## Budgets

- **Damage.** 279,825 on her. Twenty of ours are estimated at 2,700 to 3,300 per second, of which the
  Prowlers need ~1,220. She is up 35 s, gone 35 to 50 s, up 75 s. Expected kill 160 to 235 s, so a second
  Vanish is likely. There is no enrage; what runs out is healer mana.
- **Healing.** 500 to 800 per second by the Era range (280 to 784) and the longer fight. Over 235 s about
  150,000 effective, ~45,000 mana. Five healers bring ~30,000 (5,761 to 6,361 each); regeneration and potions have to
  supply the rest. **It closes only narrowly at the long end**, so a sixth healer is the first change after a wipe on mana.
- **Tank.** Worst second in panther form ~5,100 (swing and Thrash ~2,900, Ravage ~1,160, Whirlwind
  ~1,080) against Grav's 6,330 unbuffed. Vexa and Patch have 5,309: thin, if either is holding her then.
- **Threat.** Zeroed at every Vanish, cut by 80% on the tank at every Gouge. The reference is whichever
  tank is holding her. Nothing is measured on a Prowler.
- **Resistances.** Nearly all physical. No set is worth wearing.

## Bot logic

Tactics entry (`AddZGArlokk`, `DungeonTactics.cpp`): `rangedStandoff` and `healerStandoff` 12 (Whirlwind 8,
and the standoff only acts 3 yd inside its band), `offTankSecondOnThreat` (Gouge), and the Prowler in
`neverControlEntries`. New table functions: `IsStreamedAdd`, `HasStreamedAdds`, `IsThreatCutBoss`. She is also
in `HoldsForTankAfterThreatWipe`, and the Prowler in `IsFreeAreaDamageTarget`.

All in `PartyBotAI.cpp`, each between `// ZG Arlokk: begin` and `end`:

| Response | Where |
|---|---|
| Ranged take the nearest Prowler and keep it until it dies; tanks stay on her while Prowlers are about | `SelectStreamedFightTarget`, called from `UpdateAI` |
| The group focus, which melee read, is on her whenever she can be hit | `ScoreFocusCandidate` |
| No threat ceiling on a Prowler | `IsOverThreatCeiling` |
| The ceiling on her follows the tank holding her | `GetThreatReferencePlayer` |
| Two Prowlers near a bot count as a swarm: Frost Nova, Cone of Cold and Arcane Explosion, shields on whoever has the most | `IsSwarmFight` |
| No peel, fetch or taunt for a Prowler | `SelectPeelTarget`, `CollectLooseEnemies`, taunt in `UpdateInCombatAI` |
| Nobody backs off from one or runs it to the tank | `RunAwayFromTarget`, `BackOutOfMeleeRange`, `RunToTankFrom` |
| No fear on one | hunter Scare Beast, warlock Fear |
| Vanished, she is not stood off from, not attacked, and does not hold back area spells | `HoldTacticalStandoff`, second-tank block in `UpdateInCombatAI`, `CanTryToCastSpell` |

`tactic` lines to read after the pull: `streamedadd` (ranged, on a Prowler), `streamtank` (tank turned back
to her), `nevercontrol`, `secondthreat`.

**No positions are authored.** Nobody was online in the instance, so no spot in the court could be checked
with `.harness ground` or `path`. The standoffs are relative to her.

## Timeline walk

Read from the code, not observed.

- **0 s.** The tank pulls; the Forcefield shuts. Damage waits out the opening ramp on her. Two Prowlers
  appear 22 yd either side of her and run at random players, because the first Mark is 35 s away.
- **2-35 s, troll.** Each ranged bot takes the nearest Prowler inside 30 yd, otherwise her. Tanks and melee are
  on her. Healers and ranged walk out if they are inside 9 yd of her. Pain on the tank at 8 s and every 15 s, dispelled.
- **35 s, Vanish.** The Mark lands the same tick. She stops being a valid target, so the focus moves to the
  Prowlers, and tanks and melee join in on them. The whole stream runs to the marked player: mages near them
  explode it, priests shield them. Nobody taunts.
- **70-85 s, return.** Panther, 4 yd behind a random player, Backstab on them. The focus goes back to her at once
  (higher tier). Everyone but the tanks holds fire on her until a tank with threat has her, 12 s at most; the tank
  first in threat taunts, the others stand second. Ranged go on killing Prowlers meanwhile.
- **+4 s.** First Whirlwind. **This is the weak moment:** she is on a random player, often among the ranged, who
  have about 4 s to walk out while the tank drags her off.
- **+14 s.** Gouge on her tank: 4 s stun, she turns to the second tank, and the ceiling follows. Ravage at +15 s.
  Whirlwind at +20 and +36 s; melee take each, ~1,300.
- **+45 s.** Troll again for 30 s, still at panther damage. Mark every 15 s.
- **+75 s, second Vanish** (145 to 160 s in). Same as the first, with less mana.
- **Death or wipe.** The door opens. After a wipe she despawns; ring the gong again.

## Review

None yet. The brief leaves the independent review and the build to the integrator. Two faults were found in the
author's own walk and fixed: tanks could spend a taunt on a Prowler just before she returned, and the invisible
Arlokk, at zero threat, made `CanTryToCastSpell` refuse every area spell near her.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| The code has not been compiled | The build |
| Her return in the middle of the ranged: Whirlwind 4 s later | Deaths to 15589 within 10 s of her Backstab |
| Ranged on Prowlers leave too little for her, and the fight outlasts the mana | Her health at the first Vanish above ~75%; healer mana under 30% at the second |
| Too few Prowlers die | More than 12 alive at once |
| Melee on her cost more healing than they are worth | 15589 as the largest source of raid damage |
| Tanks idle on threat after a return | Seconds from her Backstab to the first swing at a tank; over 6 is late |
| Bots outside the Forcefield when it shuts | Members with no events in the fight |
| Two-Prowler swarm rule draws elites from the terraces | Any Zulian Panther or Hakkari creature in the fight |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
