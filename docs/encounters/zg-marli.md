# High Priestess Mar'li (Zul'Gurub)

Status: logic written. Not reviewed, not built on the Pi, not deployed.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14510 | High Priestess Mar'li | 3 (world boss) | 63 | 333,125 (2,665 x 125, class 2) | `boss_marli` (C++) | none, all in the script | Melee 118.8 x 14.05 = ~1,670 per 2.0 s swing before armour. Resists 15 except holy. Detection 20 yd, call for help 5 yd. Run speed 2.14 (15 yd/s). `mechanic_immune_mask` 617299803: immune to fear, root, snare, stun, silence, polymorph, banish; **not** immune to interrupt (26) |
| 15041 | Spawn of Mar'li | 0 (normal) | 59-60 | ~5,900-6,100 (x2) | EventAI 1504101-1504103 | none | No mechanic immunity. Beast. 1.4 s swing. Summoned from the eggs |
| 11388 | Witherbark Speaker | 0 | | | | | Creature guid 49257, 9 yd from her spawn |
| 14881 | Spider | 0 | | | | | Ambient critters in the hollow |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_marli.cpp`; hooks in
  `instance_zulgurub.cpp` (`TYPE_MARLI`).
- Spawn: creature guid 49258, map 309, (-12326.5, -1577.1, 133.6). Respawn 259,200 s. Patches 5-10.
  No Zul'Gurub instance save exists, so she is up.
- **Linked trash.** On `TYPE_MARLI` IN_PROGRESS the instance script takes every Razzashi Skitterer,
  Venombrood, Broodwidow and Hakkari Shadowcaster that is alive, out of combat and standing in area
  3379, and has it attack her victim. One of them left alive in the hollow joins the pull, so all of
  them die first.
- Nearest elite trash: Venombroods at 21, 33, 39, 43 and 49 yd, a Broodwidow at 48, a Shadowcaster
  at 54.
- Eggs: 100+ gameobjects 179985 across the hollow. The four nearest to her hatch on the pull.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Durations,
radii and ranges from the 5875 DBCs. Era values from the nine kills below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Hatch Eggs | 24083, visual | On the pull 4 spawns, then 1-4 every 20-30 s of troll phase (first at 20 s) | 4 on the pull, then exactly 1 at 24-31 s and 1 at 48-60 s (6 per kill, 5 in the 50 s kill) | **Server harder**: up to four per wave |
| Spawn: Growth | 24087 -> 24086 | +25% damage and size every 4 s, 10 stacks; then 24088 Full Grown (attack speed +50) | Not checked | - |
| Spawn: Poison | 19448, poison, 12 per 3 s for 30 s | 4-12 s | Same spell, ~48 a tick | Matches |
| Poison Bolt Volley | 24099, instant, poison. 375-625 nature + 289-411 every 2 s for 10 s, stacks 3 | Everyone within 30 yd (radius index 10) of her. Troll phase: 15 s, then every 10-20 s | First 17.6-28.7 s, ~28-34 s apart; 18-68k raid damage a kill | Spell matches; **server casts it more often** |
| Drain Life | 24300, 7 s channel, 500 shadow a second, multiplier 25 | Victim. Troll phase: 30 s, then every 20-50 s. **Heals her 12,500 a tick, 87,500 a channel, 26% of her health** | 28.8-46.9 s. 26 heals averaging 12,081; the channel lasted 2.6 ticks on average because it was kicked (3 logged) or dispelled | Matches |
| Enlarge | 24109, magic, +50% physical damage, 60 s | **On herself**, from the first second, recast 10-20 s after it is gone | 16 casts, **all on Spawns of Mar'li**, never on her | **Server wrong, harder** |
| Spider form | 24084 | After 35 s of troll phase, then 35 s each. +35% melee, threat reset | First seen at 60-75 s (Corrosive Poison marks it) | **Server differs**: phase at 35 s |
| Enveloping Webs | 24110, instant, 10 yd (radius index 13) round her: root, silence, attack speed, 8 s. No dispel type | 5 s into spider form, then 10-20 s after each Charge. **Webbed players lose all threat** | 8-18 s after the change, 3-11 victims | Matches, but earlier |
| Charge | 22911, 8-25 yd, 2 s stun | 1 s after Webs, on the top of the threat list, so on whoever leads it outside the webs. **Then wipes threat** and attacks that player | No cast logged; her next swings are on a new, unwebbed player every time | Matches |
| Corrosive Poison | 24111, poison, 657-843 every 5 s for 30 s, **-5,000 armour** | Victim, 1 s into spider form, then 25-35 s | Same moment, on the tank | Matches |
| Poison Shock | 24112, 875-1,125 nature in front | **Not in the script** | 13 casts in 7 kills, ~950 a hit, every 10-13 s of spider form | **Missing, server easier** |
| Thrash | 3391, extra attacks | Every 10-20 s in both forms | Spider form only | Server slightly harder |
| Melee | 2.0 s | ~1,670 before armour, x1.5 Enlarged, x1.35 in spider form | 620 average, 850 crushing, on the tank | - |

Drain Life can be interrupted: `PreventionType` 1 and channel flag 0x4 are what
`Spell::EffectInterruptCast` tests, and her immunity mask leaves interrupts open. It is also dispel
type magic on its victim, so a priest can remove it.

Era fights used (all kills, Classic Era 2026):

| Report | Fight | Length | Raid size | Deaths | Raid damage on her per second |
|---|---|---|---|---|---|
| X1rfqZ2yRWQC8m6c | 12 | 50 s | 20 | 0 | 6,875 |
| d8LzxcPT1f6bnrGv | 14 | 79 s | 20 | 0 | 5,456 |
| g9cYDAKXzbBM2Z6C | 21 | 80 s | 20 | 1 | 5,263 |
| RfQgcJdkaA9NrKzX | 23 | 86 s | 20 | 3 | 4,045 |
| F6YVr2cDtmjLzP1C | 25 | 89 s | 20 | 1 | 3,892 |
| jQ1H9xJD7Tz4kNt3 | 24 | 90 s | 20 | 1 | 3,830 |
| XFb2Nr7t6D9zkf8a | 24 | 90 s | 20 | 1 | 3,950 |
| TLvq3zF2akCwxJGX | 26 | 93 s | 20 | 2 | 4,082 |
| tJw3vRzgcnWpZ81H | 54 | 98 s | 20 | 0 | 3,532 |

The older, longer kills in the rankings are archived and cannot be read, and the 100-200 s ones are
Season of Mastery, not Era.

**What she does after Webs in Era.** In all six web casts that could be followed she went to an
unwebbed player she had not hit before, for two to four swings. Three of the six died (5,877 taken in
one case), two survived 2,359 and 2,236, and the outcome for the sixth was not recorded. Era raids mostly
absorb this. Their kills are 50 to 98 seconds and see it once; ours will see it three or four times.

No period web source was read. The behaviour above rests on the script, the database and the nine
logs.

## Server defects and decisions

Nothing on the server was changed.

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Enlarge goes on herself, not on a Spawn | `boss_marli.cpp` casts it on `m_creature`; 16 of 16 Era casts are on Spawns | open | |
| Spider form after 35 s | Script timer 35,000; Era 60-75 s | open | |
| 1-4 Spawns a wave | `urand(1, 4)`; Era always 1 | open | |
| Poison Bolt Volley every 10-20 s | Era ~28-34 s | open | |
| Webs 5 s into spider form | Era 8-18 s | open | |
| Poison Shock (24112) missing | 13 casts in 7 Era kills, ~950 a hit | open (this one is easier for us) | |
| Thrash in troll form as well | Era in spider form only | open | |

The logic is written for the server as it is. Correcting any of the first five makes the fight
easier and needs no change to it: the Webs timers in `PartyBotAI.cpp` are the earliest possible ones.

## Strategy

- **Era.** Kill Spawns as they hatch, kick Drain Life, tank her where she stands, and heal through
  whoever she picks after Webs. A second tank or an off-spec warrior takes her when one is near.
- **Ours.** The same, except that who she picks after Webs is arranged. On this server it is not
  random: Webs take everyone within ten yards off her threat list and one second later she Charges
  whoever leads what is left. So each tank she is not on stands 14 yards from her when Webs can come,
  with more threat than any caster, and is the one Charged.
- **Where.** Pulled 48 yards south of her spawn, to about (-12326, -1625). Walls stand 15 to 20 yards
  north of her spawn, so half the casters' ring would not fit there.
- **Raid (20, the user's choice).** Three tanks (Grav, Vexa, Patch), five healers of whom two are
  shamans (Purge, Poison Cleansing Totem) and one Token (Abolish Poison), three rogues for Kick, and
  the rest mages, warlocks and a hunter or two. Three tanks rather than two: with two, the next
  standby is freed about three seconds before the next Webs can come, so its whole lead is a shot or
  two from its gun.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots do (file:function) | Plan |
|---|---|---|---|---|---|
| Trash in the hollow | Everyone | Up to a dozen elites on the pull | Clears it | Nothing automatic | Guide: clear first |
| Drain Life | Her victim | Heals 87,500, 26% of her health, per channel | Kick | Scored nothing, so nobody interrupted it (`PartyBotAI.cpp:ScoreSpellForInterrupt`) | Leech counted as a heal. Priest dispel is the backup |
| Charge after Webs | Top unwebbed threat | A caster takes a 2,250 swing (before armour) and a stun | Off-tank | Nothing | `UpdateMarliStandby`, `GetMarliThreatCap` |
| Threat wipe at spider form and each Charge | Whoever acts first | She turns on a healer or mage | Waits for the tank | `IsWaitingForTankAfterWipe`, for listed bosses | Listed; the tank also taunts at once for three seconds of hold |
| Webbed tank "wins" the tie at zero threat | Raid | No free tank taunts | - | `IsBossTankFor` broke ties by guid | Webbed tanks passed over |
| Enlarge | Her victim | +50% melee for a minute | Purge | `PurgeBossBuff`, for listed buffs | Listed |
| Spawns | Random players | +25% damage every 4 s, ten times | Kills them at once | Boss kept as focus, casters capped against the tank's threat | Kill order, order yields to them, no cap, area spells allowed |
| Poison Bolt Volley | 30 yd | ~2,250 each with the poison left on | Stands out, cures | Ring only for Shazzrah | Ring; Poison Cleansing Totem and cures already automatic |
| Corrosive Poison | Her victim | 750 every 5 s and -5,000 armour | Cures | World-boss rule in `IsWorthDispelling` | None needed |

## Budgets

Estimates, not measurements.

- **Damage.** 333,125 health plus Spawns: 4 at the pull and 1-4 at 20 s and each 20-30 s of troll form,
  at ~6,000 each. At 3,300 a second in troll form and 1,500-2,000 in spider form (casters capped,
  melee webbed eight seconds in fifteen) she dies at about 150-170 s: two and a half cycles and
  three or four Webs. One missed Drain Life adds about 27 s.
- **Healing.** The tank takes ~1,670 a swing before armour every 2 s, x1.35 in spider form, x1.5 while
  Enlarged, plus Corrosive at 150 a second until cured. Volley on the ten or so in melee is
  ~20,000 if nobody is cured, every 10-20 s. Kazzak's healers were dry at 70 s on a wipe, and this
  is twice as long: healer mana is the thinnest margin here.
- **Threat.** Zeroed at 35 s, at every Charge and at 105 s. Ranged stay under 90% of the standby tank,
  or under 250 while every other tank is webbed. Melee stay under 105% of the tank that has her.
- **Resistances.** Volley, Corrosive Poison and the Spawns' poison are nature. No resistance set and no Nature
  Resistance Totem: it would take the air slot from Windfury for about 15% of the poison.

## Bot logic

- `DungeonTactics.cpp:AddZGMarli`: standoffs 28 for ranged and healers, `offTankSecondOnThreat`, kill
  order Spawn then Mar'li. Map 309 lines in `IsFreeAreaDamageTarget`, `GetKillFirstAddBoss`,
  `GetBossRings` (29, which puts the slots at 32 yd), `IsPurgeableBossBuff`,
  `HoldsForTankAfterThreatWipe`.
- `ScoreSpellForInterrupt`: a periodic leech that returns 15% or more of its caster's health scores
  as a heal. **This one is not limited to Zul'Gurub.** Smaller drains score as before.
- `UpdateMarliStandby` (gate `webstandby`, after the interrupt). Tanks only, spider form only. Her
  victim taunts when its threat is under 500 (`tactic` rule `webtaunt`). Every other unwebbed tank
  fights in melee until 2.5 s before Webs can come, then stands 14 yd out and shoots (`webstandby`).
- `TrackMarliWebs`: counts spider-form time since the last Webs, as her own timer does. First Webs
  at 5 s, later ones from 10 s.
- `IsMarliSpider`: reads the +35% base damage. The script never removes the transform aura and sets
  the model back by hand, so neither can be trusted after the first cycle.
- `GetMarliThreatCap`: measures against whichever tank has her, not the main tank by name.
- `IsBossTankFor`: webbed tanks passed over. `CoverPackBoss`: stands down for her.
- `UpdateAI`: a standby tank is not sent back in; melee on her ignore a Spawn more than 10 yd away.
- **Positions.** Read from the server's map file on 2026-12-27: floor 130-132 for 32 yd round
  (-12326, -1625), no liquid in the tiles. **Not** probed with `.harness ground` or `.harness path`,
  which need a character inside, and nobody was. Map files do not show models such as huts or eggs.

## Timeline walk

Read from the script against the code, not observed.

| Time | Boss | Raid |
|---|---|---|
| 0 | 4 Spawns on random players, Enlarge | Opening hold on her; casters and area spells on Spawns. Purge |
| 15 | Volley, then every 10-20 s | Casters outside; melee and tank cured |
| 20 | 1-4 Spawns, then every 20-30 s | Casters turn; melee stay on her unless one comes within 10 yd |
| 30 | Drain Life, then every 20-50 s | Kick, Counterspell or Earth Shock; else a priest dispels |
| 35 | Spider form, threat zeroed | Tank taunts; everyone else waits for its first threat |
| 36 | Corrosive Poison | Cured by druid or shaman |
| 37.5 | | Other tanks step out to 14 yd and shoot |
| 40 | Webs: tank and melee rooted, off the list | Standby leads |
| 41 | Charge on the standby, threat zeroed | It taunts. Raid waits, then builds under the cap |
| 48 | Webs end | Webbed tanks free |
| 49 | | A tank that was not webbed has fought in melee since 41 and steps out; one just freed goes straight out and shoots |
| 51-61 | Webs again, Charge a second later | As above |
| 70 | Troll form, **no** threat wipe | Every tank back in melee; ordinary ceilings |
| 105 | Spider form, threat zeroed | Webs may be due at once, since her timer carried over: standby tanks go out immediately |

## Review

Left to the integrator, with the build. Both changed `.cpp` files pass a local
`clang++ -fsyntax-only` with a stub `mysql.h`; nothing was linked or run.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| A healer leads the unwebbed list: heals are not capped | Charge (22911) target is a healer; its threat on `aggro` lines |
| With two tanks the freed one has only seconds before the next Webs | Charge target is a caster; `webstandby` count of 1 |
| At 105 s Webs come before any standby has shot | Charge within 5 s of the second spider form on a non-tank |
| A pet leads the list and is Charged | Charge target is a pet; `secondtank` line follows |
| Casters throttled too hard in spider form | `fightsum` threat refusals; her health at 70 s against 105 s |
| Healers dry before 150 s | `bot_log` mana at 100 s |
| Ring slots blocked by scenery | `pulsestuck` lines; Volley damage on ranged |
| Interrupts all on cooldown for a Drain | Heal events from 24300 on her |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
