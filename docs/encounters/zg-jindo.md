# Jin'do the Hexxer (Zul'Gurub, map 309)

Status: server audited; bot logic in progress.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 11380 | Jin'do the Hexxer | 3 (world boss) | 63 | 319,800 (class 2 base 2,665 x 120) | `boss_jindo` | 0 | Melee ~2,025 per 2.0 s swing before armour (118.8 x 17.05). Resists 15 all. Detection 20 yd. `mechanic_immune_mask` 650854235 |
| 14986 | Shade of Jin'do | 0 (patch 8+) | 57-60 | ~1,400-1,526 | `mob_shade_of_jindo` | 0 | Invisible (24307, invisibility type 2, level 1000). Only damage from a caster carrying Delusions counts |
| 14987 | Powerful Healing Ward | 0 | 60 | 1,000 (spell value) | TotemAI | 0 | Casts 24310: 24311 every 3 s, 10,000 healing on Jin'do only (`spell_script_target`) |
| 15112 | Brain Wash Totem | 0 | 60 | 4,000 (spell value) | `mob_brain_wash` | 0 | Avoidance aura 23198. Channels 24261 on one player |
| 14826 | Sacrificed Troll | 0 | 60 | 763 | none | 0 | Ten permanent spawns in the pit, guids 49078-49087, respawn 10 s, detection 18 yd |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_jindo.cpp`. `instance_zulgurub.cpp` only stores his guid and encounter state.
- Spawn: guid 49655, (-11515.8, -1275.5, 79.7), facing west, no movement. Respawn 259,200 s.
- No creature linking. Ten level 60 elites (4075-coded rats aside: 14825 Withered Mistress x4, 14882 Atal'ai Mistress x4, 14883 Voodoo Slave x2) stand 8-20 yards in front of him, and four more Withered Mistresses at 29-33 yards, one of them patrolling. All must be dead before he is pulled.
- The pit: Banish lands at (-11582.9, -1251.2, 90) and drops to the floor at 77.6, 71 yards west of his spawn. More packs stand 95-100 yards from him on the far side of the pit.

## Mechanics

Timers: server from the script; Era as 10th / 50th / 90th percentile over the ten fights below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Melee | | ~2,025 a swing, 2.0 s | 701 average after armour and avoidance, 3,071 max | | matches |
| Brain Wash Totem | 24262 summons 15112; 24261 charm (aura 6, no dispel type, no mechanic, no duration, channelled) | First 10-20 s, then 10-30 s. **The totem kills itself on its first update** (see defects), so nobody is ever charmed | First 12.6 / 18.1 / 29.1, gap 12.9 / 14.5 / 25.8. 67 charms from 64 totems; the charm lasts 1.6 / 3.3 / 6.6 s, until the totem dies | TenTonHammer 2005: "just over 4000 health", sheep the controlled player while the totem dies | **server wrong, easier** |
| Powerful Healing Ward | 24309 summons 14987; 24311 heals 10,000 | First 20-30 s, then 20-30 s, none while one stands | First 22.4 / 25.9 / 35.6, gap 21.0 / 24.3 / 30.7. Only 18 heals landed in ten fights: most wards die before their first tick | TenTonHammer: "just over 1000 hp", first priority | matches |
| Hex | 17172, magic, confuse + transform, 5 s, 20 yd | On his victim. First 20-50 s, then 20-60 s. Victim's threat goes to zero and comes back when the aura ends | First 22.6 / 40.4 / 75.9, gap 22.5 / 48.4 / 58.3. Lasts 1.6 / 2.7 / 5.0 s (dispelled) | Dispel at once; tanks swap | matches |
| Delusions of Jin'do | 24306, curse, 175-225 shadow every 2 s and invisibility detection 9,999+ of type 2, 20 s | Random player. First 3-6 s, then 3-9 s | First 3.4 / 6.2 / 11.4, gap 3.2 / 4.9 / 11.3. Lasts 13.0 / 20.0 / 20.0 s: raids leave it on | Three of four sources: do **not** decurse, the carrier is who can kill the shades | matches |
| Shade of Jin'do | 24308 summons 14986 (duration index 26); 24458 Shadow Shock 602-698 shadow, instant | Every 7-8 s, on the last player cursed. Shocks its victim every 2 s | 7-25 a fight, one per ~8 s. A shade nobody kills stays (one lasted 142 s). Shock 568 average, 49-412 raid damage a second: the raids that killed them quickly took a sixth of what the slow ones did | ~1,500 health; carriers kill them at once | matches |
| Banish | 24466, teleport to the pit | Random player. First 15-30 s, then 15-35 s | First 22.4 / 24.2 / 45.0, gap 16.2 / 25.9 / 62.9 | "Run back immediately"; a mage kills the skeletons | matches (server slightly more often) |
| Sacrificed Trolls | melee | Ten, 763 health, respawn 10 s | 72 a hit average, 27-61 raid damage a second | Respawn ~20 s (TenTonHammer) | matches |

Era fights used (WarcraftLogs encounter 50792):

| Report | Fight | Kill | Length | Raid deaths |
|---|---|---|---|---|
| fqYpB6mRHWNJFzw7 | 91 | yes | 115 s | 5 |
| dQCfmxX7DBrtkzTn | 68 | yes | 103 s | 0 |
| 4vgTMBJNFfCRmZrp | 109 | yes | 120 s | 3 |
| cdHJAMVGYxXPB8FT | 76 | yes | 132 s | 2 |
| GCBcLbH2NYM6hf3p | 59 | **wipe at 20%** | 208 s | 17 |
| GCBcLbH2NYM6hf3p | 62 | yes | 120 s | 2 |
| b7JF8fAndzVGWjQx | 63 | yes | 84 s | 0 |
| d8LzxcPT1f6bnrGv | 48 | yes | 66 s | 0 |
| ZtYragmVT2XzWcJp | 90 | yes | 101 s | 3 |
| t73KYzWbXrDm4GxH | 47 | yes | 123 s | 4 |

Raid damage taken 556-1,141 a second in all: his melee 201-511, Delusions 153-366, Shadow Shock 49-412, trolls 27-61.

Sources:

- https://www.tentonhammer.com/guides/zul-gurrub-boss-guide-boss-7-jin-do-the-hexxer (28 Sep 2005): totem and shade health, ward first, sheep the controlled, a mage on pit duty.
- https://us.millenium.gg/guide/6831.html?page=8 (Apr 2020): clear the room first; do not remove the curse from the damage dealers; dispel Hex quickly.
- https://www.thecomfywizard.com/posts/wow-classic-zg-quick-guide: kill totems at once, run back from the pit, carriers kill shades, dispel after the shades are dead.
- https://wow-anniversary.fi/en/zul-gurub/ (Aug 2026): ward > brain wash totem > shades > Jin'do; tank him in the centre.
- Wowhead's guide body, Icy Veins and the wiki pages could not be read.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Brain Wash Totem dies the instant it is summoned | 24262 is `SPELL_EFFECT_SUMMON_TOTEM`, so 15112 is a `Totem`; `Unit::CanHaveThreatList` is false for totems, its threat list is always empty, `SelectHostileTarget()` returns false, and `mob_brain_wash_totemAI::UpdateAI` answers that with `DisappearAndDie()`. Read from the code; no fight here has been recorded to confirm it. Era: 67 charms in ten fights | pending | |
