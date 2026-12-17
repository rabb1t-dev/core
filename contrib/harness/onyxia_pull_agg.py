#!/usr/bin/env python3
"""Aggregate latest Onyxia pull from Server.log (run on Pi)."""
import re
from collections import Counter

LOG = "/home/rabb1t/server/logs/Server.log"

with open(LOG, "rb") as f:
    f.seek(0, 2)
    size = f.tell()
    chunk = min(size, 12_000_000)
    f.seek(size - chunk)
    data = f.read().decode("utf-8", errors="replace")

lines = data.splitlines()

phase2_idx = None
for i in range(len(lines) - 1, -1, -1):
    if "10184" in lines[i] or "Onyxia" in lines[i]:
        m = re.search(r"vhp=([\d.]+)", lines[i])
        if m:
            v = float(m.group(1))
            if 60 < v <= 65:
                phase2_idx = i
                break

fight_start = None
search_from = phase2_idx if phase2_idx else len(lines) - 1
for i in range(search_from, max(0, search_from - 80000), -1):
    if "onyxiatank" in lines[i] or ("role=tank" in lines[i] and "10184" in lines[i]):
        fight_start = i
        break
if fight_start is None:
    for i in range(len(lines) - 1, max(0, len(lines) - 150000), -1):
        if "onyxiatank" in lines[i]:
            fight_start = i
            break

print(
    f"fight_start_line_approx={fight_start}, phase2_idx={phase2_idx}, tail_lines={len(lines)}"
)
segment = lines[fight_start:] if fight_start else lines[-40000:]


def parse_tick(line):
    d = {}
    for m in re.finditer(r"(\w+)=([^\s]+)", line):
        d[m.group(1)] = m.group(2).strip("'\"")
    return d


tank_ticks = [
    l
    for l in segment
    if "role=tank" in l and "tick bot=" in l and ("10184" in l or "Onyxia" in l)
]
hasaggro_flips = 0
prev = None
flip_events = []
for l in tank_ticks:
    d = parse_tick(l)
    ha = d.get("hasaggro", "")
    if prev is not None and ha != prev:
        hasaggro_flips += 1
        flip_events.append(
            (
                d.get("hasaggro"),
                d.get("top"),
                d.get("mythreat"),
                d.get("topthreat"),
                d.get("victim"),
                l[:160],
            )
        )
    prev = ha

loss_lines = [
    l
    for l in tank_ticks
    if re.search(r"hasaggro=(0|false)", l)
]
print(f"\n=== AGGRO tank_ticks={len(tank_ticks)} flips={hasaggro_flips} ===")
if loss_lines:
    d = parse_tick(loss_lines[0])
    print("first_hasaggro_loss:", loss_lines[0][:220])
    print(
        f"  mythreat={d.get('mythreat')} topthreat={d.get('topthreat')} top={d.get('top')} "
        f"vdist={d.get('vdist')} moving={d.get('moving')} melee={d.get('melee')} pos={d.get('pos')}"
    )
    idx = segment.index(loss_lines[0])
    window = segment[max(0, idx - 30) : idx + 40]
    victims = Counter()
    for wl in window:
        if "tick bot=" in wl:
            wd = parse_tick(wl)
            v = wd.get("victim", "")
            if "10184" in v or v == "Onyxia":
                victims[wd.get("bot", "?")] += 1
    print("  victim_counts_near_loss:", victims.most_common(6))

for fe in flip_events[:6]:
    print("  flip:", fe)

knock = [l for l in segment if "19633" in l or "Knock Away" in l]
print(f"knock_away_lines={len(knock)}")
if knock:
    print("  ", knock[0][:200])

# Trix
print("\n=== TRIX ===")
trix_ticks = [
    l for l in segment if re.search(r"bot=['\"]?Trix\b", l) and "tick bot=" in l
]
print(f"all_trix_ticks={len(trix_ticks)}")
if trix_ticks:
    d0 = parse_tick(trix_ticks[0])
    print(f"class={d0.get('class')} role={d0.get('role')}")

in_p2 = False
p2_trix = []
for l in segment:
    m = re.search(r"vhp=([\d.]+)", l)
    if m and float(m.group(1)) <= 65:
        in_p2 = True
    if in_p2 and re.search(r"bot=['\"]?Trix\b", l) and "tick bot=" in l:
        p2_trix.append(l)

print(f"phase2_trix_ticks={len(p2_trix)}")
if p2_trix:
    moving = Counter(parse_tick(l).get("moving", "?") for l in p2_trix)
    mgen = Counter(parse_tick(l).get("mgen", "?") for l in p2_trix)
    casting = sum(1 for l in p2_trix if parse_tick(l).get("casting", "0") not in ("0", "false"))
    auto = sum(
        1 for l in p2_trix if parse_tick(l).get("autorepeat", "0") not in ("0", "false")
    )
    gate = Counter(parse_tick(l).get("gate", "none") for l in p2_trix)
    vdist = [
        float(parse_tick(l).get("vdist") or 0)
        for l in p2_trix
        if parse_tick(l).get("vdist")
    ]
    victims = Counter(parse_tick(l).get("victim", "?") for l in p2_trix)
    print(
        f"moving={moving.most_common()} mgen={mgen.most_common()} "
        f"casting={casting}/{len(p2_trix)} autorepeat={auto}/{len(p2_trix)}"
    )
    print(f"gate={gate.most_common(5)} vdist_avg={sum(vdist)/max(1,len(vdist)):.1f} victims={victims.most_common(5)}")
    print("mid_sample:", p2_trix[len(p2_trix) // 2][:220])

# Hunters phase 1
print("\n=== HUNTERS P1 ===")
in_p2 = False
for hname in ["Thorn", "Berry"]:
    in_p2 = False
    h_ticks = []
    for l in segment:
        m = re.search(r"vhp=([\d.]+)", l)
        if m and float(m.group(1)) <= 65:
            in_p2 = True
        if in_p2:
            continue
        if re.search(rf"bot=['\"]?{hname}\b", l) and "tick bot=" in l:
            h_ticks.append(l)
    auto = sum(
        1 for l in h_ticks if parse_tick(l).get("autorepeat", "0") not in ("0", "false")
    )
    mov = sum(
        1
        for l in h_ticks
        if parse_tick(l).get("moving", "0") not in ("0", "false", "IDLE")
    )
    mgen19 = sum(1 for l in h_ticks if parse_tick(l).get("mgen") == "19")
    holding = [l for l in segment if "onyxiahold" in l and hname in l]
    print(
        f"{hname}: ticks={len(h_ticks)} autorepeat={auto} moving={mov} mgen19={mgen19} holds={len(holding)}"
    )
    if h_ticks:
        print("  sample:", h_ticks[min(50, len(h_ticks) - 1)][:200])
    if holding:
        print("  hold:", holding[0][:160])

# Phase 2
print("\n=== PHASE 2 ===")
in_p2 = False
p2_lines = []
first_p2 = None
for l in segment:
    m = re.search(r"vhp=([\d.]+)", l)
    if m:
        v = float(m.group(1))
        if v <= 65 and not in_p2:
            in_p2 = True
            first_p2 = v
    if in_p2:
        p2_lines.append(l)

breath = [
    l
    for l in p2_lines
    if re.search(r"breath|17086|Deep Breath|OnyxiaBreath", l, re.I)
]
still_down = [l for l in p2_lines if "still down" in l.lower()]
casts_ok = [l for l in p2_lines if "cast bot=" in l and "result=ok(0)" in l]
casts_fail = [l for l in p2_lines if "cast bot=" in l and "result=fail" in l]
vmin = 100.0
for l in p2_lines:
    m = re.search(r"vhp=([\d.]+)", l)
    if m:
        vmin = min(vmin, float(m.group(1)))

print(
    f"p2_lines={len(p2_lines)} first_p2_vhp={first_p2} min_vhp={vmin} "
    f"breath_lines={len(breath)} still_down={len(still_down)} "
    f"cast_ok={len(casts_ok)} cast_fail={len(casts_fail)}"
)
for b in breath[:4]:
    print("  breath:", b[:200])
for s in still_down[:10]:
    print("  down:", s[:130])

hold_p2 = Counter()
for l in p2_lines:
    if "onyxiahold" in l:
        mr = re.search(r"reason=(.+)$", l)
        if mr:
            hold_p2[mr.group(1)[:50]] += 1
print("hold_reasons:", hold_p2.most_common(10))

# tank move samples
tm = [l for l in segment if "onyxiatank" in l][-15:]
print("\n=== TANK MOVE (last 15) ===")
for t in tm:
    print(t[:200])