#!/usr/bin/env python3
import re
from collections import Counter

LOG = "/home/rabb1t/server/logs/Server.log"
with open(LOG, "rb") as f:
    f.seek(0, 2)
    s = f.tell()
    f.seek(max(0, s - 12_000_000))
    lines = f.read().decode("utf-8", errors="replace").splitlines()


def parse(line):
    return {
        m.group(1): m.group(2).strip("'\"")
        for m in re.finditer(r"(\w+)=([^\s]+)", line)
    }


grav = [l for l in lines if "bot='Grav'" in l and "role=tank" in l and "tick bot=" in l]
print(f"Grav_tank_ticks={len(grav)}")
hasaggro0 = [l for l in grav if re.search(r"hasaggro=(0|false)", l)]
print(f"Grav_hasaggro_0={len(hasaggro0)}")
if hasaggro0:
    print("first_grav_loss:", hasaggro0[0][:260])
    print(parse(hasaggro0[0]))
    ts = hasaggro0[0][:19]
    same = [
        x
        for x in lines
        if x.startswith(ts) and "tick bot=" in x and "Onyxia" in x
    ]
    for x in same[:12]:
        d = parse(x)
        print(
            f"  {d.get('bot')} role={d.get('role')} hasaggro={d.get('hasaggro')} "
            f"mythreat={d.get('mythreat')} top={d.get('top')} vdist={d.get('vdist')}"
        )

first_p2 = None
for i, l in enumerate(lines):
    if "vhp=" in l and "Onyxia" in l:
        m = re.search(r"vhp=([\d.]+)", l)
        if m and float(m.group(1)) <= 65:
            first_p2 = i
            break
seg = lines[max(0, first_p2 - 12000) : first_p2] if first_p2 else []
hunt = [
    l
    for l in seg
    if "tick bot=" in l and "class=3" in l and "Onyxia" in l
]
print(f"\nP1_hunter_ticks_window={len(hunt)} first_p2_line={first_p2}")
for name in ["Thorn", "Berry", "Slick", "Plix"]:
    ht = [l for l in hunt if f"bot='{name}'" in l]
    if not ht:
        continue
    auto = sum(
        1 for l in ht if parse(l).get("autorepeat", "0") not in ("0", "false")
    )
    mov = Counter(parse(l).get("mgen") for l in ht)
    vdist = [float(parse(l).get("vdist") or 0) for l in ht]
    gate = Counter(parse(l).get("gate") for l in ht)
    print(
        f"{name}: n={len(ht)} auto={auto} mgen={mov.most_common()} "
        f"vdist_avg={sum(vdist)/len(vdist):.1f} gate={gate.most_common(3)}"
    )
    holds = [l for l in seg if "onyxiahold" in l and name in l]
    for h in holds[:3]:
        print(" ", h[20:200])

casts = [l for l in lines if "cast bot=" in l][-15:]
print("\ncast_samples (last 15):")
for c in casts:
    print(c[:200])

# Trix path - positions
trix = [
    l
    for l in lines
    if re.search(r"bot='Trix'", l) and "tick bot=" in l and "vhp=" in l
]
in_p2 = False
p2t = []
for l in lines:
    if "victim='Onyxia'" in l:
        m = re.search(r"vhp=([\d.]+)", l)
        if m and float(m.group(1)) <= 65:
            in_p2 = True
    if in_p2 and "bot='Trix'" in l and "tick bot=" in l:
        p2t.append(parse(l))
print(f"\nTrix p2 parsed ticks={len(p2t)}")
if p2t:
  positions = [(d.get("pos"), d.get("vdist"), d.get("mgen"), d.get("gate"), d.get("moving")) for d in p2t[::max(1,len(p2t)//8)]]
  for p in positions:
      print(" ", p)

# Who attacks when grav hasaggro=0 - attackers field on grav tick
if hasaggro0:
    d = parse(hasaggro0[0])
    print(f"\nGrav attackers={d.get('attackers')} nearby={d.get('nearby')}")

aggro_lines = [
    l
    for l in lines
    if re.search(r"onyxia.*(totank|to.?tank|aggro|transfer|run.*tank)", l, re.I)
]
print(f"onyxia_tank_run_lines={len(aggro_lines)}")
for a in aggro_lines[-10:]:
    print(a[:220])