/*
 * Structured combat event log.
 *
 * One line per combat event, written to its own file by a background thread, so that a fight can
 * be loaded into SQLite (contrib/combatlog/ingest.py) and asked questions in SQL instead of being
 * read as prose. The events are the ones a client combat log carries -- casts, damage, heals, aura
 * changes, deaths -- and the ingester stores them in the same schema as the WarcraftLogs store in
 * contrib/wcl/wcldb.py, so one query runs against Classic Era and against this server alike.
 *
 * Off unless CombatEventLog.Enable is set. Every hook is guarded by CombatEventLog::On(), a relaxed
 * atomic load, so a disabled log costs one predictable branch per event. Enabled, a hook fills a
 * small fixed-size record and appends it to a queue under a mutex; formatting and file I/O happen
 * on the writer thread.
 *
 * This header is deliberately light (no game includes) so that the files carrying hooks do not
 * pull anything new into their compile.
 */

#ifndef MANGOS_COMBAT_EVENT_LOG_H
#define MANGOS_COMBAT_EVENT_LOG_H

#include "Platform/Define.h"
#include <atomic>

class WorldObject;
class Unit;
class Map;
struct SpellNonMeleeDamage;

namespace CombatEventLog
{
    extern std::atomic<bool> g_enabled;
    inline bool On() { return g_enabled.load(std::memory_order_relaxed); }

    // Reads CombatEventLog.* from the config; called from World::LoadConfigSettings, so
    // '.reload config' turns the log on or off without a restart.
    void LoadConfig();
    void Shutdown();

    void SpellStart(WorldObject const* caster, Unit const* target, uint32 spellId, int32 castTimeMs);
    void SpellGo(WorldObject const* caster, Unit const* target, uint32 spellId);
    // SpellMissInfo value, from the spell's target list or SMSG_SPELLLOGMISS
    void SpellMiss(WorldObject const* caster, Unit const* target, uint32 spellId, uint32 missInfo);
    void SpellImmune(WorldObject const* caster, Unit const* target, uint32 spellId);
    void SpellResist(WorldObject const* caster, Unit const* target, uint32 spellId);
    void SpellDamage(SpellNonMeleeDamage const* log);
    // Periodic ticks name their caster by guid: a DoT outlives its caster, and traps cast as objects.
    void PeriodicDamage(uint64 casterGuid, Unit const* target, uint32 spellId, uint32 damage, uint32 absorb, int32 resist);
    void PeriodicEnergize(uint64 casterGuid, Unit const* target, uint32 spellId, uint32 amount, uint32 power);
    void MeleeDamage(Unit const* attacker, Unit const* target, uint32 hitInfo, uint32 victimState,
                     uint32 damage, uint32 absorb, int32 resist, uint32 blocked);
    void Heal(WorldObject const* healer, Unit const* target, uint32 spellId, int32 effective, bool crit, bool tick,
              int32 overheal = 0);
    void Energize(WorldObject const* caster, Unit const* target, uint32 spellId, uint32 amount, uint32 power, bool tick);

    enum AuraChange : uint8 { AURA_APPLY, AURA_REMOVE, AURA_REFRESH, AURA_STACK };
    void Aura(Unit const* target, uint64 casterGuid, uint32 spellId, bool positive, AuraChange change, uint32 stacks);

    // Unit::Kill records who did it just before the victim's death state changes, and
    // Unit::SetDeathState(JUST_DIED) writes the death, so a death by any other path still logs.
    void SetPendingKiller(Unit const* killer, uint32 spellId);
    void Death(Unit const* victim);

    // Creatures only: entering and leaving combat, which is what the ingester cuts fights on.
    void CombatState(Unit const* unit, bool entered);

    // Called from DungeonMap::Update: turns the instance script's IsEncounterInProgress() edges
    // into encounterstart/encounterend events.
    void PollEncounter(Map* map);
}

#endif
