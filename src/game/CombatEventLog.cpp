/*
 * Structured combat event log. See CombatEventLog.h for what it is for, and
 * contrib/combatlog/README.md for the file format and how it is loaded and queried.
 *
 * File format, one record per line, tab separated, numbers in decimal:
 *
 *   #  version  unix_ms  start|rotate                                          header, once per open
 *   A  ms  guid  kind  entry  owner_guid  bot  friendly  boss  maxhp  level  class  name
 *   E  ms  map  instance  type  src_guid  tgt_guid  spell  amount  hit  tick  extra  pos_of  x  y  facing  hp
 *
 * An A line describes a unit the first time it appears in a file (and again when its entry
 * changes). kind is Player, NPC, Boss, Pet or Object. E lines carry WarcraftLogs' own event type
 * names and hit codes, and its coordinate frame: x = -worldY * 100, y = worldX * 100 and
 * facing = -(orientation + pi/2) * 100, which is what the Classic Era reports use, so distances and
 * positions compare directly. pos_of says whose position and health percent the line carries
 * (1 = source, 2 = target, 0 = none), as WarcraftLogs' resourceActor does.
 */

#include "CombatEventLog.h"
#include "Config/Config.h"
#include "Log.h"
#include "Unit.h"
#include "Player.h"
#include "Creature.h"
#include "Map.h"
#include "InstanceData.h"
#include "SpellDefines.h"
#include "DamageStructs.h"
#include "IO/Multithreading/CreateThread.h"

#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace CombatEventLog
{
std::atomic<bool> g_enabled{false};

namespace
{
    enum EvType : uint8
    {
        EV_BEGINCAST, EV_CAST, EV_DAMAGE, EV_HEAL, EV_RESOURCE,
        EV_APPLYBUFF, EV_APPLYDEBUFF, EV_REMOVEBUFF, EV_REMOVEDEBUFF,
        EV_REFRESHBUFF, EV_REFRESHDEBUFF, EV_APPLYBUFFSTACK, EV_APPLYDEBUFFSTACK,
        EV_DEATH, EV_COMBATSTART, EV_COMBATEND, EV_ENCOUNTERSTART, EV_ENCOUNTEREND,
    };

    char const* const kTypeNames[] =
    {
        "begincast", "cast", "damage", "heal", "resourcechange",
        "applybuff", "applydebuff", "removebuff", "removedebuff",
        "refreshbuff", "refreshdebuff", "applybuffstack", "applydebuffstack",
        "death", "combatstart", "combatend", "encounterstart", "encounterend",
    };

    // WarcraftLogs hitType values, so a hit column compares directly with the Era store.
    enum WclHit : uint8
    {
        WCL_MISS = 0, WCL_HIT = 1, WCL_CRIT = 2, WCL_ABSORB = 3, WCL_BLOCK = 4, WCL_CRIT_BLOCK = 5,
        WCL_GLANCING = 6, WCL_DODGE = 7, WCL_PARRY = 8, WCL_DEFLECT = 9, WCL_IMMUNE = 10,
        WCL_REFLECT = 12, WCL_EVADE = 13, WCL_RESIST = 14, WCL_CRUSHING = 15,
        WCL_PARTIAL_RESIST = 16, WCL_CRIT_PARTIAL_RESIST = 17,
    };

    struct Rec
    {
        int64 ms;
        uint64 src;
        uint64 tgt;
        uint32 map;
        uint32 inst;
        uint32 spell;
        int32 amount;
        int32 extra;
        int32 x;
        int32 y;
        int16 facing;
        int8 hp;          // -1 = unknown
        uint8 type;
        uint8 hit;        // 255 = none
        uint8 tick;
        uint8 posOf;
    };

    struct ActorRec
    {
        int64 ms;
        uint64 guid;
        uint64 owner;
        uint32 entry;
        uint32 maxhp;
        uint8 level;
        uint8 cls;
        uint8 bot;
        uint8 friendly;
        uint8 boss;
        char const* kind;
        std::string name;
    };

    // Lock-free map filter: 0 = follow the instances default, 1 = always, 2 = never.
    constexpr uint32 MAX_FILTER_MAP = 1024;
    std::array<std::atomic<uint8>, MAX_FILTER_MAP> g_mapMode{};
    std::atomic<bool> g_allMaps{false};
    std::atomic<bool> g_instances{true};

    constexpr double kTwoPi = 6.283185307179586;
    constexpr double kHalfPi = 1.5707963267948966;

    int64 NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    bool WantsMap(Map const* map)
    {
        if (!map)
            return false;
        uint32 id = map->GetId();
        uint8 mode = id < MAX_FILTER_MAP ? g_mapMode[id].load(std::memory_order_relaxed) : 0;
        if (mode == 1)
            return true;
        if (mode == 2)
            return false;
        if (g_allMaps.load(std::memory_order_relaxed))
            return true;
        return g_instances.load(std::memory_order_relaxed) && map->IsDungeon();
    }

    bool Wants(WorldObject const* o)
    {
        return o && o->IsInWorld() && WantsMap(o->FindMap());
    }

    class Writer
    {
    public:
        ~Writer() { Stop(); }

        void Start(std::string const& path, uint64 maxBytes, uint32 keep)
        {
            std::lock_guard<std::mutex> g(m_lock);
            m_maxBytes = maxBytes;
            m_keep = keep;
            if (m_thread)
                return;                                  // path is fixed for the life of the process
            m_path = path;
            m_stop = false;
            m_thread = IO::Multithreading::CreateThreadPtr("CombatEventLog", [this]() { Run(); });
        }

        void Stop()
        {
            {
                std::lock_guard<std::mutex> g(m_lock);
                if (!m_thread)
                    return;
                m_stop = true;
            }
            m_cv.notify_one();
            m_thread->join();
            m_thread.reset();
        }

        // obj may be null; the caller has already decided the event is wanted.
        void Push(Rec const& r, WorldObject const* a, WorldObject const* b)
        {
            bool wake;
            {
                std::lock_guard<std::mutex> g(m_lock);
                if (!m_thread)
                    return;
                Announce(a, r.ms);
                if (b && b != a)
                    Announce(b, r.ms);
                m_events.push_back(r);
                wake = m_events.size() >= 8192;
            }
            if (wake)
                m_cv.notify_one();
        }

        // Encounter edge detection, keyed by map and instance.
        bool EncounterEdge(uint32 map, uint32 inst, bool now)
        {
            std::lock_guard<std::mutex> g(m_encLock);
            bool& st = m_enc[(uint64(map) << 32) | inst];
            if (st == now)
                return false;
            st = now;
            return true;
        }

    private:
        void Announce(WorldObject const* o, int64 ms)
        {
            if (!o)
                return;
            uint64 guid = o->GetObjectGuid().GetRawValue();
            uint32 entry = o->GetEntry();
            uint64 key = guid ^ (uint64(entry) * 0x9E3779B97F4A7C15ULL);
            if (!m_seen.insert(key).second)
                return;

            ActorRec a{};
            a.ms = ms;
            a.guid = guid;
            a.entry = o->IsPlayer() ? 0 : entry;
            a.name = o->GetName() ? o->GetName() : "";
            a.friendly = o->IsControlledByPlayer() ? 1 : 0;
            a.kind = "Object";
            if (Unit const* u = o->ToUnit())
            {
                a.maxhp = u->GetMaxHealth();
                a.level = uint8(u->GetLevel());
                a.cls = u->GetClass();
                a.owner = u->GetCharmerOrOwnerGuid().GetRawValue();
                if (Player const* p = o->ToPlayer())
                {
                    a.kind = "Player";
                    a.bot = p->IsBot() ? 1 : 0;
                }
                else if (Creature const* c = o->ToCreature())
                {
                    if (c->IsPet() || c->IsTotem() || u->GetOwnerGuid().IsPlayer() || u->GetOwnerGuid().IsPet())
                        a.kind = "Pet";
                    else
                    {
                        bool boss = c->IsWorldBoss() || c->GetScriptName().compare(0, 5, "boss_") == 0;
                        a.boss = boss ? 1 : 0;
                        a.kind = boss ? "Boss" : "NPC";
                    }
                }
            }
            m_actors.push_back(std::move(a));
        }

        // The header says why the file was opened: "start" is a new server process, so any fight
        // the ingester still has open ended with the last one; "rotate" is a continuation.
        bool Open(char const* why)
        {
            m_file = fopen(m_path.c_str(), "ab");
            if (!m_file)
            {
                sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "CombatEventLog: cannot open %s for append", m_path.c_str());
                return false;
            }
            fseek(m_file, 0, SEEK_END);
            m_bytes = uint64(ftell(m_file));
            m_bytes += fprintf(m_file, "#\t1\t%lld\t%s\n", (long long)NowMs(), why);
            return true;
        }

        void Rotate()
        {
            fclose(m_file);
            m_file = nullptr;
            uint32 keep;
            {
                std::lock_guard<std::mutex> g(m_lock);
                keep = m_keep ? m_keep : 1;
            }
            std::string oldest = m_path + "." + std::to_string(keep);
            remove(oldest.c_str());
            for (uint32 i = keep; i > 1; --i)
            {
                std::string from = m_path + "." + std::to_string(i - 1);
                std::string to = m_path + "." + std::to_string(i);
                rename(from.c_str(), to.c_str());
            }
            rename(m_path.c_str(), (m_path + ".1").c_str());
            {
                // A new file announces every actor again, so each file stands on its own.
                std::lock_guard<std::mutex> g(m_lock);
                m_seen.clear();
            }
            Open("rotate");
        }

        void Run()
        {
            if (!Open("start"))
                return;
            std::vector<Rec> events;
            std::vector<ActorRec> actors;
            std::string buf;
            char line[512];
            for (;;)
            {
                bool stopping;
                uint64 maxBytes;
                {
                    std::unique_lock<std::mutex> lk(m_lock);
                    m_cv.wait_for(lk, std::chrono::seconds(1), [this]() { return m_stop || m_events.size() >= 8192; });
                    events.swap(m_events);
                    actors.swap(m_actors);
                    stopping = m_stop;
                    maxBytes = m_maxBytes;
                }

                buf.clear();
                for (ActorRec const& a : actors)
                {
                    int n = snprintf(line, sizeof(line), "A\t%lld\t%llu\t%s\t%u\t%llu\t%u\t%u\t%u\t%u\t%u\t%u\t",
                                     (long long)a.ms, (unsigned long long)a.guid, a.kind, a.entry,
                                     (unsigned long long)a.owner, a.bot, a.friendly, a.boss, a.maxhp, a.level, a.cls);
                    buf.append(line, n);
                    for (char ch : a.name)
                        buf.push_back(ch == '\t' || ch == '\n' ? ' ' : ch);
                    buf.push_back('\n');
                }
                for (Rec const& r : events)
                {
                    char hit[8] = "";
                    if (r.hit != 255)
                        snprintf(hit, sizeof(hit), "%u", r.hit);
                    char pos[64] = "0\t\t\t\t";
                    if (r.posOf)
                    {
                        if (r.hp >= 0)
                            snprintf(pos, sizeof(pos), "%u\t%d\t%d\t%d\t%d", r.posOf, r.x, r.y, r.facing, r.hp);
                        else
                            snprintf(pos, sizeof(pos), "%u\t%d\t%d\t%d\t", r.posOf, r.x, r.y, r.facing);
                    }
                    int n = snprintf(line, sizeof(line), "E\t%lld\t%u\t%u\t%s\t%llu\t%llu\t%u\t%d\t%s\t%u\t%d\t%s\n",
                                     (long long)r.ms, r.map, r.inst, kTypeNames[r.type],
                                     (unsigned long long)r.src, (unsigned long long)r.tgt, r.spell, r.amount,
                                     hit, r.tick, r.extra, pos);
                    buf.append(line, n);
                }
                events.clear();
                actors.clear();

                if (!buf.empty() && m_file)
                {
                    fwrite(buf.data(), 1, buf.size(), m_file);
                    fflush(m_file);
                    m_bytes += buf.size();
                    if (maxBytes && m_bytes >= maxBytes)
                        Rotate();
                }
                if (stopping)
                    break;
            }
            if (m_file)
                fclose(m_file);
            m_file = nullptr;
        }

        std::mutex m_lock;
        std::condition_variable m_cv;
        std::unique_ptr<std::thread> m_thread;
        bool m_stop = false;
        std::vector<Rec> m_events;
        std::vector<ActorRec> m_actors;
        std::unordered_set<uint64> m_seen;
        std::string m_path;
        uint64 m_maxBytes = 0;
        uint32 m_keep = 4;
        FILE* m_file = nullptr;
        uint64 m_bytes = 0;

        std::mutex m_encLock;
        std::unordered_map<uint64, bool> m_enc;
    };

    Writer& W()
    {
        static Writer w;
        return w;
    }

    void SetPos(Rec& r, WorldObject const* o, uint8 posOf)
    {
        r.posOf = 0;
        r.hp = -1;
        if (!o)
            return;
        r.posOf = posOf;
        r.x = int32(std::lround(-o->GetPositionY() * 100.0f));
        r.y = int32(std::lround(o->GetPositionX() * 100.0f));
        double f = std::fmod(double(o->GetOrientation()), kTwoPi);
        if (f < 0)
            f += kTwoPi;
        r.facing = int16(-std::lround((f + kHalfPi) * 100.0));
        if (Unit const* u = o->ToUnit())
        {
            uint32 maxhp = u->GetMaxHealth();
            r.hp = maxhp ? int8(std::lround(u->GetHealth() * 100.0 / maxhp)) : 0;
        }
    }

    // posOf: 1 = source position, 2 = target position, 0 = none.
    void Emit(uint8 type, WorldObject const* src, WorldObject const* tgt, uint32 spell, int32 amount,
              uint8 hit, bool tick, int32 extra, uint8 posOf, uint64 srcGuid = 0)
    {
        WorldObject const* anchor = src && src->IsInWorld() ? src : tgt;
        if (!Wants(anchor))
            return;
        Rec r;
        r.ms = NowMs();
        r.map = anchor->GetMapId();
        r.inst = anchor->GetInstanceId();
        r.type = type;
        r.src = src ? src->GetObjectGuid().GetRawValue() : srcGuid;
        r.tgt = tgt ? tgt->GetObjectGuid().GetRawValue() : 0;
        r.spell = spell;
        r.amount = amount;
        r.extra = extra;
        r.hit = hit;
        r.tick = tick ? 1 : 0;
        r.x = r.y = 0;
        r.facing = 0;
        SetPos(r, posOf == 1 ? src : (posOf == 2 ? tgt : nullptr), posOf);
        W().Push(r, src, tgt);
    }

    uint8 MissToWcl(uint32 missInfo)
    {
        switch (missInfo)
        {
            case SPELL_MISS_MISS:    return WCL_MISS;
            case SPELL_MISS_RESIST:  return WCL_RESIST;
            case SPELL_MISS_DODGE:   return WCL_DODGE;
            case SPELL_MISS_PARRY:   return WCL_PARRY;
            case SPELL_MISS_BLOCK:   return WCL_BLOCK;
            case SPELL_MISS_EVADE:   return WCL_EVADE;
            case SPELL_MISS_IMMUNE:
            case SPELL_MISS_IMMUNE2: return WCL_IMMUNE;
            case SPELL_MISS_DEFLECT: return WCL_DEFLECT;
            case SPELL_MISS_ABSORB:  return WCL_ABSORB;
            case SPELL_MISS_REFLECT: return WCL_REFLECT;
            default:                 return WCL_MISS;
        }
    }

    // The object behind a guid, looked up on the target's map; null when it has gone.
    WorldObject const* Resolve(Unit const* target, uint64 guid)
    {
        if (!guid)
            return nullptr;
        ObjectGuid g(guid);
        if (g == target->GetObjectGuid())
            return target;
        Map* m = target->FindMap();
        if (!m)
            return nullptr;
        if (g.IsGameObject())
            return m->GetGameObject(g);
        return m->GetUnit(g);
    }

    thread_local Unit const* t_killer = nullptr;
    thread_local uint32 t_killSpell = 0;
}

void LoadConfig()
{
    bool enable = sConfig.GetBoolDefault("CombatEventLog.Enable", false);
    std::string path = sConfig.GetStringDefault("CombatEventLog.Path", "");
    if (path.empty())
    {
        std::string dir = sConfig.GetStringDefault("LogsDir", "");
        if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
            dir += '/';
        path = dir + "CombatEvents.tsv";
    }
    uint64 maxBytes = uint64(sConfig.GetIntDefault("CombatEventLog.MaxSizeMB", 128)) * 1024 * 1024;
    uint32 keep = uint32(sConfig.GetIntDefault("CombatEventLog.Keep", 4));

    // CombatEventLog.Maps: empty = every dungeon and raid; "all" = every map including the open
    // world; otherwise a comma list of map ids, where a leading '-' excludes a map.
    std::string maps = sConfig.GetStringDefault("CombatEventLog.Maps", "");
    for (auto& m : g_mapMode)
        m.store(0, std::memory_order_relaxed);
    g_allMaps = false;
    g_instances = true;
    bool explicitInclude = false;
    size_t pos = 0;
    while (pos <= maps.size())
    {
        size_t end = maps.find(',', pos);
        if (end == std::string::npos)
            end = maps.size();
        std::string tok = maps.substr(pos, end - pos);
        tok.erase(0, tok.find_first_not_of(" \t"));
        tok.erase(tok.find_last_not_of(" \t") + 1);
        if (tok == "all")
            g_allMaps = true;
        else if (tok == "instances")
            explicitInclude = false;
        else if (!tok.empty())
        {
            bool exclude = tok[0] == '-';
            uint32 id = uint32(atoi(tok.c_str() + (exclude ? 1 : 0)));
            if (id < MAX_FILTER_MAP)
                g_mapMode[id].store(exclude ? 2 : 1, std::memory_order_relaxed);
            if (!exclude)
                explicitInclude = true;
        }
        pos = end + 1;
    }
    // A list of map ids on its own means only those maps; add "instances" to keep the default too.
    if (explicitInclude && maps.find("instances") == std::string::npos)
        g_instances = false;

    if (enable)
    {
        W().Start(path, maxBytes, keep);
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "CombatEventLog: writing to %s (maps: %s)", path.c_str(),
                 maps.empty() ? "dungeons and raids" : maps.c_str());
    }
    g_enabled = enable;
}

void Shutdown()
{
    g_enabled = false;
    W().Stop();
}

void SpellStart(WorldObject const* caster, Unit const* target, uint32 spellId, int32 castTimeMs)
{
    if (castTimeMs <= 0)
        return;
    Emit(EV_BEGINCAST, caster, target, spellId, castTimeMs, 255, false, 0, 1);
}

void SpellGo(WorldObject const* caster, Unit const* target, uint32 spellId)
{
    Emit(EV_CAST, caster, target, spellId, 0, 255, false, 0, 1);
}

void SpellMiss(WorldObject const* caster, Unit const* target, uint32 spellId, uint32 missInfo)
{
    if (missInfo == SPELL_MISS_NONE)
        return;
    Emit(EV_DAMAGE, caster, target, spellId, 0, MissToWcl(missInfo), false, 0, 2);
}

void SpellImmune(WorldObject const* caster, Unit const* target, uint32 spellId)
{
    Emit(EV_DAMAGE, caster, target, spellId, 0, WCL_IMMUNE, false, 0, 2);
}

void SpellResist(WorldObject const* caster, Unit const* target, uint32 spellId)
{
    Emit(EV_DAMAGE, caster, target, spellId, 0, WCL_RESIST, false, 0, 2);
}

void SpellDamage(SpellNonMeleeDamage const* log)
{
    bool crit = log->hitTypeFlags & SPELL_HIT_TYPE_CRIT;
    uint8 hit = WCL_HIT;
    if (log->damage == 0 && log->absorb > 0)
        hit = WCL_ABSORB;
    else if (log->resist > 0)
        hit = crit ? WCL_CRIT_PARTIAL_RESIST : WCL_PARTIAL_RESIST;
    else if (log->blocked > 0)
        hit = crit ? WCL_CRIT_BLOCK : WCL_BLOCK;
    else if (crit)
        hit = WCL_CRIT;
    Emit(EV_DAMAGE, log->attacker, log->target, log->spellId, int32(log->damage), hit, log->periodicLog,
         int32(log->absorb), 2);
}

void PeriodicDamage(uint64 casterGuid, Unit const* target, uint32 spellId, uint32 damage, uint32 absorb, int32 resist)
{
    WorldObject const* caster = Resolve(target, casterGuid);
    uint8 hit = WCL_HIT;
    if (damage == 0 && absorb > 0)
        hit = WCL_ABSORB;
    else if (resist > 0)
        hit = WCL_PARTIAL_RESIST;
    Emit(EV_DAMAGE, caster, target, spellId, int32(damage), hit, true, int32(absorb), 2, casterGuid);
}

void MeleeDamage(Unit const* attacker, Unit const* target, uint32 hitInfo, uint32 victimState,
                 uint32 damage, uint32 absorb, int32 resist, uint32 blocked)
{
    uint8 hit;
    if (hitInfo & HITINFO_MISS)
        hit = WCL_MISS;
    else if (victimState == VICTIMSTATE_DODGE)
        hit = WCL_DODGE;
    else if (victimState == VICTIMSTATE_PARRY)
        hit = WCL_PARRY;
    else if (victimState == VICTIMSTATE_IS_IMMUNE)
        hit = WCL_IMMUNE;
    else if (victimState == VICTIMSTATE_EVADES)
        hit = WCL_EVADE;
    else if (victimState == VICTIMSTATE_DEFLECTS)
        hit = WCL_DEFLECT;
    else if (damage == 0 && absorb > 0)
        hit = WCL_ABSORB;
    else if (hitInfo & HITINFO_CRUSHING)
        hit = WCL_CRUSHING;
    else if (hitInfo & HITINFO_GLANCING)
        hit = WCL_GLANCING;
    else if (blocked > 0 || victimState == VICTIMSTATE_BLOCKS)
        hit = (hitInfo & HITINFO_CRITICALHIT) ? WCL_CRIT_BLOCK : WCL_BLOCK;
    else if (resist > 0)
        hit = (hitInfo & HITINFO_CRITICALHIT) ? WCL_CRIT_PARTIAL_RESIST : WCL_PARTIAL_RESIST;
    else if (hitInfo & HITINFO_CRITICALHIT)
        hit = WCL_CRIT;
    else
        hit = WCL_HIT;
    // Melee is spell 1, as in WarcraftLogs.
    Emit(EV_DAMAGE, attacker, target, 1, int32(damage), hit, false, int32(absorb), 2);
}

void PeriodicEnergize(uint64 casterGuid, Unit const* target, uint32 spellId, uint32 amount, uint32 power)
{
    Emit(EV_RESOURCE, Resolve(target, casterGuid), target, spellId, int32(amount), 255, true, int32(power), 2, casterGuid);
}

void Heal(WorldObject const* healer, Unit const* target, uint32 spellId, int32 effective, bool crit, bool tick,
          int32 overheal)
{
    // Overheal rides in the extra column, which a heal did not use; WarcraftLogs does not carry it.
    Emit(EV_HEAL, healer, target, spellId, effective < 0 ? 0 : effective, crit ? WCL_CRIT : WCL_HIT, tick,
         overheal < 0 ? 0 : overheal, 2);
}

void Energize(WorldObject const* caster, Unit const* target, uint32 spellId, uint32 amount, uint32 power, bool tick)
{
    Emit(EV_RESOURCE, caster, target, spellId, int32(amount), 255, tick, int32(power), 2);
}

void Aura(Unit const* target, uint64 casterGuid, uint32 spellId, bool positive, AuraChange change, uint32 stacks)
{
    if (!Wants(target))
        return;
    uint8 type;
    switch (change)
    {
        case AURA_APPLY:   type = positive ? EV_APPLYBUFF : EV_APPLYDEBUFF; break;
        case AURA_REMOVE:  type = positive ? EV_REMOVEBUFF : EV_REMOVEDEBUFF; break;
        case AURA_REFRESH: type = positive ? EV_REFRESHBUFF : EV_REFRESHDEBUFF; break;
        default:           type = positive ? EV_APPLYBUFFSTACK : EV_APPLYDEBUFFSTACK; break;
    }
    // A caster that has left the map keeps its guid; it was announced when it was last seen.
    Emit(type, Resolve(target, casterGuid), target, spellId, int32(stacks), 255, false, 0, 2, casterGuid);
}

void SetPendingKiller(Unit const* killer, uint32 spellId)
{
    t_killer = killer;
    t_killSpell = spellId;
}

void Death(Unit const* victim)
{
    // Unit::Kill sets the killer and then calls SetDeathState on the victim; match them up.
    Unit const* killer = t_killer;
    uint32 spell = t_killSpell;
    t_killer = nullptr;
    t_killSpell = 0;
    Emit(EV_DEATH, killer, victim, spell, 0, 255, false, 0, 2);
}

void CombatState(Unit const* unit, bool entered)
{
    if (!unit->IsCreature() || unit->IsControlledByPlayer())
        return;
    Emit(entered ? EV_COMBATSTART : EV_COMBATEND, unit, nullptr, 0, 0, 255, false, 0, 1);
}

void PollEncounter(Map* map)
{
    if (!WantsMap(map))
        return;
    InstanceData* data = map->GetInstanceData();
    bool now = data && data->IsEncounterInProgress();
    if (!W().EncounterEdge(map->GetId(), map->GetInstanceId(), now))
        return;
    Rec r{};
    r.ms = NowMs();
    r.map = map->GetId();
    r.inst = map->GetInstanceId();
    r.type = now ? EV_ENCOUNTERSTART : EV_ENCOUNTEREND;
    r.hit = 255;
    r.hp = -1;
    W().Push(r, nullptr, nullptr);
}

}
