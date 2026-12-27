# High Priestess Arlokk (Zul'Gurub)

Status: server audited; strategy and bot logic in progress.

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
| Troll form, first | | 0-35 s | 0-34 s in all seven kills | | Matches |
| Vanish | `EnterVanish`: invisible, not selectable, **every threat entry to zero** | 35 s in, for 35-50 s; again 75 s after each return | Gone at 34-35 s, back at 78-86 s (44-52 s) | | Matches |
| Return | `Ambush`: teleports 4 yd behind a **random** player, casts Backstab (15582) on them and attacks them | In panther form | Returns in panther form on somebody other than the tank | | Matches |
| Panther form | 24190, melee +35% | 45 s | 27-40 s (last panther cast at +26 to +38 s, first troll cast at +40 to +46 s) | | Matches |
| Troll form, second | | 30 s, and she keeps the panther form's +35% melee until she resets | Not separable: kills end here | | Server slightly harder |
| Shadow Word: Pain | 24212, magic, 704-796 shadow every 3 s for 18 s | On her victim, troll form. 8 s, then every 15 s | 5-10 s first, 7-15 s apart, tank | | Matches |
| Mark of Arlokk | 24210; every Prowler attacks the marked player | Random player, troll form. **First at 35 s, the tick she vanishes**, then every 15 s of troll form | First at 13-27 s, then 15-17 s later | | **Server differs:** the first troll form has no Mark, so for 35 s the Prowlers run at random players instead of one |
| Backstab | 15582, weapon damage +30 | On her victim every 6-12 s in troll form | Never logged | | Server extra; about one more swing |
| Gouge | 12540, stun 4 s, and the script takes **80% of the victim's threat** | Panther form only: 14 s in, then every 17-27 s | **Troll form only:** 18-24 s after the pull and 5-15 s into the second troll form | | **Server differs in form.** Same effect, other minute |
| Whirlwind | 15589, weapon damage +300 to everyone within 8 yd (radius index 14) | One hit, 4 s after she returns, then every 16 s | 24236, a 2 s channel that casts 15589 twice, soon after she returns, then every 13-17 s. Median hit 1,299, 4-13 players hit | | Server casts the triggered half only: one hit where Era has two |
| Ravage | 24213, weapon damage +500 and a 2 s stun | On her victim, 15 s into panther form, then every 16 s | 13-32 s into panther form, 13-19 s apart | | Matches |
| Thrash | 3391, two extra attacks | 5-9 s, panther form | 8-13 s apart, panther form | | Matches |
| Prowler stream | | 2 every 5 s, cap 30 alive | 48-56 in 128-141 s, two every 5-7 s | | Matches |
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

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| No Mark in the first troll form (first Mark at 35 s) | Era: first Mark at 13-27 s in seven of seven kills | Open | |
| Gouge in panther form instead of troll form | Era: eight Gouges in six kills, all in troll form, none in panther form | Open | |
| Whirlwind casts 15589 once instead of 24236 (two hits) | Era: 24236 cast and 15589 twice, one second apart. A correction makes her harder | Open | |
| Backstab in troll form | Never logged in Era | Open | |
| +35% melee kept after she turns back | `RemoveAurasDueToSpell` only; the damage is reset nowhere but `Reset` | Open | |
