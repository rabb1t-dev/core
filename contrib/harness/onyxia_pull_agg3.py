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


# Fight window: first Grav on Onyxia to wipe
start = end = None
for i, l in enumerate(lines):
    if "bot='Grav'" in l and "victim='Onyxia'" in l and start is None:
        start = i
    if start and "bot='Grav'" in l and "victim='Onyxia'" in l:
        end = i
# extend to wipe
for i in range(end or len(lines) - 1, len(lines)):
    if "min_vhp=0" in l:
        break
    if i > (end or 0) + 15000:
        break
    end = i
seg = lines[start : end + 500] if start else lines[-8000:]
print(f"fight_seg {start}..{end} lines={len(seg)}")

grav = [
    l
    for l in seg
    if "bot='Grav'" in l and "role=tank" in l and "tick" in l and "Onyxia" in l
]
loss = [l for l in grav if re.search(r"hasaggro=(0|false)", l)]
print(f"grav_onyxia_ticks={len(grav)} hasaggro_0={len(loss)}")
if loss:
    d = parse(loss[0])
    print("first loss in fight:", loss[0][:250])
    idx = seg.index(loss[0])
    # same timestamp ticks
    ts = loss[0][:19]
    for x in seg[max(0, idx - 5) : idx + 15]:
        if "tick bot=" in x and "Onyxia" in x:
            dx = parse(x)
            print(
                f"  {dx.get('bot')} ha={dx.get('hasaggro')} top={dx.get('top')} "
                f"mt={dx.get('mythreat')} tt={dx.get('topthreat')} vdist={dx.get('vdist')} "
                f"victim={dx.get('victim')}"
            )

# when she not on grav - use tank ticks where top!=grav or hasaggro=0 on grav
grav_loss_real = [
    l
    for l in grav
    if parse(l).get("hasaggro") == "0" and parse(l).get("victim") == "Onyxia"
]
print(f"grav_onyxia_hasaggro0={len(grav_loss_real)}")
if grav_loss_real:
    d = parse(grav_loss_real[0])
    print("grav lost on onyxia:", grav_loss_real[0][:240])

herd = [l for l in seg if "herd bot=" in l and "peel" in l]
print(f"herd_peel_lines={len(herd)}")
for h in herd[:5]:
    print(h[20:200])

huddle = [l for l in seg if "huddle bot=" in l]
onyxia_huddle = [l for l in seg if "onyxia" in l.lower() and "huddle" in l]
print(f"huddle={len(huddle)} onyxia_huddle={len(onyxia_huddle)}")
for h in huddle[:8]:
    print(h[20:200])

# Grav pos when hasaggro=0
poses = [
    (parse(l).get("hasaggro"), parse(l).get("vdist"), parse(l).get("pos"), parse(l).get("moving"))
    for l in grav_loss_real[:: max(1, len(grav_loss_real) // 5)][:8]
]
print("grav_loss_samples:", poses)

tanks = [l for l in seg if "onyxiatank bot='Grav'" in l]
print(f"onyxiatank_grav={len(tanks)}")
for t in tanks[:12]:
    print(t[20:200])