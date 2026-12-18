#!/usr/bin/env python3
"""Queryable store for WarcraftLogs combat logs (Classic Era, v1 API).

Pull a report's fights into a local SQLite database once, then ask questions in SQL and get back a
handful of rows, instead of reading event dumps. One table per kind of thing:

  reports(code, title, zone, start_ms, owner, guild)
  fights(code, fight, name, boss, kill, size, start_ms, end_ms, dur_s, boss_pct)
  actors(code, id, name, kind, npc_id, owner_id)      kind: Player/NPC/Boss/Pet; npc_id = creature entry
  events(code, fight, t, type, src, src_inst, tgt, tgt_inst, spell, amount, hit, tick, aoe,
         friendly_src, friendly_tgt, pos_of, x, y, facing, hp)
      t       seconds from the fight's start
      src/tgt actor ids; join actors for names, or use the view `ev`
      pos_of  which actor x/y/facing/hp describe: 1 = source, 2 = target (WCL resourceActor)
      x, y    WCL map units (yards * 100 in the zone's frame): differences are distances
  spells(id, name)

The view `ev` adds src_name, tgt_name, spell_name, src_npc and tgt_npc to events.

Usage:
  wcldb.py ingest CODE [FIGHT ...]     all boss fights when no fight ids are given
  wcldb.py guild "NAME" SERVER REGION  list the guild's reports (code, zone, date)
  wcldb.py sql "SELECT ..."            prints at most --limit rows (default 40)
  wcldb.py fights [CODE]               list stored fights

The API key is read from docs/.wclogskey and never printed.
"""
import argparse, json, os, re, sqlite3, sys, time, urllib.error, urllib.parse, urllib.request

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
KEYFILE = os.path.join(REPO, "docs", ".wclogskey")
DB = os.environ.get("WCLDB", os.path.expanduser("~/.local/share/wcl/era.sqlite"))
HOST = os.environ.get("WCLHOST", "vanilla.warcraftlogs.com")
PACE = 1.5   # seconds between requests
_last = 0.0

SCHEMA = """
CREATE TABLE IF NOT EXISTS reports(code TEXT PRIMARY KEY, title TEXT, zone INT, start_ms INT, owner TEXT, guild TEXT);
CREATE TABLE IF NOT EXISTS fights(code TEXT, fight INT, name TEXT, boss INT, kill INT, size INT,
    start_ms INT, end_ms INT, dur_s REAL, boss_pct INT, ingested INT DEFAULT 0, PRIMARY KEY(code, fight));
CREATE TABLE IF NOT EXISTS actors(code TEXT, id INT, name TEXT, kind TEXT, npc_id INT, owner_id INT, PRIMARY KEY(code, id));
CREATE TABLE IF NOT EXISTS spells(id INT PRIMARY KEY, name TEXT);
CREATE TABLE IF NOT EXISTS events(code TEXT, fight INT, t REAL, type TEXT, src INT, src_inst INT, tgt INT, tgt_inst INT,
    spell INT, amount INT, hit INT, tick INT, aoe INT, friendly_src INT, friendly_tgt INT,
    pos_of INT, x INT, y INT, facing INT, hp INT);
CREATE INDEX IF NOT EXISTS ev_fight ON events(code, fight, t);
CREATE INDEX IF NOT EXISTS ev_spell ON events(spell, type);
CREATE INDEX IF NOT EXISTS ev_src ON events(code, src);
CREATE VIEW IF NOT EXISTS ev AS
  SELECT e.*, s.name AS src_name, s.npc_id AS src_npc, g.name AS tgt_name, g.npc_id AS tgt_npc, sp.name AS spell_name,
         f.name AS fight_name, f.kill AS fight_kill
  FROM events e
  LEFT JOIN actors s ON s.code = e.code AND s.id = e.src
  LEFT JOIN actors g ON g.code = e.code AND g.id = e.tgt
  LEFT JOIN spells sp ON sp.id = e.spell
  LEFT JOIN fights f ON f.code = e.code AND f.fight = e.fight;
"""


def key():
    m = re.search(r"client key\s*:\s*(\S+)", open(KEYFILE).read(), re.I)
    if not m:
        sys.exit("no client key in " + KEYFILE)
    return m.group(1)


def api(path, **params):
    k = key()
    params["api_key"] = k
    url = f"https://{HOST}/v1/{path}?" + urllib.parse.urlencode(params)
    req = urllib.request.Request(url, headers={"User-Agent": "wcldb"})
    global _last
    for attempt in range(6):
        # Pace requests: WarcraftLogs throttles bursts per IP, separately from the hourly points.
        wait = _last + PACE - time.time()
        if wait > 0:
            time.sleep(wait)
        _last = time.time()
        try:
            with urllib.request.urlopen(req, timeout=90) as r:
                return json.load(r)
        except urllib.error.HTTPError as e:
            body = e.read().decode(errors="replace")[:300].replace(k, "<key>")
            if e.code == 429 and "point" in body.lower():
                sys.exit(f"hourly point limit reached: {body}")
            if (e.code == 429 or e.code >= 500) and attempt < 5:
                time.sleep(60 * (attempt + 1))
                continue
            raise RuntimeError(f"HTTP {e.code} for {path}: {body}")


def db():
    os.makedirs(os.path.dirname(DB), exist_ok=True)
    c = sqlite3.connect(DB)
    c.executescript(SCHEMA)
    return c


def store_report(c, code):
    cache = os.path.join(os.path.dirname(DB), "fights", code + ".json")
    if os.path.exists(cache):
        f = json.load(open(cache))
    else:
        f = api(f"report/fights/{code}")
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        json.dump(f, open(cache, "w"))
    c.execute("INSERT OR REPLACE INTO reports VALUES(?,?,?,?,?,?)",
              (code, f.get("title"), f.get("zone"), f.get("start"), f.get("owner"), None))
    for q in f["fights"]:
        c.execute("INSERT OR IGNORE INTO fights(code,fight,name,boss,kill,size,start_ms,end_ms,dur_s,boss_pct) VALUES(?,?,?,?,?,?,?,?,?,?)",
                  (code, q["id"], q.get("name"), q.get("boss", 0), int(bool(q.get("kill"))), q.get("size"),
                   q["start_time"], q["end_time"], (q["end_time"] - q["start_time"]) / 1000, q.get("bossPercentage")))
    for kind, lst in (("Player", f.get("friendlies", [])), ("NPC", f.get("enemies", [])),
                      ("Pet", f.get("friendlyPets", [])), ("Pet", f.get("enemyPets", []))):
        for a in lst:
            k = a.get("type", kind)
            c.execute("INSERT OR REPLACE INTO actors VALUES(?,?,?,?,?,?)",
                      (code, a["id"], a["name"], k if kind != "Player" else "Player", a.get("guid") if kind != "Player" else None, a.get("petOwner")))
    c.commit()
    return f


def ingest(c, code, fight_ids):
    f = store_report(c, code)
    fights = {q["id"]: q for q in f["fights"]}
    if not fight_ids:
        fight_ids = [i for i, q in fights.items() if q.get("boss")]
    for fid in fight_ids:
        q = fights[fid]
        if c.execute("SELECT ingested FROM fights WHERE code=? AND fight=?", (code, fid)).fetchone()[0]:
            continue
        c.execute("DELETE FROM events WHERE code=? AND fight=?", (code, fid))
        t, end, n = q["start_time"], q["end_time"], 0
        rows = []
        while True:
            d = api(f"report/events/summary/{code}", start=t, end=end)
            for e in d.get("events", []):
                ab = e.get("ability") or {}
                if ab.get("guid"):
                    c.execute("INSERT OR IGNORE INTO spells VALUES(?,?)", (ab["guid"], ab.get("name")))
                rows.append((code, fid, round((e["timestamp"] - q["start_time"]) / 1000, 3), e["type"],
                             e.get("sourceID"), e.get("sourceInstance"), e.get("targetID"), e.get("targetInstance"),
                             ab.get("guid"), e.get("amount"), e.get("hitType"), int(bool(e.get("tick"))), int(bool(e.get("isAoE"))),
                             e.get("sourceIsFriendly"), e.get("targetIsFriendly"), e.get("resourceActor"),
                             e.get("x"), e.get("y"), e.get("facing"), e.get("hitPoints")))
            n += len(d.get("events", []))
            nxt = d.get("nextPageTimestamp")
            if not nxt or nxt >= end:
                break
            t = nxt
        c.executemany("INSERT INTO events VALUES(" + ",".join("?" * 20) + ")", rows)
        c.execute("UPDATE fights SET ingested=1 WHERE code=? AND fight=?", (code, fid))
        c.commit()
        print(f"{code} #{fid} {q.get('name')} {(end - q['start_time']) / 1000:.0f}s: {n} events", file=sys.stderr)


def show(cur, limit):
    cols = [d[0] for d in cur.description]
    rows = cur.fetchmany(limit + 1)
    print("\t".join(cols))
    for r in rows[:limit]:
        print("\t".join("" if v is None else (f"{v:.2f}" if isinstance(v, float) else str(v)) for v in r))
    if len(rows) > limit:
        print(f"... more than {limit} rows; aggregate or raise --limit")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["ingest", "guild", "sql", "fights"])
    ap.add_argument("args", nargs="*")
    ap.add_argument("--limit", type=int, default=40)
    a = ap.parse_args()
    c = db()
    if a.cmd == "ingest":
        ingest(c, a.args[0], [int(x) for x in a.args[1:]])
    elif a.cmd == "guild":
        name, server, region = a.args
        slug = re.sub(r"\s+", "-", server.lower())
        rep = api(f"reports/guild/{urllib.parse.quote(name)}/{slug}/{region}")
        for r in rep:
            print(r["id"], r.get("zone"), time.strftime("%Y-%m-%d", time.gmtime(r["start"] / 1000)), r.get("title", "")[:40], sep="\t")
    elif a.cmd == "sql":
        c.create_function("dist", 4, lambda x1, y1, x2, y2: None if None in (x1, y1, x2, y2) else ((x1 - x2) ** 2 + (y1 - y2) ** 2) ** 0.5 / 100)
        show(c.execute(a.args[0]), a.limit)
    elif a.cmd == "fights":
        q = "SELECT code, fight, name, kill, size, dur_s, ingested FROM fights WHERE boss>0" + (" AND code=?" if a.args else "")
        show(c.execute(q, a.args[:1]), a.limit)


if __name__ == "__main__":
    main()
