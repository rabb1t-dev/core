/*
 * Onyxia for party bots.
 *
 * One plan per instance, shared by every bot in the raid, says where each of them stands for the
 * state the fight is in right now. A bot walks to its spot, stands on it, and fights from it. It
 * moves again only when the state changes (a phase, her next hover point, her settling somewhere
 * new) or when the spot it is standing on turns dangerous. That is the whole of the design, and
 * it is a deliberate break from the version this replaces, which had every bot recompute its own
 * flank from her orientation on every tick: she turns a few degrees, forty flanks move, and forty
 * bots walk instead of fighting.
 *
 * Everything below is read off the server, not a guide:
 *
 *   boss_onyxia.cpp     phases at 65 and 40 percent, eight hover points, the breath openers, the
 *                       whelp spawns, the landing points, the takeoff walk, threat reset on landing
 *   spell_template      Flame Breath 18435 and Wing Buffet 18500 are front cones (+120), 45 and 20
 *                       yards; Tail Sweep 15847 is the rear cone (-120), 30 yards; Fireball 18392
 *                       splashes 8 yards; every Deep Breath link hits 30 yards round its point;
 *                       Bellowing Roar 18431 wakes Lava Fissures within 13 yards of her and each
 *                       Eruption 17731 is 5 yards
 *   spell_target_position  the Deep Breath links, one row per link, below
 *   gameobject          Onyx Eggs (176511, trap radius 10) and Lava Fissures, read at runtime
 *   creature_template   combat reach 23.4: melee reach on her is about 26 yards, spell range about
 *                       30 + 25, and Auto Shot's 8 yard minimum is about 33 yards from her centre
 */

#include "PartyBotAI.h"
#include "BotProvisions.h"
#include "Player.h"
#include "Creature.h"
#include "GameObject.h"
#include "Group.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Spell.h"
#include "World.h"
#include <algorithm>
#include "Database/DBCStores.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"

#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <algorithm>

namespace
{
constexpr uint32 ONY_ENTRY   = 10184;
constexpr uint32 ONY_WHELP   = 11262;
constexpr uint32 ONY_WARDER  = 12129;
constexpr uint32 ONY_HOVER   = 17131;
constexpr uint32 ONY_EGG     = 176511;

constexpr float ONY_PI = 3.14159265f;
constexpr float DEG = ONY_PI / 180.0f;

// The middle of the eight hover points, and the disc the floor grid is drawn from.
constexpr float ROOM_X = -26.6f;
constexpr float ROOM_Y = -215.1f;
constexpr float GRID_RADIUS = 47.0f;
constexpr float GRID_STEP = 3.0f;
// The platform. The heated-ground pits are -92 to -96; the north rim climbs to about -84.
constexpr float FLOOR_MIN_Z = -90.4f;
constexpr float FLOOR_MAX_Z = -82.0f;
// The tunnel mouth and the south pits. Nobody is planned there.
constexpr float GRID_MIN_X = -82.0f;
// Egg trap radius is 10 (gameobject_template data2).
constexpr float EGG_CLEAR = 12.5f;

// Planning margins are wider than the hit: a spot is chosen well clear so that her shifting a
// yard or two never makes it illegal. Reacting margins are nearer the hit: they decide when a bot
// already standing somewhere must leave, and a margin that wide would make people walk.
constexpr float PLAN_FRONT_HALF   = 75.0f * DEG;
constexpr float PLAN_FRONT_RANGE  = 49.0f;
constexpr float PLAN_TAIL_FROM    = 105.0f * DEG;
constexpr float PLAN_TAIL_RANGE   = 35.0f;
constexpr float REACT_FRONT_HALF  = 66.0f * DEG;
constexpr float REACT_FRONT_RANGE = 47.0f;
constexpr float REACT_TAIL_FROM   = 114.0f * DEG;
constexpr float REACT_TAIL_RANGE  = 32.5f;

// A fissure erupts only if the roar reaches it: 13 yards from her, plus a little for her moving.
constexpr float FISSURE_WAKE        = 15.0f;
constexpr float PLAN_FISSURE_CLEAR  = 7.5f;
constexpr float REACT_FISSURE_CLEAR = 6.0f;

constexpr float PLAN_BREATH_CLEAR  = 34.0f;
constexpr float REACT_BREATH_CLEAR = 32.5f;

// Where the main tank stands, measured from her centre. Inside melee reach (about 26) with room
// for a knockback that does not take him out of it.
constexpr float TANK_STANDOFF = 19.0f;
constexpr float ARRIVE = 2.0f;
// How long the pull may take before the raid goes to its spots anyway.
constexpr uint32 SETTLE_TIMEOUT_MS = 12000;
// The main tank's threat before anyone else may damage her. About three Sunders and a few swings.
constexpr float OPEN_THREAT = 900.0f;
// How far she may move from the point a ground plan was drawn round before it is drawn again.
constexpr float REPLAN_SHIFT = 5.0f;
constexpr float REPLAN_TURN = 20.0f * DEG;

// Spacing between planned spots. Fireball splashes 8 yards, so anyone it can reach stands 9 apart
// in the air phase. On the ground nothing splashes the flank.
constexpr float AIR_SPACING = 9.0f;
constexpr float GROUND_SPACING = 2.2f;
constexpr float CAMP_SPACING = 2.2f;

struct XY
{
    float x, y;
};

// boss_onyxia.cpp aMoveData, by uiLocId.
XY const HOVER[8] =
{
    {  10.2191f, -247.912f }, // 0 north-east
    { -31.4963f, -250.123f }, // 1 east
    { -63.5156f, -240.096f }, // 2 south-east
    { -65.8444f, -213.809f }, // 3 south
    { -58.2509f, -189.020f }, // 4 south-west
    { -33.5561f, -182.682f }, // 5 west
    {   6.8951f, -180.246f }, // 6 north-west
    {  22.8763f, -217.152f }, // 7 north
};
// The breath opener stored on each point: the spell she casts when she breathes from it.
uint32 const BREATH_OPENER[8] = { 18617, 18576, 18564, 18351, 18596, 18609, 18584, 17086 };
// The script's first hover point after takeoff.
constexpr int FIRST_HOVER = 7;

XY const SPAWN       = {  -4.8689f, -217.171f };
XY const LAND_NORTH  = {  -8.860f,  -212.752f };
XY const LAND_SOUTH  = { -59.895f,  -214.876f };
// Whelp spawn points, at the mouths of the two egg caves.
XY const CAVE[2]     = { { -30.127f, -254.463f }, { -30.817f, -177.106f } };

// Deep Breath links from spell_target_position. The north-east and south-west openers share a
// line, as do east and west, south-east and north-west, north and south. Only the breath from
// the north runs on down the tunnel.
XY const LANE_DIAG_A[] =
{
    { 12.1f, -243.4f }, { 7.2f, -239.6f }, { 2.7f, -236.2f }, { -2.0f, -232.5f },
    { -6.5f, -229.1f }, { -12.2f, -224.7f }, { -20.1f, -218.7f }, { -30.9f, -211.1f },
    { -40.5f, -203.0f }, { -46.1f, -198.5f }, { -52.0f, -193.8f }, { -58.3f, -189.0f },
};
XY const LANE_EAST_WEST[] =
{
    { -37.7f, -243.7f }, { -35.8f, -232.0f }, { -34.0f, -224.7f }, { -32.1f, -214.9f },
    { -36.6f, -202.7f }, { -37.1f, -195.8f }, { -37.7f, -188.6f },
};
XY const LANE_DIAG_B[] =
{
    { -56.6f, -241.2f }, { -51.1f, -228.9f }, { -41.8f, -221.9f }, { -35.4f, -217.3f },
    { -29.5f, -213.0f }, { -23.7f, -222.0f }, { -15.6f, -216.9f }, { -14.3f, -199.5f },
    { -8.4f, -194.0f }, { -2.5f, -188.7f }, { 3.9f, -183.2f }, { 6.0f, -181.3f },
};
XY const LANE_NORTH_SOUTH[] =
{
    { -68.8f, -215.0f }, { -61.8f, -215.1f }, { -53.3f, -215.1f }, { -42.6f, -215.1f },
    { -35.9f, -215.1f }, { -28.2f, -215.1f }, { -20.3f, -215.1f }, { -11.2f, -215.2f },
    { -2.0f, -215.2f }, { 7.5f, -215.2f }, { 20.7f, -215.2f },
};
XY const LANE_TUNNEL[] =
{
    { -75.7f, -215.0f }, { -84.1f, -214.9f }, { -90.4f, -214.6f }, { -96.6f, -214.4f },
    { -102.1f, -214.1f }, { -107.4f, -213.9f }, { -114.3f, -213.9f }, { -123.3f, -213.6f },
    { -130.8f, -213.4f },
};

template <size_t N>
float MinDist(XY const (&pts)[N], float x, float y)
{
    float best = 1.0e6f;
    for (XY const& p : pts)
        best = std::min(best, std::hypot(x - p.x, y - p.y));
    return best;
}

// Distance from a point to the nearest link of the breath she would breathe from hover point k.
float LaneDist(int k, float x, float y)
{
    switch (k & 7)
    {
        case 0: case 4: return MinDist(LANE_DIAG_A, x, y);
        case 1: case 5: return MinDist(LANE_EAST_WEST, x, y);
        case 2: case 6: return MinDist(LANE_DIAG_B, x, y);
        case 3:         return MinDist(LANE_NORTH_SOUTH, x, y);
        default:        return std::min(MinDist(LANE_NORTH_SOUTH, x, y), MinDist(LANE_TUNNEL, x, y));
    }
}

float AngleDiff(float a, float b)
{
    float d = std::fmod(std::fabs(a - b), 2.0f * ONY_PI);
    if (d > ONY_PI)
        d = 2.0f * ONY_PI - d;
    return d;
}

int NearestHover(float x, float y)
{
    int best = 0;
    float bestD = 1.0e6f;
    for (int i = 0; i < 8; ++i)
    {
        float const d = std::hypot(x - HOVER[i].x, y - HOVER[i].y);
        if (d < bestD)
        {
            bestD = d;
            best = i;
        }
    }
    return best;
}

// Where the main tank stands for her at point o: straight out from the middle of the room, so
// her front is the wall and her tail is the middle of the platform, and both flanks have floor.
XY TankAnchorFor(XY o)
{
    float dx = o.x - ROOM_X;
    float dy = o.y - ROOM_Y;
    float const len = std::hypot(dx, dy);
    if (len < 1.0f)
    {
        dx = 1.0f;
        dy = 0.0f;
    }
    else
    {
        dx /= len;
        dy /= len;
    }
    return { o.x + dx * TANK_STANDOFF, o.y + dy * TANK_STANDOFF };
}

bool IsLavaFissure(uint32 entry)
{
    return (entry >= 176513 && entry <= 176515) ||
           (entry >= 176809 && entry <= 176842) ||
           (entry >= 176908 && entry <= 176922);
}

struct OnyGoCheck
{
    bool operator()(GameObject* go) const
    {
        return go && (go->GetEntry() == ONY_EGG || IsLavaFissure(go->GetEntry()));
    }
};

enum OnyDuty : uint8
{
    DUTY_HER    = 0,  // stand on the spot and fight her (or heal)
    DUTY_WHELPS = 1,  // hold a camp by a cave and kill whelps
    DUTY_TANK   = 2,  // the main tank
};

struct OnySlot
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    uint8 duty = DUTY_HER;
    uint8 camp = 0;
};

struct OnyCand
{
    float x, y, z;
};
} // namespace

// The raid's plan for one instance.
struct OnyxiaPlan
{
    bool gridBuilt = false;
    std::vector<OnyCand> cands;
    std::vector<XY> eggs;
    std::vector<XY> fissures;

    OnyxiaPhase phase = ONY_PHASE_NONE;
    bool built = false;
    int hover = -1;               // air: the hover point the plan is for
    float ox = 0.0f, oy = 0.0f;   // ground: her position the plan was drawn round
    float axis = 0.0f;            // ground: the direction she faces, toward the tank anchor
    float tx = 0.0f, ty = 0.0f, tz = 0.0f;
    float campX[2] = {}, campY[2] = {}, campZ[2] = {};
    uint32 builtMs = 0;
    uint32 fightMs = 0;           // when this fight was first seen
    uint32 buildCount = 0;
    std::unordered_map<uint32, OnySlot> slots;
};

namespace
{
std::mutex g_onyMutex;
std::unordered_map<uint32, OnyxiaPlan> g_onyPlans;

bool NearEgg(OnyxiaPlan const& plan, float x, float y, float clear)
{
    if (plan.eggs.size() < 40)
    {
        // The grid search did not reach them. The caves are east and west of the south half and
        // the pit is the south end, from the gameobject table.
        if (x < -84.0f)
            return true;
        if (x < -24.0f && (y < -258.0f || y > -172.0f))
            return true;
        return false;
    }
    for (XY const& e : plan.eggs)
        if (std::hypot(x - e.x, y - e.y) < clear)
            return true;
    return false;
}

// The front and the tail, from her position and the direction she faces.
bool InCones(float ox, float oy, float facing, float x, float y, bool plan)
{
    float const d = std::hypot(x - ox, y - oy);
    float const rel = AngleDiff(std::atan2(y - oy, x - ox), facing);
    float const frontHalf = plan ? PLAN_FRONT_HALF : REACT_FRONT_HALF;
    float const frontRange = plan ? PLAN_FRONT_RANGE : REACT_FRONT_RANGE;
    float const tailFrom = plan ? PLAN_TAIL_FROM : REACT_TAIL_FROM;
    float const tailRange = plan ? PLAN_TAIL_RANGE : REACT_TAIL_RANGE;
    if (rel <= frontHalf && d <= frontRange)
        return true;
    if (rel >= tailFrom && d <= tailRange)
        return true;
    return false;
}

bool NearWakingFissure(OnyxiaPlan const& plan, float ox, float oy, float x, float y, float clear)
{
    for (XY const& f : plan.fissures)
    {
        if (std::hypot(f.x - ox, f.y - oy) > FISSURE_WAKE)
            continue;
        if (std::hypot(x - f.x, y - f.y) < clear)
            return true;
    }
    return false;
}
} // namespace

// ---------------------------------------------------------------------------------------------
// Reading the fight
// ---------------------------------------------------------------------------------------------

Creature* PartyBotAI::FindOnyxia() const
{
    if (me->GetMapId() != MAP_ONYXIAS_LAIR)
        return nullptr;
    return me->FindNearestCreature(ONY_ENTRY, 120.0f, true);
}

bool PartyBotAI::OnyxiaIsAirborne(Creature const* ony) const
{
    // Hover (17131) is the script's phase 2 flag. It goes on at the end of the lift and comes
    // off at the start of the landing flight.
    return ony && ony->HasAura(ONY_HOVER);
}

OnyxiaPhase PartyBotAI::OnyxiaPhaseOf(Creature const* ony) const
{
    if (!ony || !ony->IsAlive() || !ony->IsInCombat())
        return ONY_PHASE_NONE;
    if (ony->HasAura(ONY_HOVER))
        return ONY_PHASE_AIR;

    float const hp = ony->GetHealthPercent();
    if (hp >= 65.0f)
        return ONY_PHASE_GROUND;
    // Below 65 and not hovering is the walk to the takeoff point and the lift. The script casts
    // nothing in that stretch: m_bTransition returns before every timer.
    if (hp >= 40.0f)
        return ONY_PHASE_TAKEOFF;
    // Below 40 and still flying is the landing flight. She casts nothing in it either.
    if (ony->IsFlying())
        return ONY_PHASE_LANDING;
    return ONY_PHASE_GROUND3;
}

bool PartyBotAI::OnyxiaRangedIgnoresThreat(Unit const* pTarget) const
{
    if (m_role != ROLE_RANGE_DPS)
        return false;
    if (!pTarget || pTarget->GetEntry() != ONY_ENTRY)
        return false;
    // Fireball wipes its target's threat, so in the air the threat list is a queue, not a
    // ceiling. The spacing in the plan is the answer to the splash.
    return OnyxiaIsAirborne(pTarget->ToCreature());
}

bool PartyBotAI::OnyxiaSavesDamageCooldowns() const
{
    Creature* ony = FindOnyxia();
    if (!ony || !ony->IsAlive() || !ony->IsInCombat())
        return false;
    // Cooldowns are for phase 3, where the damage ends the fight. In phase 1 they only build
    // threat against a tank Knock Away keeps cutting.
    return OnyxiaPhaseOf(ony) == ONY_PHASE_GROUND;
}

bool PartyBotAI::OnyxiaDeathWishAllowed() const
{
    Creature* ony = FindOnyxia();
    if (!ony || !ony->IsAlive() || !ony->IsInCombat())
        return true;
    // Death Wish makes the warrior more fearable. Bellowing Roar is phase 3.
    if (OnyxiaPhaseOf(ony) == ONY_PHASE_GROUND3)
        return false;
    return !OnyxiaSavesDamageCooldowns();
}

bool PartyBotAI::ShamanServesMainTank() const
{
    if (me->GetClass() != CLASS_SHAMAN)
        return false;
    Player* pTank = GetGroupMainTank();
    return pTank && pTank->IsAlive() && me->IsInSameGroupWith(pTank);
}

bool PartyBotAI::ShamanTotemAnchored() const
{
    // The plan owns every bot's feet in this fight, the shaman included.
    if (!ShamanServesMainTank())
        return false;
    Creature* ony = FindOnyxia();
    return OnyxiaPhaseOf(ony) != ONY_PHASE_NONE;
}

bool PartyBotAI::OnyxiaAreaWouldHitHer(Unit const* pTarget, SpellEntry const* pSpell) const
{
    if (!pSpell || !pSpell->IsAreaOfEffectSpell() || !pTarget)
        return false;

    Creature* ony = FindOnyxia();
    if (!ony || OnyxiaIsAirborne(ony))
        return false;

    float radius = 0.0f;
    for (uint32 radiusIndex : pSpell->EffectRadiusIndex)
        if (radiusIndex)
            radius = std::max(radius, Spells::GetSpellRadius(sSpellRadiusStore.LookupEntry(radiusIndex)));
    if (radius <= 0.0f)
        radius = 8.0f;

    return pTarget->GetDistance(ony) <= radius + 2.0f;
}

int PartyBotAI::OnyxiaActiveBreath(Creature const* ony) const
{
    if (!ony || !OnyxiaIsAirborne(ony))
        return -1;

    // The inhale is the opener's own five second cast. The spell says which point she is
    // breathing from, and the point says the lane.
    for (uint8 slot = 0; slot < CURRENT_MAX_SPELL; ++slot)
    {
        Spell const* spell = ony->GetCurrentSpell(CurrentSpellTypes(slot));
        if (!spell || !spell->m_spellInfo)
            continue;
        for (int k = 0; k < 8; ++k)
            if (BREATH_OPENER[k] == spell->m_spellInfo->Id)
                return k;
    }

    // After the inhale she flies the lane at breath speed (3.0 against 1.29) to the opposite
    // point. Its lane is the same line as the one she left from.
    // Moving, too: the script leaves breath speed set after she arrives, and only clears it on
    // her next ordinary move, so speed alone read a whole hover as a breath in progress and the
    // raid spent twenty seconds dodging a lane nobody was breathing down.
    if (ony->GetSpeedRate(MOVE_RUN) >= 2.5f && ony->IsMoving())
    {
        float dx = 0.0f, dy = 0.0f, dz = 0.0f;
        Creature* self = const_cast<Creature*>(ony);
        if (self->GetMotionMaster()->GetDestination(dx, dy, dz))
            return (NearestHover(dx, dy) + 4) & 7;
        return NearestHover(ony->GetPositionX(), ony->GetPositionY());
    }
    return -1;
}

bool PartyBotAI::OnyxiaPointInBreath(float x, float y) const
{
    int const k = OnyxiaActiveBreath(FindOnyxia());
    return k >= 0 && LaneDist(k, x, y) < REACT_BREATH_CLEAR;
}

// ---------------------------------------------------------------------------------------------
// The plan
// ---------------------------------------------------------------------------------------------

void PartyBotAI::OnyxiaBuildGrid(OnyxiaPlan& plan) const
{
    plan.eggs.clear();
    plan.fissures.clear();

    std::list<GameObject*> found;
    OnyGoCheck check;
    MaNGOS::GameObjectListSearcher<OnyGoCheck> searcher(found, check);
    Cell::VisitGridObjects(me, searcher, 160.0f);
    for (GameObject* go : found)
    {
        if (go->GetEntry() == ONY_EGG)
            plan.eggs.push_back({ go->GetPositionX(), go->GetPositionY() });
        else
            plan.fissures.push_back({ go->GetPositionX(), go->GetPositionY() });
    }

    plan.cands.clear();
    Map* map = me->GetMap();
    for (float x = ROOM_X - GRID_RADIUS; x <= ROOM_X + GRID_RADIUS; x += GRID_STEP)
    {
        for (float y = ROOM_Y - GRID_RADIUS; y <= ROOM_Y + GRID_RADIUS; y += GRID_STEP)
        {
            if (std::hypot(x - ROOM_X, y - ROOM_Y) > GRID_RADIUS || x < GRID_MIN_X)
                continue;
            if (NearEgg(plan, x, y, EGG_CLEAR))
                continue;
            float const z = map->GetHeight(x, y, FLOOR_MAX_Z + 2.0f);
            if (z < FLOOR_MIN_Z || z > FLOOR_MAX_Z)
                continue;
            plan.cands.push_back({ x, y, z });
        }
    }
    plan.gridBuilt = !plan.cands.empty();

    if (IsCombatLogged())
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] onyxiagrid bot='%s' floor=%u eggs=%u fissures=%u",
                 me->GetName(), uint32(plan.cands.size()), uint32(plan.eggs.size()),
                 uint32(plan.fissures.size()));
}

namespace
{
struct PlanMember
{
    Player* player;
    uint32 guid;
    CombatBotRoles role;
    uint8 cls;
    bool mainTank;
    bool tankShaman;
    uint8 order;
};

// Who is placed first. The order matters only where spots are scarce.
uint8 RoleOrder(PlanMember const& m)
{
    if (m.mainTank)
        return 0;
    if (m.role == ROLE_TANK)
        return 1;
    if (m.tankShaman)
        return 2;
    if (m.role == ROLE_HEALER)
        return 3;
    if (m.role == ROLE_MELEE_DPS)
        return 4;
    if (m.cls == CLASS_HUNTER)
        return 5;
    return 6;
}

bool SpacedFrom(std::vector<XY> const& taken, float x, float y, float spacing)
{
    for (XY const& t : taken)
        if (std::hypot(x - t.x, y - t.y) < spacing)
            return false;
    return true;
}
} // namespace

void PartyBotAI::OnyxiaBuildPlan(OnyxiaPlan& plan, Creature* ony, OnyxiaPhase phase, int hover,
                                 float ox, float oy) const
{
    Group* group = me->GetGroup();
    if (!group)
        return;

    Player* mt = GetGroupMainTank();

    // Members, and the shaman whose Tremor has to reach the main tank.
    std::vector<PlanMember> members;
    for (GroupReference* itr = group->GetFirstMember(); itr; itr = itr->next())
    {
        Player* p = itr->getSource();
        if (!p || !p->IsAlive() || p->GetMap() != me->GetMap() || !p->AI())
            continue;
        if (!dynamic_cast<PartyBotAI*>(p->AI()))
            continue;
        PlanMember m;
        m.player = p;
        m.guid = p->GetGUIDLow();
        m.role = GetEffectiveRole(p);
        m.cls = p->GetClass();
        m.mainTank = (p == mt);
        m.tankShaman = false;
        m.order = 0;
        members.push_back(m);
    }
    {
        PlanMember* pick = nullptr;
        for (PlanMember& m : members)
        {
            if (m.cls != CLASS_SHAMAN)
                continue;
            bool const withTank = mt && m.player->IsInSameGroupWith(mt);
            bool const pickWithTank = pick && mt && pick->player->IsInSameGroupWith(mt);
            if (!pick || (withTank && !pickWithTank) || (withTank == pickWithTank && m.guid < pick->guid))
                pick = &m;
        }
        if (pick)
            pick->tankShaman = true;
    }
    for (PlanMember& m : members)
        m.order = RoleOrder(m);
    std::sort(members.begin(), members.end(), [](PlanMember const& a, PlanMember const& b)
    {
        return a.order != b.order ? a.order < b.order : a.guid < b.guid;
    });

    std::unordered_map<uint32, OnySlot> const previous = plan.slots;
    bool const samePhase = plan.built && plan.phase == phase;
    plan.slots.clear();
    plan.phase = phase;
    plan.hover = hover;
    plan.ox = ox;
    plan.oy = oy;

    bool const ground = phase == ONY_PHASE_GROUND || phase == ONY_PHASE_GROUND3 ||
                        phase == ONY_PHASE_LANDING;
    bool const fissures = phase == ONY_PHASE_GROUND3 || phase == ONY_PHASE_LANDING;

    // The tank anchor and the axis she faces along.
    XY const anchor = TankAnchorFor({ ox, oy });
    plan.tx = anchor.x;
    plan.ty = anchor.y;
    plan.tz = me->GetMap()->GetHeight(anchor.x, anchor.y, FLOOR_MAX_Z + 2.0f);
    if (plan.tz < -100.0f)
        plan.tz = me->GetPositionZ();
    plan.axis = std::atan2(anchor.y - oy, anchor.x - ox);

    auto groundSafe = [&](float x, float y) -> bool
    {
        if (InCones(ox, oy, plan.axis, x, y, true))
            return false;
        if (fissures && NearWakingFissure(plan, ox, oy, x, y, PLAN_FISSURE_CLEAR))
            return false;
        return true;
    };

    // Camps: one by each cave. In the air they keep out of the lane she would breathe down from
    // the point she is going to; on the ground they keep out of her cones.
    for (int c = 0; c < 2; ++c)
    {
        float best = 1.0e9f;
        OnyCand pick = { CAVE[c].x, CAVE[c].y, me->GetPositionZ() };
        for (OnyCand const& cand : plan.cands)
        {
            float const toCave = std::hypot(cand.x - CAVE[c].x, cand.y - CAVE[c].y);
            if (toCave > 24.0f)
                continue;
            float score = toCave * 0.5f;
            if (ground)
            {
                if (!groundSafe(cand.x, cand.y))
                    continue;
            }
            else if (hover >= 0)
            {
                score += 4.0f * std::max(0.0f, PLAN_BREATH_CLEAR - LaneDist(hover, cand.x, cand.y));
            }
            if (score < best)
            {
                best = score;
                pick = cand;
            }
        }
        plan.campX[c] = pick.x;
        plan.campY[c] = pick.y;
        plan.campZ[c] = pick.z;
    }

    std::vector<XY> takenAir;     // ranged and healers in the air: Fireball spacing
    std::vector<XY> takenGround;  // everybody else
    uint32 relaxed = 0;
    uint32 exposed = 0;
    uint32 sideCount[8] = {};
    uint32 campCount[2] = {};
    uint32 p3MeleeWhelpers = 0;

    for (PlanMember const& m : members)
    {
        OnySlot slot;
        bool const melee = m.role == ROLE_MELEE_DPS || m.role == ROLE_TANK;

        if (m.mainTank && ground)
        {
            slot.duty = DUTY_TANK;
            slot.x = plan.tx;
            slot.y = plan.ty;
            slot.z = plan.tz;
            plan.slots[m.guid] = slot;
            continue;
        }

        // Whelps: every tank and every melee bot in the air; in phase 3 the off-tanks. Phase 1
        // has no whelps, and its off-tanks wait on the flank.
        // Phase 3 also takes the first four melee, two to a cave: a raid with one off-tank left
        // him alone with a whelp every few seconds from two caves, and what he could not reach
        // went for the healers.
        bool const p3melee = fissures && m.role == ROLE_MELEE_DPS && p3MeleeWhelpers < 4;
        if (p3melee)
            ++p3MeleeWhelpers;
        bool const whelps = (!ground && melee) || p3melee ||
                            (fissures && m.role == ROLE_TANK && !m.mainTank);
        if (whelps)
        {
            slot.duty = DUTY_WHELPS;
            uint8 const camp = uint8(campCount[0] <= campCount[1] ? 0 : 1);
            ++campCount[camp];
            slot.camp = camp;
            float best = 1.0e9f;
            OnyCand pick = { plan.campX[camp], plan.campY[camp], plan.campZ[camp] };
            for (OnyCand const& cand : plan.cands)
            {
                float const d = std::hypot(cand.x - plan.campX[camp], cand.y - plan.campY[camp]);
                if (d > 9.0f || !SpacedFrom(takenGround, cand.x, cand.y, CAMP_SPACING))
                    continue;
                if (ground && !groundSafe(cand.x, cand.y))
                    continue;
                if (d < best)
                {
                    best = d;
                    pick = cand;
                }
            }
            slot.x = pick.x;
            slot.y = pick.y;
            slot.z = pick.z;
            takenGround.push_back({ pick.x, pick.y });
            plan.slots[m.guid] = slot;
            continue;
        }

        slot.duty = DUTY_HER;

        if (ground)
        {
            // Angles are measured from her front: 90 is straight out from her side. The tail
            // starts at 120 and the front ends at 60.
            float thMin = 82.0f, thMax = 100.0f, rMin = 25.0f, rMax = 38.0f;
            if (m.tankShaman)
            {
                // Inside Tremor's 30 yards of the main tank, outside the front.
                thMin = 76.0f; thMax = 82.0f; rMin = 20.0f; rMax = 24.0f;
            }
            else if (m.role == ROLE_TANK)
            {
                thMin = 80.0f; thMax = 96.0f; rMin = 20.0f; rMax = 23.5f;
            }
            else if (m.role == ROLE_MELEE_DPS)
            {
                // Rogues need her back for Backstab: past 90.
                if (m.cls == CLASS_ROGUE)
                {
                    thMin = 93.0f; thMax = 103.0f;
                }
                else
                {
                    thMin = 82.0f; thMax = 100.0f;
                }
                rMin = 20.0f; rMax = 23.5f;
            }
            else if (m.role == ROLE_HEALER)
            {
                thMin = 80.0f; thMax = 102.0f; rMin = 25.0f; rMax = 33.0f;
            }
            else if (m.cls == CLASS_HUNTER)
            {
                // Auto Shot's minimum range is 8 past her 25 yards of reach.
                thMin = 80.0f; thMax = 103.0f; rMin = 34.5f; rMax = 43.0f;
            }

            // Sides alternate within a role so the two flanks fill evenly.
            uint32& count = sideCount[m.order];
            float const side = (count++ % 2 == 0) ? 1.0f : -1.0f;

            float const thMid = 0.5f * (thMin + thMax) * DEG;
            float const rMid = 0.5f * (rMin + rMax);
            float const idealX = ox + rMid * std::cos(plan.axis + side * thMid);
            float const idealY = oy + rMid * std::sin(plan.axis + side * thMid);

            // A spot from the last plan of this phase is kept while it still fits. Her moving a
            // few yards should not make everyone shuffle.
            bool kept = false;
            auto prev = previous.find(m.guid);
            if (samePhase && prev != previous.end() && prev->second.duty == DUTY_HER)
            {
                float const px = prev->second.x;
                float const py = prev->second.y;
                float const r = std::hypot(px - ox, py - oy);
                float const th = AngleDiff(std::atan2(py - oy, px - ox), plan.axis) / DEG;
                if (groundSafe(px, py) && r >= rMin - 2.0f && r <= rMax + 3.0f &&
                    th >= thMin - 8.0f && th <= thMax + 8.0f &&
                    SpacedFrom(takenGround, px, py, GROUND_SPACING))
                {
                    slot.x = px;
                    slot.y = py;
                    slot.z = prev->second.z;
                    kept = true;
                }
            }

            for (int pass = 0; !kept && pass < 3; ++pass)
            {
                float const widen = float(pass) * 6.0f;
                float const spacing = pass == 2 ? 1.0f : GROUND_SPACING;
                float best = 1.0e9f;
                OnyCand const* pick = nullptr;
                for (OnyCand const& cand : plan.cands)
                {
                    float const r = std::hypot(cand.x - ox, cand.y - oy);
                    if (r < rMin - widen * 0.5f || r > rMax + widen)
                        continue;
                    float const ang = std::atan2(cand.y - oy, cand.x - ox);
                    // Signed side: positive is the side the ideal point is on.
                    float rel = ang - plan.axis;
                    while (rel > ONY_PI) rel -= 2.0f * ONY_PI;
                    while (rel < -ONY_PI) rel += 2.0f * ONY_PI;
                    if (rel * side < 0.0f && pass < 2)
                        continue;
                    float const th = std::fabs(rel) / DEG;
                    if (th < thMin - widen || th > thMax + widen)
                        continue;
                    if (!groundSafe(cand.x, cand.y))
                        continue;
                    if (!SpacedFrom(takenGround, cand.x, cand.y, spacing))
                        continue;
                    float const d = std::hypot(cand.x - idealX, cand.y - idealY);
                    if (d < best)
                    {
                        best = d;
                        pick = &cand;
                    }
                }
                if (pick)
                {
                    slot.x = pick->x;
                    slot.y = pick->y;
                    slot.z = pick->z;
                    kept = true;
                    if (pass)
                        ++relaxed;
                }
            }
            if (!kept)
            {
                // Nowhere on the grid fits. The ideal point is still clear of both cones by
                // construction; the floor under it is the only thing not checked.
                slot.x = idealX;
                slot.y = idealY;
                slot.z = me->GetMap()->GetHeight(idealX, idealY, FLOOR_MAX_Z + 2.0f);
                if (slot.z < -100.0f)
                    slot.z = me->GetPositionZ();
                ++relaxed;
            }
            takenGround.push_back({ slot.x, slot.y });
            plan.slots[m.guid] = slot;
            continue;
        }

        // The air. Ranged and healers spread nine yards apart, in range of the point she hovers
        // at, and as far off the lane she would breathe down from there as the floor allows.
        XY const h = HOVER[hover & 7];
        bool const hunter = m.cls == CLASS_HUNTER;
        float const dMin = hunter ? 25.0f : 8.0f;
        float const dMax = hunter ? 50.0f : 44.0f;

        float fromX = m.player->GetPositionX();
        float fromY = m.player->GetPositionY();
        auto prev = previous.find(m.guid);
        if (prev != previous.end())
        {
            fromX = prev->second.x;
            fromY = prev->second.y;
        }

        auto airScore = [&](float x, float y) -> float
        {
            float const lane = LaneDist(hover, x, y);
            float const next = std::min(LaneDist(hover + 1, x, y), LaneDist(hover + 7, x, y));
            float const dh = std::hypot(x - h.x, y - h.y);
            float s = 10.0f * std::max(0.0f, PLAN_BREATH_CLEAR - lane);
            s += 0.5f * std::max(0.0f, 26.0f - next);
            s += 0.1f * std::fabs(dh - 32.0f);
            s += 0.25f * std::hypot(x - fromX, y - fromY);
            if (m.role == ROLE_HEALER)
            {
                float const camp = std::min(std::hypot(x - plan.campX[0], y - plan.campY[0]),
                                            std::hypot(x - plan.campX[1], y - plan.campY[1]));
                s += 0.3f * std::max(0.0f, camp - 32.0f);
            }
            return s;
        };

        bool placed = false;
        if (prev != previous.end() && prev->second.duty == DUTY_HER && plan.built &&
            (phase == ONY_PHASE_AIR || phase == ONY_PHASE_TAKEOFF))
        {
            float const px = prev->second.x;
            float const py = prev->second.y;
            float const dh = std::hypot(px - h.x, py - h.y);
            if (LaneDist(hover, px, py) >= PLAN_BREATH_CLEAR && dh >= dMin && dh <= dMax &&
                SpacedFrom(takenAir, px, py, AIR_SPACING))
            {
                slot.x = px;
                slot.y = py;
                slot.z = prev->second.z;
                placed = true;
            }
        }

        static float const spacings[3] = { AIR_SPACING, 7.0f, 5.0f };
        for (int pass = 0; !placed && pass < 3; ++pass)
        {
            float best = 1.0e9f;
            OnyCand const* pick = nullptr;
            for (OnyCand const& cand : plan.cands)
            {
                float const dh = std::hypot(cand.x - h.x, cand.y - h.y);
                if (dh < dMin || dh > dMax)
                    continue;
                if (!SpacedFrom(takenAir, cand.x, cand.y, spacings[pass]))
                    continue;
                float const s = airScore(cand.x, cand.y);
                if (s < best)
                {
                    best = s;
                    pick = &cand;
                }
            }
            if (pick)
            {
                slot.x = pick->x;
                slot.y = pick->y;
                slot.z = pick->z;
                placed = true;
                if (pass)
                    ++relaxed;
            }
        }
        if (!placed)
        {
            slot.x = m.player->GetPositionX();
            slot.y = m.player->GetPositionY();
            slot.z = m.player->GetPositionZ();
            ++relaxed;
        }
        if (LaneDist(hover, slot.x, slot.y) < PLAN_BREATH_CLEAR)
            ++exposed;
        takenAir.push_back({ slot.x, slot.y });
        plan.slots[m.guid] = slot;
    }

    plan.built = true;
    plan.builtMs = WorldTimer::getMSTime();
    ++plan.buildCount;

    if (IsCombatLogged())
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] onyxiaplan bot='%s' build=%u phase=%u hover=%d her=(%.1f %.1f) "
                 "axis=%.0f tank=(%.1f %.1f) camps=(%.1f %.1f)(%.1f %.1f) members=%u relaxed=%u "
                 "exposed=%u hp=%.0f",
                 me->GetName(), plan.buildCount, uint32(phase), hover, ox, oy, plan.axis / DEG,
                 plan.tx, plan.ty, plan.campX[0], plan.campY[0], plan.campX[1], plan.campY[1],
                 uint32(members.size()), relaxed, exposed, ony ? ony->GetHealthPercent() : 0.0f);
}

// The plan for this instance, brought up to date for the fight as it is now. Any bot may do the
// update; all of them read the same result.
OnyxiaPlan* PartyBotAI::OnyxiaCurrentPlan(Creature* ony, OnyxiaPhase phase)
{
    OnyxiaPlan& plan = g_onyPlans[me->GetInstanceId()];
    uint32 const now = WorldTimer::getMSTime();

    if (!plan.gridBuilt)
        OnyxiaBuildGrid(plan);
    if (!plan.gridBuilt)
        return nullptr;

    if (!plan.fightMs)
        plan.fightMs = now;

    Player* mt = GetGroupMainTank();

    switch (phase)
    {
        case ONY_PHASE_GROUND:
        case ONY_PHASE_GROUND3:
        {
            float const ox = ony->GetPositionX();
            float const oy = ony->GetPositionY();
            if (plan.built && plan.phase == phase)
            {
                // Redrawn only when she has really moved: a step after a knockback is not a reason
                // to move forty people.
                if (ony->IsMoving() || std::hypot(ox - plan.ox, oy - plan.oy) <= REPLAN_SHIFT)
                    return &plan;
                if (WorldTimer::getMSTimeDiff(plan.builtMs, now) < 1500)
                    return &plan;
                OnyxiaBuildPlan(plan, ony, phase, -1, ox, oy);
                return &plan;
            }

            if (phase == ONY_PHASE_GROUND && !plan.built)
            {
                // The pull. The raid goes to its spots once she is on the main tank, he is at his
                // anchor and she has stopped -- or once the pull has run long enough that waiting
                // is the bigger risk.
                XY const anchor = TankAnchorFor(SPAWN);
                bool const settled = mt && ony->GetVictim() == mt && !ony->IsMoving() &&
                                     std::hypot(mt->GetPositionX() - anchor.x,
                                                mt->GetPositionY() - anchor.y) <= 8.0f;
                if (!settled && WorldTimer::getMSTimeDiff(plan.fightMs, now) < SETTLE_TIMEOUT_MS)
                    return &plan;
            }
            if (phase == ONY_PHASE_GROUND3 && plan.phase == ONY_PHASE_LANDING && plan.built)
            {
                // Drawn already, on the way down, round the point she was landing on. Keep it
                // until she settles somewhere else.
                if (ony->IsMoving() || std::hypot(ox - plan.ox, oy - plan.oy) <= REPLAN_SHIFT)
                {
                    plan.phase = ONY_PHASE_GROUND3;
                    return &plan;
                }
            }
            OnyxiaBuildPlan(plan, ony, phase, -1, ox, oy);
            return &plan;
        }
        case ONY_PHASE_TAKEOFF:
        case ONY_PHASE_AIR:
        {
            int hover = FIRST_HOVER;
            if (phase == ONY_PHASE_AIR)
            {
                float dx = 0.0f, dy = 0.0f, dz = 0.0f;
                if (ony->IsMoving() && ony->GetMotionMaster()->GetDestination(dx, dy, dz))
                    hover = NearestHover(dx, dy);
                else
                    hover = NearestHover(ony->GetPositionX(), ony->GetPositionY());
            }
            if (plan.built && plan.hover == hover &&
                (plan.phase == ONY_PHASE_AIR || plan.phase == ONY_PHASE_TAKEOFF))
            {
                plan.phase = phase;
                return &plan;
            }
            OnyxiaBuildPlan(plan, ony, phase, hover, HOVER[hover].x, HOVER[hover].y);
            return &plan;
        }
        case ONY_PHASE_LANDING:
        {
            // The script lands her south if she is south of x -40, north otherwise.
            XY const land = ony->GetPositionX() < -40.0f ? LAND_SOUTH : LAND_NORTH;
            if (plan.built && plan.phase == ONY_PHASE_LANDING &&
                std::hypot(plan.ox - land.x, plan.oy - land.y) < 1.0f)
                return &plan;
            OnyxiaBuildPlan(plan, ony, phase, -1, land.x, land.y);
            return &plan;
        }
        default:
            return nullptr;
    }
}

void PartyBotAI::OnyxiaForgetPlan()
{
    std::lock_guard<std::mutex> lock(g_onyMutex);
    auto itr = g_onyPlans.find(me->GetInstanceId());
    if (itr == g_onyPlans.end())
        return;
    // The floor and the eggs stay; the fight does not.
    itr->second.built = false;
    itr->second.phase = ONY_PHASE_NONE;
    itr->second.slots.clear();
    itr->second.fightMs = 0;
    itr->second.buildCount = 0;
}

// ---------------------------------------------------------------------------------------------
// Moving
// ---------------------------------------------------------------------------------------------

bool PartyBotAI::OnyxiaSegmentSafe(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                                   float ax, float ay, float bx, float by) const
{
    bool const ground = phase == ONY_PHASE_GROUND || phase == ONY_PHASE_GROUND3;
    if (!ground)
        return true;
    float const len = std::hypot(bx - ax, by - ay);
    int const steps = std::max(1, int(len / 2.0f));
    for (int i = 1; i <= steps; ++i)
    {
        float const t = float(i) / float(steps);
        float const x = ax + (bx - ax) * t;
        float const y = ay + (by - ay) * t;
        if (InCones(ony->GetPositionX(), ony->GetPositionY(), ony->GetOrientation(), x, y, false))
            return false;
        if (NearEgg(plan, x, y, 10.5f))
            return false;
    }
    return true;
}

bool PartyBotAI::OnyxiaWalkTo(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                              float x, float y, float z, char const* why)
{
    // Already on the way there: leave the spline alone. Re-issuing it every tick is a bot that
    // never arrives.
    if (me->IsMoving() &&
        me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
    {
        float dx = 0.0f, dy = 0.0f, dz = 0.0f;
        if (me->GetMotionMaster()->GetDestination(dx, dy, dz))
        {
            if (std::hypot(dx - x, dy - y) < 1.5f)
                return true;
            if (m_onyxiaViaWaypoint && std::hypot(dx - m_onyxiaWayX, dy - m_onyxiaWayY) < 1.5f)
                return true;
        }
    }

    float tx = x, ty = y, tz = z;
    m_onyxiaViaWaypoint = false;

    // Round her, not through her. On the ground the straight line from the entrance to a flank
    // crosses the tail; a waypoint on the grid that makes both legs clean goes first.
    if (!OnyxiaSegmentSafe(plan, ony, phase, me->GetPositionX(), me->GetPositionY(), x, y))
    {
        float best = 1.0e9f;
        OnyCand const* pick = nullptr;
        for (OnyCand const& c : plan.cands)
        {
            float const cost = std::hypot(c.x - me->GetPositionX(), c.y - me->GetPositionY()) +
                               std::hypot(x - c.x, y - c.y);
            if (cost >= best)
                continue;
            if (InCones(ony->GetPositionX(), ony->GetPositionY(), ony->GetOrientation(), c.x, c.y, true))
                continue;
            if (!OnyxiaSegmentSafe(plan, ony, phase, me->GetPositionX(), me->GetPositionY(), c.x, c.y) ||
                !OnyxiaSegmentSafe(plan, ony, phase, c.x, c.y, x, y))
                continue;
            best = cost;
            pick = &c;
        }
        if (pick)
        {
            tx = pick->x;
            ty = pick->y;
            tz = pick->z;
            m_onyxiaViaWaypoint = true;
            m_onyxiaWayX = tx;
            m_onyxiaWayY = ty;
        }
    }

    if (me->IsNonMeleeSpellCasted(false))
        me->InterruptNonMeleeSpells(false);
    me->GetMotionMaster()->Clear(false, true);
    me->GetMotionMaster()->MovePoint(0, tx, ty, tz, MOVE_PATHFINDING | MOVE_RUN_MODE);
    NoteCombatMovement();

    if (IsCombatLogged())
    {
        uint32 const now = WorldTimer::getMSTime();
        if (WorldTimer::getMSTimeDiff(m_onyxiaMoveLogMs, now) >= 3000)
        {
            m_onyxiaMoveLogMs = now;
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] onyxiamove bot='%s' role=%s phase=%u %s to (%.1f %.1f)%s from "
                     "(%.1f %.1f), %.1fy",
                     me->GetName(), GetRoleName(m_role), uint32(phase), why, x, y,
                     m_onyxiaViaWaypoint ? " via a waypoint" : "", me->GetPositionX(),
                     me->GetPositionY(), std::hypot(x - me->GetPositionX(), y - me->GetPositionY()));
        }
    }
    return true;
}

void PartyBotAI::OnyxiaStand(Creature const* ony)
{
    MovementGeneratorType const gen = me->GetMotionMaster()->GetCurrentMovementGeneratorType();
    if (gen == POINT_MOTION_TYPE || gen == CHASE_MOTION_TYPE || gen == FOLLOW_MOTION_TYPE ||
        gen == DISTANCING_MOTION_TYPE)
    {
        me->GetMotionMaster()->Clear(false, true);
        me->GetMotionMaster()->MoveIdle();
    }
    if (!me->IsMoving() && ony && !me->IsNonMeleeSpellCasted(false) &&
        !me->HasInArc(ony, ONY_PI / 3.0f))
        me->SetFacingToObject(ony);
}

// Nearest floor point that is clear of whatever is about to land.
bool PartyBotAI::OnyxiaNearestClear(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                                    int breath, float& x, float& y, float& z) const
{
    float best = 1.0e9f;
    OnyCand const* pick = nullptr;
    bool const ground = phase == ONY_PHASE_GROUND || phase == ONY_PHASE_GROUND3;
    for (OnyCand const& c : plan.cands)
    {
        if (breath >= 0 && LaneDist(breath, c.x, c.y) < PLAN_BREATH_CLEAR)
            continue;
        if (ground)
        {
            if (InCones(ony->GetPositionX(), ony->GetPositionY(), ony->GetOrientation(), c.x, c.y, true))
                continue;
            if (phase == ONY_PHASE_GROUND3 &&
                NearWakingFissure(plan, ony->GetPositionX(), ony->GetPositionY(), c.x, c.y,
                                  PLAN_FISSURE_CLEAR))
                continue;
        }
        float const d = std::hypot(c.x - me->GetPositionX(), c.y - me->GetPositionY());
        if (d < best)
        {
            best = d;
            pick = &c;
        }
    }
    if (!pick)
        return false;
    x = pick->x;
    y = pick->y;
    z = pick->z;
    return true;
}

// ---------------------------------------------------------------------------------------------
// The fight
// ---------------------------------------------------------------------------------------------

Unit* PartyBotAI::OnyxiaPickWhelp(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                                  float campX, float campY, int breath) const
{
    std::list<Unit*> nearby;
    me->GetEnemyListInRadiusAround(me, 45.0f, nearby);

    bool const ground = phase == ONY_PHASE_GROUND || phase == ONY_PHASE_GROUND3;
    auto usable = [&](Unit* u) -> bool
    {
        if (!u || u->GetEntry() != ONY_WHELP || !u->IsAlive())
            return false;
        float const x = u->GetPositionX();
        float const y = u->GetPositionY();
        // Close enough to the camp to be this camp's, and not in the eggs: a whelp still in the
        // cave comes out to whoever it is after, and following it in hatches more.
        if (std::hypot(x - campX, y - campY) > 30.0f)
            return false;
        if (NearEgg(plan, x, y, 11.0f))
            return false;
        if (breath >= 0 && LaneDist(breath, x, y) < REACT_BREATH_CLEAR)
            return false;
        if (ground && InCones(ony->GetPositionX(), ony->GetPositionY(), ony->GetOrientation(), x, y, false))
            return false;
        return true;
    };

    // Keep the one already being killed. Switching every tick is a lap of the camp.
    Unit* current = me->GetVictim();
    if (current && usable(current))
        return current;

    Unit* best = nullptr;
    bool bestLoose = false;
    float bestDist = 1.0e9f;
    for (Unit* u : nearby)
    {
        if (!usable(u))
            continue;
        // A whelp on a healer or a caster beats one already on a tank.
        Unit* victim = u->GetVictim();
        Player* vp = victim ? victim->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        bool const loose = vp && GetEffectiveRole(vp) != ROLE_TANK && GetEffectiveRole(vp) != ROLE_MELEE_DPS;
        float const d = me->GetDistance(u);
        if (!best || (loose && !bestLoose) || (loose == bestLoose && d < bestDist))
        {
            best = u;
            bestLoose = loose;
            bestDist = d;
        }
    }
    return best;
}

void PartyBotAI::RefreshOnyxiaDamageHold()
{
    m_onyxiaHoldDamage = false;
    m_encounterPinned = false;

    Creature* ony = FindOnyxia();
    OnyxiaPhase const phase = OnyxiaPhaseOf(ony);
    if (phase == ONY_PHASE_NONE)
    {
        if (m_onyxiaPhase != ONY_PHASE_NONE)
        {
            m_onyxiaPhase = ONY_PHASE_NONE;
            if (!ony || !ony->IsInCombat())
                OnyxiaForgetPlan();
        }
        return;
    }
    m_onyxiaPhase = phase;

    // Everyone's feet belong to the plan, except a whelp hunter on a whelp, which is allowed the
    // ordinary chase. The chase is how melee stay on a small moving target.
    bool const onWhelp = me->GetVictim() && me->GetVictim()->GetEntry() == ONY_WHELP;
    m_encounterPinned = !(onWhelp && (m_onyxiaDuty == DUTY_WHELPS || phase == ONY_PHASE_GROUND3));
    if (me->GetVictim() && me->GetVictim()->GetEntry() == ONY_WARDER)
        m_encounterPinned = false;

    Player* mt = GetGroupMainTank();
    if (mt == me)
        return;

    bool hold = false;
    char const* why = "";
    switch (phase)
    {
        case ONY_PHASE_GROUND:
        case ONY_PHASE_GROUND3:
        {
            // The finish. Under ten percent nothing is worth holding for: a hold that outlives the
            // tank is how a raid stood still with her at one percent while she killed it.
            if (ony->GetHealthPercent() < 10.0f)
                break;
            if (m_role == ROLE_TANK && mt)
            {
                // A second tank on her threat is who Knock Away hands her to.
                hold = true;
                why = "off-tank stays off her";
                break;
            }
            // No tank alive, or the tank is nowhere near her: there is nobody for the hold to
            // wait on, so it would only ever end in a wipe. Kill her.
            if (!mt || !mt->IsAlive() || mt->GetDistance2d(ony) > 40.0f)
                break;
            if (ony->GetVictim() != mt)
            {
                hold = true;
                why = "she is not on the main tank";
                break;
            }
            float const tankThreat = ony->GetThreatManager().getThreat(mt);
            if (tankThreat < OPEN_THREAT)
            {
                hold = true;
                why = "the main tank has not built threat yet";
                break;
            }
            break;
        }
        case ONY_PHASE_LANDING:
            // Threat was reset when she started down. Whatever is done now decides who she
            // lands on.
            hold = true;
            why = "landing";
            break;
        case ONY_PHASE_AIR:
        case ONY_PHASE_TAKEOFF:
            if (m_role == ROLE_HEALER)
            {
                hold = true;
                why = "healer";
            }
            break;
        default:
            break;
    }

    m_onyxiaHoldDamage = hold;
    if (IsCombatLogged() && hold != m_onyxiaHoldLogged)
    {
        m_onyxiaHoldLogged = hold;
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[BotCombat] onyxiahold bot='%s' %s%s%s",
                 me->GetName(), hold ? "hold" : "attack", hold ? ": " : "", why);
    }

    if (!hold)
        return;

    Unit* victim = me->GetVictim();
    if (!victim || victim->GetEntry() != ONY_ENTRY)
        return;

    // White swings never ask the spell gate. Push the timer every tick so none lands until the
    // hold lifts. A whelp is not her.
    for (uint8 att = BASE_ATTACK; att < MAX_ATTACK; ++att)
        me->SetAttackTimer(WeaponAttackType(att), 2000);
}

// ---------------------------------------------------------------------------------------------
// Phase 3 whelps
// ---------------------------------------------------------------------------------------------

// In phase 3 a whelp comes out of a cave every few seconds, and the ones the off-tank does not
// meet go for whoever has healed or been feared nearest to them. Nothing turned on those: the
// whole raid stood on its spots hitting her while whelps ate the healers one at a time. So two
// mages take any pile of them with Frost Nova and Arcane Explosion, and for every whelp loose on
// a healer or a caster the two nearest damage dealers peel it. Every bot works out the same
// answer from the same positions, so nobody has to tell anyone.
static constexpr uint32 PEELERS_PER_WHELP = 2;
static constexpr float PEEL_RANGE = 30.0f;
static constexpr float AOE_PILE_RADIUS = 8.0f;

bool PartyBotAI::OnyxiaHandleLooseWhelps(OnyxiaPlan const& plan, Creature* ony, OnyxiaPhase phase, bool& bail)
{
    bail = false;
    if (phase != ONY_PHASE_GROUND3)
        return false;
    if (m_role != ROLE_MELEE_DPS && m_role != ROLE_RANGE_DPS)
        return false;
    Group* group = me->GetGroup();
    if (!group)
        return false;

    float const ox = ony->GetPositionX();
    float const oy = ony->GetPositionY();
    float const oo = ony->GetOrientation();
    auto safe = [&](float x, float y)
    {
        return !NearEgg(plan, x, y, 11.0f) && !InCones(ox, oy, oo, x, y, false);
    };

    // Finish a whelp already started on, wherever it has gone since, unless that is somewhere
    // nobody should follow.
    Unit* current = me->GetVictim();
    if (current && current->GetEntry() == ONY_WHELP && current->IsAlive() &&
        safe(current->GetPositionX(), current->GetPositionY()) &&
        me->GetDistance2d(current) < PEEL_RANGE + 10.0f)
    {
        m_encounterPinned = false;
        return true;
    }

    std::list<Unit*> nearby;
    me->GetEnemyListInRadiusAround(me, 45.0f, nearby);
    std::vector<Unit*> loose;
    for (Unit* u : nearby)
    {
        if (!u || u->GetEntry() != ONY_WHELP || !u->IsAlive())
            continue;
        Unit* v = u->GetVictim();
        Player* vp = v ? v->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        if (!vp)
            continue;
        uint8 const r = GetEffectiveRole(vp);
        // On a tank it is where it belongs. On a melee bot, that bot is already next to it and
        // is its own peeler.
        if ((r == ROLE_TANK || r == ROLE_MELEE_DPS) && vp != me)
            continue;
        if (!safe(u->GetPositionX(), u->GetPositionY()))
            continue;
        loose.push_back(u);
    }
    if (loose.empty())
        return false;

    // The members who answer: alive damage dealers fighting her from a spot. The two lowest
    // guid mages are the AoE.
    struct Responder { Player* p; bool aoe; };
    std::vector<Responder> responders;
    std::vector<Player*> mages;
    for (GroupReference* itr = group->GetFirstMember(); itr; itr = itr->next())
    {
        Player* p = itr->getSource();
        if (!p || !p->IsAlive() || p->GetMapId() != me->GetMapId() || !p->IsInWorld())
            continue;
        uint8 const r = GetEffectiveRole(p);
        if (r != ROLE_MELEE_DPS && r != ROLE_RANGE_DPS)
            continue;
        auto itr2 = plan.slots.find(p->GetGUIDLow());
        if (itr2 == plan.slots.end() || itr2->second.duty != DUTY_HER)
            continue;
        if (p->GetClass() == CLASS_MAGE)
            mages.push_back(p);
        responders.push_back({ p, false });
    }
    std::sort(mages.begin(), mages.end(),
              [](Player* a, Player* b) { return a->GetGUIDLow() < b->GetGUIDLow(); });
    if (mages.size() > 2)
        mages.resize(2);
    bool const iAmAoe = std::find(mages.begin(), mages.end(), me) != mages.end();

    if (iAmAoe && m_spells.mage.pArcaneExplosion)
    {
        // The biggest pile of loose whelps, by how many sit within a few yards of each one.
        Unit* centre = nullptr;
        uint32 bestCount = 0;
        for (Unit* a : loose)
        {
            uint32 n = 0;
            for (Unit* b : loose)
                if (a->GetDistance2d(b) <= AOE_PILE_RADIUS)
                    ++n;
            if (n > bestCount || (n == bestCount && centre && me->GetDistance2d(a) < me->GetDistance2d(centre)))
            {
                bestCount = n;
                centre = a;
            }
        }
        if (centre && bestCount >= 2 && me->GetDistance2d(centre) < PEEL_RANGE + 10.0f)
        {
            uint32 inReach = 0;
            for (Unit* u : loose)
                if (me->GetDistance(u) <= 9.0f)
                    ++inReach;
            if (inReach >= 2)
            {
                if (me->IsMoving())
                    OnyxiaStand(nullptr);
                bail = true;
                if (m_spells.mage.pFrostNova && CanTryToCastSpell(me, m_spells.mage.pFrostNova) &&
                    DoCastSpell(me, m_spells.mage.pFrostNova) == SPELL_CAST_OK)
                    return true;
                if (CanTryToCastSpell(me, m_spells.mage.pArcaneExplosion) &&
                    DoCastSpell(me, m_spells.mage.pArcaneExplosion) == SPELL_CAST_OK)
                {
                    if (IsCombatLogged())
                        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                                 "[BotCombat] onyxiawhelp bot='%s' aoe whelps=%u loose=%u",
                                 me->GetName(), inReach, uint32(loose.size()));
                    return true;
                }
                return true;
            }
            if (safe(me->GetPositionX(), me->GetPositionY()))
            {
                OnyxiaWalkTo(plan, ony, phase, centre->GetPositionX(), centre->GetPositionY(),
                             centre->GetPositionZ(), "to a pile of whelps");
                bail = true;
                return true;
            }
        }
    }

    // Peel: the first loose whelp, nearest first, for which I am one of its nearest answerers.
    std::sort(loose.begin(), loose.end(),
              [&](Unit* a, Unit* b) { return me->GetDistance2d(a) < me->GetDistance2d(b); });
    for (Unit* whelp : loose)
    {
        float const mine = me->GetDistance2d(whelp);
        if (mine > PEEL_RANGE)
            break;
        uint32 closer = 0;
        for (Responder const& r : responders)
        {
            if (r.p == me)
                continue;
            bool const isAoeMage = std::find(mages.begin(), mages.end(), r.p) != mages.end();
            if (isAoeMage && m_spells.mage.pArcaneExplosion)
                continue;
            if (r.p->GetDistance2d(whelp) < mine)
                ++closer;
        }
        if (closer >= PEELERS_PER_WHELP && whelp->GetVictim() != me)
            continue;

        m_encounterPinned = false;
        if (me->GetVictim() != whelp)
        {
            AttackStart(whelp);
            if (IsCombatLogged())
            {
                Unit* v = whelp->GetVictim();
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] onyxiawhelp bot='%s' role=%s peel on '%s' dist=%.1f loose=%u",
                         me->GetName(), GetRoleName(m_role), v ? v->GetName() : "-", mine,
                         uint32(loose.size()));
            }
        }
        return true;
    }
    return false;
}

bool PartyBotAI::OnyxiaOwnsFeet(Unit const* victim) const
{
    if (!victim || m_onyxiaPhase == ONY_PHASE_NONE)
        return false;
    // The plan places everyone. The one ordinary chase left is a whelp hunter on its whelp.
    if (victim->GetEntry() == ONY_WHELP &&
        (m_onyxiaDuty == DUTY_WHELPS || m_onyxiaPhase == ONY_PHASE_GROUND3))
        return false;
    if (victim->GetEntry() == ONY_WARDER)
        return false;
    return true;
}

bool PartyBotAI::TryOnyxiaFireProtection()
{
    Creature* ony = FindOnyxia();
    if (!ony || !me->IsInCombat() || OnyxiaPhaseOf(ony) == ONY_PHASE_NONE)
        return false;

    // The absorb lasts until it is used up, so it goes on at the pull and again whenever it has
    // been spent and the potion timer is back. It shares that timer with healing potions: a bot
    // already in health-potion range drinks that instead.
    // Fire Ward first, for a mage: free, instant, and back every thirty seconds, so it is up for
    // nearly every fireball, deep breath and flame breath that reaches one. It sits alongside the
    // potion's absorb rather than in place of it; the ward soaks first.
    OnyxiaPhase const phase = OnyxiaPhaseOf(ony);
    if (me->GetClass() == CLASS_MAGE && m_spells.mage.pFireWard &&
        phase != ONY_PHASE_GROUND && !me->HasAura(m_spells.mage.pFireWard->Id) &&
        !me->IsNonMeleeSpellCasted(false) &&
        CanTryToCastSpell(me, m_spells.mage.pFireWard) &&
        DoCastSpell(me, m_spells.mage.pFireWard) == SPELL_CAST_OK)
    {
        if (IsCombatLogged())
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[BotCombat] fireward bot='%s' phase=%u hp=%.0f",
                     me->GetName(), uint32(phase), me->GetHealthPercent());
        return true;
    }

    if (me->HasAura(BOT_SPELL_GREATER_FIRE_PROTECTION))
        return false;
    if (me->GetHealthPercent() < CB_POTION_HEALTH_PERCENT)
        return false;
    return TryUseFireProtectionPotion();
}

bool PartyBotAI::UpdateOnyxiaFight()
{
    Creature* ony = FindOnyxia();
    OnyxiaPhase const phase = OnyxiaPhaseOf(ony);
    if (phase == ONY_PHASE_NONE)
        return false;

    if (!me->IsAlive() || me->IsTaxiFlying() ||
        me->HasUnitState(UNIT_STATE_CAN_NOT_REACT_OR_LOST_CONTROL))
        return false;

    // A warder that walked into the fight is killed by the ordinary rules first.
    if (me->GetVictim() && me->GetVictim()->GetEntry() == ONY_WARDER)
        return false;

    std::lock_guard<std::mutex> lock(g_onyMutex);
    OnyxiaPlan* plan = OnyxiaCurrentPlan(ony, phase);
    if (!plan)
        return false;

    Player* mt = GetGroupMainTank();
    bool const isMainTank = mt == me;
    bool const ground = phase == ONY_PHASE_GROUND || phase == ONY_PHASE_GROUND3;
    float const ox = ony->GetPositionX();
    float const oy = ony->GetPositionY();

    OnySlot slot;
    bool haveSlot = false;
    if (plan->built)
    {
        auto itr = plan->slots.find(me->GetGUIDLow());
        if (itr != plan->slots.end())
        {
            slot = itr->second;
            haveSlot = true;
        }
        else if (WorldTimer::getMSTimeDiff(plan->builtMs, WorldTimer::getMSTime()) > 1000)
        {
            // Joined after the plan was drawn, or came back from the dead. Draw it again.
            OnyxiaBuildPlan(*plan, ony, phase, plan->hover, plan->ox, plan->oy);
            auto again = plan->slots.find(me->GetGUIDLow());
            if (again != plan->slots.end())
            {
                slot = again->second;
                haveSlot = true;
            }
        }
    }
    m_onyxiaDuty = haveSlot ? slot.duty : (isMainTank ? DUTY_TANK : DUTY_HER);

    // The main tank. He does not bail: Sunder has to keep going while he walks.
    if (isMainTank)
    {
        if (IsPulling())
            EndPull();

        if (ground || phase == ONY_PHASE_LANDING)
        {
            XY anchor = TankAnchorFor({ ox, oy });
            float az = me->GetPositionZ();
            if (plan->built && (plan->phase == phase || plan->phase == ONY_PHASE_LANDING))
            {
                anchor = { plan->tx, plan->ty };
                az = plan->tz;
            }
            else if (phase == ONY_PHASE_GROUND)
            {
                anchor = TankAnchorFor(SPAWN);
            }

            if (ground)
            {
                if (me->GetVictim() != ony)
                    AttackStart(ony);
                if (ony->GetVictim() != me && m_role == ROLE_TANK &&
                    me->GetClass() == CLASS_WARRIOR && m_spells.warrior.pTaunt &&
                    CanTryToCastSpell(ony, m_spells.warrior.pTaunt))
                    DoCastSpell(ony, m_spells.warrior.pTaunt);
            }

            // Back to the anchor when he is out of her reach, or when she is facing far enough
            // off the line that her front would reach a flank. A knockback that leaves him in
            // reach and in front is not worth a walk.
            float const toAnchor = std::hypot(me->GetPositionX() - anchor.x, me->GetPositionY() - anchor.y);
            float const axis = std::atan2(anchor.y - oy, anchor.x - ox);
            bool const offLine = AngleDiff(std::atan2(me->GetPositionY() - oy, me->GetPositionX() - ox), axis) >
                                 18.0f * DEG;
            bool const outOfReach = ground && !ony->CanReachWithMeleeAutoAttack(me);
            bool const needWalk = phase == ONY_PHASE_LANDING ? toAnchor > ARRIVE
                                                             : toAnchor > 3.0f && (offLine || outOfReach);
            if (needWalk)
                OnyxiaWalkTo(*plan, ony, phase, anchor.x, anchor.y, az, "main tank to the anchor");
            else if (me->IsMoving() &&
                     me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE &&
                     toAnchor <= ARRIVE)
                OnyxiaStand(ony);
            else if (!me->IsMoving() && ground && !me->HasInArc(ony, ONY_PI / 3.0f))
                me->SetFacingToObject(ony);
            return false;
        }
        // In the air the main tank takes whelps like everyone else with a weapon.
    }

    // Deep Breath. Out of the lane before the inhale ends, whatever else was going on.
    int const breath = OnyxiaActiveBreath(ony);
    if (breath >= 0)
    {
        if (LaneDist(breath, me->GetPositionX(), me->GetPositionY()) < REACT_BREATH_CLEAR)
        {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (OnyxiaNearestClear(*plan, ony, phase, breath, x, y, z))
            {
                if (!me->HasAura(BOT_SPELL_GREATER_FIRE_PROTECTION))
                    TryUseFireProtectionPotion();
                return OnyxiaWalkTo(*plan, ony, phase, x, y, z, "out of the deep breath");
            }
        }
    }

    // On the ground: she is on me and I am not the tank. Go stand with him, so whatever she
    // breathes goes where he is pointing it, and let his taunt take her back.
    if (ground && !isMainTank && ony->GetVictim() == me && mt && mt->IsAlive())
        return OnyxiaWalkTo(*plan, ony, phase, mt->GetPositionX(), mt->GetPositionY(),
                            mt->GetPositionZ(), "to the main tank, she is on me");

    // On the ground: standing in the front, the tail, or on a fissure she is about to wake.
    if (ground && !isMainTank)
    {
        float const px = me->GetPositionX();
        float const py = me->GetPositionY();
        bool danger = InCones(ox, oy, ony->GetOrientation(), px, py, false);
        if (!danger && phase == ONY_PHASE_GROUND3)
            danger = NearWakingFissure(*plan, ox, oy, px, py, REACT_FISSURE_CLEAR);
        if (danger)
        {
            if (haveSlot && !InCones(ox, oy, ony->GetOrientation(), slot.x, slot.y, false))
                return OnyxiaWalkTo(*plan, ony, phase, slot.x, slot.y, slot.z, "out of danger to the spot");
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (OnyxiaNearestClear(*plan, ony, phase, -1, x, y, z))
                return OnyxiaWalkTo(*plan, ony, phase, x, y, z, "out of danger");
        }
    }

    // No plan yet: the pull. Nobody walks in until she is settled on the tank.
    if (!haveSlot)
    {
        OnyxiaStand(nullptr);
        return false;
    }

    // Peelers return to the ordinary rotation on their whelp; the AoE mage keeps the tick.
    bool whelpBail = false;
    if (slot.duty == DUTY_HER && OnyxiaHandleLooseWhelps(*plan, ony, phase, whelpBail))
        return whelpBail;

    // Whelp duty: kill whelps near the camp, stand in it when there are none.
    if (slot.duty == DUTY_WHELPS)
    {
        float const campX = plan->campX[slot.camp];
        float const campY = plan->campY[slot.camp];
        Unit* whelp = OnyxiaPickWhelp(*plan, ony, phase, campX, campY, breath);
        if (whelp)
        {
            if (me->GetVictim() != whelp)
            {
                m_encounterPinned = false;
                AttackStart(whelp);
            }
            // The ordinary chase from here.
            return false;
        }
        if (me->GetVictim() && me->GetVictim()->GetEntry() == ONY_WHELP)
        {
            // Its whelp has left the camp or gone into the eggs. Let it go.
            me->AttackStop(true);
        }
        if (std::hypot(me->GetPositionX() - slot.x, me->GetPositionY() - slot.y) > 3.0f)
            return OnyxiaWalkTo(*plan, ony, phase, slot.x, slot.y, slot.z, "to the whelp camp");
        OnyxiaStand(nullptr);
        return false;
    }

    // Fighting her (or healing) from the spot.
    if (m_role != ROLE_HEALER && me->GetVictim() != ony && phase != ONY_PHASE_LANDING &&
        !(m_role == ROLE_TANK && ground))
        AttackStart(ony);

    float const away = std::hypot(me->GetPositionX() - slot.x, me->GetPositionY() - slot.y);
    if (away > ARRIVE)
        return OnyxiaWalkTo(*plan, ony, phase, slot.x, slot.y, slot.z, "to the spot");

    OnyxiaStand(ony);

    if (IsCombatLogged())
    {
        uint32 const now = WorldTimer::getMSTime();
        if (WorldTimer::getMSTimeDiff(m_onyxiaMoveLogMs, now) >= 15000)
        {
            m_onyxiaMoveLogMs = now;
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] onyxiaspot bot='%s' role=%s phase=%u at (%.1f %.1f) her=%.1fy "
                     "lane=%.1f reach=%u hold=%u",
                     me->GetName(), GetRoleName(m_role), uint32(phase), me->GetPositionX(),
                     me->GetPositionY(), me->GetDistance2d(ony),
                     plan->hover >= 0 ? LaneDist(plan->hover, me->GetPositionX(), me->GetPositionY()) : -1.0f,
                     uint32(ony->CanReachWithMeleeAutoAttack(me)), uint32(m_onyxiaHoldDamage));
        }
    }
    return false;
}
