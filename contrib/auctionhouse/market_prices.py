#!/usr/bin/env python3
"""Fills `auction_market_price` for the simulated auction market (AHBot.Market.* in mangosd.conf).

Runs on the Pi, once a day at most:

    python3 market_prices.py            download if newer, calibrate, write the table, reload the bot
    python3 market_prices.py --report   calibrate and print the fit and a sample, write nothing
    python3 market_prices.py --offline  use the last download, do not fetch

Where the numbers come from
---------------------------
TradeSkillMaster publishes Classic Era region pricing as a public CSV, refreshed every few hours:
what each item sells for (avgSalePrice), what it is listed at (marketValue), how often a listing
sells (saleRate) and how many sell a day on a realm (soldPerDay). Terms: download each file at
most once per update; attribute "Pricing data from TradeSkillMaster" when showing it to others;
do not republish it in bulk. https://tradeskillmaster.com/public-data

Why it is calibrated, and how
-----------------------------
Era prices are today's economy, years of gold inflation on top of 2006. One multiplier cannot
undo that, because inflation was not even: endgame materials and anything a raid needs rose far
more than levelling goods, which are still close to their vendor values. So the mapping is fitted
from real 2005-2006 prices, `vanilla_prices_2006.csv` beside this script, each row with its
source. Those are medians of auctions seen listed (Allakhazam's site-wide figure over its last
1000 uploaded records), so they are paired with what Era lists the item at, TSM's marketValue,
like with like. Gear, recipes and pets do not set the slope: their medians count the same
unsold asking price over and over, which says what they were offered at, not how the economy
scaled. They do set their own group's level, with the slope held, since a fit on materials
alone prices Era's gear at about half what 2006 asked for it. For the materials the script fits

    log(price_2006) = a_group + b * log(price_era)

by least squares: one slope b for everything, and an intercept per item group when that group has
enough anchors, the overall intercept otherwise. A slope under 1 is the finding that dear things
inflated more than cheap ones. Then two hard limits from the game itself, which hold in any year:

  * an item with a 2006 price of its own uses that price, not the fit: inflation since 2006 is
    item by item (Black Lotus is about seven times its 2006 price, Nexus Crystal a quarter of
    it), so the fit is only for items nobody recorded;
  * nothing sells below what a vendor pays for it (item_template.sell_price);
  * nothing a vendor sells without limit goes above the vendor's price (npc_vendor, maxcount 0).

What raid an item needs
-----------------------
The simulated sellers list nothing the guild could not have: an item that comes only from raids
not yet cleared stays off the house (the server unlocks a raid the first time its last boss dies
with a real player present, `auction_market_unlock`). This script works out, for every item, the
raids it comes only from, `requires_maps`:

  * every way to get it is followed: creature loot (with reference tables), skinning and
    pickpocketing, chests, the contents of containers, fishing and vendors;
  * a source outside the seven raids, anywhere in the world or in a dungeon, frees the item;
  * a crafted item needs everything its recipe needs: each reagent, and the recipe item when the
    spell comes only from one. So Flarecore gear waits for Molten Core's cores;
  * where there is more than one way, the one reached earliest in the raid order counts;
  * creatures a script summons have no spawn row; their raid is the folder their script is in;
  * a creature that mostly stands inside a raid is a raid creature: a few of its kind placed
    outside the gate (fifteen Hakkari Priests outside Zul'Gurub) do not free its loot.

Vanilla staples
---------------
Era's sales rates are today's economy, not 2006's: Devilsaur Leather sells a few a week on an
Era realm, where every 1.12 house had it. So some items are marked staples, and for those the
sales rate is raised to a floor, and the server keeps a couple listed in each
faction house at all times (AHBot.Market.StapleListings). A staple is
  * a material or consumable with a 2006 price in vanilla_prices_2006.csv, which is to say one
    traded often enough in 2006 for Allakhazam to hold a thousand price records of it; or
  * a reagent of a recipe whose product a level 60 used: a consumable or tradeable gear of item
    level 55 and up. Vendor goods are left out, since the vendor stocks them.
A staple's floor counts buyers, not units: STAPLE_BUYERS a day, each taking the small stack the
server counts a buyer as (up to five), so Devilsaur Leather sees five buyers a day, not one.
Everything else keeps Era's rate and is listed at random by it, so the rest of the house varies.

Vanilla gear demand
-------------------
The same gap for gear: Era barely trades the tradeable blues a level 60 wore in 2006 (Tier 0 belts
and bracers sell none a day), so a player listing of one would never meet a buyer. Tradeable
(not bind on pickup) armour and weapons of item level GEAR_LEVEL and up get at least
GEAR_PER_DAY[quality] buyers a day.

Recipes follow what they make. Era's recipe sales are near zero because a years-old realm's
crafters learned them long ago, while in 2006 new crafters kept arriving. So a tradeable recipe
gets at least RECIPE_SHARE of its product's sales a day (Elixir of Frost Power sells about seven a
day, so its recipe about one every three days), and never less than RECIPE_MIN_PER_DAY.

Thin markets
------------
Era's listing figure is junk for an item that barely trades: Recipe: Elixir of Frost Power lists
at 2000g and sells at 22g. When the listing figure is more than THIN_MARKET times the sale price
scaled to a listing, the scaled sale price is used instead.

`--report` prints the fit, its error on the anchors, and a sample of before and after, so the
calibration can be checked before it reaches the server.
"""

import csv
import io
import json
import math
import os
import re
import subprocess
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
CACHE = os.path.expanduser("~/.cache/auction-market")
URL = "https://public-data.tradeskillmaster.com/classic/us/region/items.csv"
ANCHORS = os.path.join(HERE, "vanilla_prices_2006.csv")
CONF = os.path.expanduser("~/server/etc/mangosd.conf")
MIN_GROUP_ANCHORS = 5
STAPLE_BUYERS = 5.0
GEAR_LEVEL = 55
GEAR_PER_DAY = {3: 1.5, 4: 0.5}     # rare, epic
RECIPE_SHARE = 0.05     # recipe buyers a day, as a share of the product's sales a day
RECIPE_MIN_PER_DAY = 0.05
THIN_MARKET = 20.0     # Pattern: Robe of the Archmage lists at 12x its sales and was 200g in 2006
STAPLE_PRODUCT_LEVEL = 55

# The raids in the order a guild clears them, and the script folders their bosses live in.
RAID_ORDER = [249, 409, 309, 509, 469, 531, 533]
RAID_FOLDERS = {"onyxias_lair": 249, "molten_core": 409, "zulgurub": 309, "ruins_of_ahnqiraj": 509,
                "blackwing_lair": 469, "temple_of_ahnqiraj": 531, "naxxramas": 533}
SCRIPTS = os.path.join(HERE, "..", "..", "src", "scripts")

# Item groups for the per-group intercept, by item_template.class.
GROUPS = {0: "consumable", 7: "trade goods", 9: "recipe", 2: "gear", 4: "gear"}


def group_of(item_class):
    return GROUPS.get(item_class, "other")


def db(key):
    for line in open(CONF):
        if line.startswith(key):
            return re.search(r'"(.*)"', line).group(1).split(";")
    sys.exit(f"{key} not found in {CONF}")


def mysql(info, sql, read=True):
    host, port, user, password, name = info
    result = subprocess.run(["mysql", "-h", host, "-P", port, "-u", user, name, "-N", "-B", "-e", sql]
                            if read else ["mysql", "-h", host, "-P", port, "-u", user, name],
                            input=None if read else sql, env=dict(os.environ, MYSQL_PWD=password),
                            capture_output=True, text=True)
    if result.returncode:
        sys.exit(result.stderr)
    return [line.split("\t") for line in result.stdout.splitlines()] if read else None


def download(offline):
    """The region file, fetched only when TSM has published a newer one."""
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, "items.csv")
    if offline and os.path.exists(path):
        return path
    request = urllib.request.Request(URL, headers={"User-Agent": "vmangos-market/1.0"})
    if os.path.exists(path):
        request.add_header("If-Modified-Since",
                           __import__("email.utils").utils.formatdate(os.path.getmtime(path), usegmt=True))
    try:
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
        with open(path + ".tmp", "wb") as out:
            out.write(data)
        os.replace(path + ".tmp", path)
    except urllib.error.HTTPError as error:
        if error.code != 304:
            raise
    return path


def load_era(path):
    era = {}
    with open(path, newline="", encoding="utf-8") as handle:
        for row in csv.DictReader(handle):
            era[int(row["itemId"])] = {
                "market": int(float(row["marketValue"] or 0)),
                "sale": int(float(row["avgSalePrice"] or 0)),
                "rate": float(row["saleRate"] or 0),
                "per_day": float(row["soldPerDay"] or 0),
                "updated": row["updatedAt"].replace("T", " ").rstrip("Z"),
            }
    return era


FIT_EXCLUDED = {"gear_boe", "recipe", "pet"}


def era_price(row, sale_to_market):
    """What Era lists an item at, to set beside a 2006 listing median. An item with no listing
    figure falls back to its sale price scaled by the typical gap between the two, and so does
    one whose listing figure is far above what it actually sells for (see Thin markets)."""
    from_sale = int(row["sale"] / sale_to_market) if sale_to_market and row["sale"] > 0 else 0
    if row["market"] > 0 and (not from_sale or row["market"] <= from_sale * THIN_MARKET):
        return row["market"]
    return from_sale


def fit(pairs, level_only=()):
    """Least squares for log(p2006) = a_group + b log(p_era). pairs: (group, era, vanilla).
    level_only pairs set only their group's intercept, at the slope the others give."""
    xs = [math.log(e) for _, e, _ in pairs]
    ys = [math.log(v) for _, _, v in pairs]
    n = len(pairs)
    mx, my = sum(xs) / n, sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx if sxx else 1.0
    a = my - b * mx
    intercepts = {}
    every = list(pairs) + list(level_only)
    xs = [math.log(e) for _, e, _ in every]
    ys = [math.log(v) for _, _, v in every]
    for g in {g for g, _, _ in every}:
        members = [(x, y) for (gg, _, _), x, y in zip(every, xs, ys) if gg == g]
        if len(members) >= MIN_GROUP_ANCHORS:
            intercepts[g] = sum(y - b * x for x, y in members) / len(members)
    return {"a": a, "b": b, "groups": intercepts, "anchors": n + len(level_only)}


def apply(model, group, era):
    a = model["groups"].get(group, model["a"])
    return math.exp(a + model["b"] * math.log(era))


def script_maps():
    """Script name -> raid map, from the folder the script registers in."""
    found = {}
    for root, _, files in os.walk(SCRIPTS):
        folder = next((f for f in RAID_FOLDERS if os.sep + f in root), None)
        if not folder:
            continue
        for name in files:
            if name.endswith(".cpp"):
                text = open(os.path.join(root, name), errors="ignore").read()
                for script in re.findall(r'->Name\s*=\s*"([^"]+)"', text):
                    found[script] = RAID_FOLDERS[folder]
    return found


def raid_requirements(world):
    """item -> sorted list of raid maps it comes only from (absent: obtainable elsewhere)."""
    raids = set(RAID_ORDER)
    FREE = frozenset()

    def cost(req):
        return max((RAID_ORDER.index(m) + 1 for m in req), default=0)

    def better(a, b):
        return a if b is None or cost(a) < cost(b) else b

    def table(name):
        rows = {}
        for entry, item, ref in mysql(world, f"SELECT entry, item, mincountOrRef FROM {name}"):
            rows.setdefault(int(entry), []).append((int(item), int(ref)))
        return rows

    reference = table("reference_loot_template")

    def items_of(loot, entry, seen=None):
        seen = seen or set()
        for item, ref in loot.get(entry, []):
            if ref < 0:
                if -ref not in seen:
                    seen.add(-ref)
                    yield from items_of(reference, -ref, seen)
            else:
                yield item

    req = {}

    def offer(item, r):
        req[item] = better(r, req.get(item))

    def where(maps):
        """The requirement of a source found in these maps: free if any is outside the raids."""
        if not maps or any(m not in raids for m in maps):
            return None if not maps else FREE
        return min((frozenset([m]) for m in maps), key=cost)

    # Creatures: where they stand, or the raid whose folder their script is in.
    counts = {}
    for row in mysql(world, "SELECT id, id2, id3, id4, id5, map FROM creature"):
        for c in row[:5]:
            if c != "0":
                per_map = counts.setdefault(int(c), {})
                per_map[int(row[5])] = per_map.get(int(row[5]), 0) + 1
    spawned = {}
    for c, per_map in counts.items():
        inside = sum(n for m, n in per_map.items() if m in raids)
        maps = set(per_map)
        if inside * 2 > sum(per_map.values()):
            maps = {m for m in maps if m in raids}
        spawned[c] = maps
    by_script = script_maps()
    loot = {name: table(name) for name in ("creature_loot_template", "skinning_loot_template",
                                           "pickpocketing_loot_template", "gameobject_loot_template",
                                           "item_loot_template")}
    for entry, loot_id, skin, pick, script in mysql(world, """
            SELECT t.entry, t.loot_id, t.skinning_loot_id, t.pickpocket_loot_id, t.script_name
            FROM creature_template t JOIN (SELECT entry, MAX(patch) p FROM creature_template GROUP BY entry) m
              ON m.entry = t.entry AND m.p = t.patch"""):
        maps = spawned.get(int(entry)) or ({by_script[script]} if script in by_script else set())
        r = where(maps)
        if r is None:
            continue
        for name, lid in (("creature_loot_template", loot_id), ("skinning_loot_template", skin),
                          ("pickpocketing_loot_template", pick)):
            if lid != "0":
                for item in items_of(loot[name], int(lid)):
                    offer(item, r)

    # Chests and other loot objects.
    go_maps = {}
    for gid, gmap in mysql(world, "SELECT id, map FROM gameobject"):
        go_maps.setdefault(int(gid), set()).add(int(gmap))
    for entry, loot_id in mysql(world, """
            SELECT t.entry, t.data1 FROM gameobject_template t
            JOIN (SELECT entry, MAX(patch) p FROM gameobject_template GROUP BY entry) m
              ON m.entry = t.entry AND m.p = t.patch WHERE t.type IN (3, 25)"""):
        r = where(go_maps.get(int(entry), set()))
        if r is not None and loot_id != "0":
            for item in items_of(loot["gameobject_loot_template"], int(loot_id)):
                offer(item, r)

    # Fishing and vendors are out in the world.
    for (item,) in mysql(world, "SELECT item FROM fishing_loot_template WHERE mincountOrRef > 0"):
        offer(int(item), FREE)
    for (item,) in mysql(world, "SELECT DISTINCT item FROM npc_vendor"):
        offer(int(item), FREE)

    # Crafting: spell -> (product, reagents); recipe items teaching each spell.
    crafts = []
    for row in mysql(world, """
            SELECT s.entry, s.effect1, s.effectItemType1, s.effect2, s.effectItemType2, s.effect3, s.effectItemType3,
                   s.reagent1, s.reagent2, s.reagent3, s.reagent4, s.reagent5, s.reagent6, s.reagent7, s.reagent8
            FROM spell_template s JOIN (SELECT entry, MAX(build) b FROM spell_template GROUP BY entry) m
              ON m.entry = s.entry AND m.b = s.build"""):
        products = [int(row[i + 1]) for i in (1, 3, 5) if row[i] == "24" and row[i + 1] != "0"]
        reagents = [int(r) for r in row[7:15] if r != "0"]
        if products and reagents:
            crafts.append((int(row[0]), products, reagents))
    teaches = {}
    for item, spell in recipe_spells(world).items():
        teaches.setdefault(spell, []).append(item)

    # Containers and crafts feed each other, so settle them together.
    for _ in range(12):
        changed = False
        for container in list(loot["item_loot_template"]):
            r = req.get(container)
            if r is None:
                continue
            for item in items_of(loot["item_loot_template"], container):
                before = req.get(item)
                offer(item, r)
                changed |= req[item] != before
        for spell, products, reagents in crafts:
            parts = [req.get(r, FREE) for r in reagents]
            if spell in teaches:
                options = [req.get(i) for i in teaches[spell] if req.get(i) is not None]
                if options:
                    parts.append(min(options, key=cost))
            need = frozenset().union(*parts)
            for product in products:
                before = req.get(product)
                offer(product, need)
                changed |= req[product] != before
        if not changed:
            break

    return {item: sorted(r) for item, r in req.items() if r}


def staple_items(world, observed_materials, unlimited):
    """Materials and consumables every 1.12 house stocked."""
    products = {}
    for entry, cls, level, bonding in mysql(world, """
            SELECT t.entry, t.class, t.item_level, t.bonding FROM item_template t
            JOIN (SELECT entry, MAX(patch) p FROM item_template GROUP BY entry) m ON m.entry = t.entry AND m.p = t.patch"""):
        products[int(entry)] = (int(cls), int(level), int(bonding))
    staples = set(observed_materials)
    for row in mysql(world, """
            SELECT s.effect1, s.effectItemType1, s.effect2, s.effectItemType2, s.effect3, s.effectItemType3,
                   s.reagent1, s.reagent2, s.reagent3, s.reagent4, s.reagent5, s.reagent6, s.reagent7, s.reagent8
            FROM spell_template s JOIN (SELECT entry, MAX(build) b FROM spell_template GROUP BY entry) m
              ON m.entry = s.entry AND m.b = s.build"""):
        made = [int(row[i + 1]) for i in (0, 2, 4) if row[i] == "24" and row[i + 1] != "0"]
        used = any(products.get(p, (0, 0, 1))[1] >= STAPLE_PRODUCT_LEVEL and
                   (products[p][0] == 0 or (products[p][0] in (2, 4) and products[p][2] != 1))
                   for p in made)
        if used:
            staples.update(int(r) for r in row[6:14] if r != "0" and int(r) not in unlimited)
    return staples


def recipe_spells(world):
    """Recipe item -> the craft spell it teaches. Most recipes name the craft spell as their second
    spell; some (Recipe: Elixir of Frost Power) instead cast a learning spell first, whose
    effect 36 names the craft spell as its trigger."""
    learn = {}
    for entry, effect, trigger in mysql(world, """
            SELECT s.entry, s.effect1, s.effectTriggerSpell1 FROM spell_template s
            JOIN (SELECT entry, MAX(build) b FROM spell_template GROUP BY entry) m
              ON m.entry = s.entry AND m.b = s.build WHERE s.effect1 = 36"""):
        learn[int(entry)] = int(trigger)
    out = {}
    for item, first, second in mysql(world, """
            SELECT t.entry, t.spellid_1, t.spellid_2 FROM item_template t
            JOIN (SELECT entry, MAX(patch) p FROM item_template GROUP BY entry) m ON m.entry = t.entry AND m.p = t.patch
            WHERE t.class = 9"""):
        first, second = int(first), int(second)
        if second and second != 483:
            out[int(item)] = second
        elif first in learn:
            out[int(item)] = learn[first]
    return out


def craft_products(world):
    """Craft spell -> the items it makes."""
    out = {}
    for row in mysql(world, """
            SELECT s.entry, s.effect1, s.effectItemType1, s.effect2, s.effectItemType2, s.effect3, s.effectItemType3
            FROM spell_template s JOIN (SELECT entry, MAX(build) b FROM spell_template GROUP BY entry) m
              ON m.entry = s.entry AND m.b = s.build
            WHERE s.effect1 = 24 OR s.effect2 = 24 OR s.effect3 = 24"""):
        made = [int(row[i + 1]) for i in (1, 3, 5) if row[i] == "24" and row[i + 1] != "0"]
        if made:
            out[int(row[0])] = made
    return out


def demand_floor(info, staple, product_per_day=0.0):
    """The fewest sales a day a vanilla house would have seen; 0 where Era's own rate stands.
    product_per_day is, for a recipe, how many a day sell of what it makes."""
    if staple:
        return STAPLE_BUYERS * (min(info["stack"], 5) if info["stack"] > 1 else 1)
    if info["bonding"] in (1, 4):          # bind on pickup, quest item
        return 0.0
    if info["class"] in (2, 4) and info["level"] >= GEAR_LEVEL:
        return GEAR_PER_DAY.get(info["quality"], 0.0)
    if info["class"] == 9:
        return max(RECIPE_MIN_PER_DAY, RECIPE_SHARE * product_per_day)
    return 0.0


def main():
    offline = "--offline" in sys.argv
    report = "--report" in sys.argv
    era = load_era(download(offline))

    world = db("WorldDatabase.Info")
    items = {}
    for entry, cls, sell, buy, quality, level, bonding, stack, skill in mysql(world, """
        SELECT t.entry, t.class, t.sell_price, t.buy_price, t.quality, t.item_level, t.bonding,
               t.stackable, t.required_skill_rank FROM item_template t
        JOIN (SELECT entry, MAX(patch) patch FROM item_template GROUP BY entry) m
          ON m.entry = t.entry AND m.patch = t.patch"""):
        items[int(entry)] = {"class": int(cls), "sell": int(sell), "buy": int(buy), "quality": int(quality),
                             "level": int(level), "bonding": int(bonding), "stack": int(stack), "skill": int(skill)}
    unlimited = {int(r[0]) for r in mysql(world, "SELECT DISTINCT item FROM npc_vendor WHERE maxcount = 0")}

    ratios = sorted(r["sale"] / r["market"] for r in era.values() if r["sale"] > 0 and r["market"] > 0)
    sale_to_market = ratios[len(ratios) // 2] if ratios else 1.0

    pairs, anchor_rows, observed = [], [], {}
    level_pairs, level_rows = [], []
    if os.path.exists(ANCHORS):
        with open(ANCHORS, newline="", encoding="utf-8") as handle:
            for row in csv.DictReader(handle):
                item = int(row["item_id"] or 0)
                gold = float(row["price_gold_typical"] or 0)
                if not item or gold <= 0 or row["source_kind"] != "observation" or item not in items:
                    continue
                observed.setdefault(item, []).append(gold * 10000)
                if item not in era:
                    continue
                now = era_price(era[item], sale_to_market)
                if now <= 0:
                    continue
                pair = (group_of(items[item]["class"]), now, gold * 10000)
                if row["category"] in FIT_EXCLUDED:
                    level_pairs.append(pair)
                    level_rows.append(row)
                else:
                    pairs.append(pair)
                    anchor_rows.append(row)
    if len(pairs) < 8:
        sys.exit(f"Only {len(pairs)} usable anchors in {ANCHORS}; refusing to calibrate on so few.")
    model = fit(pairs, level_pairs)

    needs = raid_requirements(world)
    materials = set()
    with open(ANCHORS, newline="", encoding="utf-8") as handle:
        for row in csv.DictReader(handle):
            if row["item_id"] and row["source_kind"] == "observation" and row["category"] not in FIT_EXCLUDED:
                materials.add(int(row["item_id"]))
    staples = staple_items(world, materials, unlimited)
    teaches, makes = recipe_spells(world), craft_products(world)

    def product_demand(recipe):
        made = makes.get(teaches.get(recipe), [])
        return max([max(era.get(p, {}).get("per_day", 0.0),
                        demand_floor(items[p], p in staples)) for p in made if p in items] or [0.0])
    rows = []
    for item in observed:
        if item not in era and item in items:
            era[item] = {"market": 0, "sale": 0, "rate": 0.0, "per_day": 0.0, "updated": "2006-01-01 00:00:00"}
    for item, row in era.items():
        info = items.get(item)
        if not info:
            continue
        now = era_price(row, sale_to_market)
        if now <= 0 and item not in observed:
            continue
        group = group_of(info["class"])
        price = apply(model, group, now) if now > 0 else 0
        rule = group if group in model["groups"] else "overall"
        if item in observed:
            seen = sorted(observed[item])
            price, rule = seen[len(seen) // 2], "observed 2006"
        if info["sell"] and price < info["sell"] * 1.05:
            price, rule = info["sell"] * 1.05, "vendor floor"
        if item in unlimited and info["buy"] and price > info["buy"]:
            price, rule = info["buy"], "vendor ceiling"
        staple = item in staples
        per_day = max(row["per_day"], demand_floor(info, staple, product_demand(item) if info["class"] == 9 else 0.0))
        rows.append((item, int(round(price)), row["market"], row["sale"], row["rate"], per_day, rule, row["updated"],
                     ",".join(str(m) for m in needs.get(item, [])), int(staple), row["per_day"]))

    if report:
        print(f"anchors {model['anchors']}, slope b {model['b']:.3f}, overall a {model['a']:.3f}, "
              f"sale/market median {sale_to_market:.3f}")
        for g, a in sorted(model["groups"].items()):
            print(f"  group {g}: a {a:.3f}")
        errors = []
        for (g, now, then), row in zip(pairs + level_pairs, anchor_rows + level_rows):
            fitted = apply(model, g, now)
            errors.append(abs(math.log(fitted / then)))
            print(f"  {row['name'][:32]:32} era {now/1e4:9.2f}g  2006 {then/1e4:8.2f}g  fitted {fitted/1e4:8.2f}g")
        errors.sort()
        print(f"median error x{math.exp(errors[len(errors)//2]):.2f}, worst x{math.exp(errors[-1]):.2f}")
        print(f"{len(rows)} items priced")
        held = {}
        for row in rows:
            if row[8]:
                held[row[8]] = held.get(row[8], 0) + 1
        for maps, count in sorted(held.items(), key=lambda kv: -kv[1]):
            print(f"  needs raid {maps}: {count} items")
        marked = [r for r in rows if r[9]]
        raised = [r for r in marked if r[10] < r[5]]
        print(f"{len(marked)} staples ({len(raised)} with Era demand raised to {STAPLE_BUYERS:g} buyers/day), "
              f"{sum(1 for r in marked if not r[8])} listable now")
        floored = [r for r in rows if not r[9] and r[10] < r[5]]
        print(f"{len(floored)} gear and recipes with Era demand raised, "
              f"{sum(1 for r in floored if not r[8])} listable now")
        for r in rows:
            if r[0] in (16713, 16696, 16736, 17709, 15417, 12360):
                print(f"  {r[0]}: {r[1]/1e4:.2f}g {r[6]}, {r[10]:.3f} -> {r[5]:.2f}/day")
        return

    values = ",".join(f"({i},{p},{m},{s},{r},{d},'{c}','{u}','{q}',{t},{e})" for i, p, m, s, r, d, c, u, q, t, e in rows)
    mysql(world, "START TRANSACTION;\nDELETE FROM auction_market_price;\n"
                 "INSERT INTO auction_market_price (item, price, era_market_value, era_avg_sale_price, "
                 f"sale_rate, sold_per_day, calibration, updated, requires_maps, staple, era_sold_per_day) VALUES {values};\nCOMMIT;\n", read=False)
    print(f"{len(rows)} items priced from {model['anchors']} anchors (slope {model['b']:.3f})")

    # Tell a running server to read the new prices.
    sys.path.insert(0, os.path.join(HERE, "..", "harness"))
    try:
        from vmangos_harness import Harness
        print(Harness.from_env().run(".ahbot reload").strip())
    except Exception as error:   # the server may be down; it reads the table when it starts
        print(f"reload skipped: {error}")


if __name__ == "__main__":
    main()
