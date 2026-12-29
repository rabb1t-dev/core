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
#include "Maps/PathFinder.h"
#include "MotionMaster.h"
#include "Spell.h"
#include "World.h"
#include <algorithm>
#include "Database/DBCStores.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"

#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <tuple>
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
constexpr uint32 ONY_BURNING = 20019; // Engulfing Flames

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
// Engulfing Flames reaches 5 yards; the farthest hit measured was 4.9.
constexpr float BURN_CLEAR = 6.5f;
constexpr float BURN_SPACING = 8.5f;  // on the circle, before each spot is snapped to the grid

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
// Phase 3 is fought where she lands in the north, whichever side she lands on. Landing in the
// south she is left at about (-43, -214) when she touches down, and the raid that fought her there
// on 2026-12-29 did 3,100 damage a second against 4,500 to 5,000 in the north: the casters' spots
// beside her there cannot see her over the ground (184 refusals for sight, none in three fights in
// the north), and the melee's are at the mouths of the whelp caves. Both Classic Era kills measured
// have her at the north wall in phase 3 as in phase 1.
XY const P3_SPOT     = LAND_NORTH;
XY const P3_WALL     = {  28.0f,    -207.0f };
XY const SOUTH_STOP  = { -43.0f,    -214.2f };
// Near enough to the spot that the raid is placed round where she really is.
constexpr float P3_SETTLED = 16.0f;
// How long she may take to get there before the raid fights her where she stands.
constexpr uint32 P3_DRAG_TIMEOUT_MS = 20000;
// Below this in the air the main tank leaves the whelps for the place he picks her up.
constexpr float P3_TANK_READY_PCT = 43.0f;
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

// Phase 3's tank anchor: always toward the north wall, so she never turns to face the south, where
// the raid walks past her.
XY P3TankAnchorFor(XY o)
{
    float const dx = P3_WALL.x - o.x;
    float const dy = P3_WALL.y - o.y;
    float const len = std::max(1.0f, std::hypot(dx, dy));
    return { o.x + dx / len * TANK_STANDOFF, o.y + dy / len * TANK_STANDOFF };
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
    uint32 dragMs = 0;            // phase 3: when she was first seen away from P3_SPOT
    bool dragging = false;        // phase 3: she is still on her way to P3_SPOT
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

// The anchor, brought in toward her until it and four yards past it are floor. On 2026-12-29 a fear
// left her at (24.7, -204.1) and nineteen yards past that is inside the north wall, at (43, -200).
// The main tank walked at it, she could not reach him, and a creature whose target is out of reach
// for three seconds takes no damage and heals: 31 percent to 65, and the raid wiped.
XY OnFloorFrom(Map* map, XY o, XY anchor)
{
    float const len = std::hypot(anchor.x - o.x, anchor.y - o.y);
    if (len < 1.0f)
        return anchor;
    float const ux = (anchor.x - o.x) / len;
    float const uy = (anchor.y - o.y) / len;
    auto floor = [&](float d)
    {
        float const z = map->GetHeight(o.x + ux * d, o.y + uy * d, FLOOR_MAX_Z + 2.0f);
        return z >= FLOOR_MIN_Z && z <= FLOOR_MAX_Z;
    };
    for (float d = len; d >= 4.0f; d -= 1.0f)
        if (floor(d) && floor(d + 4.0f))
            return { o.x + ux * d, o.y + uy * d };
    return anchor;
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
    XY const anchor = OnFloorFrom(me->GetMap(), { ox, oy },
                                  fissures ? P3TankAnchorFor({ ox, oy }) : TankAnchorFor({ ox, oy }));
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
        // No melee damage dealer is posted at a cave in phase 3. Four were, and with a whelp every
        // ten seconds they stood there: 25 damage a second each on her, against 300 in phase 1.
        // They fight her, and the nearest two leave her for a loose whelp and come back. See
        // OnyxiaHandleLooseWhelps.
        bool const whelps = (!ground && melee) ||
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
            float ox = ony->GetPositionX();
            float oy = ony->GetPositionY();
            if (phase == ONY_PHASE_GROUND3)
            {
                // Until she is there, the raid is placed round the spot she is being taken to. That
                // is after a landing in the south, and after a fear or a knockback sends the main
                // tank off and she goes after him.
                bool const away = std::hypot(ox - P3_SPOT.x, oy - P3_SPOT.y) > P3_SETTLED;
                if (!away)
                    plan.dragMs = 0;
                else if (!plan.dragMs)
                    plan.dragMs = now ? now : 1;
                bool const dragging = away && WorldTimer::getMSTimeDiff(plan.dragMs, now) < P3_DRAG_TIMEOUT_MS;
                if (dragging != plan.dragging && IsCombatLogged())
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] onyxiadrag bot='%s' %s her=(%.1f %.1f) hp=%.0f",
                             me->GetName(), dragging ? "start" : away ? "gave up" : "there", ox, oy,
                             ony->GetHealthPercent());
                plan.dragging = dragging;
                if (plan.dragging)
                {
                    ox = P3_SPOT.x;
                    oy = P3_SPOT.y;
                }
            }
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
            // The script lands her south if she is south of x -40, north otherwise. The raid goes to
            // the north either way; the main tank meets her where she comes down.
            if (!plan.built || plan.phase != ONY_PHASE_LANDING)
            {
                plan.dragMs = 0;
                plan.dragging = std::hypot(ony->GetPositionX() - LAND_SOUTH.x,
                                           ony->GetPositionY() - LAND_SOUTH.y) <
                                std::hypot(ony->GetPositionX() - LAND_NORTH.x,
                                           ony->GetPositionY() - LAND_NORTH.y);
                OnyxiaBuildPlan(plan, ony, phase, -1, P3_SPOT.x, P3_SPOT.y);
            }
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
    itr->second.dragMs = 0;
    itr->second.dragging = false;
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
    m_encounterPinned = !(onWhelp && (m_onyxiaDuty == DUTY_WHELPS ||
                                      (phase == ONY_PHASE_GROUND3 && m_role != ROLE_RANGE_DPS)));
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
// a healer or a caster the two nearest melee peel it; a caster turns on one, from its own spot, only
// when there are not two melee in reach of it. Every bot works out the same answer from the same
// positions, so nobody has to tell anyone.
//
// On 2026-12-29 this cost most of phase 3. The group's focus put every peeler back on her the next
// tick, so they ran between the two and hit neither (KeepsOnyxiaWhelp is the answer to that), and
// the two mages stood beside every pair of whelps doing nothing at all, because an area spell that
// near her is refused.
static constexpr uint32 PEELERS_PER_WHELP = 2;
static constexpr uint32 AOE_PILE_MIN = 4;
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
        me->GetDistance2d(current) < (m_role == ROLE_RANGE_DPS ? PEEL_RANGE : PEEL_RANGE + 10.0f))
    {
        m_onyxiaPeel = current->GetObjectGuid();
        if (m_role != ROLE_RANGE_DPS)
            m_encounterPinned = false;
        return true;
    }
    m_onyxiaPeel.Clear();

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

    if (iAmAoe && m_spells.mage.pArcaneExplosion &&
        me->GetPower(POWER_MANA) >= Spell::CalculatePowerCost(m_spells.mage.pArcaneExplosion, me))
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
        if (centre && bestCount >= AOE_PILE_MIN && me->GetDistance2d(centre) < PEEL_RANGE + 10.0f &&
            !OnyxiaAreaWouldHitHer(centre, m_spells.mage.pArcaneExplosion))
        {
            uint32 inReach = 0;
            for (Unit* u : loose)
                if (me->GetDistance(u) <= 9.0f)
                    ++inReach;
            if (inReach >= 2 && !OnyxiaAreaWouldHitHer(me, m_spells.mage.pArcaneExplosion))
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

    // A caster knocked or feared off its spot goes back before it does anything about a whelp.
    if (m_role == ROLE_RANGE_DPS)
    {
        auto const mySlot = plan.slots.find(me->GetGUIDLow());
        if (mySlot != plan.slots.end() &&
            std::hypot(me->GetPositionX() - mySlot->second.x, me->GetPositionY() - mySlot->second.y) > 4.0f)
            return false;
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
            float const theirs = r.p->GetDistance2d(whelp);
            bool const theyMelee = GetEffectiveRole(r.p) == ROLE_MELEE_DPS;
            // Any melee in reach comes before a caster; between two of a kind, the nearer.
            bool const ahead = theyMelee == (m_role == ROLE_MELEE_DPS) ? theirs < mine
                                                                       : theyMelee && theirs <= PEEL_RANGE;
            if (ahead)
                ++closer;
        }
        if (closer >= PEELERS_PER_WHELP && (m_role != ROLE_MELEE_DPS || whelp->GetVictim() != me))
            continue;
        if (m_role == ROLE_RANGE_DPS && !me->IsWithinLOSInMap(whelp))
            continue;

        m_onyxiaPeel = whelp->GetObjectGuid();
        if (m_role != ROLE_RANGE_DPS)
            m_encounterPinned = false;
        if (me->GetVictim() != whelp)
        {
            if (m_role == ROLE_RANGE_DPS)
                me->Attack(whelp, false);
            else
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

// The whelp this bot has turned on in phase 3, which the group's focus on her must not take it off.
bool PartyBotAI::KeepsOnyxiaWhelp(Unit const* victim) const
{
    if (m_onyxiaPhase != ONY_PHASE_GROUND3 || !victim || !victim->IsAlive() || victim->GetEntry() != ONY_WHELP)
        return false;
    return m_onyxiaDuty == DUTY_WHELPS || victim->GetObjectGuid() == m_onyxiaPeel;
}

// A damage over time spell on her just before she lands is threat after her threat is wiped, and
// nobody can taunt her: on 2026-12-29 one warlock's held her for eighteen seconds.
bool PartyBotAI::OnyxiaDotOutlastsLanding(Unit const* target, SpellEntry const* spell) const
{
    if (!target || target->GetEntry() != ONY_ENTRY || !spell || spell->IsChanneledSpell())
        return false;
    if (target->GetHealthPercent() >= 45.0f || !OnyxiaIsAirborne(target->ToCreature()))
        return false;
    return spell->HasAura(SPELL_AURA_PERIODIC_DAMAGE) || spell->HasAura(SPELL_AURA_PERIODIC_LEECH);
}

bool PartyBotAI::OnyxiaOwnsFeet(Unit const* victim) const
{
    if (!victim || m_onyxiaPhase == ONY_PHASE_NONE)
        return false;
    // The plan places everyone. The one ordinary chase left is a whelp hunter on its whelp.
    if (victim->GetEntry() == ONY_WHELP &&
        (m_onyxiaDuty == DUTY_WHELPS ||
         (m_onyxiaPhase == ONY_PHASE_GROUND3 && m_role != ROLE_RANGE_DPS)))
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

            // Phase 3, and she is not where the raid is placed for. Not on him: stand on the side of
            // her nearest the north wall and hit her until she is (she cannot be taunted). On him: walk
            // through the spot to the far side of it, and she follows until she is on it.
            bool drag = false;
            if (plan->dragging && phase != ONY_PHASE_GROUND)
            {
                bool const flying = phase == ONY_PHASE_LANDING;
                XY const her = flying ? SOUTH_STOP : XY{ ox, oy };
                XY to = OnFloorFrom(me->GetMap(), her, P3TankAnchorFor(her));
                if (!flying && ony->GetVictim() == me &&
                    ony->GetThreatManager().getThreat(me) >= OPEN_THREAT)
                {
                    float const len = std::max(1.0f, std::hypot(P3_SPOT.x - ox, P3_SPOT.y - oy));
                    XY const past = { P3_SPOT.x + (P3_SPOT.x - ox) / len * TANK_STANDOFF,
                                      P3_SPOT.y + (P3_SPOT.y - oy) / len * TANK_STANDOFF };
                    to = OnFloorFrom(me->GetMap(), P3_SPOT, past);
                    drag = true;
                }
                anchor = to;
                float const z = me->GetMap()->GetHeight(to.x, to.y, FLOOR_MAX_Z + 2.0f);
                az = z > -100.0f ? z : me->GetPositionZ();
            }

            // Back to the anchor when he is out of her reach, or when she is facing far enough
            // off the line that her front would reach a flank. A knockback that leaves him in
            // reach and in front is not worth a walk.
            float const toAnchor = std::hypot(me->GetPositionX() - anchor.x, me->GetPositionY() - anchor.y);
            float const axis = std::atan2(anchor.y - oy, anchor.x - ox);
            bool const offLine = AngleDiff(std::atan2(me->GetPositionY() - oy, me->GetPositionX() - ox), axis) >
                                 18.0f * DEG;
            bool const outOfReach = ground && !ony->CanReachWithMeleeAutoAttack(me);
            bool const needWalk = phase == ONY_PHASE_LANDING || drag
                                      ? toAnchor > ARRIVE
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
        // In the air the main tank takes whelps like everyone else with a weapon, until she is about
        // to come down. Landing wipes her threat, so whoever hits her first has her: on 2026-12-29 he
        // was still sixty yards off at a whelp camp and a warlock held her for eighteen seconds.
        if (phase == ONY_PHASE_AIR && ony->GetHealthPercent() < P3_TANK_READY_PCT &&
            OnyxiaActiveBreath(ony) < 0)
        {
            m_onyxiaDuty = DUTY_TANK;
            float hx = ox, hy = oy, hz = 0.0f;
            if (ony->IsMoving())
                ony->GetMotionMaster()->GetDestination(hx, hy, hz);
            XY const her = hx < -40.0f ? SOUTH_STOP : P3_SPOT;
            XY const to = OnFloorFrom(me->GetMap(), her, P3TankAnchorFor(her));
            float const z = me->GetMap()->GetHeight(to.x, to.y, FLOOR_MAX_Z + 2.0f);
            if (std::hypot(me->GetPositionX() - to.x, me->GetPositionY() - to.y) > ARRIVE)
                OnyxiaWalkTo(*plan, ony, phase, to.x, to.y, z > -100.0f ? z : me->GetPositionZ(),
                             "main tank to where she lands");
            else
                OnyxiaStand(ony);
            return false;
        }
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

    // On fire. This server's Fireball also sets who it hits alight (Engulfing Flames), and a burning
    // player burns everybody within five yards for 250 a second for six seconds. Eight melee hit
    // together at a whelp camp on 2026-12-29 burned each other for 2,000 a second each, and it killed
    // four in each fight. The ones alight walk apart, each its own way out from the middle of them.
    if (phase == ONY_PHASE_AIR && breath < 0 && me->HasAura(ONY_BURNING))
    {
        float cx = 0.0f, cy = 0.0f;
        uint32 burning = 0, mine = 0;
        bool crowded = false;
        for (GroupReference* itr = me->GetGroup() ? me->GetGroup()->GetFirstMember() : nullptr; itr; itr = itr->next())
        {
            Player* p = itr->getSource();
            if (!p || !p->IsAlive() || p->GetMap() != me->GetMap() || me->GetDistance2d(p) > 20.0f)
                continue;
            float const d = std::hypot(p->GetPositionX() - me->GetPositionX(),
                                       p->GetPositionY() - me->GetPositionY());
            if (p != me && d < BURN_CLEAR)
                crowded = true;
            if (!p->HasAura(ONY_BURNING))
                continue;
            cx += p->GetPositionX();
            cy += p->GetPositionY();
            ++burning;
            if (p->GetGUIDLow() < me->GetGUIDLow())
                ++mine;
        }
        if (crowded && burning)
        {
            cx /= float(burning);
            cy /= float(burning);
            float const angle = 2.0f * ONY_PI * float(mine) / float(burning);
            // Far enough out that neighbours on the circle are clear of each other too.
            float const r = burning < 2 ? BURN_CLEAR
                                        : std::max(BURN_CLEAR, 0.5f * BURN_SPACING / std::sin(ONY_PI / float(burning)));
            float const wx = cx + r * std::cos(angle);
            float const wy = cy + r * std::sin(angle);
            OnyCand const* pick = nullptr;
            float best = 1.0e9f;
            for (OnyCand const& c : plan->cands)
            {
                float const d = std::hypot(c.x - wx, c.y - wy);
                if (d < best)
                {
                    best = d;
                    pick = &c;
                }
            }
            if (pick && best < 6.0f &&
                std::hypot(pick->x - me->GetPositionX(), pick->y - me->GetPositionY()) > ARRIVE)
                return OnyxiaWalkTo(*plan, ony, phase, pick->x, pick->y, pick->z, "on fire, away from the others");
        }
        // Whelps would lead him straight back into the others. Stand until it has burned out.
        if (slot.duty == DUTY_WHELPS)
        {
            OnyxiaStand(nullptr);
            return true;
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

    // While she is being walked to her spot the spot's sides can be in front of her. Wait clear.
    float const away = std::hypot(me->GetPositionX() - slot.x, me->GetPositionY() - slot.y);
    bool const spotInCone = phase == ONY_PHASE_GROUND3 && plan->dragging && !isMainTank &&
                            InCones(ox, oy, ony->GetOrientation(), slot.x, slot.y, false);
    if (away > ARRIVE && !spotInCone)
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

// ---------------------------------------------------------------------------------------------
// Bosses fought from a fixed plan (DungeonBossFormation). Ragnaros is the one.
//
// He never moves, so the whole fight is where people stand, and the opening gives no time to
// work that out: the raid talks to Majordomo, Ragnaros is summoned 28 seconds later immune and
// unselectable, kills Majordomo at 76, and turns on the zone about ten seconds after that. So
// the plan is taken up as soon as he is in the room (or earlier, by .raidguild start ragnaros),
// every bot walks to its spot and waits there, and the main tank is in his reach the moment he
// can be hit.
//
// Melee and tanks stand on an arc 20.3 yards from his centre: inside his 22.8 yard melee reach,
// outside the 18 yard Wrath of Ragnaros, so the knockback hits nobody and the only thing it still
// does is wipe his threat -- which the main tank answers with Taunt and everybody else answers by
// waiting (HoldsForTankAfterThreatWipe). Mana users stand on spread spots so Intense Heat catches
// few of them, and walk back to their spot when it throws them. While he is under the lava the
// Sons of Flame are fought the ordinary way, piled on the main tank, who waits on his spot.
// ---------------------------------------------------------------------------------------------

static constexpr float FORM_ARRIVE = 2.5f;          // close enough to a ranged or healer spot
static constexpr float FORM_MELEE_SLOT_SLACK = 4.0f; // how far along the arc a melee bot may drift
static constexpr float FORM_RANGED_SLACK = 6.0f;     // how far a ranged bot or healer may drift in the fight
static constexpr float FORM_SCAN = 150.0f;          // the boss is "in the room" inside this
static constexpr float FORM_ORDER_RANGE = 250.0f;   // an order is obeyed from this far from his spot
static constexpr uint32 FORM_SCAN_MS = 1000;
static constexpr uint32 FORM_SON_ENTRY = 12143;     // Son of Flame

Creature* PartyBotAI::FindFormationBoss(DungeonBossFormation const*& pFormation) const
{
    pFormation = nullptr;
    // Without an order, the plan is taken up only once he is fighting, and not at all after
    // "start off". It used to be taken up whenever he was in the room: after a wipe he stays up,
    // so the bots walked back to their spots on every rez and no command could stop them.
    DungeonBossFormation const* f = m_formationOrder;
    bool const automatic = !f || f->mapId != me->GetMapId();
    if (automatic)
    {
        if (m_formationOff)
            return nullptr;
        f = GetBossFormation(me->GetMapId(), 11502);
    }
    if (!f || f->mapId != me->GetMapId())
        return nullptr;

    Creature* pBoss = nullptr;
    if (!m_formationBossGuid.IsEmpty())
        pBoss = me->GetMap()->GetCreature(m_formationBossGuid);
    if (!pBoss || !pBoss->IsAlive() || !pBoss->IsInWorld())
    {
        pBoss = nullptr;
        uint32 const now = WorldTimer::getMSTime();
        if (!m_formationScanMs || WorldTimer::getMSTimeDiff(m_formationScanMs, now) >= FORM_SCAN_MS)
        {
            m_formationScanMs = now ? now : 1;
            pBoss = me->FindNearestCreature(f->bossEntry, FORM_SCAN, true);
            m_formationBossGuid = pBoss ? pBoss->GetObjectGuid() : ObjectGuid();
        }
    }

    float const fromSpot = me->GetDistance2d(f->bossX, f->bossY);
    if (pBoss)
    {
        if (me->GetDistance2d(pBoss) > FORM_SCAN)
            return nullptr;
        bool const fighting = pBoss->IsInCombat() && !pBoss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER);
        if (automatic && !fighting)
            return nullptr;
        if (fighting)
            m_formationSawFight = true;
        pFormation = f;
        return pBoss;
    }

    // Not in the room. An order still stands before he is summoned, but not after he has been
    // fought and is gone: he despawns as he dies.
    if (m_formationSawFight)
    {
        m_formationSawFight = false;
        const_cast<PartyBotAI*>(this)->m_formationOrder = nullptr;
        return nullptr;
    }
    if (m_formationOrder && fromSpot <= FORM_ORDER_RANGE)
        pFormation = f;
    return nullptr;
}

bool PartyBotAI::FormationSpotFor(DungeonBossFormation const& f, Creature const* pBoss, bool waiting,
                                  float& x, float& y, float& z, uint32& slot, char const*& kind) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    Player* pMainTank = GetGroupMainTank();
    std::vector<Player*> melee, tanks, healers, ranged;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember->GetMapId() != me->GetMapId())
            continue;
        CombatBotRoles const role = pMember == me ? m_role : GetEffectiveRole(pMember);
        switch (role)
        {
            case ROLE_TANK:      if (pMember != pMainTank) tanks.push_back(pMember); break;
            case ROLE_MELEE_DPS: melee.push_back(pMember); break;
            case ROLE_HEALER:    healers.push_back(pMember); break;
            case ROLE_RANGE_DPS: ranged.push_back(pMember); break;
            default: break;
        }
    }
    auto byGuid = [](Player const* a, Player const* b) { return a->GetGUIDLow() < b->GetGUIDLow(); };
    std::sort(tanks.begin(), tanks.end(), byGuid);
    std::sort(melee.begin(), melee.end(), byGuid);
    std::sort(healers.begin(), healers.end(), byGuid);
    std::sort(ranged.begin(), ranged.end(), byGuid);

    // The tanks on the front arc; the melee damage dealers there too, after the tanks, unless the
    // plan puts them behind him.
    bool const rear = !f.rearAngles.empty();
    std::vector<Player*> arc;
    if (pMainTank && pMainTank->GetMapId() == me->GetMapId())
        arc.push_back(pMainTank);
    arc.insert(arc.end(), tanks.begin(), tanks.end());
    if (!rear)
        arc.insert(arc.end(), melee.begin(), melee.end());

    float const bx = pBoss ? pBoss->GetPositionX() : f.bossX;
    float const by = pBoss ? pBoss->GetPositionY() : f.bossY;

    auto indexOf = [this](std::vector<Player*> const& list) -> int
    {
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i] == me)
                return int(i);
        return -1;
    };

    int i = rear ? indexOf(melee) : -1;
    if (i >= 0)
    {
        slot = uint32(i);
        kind = "melee";
        float const angle = f.rearAngles[slot % f.rearAngles.size()] * float(M_PI) / 180.0f;
        float const r = waiting ? f.meleeWaitRadius : f.meleeRadius;
        x = bx + r * std::cos(angle);
        y = by + r * std::sin(angle);
        z = f.bossZ + 4.0f;
        me->UpdateAllowedPositionZ(x, y, z);
        return true;
    }

    i = indexOf(arc);
    if (i >= 0 && !f.meleeAngles.empty())
    {
        slot = uint32(i);
        kind = slot == 0 && pMainTank == me ? "maintank" : "melee";
        float const angle = f.meleeAngles[slot % f.meleeAngles.size()] * float(M_PI) / 180.0f;
        float const r = waiting ? f.meleeWaitRadius : f.meleeRadius;
        x = bx + r * std::cos(angle);
        y = by + r * std::sin(angle);
        z = f.bossZ + 4.0f;
        me->UpdateAllowedPositionZ(x, y, z);
        return true;
    }

    i = indexOf(healers);
    if (i >= 0 && f.tankTotemSpot.x != 0.0f && pMainTank && pMainTank != me)
    {
        // The first shaman healer in the main tank's party heals from where its totems reach him.
        Player const* pTotemer = nullptr;
        for (Player const* pHealer : healers)
            if (pHealer->GetClass() == CLASS_SHAMAN && pHealer->IsInSameGroupWith(pMainTank))
            {
                pTotemer = pHealer;
                break;
            }
        if (pTotemer == me)
        {
            slot = uint32(i);
            kind = "healer";
            x = f.tankTotemSpot.x; y = f.tankTotemSpot.y; z = f.tankTotemSpot.z;
            return true;
        }
    }
    if (i >= 0 && !f.healerSpots.empty())
    {
        slot = uint32(i);
        kind = "healer";
        DungeonFormationSpot const& s = f.healerSpots[slot % f.healerSpots.size()];
        x = s.x; y = s.y; z = s.z;
        return true;
    }

    i = indexOf(ranged);
    if (i >= 0 && !f.rangedSpots.empty())
    {
        slot = uint32(i);
        kind = "ranged";
        DungeonFormationSpot const& s = f.rangedSpots[slot % f.rangedSpots.size()];
        x = s.x; y = s.y; z = s.z;
        return true;
    }
    return false;
}

// Whether this bot's feet belong to the plan right now. Called every tick after the Onyxia hold,
// which clears the pin first.
void PartyBotAI::RefreshFormationPin()
{
    m_formationPinned = false;

    // Dead after he was fought: the order is spent. A wipe used to leave it standing, and every
    // rez walked the raid back to its spots. A bot rezzed in the fight still takes its spot from
    // the automatic plan while he is fighting; a new attempt needs a new ".raidguild start".
    if (!me->IsAlive())
    {
        if (m_formationOrder && m_formationSawFight)
        {
            m_formationOrder = nullptr;
            m_formationSawFight = false;
        }
        return;
    }

    DungeonBossFormation const* f = nullptr;
    Creature* pBoss = FindFormationBoss(f);
    if (!f)
        return;

    bool const waiting = !pBoss || !pBoss->IsInCombat() ||
                         pBoss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER);
    bool const submerged = !waiting && pBoss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);

    // Something else to fight before he is up (the trash on the way in): the ordinary rules.
    Unit* pVictim = me->GetVictim();
    if (waiting && pVictim && pVictim != pBoss && me->IsInCombat())
        return;

    bool const isMainTank = GetGroupMainTank() == me;
    uint32 const nowMs = WorldTimer::getMSTime();
    if (!m_formationSonsMs || WorldTimer::getMSTimeDiff(m_formationSonsMs, nowMs) >= 500)
    {
        m_formationSonsMs = nowMs ? nowMs : 1;
        m_formationSons = pBoss && me->FindNearestCreature(FORM_SON_ENTRY, FORM_SCAN, true) != nullptr;
    }
    bool const sons = m_formationSons;
    if (!waiting && sons && !isMainTank && m_role != ROLE_HEALER)
        return;
    if (submerged && !isMainTank && m_role != ROLE_HEALER)
        return;

    m_formationPinned = true;
    m_encounterPinned = true;
}

// The tank who holds him: the main tank while alive, then the other tanks in guid order. The
// rest stand by on the arc without touching him, so his threat after every Wrath is a contest
// between one tank and the damage dealers who are waiting for that tank, not between three.
// On the first attempt the off-tanks built tank threat of their own, Ragnaros spent half the
// fight on Vexa and Ragnar while the healers watched Grav, and both died holding him.
Player* PartyBotAI::FormationActingTank() const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return nullptr;
    Player* pMainTank = GetGroupMainTank();
    if (pMainTank && pMainTank->IsAlive() && pMainTank->IsInWorld() && pMainTank->GetMapId() == me->GetMapId())
        return pMainTank;
    Player* pBest = nullptr;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId())
            continue;
        CombatBotRoles const role = pMember == me ? m_role : GetEffectiveRole(pMember);
        if (role != ROLE_TANK)
            continue;
        if (!pBest || pMember->GetGUIDLow() < pBest->GetGUIDLow())
            pBest = pMember;
    }
    return pBest;
}

// The nearest a walk along these points comes to (bx, by), every segment and not only the
// corners: a path that bends round him can cut inside his reach between two points that are each
// outside it.
static float FormationPathMinDist(Movement::PointsArray const& points, float bx, float by)
{
    if (points.empty())
        return std::numeric_limits<float>::max();
    float best = std::hypot(points[0].x - bx, points[0].y - by);
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        float const ax = points[i].x, ay = points[i].y;
        float const dx = points[i + 1].x - ax, dy = points[i + 1].y - ay;
        float const len2 = dx * dx + dy * dy;
        float t = len2 > 0.0001f ? ((bx - ax) * dx + (by - ay) * dy) / len2 : 0.0f;
        t = std::max(0.0f, std::min(1.0f, t));
        best = std::min(best, std::hypot(ax + t * dx - bx, ay + t * dy - by));
    }
    return best;
}

// Whether a walk along these points wades through lava anywhere, sampled every yard. The
// navigation mesh cannot be asked: around Ragnaros it treats lava a yard deep as floor, and the
// shortest path from the north end of his room walked the raid through it. The terrain's liquid
// data can. The first skipFirst yards are not judged, for a bot already standing in lava whose
// way out necessarily starts in it.
static bool FormationPathInLava(TerrainInfo const* pTerrain, Movement::PointsArray const& points, float skipFirst)
{
    float walked = 0.0f;
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        Vector3 const& a = points[i];
        Vector3 const& b = points[i + 1];
        float const len = std::hypot(b.x - a.x, b.y - a.y);
        uint32 const steps = std::max<uint32>(1, uint32(std::ceil(len)));
        for (uint32 k = 0; k <= steps; ++k)
        {
            float const t = float(k) / float(steps);
            if (walked + t * len < skipFirst)
                continue;
            float const px = a.x + t * (b.x - a.x);
            float const py = a.y + t * (b.y - a.y);
            float const pz = a.z + t * (b.z - a.z);
            GridMapLiquidData liquid;
            GridMapLiquidStatus const status =
                pTerrain->getLiquidStatus(px, py, pz + 0.1f, MAP_LIQUID_TYPE_MAGMA, &liquid);
            if (status != LIQUID_MAP_NO_WATER && status != LIQUID_MAP_ABOVE_WATER && liquid.level >= pz)
                return true;
        }
        walked += len;
    }
    return false;
}

static bool FormationInLava(Unit const* pUnit)
{
    GridMapLiquidData liquid;
    GridMapLiquidStatus const status = pUnit->GetTerrain()->getLiquidStatus(
        pUnit->GetPositionX(), pUnit->GetPositionY(), pUnit->GetPositionZ() + 0.1f, MAP_LIQUID_TYPE_MAGMA, &liquid);
    return status != LIQUID_MAP_NO_WATER && status != LIQUID_MAP_ABOVE_WATER &&
           liquid.level >= pUnit->GetPositionZ();
}

struct FormationLeg
{
    bool ok = false;
    float length = 0.0f;
    float minDist = 0.0f;   // nearest approach to the boss's spot
};

// One leg of a walk: a real path (not the straight-line stand-in used without a mesh) that gets
// there and touches no lava.
static FormationLeg FormationEvaluateLeg(Unit const* pUnit, Vector3 const& from, Vector3 const& to,
                                         float bx, float by, float skipFirst)
{
    FormationLeg leg;
    PathInfo path(pUnit);
    path.calculate(from, to);
    PathType const type = path.getPathType();
    if (!(type & PATHFIND_NORMAL) || (type & PATHFIND_NOT_USING_PATH))
        return leg;
    Vector3 const end = path.getActualEndPosition();
    if (std::hypot(end.x - to.x, end.y - to.y) > 2.0f)
        return leg;
    Movement::PointsArray const& points = path.getPath();
    if (FormationPathInLava(pUnit->GetTerrain(), points, skipFirst))
        return leg;
    for (size_t i = 0; i + 1 < points.size(); ++i)
        leg.length += (points[i + 1] - points[i]).length();
    leg.minDist = FormationPathMinDist(points, bx, by);
    leg.ok = true;
    return leg;
}

// Legs between two waypoints of a plan, worked out once and kept: the ground does not change.
static std::mutex s_formationLegLock;
static std::map<std::tuple<DungeonBossFormation const*, uint16, uint16>, FormationLeg> s_formationLegs;

static constexpr float FORM_ROUTE_START_REACH = 40.0f; // waypoints a walk may start towards
static constexpr float FORM_ROUTE_LEG_REACH = 30.0f;   // waypoint to waypoint
static constexpr float FORM_ROUTE_POINT_REACHED = 2.0f;

// A way to (tx, ty, tz) that touches no lava and, when clear is given, never comes within that
// distance of the boss's spot: straight there when the path search's own route qualifies,
// otherwise the shortest chain of the plan's waypoints. The legs to walk, ending with the
// target, go in route.
bool PartyBotAI::FormationPlanRoute(DungeonBossFormation const& f, float tx, float ty, float tz, float clear,
                                    std::vector<DungeonFormationSpot>& route)
{
    route.clear();
    float const bx = f.bossX, by = f.bossY;
    Vector3 const start(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ());
    Vector3 const target(tx, ty, tz);
    float const skip = FormationInLava(me) ? 8.0f : 0.0f;
    auto const usable = [clear](FormationLeg const& leg) { return leg.ok && (clear <= 0.0f || leg.minDist >= clear); };

    if (usable(FormationEvaluateLeg(me, start, target, bx, by, skip)))
    {
        route.push_back({ tx, ty, tz });
        return true;
    }

    size_t const n = f.waypoints.size();
    if (!n)
        return false;

    // Dijkstra over the waypoints, the start and the target. Fifty odd nodes, so the plain
    // quadratic form; the start's and the target's legs are worked out as they are needed.
    size_t const startNode = n, targetNode = n + 1;
    std::vector<float> dist(n + 2, std::numeric_limits<float>::max());
    std::vector<int> prev(n + 2, -1);
    std::vector<bool> done(n + 2, false);
    auto const pos = [&](size_t i) -> Vector3
    {
        if (i == startNode) return start;
        if (i == targetNode) return target;
        return Vector3(f.waypoints[i].x, f.waypoints[i].y, f.waypoints[i].z);
    };

    dist[startNode] = 0.0f;
    for (;;)
    {
        size_t u = n + 2;
        for (size_t i = 0; i < n + 2; ++i)
            if (!done[i] && dist[i] < std::numeric_limits<float>::max() && (u == n + 2 || dist[i] < dist[u]))
                u = i;
        if (u == n + 2 || u == targetNode)
            break;
        done[u] = true;
        Vector3 const pu = pos(u);

        for (size_t v = 0; v < n + 2; ++v)
        {
            if (done[v] || v == startNode || v == u)
                continue;
            Vector3 const pv = pos(v);
            float const straight = std::hypot(pv.x - pu.x, pv.y - pu.y);
            FormationLeg leg;
            if (u == startNode)
            {
                if (v == targetNode || straight > FORM_ROUTE_START_REACH)
                    continue;
                leg = FormationEvaluateLeg(me, pu, pv, bx, by, skip);
            }
            else if (v == targetNode)
            {
                if (straight > FORM_ROUTE_START_REACH)
                    continue;
                leg = FormationEvaluateLeg(me, pu, pv, bx, by, 0.0f);
            }
            else
            {
                if (straight > FORM_ROUTE_LEG_REACH)
                    continue;
                auto const key = std::make_tuple(&f, uint16(std::min(u, v)), uint16(std::max(u, v)));
                bool known = false;
                {
                    std::lock_guard<std::mutex> guard(s_formationLegLock);
                    auto const itr = s_formationLegs.find(key);
                    if (itr != s_formationLegs.end())
                    {
                        leg = itr->second;
                        known = true;
                    }
                }
                if (!known)
                {
                    leg = FormationEvaluateLeg(me, pos(std::min(u, v)), pos(std::max(u, v)), bx, by, 0.0f);
                    std::lock_guard<std::mutex> guard(s_formationLegLock);
                    s_formationLegs[key] = leg;
                }
            }
            if (!usable(leg))
                continue;
            if (dist[u] + leg.length < dist[v])
            {
                dist[v] = dist[u] + leg.length;
                prev[v] = int(u);
            }
        }
    }

    if (prev[targetNode] < 0)
        return false;
    std::vector<size_t> chain;
    for (int i = int(targetNode); i >= 0 && size_t(i) != startNode; i = prev[i])
        chain.push_back(size_t(i));
    std::reverse(chain.begin(), chain.end());
    for (size_t i : chain)
    {
        Vector3 const p = pos(i);
        route.push_back({ p.x, p.y, p.z });
    }
    return true;
}

// Walks the current route leg by leg. False once the last leg is reached or there is none.
bool PartyBotAI::FormationFollowRoute(char const* why)
{
    if (m_formationRoute.empty())
        return false;
    while (m_formationRouteNext + 1 < m_formationRoute.size() &&
           me->GetDistance2d(m_formationRoute[m_formationRouteNext].x, m_formationRoute[m_formationRouteNext].y) <=
               FORM_ROUTE_POINT_REACHED)
        ++m_formationRouteNext;

    DungeonFormationSpot const& leg = m_formationRoute[m_formationRouteNext];
    if (m_formationRouteNext + 1 == m_formationRoute.size() && me->GetDistance2d(leg.x, leg.y) <= FORM_ARRIVE)
    {
        m_formationRoute.clear();
        m_formationRouteNext = 0;
        return false;
    }

    if (me->IsMoving() && me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
    {
        float dx = 0.0f, dy = 0.0f, dz = 0.0f;
        if (me->GetMotionMaster()->GetDestination(dx, dy, dz) && std::hypot(dx - leg.x, dy - leg.y) < 1.5f)
            return true;
    }

    me->GetMotionMaster()->Clear(false, true);
    TagMove(__func__)->MovePoint(0, leg.x, leg.y, leg.z, MOVE_PATHFINDING | MOVE_RUN_MODE);
    m_formationWalkMs = WorldTimer::getMSTime();

    if (IsCombatLogged())
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] formationwalk bot='%s' role=%s to (%.1f %.1f) from (%.1f %.1f) %.1fy "
                 "leg=%u/%u why=%s",
                 me->GetName(), GetRoleName(m_role), leg.x, leg.y, me->GetPositionX(), me->GetPositionY(),
                 me->GetDistance2d(leg.x, leg.y), uint32(m_formationRouteNext + 1), uint32(m_formationRoute.size()),
                 why);
    return true;
}

static void FormationStopWalking(Player* pBot)
{
    MovementGeneratorType const gen = pBot->GetMotionMaster()->GetCurrentMovementGeneratorType();
    if (gen == POINT_MOTION_TYPE || gen == CHASE_MOTION_TYPE || gen == FOLLOW_MOTION_TYPE)
    {
        pBot->GetMotionMaster()->Clear(false, true);
        pBot->GetMotionMaster()->MoveIdle();
    }
}

// A re-pull: he is up, out of combat and attackable, and anybody who walks within his reach
// pulls him. Stand on the own spot when it and the whole way to it are outside that reach and
// out of the lava, otherwise on the first staging spot (taken in slot order) that is, otherwise
// where already standing. Returns true while walking. The choice is kept until it is reached,
// and searched again at most every two seconds, because each candidate costs path searches.
bool PartyBotAI::FormationRepullStand(DungeonBossFormation const& f, Creature const* pBoss, uint32 slot,
                                      float spotX, float spotY, float spotZ)
{
    float const bx = pBoss->GetPositionX(), by = pBoss->GetPositionY();
    float const clear = f.repullClearRadius;

    if (m_formationRepullSet)
    {
        if (me->GetDistance2d(m_formationRepullX, m_formationRepullY) <= FORM_ARRIVE)
        {
            m_formationRoute.clear();
            FormationStopWalking(me);
            return false;
        }
        if (!m_formationRoute.empty() &&
            std::hypot(m_formationRouteTX - m_formationRepullX, m_formationRouteTY - m_formationRepullY) < 1.5f &&
            FormationFollowRoute("to wait for the re-pull"))
            return true;
    }

    uint32 const now = WorldTimer::getMSTime();
    if (m_formationRepullMs && WorldTimer::getMSTimeDiff(m_formationRepullMs, now) < 2000)
        return false;
    m_formationRepullMs = now ? now : 1;

    std::vector<DungeonFormationSpot> candidates;
    if (std::hypot(spotX - bx, spotY - by) >= clear)
        candidates.push_back({ spotX, spotY, spotZ });
    for (size_t k = 0; k < f.stagingSpots.size(); ++k)
        candidates.push_back(f.stagingSpots[(slot + k) % f.stagingSpots.size()]);

    for (DungeonFormationSpot const& c : candidates)
    {
        // Never a spot in lava, whatever the table says: a path search ends on a lava surface
        // as readily as on a floor, and the first re-pull rez spot was one.
        GridMapLiquidData liquid;
        GridMapLiquidStatus const status = me->GetTerrain()->getLiquidStatus(c.x, c.y, c.z + 0.1f, MAP_LIQUID_TYPE_MAGMA, &liquid);
        if (status != LIQUID_MAP_NO_WATER && status != LIQUID_MAP_ABOVE_WATER && liquid.level >= c.z)
            continue;
        if (me->GetDistance2d(c.x, c.y) <= FORM_ARRIVE)
        {
            m_formationRepullSet = true;
            m_formationRepullX = c.x; m_formationRepullY = c.y; m_formationRepullZ = c.z;
            return false;
        }
        std::vector<DungeonFormationSpot> route;
        if (!FormationPlanRoute(f, c.x, c.y, c.z, clear, route))
            continue;
        m_formationRepullSet = true;
        m_formationRepullX = c.x; m_formationRepullY = c.y; m_formationRepullZ = c.z;
        m_formationRoute = route;
        m_formationRouteNext = 0;
        m_formationRouteTX = c.x; m_formationRouteTY = c.y;
        return FormationFollowRoute("to wait for the re-pull");
    }

    // Nowhere to go without passing him or wading: stay put rather than pull him.
    m_formationRepullSet = false;
    m_formationRoute.clear();
    FormationStopWalking(me);
    if (IsCombatLogged() && (!m_formationHoldLogMs || WorldTimer::getMSTimeDiff(m_formationHoldLogMs, now) >= 15000))
    {
        m_formationHoldLogMs = now ? now : 1;
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] formationhold bot='%s' at (%.1f %.1f) boss=%.1fy why=no way clear of him and the lava",
                 me->GetName(), me->GetPositionX(), me->GetPositionY(), me->GetDistance2d(bx, by));
    }
    return false;
}

bool PartyBotAI::FormationWalkTo(DungeonBossFormation const& f, float x, float y, float z, char const* why)
{
    // Already on a route there: keep walking it.
    if (!m_formationRoute.empty() && std::hypot(m_formationRouteTX - x, m_formationRouteTY - y) < 1.5f)
    {
        if (FormationFollowRoute(why))
            return true;
    }
    m_formationRoute.clear();
    m_formationRouteNext = 0;

    // Already on the way there: leave the spline alone.
    if (me->IsMoving() &&
        me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
    {
        float dx = 0.0f, dy = 0.0f, dz = 0.0f;
        if (me->GetMotionMaster()->GetDestination(dx, dy, dz) && std::hypot(dx - x, dy - y) < 1.5f)
            return true;
    }

    uint32 const now = WorldTimer::getMSTime();
    bool const inLava = FormationInLava(me);
    if (inLava || !m_formationRouteFailMs || WorldTimer::getMSTimeDiff(m_formationRouteFailMs, now) >= 3000)
    {
        std::vector<DungeonFormationSpot> route;
        if (FormationPlanRoute(f, x, y, z, 0.0f, route))
        {
            m_formationRouteFailMs = 0;
            m_formationRoute = route;
            m_formationRouteNext = 0;
            m_formationRouteTX = x; m_formationRouteTY = y;
            return FormationFollowRoute(why);
        }
        m_formationRouteFailMs = now ? now : 1;
    }

    // No way there that stays out of the lava. Standing in it already, the straight line out is
    // still better than staying; otherwise stay where it is safe.
    if (inLava)
    {
        me->GetMotionMaster()->Clear(false, true);
        TagMove(__func__)->MovePoint(0, x, y, z, MOVE_RUN_MODE);
        m_formationWalkMs = now;
        if (IsCombatLogged())
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] formationwalk bot='%s' role=%s to (%.1f %.1f) from (%.1f %.1f) %.1fy "
                     "leg=0/0 why=straight out of the lava",
                     me->GetName(), GetRoleName(m_role), x, y, me->GetPositionX(), me->GetPositionY(),
                     me->GetDistance2d(x, y));
        return true;
    }

    FormationStopWalking(me);
    if (IsCombatLogged() && (!m_formationHoldLogMs || WorldTimer::getMSTimeDiff(m_formationHoldLogMs, now) >= 15000))
    {
        m_formationHoldLogMs = now ? now : 1;
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] formationhold bot='%s' at (%.1f %.1f) spot (%.1f %.1f) why=no way there out of the lava",
                 me->GetName(), me->GetPositionX(), me->GetPositionY(), x, y);
    }
    return false;
}

bool PartyBotAI::UpdateFormationFight()
{
    if (!m_formationPinned)
        return false;
    if (!me->IsAlive() || me->IsTaxiFlying() ||
        me->HasUnitState(UNIT_STATE_CAN_NOT_REACT_OR_LOST_CONTROL))
        return false;

    DungeonBossFormation const* f = nullptr;
    Creature* pBoss = FindFormationBoss(f);
    if (!f)
        return false;

    bool const immune = pBoss && pBoss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER);
    bool waiting = !pBoss || !pBoss->IsInCombat() || immune;
    bool const submerged = !waiting && pBoss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);

    // After a wipe he stays up, out of combat and attackable, and pulls anyone who comes near.
    // Everyone waits clear of him until the tank who holds him has been told to go.
    bool const repull = pBoss && !pBoss->IsInCombat() && !immune;
    Player* pActingTank = FormationActingTank();
    bool const isActing = pActingTank == me;
    bool const pulling = repull && isActing &&
                         (IsGroupOrderedOnto(pBoss) || me->GetVictim() == pBoss);
    if (pulling)
        waiting = false;

    float x = 0.0f, y = 0.0f, z = 0.0f;
    uint32 slot = 0;
    char const* kind = "";
    if (!FormationSpotFor(*f, pBoss, waiting, x, y, z, slot, kind))
        return false;
    if (!repull)
        m_formationRepullSet = false;

    bool const melee = kind[0] == 'm';
    bool const isTankRole = m_role == ROLE_TANK;
    float const bx = pBoss ? pBoss->GetPositionX() : f->bossX;
    float const by = pBoss ? pBoss->GetPositionY() : f->bossY;
    float const fromBoss = me->GetDistance2d(bx, by);
    float const fromSpot = me->GetDistance2d(x, y);

    // Nobody but the tank who is pulling lays a finger on him before he is fought: a Frostbolt
    // from the staging ground reaches him, and so would a pet.
    if (waiting && !pulling && pBoss)
    {
        if (me->GetVictim() == pBoss)
            me->AttackStop();
        if (repull)
            return FormationRepullStand(*f, pBoss, slot, x, y, z) || IsGroupOrderedOnto(pBoss);
    }

    if (pulling && me->GetVictim() != pBoss)
        AttackStart(pBoss);

    // The tank who holds him takes him, and takes him back after every Wrath: it zeroes his threat
    // list, and from zero whoever does anything first owns him. Taunt sets the tank's threat to
    // the top of the list and forces three seconds of swings, which is all the lead the rest
    // need. The other tanks stand by on the arc without attacking, and step in only when the
    // holding tank is dead or thrown out of his reach.
    bool standBy = false;
    if (pBoss && !waiting && !submerged && isTankRole)
    {
        Unit* pHolder = pBoss->GetVictim();
        bool const wiped = pBoss->GetThreatManager().getThreat(me) <= 0.0f;
        bool wantTaunt = false;
        if (isActing)
        {
            if (me->GetVictim() != pBoss)
                AttackStart(pBoss);
            wantTaunt = pHolder != me || wiped;

            // Elemental Fire is most of what kills the tank holding him: an absorb for it at the
            // pull and whenever it has been used up and the potion timer is back.
            if (!me->HasAura(BOT_SPELL_GREATER_FIRE_PROTECTION) &&
                me->GetHealthPercent() >= CB_POTION_HEALTH_PERCENT && TryUseFireProtectionPotion())
            {
                if (IsCombatLogged())
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] formationfirepot bot='%s' hp=%.0f",
                             me->GetName(), me->GetHealthPercent());
                return true;
            }
        }
        else
        {
            standBy = true;
            if (me->GetVictim() == pBoss)
                me->AttackStop();
            bool const holderIsTank = pHolder && pHolder->IsPlayer() &&
                                      GetEffectiveRole(pHolder->ToPlayer()) == ROLE_TANK;
            bool const actingCannotHold = !pActingTank || !pBoss->CanReachWithMeleeAutoAttack(pActingTank);
            wantTaunt = pHolder && pHolder->IsPlayer() && !holderIsTank && actingCannotHold;
        }

        if (wantTaunt && me->GetClass() == CLASS_WARRIOR && pBoss->CanReachWithMeleeAutoAttack(me) &&
            m_spells.warrior.pTaunt && CanTryToCastSpell(pBoss, m_spells.warrior.pTaunt) &&
            DoCastSpell(pBoss, m_spells.warrior.pTaunt) == SPELL_CAST_OK)
        {
            if (IsCombatLogged())
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] formationtaunt bot='%s' main=%u holder='%s' wiped=%u",
                         me->GetName(), uint32(isActing), pHolder ? pHolder->GetName() : "none",
                         uint32(wiped));
            return true;
        }
    }

    // Damage dealers on him once he can be hit and nothing else is up.
    if (pBoss && !waiting && !submerged && m_role != ROLE_HEALER && !isTankRole && !me->GetVictim())
        AttackStart(pBoss);

    // Where to be. Ranged and healers get some slack before walking back: a knockback or a step
    // of the class's own positioning is not worth a cast, and a hunter on a five yard leash spent
    // a whole fight walking to its spot instead of shooting.
    bool needWalk;
    if (melee && !waiting)
        needWalk = fromBoss < f->meleeMinRadius || fromBoss > f->meleeMaxRadius ||
                   fromSpot > FORM_MELEE_SLOT_SLACK;
    else if (!melee && !waiting)
        needWalk = fromSpot > FORM_RANGED_SLACK;
    else
        needWalk = fromSpot > FORM_ARRIVE;
    // Standing in lava is never inside the slack.
    if (!needWalk && fromSpot > 1.0f && FormationInLava(me))
        needWalk = true;

    if (IsCombatLogged())
    {
        uint32 const now = WorldTimer::getMSTime();
        if (!m_formationLogMs || WorldTimer::getMSTimeDiff(m_formationLogMs, now) >= 15000)
        {
            m_formationLogMs = now ? now : 1;
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] formation bot='%s' kind=%s slot=%u state=%s at (%.1f %.1f) "
                     "spot (%.1f %.1f) off=%.1f boss=%.1fy reach=%u walk=%u acting=%u",
                     me->GetName(), kind, slot,
                     pulling ? "pull" : waiting ? "wait" : submerged ? "submerged" : "fight",
                     me->GetPositionX(), me->GetPositionY(), x, y, fromSpot, fromBoss,
                     uint32(pBoss && pBoss->CanReachWithMeleeAutoAttack(me)), uint32(needWalk),
                     uint32(isActing));
        }
    }

    if (needWalk)
        return FormationWalkTo(*f, x, y, z, pulling ? "to pull him" : waiting ? "to the spot before the pull" : "back to the spot");

    // On the spot: stop whatever generator would carry the bot off it, and face him.
    MovementGeneratorType const gen = me->GetMotionMaster()->GetCurrentMovementGeneratorType();
    if (gen == POINT_MOTION_TYPE || gen == CHASE_MOTION_TYPE || gen == FOLLOW_MOTION_TYPE ||
        gen == DISTANCING_MOTION_TYPE)
    {
        me->GetMotionMaster()->Clear(false, true);
        me->GetMotionMaster()->MoveIdle();
    }
    Unit* pFace = me->GetVictim() ? me->GetVictim() : pBoss;
    if (pFace && !me->IsMoving() && !me->IsNonMeleeSpellCasted(false) && !me->HasInArc(pFace, float(M_PI) / 3.0f))
        me->SetFacingToObject(pFace);
    return standBy;
}

// ---------------------------------------------------------------------------------------------
// Professions: the miner, the smith, and the trade that hands over what was made.
//
// Gathering follows the leader rather than a route. A deposit is mined when the leader has walked
// within PROF_GATHER_NEAR_LEADER of it, nothing hostile is alive within PROF_NODE_CLEAR of it, and
// the way there is a real path that touches no lava; the raid's own pace decides what gets mined,
// and the bot never wanders into a pack the raid has not reached. Crafting and buying are explicit
// orders (.raidguild craft / buy): the bot walks to the forge, anvil or vendor and works there.
// ---------------------------------------------------------------------------------------------

#include "Chat.h"
#include "Bag.h"
#include "TradeData.h"
#include "SpellMgr.h"
#include "ObjectAccessor.h"
#include "Packets/Loot.h"
#include "Packets/Trade.h"
#include <cstdarg>

static constexpr float PROF_GATHER_NEAR_LEADER = 30.0f;  // the leader has walked this close to it
static constexpr float PROF_GATHER_MAX_WALK = 60.0f;     // and the bot is no further than this
static constexpr float PROF_NODE_CLEAR = 25.0f;          // nothing hostile alive within this of it
static constexpr float PROF_NODE_REACH = 3.5f;           // close enough to mine
static constexpr uint32 PROF_WALK_GIVE_UP_MS = 20000;
static constexpr uint32 PROF_GATHER_SCAN_MS = 1000;
static constexpr uint32 PROF_TRADE_SETTLE_MS = 700;     // let the window open before filling it
static constexpr uint32 PROF_MINING_PICK = 2901;
static constexpr uint32 PROF_SPELL_GENERIC_LEARN = 483;

namespace
{
// The Mining skill a gameobject's lock asks for: 0 when it is not a mining node at all, and at
// least 1 for one that asks for none (copper).
uint32 MiningSkillFor(GameObject const* go)
{
    if (!go || go->GetGoType() != GAMEOBJECT_TYPE_CHEST)
        return 0;
    LockEntry const* lock = sLockStore.LookupEntry(go->GetGOInfo()->GetLockId());
    if (!lock)
        return 0;
    for (uint32 j = 0; j < MAX_LOCK_CASE; ++j)
        if (lock->Type[j] == LOCK_KEY_SKILL && lock->Index[j] == LOCKTYPE_MINING)
            return std::max<uint32>(1, lock->Skill[j]);
    return 0;
}

struct MiningNodeCheck
{
    bool operator()(GameObject* go) const
    {
        return go && go->isSpawned() && go->getLootState() == GO_READY && MiningSkillFor(go) != 0;
    }
};

struct SpellFocusCheck
{
    uint32 focusId;
    bool operator()(GameObject* go) const
    {
        return go && go->isSpawned() && go->GetGoType() == GAMEOBJECT_TYPE_SPELL_FOCUS &&
               go->GetGOInfo()->spellFocus.focusId == focusId;
    }
};

// Something that would come for a bot mining next to it: alive, hostile, selectable and a
// creature rather than a player or a hidden trigger.
struct NodeGuardCheck
{
    WorldObject const* node;
    Unit const* bot;
    float range;
    WorldObject const& GetFocusObject() const { return *node; }
    bool operator()(Unit* u) const
    {
        if (!u || !u->IsAlive() || u->IsPlayer() || u->IsCharmerOrOwnerPlayerOrPlayerItself())
            return false;
        if (u->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE))
            return false;
        return node->IsWithinDistInMap(u, range) && bot->IsHostileTo(u);
    }
};

template <class F>
void ForEachCarriedItem(Player* p, F&& f)
{
    for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        if (Item* pItem = p->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            f(pItem);
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = dynamic_cast<Bag*>(p->GetItemByPos(INVENTORY_SLOT_BAG_0, bag)))
            for (uint32 i = 0; i < pBag->GetBagSize(); ++i)
                if (Item* pItem = pBag->GetItemByPos(uint8(i)))
                    f(pItem);
}

// The highest rank of Mining this bot knows, the spell that opens a deposit.
uint32 KnownMiningSpell(Player const* p)
{
    for (uint32 id : { 10248u, 3564u, 2576u, 2575u })
        if (p->HasSpell(id))
            return id;
    return 0;
}
}

void PartyBotAI::ProfessionReport(char const* fmt, ...) const
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    Player* pTo = m_profReportTo ? ObjectAccessor::FindPlayer(m_profReportTo) : nullptr;
    if (!pTo)
        pTo = GetPartyLeader();
    if (pTo && pTo->GetSession() && !pTo->IsBot())
        ChatHandler(pTo).PSendSysMessage("%s: %s", me->GetName(), buf);

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[BotCombat] prof bot='%s' %s", me->GetName(), buf);
}

bool PartyBotAI::ProfessionWalkTo(WorldObject const* pObject, float range, bool& failed)
{
    failed = false;
    uint32 const now = WorldTimer::getMSTime();
    if (me->GetDistance(pObject) <= range)
    {
        m_profWalkTarget.Clear();
        m_craftWalkSinceMs = 0;
        MovementGeneratorType const gen = me->GetMotionMaster()->GetCurrentMovementGeneratorType();
        if (gen == POINT_MOTION_TYPE || gen == FOLLOW_MOTION_TYPE || gen == CHASE_MOTION_TYPE)
        {
            me->StopMoving();
            me->GetMotionMaster()->Clear(false, true);
            me->GetMotionMaster()->MoveIdle();
        }
        return false;
    }

    if (m_profWalkTarget != pObject->GetObjectGuid())
    {
        m_profWalkTarget = pObject->GetObjectGuid();
        m_craftWalkSinceMs = now ? now : 1;
    }
    else if (WorldTimer::getMSTimeDiff(m_craftWalkSinceMs, now) > PROF_WALK_GIVE_UP_MS)
    {
        m_profWalkTarget.Clear();
        m_craftWalkSinceMs = 0;
        failed = true;
        return false;
    }

    if (me->IsMoving() && me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
    {
        float dx = 0.0f, dy = 0.0f, dz = 0.0f;
        if (me->GetMotionMaster()->GetDestination(dx, dy, dz) &&
            std::hypot(dx - pObject->GetPositionX(), dy - pObject->GetPositionY()) < 1.0f)
            return true;
    }
    me->GetMotionMaster()->Clear(false, true);
    TagMove(__func__)->MovePoint(0, pObject->GetPositionX(), pObject->GetPositionY(), pObject->GetPositionZ(),
                                 MOVE_PATHFINDING | MOVE_RUN_MODE);
    return true;
}

bool PartyBotAI::UpdateProfessionWork()
{
    m_profBusy = false;
    if (!me->IsAlive() || me->IsInCombat())
        return false;
    // Mid-cast on a deposit or at the anvil: stay put until it lands.
    if (me->IsNonMeleeSpellCasted(false))
        return m_profBusy = bool(m_craftSpell || m_gatherNode);
    if (Player* pLeader = GetPartyLeader())
        if (pLeader->IsInCombat())
            return false;

    if (m_buyItem && UpdateBuying())
        return m_profBusy = true;
    if (m_craftSpell && UpdateCrafting())
        return m_profBusy = true;
    if (m_gather && UpdateGathering())
        return m_profBusy = true;
    return false;
}

bool PartyBotAI::UpdateGathering()
{
    uint32 const skill = me->GetSkillValue(SKILL_MINING);
    uint32 const spellId = KnownMiningSpell(me);
    Player* pLeader = GetPartyLeader();
    if (!skill || !spellId || !pLeader || pLeader->GetMapId() != me->GetMapId())
        return false;
    if (!me->HasItemCount(PROF_MINING_PICK, 1))
    {
        ProfessionReport("gather off: no Mining Pick in the bags.");
        m_gather = false;
        return false;
    }

    GameObject* pNode = m_gatherNode ? me->GetMap()->GetGameObject(m_gatherNode) : nullptr;

    // A deposit opened by the last cast: take everything and let it go. A deposit with uses left
    // comes back ready, and the next pass mines it again.
    if (pNode && me->GetLootGuid() == pNode->GetObjectGuid())
    {
        WorldSession* pSession = me->GetSession();
        uint32 const maxSlot = pNode->loot.GetMaxSlotInLootFor(me->GetGUIDLow());
        for (uint32 slot = 0; slot < maxSlot; ++slot)
        {
            WorldPackets::Loot::AutoStoreLootItem take;
            take.lootSlot = uint8(slot);
            pSession->HandleAutostoreLootItemOpcode(take);
        }
        pSession->DoLootRelease(pNode->GetObjectGuid());
        ++m_gatherMined;
        if (IsCombatLogged())
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[BotCombat] prof bot='%s' mined entry=%u at (%.1f %.1f) ore_now=%u",
                     me->GetName(), pNode->GetEntry(), pNode->GetPositionX(), pNode->GetPositionY(),
                     me->GetItemCount(11370));
        return true;
    }

    if (pNode && (!pNode->isSpawned() || pNode->getLootState() != GO_READY ||
                  !pLeader->IsWithinDistInMap(pNode, PROF_GATHER_MAX_WALK)))
    {
        if (!pNode->isSpawned() || pNode->getLootState() != GO_READY)
            ProfessionReport("mined out %s; carrying %u Dark Iron Ore.", pNode->GetGOInfo()->name.c_str(),
                             me->GetItemCount(11370));
        m_gatherNode.Clear();
        pNode = nullptr;
    }

    if (!pNode)
    {
        uint32 const now = WorldTimer::getMSTime();
        if (m_gatherScanMs && WorldTimer::getMSTimeDiff(m_gatherScanMs, now) < PROF_GATHER_SCAN_MS)
            return false;
        m_gatherScanMs = now ? now : 1;

        std::list<GameObject*> found;
        MiningNodeCheck check;
        MaNGOS::GameObjectListSearcher<MiningNodeCheck> searcher(found, check);
        Cell::VisitGridObjects(pLeader, searcher, PROF_GATHER_NEAR_LEADER);

        float best = std::numeric_limits<float>::max();
        for (GameObject* go : found)
        {
            if (MiningSkillFor(go) > skill || !pLeader->IsWithinDistInMap(go, PROF_GATHER_NEAR_LEADER) ||
                !me->IsWithinDistInMap(go, PROF_GATHER_MAX_WALK))
                continue;
            if (std::find(m_gatherSkipped.begin(), m_gatherSkipped.end(), go->GetObjectGuid()) != m_gatherSkipped.end())
                continue;

            Unit* pGuard = nullptr;
            NodeGuardCheck guard{ go, me, PROF_NODE_CLEAR };
            MaNGOS::UnitSearcher<NodeGuardCheck> guardSearch(pGuard, guard);
            Cell::VisitAllObjects(go, guardSearch, PROF_NODE_CLEAR);
            if (pGuard)
                continue;

            float const d = me->GetDistance(go);
            if (d < best)
            {
                best = d;
                pNode = go;
            }
        }
        if (!pNode)
            return false;

        // The whole way, not just the end: deposits in this place sit beside lava, and the
        // navigation mesh walks through the shallow kind.
        PathInfo path(me);
        Vector3 const from(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ());
        Vector3 const to(pNode->GetPositionX(), pNode->GetPositionY(), pNode->GetPositionZ());
        path.calculate(from, to);
        PathType const type = path.getPathType();
        Vector3 const end = path.getActualEndPosition();
        bool const reaches = (type & PATHFIND_NORMAL) && !(type & PATHFIND_NOT_USING_PATH) &&
                             std::hypot(end.x - to.x, end.y - to.y) <= PROF_NODE_REACH + 1.0f;
        if (!reaches || FormationPathInLava(me->GetTerrain(), path.getPath(), 0.0f))
        {
            m_gatherSkipped.push_back(pNode->GetObjectGuid());
            ProfessionReport("skipping %s at (%.0f %.0f): %s.", pNode->GetGOInfo()->name.c_str(), pNode->GetPositionX(),
                             pNode->GetPositionY(), reaches ? "the way there crosses lava" : "no path to it");
            return false;
        }

        m_gatherNode = pNode->GetObjectGuid();
        ProfessionReport("going to mine %s, %.0f yards away.", pNode->GetGOInfo()->name.c_str(), me->GetDistance(pNode));
    }

    bool failed = false;
    if (ProfessionWalkTo(pNode, PROF_NODE_REACH, failed))
        return true;
    if (failed)
    {
        m_gatherSkipped.push_back(pNode->GetObjectGuid());
        m_gatherNode.Clear();
        ProfessionReport("could not reach %s, leaving it.", pNode->GetGOInfo()->name.c_str());
        return false;
    }

    me->SetFacingToObject(pNode);
    SpellCastResult const res = me->CastSpell(pNode, spellId, false);
    if (res != SPELL_CAST_OK)
    {
        m_gatherSkipped.push_back(pNode->GetObjectGuid());
        m_gatherNode.Clear();
        ProfessionReport("cannot mine %s (cast result %u), leaving it.", pNode->GetGOInfo()->name.c_str(), uint32(res));
        return false;
    }
    return true;
}

uint32 PartyBotAI::QueueCraft(uint32 spellId, uint32 count, std::string& why)
{
    SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(spellId);
    if (!pSpell || !me->HasSpell(spellId))
    {
        why = "does not know that recipe";
        return 0;
    }
    uint32 most = std::numeric_limits<uint32>::max();
    for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (pSpell->Reagent[i] <= 0 || !pSpell->ReagentCount[i])
            continue;
        most = std::min(most, me->GetItemCount(uint32(pSpell->Reagent[i])) / pSpell->ReagentCount[i]);
    }
    if (most == std::numeric_limits<uint32>::max())
        most = count ? count : 1;
    if (!most)
    {
        why = "is short of reagents";
        return 0;
    }
    m_craftSpell = spellId;
    m_craftLeft = count ? std::min(count, most) : most;
    m_craftDone = 0;
    m_profWalkTarget.Clear();
    return m_craftLeft;
}

bool PartyBotAI::UpdateCrafting()
{
    SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(m_craftSpell);
    auto const finish = [&](char const* why)
    {
        uint32 made = 0;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (pSpell && pSpell->Effect[i] == SPELL_EFFECT_CREATE_ITEM)
                made = uint32(pSpell->EffectItemType[i]);
        ItemPrototype const* pMade = made ? sObjectMgr.GetItemPrototype(made) : nullptr;
        ProfessionReport("%s %u x %s%s%s; now carrying %u.", m_craftDone ? "made" : "made none of", m_craftDone,
                         pMade ? pMade->Name1 : "?", why ? ", stopped: " : "", why ? why : "",
                         made ? me->GetItemCount(made) : 0);
        m_craftSpell = 0;
        m_craftLeft = 0;
        m_craftDone = 0;
        return false;
    };
    if (!pSpell)
        return finish("unknown spell");
    if (!m_craftLeft)
        return finish(nullptr);
    for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
        if (pSpell->Reagent[i] > 0 && pSpell->ReagentCount[i] &&
            me->GetItemCount(uint32(pSpell->Reagent[i])) < pSpell->ReagentCount[i])
        {
            ItemPrototype const* pR = sObjectMgr.GetItemPrototype(uint32(pSpell->Reagent[i]));
            static char msg[128];
            snprintf(msg, sizeof(msg), "out of %s", pR ? pR->Name1 : "a reagent");
            return finish(msg);
        }

    if (pSpell->RequiresSpellFocus)
    {
        std::list<GameObject*> found;
        SpellFocusCheck check{ pSpell->RequiresSpellFocus };
        MaNGOS::GameObjectListSearcher<SpellFocusCheck> searcher(found, check);
        Cell::VisitGridObjects(me, searcher, 100.0f);
        GameObject* pFocus = nullptr;
        for (GameObject* go : found)
            if (!pFocus || me->GetDistance(go) < me->GetDistance(pFocus))
                pFocus = go;
        if (!pFocus)
            return finish(pSpell->RequiresSpellFocus == 543 ? "no Black Forge within 100 yards" :
                          pSpell->RequiresSpellFocus == 623 ? "no Black Anvil within 100 yards" :
                                                              "the forge it needs is not within 100 yards");
        float const reach = std::max(2.0f, float(pFocus->GetGOInfo()->spellFocus.dist) - 3.0f);
        bool failed = false;
        if (ProfessionWalkTo(pFocus, reach, failed))
            return true;
        if (failed)
            return finish("could not reach the forge");
    }

    SpellCastResult const res = me->CastSpell(me, m_craftSpell, false);
    if (res != SPELL_CAST_OK)
    {
        static char msg[64];
        snprintf(msg, sizeof(msg), "cast result %u", uint32(res));
        return finish(msg);
    }
    --m_craftLeft;
    ++m_craftDone;
    return true;
}

bool PartyBotAI::QueueBuy(Creature const* pVendor, uint32 itemEntry, std::string& why)
{
    ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(itemEntry);
    if (!pProto)
    {
        why = "no such item";
        return false;
    }
    if (me->GetMoney() < pProto->BuyPrice)
    {
        why = "needs " + std::to_string(pProto->BuyPrice / 10000) + "g " + std::to_string(pProto->BuyPrice / 100 % 100) +
              "s and has " + std::to_string(me->GetMoney() / 10000) + "g " + std::to_string(me->GetMoney() / 100 % 100) + "s";
        return false;
    }
    if (pProto->RequiredSkill && me->GetSkillValue(pProto->RequiredSkill) < pProto->RequiredSkillRank)
    {
        why = "needs " + std::to_string(pProto->RequiredSkillRank) + " in the profession it is for";
        return false;
    }
    m_buyItem = itemEntry;
    m_buyVendor = pVendor->GetObjectGuid();
    m_profWalkTarget.Clear();
    return true;
}

bool PartyBotAI::UpdateBuying()
{
    uint32 const entry = m_buyItem;
    Creature* pVendor = me->GetMap()->GetCreature(m_buyVendor);
    ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(entry);
    auto const stop = [&](char const* why)
    {
        ProfessionReport("did not buy %s: %s.", pProto ? pProto->Name1 : "it", why);
        m_buyItem = 0;
        m_buyVendor.Clear();
        return false;
    };
    if (!pVendor || !pVendor->IsAlive() || !pProto)
        return stop("the vendor is gone");

    bool failed = false;
    if (ProfessionWalkTo(pVendor, INTERACTION_DISTANCE - 1.5f, failed))
        return true;
    if (failed)
        return stop("could not reach the vendor");

    uint32 const before = me->GetItemCount(entry);
    if (!me->BuyItemFromVendor(pVendor->GetObjectGuid(), entry, 1, NULL_BAG, NULL_SLOT) ||
        me->GetItemCount(entry) <= before)
        return stop("the vendor refused (reputation, money or bag space)");

    m_buyItem = 0;
    m_buyVendor.Clear();

    // Plans and patterns teach through a spell whose effect is the learning; read them now.
    uint32 learned = 0;
    for (auto const& s : pProto->Spells)
    {
        if (!s.SpellId || s.SpellId == PROF_SPELL_GENERIC_LEARN)
            continue;
        if (SpellEntry const* pTeach = sSpellMgr.GetSpellEntry(s.SpellId))
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (pTeach->Effect[i] == SPELL_EFFECT_LEARN_SPELL && pTeach->EffectTriggerSpell[i])
                    learned = pTeach->EffectTriggerSpell[i];
    }
    if (learned && !me->HasSpell(learned))
    {
        me->LearnSpell(learned, false);
        me->DestroyItemCount(entry, 1, true);
        SpellEntry const* pLearned = sSpellMgr.GetSpellEntry(learned);
        ProfessionReport("bought %s and learned %s.", pProto->Name1, pLearned ? pLearned->SpellName[0].c_str() : "it");
    }
    else
        ProfessionReport("bought %s.", pProto->Name1);
    me->SaveToDB();
    return false;
}

// A real player in the group opened a trade with this bot: put in what it has to hand over. That
// is everything queued with .raidguild offer, and every piece of armour or weapon the bot crafted
// itself (an item its own recipes create and that none of them consume). Taking what the player
// puts in needs nothing here: the bot accepts whatever the other side accepts.
void PartyBotAI::UpdateTradeOffer()
{
    TradeData* pTrade = me->GetTradeData();
    if (!pTrade)
    {
        m_tradeOfferedWith.Clear();
        m_tradeSeenMs = 0;
        return;
    }
    Player* pTrader = pTrade->GetTrader();
    if (!pTrader || pTrader->IsBot() || m_tradeOfferedWith == pTrader->GetObjectGuid() || !pTrader->GetTradeData())
        return;
    uint32 const now = WorldTimer::getMSTime();
    if (!m_tradeSeenMs)
    {
        m_tradeSeenMs = now ? now : 1;
        return;
    }
    if (WorldTimer::getMSTimeDiff(m_tradeSeenMs, now) < PROF_TRADE_SETTLE_MS)
        return;
    m_tradeOfferedWith = pTrader->GetObjectGuid();
    if (!me->IsInSameRaidWith(pTrader))
        return;

    std::set<uint32> made, consumed;
    for (auto const& kv : me->GetSpellMap())
    {
        if (kv.second.state == PLAYERSPELL_REMOVED)
            continue;
        SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(kv.first);
        if (!pSpell)
            continue;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (pSpell->Effect[i] == SPELL_EFFECT_CREATE_ITEM && pSpell->EffectItemType[i])
                made.insert(uint32(pSpell->EffectItemType[i]));
        for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
            if (pSpell->Reagent[i] > 0)
                consumed.insert(uint32(pSpell->Reagent[i]));
    }

    std::vector<Item*> offer;
    std::map<uint32, uint32> wanted;
    for (auto const& o : m_tradeOffers)
        wanted[o.first] += o.second ? o.second : std::numeric_limits<uint32>::max() / 2;
    ForEachCarriedItem(me, [&](Item* pItem)
    {
        if (offer.size() >= TRADE_SLOT_TRADED_COUNT || !pItem->CanBeTraded())
            return;
        uint32 const entry = pItem->GetEntry();
        auto w = wanted.find(entry);
        if (w != wanted.end() && w->second)
        {
            offer.push_back(pItem);
            w->second = w->second > pItem->GetCount() ? w->second - pItem->GetCount() : 0;
            return;
        }
        ItemPrototype const* pProto = pItem->GetProto();
        if (made.count(entry) && !consumed.count(entry) &&
            (pProto->Class == ITEM_CLASS_ARMOR || pProto->Class == ITEM_CLASS_WEAPON))
            offer.push_back(pItem);
    });
    m_tradeOffers.clear();

    WorldSession* pSession = me->GetSession();
    std::string names;
    uint8 tradeSlot = 0;
    for (Item* pItem : offer)
    {
        WorldPackets::Trade::SetTradeItem set;
        set.tradeSlot = tradeSlot;
        set.bag = pItem->GetBagSlot();
        set.slot = pItem->GetSlot();
        pSession->HandleSetTradeItemOpcode(set);
        if (pTrade->GetItem(TradeSlots(tradeSlot)) != pItem)
            continue;
        ++tradeSlot;
        names += std::string(names.empty() ? "" : ", ") + pItem->GetProto()->Name1;
        if (pItem->GetCount() > 1)
            names += " x" + std::to_string(pItem->GetCount());
    }
    if (pTrader->GetSession())
        ChatHandler(pTrader).PSendSysMessage("%s: %s", me->GetName(),
            names.empty() ? "nothing to hand over; anything you put in I will take." : ("offering " + names + ".").c_str());
}
