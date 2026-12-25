#!/usr/bin/env python3
"""Queryable store for this server's structured combat event log (CombatEventLog.Enable in mangosd.conf).

mangosd writes one event per line to ~/server/logs/CombatEvents.tsv (rotated to .1, .2, ...). This
loads it into SQLite in exactly the schema of contrib/wcl/wcldb.py, the Classic Era WarcraftLogs store,
so the same query runs against both and the answers compare directly:

  reports(code, title, zone, start_ms, owner, guild)    code = srv-YYYYMMDD-<map>-<instance>, zone = map id
  fights(code, fight, name, boss, kill, size, start_ms, end_ms, dur_s, boss_pct, ingested)
      boss     creature entry of the boss for a boss fight, 0 for trash (Era stores the WCL encounter id
               here, so compare boss fights by fight name or actors.npc_id, not by this column)
      ingested 0 while the fight is still open
  actors(code, id, name, kind, npc_id, owner_id)        kind: Player/NPC/Boss/Pet/Object; npc_id = entry
  events(code, fight, t, type, src, src_inst, tgt, tgt_inst, spell, amount, hit, tick, aoe,
         friendly_src, friendly_tgt, pos_of, x, y, facing, hp)
      t       seconds from the fight's start
      hit     WarcraftLogs hitType: 0 miss 1 hit 2 crit 3 absorb 4 block 6 glancing 7 dodge 8 parry
              10 immune 12 reflect 13 evade 14 resist 15 crushing 16 partial resist
      amount  damage/heal after mitigation (heals are effective; overheal is in the server-only
              overheal table); cast time in ms for
              begincast; stack count for aura events
      x, y    WarcraftLogs frame: x = -worldY*100, y = worldX*100; pos_of 1 = source, 2 = target
      hp      health percent of the pos_of actor
  spells(id, name)                                      from the world DB's spell_template; 1 = Melee

Fights are cut on creature combat: one opens when a hostile creature enters combat and closes when
none is left in combat. An instance script's encounter going in progress starts a new fight, and
its end closes that one. Events outside any fight are not stored. Besides WarcraftLogs' own event
types the server adds combatstart and combatend (src = the creature).

Bot decisions
-------------
The [BotCombat] lines party bots write to Server.log -- why a bot cast, held, moved or refused --
are loaded too, from the live log and every rotated one in logs/archive, into

  bot_log(t, run, kind, bot, f, line)
      t     unix seconds (server local time as written)
      run   the log file the line came from: one server run
      kind  the word after [BotCombat]: tick, cast, tanklead, pointstall, ...
      bot   the bot= value, when the line has one
      f     JSON of the line's key=value fields, numbers as numbers:
            json_extract(f, '$.vdist'), json_extract(f, '$.mgen'), ...
      line  the line after its timestamp, for the prose

This is the only record of what a bot declined to do and why; the events tables say what happened.
A query here replaces grepping a few gigabytes of rotated server logs.

Usage:
  ingest.py ingest                 load what is new in the event files
  ingest.py sql "SELECT ..."       ingest, then print at most --limit rows (default 40); dist(x1,y1,x2,y2) in yards
  ingest.py fights [CODE]          ingest, then list the most recent fights
  ingest.py why BOT                ingest, then summarise BOT's most recent fight from bot_log
  ingest.py flags [MINUTES]        ingest, then list bots whose last MINUTES (default 10) of fighting
                                   look wrong: idle in melee reach, stuck moves, backing away
  --no-ingest                      skip the ingest step for sql/fights
"""
import argparse, datetime, glob, json, os, re, sqlite3, subprocess, sys

DB = os.environ.get("CDB", os.path.expanduser("~/combatlog/server.sqlite"))
CONF = os.path.expanduser("~/server/etc/mangosd.conf")
WQ = os.path.expanduser("~/wq")
GAP_MS = 120000   # an open fight with no event for this long is closed at its last event

# Copied from contrib/wcl/wcldb.py; keep the two identical so queries port between the stores.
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

# Bookkeeping for incremental loads; not part of the shared schema.
PRIVATE = """
CREATE TABLE IF NOT EXISTS _files(inode INT PRIMARY KEY, head TEXT, offset INT);
CREATE TABLE IF NOT EXISTS _guids(guid INT PRIMARY KEY, kind TEXT, entry INT, owner INT, bot INT, friendly INT,
    boss INT, maxhp INT, level INT, cls INT, name TEXT);
CREATE TABLE IF NOT EXISTS _actor_keys(code TEXT, key TEXT, id INT, PRIMARY KEY(code, key));
CREATE TABLE IF NOT EXISTS _inst(code TEXT, guid INT, inst INT, PRIMARY KEY(code, guid));
CREATE TABLE IF NOT EXISTS _state(k TEXT PRIMARY KEY, v TEXT);
CREATE TABLE IF NOT EXISTS bot_log(t INT, run TEXT, kind TEXT, bot TEXT, f TEXT, line TEXT);
-- Server only, so events keeps the schema it shares with Era: the part of each heal that landed on full health.
CREATE TABLE IF NOT EXISTS overheal(code TEXT, fight INT, t REAL, src INT, tgt INT, spell INT, amount INT);
CREATE INDEX IF NOT EXISTS bot_log_bot ON bot_log(bot, t);
CREATE INDEX IF NOT EXISTS bot_log_kind ON bot_log(kind, t);
CREATE TABLE IF NOT EXISTS _logfiles(inode INT PRIMARY KEY, head TEXT, offset INT);
"""
# _guids columns, by index
G_KIND, G_ENTRY, G_OWNER, G_BOT, G_FRIENDLY, G_BOSS, G_MAXHP, G_NAME = 1, 2, 3, 4, 5, 6, 7, 10


def sg(v):
    """A raw 64-bit guid as SQLite's signed integer (creature guids set the top bit)."""
    v = int(v)
    return v - (1 << 64) if v >= (1 << 63) else v


NO_AMOUNT = {"combatstart", "combatend", "encounterstart", "encounterend", "death", "cast"}


def db():
    os.makedirs(os.path.dirname(DB), exist_ok=True)
    c = sqlite3.connect(DB)
    c.executescript(SCHEMA + PRIVATE)
    return c


def conf_value(key, default=""):
    try:
        for line in open(CONF):
            m = re.match(r"\s*" + re.escape(key) + r"\s*=\s*\"?([^\"\n]*)\"?", line)
            if m:
                return m.group(1).strip()
    except OSError:
        pass
    return default


def event_files():
    """Rotated files oldest first, then the live one."""
    path = conf_value("CombatEventLog.Path")
    if not path:
        path = os.path.join(conf_value("LogsDir", os.path.expanduser("~/server/logs")), "CombatEvents.tsv")
    rotated = [p for p in glob.glob(path + ".*") if p.rsplit(".", 1)[1].isdigit()]
    rotated.sort(key=lambda p: -int(p.rsplit(".", 1)[1]))
    return rotated + ([path] if os.path.exists(path) else [])


def wq(sql):
    if not os.path.exists(WQ):
        return []
    out = subprocess.run(["bash", WQ, sql], capture_output=True, text=True).stdout
    return [l.split("\t") for l in out.splitlines() if l]


class Loader:
    def __init__(self, c):
        self.c = c
        row = c.execute("SELECT v FROM _state WHERE k='fights'").fetchone()
        self.open = json.loads(row[0]) if row else {}      # "map:inst" -> open fight state
        self.guids = {r[0]: r for r in c.execute("SELECT * FROM _guids")}
        self.keys, self.inst, self.next_id, self.next_inst = {}, {}, {}, {}
        self.rows, self.over, self.new_spells, self.new_reports = [], [], set(), set()
        self.n = 0

    # actors -------------------------------------------------------------------------------
    def actor(self, code, guid):
        """Report-local actor id for a guid (NPCs share one per entry, as in WarcraftLogs), and its instance number."""
        g = self.guids.get(guid) if guid else None
        if g is None:
            return None, None
        kind, entry, owner = g[G_KIND], g[G_ENTRY], g[G_OWNER]
        npc = kind in ("NPC", "Boss")
        k = (code, f"N{entry}" if npc else f"G{guid}")
        aid = self.keys.get(k)
        if aid is None:
            r = self.c.execute("SELECT id FROM _actor_keys WHERE code=? AND key=?", k).fetchone()
            if r:
                aid = r[0]
            else:
                if code not in self.next_id:
                    self.next_id[code] = (self.c.execute("SELECT MAX(id) FROM actors WHERE code=?", (code,)).fetchone()[0] or 0) + 1
                aid = self.next_id[code]
                self.next_id[code] += 1
                self.c.execute("INSERT INTO _actor_keys VALUES(?,?,?)", (*k, aid))
                owner_id = self.actor(code, owner)[0] if owner and owner != guid else None
                self.c.execute("INSERT OR REPLACE INTO actors VALUES(?,?,?,?,?,?)",
                               (code, aid, g[G_NAME], kind, None if kind == "Player" else entry, owner_id))
            self.keys[k] = aid
        inst = None
        if npc:
            ik = (code, guid)
            inst = self.inst.get(ik)
            if inst is None:
                r = self.c.execute("SELECT inst FROM _inst WHERE code=? AND guid=?", ik).fetchone()
                if r:
                    inst = r[0]
                else:
                    nk = (code, entry)
                    if nk not in self.next_inst:
                        self.next_inst[nk] = self.c.execute(
                            "SELECT COUNT(*) FROM _inst i JOIN _guids g ON g.guid=i.guid WHERE i.code=? AND g.entry=?",
                            nk).fetchone()[0] + 1
                    inst = self.next_inst[nk]
                    self.next_inst[nk] += 1
                    self.c.execute("INSERT INTO _inst VALUES(?,?,?)", (*ik, inst))
                self.inst[ik] = inst
        return aid, inst

    def on_actor(self, f):
        # A ms guid kind entry owner bot friendly boss maxhp level class name
        row = (sg(f[2]), f[3], int(f[4]), sg(f[5]), int(f[6]), int(f[7]), int(f[8]), int(f[9]), int(f[10]),
               int(f[11]), f[12] if len(f) > 12 else "")
        if self.guids.get(row[0]) != row:
            self.guids[row[0]] = row
            self.c.execute("INSERT OR REPLACE INTO _guids VALUES(?,?,?,?,?,?,?,?,?,?,?)", row)

    def hostile_npc(self, guid):
        g = self.guids.get(guid)
        return bool(g) and g[G_KIND] in ("NPC", "Boss") and not g[G_FRIENDLY]

    # fights -------------------------------------------------------------------------------
    def code_for(self, mk, ms):
        day = datetime.datetime.fromtimestamp(ms / 1000).strftime("%Y%m%d")
        m, i = mk.split(":")
        code = f"srv-{day}-{m}-{i}"
        if code not in self.new_reports and not self.c.execute("SELECT 1 FROM reports WHERE code=?", (code,)).fetchone():
            self.c.execute("INSERT INTO reports VALUES(?,?,?,?,?,?)", (code, None, int(m), ms, "vmangos", None))
            self.new_reports.add(code)
        return code

    def open_fight(self, mk, ms, enc=False, engaged=()):
        code = self.code_for(mk, ms)
        n = (self.c.execute("SELECT MAX(fight) FROM fights WHERE code=?", (code,)).fetchone()[0] or 0) + 1
        st = {"code": code, "fight": n, "start": ms, "last": ms, "enc": enc,
              "engaged": list(engaged), "npcs": {}, "players": []}
        self.c.execute("INSERT INTO fights(code,fight,name,boss,kill,size,start_ms,end_ms,dur_s,boss_pct,ingested) "
                       "VALUES(?,?,?,?,?,?,?,?,?,?,0)", (code, n, None, 0, 0, 0, ms, ms, 0, None))
        self.open[mk] = st
        for g in st["engaged"]:
            self.note_npc(st, g)
        return st

    def note_npc(self, st, guid, died=False, hp=None):
        if not self.hostile_npc(guid):
            return
        d = st["npcs"].setdefault(str(guid), {"died": False, "hp": None})
        if died:
            d["died"] = True
        if hp is not None:
            d["hp"] = hp

    def update_fight(self, st, final):
        """Name the fight after its boss, else its largest creature, and write its row."""
        best = None
        for gs, d in st["npcs"].items():
            g = self.guids.get(int(gs))
            if g and (best is None or (g[G_BOSS], g[G_MAXHP]) > (best[0][G_BOSS], best[0][G_MAXHP])):
                best = (g, d)
        name, boss, kill, pct = None, 0, 0, None
        if best:
            g, d = best
            name = g[G_NAME]
            boss = g[G_ENTRY] if g[G_BOSS] or st["enc"] else 0
            kill = 1 if d["died"] else 0
            pct = 0 if d["died"] else (d["hp"] * 100 if d["hp"] is not None else None)
        self.c.execute("UPDATE fights SET name=?, boss=?, kill=?, size=?, end_ms=?, dur_s=?, boss_pct=?, ingested=? "
                       "WHERE code=? AND fight=?",
                       (name, boss, kill, len(st["players"]), st["last"], (st["last"] - st["start"]) / 1000, pct,
                        int(final), st["code"], st["fight"]))

    def close(self, mk, ms=None):
        st = self.open.pop(mk, None)
        if st:
            if ms is not None:
                st["last"] = max(st["last"], ms)
            self.update_fight(st, True)

    # events -------------------------------------------------------------------------------
    def on_event(self, f):
        # E ms map inst type src tgt spell amount hit tick extra pos_of x y facing hp
        ms, mk, typ = int(f[1]), f"{f[2]}:{f[3]}", f[4]
        src, tgt = sg(f[5]), sg(f[6])
        st = self.open.get(mk)
        if st and ms - st["last"] > GAP_MS:
            self.close(mk)
            st = None

        if typ == "combatstart":
            if not self.hostile_npc(src):
                return
            if st is None:
                st = self.open_fight(mk, ms)
            if src not in st["engaged"]:
                st["engaged"].append(src)
            self.note_npc(st, src)
        elif typ == "encounterstart":
            engaged = st["engaged"] if st else []
            if st:
                self.close(mk, ms)
            st = self.open_fight(mk, ms, enc=True, engaged=engaged)
        elif st is None:
            return

        self.store(st, f, ms, typ, src, tgt)

        if typ in ("combatend", "death"):
            who = src if typ == "combatend" else tgt
            if typ == "death":
                self.note_npc(st, who, died=True, hp=0)
            if who in st["engaged"]:
                st["engaged"].remove(who)
                if not st["engaged"]:
                    self.close(mk, ms)
        elif typ == "encounterend" and st.get("enc"):
            engaged = st["engaged"]
            self.close(mk, ms)
            if engaged:
                self.open_fight(mk, ms, engaged=engaged)

    def store(self, st, f, ms, typ, src, tgt):
        st["last"] = max(st["last"], ms)
        code = st["code"]
        s_id, s_inst = self.actor(code, src)
        t_id, t_inst = self.actor(code, tgt)
        gs, gt = self.guids.get(src), self.guids.get(tgt)
        for g, guid in ((gs, src), (gt, tgt)):
            if g and g[G_KIND] == "Player" and guid not in st["players"]:
                st["players"].append(guid)
        # A creature that only casts nearby (an aura pulse from a boss not in the fight) does not
        # name the fight; one that deals or takes damage does, even without a combatstart line.
        if typ == "damage" and gs and gt and gs[G_FRIENDLY] != gt[G_FRIENDLY]:
            for guid in (src, tgt):
                if str(guid) not in st["npcs"]:
                    self.note_npc(st, guid)
        pos_of = int(f[12]) if f[12] else 0
        hp = int(f[16]) if pos_of and len(f) > 16 and f[16] != "" else None
        if hp is not None:
            d = st["npcs"].get(str(src if pos_of == 1 else tgt))
            if d is not None:
                d["hp"] = hp
        spell = int(f[7]) or None
        if spell:
            self.new_spells.add(spell)
        self.rows.append((code, st["fight"], round((ms - st["start"]) / 1000, 3), typ, s_id, s_inst, t_id, t_inst,
                          spell, None if typ in NO_AMOUNT else int(f[8]), int(f[9]) if f[9] != "" else None,
                          int(f[10]), 0, gs[G_FRIENDLY] if gs else None, gt[G_FRIENDLY] if gt else None,
                          pos_of or None, int(f[13]) if pos_of else None, int(f[14]) if pos_of else None,
                          int(f[15]) if pos_of else None, hp))
        if typ == "heal" and len(f) > 11 and f[11] not in ("", "0"):
            self.over.append((code, st["fight"], self.rows[-1][2], s_id, t_id, spell, int(f[11])))
        self.n += 1
        if len(self.rows) >= 20000:
            self.flush()

    def on_header(self, f):
        # "#  version  ms  start|rotate": a new server process ends whatever fight was open.
        if len(f) > 3 and f[3] == "start":
            for mk in list(self.open):
                self.close(mk)

    def flush(self):
        if self.rows:
            self.c.executemany("INSERT INTO events VALUES(" + ",".join("?" * 20) + ")", self.rows)
            self.rows = []
        if self.over:
            self.c.executemany("INSERT INTO overheal VALUES(?,?,?,?,?,?,?)", self.over)
            self.over = []

    def finish(self):
        self.flush()
        for st in self.open.values():
            self.update_fight(st, False)
        self.c.execute("INSERT OR REPLACE INTO _state VALUES('fights', ?)", (json.dumps(self.open),))
        known = {r[0] for r in self.c.execute("SELECT id FROM spells")}
        missing = sorted(self.new_spells - known)
        if 1 in missing:
            self.c.execute("INSERT OR REPLACE INTO spells VALUES(1, 'Melee')")
            missing.remove(1)
        for i in range(0, len(missing), 500):
            ids = ",".join(map(str, missing[i:i + 500]))
            for r in wq(f"SELECT entry, MAX(name) FROM spell_template WHERE entry IN ({ids}) GROUP BY entry"):
                self.c.execute("INSERT OR REPLACE INTO spells VALUES(?,?)", (int(r[0]), r[1]))
        if self.new_reports:
            names = {r[0]: r[1] for r in wq("SELECT entry, map_name FROM map_template")}
            for code in self.new_reports:
                _, day, m, i = code.split("-")
                self.c.execute("UPDATE reports SET title=? WHERE code=?",
                               (f"{names.get(m, 'map ' + m)} {day} instance {i}", code))
        self.c.commit()


def ingest(c, quiet=False):
    L = Loader(c)
    for path in event_files():
        st = os.stat(path)
        with open(path, "rb") as fh:
            head = fh.readline(200).decode(errors="replace")
            row = c.execute("SELECT head, offset FROM _files WHERE inode=?", (st.st_ino,)).fetchone()
            off = row[1] if row and row[0] == head and row[1] <= st.st_size else 0
            fh.seek(off)
            data = fh.read()
        end = data.rfind(b"\n") + 1          # whole lines only; the writer may be mid-line
        for line in data[:end].decode(errors="replace").splitlines():
            f = line.split("\t")
            if f[0] == "E" and len(f) >= 16:
                L.on_event(f)
            elif f[0] == "A" and len(f) >= 12:
                L.on_actor(f)
            elif f[0] == "#":
                L.on_header(f)
        c.execute("INSERT OR REPLACE INTO _files VALUES(?,?,?)", (st.st_ino, head, off + end))
    L.finish()
    if not quiet or L.n:
        print(f"ingested {L.n} events; {len(L.open)} fight(s) still open", file=sys.stderr)


BOT_LINE = re.compile(r"^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d) .*?\[BotCombat\] (\w+)\s?(.*)$")
BOT_KV = re.compile(r"(\w+)=(?:'([^']*)'|(\S+))")


def bot_value(v):
    try:
        return int(v)
    except ValueError:
        try:
            return float(v)
        except ValueError:
            return v


def server_logs():
    """Rotated server logs oldest first, then the live one."""
    logs = conf_value("LogsDir", os.path.expanduser("~/server/logs"))
    rotated = sorted(glob.glob(os.path.join(logs, "archive", "Server-*.log")))
    live = os.path.join(logs, "Server.log")
    return rotated + ([live] if os.path.exists(live) else [])


def ingest_bot_log(c, quiet=False):
    """[BotCombat] lines into bot_log, reading each file from where the last run stopped. A file
    is known by its inode, or for a newly archived one by its first line."""
    n = 0
    for path in server_logs():
        st = os.stat(path)
        with open(path, "rb") as fh:
            head = fh.readline(200).decode(errors="replace")
            row = c.execute("SELECT head, offset FROM _logfiles WHERE inode=?", (st.st_ino,)).fetchone()
            if not row and os.path.basename(path) != "Server.log":
                # Rotation copies the live log and truncates it, so an archived log is a new inode
                # holding lines already read as Server.log. Carry on from there, and give those
                # lines the archive's name; reading it afresh stored every line twice.
                row = c.execute("SELECT head, offset FROM _logfiles WHERE head=? AND offset<=?",
                                (head, st.st_size)).fetchone()
                if row:
                    c.execute("UPDATE bot_log SET run=? WHERE run='Server.log'", (os.path.basename(path),))
            off = row[1] if row and row[0] == head and row[1] <= st.st_size else 0
            if off >= st.st_size:
                continue
            fh.seek(off)
            run = os.path.basename(path)
            rows = []
            pos = off
            for raw in fh:
                if not raw.endswith(b"\n"):
                    break                      # the writer may be mid-line
                pos += len(raw)
                if b"[BotCombat]" not in raw:
                    continue
                m = BOT_LINE.match(raw.decode(errors="replace").rstrip("\n"))
                if not m:
                    continue
                stamp, kind, rest = m.groups()
                fields = {kv.group(1): kv.group(2) if kv.group(2) is not None else bot_value(kv.group(3))
                          for kv in BOT_KV.finditer(rest)}
                t = int(datetime.datetime.strptime(stamp, "%Y-%m-%d %H:%M:%S").timestamp())
                rows.append((t, run, kind, fields.get("bot"), json.dumps(fields), kind + " " + rest))
                if len(rows) >= 20000:
                    c.executemany("INSERT INTO bot_log VALUES(?,?,?,?,?,?)", rows)
                    n += len(rows)
                    rows = []
            c.executemany("INSERT INTO bot_log VALUES(?,?,?,?,?,?)", rows)
            n += len(rows)
        c.execute("INSERT OR REPLACE INTO _logfiles VALUES(?,?,?)", (st.st_ino, head, pos))
        c.commit()
    if not quiet or n:
        print(f"ingested {n} bot log lines", file=sys.stderr)


FIGHT_GAP = 15          # seconds without a targeted tick that end a bot's fight
MELEE_REACH = 5.0       # vdist at or under which a melee bot counts as in reach
REFUSALS = ("aggro", "tactic", "tanklead", "pullblock", "neighbour", "norotation", "idlebail", "holdline", "frontstand",
            "pointstall", "sparewait", "nointerrupt", "anchor", "anchorbreak", "orderdetour")


def tick_rows(c, where, args):
    out = []
    for t, f, line in c.execute(f"SELECT t, f, line FROM bot_log WHERE kind='tick' AND {where} ORDER BY t, rowid", args):
        d = json.loads(f)
        d["t"] = t
        out.append(d)
    return out


def fight_stats(ticks):
    """Counts over one bot's ticks that had a target."""
    st = {"ticks": 0, "dmg": 0, "reach": 0, "reach_idle": 0, "stuck": 0, "away": 0, "by": {}, "gates": {}}
    prev = None
    for d in ticks:
        if d.get("victim") in (None, "none"):
            continue
        st["ticks"] += 1
        vdist = d.get("vdist") if isinstance(d.get("vdist"), (int, float)) else 99.0
        dealt = isinstance(d.get("dmg"), int) and d["dmg"] > 0
        st["dmg"] += dealt
        if d.get("role") in ("melee", "tank") and vdist <= MELEE_REACH:
            st["reach"] += 1
            st["reach_idle"] += not dealt
        moving = d.get("moving") == 1
        # A point move with no progress. A chase standing still beside its target also reads as
        # moving with nothing moved, and that is a tank doing its job.
        if moving and d.get("mgen") == 9 and d.get("moved") == 0 and not dealt:
            st["stuck"] += 1
        if (moving and prev and prev.get("vguid") == d.get("vguid") and isinstance(prev.get("vdist"), (int, float))
                and vdist > prev["vdist"] + 1.0 and vdist > MELEE_REACH):
            st["away"] += 1
        by = d.get("moveby") or d.get("pointby")
        if by and by != "-":
            st["by"][by] = st["by"].get(by, 0) + 1
        g = d.get("gate", "?")
        st["gates"][g] = st["gates"].get(g, 0) + 1
        prev = d
    return st


def top(counts, n=4):
    return ", ".join(f"{k} {v}" for k, v in sorted(counts.items(), key=lambda kv: -kv[1])[:n]) or "-"


def why(c, bot):
    """A short account of one bot's most recent fight, for diagnosing it without reading its log."""
    last = c.execute("SELECT MAX(t) FROM bot_log WHERE kind='tick' AND bot=? AND f NOT LIKE '%\"victim\": \"none\"%'",
                     (bot,)).fetchone()[0]
    if not last:
        print(f"no targeted ticks for {bot}")
        return
    ticks = tick_rows(c, "bot=? AND t BETWEEN ? AND ?", (bot, last - 900, last))
    fight = []
    for d in reversed(ticks):
        if d.get("victim") in (None, "none"):
            continue
        if fight and fight[-1]["t"] - d["t"] > FIGHT_GAP:
            break
        fight.append(d)
    fight.reverse()
    start, end = fight[0]["t"], fight[-1]["t"]
    st = fight_stats(fight)
    first = fight[0]
    victims = []
    for d in fight:
        if d.get("victim") not in victims:
            victims.append(d.get("victim"))
    clock = lambda t: datetime.datetime.fromtimestamp(t).strftime("%H:%M:%S")
    print(f"{bot} role={first.get('role')} class={first.get('class')} lvl={first.get('lvl')}  "
          f"{clock(start)}-{clock(end)} ({end - start}s)  targets: {', '.join(victims[:4])}")
    print(f"ticks with a target {st['ticks']}, dealt damage on {st['dmg']}"
          + (f"; in melee reach {st['reach']}, of them no damage {st['reach_idle']}" if st["reach"] else ""))
    print(f"stuck point moves (no progress) {st['stuck']}; moving away from target {st['away']}")
    print(f"moves issued by: {top(st['by'])}")
    print(f"gates: {top(st['gates'])}")
    kinds, casts, samples = {}, {}, {}
    for kind, line in c.execute("SELECT kind, line FROM bot_log WHERE bot=? AND kind<>'tick' AND t BETWEEN ? AND ? "
                                "ORDER BY t", (bot, start - 5, end + 2)):
        kinds[kind] = kinds.get(kind, 0) + 1
        if kind == "cast":
            m = re.search(r"spell='([^']*)'.*?result=(\w+)", line)
            if m:
                key = f"{m.group(1)} {m.group(2)}"
                casts[key] = casts.get(key, 0) + 1
        elif kind in REFUSALS and kind not in samples:
            samples[kind] = line[:170]
    print(f"casts: {top(casts, 8)}")
    print(f"other lines: {top(kinds, 10)}")
    for line in samples.values():
        print(f"  {line}")
    # The bot's own account of the fight, unthrottled, written a few seconds after it ended.
    row = c.execute("SELECT f FROM bot_log WHERE bot=? AND kind='fightsum' AND t BETWEEN ? AND ? ORDER BY t DESC LIMIT 1",
                    (bot, start, end + 60)).fetchone()
    if row:
        d = json.loads(row[0])
        print(f"fightsum: dur {d.get('dur')}s dmg {d.get('dmg')} heal {d.get('heal')} dps {d.get('dps')} "
              f"victim {d.get('victim_s')}s reach {d.get('reach_s')}s")
        for k in ("mgen", "gates", "events", "casts", "skips", "tactics"):
            if d.get(k):
                print(f"  {k}: {d[k]}")


def flags(c, minutes):
    """Bots whose recent fighting looks wrong, one line each; nothing printed is good news."""
    since = c.execute("SELECT MAX(t) FROM bot_log").fetchone()[0] - minutes * 60
    bots = [r[0] for r in c.execute("SELECT DISTINCT bot FROM bot_log WHERE kind='tick' AND t>=?", (since,))]
    found = 0
    for bot in sorted(b for b in bots if b):
        st = fight_stats(tick_rows(c, "bot=? AND t>=?", (bot, since)))
        problems = []
        if st["reach"] >= 5 and st["reach_idle"] > st["reach"] / 2:
            problems.append(f"in melee reach {st['reach']} ticks, no damage on {st['reach_idle']}")
        if st["stuck"] >= 5:
            problems.append(f"stuck {st['stuck']} ticks ({top(st['by'], 2)})")
        if st["away"] >= 4:
            problems.append(f"moved away from its target {st['away']} ticks")
        if problems:
            found += 1
            print(f"{bot}: " + "; ".join(problems))
    if not found:
        print(f"no bot flagged in the last {minutes} minutes")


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
    ap.add_argument("cmd", choices=["ingest", "sql", "fights", "why", "flags"])
    ap.add_argument("args", nargs="*")
    ap.add_argument("--limit", type=int, default=40)
    ap.add_argument("--no-ingest", action="store_true")
    a = ap.parse_args()
    c = db()
    if a.cmd == "ingest" or not a.no_ingest:
        ingest(c, quiet=a.cmd != "ingest")
        ingest_bot_log(c, quiet=a.cmd != "ingest")
    if a.cmd == "sql":
        c.create_function("dist", 4, lambda x1, y1, x2, y2: None if None in (x1, y1, x2, y2) else ((x1 - x2) ** 2 + (y1 - y2) ** 2) ** 0.5 / 100)
        show(c.execute(a.args[0]), a.limit)
    elif a.cmd == "why":
        why(c, a.args[0])
    elif a.cmd == "flags":
        flags(c, int(a.args[0]) if a.args else 10)
    elif a.cmd == "fights":
        q = ("SELECT code, fight, name, boss, kill, size, dur_s, boss_pct, ingested FROM fights"
             + (" WHERE code=?" if a.args else "") + " ORDER BY start_ms DESC")
        show(c.execute(q, a.args[:1]), a.limit)


if __name__ == "__main__":
    main()
