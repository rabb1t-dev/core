# High Priest Thekal, Zealot Lor'Khan, Zealot Zath (Zul'Gurub)

Status: logic written, uncompiled; awaiting the merged build, independent review and first pull.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14509 | High Priest Thekal | 3 | 63 | 133,250 (each form) | EventAI | 145090, tiger 145091 | Immune to stun, silence. Damage x17.55, 2.7 s swing |
| 11347 | Zealot Lor'Khan | 1 | 62 | 90,650 | EventAI | 113470 | Stun and interrupt open, silence immune. Humanoid |
| 11348 | Zealot Zath | 1 | 62 | 113,295 | EventAI | 113480 | Stun, silence and interrupt open. Humanoid |
| 11361 | Zulian Tiger (x2, guids 49311-2) | 1 | 60 | 9,156 | none | 0 | At his feet, same `creature_groups` group. The entry is trash elsewhere |
| 15068 | Zulian Guardian (x2, summoned) | 1 | 57-60 | ~6,100 | EventAI | 150680 | Summoned by 24183 in the tiger form |

- **No C++ boss script.** Everything is `creature_ai_events` (1450901-8, 1134701-6, 1134801-6),
  `creature_ai_scripts`, `generic_scripts` 14508, 14509, 1450903 (migration 20240408140703), and
  conditions 14509/14510, which call `instance_zulgurub::CheckConditionCriteriaMeet`.
- Spawn: map 309, Thekal (-11700.8, -1998.9, 62.4), Zath and Lor'Khan 6 yd north of him, a tiger
  either side. Nearest other pack 58 yd north (axe throwers and tigers, y -1940): clear it first.
- `creature_groups` flags 42: all five aggro together, and any one evading respawns the group.

## The resurrection rule (from the data, not a guide)

1. At 1 percent health (invincible at 1 hp) a member lies down: untargetable, stunned, pacified, all
   auras gone. `TYPE_THEKAL_DEATH_TIME` is set to now, **every time anyone goes down**.
2. A member still standing, and not casting, resurrects one that is down once **both** the last
   fall and the last resurrection are more than 10 s old. One at a time: Lor'Khan, Zath, Thekal.
3. The resurrection takes 2 s and restores **full health**. The revive is a separate script started
   with the cast, so an interrupt or a kill of the caster does **not** stop it.
4. With nobody standing, Thekal enters the tiger form (2 s poll, then 4-5 s of script) at full
   health, and the zealots despawn. His threat list is kept.

So the clock is **10 s from the most recent fall, not the first**: three falls each under 10 s after
the one before is enough. Kill order does not matter; being level does.

## Mechanics

Server values: spell lists and the newest `spell_template` row at or below 5875. Times are first,
then repeat, in seconds.

| Mechanic | Spell | Server | Classic Era (5 kills) | Period sources | Verdict |
|---|---|---|---|---|---|
| Resurrection | 24173 | see above | Never seen: all three fell within 0.3-8 s | wiki: within 10 s of each other, full health. DBM: 15 s timer from the first fall | matches |
| Great Heal (Lor'Khan) | 24208, 37,000-43,000, 4 s cast, on the most injured | 10-20, 15-20 | First at 17-44, next 21-22 later; kicked every time | wiki: same size and cast | matches; server a little more often |
| Dispel Magic (Lor'Khan) | 17201 | 15-25 | about every 20-37 | | matches |
| Lightning Shield (Lor'Khan) | 20545, 25% of hits, ~490 nature, 20 charges, dispel magic | 25-35 | 478 average; 8,000-18,000 a fight | | matches |
| Disarm (Lor'Khan) | 6713, victim, 6 s | 18-22, 28-42 | yes | | matches |
| Blind (Zath) | 21060, victim, 10 s, not dispellable | 20-35, 35-45 | 13-32, then ~32 | | matches |
| Gouge (Zath) | 12540, victim, 4 s | 12-24, 20-40 | yes | | matches |
| Kick, Sinister Strike, Sweeping Strikes (Zath) | 15614, 15581, 18765 | short timers | yes; Sweeping hits 673 average | | matches |
| Silence (Thekal) | 22666, random mana user, 6 s, dispel magic | 6-18, 6-24 | every 8-26 | | matches |
| Mortal Cleave (Thekal) | 22859, victim, 150% weapon, -50% healing 5 s | 12-24, 12-24 | 2,786 average, every 12-21 | | matches |
| Bloodlust (Thekal) | 24185, +75% attack speed on an ally, 30 s, dispel magic | 20-40, 20-40 | first at 13-29, then every 23-32 | | matches |
| Tiger form starts | 24169, heals to full, +100% attack speed | 4-7 s after the last fall | first hit 1.0-11.6 s after | wiki: full health | matches |
| Zulian Guardians | 24183, two | 2-3, every 50 | 0-17 | wiki: on transforming, then each minute | matches |
| Charge | 24193, random player 8-25 yd, stun 2 s, weapon damage | 12, 15-22 | not in the cast log | wiki: yes | unknown timer |
| Force Punch | 24189, 875-1,125 and a knockback, 45 yd, 1 s cast | **4**, 16-21 | first at 14-20 (4 fights), not at all in the fifth (18 s form) | wiki: loses the main tank's threat | server earlier by one cast |
| Speed Slash | 24192 | 15-20, 20-25 | first at 12-19 | wiki: bleed on melee | matches |
| Enrage | 8269 at 20%, +60% attack speed, +50 damage, not dispellable | once | at 16-24 s, ~20% | wiki: same | matches |

The wiki's lost threat on Force Punch is not in the spell (effects 98 and 2) and not in the logs: in
all four fights that saw one, the same tank took every logged melee swing in the seconds after it.

Era fights used (kills with 16 to 20 players, from damage ranking pages 5 and 20, the slowest whose events
are still served; still quicker raids than ours):

| Report | Fight | Phase 1 | Tiger form | Raid damage taken per s (phase 1, tiger) |
|---|---|---|---|---|
| 1GQ3Tzhj79mJvWAa | 11 | 53 s | 22 s | 1,102 / 1,366 |
| 3XZNzCBKAaWfgh2j | 17 | 54 s | 18 s | 1,369 / 1,410 |
| jTtHKxJywzGg843Q | 31 | 59 s | 26 s | 611 / 1,266 |
| XYkPzdvyHKrh2w4A | 18 | 45 s | 18 s | 1,801 / 853 |
| n4JavCh6qxKyWR2k | 13 | 85 s | 25 s | 863 / 1,489 |

No Era wipe or resurrection could be ingested, so the resurrection timing rests on the period sources.

Sources:

- https://warcraft.wiki.gg/wiki/High_Priest_Thekal -- the rule, three tanks, percentages, guardians.
- https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Raids-Vanilla/VanillaZG/Thekal.lua -- 15 s timer, Blind 10 s, Gouge 4 s.
- https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/master/ZulGurub_Classic/Thekal.lua -- which spells matter; no cast timers.
- icy-veins (403), wowhead's guide (page body not served), theamazonbasin.com and lurkerlounge.com (expired certificates) could not be read. A search summary of them said: kick Great Heal, another tank ready for Zath when his tank is controlled.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| First Force Punch 4 s into the tiger form | Era 14-20 s in four fights (list 145091 slot 3, initial 4-4) | open. One extra ~1,000 on everyone. Not needed for a kill | |
| The resurrection cannot be interrupted | generic script 14509 starts with the cast. Sources do not say either way | not proposed | |

## Strategy

Vanilla and Era agree: three tanks, bring all three down level (wiki: Thekal 20%, Zath 15%, Lor'Khan
10%), kick every Great Heal, finish them together, then burn the tiger. Era logs show exactly that:
the three health bars reach 1 within 0.3-8 s. The wiki polymorphs the tigers; they have 9,000 and 6,000
health, so ours kill them.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What our bots do (file: function) |
|---|---|---|---|
| One falls alone | Raid | A zealot or Thekal back at full, 90,000-133,000 | Damage goes on the healthiest, moving when another is 10 points healthier (`SelectGroupFocusTarget`, `IsKilledTogetherPack`) |
| Great Heal | The lowest of the three | ~40,000 | Two bots with a ready interrupt kept in reach (`interruptEveryHeal`, `ChooseHealGuards`) |
| Zath turns when his tank is blinded or gouged (`ThreatManager` skips a controlled victim) | Cloth, ~1,200 a swing | A death or two each time | Another free tank, or a warrior carrying a shield, takes him (`GetPackHoldAssignment`, new) |
| Three melee mobs loose | Everyone | Deaths | Main tank on Thekal, one tank per zealot, piled together (`GetAddHoldStyle` SPREAD, `HoldPackBoss`) |
| Tigers and guardians | Random players | Steady damage for a whole phase | Killed before anything else (`IsKilledBeforePack`, new); guardians also tanked |
| Bloodlust, Lightning Shield | Tanks, melee | +75% attack speed; ~490 a proc | One shaman purges (`PurgeBossBuff`) |
| Silence | A healer | 6 s of healing | Dispelled under the world-boss rule (`IsWorthDispelling`) |
| Mortal Cleave, Disarm, Kick, Speed Slash | Tanks, melee | Healing | Accepted, inside the budget |
| Force Punch | Everyone in 45 yd | ~20,000 raid damage a cast, 2-3 casts | Accepted; cannot be kicked (prevention type 2) |
| Charge | A random player 8-25 yd out | ~1,600-2,000 on cloth | Accepted: 2 a fight |

## Budgets

- **Damage.** The recommended 20 did ~4,000 per second between them on Golemagg; 3,300 with fewer
  buffs. Phase 1 is 337,000 plus 18,000 of tigers: ~108 s. Tiger form 133,000 plus 12,000: ~44 s,
  before the second summon. No enrage timer.
- **The 10 s window.** When the first falls the others are at most about ten points up: 13,300 on
  Thekal, 4 s at 3,300 per second. It still closes at 1,350 per second.
- **Healing.** Era's rates x1.2 for our gear: ~150,000 in phase 1 and ~90,000 in the tiger form
  (one early Force Punch included), ~180,000 to heal after what health absorbs. Six healers hold
  ~42,000 mana, plus a rune and a potion each (~15,000): ~190,000 at 3.3 per mana. **Closes with
  almost no margin**, before regeneration and Mana Spring. Five healers do not close.
- **Threat.** No resets in the data. Each zealot is measured against his holder, Thekal against Grav.
- **Resistances.** Nearly all physical; no set.

**Recommended 20:** tanks Grav, Vexa, Ragnar; Slam (damage, carries a shield: the spare for Zath);
six healers, three priests and three shamans (Astra, Hylix, Pris, Humbug, Crumble, Parwal), one priest
per party as far as they go; rogues Scribble and Null for kicks; Rattle; five mages (Crackle, Pong,
Plox, Trix, Ping); Etti; Nox.

## Bot logic

- Entry: Lor'Khan with `healsBelowPercent` 100 and `interruptEveryHeal`. **No new table field.**
- Lookups extended for map 309: `IsKilledTogetherPack`, `GetAddHoldStyle`, `GetAddHoldBoss`,
  `IsPurgeableBossBuff`. New lookup: `IsKilledBeforePack`.
- `PartyBotAI.cpp`: adds before the pack in `SelectGroupFocusTarget`; a controlled holder is passed
  over in `GetPackHoldAssignment`; warlocks do not try to banish humanoids or beasts
  (`BanishPackAdds`); Garr's banish opener is not used (`StartPackOpener`).
- `tactic` lines: `beforepack`, `killtogether`, `packhold`, `packtaunt`, `packpile`, `packboss`,
  `holderlost`, `interruptheals`, `purge`.
- No fixed positions, so nothing was probed: they fight where the pull brings them.

## Timeline walk

- **0 s.** `.partybot pull Grav`. All five come. Grav takes Thekal (`HoldPackBoss`), Vexa and Ragnar
  the nearest zealot each and walk him to Grav. Damage dealers go to the first tiger.
- **6-12 s.** Tigers dead. Focus moves to the healthiest of the three, one switch every 4-5 s.
  First Silence from 6 s, first Mortal Cleave and Gouge from 12 s.
- **10-20 s.** First Great Heal, 4 s cast. The two guards kick it.
- **20-40 s.** Blind on Zath's tank: Zath turns, Slam puts the shield on and taunts. Bloodlust and
  Lightning Shield purged. Great Heal again from ~30 s.
- **40-100 s.** Level descent, Great Heal every 15-20 s, a second Blind about 40 s after the first.
- **~105 s.** All three under ten percent. The first falls; its attackers move to the healthier of the
  two left; that falls ~4 s later, the last ~4 s after that. The window needs under 10 s each.
- **+4-7 s.** Nobody has a target; healers top the raid up. Thekal stands up, his threat list intact,
  on Grav.
- **Tiger +2 s** guardians, held by the off-tanks and killed first (~4 s). **+4** Force Punch on all.
  **+12** Charge. **+15** Speed Slash. **+20-25** second Force Punch. **~+35** Enrage at 20%.
  **~+44** dead.

## Review

Not done here: the integrator reviews the merged result.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|
| Healer mana | `fightsum` healer mana near 0 before the tiger form |
| A Great Heal lands | heal event 24208 with an amount |
| A resurrection | cast 24173 in `ev`; health of each at the first fall |
| Zath loose during a Blind, no spare holder | `holderlost` with no `packtaunt` after it; cloth deaths to 11348 |
| Force Punch plus Charge on one caster | deaths with 24189 or 24193 as the killing blow |
| A tank finishes his own mob early | falls more than 10 s apart |

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
