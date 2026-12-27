# <Boss name> (<instance or zone>)

Status: <identified | server audited | strategy | logic written | reviewed | deployed | killed (date, length, deaths)>

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|

- Script: `src/scripts/...`
- Spawn: map, position, respawn window, patch range. Up now: yes/no.
- Linked and summoned creatures, and what brings them in.

## Mechanics

One row per thing the boss or its adds do. Server values from the script and the newest
`spell_template` build row; Era values as 10th-90th percentile over the fights listed below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|

Era fights used:

| Report | Fight | Kill | Length | Raid size |
|---|---|---|---|---|

Sources (URL, what it was used for):

-

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|

## Strategy

How vanilla raids fought it, how Era raids fight it, and where they differ.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots do today (file:function) | Plan |
|---|---|---|---|---|---|

## Budgets

- Healing: raid damage taken per second, healer throughput, mana over the 90th-percentile length.
- Threat: resets, drops, the reference per target.
- Damage: timers, heal-to-full, adds that must die by a time.
- Resistances: share of damage by school, what the sets reach.

## Bot logic

- Tactics entry: fields used and why.
- New code: what, where, which hook, which `tactic` log line explains it.
- Positions: each spot with its `.harness ground` liquid check and path check.

## Timeline walk

Second by second for the first two cycles of each timer and each phase change, against each role.

## Review

What the independent review found, what was fixed, what was rejected and why.

## Residual risks

| Risk | What would show it in the first pull's data |
|---|---|

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
