/*
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "Common.h"
#include "Chat.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Player.h"
#include "World.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Database/DatabaseEnv.h"
#include "Database/DBCStores.h"
#include "SharedDefines.h"
#include "Util.h"
#include "Utilities/Random.h"
#include "RaidGuildMgr.h"
#include "ItemEvaluator.h"
#include "PlayerBotMgr.h"
#include "CombatBotBaseAI.h"
#include "BotProvisions.h"
#include "GameObject.h"
#include "Creature.h"
#include "PathFinder.h"
#include "Packets/Loot.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"
#include "PartyBotAI.h"
#include "Bag.h"

#include <algorithm>
#include <cstdarg>
#include <map>
#include <mutex>
#include <sstream>

namespace
{
    // Named rather than numbered, because a roster is authored by hand and nobody remembers
    // that a tank is 3. The spellings match the ones `.partybot role` already accepts.
    bool ExtractRole(std::string const& text, CombatBotRoles& role)
    {
        if (text == "tank")
            role = ROLE_TANK;
        else if (text == "healer")
            role = ROLE_HEALER;
        else if (text == "meleedps")
            role = ROLE_MELEE_DPS;
        else if (text == "rangedps")
            role = ROLE_RANGE_DPS;
        else if (text == "auto")
            role = ROLE_INVALID;
        else
            return false;

        return true;
    }

    char const* GetRoleName(CombatBotRoles role)
    {
        switch (role)
        {
            case ROLE_TANK:      return "tank";
            case ROLE_HEALER:    return "healer";
            case ROLE_MELEE_DPS: return "meleedps";
            case ROLE_RANGE_DPS: return "rangedps";
            default:             return "auto";
        }
    }

    // A spec with no weight row of its own is still usable: the evaluator scores it against
    // another row for the class. That is a reasonable default and a poor surprise, so whoever
    // just typed the name hears about it now rather than wondering later why a member is
    // gearing like something else.
    void WarnAboutMissingWeights(ChatHandler* handler, uint8 classId, std::string const& spec)
    {
        if (spec.empty())
        {
            handler->SendSysMessage("RaidGuild: no spec set, so gear will be scored against the "
                "role's default weights.");
            return;
        }

        if (!sItemEvaluator.HasWeights(classId, spec))
            handler->PSendSysMessage("RaidGuild: no raidguild_stat_weight row for class %u spec "
                "'%s'; gear will be scored against another row for the class.",
                uint32(classId), spec.c_str());
    }

    // GenerateFreePlayerName only asks the name cache and the online players, which is enough for
    // a bot that is never saved but not for a roster row: add rejects a name that fails the
    // reserved and profanity checks or is already on the roster, and provision refuses one the
    // characters table already holds even when the cache has lost it.
    bool GenerateMemberName(std::string& name)
    {
        for (uint32 attempt = 0; attempt < 50; ++attempt)
        {
            name = sObjectMgr.GenerateFreePlayerName();
            if (!normalizePlayerName(name) || ObjectMgr::CheckPlayerName(name, true) != CHAR_NAME_SUCCESS)
                continue;
            if (sRaidGuildMgr.FindMember(name))
                continue;

            std::string escapedName = name;
            CharacterDatabase.escape_string(escapedName);
            std::unique_ptr<QueryResult> taken(CharacterDatabase.PQuery(
                "SELECT `guid` FROM `characters` WHERE `name` = '%s'", escapedName.c_str()));
            if (!taken)
                return true;
        }
        return false;
    }
}

// .raidguild add <name> <race> <class> [gender] [role] [subgroup] [spec]
// Authors a roster row. Creates no character; that is what provision is for, and keeping
// the two apart means a roster can be written out in full before anything touches the
// characters table.
//
// Role and spec are both here and are not the same thing. The role says what the member does in
// a raid and drives the AI's behaviour. The spec names a talent build and a stat weight row, so
// it is what decides how this member's gear is judged: two protection warriors have one role
// and could still be authored against different weights.
bool ChatHandler::HandleRaidGuildAddCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    uint32 race = 0;
    uint32 classId = 0;

    if (!nameStr || !ExtractUInt32(&args, race) || !ExtractUInt32(&args, classId))
    {
        SendSysMessage("Syntax: .raidguild add <name> <race> <class> [gender] [role] [subgroup] [spec]");
        SetSentErrorMessage(true);
        return false;
    }

    RaidGuildMember member;
    member.name = nameStr;
    if (!normalizePlayerName(member.name))
    {
        PSendSysMessage("RaidGuild: '%s' is not a usable character name.", nameStr);
        SetSentErrorMessage(true);
        return false;
    }

    member.race = uint8(race);
    member.classId = uint8(classId);

    uint32 gender = GENDER_MALE;
    ExtractUInt32(&args, gender);
    member.gender = uint8(gender);

    if (char* roleStr = ExtractArg(&args))
    {
        if (!ExtractRole(roleStr, member.role))
        {
            PSendSysMessage("RaidGuild: '%s' is not a role. Use tank, healer, meleedps, rangedps or auto.", roleStr);
            SetSentErrorMessage(true);
            return false;
        }
    }

    uint32 subGroup = 0;
    ExtractUInt32(&args, subGroup);
    member.subGroup = uint8(subGroup);

    if (char* specStr = ExtractLiteralArg(&args))
        member.spec = specStr;

    std::string error;
    if (!sRaidGuildMgr.AddMember(member, error))
    {
        PSendSysMessage("RaidGuild: cannot add '%s', %s.", member.name.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("added name=%s race=%u class=%u gender=%u role=%s subgroup=%u spec=%s",
        member.name.c_str(), uint32(member.race), uint32(member.classId), uint32(member.gender),
        GetRoleName(member.role), uint32(member.subGroup),
        member.spec.empty() ? "-" : member.spec.c_str());

    WarnAboutMissingWeights(this, member.classId, member.spec);
    return true;
}

// .raidguild spec <name> <spec>
// Renames the talent build and stat weight row a member is judged against, without taking it
// off the roster: removing a member to change one string would mean re-provisioning a character
// that has earned gear.
bool ChatHandler::HandleRaidGuildSpecCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    char* specStr = ExtractLiteralArg(&args);
    if (!nameStr || !specStr)
    {
        SendSysMessage("Syntax: .raidguild spec <name> <spec|->");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);

    // "-" is how the roster prints no spec, so it is also how one is cleared.
    std::string spec = strcmp(specStr, "-") == 0 ? "" : specStr;

    std::string error;
    if (!sRaidGuildMgr.SetMemberSpec(name, spec, error))
    {
        PSendSysMessage("RaidGuild: cannot set the spec for '%s', %s.", name.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("spec name=%s spec=%s", name.c_str(), specStr);

    if (RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name))
        WarnAboutMissingWeights(this, pMember->classId, pMember->spec);

    // Deliberately not applied to a member already in the world. Its gear was chosen under the
    // old weights, and re-optimising here would let a roster edit reshuffle a raid mid-run.
    return true;
}

// .raidguild remove <name>
// Takes a member off the roster and leaves its character alone.
bool ChatHandler::HandleRaidGuildRemoveCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    if (!nameStr)
    {
        SendSysMessage("Syntax: .raidguild remove <name>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);

    std::string error;
    if (!sRaidGuildMgr.RemoveMember(name, error))
    {
        PSendSysMessage("RaidGuild: cannot remove '%s', %s.", name.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("removed name=%s", name.c_str());
    return true;
}

// .raidguild list [randomname]
// The whole roster and how much of it exists as characters. With randomname, instead one unused
// name for a new member, drawn from the generator spawned party bots are named by.
bool ChatHandler::HandleRaidGuildListCommand(char* args)
{
    if (char* option = ExtractArg(&args))
    {
        if (strcmp(option, "randomname") != 0)
        {
            SendSysMessage("Syntax: .raidguild list [randomname]");
            SetSentErrorMessage(true);
            return false;
        }

        std::string name;
        if (!GenerateMemberName(name))
        {
            SendSysMessage("RaidGuild: no unused name came up, try again.");
            SetSentErrorMessage(true);
            return false;
        }

        PSendSysMessage("randomname name=%s", name.c_str());
        return true;
    }

    std::vector<RaidGuildMember> const& roster = sRaidGuildMgr.GetRoster();

    uint32 provisioned = 0;
    for (RaidGuildMember const& member : roster)
    {
        if (member.IsProvisioned())
            provisioned++;

        PSendSysMessage("member name=%s race=%u class=%u gender=%u role=%s subgroup=%u lootgroup=%u guid=%u account=%u spec=%s online=%u",
            member.name.c_str(), uint32(member.race), uint32(member.classId), uint32(member.gender),
            GetRoleName(member.role), uint32(member.subGroup), uint32(member.lootGroup),
            member.guid, member.accountId, member.spec.empty() ? "-" : member.spec.c_str(),
            sRaidGuildMgr.FindSummonedMember(member) ? 1 : 0);
    }

    PSendSysMessage("roster members=%u provisioned=%u", uint32(roster.size()), provisioned);
    return true;
}

// .raidguild provision [name]
// Creates the characters the roster describes, or just the one named. Provisioning a member
// that already has a character is a no-op, so this is the normal way to bring a roster up to
// date rather than something to run once.
bool ChatHandler::HandleRaidGuildProvisionCommand(char* args)
{
    if (char* nameStr = ExtractArg(&args))
    {
        std::string name = nameStr;
        normalizePlayerName(name);

        std::string error;
        if (!sRaidGuildMgr.ProvisionMember(name, error))
        {
            PSendSysMessage("RaidGuild: cannot provision '%s', %s.", name.c_str(), error.c_str());
            SetSentErrorMessage(true);
            return false;
        }

        RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
        PSendSysMessage("provisioned name=%s guid=%u account=%u", name.c_str(),
            pMember ? pMember->guid : 0, pMember ? pMember->accountId : 0);
        return true;
    }

    // Names are collected first because provisioning writes to the roster it is iterating.
    std::vector<std::string> names;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
        if (!member.IsProvisioned())
            names.push_back(member.name);

    uint32 created = 0;
    uint32 failed = 0;
    for (std::string const& name : names)
    {
        std::string error;
        if (sRaidGuildMgr.ProvisionMember(name, error))
        {
            created++;
            continue;
        }

        // Reported per member and not fatal to the run. A roster is forty rows and one bad
        // race and class pair among them should not leave the other thirty-nine uncreated,
        // which is the failure mode that makes a batch command useless.
        failed++;
        PSendSysMessage("RaidGuild: cannot provision '%s', %s.", name.c_str(), error.c_str());
    }

    PSendSysMessage("provision created=%u failed=%u already=%u", created, failed,
        uint32(sRaidGuildMgr.GetRoster().size() - names.size()));
    return true;
}

// The leader is named rather than taken from the session, because the harness drives every
// one of these over SOAP where there is no session player to take it from. An in-game caller
// may still leave it off and mean itself.
Player* ChatHandler::RaidGuildResolveLeader(char** args)
{
    if (char* nameStr = ExtractArg(args))
    {
        std::string name = nameStr;
        normalizePlayerName(name);

        Player* pLeader = ObjectAccessor::FindPlayerByName(name.c_str());
        if (!pLeader || !pLeader->IsInWorld())
        {
            PSendSysMessage("RaidGuild: '%s' is not in the world.", name.c_str());
            return nullptr;
        }

        return pLeader;
    }

    if (Player* pSelf = GetSession() ? GetSession()->GetPlayer() : nullptr)
        return pSelf;

    SendSysMessage("RaidGuild: expected the name of a character to summon to.");
    return nullptr;
}

// .raidguild summon <leader> [name...]
// Brings the roster, or the members named, into the world around the named character. The
// group is made before anyone is summoned so that the arriving members find it rather than
// race each other to create it.
bool ChatHandler::HandleRaidGuildSummonCommand(char* args)
{
    Player* pLeader = RaidGuildResolveLeader(&args);
    if (!pLeader)
    {
        SetSentErrorMessage(true);
        return false;
    }

    std::vector<std::string> names;
    while (char* nameStr = ExtractArg(&args))
    {
        std::string name = nameStr;
        normalizePlayerName(name);
        names.push_back(name);
    }

    if (names.empty())
    {
        for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
            if (member.IsProvisioned() && !sRaidGuildMgr.FindSummonedMember(member))
                names.push_back(member.name);
    }

    // Sized for what the group is about to hold, not for what is being added now, so that
    // summoning the second half of a raid one member at a time does not leave a party that
    // has to be promoted partway through.
    //
    // A member already in the group is not added to it. A group keeps its offline members, so after
    // a restart everyone being summoned back is already counted, and counting them again turned a
    // returning party of five into a raid.
    Group const* pGroup = pLeader->GetGroup();
    uint32 expected = pGroup ? pGroup->GetMembersCount() : 1;
    for (std::string const& name : names)
    {
        RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
        if (!pGroup || !pMember || !pMember->IsProvisioned() ||
            !pGroup->IsMember(ObjectGuid(HIGHGUID_PLAYER, pMember->guid)))
            ++expected;
    }

    std::string error;
    if (!sRaidGuildMgr.PrepareGroup(pLeader, expected, error))
    {
        PSendSysMessage("RaidGuild: cannot summon to '%s', %s.", pLeader->GetName(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    uint32 summoned = 0;
    uint32 failed = 0;
    for (std::string const& name : names)
    {
        if (sRaidGuildMgr.SummonMember(name, pLeader, error))
        {
            summoned++;
            continue;
        }

        failed++;
        PSendSysMessage("RaidGuild: cannot summon '%s', %s.", name.c_str(), error.c_str());
    }

    PSendSysMessage("summon leader=%s summoned=%u failed=%u", pLeader->GetName(), summoned, failed);
    return true;
}

// .raidguild dismiss [name...]
// Logs members out, which is also what saves them. Reports how many were asked to go, not
// how many have gone; use .raidguild status to wait for that.
bool ChatHandler::HandleRaidGuildDismissCommand(char* args)
{
    std::vector<std::string> names;
    while (char* nameStr = ExtractArg(&args))
    {
        std::string name = nameStr;
        normalizePlayerName(name);
        names.push_back(name);
    }

    if (names.empty())
    {
        for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
            if (sRaidGuildMgr.FindSummonedMember(member))
                names.push_back(member.name);
    }

    uint32 dismissed = 0;
    uint32 failed = 0;
    for (std::string const& name : names)
    {
        std::string error;
        if (sRaidGuildMgr.DismissMember(name, error))
        {
            dismissed++;
            continue;
        }

        failed++;
        PSendSysMessage("RaidGuild: cannot dismiss '%s', %s.", name.c_str(), error.c_str());
    }

    PSendSysMessage("dismiss dismissed=%u failed=%u", dismissed, failed);
    return true;
}

// .raidguild rez [member]
// Brings every dead member of the group back at full health and mana: the group of whoever types
// it, or of the named member from the console. Where they died, unless a living boss is within a
// hundred yards of anyone dead -- a wipe on Garr revived the raid inside his room, and the next
// pull started where the last one failed. Then everyone comes back together on the way they came
// in, the first point eighty yards from every boss along the navmesh path from the boss to the
// instance entrance, which is ground the raid has already cleared; at the entrance itself when
// the path does not get that far. Typed into raid or party
// chat it works while dead -- the server reads commands before it refuses a ghost's Say -- so a
// wipe no longer needs somebody else to bring the raid back.
//
// .raidguild rez <spot> [member] brings the dead back at a named regroup spot instead, whatever is
// nearby. The spots are places a raid has stood between pulls and found safe.
struct RaidGuildRezSpot
{
    char const* name;
    uint32 mapId;
    float x, y, z;
    // Used without being named when this is the living boss near the dead. Zero for by name only.
    uint32 bossEntry;
};

static RaidGuildRezSpot const s_rezSpots[] =
{
    // Molten Core: the causeway north of Shazzrah's plateau, where the raid stood waiting to pull
    // Baron Geddon. Seventy three yards from the nearest point of his patrol, and the trash on
    // the way in is cleared by then.
    { "geddon", 409, 700.13f, -718.01f, -209.34f, 0 },
    // Molten Core: the approach west of Majordomo Executus's chamber, where the raid stood waiting
    // to pull him. About seventy yards from his nearest add.
    { "majordomo", 409, 680.98f, -1190.27f, -121.47f, 0 },
    // Molten Core: north of Ragnaros, seventy seven yards from his centre, where the raid leader
    // chose to regroup. He stays up after a wipe and pulls anybody within twenty three yards; the
    // first version of this spot was twenty three yards out and pulled him on the rez, and the
    // second was on a lava surface a path search had reported as floor.
    { "ragnaros", 409, 846.54f, -755.20f, -224.17f, 0 },
    // Zul'Gurub: the south end of Hakkar's own platform, forty six yards from where he stands, where
    // the raid waits for the pull. He notices people at about twenty three. The point fifty five yards
    // clear of him on the way in is down the stairs, among the packs at the foot of them.
    { "hakkar", 309, -11787.0f, -1695.0f, 52.90f, 14834 },
};
// How near a spot its boss may stand for the rez to use it unasked. Hakkar is walked about his platform.
static float const REZ_SPOT_BOSS_CLEAR = 35.0f;

bool ChatHandler::HandleRaidGuildRezCommand(char* args)
{
    RaidGuildRezSpot const* pSpot = nullptr;
    std::string rest = (args && *args) ? args : "";
    {
        std::string first = rest.substr(0, rest.find(' '));
        std::transform(first.begin(), first.end(), first.begin(), ::tolower);
        for (RaidGuildRezSpot const& spot : s_rezSpots)
        {
            if (first == spot.name)
            {
                pSpot = &spot;
                rest = rest.find(' ') == std::string::npos ? "" : rest.substr(rest.find(' ') + 1);
                break;
            }
        }
    }

    Player* pAnchor = nullptr;
    if (!rest.empty())
    {
        std::string name = rest;
        while (!name.empty() && name.back() == ' ')
            name.pop_back();
        while (!name.empty() && name.front() == ' ')
            name.erase(name.begin());
        normalizePlayerName(name);
        pAnchor = ObjectAccessor::FindPlayerByName(name.c_str());
    }
    else if (m_session)
        pAnchor = m_session->GetPlayer();

    if (pSpot && pAnchor && pAnchor->IsInWorld() && pAnchor->GetMapId() != pSpot->mapId)
    {
        PSendSysMessage("RaidGuild: the '%s' spot is in map %u, and %s is in map %u.",
                        pSpot->name, pSpot->mapId, pAnchor->GetName(), pAnchor->GetMapId());
        SetSentErrorMessage(true);
        return false;
    }

    if (!pAnchor || !pAnchor->IsInWorld())
    {
        SendSysMessage("Syntax: .raidguild rez [geddon|majordomo|ragnaros|hakkar] [member] -- from the console, name somebody in the group.");
        SetSentErrorMessage(true);
        return false;
    }

    std::vector<Player*> members;
    if (Group* pGroup = pAnchor->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
            if (Player* pMember = itr->getSource())
                members.push_back(pMember);
    }
    else
        members.push_back(pAnchor);

    static float const REZ_BOSS_SEARCH = 100.0f;
    static float const REZ_CLEAR_OF_BOSS = 55.0f;

    // The living bosses near anyone dead.
    std::vector<Creature*> bosses;
    for (Player* pMember : members)
    {
        if (!pMember->IsInWorld() || pMember->IsAlive() || pMember->IsBeingTeleported())
            continue;
        std::list<Unit*> nearby;
        pMember->GetEnemyListInRadiusAround(pMember, REZ_BOSS_SEARCH, nearby);
        for (Unit* pUnit : nearby)
        {
            Creature* pBoss = pUnit ? pUnit->ToCreature() : nullptr;
            if (pBoss && pBoss->IsAlive() && pBoss->IsWorldBoss() &&
                std::find(bosses.begin(), bosses.end(), pBoss) == bosses.end())
                bosses.push_back(pBoss);
        }
    }

    bool moved = false;
    float safeX = 0.0f, safeY = 0.0f, safeZ = 0.0f;
    char const* where = "where they stand";
    if (pSpot)
    {
        safeX = pSpot->x; safeY = pSpot->y; safeZ = pSpot->z;
        moved = true;
        where = "at the named spot";
    }
    else if (!bosses.empty())
    {
        // The boss's own spot, once he has given up or is on his way home. Not in the middle of a
        // fight, which may be on top of it.
        for (RaidGuildRezSpot const& spot : s_rezSpots)
        {
            Creature const* pBoss = bosses.front();
            if (!spot.bossEntry || bosses.size() != 1 || pBoss->GetEntry() != spot.bossEntry ||
                pBoss->GetMapId() != spot.mapId || pBoss->GetMap() != pAnchor->GetMap())
                continue;
            if (!pBoss->IsInEvadeMode() &&
               (pBoss->IsInCombat() || pBoss->GetDistance2d(spot.x, spot.y) < REZ_SPOT_BOSS_CLEAR))
                continue;
            safeX = spot.x; safeY = spot.y; safeZ = spot.z;
            moved = true;
            where = "at the edge of the boss's platform";
            break;
        }

        auto const clearOfBosses = [&bosses](float x, float y)
        {
            for (Creature const* pBoss : bosses)
                if (pBoss->GetDistance2d(x, y) < REZ_CLEAR_OF_BOSS)
                    return false;
            return true;
        };

        // Whoever asked, when they are standing somewhere safe near the fight: that is where the
        // raid regroups for the next pull, and it is the one place known to be clear of trash.
        if (!moved && pAnchor->IsAlive() && pAnchor->IsInWorld() && !pAnchor->IsBeingTeleported() &&
            pAnchor->GetMap() == bosses.front()->GetMap() && !pAnchor->IsInCombat() &&
            clearOfBosses(pAnchor->GetPositionX(), pAnchor->GetPositionY()) &&
            bosses.front()->GetDistance2d(pAnchor) <= 2.0f * REZ_BOSS_SEARCH)
        {
            pAnchor->GetPosition(safeX, safeY, safeZ);
            moved = true;
            where = "beside you";
        }

        AreaTriggerTeleport const* pEntrance = moved ? nullptr : sObjectMgr.GetMapEntranceTrigger(pAnchor->GetMapId());
        if (pEntrance)
        {
            WorldLocation const& dest = pEntrance->destination;
            Creature* pBoss = bosses.front();
            PathInfo path(pBoss);
            path.setPathLengthLimit(1000.0f);
            path.calculate(dest.x, dest.y, dest.z);
            if (!(path.getPathType() & PATHFIND_NOPATH))
            {
                // Along each leg in two yard steps, not corner to corner. The legs of a path
                // through Molten Core's corridors run for a hundred yards and more, so the first
                // corner clear of Garr was all the way back at the entrance.
                auto const& points = path.getPath();
                for (size_t i = 1; i < points.size() && !moved; ++i)
                {
                    float const lx = points[i].x - points[i - 1].x;
                    float const ly = points[i].y - points[i - 1].y;
                    float const lz = points[i].z - points[i - 1].z;
                    float const len = std::sqrt(lx * lx + ly * ly);
                    uint32 const steps = std::max(1u, uint32(len / 2.0f));
                    for (uint32 s = 1; s <= steps; ++s)
                    {
                        float const f = float(s) / float(steps);
                        float x = points[i - 1].x + lx * f;
                        float y = points[i - 1].y + ly * f;
                        if (!clearOfBosses(x, y))
                            continue;
                        float z = points[i - 1].z + lz * f;
                        pBoss->UpdateAllowedPositionZ(x, y, z);
                        safeX = x; safeY = y; safeZ = z;
                        moved = true;
                        where = "on the way in, clear of the boss";
                        break;
                    }
                }
            }
            if (!moved)
            {
                safeX = dest.x; safeY = dest.y; safeZ = dest.z;
                moved = true;
                where = "at the instance entrance";
            }
        }
    }

    uint32 revived = 0;
    for (Player* pMember : members)
    {
        if (!pMember->IsInWorld() || pMember->IsAlive() || pMember->IsBeingTeleported())
            continue;
        pMember->ResurrectPlayer(1.0f);
        pMember->SpawnCorpseBones();
        if (moved && (!pSpot || pMember->GetMapId() == pSpot->mapId))
            pMember->NearTeleportTo(safeX, safeY, safeZ, pMember->GetOrientation());
        ++revived;
    }

    PSendSysMessage("rez: %u of %u brought back %s.", revived, uint32(members.size()), where);
    return true;
}

// .raidguild status
// Who is actually in the world and where the group put them. Logging out takes a while and
// joining a group takes a couple of seconds, so anything waiting on either needs to be able
// to ask rather than assume.
// .raidguild status ready: one line saying whether the raid can pull. Majordomo on 2026-12-26 was
// pulled with the healers at 75 percent mana, against 86 on the kill four days before; they were
// dry at 60 seconds instead of 140, and the fight was lost there. Healers want 95, other mana users
// 80; the dead and anyone still in combat are named too.
static void ReportRaidGuildReady(ChatHandler* handler)
{
    std::string lowHealers, lowCasters, dead, fighting;
    uint32 healers = 0, minHealer = 100, minHealerSum = 0;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
    {
        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(member);
        if (!pPlayer || !pPlayer->IsInWorld())
            continue;
        if (!pPlayer->IsAlive())
        {
            dead += " " + member.name;
            continue;
        }
        if (pPlayer->IsInCombat())
            fighting += " " + member.name;
        if (pPlayer->GetPowerType() != POWER_MANA || !pPlayer->GetMaxPower(POWER_MANA))
            continue;
        uint32 const pct = pPlayer->GetPower(POWER_MANA) * 100 / pPlayer->GetMaxPower(POWER_MANA);
        if (member.role == ROLE_HEALER)
        {
            ++healers;
            minHealerSum += pct;
            minHealer = std::min(minHealer, pct);
            if (pct < 95)
                lowHealers += " " + member.name + "=" + std::to_string(pct);
        }
        else if (pct < 80)
            lowCasters += " " + member.name + "=" + std::to_string(pct);
    }
    // No healer in the world is not a raid ready to pull: right after a restart this said YES.
    bool const ready = healers && lowHealers.empty() && lowCasters.empty() && dead.empty() && fighting.empty();
    handler->PSendSysMessage("ready %s healers=%u healer_mana_min=%u healer_mana_avg=%u",
        ready ? "YES" : "NO", healers, healers ? minHealer : 0, healers ? minHealerSum / healers : 0);
    if (!lowHealers.empty())
        handler->PSendSysMessage("  healers under 95:%s", lowHealers.c_str());
    if (!lowCasters.empty())
        handler->PSendSysMessage("  casters under 80:%s", lowCasters.c_str());
    if (!dead.empty())
        handler->PSendSysMessage("  dead:%s", dead.c_str());
    if (!fighting.empty())
        handler->PSendSysMessage("  in combat:%s", fighting.c_str());
}

bool ChatHandler::HandleRaidGuildStatusCommand(char* args)
{
    if (args && strcmp(args, "ready") == 0)
    {
        ReportRaidGuildReady(this);
        return true;
    }

    uint32 online = 0;
    uint32 grouped = 0;

    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
    {
        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(member);
        if (!pPlayer)
            continue;

        online++;

        Group* pGroup = pPlayer->GetGroup();
        if (pGroup)
            grouped++;

        // Reported one based to match how the roster asks for it, and as zero for a member
        // that is in a party, where subgroups do not exist.
        uint32 subGroup = 0;
        if (pGroup && pGroup->isRaidGroup())
        {
            uint8 const slot = pGroup->GetMemberGroup(pPlayer->GetObjectGuid());
            if (slot < MAX_RAID_SUBGROUPS)
                subGroup = uint32(slot) + 1;
        }

        // The guild is reported from the character rather than from the guild tables,
        // because the question it answers is whether an offline bulk add actually reaches
        // a member when it next logs in, which is a different claim from the row existing.
        PSendSysMessage("summoned name=%s guid=%u inworld=%u level=%u map=%u instance=%u group=%u raid=%u subgroup=%u wanted=%u guild=%u binds=%u",
            member.name.c_str(), member.guid, pPlayer->IsInWorld() ? 1 : 0,
            pPlayer->GetLevel(), pPlayer->GetMapId(), pPlayer->GetInstanceId(),
            pGroup ? 1 : 0, (pGroup && pGroup->isRaidGroup()) ? 1 : 0,
            subGroup, uint32(member.subGroup), pPlayer->GetGuildId(),
            sRaidGuildMgr.CountMemberBinds(member));
    }

    PSendSysMessage("status online=%u grouped=%u", online, grouped);
    return true;
}

// .raidguild guild <name> [founder]
// Finds or founds the guild and puts the whole provisioned roster in it. Idempotent, so it
// is the way to bring a guild up to date after adding members rather than something to run
// once. A guild name with spaces has to be quoted.
bool ChatHandler::HandleRaidGuildGuildCommand(char* args)
{
    char* guildStr = ExtractQuotedOrLiteralArg(&args);
    if (!guildStr)
    {
        SendSysMessage("Syntax: .raidguild guild <name> [founder]");
        SetSentErrorMessage(true);
        return false;
    }

    std::string guildName = guildStr;

    // Only needed when the guild does not exist yet, so a missing or offline founder is
    // not refused here: adding to a guild that is already there needs nobody in the world.
    Player* pFounder = nullptr;
    if (char* founderStr = ExtractArg(&args))
    {
        std::string founderName = founderStr;
        normalizePlayerName(founderName);
        pFounder = ObjectAccessor::FindPlayerByName(founderName.c_str());
    }
    else
    {
        for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
        {
            Player* pSummoned = sRaidGuildMgr.FindSummonedMember(member);
            if (pSummoned && pSummoned->IsInWorld() && !pSummoned->GetGuildId())
            {
                pFounder = pSummoned;
                break;
            }
        }
    }

    uint32 added = 0;
    uint32 failed = 0;
    std::string error;
    if (!sRaidGuildMgr.FormGuild(guildName, pFounder, added, failed, error))
    {
        PSendSysMessage("RaidGuild: cannot form guild '%s', %s.", guildName.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    Guild* pGuild = sGuildMgr.GetGuildByName(guildName);
    PSendSysMessage("guild name=%s id=%u added=%u failed=%u members=%u", guildName.c_str(),
        pGuild ? pGuild->GetId() : 0, added, failed,
        pGuild ? uint32(pGuild->GetMemberSize()) : 0);
    return true;
}

// .raidguild attune <leader> [name]
// Gives the summoned roster every quest and item an instance doorway asks for that the named
// character already has. Entry conditions are checked against each entering player, so the
// human earns access once and the guild inherits it rather than running the chain forty more
// times. Members have to be in the world, since what is being copied is character state.
bool ChatHandler::HandleRaidGuildAttuneCommand(char* args)
{
    Player* pLeader = RaidGuildResolveLeader(&args);
    if (!pLeader)
    {
        SetSentErrorMessage(true);
        return false;
    }

    std::string only;
    if (char* nameStr = ExtractArg(&args))
    {
        only = nameStr;
        normalizePlayerName(only);
    }

    uint32 granted = 0;
    uint32 touched = 0;
    uint32 offline = 0;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
    {
        if (!only.empty() && member.name != only)
            continue;

        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(member);
        if (!pPlayer || !pPlayer->IsInWorld())
        {
            if (member.IsProvisioned())
                offline++;
            continue;
        }

        touched++;
        granted += sRaidGuildMgr.MirrorAttunements(pLeader, pPlayer);
    }

    PSendSysMessage("attune leader=%s members=%u granted=%u offline=%u",
        pLeader->GetName(), touched, granted, offline);
    return true;
}

// .raidguild resetbinds [name]
// Drops the roster's personal instance binds. Weekly resets and experimentation leave stale
// ones behind, and a stale bind is not a cosmetic problem: a member carrying one for the map
// the raid is entering meets MANGOS_ASSERT at the door rather than an error message.
bool ChatHandler::HandleRaidGuildResetBindsCommand(char* args)
{
    std::string only;
    if (char* nameStr = ExtractArg(&args))
    {
        only = nameStr;
        normalizePlayerName(only);

        if (!sRaidGuildMgr.FindMember(only))
        {
            PSendSysMessage("RaidGuild: '%s' is not on the roster.", only.c_str());
            SetSentErrorMessage(true);
            return false;
        }
    }

    uint32 cleared = 0;
    uint32 touched = 0;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
    {
        if (!only.empty() && member.name != only)
            continue;

        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(member);
        uint32 const dropped = sRaidGuildMgr.ClearMemberBinds(
            member, pPlayer ? pPlayer->GetGroup() : nullptr);

        if (dropped)
            touched++;

        cleared += dropped;
    }

    PSendSysMessage("resetbinds members=%u cleared=%u", touched, cleared);
    return true;
}

// Traveler's Backpack: sixteen slots and not soulbound.
static constexpr uint32 RAIDGUILD_BAG_ENTRY = 4500;

// Bring a potion stack back up to a full one, and answer how many the member carries after.
//
// StockProvisionConsumables only hands a stack over when none is carried, which is right at
// summon and wrong for a restock button: a member down to one potion would be skipped and run dry
// a pull later. Topping up to the stack rather than adding a stack also means pressing the button
// twice changes nothing the second time.
static uint32 TopUpPotion(Player* pPlayer, uint32 itemId, uint32 stack)
{
    if (!itemId)
        return 0;

    uint32 const have = pPlayer->GetItemCount(itemId);
    if (have >= stack)
        return have;

    uint32 const missing = stack - have;
    ItemPosCountVec dest;
    if (pPlayer->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, missing) == EQUIP_ERR_OK)
        pPlayer->StoreNewItem(dest, itemId, true, Item::GenerateItemRandomPropertyId(itemId));

    return pPlayer->GetItemCount(itemId);
}

RaidGuildOutfitResult OutfitBotForLevel(Player* pPlayer, CombatBotBaseAI* pAI, bool reset, bool topTier)
{
    auto countEmpty = [](Player* pPlayer)
    {
        uint32 empty = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD &&
                !pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                empty++;
        return empty;
    };

    RaidGuildOutfitResult result;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;

        Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem || (!reset && pItem->GetProto()->Quality > ITEM_QUALITY_NORMAL))
            continue;

        pPlayer->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
        result.cleared++;
    }

    uint32 const emptyBefore = countEmpty(pPlayer);
    pAI->EquipRandomGearInEmptySlots(pAI->GetStatWeights(), topTier);

    // A proficiency the fill has just learned starts its skill at one.
    pPlayer->UpdateSkillsToMaxSkillsForLevel();

    // A member keeps what it wins, so it needs room to carry it: a full backpack sends the
    // next win to the mailbox, which a bot never opens.
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        if (pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, bag))
            continue;

        uint16 dest = 0;
        if (pPlayer->CanEquipNewItem(bag, dest, RAIDGUILD_BAG_ENTRY, false) == EQUIP_ERR_OK &&
            pPlayer->EquipNewItem(dest, RAIDGUILD_BAG_ENTRY, true))
            result.bags++;
    }

    pAI->EquipOrUseNewItem();
    pAI->ApplyProvisionEnchants();
    result.empty = countEmpty(pPlayer);
    result.filled = emptyBefore - result.empty;
    return result;
}

// One chosen item put on a member, in the slot it is worn in, with whatever was there moved to the
// bags. Empty on success, otherwise why not.
static std::string EquipChosenItem(Player* pPlayer, uint32 itemId)
{
    ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(itemId);
    if (!pProto)
        return "there is no such item";

    uint8 const slot = pPlayer->FindEquipSlot(pProto, NULL_SLOT, true);
    if (slot == NULL_SLOT)
        return "it has no slot to wear that in";

    if (Item* pOld = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
    {
        ItemPosCountVec dest;
        uint8 bagSlot = 0;
        if (pPlayer->CanStoreItem(NULL_BAG, NULL_SLOT, dest, pOld, bagSlot, false) != EQUIP_ERR_OK)
            return "there is no bag room for what it wears there now";

        pPlayer->RemoveItem(INVENTORY_SLOT_BAG_0, slot, true);
        pPlayer->StoreItem(dest, pOld, true);
    }

    uint16 dest = 0;
    InventoryResult const result = pPlayer->CanEquipNewItem(slot, dest, itemId, false);
    if (result != EQUIP_ERR_OK)
        return "it cannot wear that (inventory result " + std::to_string(uint32(result)) + ")";

    if (!pPlayer->EquipNewItem(dest, itemId, true))
        return "equipping it failed";

    pPlayer->SaveToDB();
    return std::string();
}

// .raidguild outfit [name] [reset] [top]
// .raidguild outfit <name> item <entry>
// .raidguild outfit [name] restock
//
// The second form puts that one item on the member instead of filling gaps, for a pick the
// optimiser would not make by itself: a main hand to go with a held off-hand just won.
//
// The third refills consumables and nothing else: whatever the member is missing, then health and
// mana potions up to a full stack. Summon does this once and a long run spends it, so this is the
// way back without dismissing and re-summoning. It is allowed in combat, unlike a refit.

// Dresses summoned members for their level. White gear comes off, every empty slot is filled with
// the best item in the level band for the member's spec, and every empty bag slot gets a bag.
// Anything better than white stays where it is, so this only ever fills gaps and is safe to run on
// a member that has earned gear.
//
// `reset` takes everything worn off first, whatever its quality, and destroys it rather than
// bagging it: kept in a bag, a second copy of a ring would simply be put back on by the optimiser
// afterwards. That is for a member whose gear was chosen by older, worse rules. Bags are untouched.
//
// At max level the default is the pre-raid set: blue at most, item level 64 at most, which is the
// five man dungeon blues. Anything above that is `top`.
//
// `top` dresses as the best geared character of the level rather than a typical one, for the member
// the raid leans on: the best piece in each slot, blue wherever there is one, and item level up to
// the band above. Not remembered, so a later reset of that member has to say it again.
bool ChatHandler::HandleRaidGuildOutfitCommand(char* args)
{
    std::string only;
    bool reset = false;
    bool topTier = false;
    bool restock = false;
    uint32 chosenItem = 0;
    for (char* arg = ExtractArg(&args); arg; arg = ExtractArg(&args))
    {
        if (strcmp(arg, "reset") == 0)
        {
            reset = true;
            continue;
        }

        if (strcmp(arg, "restock") == 0)
        {
            restock = true;
            continue;
        }

        if (strcmp(arg, "item") == 0)
        {
            char* idStr = ExtractArg(&args);
            chosenItem = idStr ? uint32(atoi(idStr)) : 0;
            if (!chosenItem)
            {
                SendSysMessage("Syntax: .raidguild outfit <name> item <entry>");
                SetSentErrorMessage(true);
                return false;
            }
            continue;
        }

        if (strcmp(arg, "top") == 0)
        {
            topTier = true;
            continue;
        }

        only = arg;
        normalizePlayerName(only);

        if (!sRaidGuildMgr.FindMember(only))
        {
            PSendSysMessage("RaidGuild: '%s' is not on the roster.", only.c_str());
            SetSentErrorMessage(true);
            return false;
        }
    }

    if (chosenItem)
    {
        RaidGuildMember const* pMember = only.empty() ? nullptr : sRaidGuildMgr.FindMember(only);
        Player* pPlayer = pMember ? sRaidGuildMgr.FindSummonedMember(*pMember) : nullptr;
        if (!pPlayer || !pPlayer->IsInWorld())
        {
            SendSysMessage("RaidGuild: name a summoned member to put the item on.");
            SetSentErrorMessage(true);
            return false;
        }

        if (pPlayer->IsInCombat())
        {
            PSendSysMessage("RaidGuild: '%s' is in combat.", only.c_str());
            SetSentErrorMessage(true);
            return false;
        }

        std::string const error = EquipChosenItem(pPlayer, chosenItem);
        if (!error.empty())
        {
            PSendSysMessage("RaidGuild: cannot put %u on '%s', %s.", chosenItem, only.c_str(), error.c_str());
            SetSentErrorMessage(true);
            return false;
        }

        PSendSysMessage("outfit name=%s item=%u equipped=1", only.c_str(), chosenItem);
        return true;
    }

    uint32 outfitted = 0;
    uint32 skipped = 0;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
    {
        if (!only.empty() && member.name != only)
            continue;

        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(member);
        PlayerBotEntry const* pEntry = pPlayer ? pPlayer->GetSession()->GetBot() : nullptr;
        CombatBotBaseAI* pAI = pEntry ? dynamic_cast<CombatBotBaseAI*>(pEntry->ai.get()) : nullptr;
        if (!pPlayer || !pPlayer->IsInWorld() || !pAI)
        {
            if (!only.empty())
                PSendSysMessage("RaidGuild: '%s' is not in the world.", member.name.c_str());
            skipped++;
            continue;
        }

        // Restock puts consumables in the bags and touches nothing worn, so unlike a refit it
        // is fine mid-run: the moment a healer runs dry is the moment it is wanted. The bags are
        // also all it needs, so it does not ask for stat weights.
        if (restock)
        {
            pAI->StockProvisionConsumables();

            uint32 const level = pPlayer->GetLevel();
            uint32 const health = TopUpPotion(pPlayer, GetBotHealthPotion(level), CB_POTION_STACK_SIZE);
            uint32 const mana = pPlayer->GetPowerType() == POWER_MANA ?
                TopUpPotion(pPlayer, GetBotManaPotion(level), CB_POTION_STACK_SIZE) : 0;
            uint32 const fire = TopUpPotion(pPlayer, GetBotFireProtectionPotion(level), CB_POTION_STACK_SIZE);

            PSendSysMessage("outfit name=%s level=%u restocked=1 mana=%u health=%u fire=%u",
                member.name.c_str(), level, mana, health, fire);
            outfitted++;
            continue;
        }

        // Armour cannot be changed in combat, so a slot cleared now could not be filled.
        if (pPlayer->IsInCombat())
        {
            PSendSysMessage("RaidGuild: '%s' is in combat.", member.name.c_str());
            skipped++;
            continue;
        }

        // Without weights the fill falls back to a random draw that includes PvP gear.
        StatWeights const* pWeights = pAI->GetStatWeights();
        if (!pWeights)
        {
            PSendSysMessage("RaidGuild: '%s' has no stat weights to choose gear by.", member.name.c_str());
            skipped++;
            continue;
        }

        RaidGuildOutfitResult const result = OutfitBotForLevel(pPlayer, pAI, reset, topTier);
        PSendSysMessage("outfit name=%s level=%u cleared=%u filled=%u empty=%u bags=%u",
            member.name.c_str(), pPlayer->GetLevel(), result.cleared, result.filled, result.empty,
            result.bags);
        outfitted++;
    }

    PSendSysMessage("outfit members=%u skipped=%u", outfitted, skipped);
    return true;
}

namespace
{
// The nearest chest that has already been opened, measured from whoever gave the order.
//
// Opened rather than merely present, so a lock still means something: a bot told to loot a
// coffer nobody had the key for would otherwise empty it without one.
class NearestOpenedChestCheck
{
    public:
        NearestOpenedChestCheck(WorldObject const& obj, float range) : i_obj(obj), i_range(range) {}
        WorldObject const& GetFocusObject() const { return i_obj; }
        bool operator()(GameObject* go)
        {
            if (go->GetGoType() != GAMEOBJECT_TYPE_CHEST || !go->isSpawned() ||
                go->getLootState() != GO_ACTIVATED || !i_obj.IsWithinDistInMap(go, i_range))
                return false;

            i_range = i_obj.GetDistance(go);
            return true;
        }

    private:
        WorldObject const& i_obj;
        float i_range;
};

uint32 constexpr RAIDGUILD_LOOT_SEARCH_RANGE = 10;
uint32 constexpr RAIDGUILD_LOOT_RETRY_MS = 700;
uint32 constexpr RAIDGUILD_LOOT_ATTEMPTS = 4;

void ReportLoot(ObjectGuid leaderGuid, std::string const& text)
{
    if (Player* pLeader = ObjectAccessor::FindPlayer(leaderGuid))
        ChatHandler(pLeader).SendSysMessage(text.c_str());
}

// Takes from the chest once the bot is standing at it. Scheduled on the bot rather than run from
// the command, because a near teleport only lands when the bot acknowledges it on its next update.
void TryLootChest(ObjectGuid botGuid, ObjectGuid chestGuid, ObjectGuid leaderGuid, uint32 itemId, uint32 attempt)
{
    Player* pBot = ObjectAccessor::FindPlayer(botGuid);
    if (!pBot || !pBot->IsInWorld() || !pBot->IsAlive())
        return ReportLoot(leaderGuid, "RaidGuild: the looter is gone or dead.");

    GameObject* pChest = pBot->GetMap()->GetGameObject(chestGuid);
    if (!pChest || pChest->getLootState() != GO_ACTIVATED)
        return ReportLoot(leaderGuid, "RaidGuild: the chest is gone or has been emptied.");

    // Following the leader can carry the bot back off the chest between the hop and the take,
    // so the hop is repeated rather than trusted.
    if (pBot->IsBeingTeleported() || !pChest->IsWithinDistInMap(pBot, INTERACTION_DISTANCE))
    {
        if (attempt >= RAIDGUILD_LOOT_ATTEMPTS)
            return ReportLoot(leaderGuid, std::string("RaidGuild: '") + pBot->GetName() + "' could not reach the chest.");

        if (!pBot->IsBeingTeleported())
        {
            float x, y, z;
            pChest->GetNearPoint(pBot, x, y, z, 0.0f, 1.0f, pChest->GetAngle(pBot));
            pBot->NearTeleportTo(x, y, z, pBot->GetAngle(pChest));
        }

        pBot->m_Events.AddLambdaEventAtOffset([=]()
        {
            TryLootChest(botGuid, chestGuid, leaderGuid, itemId, attempt + 1);
        }, RAIDGUILD_LOOT_RETRY_MS);
        return;
    }

    pBot->GetMotionMaster()->MoveIdle();

    WorldSession* pSession = pBot->GetSession();
    pBot->SendLoot(chestGuid, LOOT_CORPSE);
    if (pBot->GetLootGuid() != chestGuid)
        return ReportLoot(leaderGuid, std::string("RaidGuild: '") + pBot->GetName() + "' was refused the chest.");

    Loot& loot = pChest->loot;
    uint32 taken = 0;
    uint32 matched = 0;
    uint32 const maxSlot = loot.GetMaxSlotInLootFor(pBot->GetGUIDLow());
    for (uint32 slot = 0; slot < maxSlot; ++slot)
    {
        LootItem* pItem = loot.LootItemInSlot(slot, pBot->GetGUIDLow());
        if (!pItem || pItem->is_looted)
            continue;

        if (itemId && pItem->itemid != itemId)
            continue;

        ++matched;
        uint32 const before = pBot->GetItemCount(pItem->itemid, true);

        WorldPackets::Loot::AutoStoreLootItem take;
        take.lootSlot = uint8(slot);
        pSession->HandleAutostoreLootItemOpcode(take);

        if (pBot->GetItemCount(pItem->itemid, true) > before)
            ++taken;
    }

    if (!itemId && loot.gold)
    {
        NullClientPacket money(CMSG_LOOT_MONEY);
        pSession->HandleLootMoneyOpcode(money);
    }

    pSession->DoLootRelease(chestGuid);

    if (PlayerBotEntry const* pEntry = pSession->GetBot())
        if (CombatBotBaseAI* pAI = dynamic_cast<CombatBotBaseAI*>(pEntry->ai.get()))
            pAI->EquipOrUseNewItem();

    std::ostringstream oss;
    oss << "loot name=" << pBot->GetName() << " chest=" << pChest->GetGOInfo()->name
        << " matched=" << matched << " taken=" << taken;
    if (matched > taken)
        oss << " (bags full or the item is someone else's)";
    ReportLoot(leaderGuid, oss.str());
}
}

// .raidguild loot <name> [item]
// Sends a member to an already opened chest beside the player and has it take one item, given as
// a shift-click link or an entry, or everything when no item is named. Bind on pickup goes to the
// member, which is the point: nothing a player loots can be handed on afterwards.
bool ChatHandler::HandleRaidGuildLootCommand(char* args)
{
    Player* pLeader = m_session ? m_session->GetPlayer() : nullptr;
    if (!pLeader)
    {
        SendSysMessage("RaidGuild: loot is given in game, standing at the chest.");
        SetSentErrorMessage(true);
        return false;
    }

    char* nameStr = ExtractArg(&args);
    if (!nameStr)
    {
        SendSysMessage("Usage: .raidguild loot <member> [item link or entry]");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);

    uint32 itemId = 0;
    if (args && *args && !ExtractUint32KeyFromLink(&args, "Hitem", itemId))
    {
        SendSysMessage("RaidGuild: expected an item link or entry after the member's name.");
        SetSentErrorMessage(true);
        return false;
    }

    RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
    if (!pMember)
    {
        PSendSysMessage("RaidGuild: '%s' is not on the roster.", name.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    Player* pBot = sRaidGuildMgr.FindSummonedMember(*pMember);
    if (!pBot || !pBot->IsInWorld() || pBot->GetMap() != pLeader->GetMap())
    {
        PSendSysMessage("RaidGuild: '%s' is not here.", name.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    if (!pBot->IsAlive() || pBot->IsInCombat())
    {
        PSendSysMessage("RaidGuild: '%s' is %s.", name.c_str(), pBot->IsAlive() ? "in combat" : "dead");
        SetSentErrorMessage(true);
        return false;
    }

    GameObject* pChest = nullptr;
    NearestOpenedChestCheck check(*pLeader, float(RAIDGUILD_LOOT_SEARCH_RANGE));
    MaNGOS::GameObjectLastSearcher<NearestOpenedChestCheck> searcher(pChest, check);
    Cell::VisitGridObjects(pLeader, searcher, float(RAIDGUILD_LOOT_SEARCH_RANGE));
    if (!pChest)
    {
        PSendSysMessage("RaidGuild: no opened chest within %u yards. Open it first, then give the order.",
            RAIDGUILD_LOOT_SEARCH_RANGE);
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("loot name=%s chest=%s item=%u sent", pBot->GetName(), pChest->GetGOInfo()->name, itemId);
    TryLootChest(pBot->GetObjectGuid(), pChest->GetObjectGuid(), pLeader->GetObjectGuid(), itemId, 0);
    return true;
}

// .raidguild reload
// Rereads the roster table, for when it has been edited by hand underneath the server.
bool ChatHandler::HandleRaidGuildReloadCommand(char* /*args*/)
{
    sRaidGuildMgr.Load();
    PSendSysMessage("reloaded members=%u", uint32(sRaidGuildMgr.GetRoster().size()));
    return true;
}

namespace
{
    // Replies from a deferred job go to whoever gave the order, found again by guid because
    // the job runs a tick later and the session may have gone in between.
    void ReplyTo(ObjectGuid guid, std::string const& text)
    {
        if (Player* pPlayer = ObjectAccessor::FindPlayer(guid))
            ChatHandler(pPlayer).SendSysMessage(text.c_str());
    }

    void ReplyTo(ObjectGuid guid, std::vector<std::string> const& lines)
    {
        for (std::string const& line : lines)
            ReplyTo(guid, line);
    }

    std::string Format(char const* format, ...) ATTR_PRINTF(1, 2);
    std::string Format(char const* format, ...)
    {
        char buffer[1024];
        va_list ap;
        va_start(ap, format);
        vsnprintf(buffer, sizeof(buffer), format, ap);
        va_end(ap);
        return buffer;
    }

    PartyBotAI* GetMemberAI(Player* pPlayer)
    {
        PlayerBotEntry const* pEntry = pPlayer ? pPlayer->GetSession()->GetBot() : nullptr;
        return pEntry ? dynamic_cast<PartyBotAI*>(pEntry->ai.get()) : nullptr;
    }
}

// The player a deferred reply is for, or an empty guid from the console and SOAP. Those have
// no session to reply to later, so they are told the job was queued and nothing more.
ObjectGuid ChatHandler::RaidGuildReplyGuid()
{
    if (Player* pPlayer = GetSession() ? GetSession()->GetPlayer() : nullptr)
        return pPlayer->GetObjectGuid();

    SendSysMessage("RaidGuild: queued for the next world update.");
    return ObjectGuid();
}

// .raidguild set <name> role|subgroup|lootgroup <value>
// One field of a roster row. Role takes the names `.raidguild add` takes; subgroup is 0 for
// anywhere or 1 to 8, and moves a summoned member at once.
bool ChatHandler::HandleRaidGuildSetCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    char* fieldStr = ExtractArg(&args);
    char* valueStr = ExtractArg(&args);
    if (!nameStr || !fieldStr || !valueStr)
    {
        SendSysMessage("Syntax: .raidguild set <name> role|subgroup|lootgroup <value>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);
    std::string const field = fieldStr;
    std::string error;
    bool ok = false;

    if (field == "role")
    {
        CombatBotRoles role = ROLE_INVALID;
        if (!ExtractRole(valueStr, role))
        {
            SendSysMessage("RaidGuild: role is tank, healer, meleedps, rangedps or auto.");
            SetSentErrorMessage(true);
            return false;
        }
        ok = sRaidGuildMgr.SetMemberRole(name, role, error);
    }
    else if (field == "subgroup")
        ok = sRaidGuildMgr.SetMemberSubGroup(name, uint8(atoi(valueStr)), error);
    else if (field == "lootgroup")
        ok = sRaidGuildMgr.SetMemberLootGroup(name, uint8(atoi(valueStr)), error);
    else
        error = "the field is role, subgroup or lootgroup";

    if (!ok)
    {
        PSendSysMessage("RaidGuild: cannot set %s for '%s', %s.", field.c_str(), name.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("set name=%s field=%s value=%s", name.c_str(), field.c_str(), valueStr);
    return true;
}

// .raidguild subgroup <0-8> <name> [name...]
// Seats several members in one subgroup in one command, which is how a raid plan is written:
// one line per group rather than one per member.
bool ChatHandler::HandleRaidGuildSubgroupCommand(char* args)
{
    uint32 subGroup = 0;
    if (!ExtractUInt32(&args, subGroup) || subGroup > MAX_RAID_SUBGROUPS)
    {
        SendSysMessage("Syntax: .raidguild subgroup <0-8> <name> [name...]");
        SetSentErrorMessage(true);
        return false;
    }

    uint32 set = 0;
    uint32 failed = 0;
    while (char* nameStr = ExtractArg(&args))
    {
        std::string name = nameStr;
        normalizePlayerName(name);

        std::string error;
        if (sRaidGuildMgr.SetMemberSubGroup(name, uint8(subGroup), error))
        {
            set++;
            continue;
        }

        failed++;
        PSendSysMessage("RaidGuild: cannot seat '%s', %s.", name.c_str(), error.c_str());
    }

    PSendSysMessage("subgroup group=%u set=%u failed=%u", subGroup, set, failed);
    return true;
}

// .raidguild respec <name>
// Re-spends a summoned member's talents from its roster spec now, and re-chooses its gear by
// that spec's weights. An offline member needs nothing: it re-spends on its next summon.
bool ChatHandler::HandleRaidGuildRespecCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    if (!nameStr)
    {
        SendSysMessage("Syntax: .raidguild respec <name>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);
    if (!sRaidGuildMgr.FindMember(name))
    {
        PSendSysMessage("RaidGuild: '%s' is not on the roster.", name.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    // On the world thread, because the member may be on a different map from whoever typed
    // this, and its talents are not this map thread's to rewrite.
    ObjectGuid const replyGuid = RaidGuildReplyGuid();
    sRaidGuildMgr.Defer([name, replyGuid]()
    {
        RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
        if (!pMember)
            return ReplyTo(replyGuid, "RaidGuild: '" + name + "' is no longer on the roster.");

        Player* pPlayer = sRaidGuildMgr.FindSummonedMember(*pMember);
        PartyBotAI* pAI = GetMemberAI(pPlayer);
        if (!pPlayer || !pPlayer->IsInWorld() || !pAI)
            return ReplyTo(replyGuid, Format("respec name=%s summoned=0 (applies at the next summon)", name.c_str()));

        if (pPlayer->IsInCombat())
            return ReplyTo(replyGuid, "RaidGuild: '" + name + "' is in combat.");

        pAI->m_specName = pMember->spec;
        pAI->LearnPremadeSpecForClass();
        pAI->m_resetSpellData = true;
        pAI->EquipOrUseNewItem();

        ReplyTo(replyGuid, Format("respec name=%s summoned=1 spec=%s unspent=%u", name.c_str(),
            pMember->spec.empty() ? "-" : pMember->spec.c_str(), pPlayer->GetFreeTalentPoints()));
    });
    return true;
}

// .raidguild gear <name>
// What a member wears and carries, read off the character when it is summoned and off the
// database when it is not. One gearitem line per equipped slot, slots 0 to 18 for gear and 19
// to 22 for bags, then one carried line per item entry and permanent enchant in the backpack and
// bags. The enchant is part of the key so an enchanted copy in the bags shows as enchanted: an
// enchant put on a resist piece with .raidguild enchant was otherwise invisible until it was worn.
bool ChatHandler::HandleRaidGuildGearCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    if (!nameStr)
    {
        SendSysMessage("Syntax: .raidguild gear <name>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);
    RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
    if (!pMember || !pMember->IsProvisioned())
    {
        PSendSysMessage("RaidGuild: '%s' is not a provisioned roster member.", name.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    ObjectGuid const replyGuid = RaidGuildReplyGuid();
    sRaidGuildMgr.Defer([name, replyGuid]()
    {
        RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(name);
        if (!pMember || !pMember->IsProvisioned())
            return;

        std::vector<std::string> lines;
        std::map<std::pair<uint32, uint32>, uint32> carried;
        uint32 equipped = 0;

        if (Player* pPlayer = sRaidGuildMgr.FindSummonedMember(*pMember))
        {
            for (uint8 slot = EQUIPMENT_SLOT_START; slot < INVENTORY_SLOT_BAG_END; ++slot)
            {
                Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
                if (!pItem)
                    continue;

                equipped++;
                lines.push_back(Format("gearitem name=%s slot=%u item=%u enchant=%u suffix=%d",
                    name.c_str(), uint32(slot), pItem->GetEntry(),
                    pItem->GetEnchantmentId(PERM_ENCHANTMENT_SLOT), pItem->GetItemRandomPropertyId()));
            }

            for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
                if (Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    carried[{ pItem->GetEntry(), pItem->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) }] += pItem->GetCount();

            for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            {
                Item* pBagItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot);
                Bag* pBag = (pBagItem && pBagItem->IsBag()) ? static_cast<Bag*>(pBagItem) : nullptr;
                if (!pBag)
                    continue;

                for (uint32 slot = 0; slot < pBag->GetBagSize(); ++slot)
                    if (Item* pItem = pBag->GetItemByPos(uint8(slot)))
                        carried[{ pItem->GetEntry(), pItem->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) }] += pItem->GetCount();
            }

            uint32 spellDamage = 0;
            for (uint32 school = SPELL_SCHOOL_HOLY; school < MAX_SPELL_SCHOOL; ++school)
                spellDamage = std::max(spellDamage, pPlayer->GetUInt32Value(PLAYER_FIELD_MOD_DAMAGE_DONE_POS + school));

            Powers const power = pPlayer->GetPowerType();
            lines.push_back(Format("gearstats name=%s live=1 saved=1 level=%u health=%u power=%u powertype=%u"
                " str=%u agi=%u sta=%u int=%u spi=%u armor=%d", name.c_str(), pPlayer->GetLevel(),
                pPlayer->GetMaxHealth(), pPlayer->GetMaxPower(power), uint32(power),
                uint32(pPlayer->GetStat(STAT_STRENGTH)), uint32(pPlayer->GetStat(STAT_AGILITY)),
                uint32(pPlayer->GetStat(STAT_STAMINA)), uint32(pPlayer->GetStat(STAT_INTELLECT)),
                uint32(pPlayer->GetStat(STAT_SPIRIT)), pPlayer->GetArmor()));
            lines.push_back(Format("gearcombat name=%s ap=%u rap=%u crit=%.2f rcrit=%.2f scrit=%.2f dodge=%.2f"
                " parry=%.2f block=%.2f spdmg=%u heal=%d res=%d,%d,%d,%d,%d", name.c_str(),
                uint32(pPlayer->GetTotalAttackPowerValue(BASE_ATTACK)),
                uint32(pPlayer->GetTotalAttackPowerValue(RANGED_ATTACK)),
                pPlayer->GetFloatValue(PLAYER_CRIT_PERCENTAGE), pPlayer->GetFloatValue(PLAYER_RANGED_CRIT_PERCENTAGE),
                pPlayer->GetSpellCritPercent(SPELL_SCHOOL_HOLY), pPlayer->GetFloatValue(PLAYER_DODGE_PERCENTAGE),
                pPlayer->GetFloatValue(PLAYER_PARRY_PERCENTAGE), pPlayer->GetFloatValue(PLAYER_BLOCK_PERCENTAGE),
                spellDamage, pPlayer->GetTotalAuraModifier(SPELL_AURA_MOD_HEALING_DONE),
                pPlayer->GetResistance(SPELL_SCHOOL_FIRE), pPlayer->GetResistance(SPELL_SCHOOL_NATURE),
                pPlayer->GetResistance(SPELL_SCHOOL_FROST), pPlayer->GetResistance(SPELL_SCHOOL_SHADOW),
                pPlayer->GetResistance(SPELL_SCHOOL_ARCANE)));
        }
        else
        {
            // The bank's bags hold items with a bag guid too, so carried is limited to the
            // backpack and to bags sitting in the four equipped bag slots.
            std::unique_ptr<QueryResult> result(CharacterDatabase.PQuery(
                "SELECT ci.`bag`, ci.`slot`, ci.`item_guid`, ci.`item_id`, ii.`count`, ii.`enchantments`, ii.`random_property_id`"
                " FROM `character_inventory` ci JOIN `item_instance` ii ON ii.`guid` = ci.`item_guid`"
                " WHERE ci.`guid` = %u", pMember->guid));

            struct Row { uint32 bag, slot, itemGuid, itemId, count, enchant; int32 suffix; };
            std::vector<Row> rows;
            std::vector<uint32> equippedBags;
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();
                    Row row;
                    row.bag = fields[0].GetUInt32();
                    row.slot = fields[1].GetUInt32();
                    row.itemGuid = fields[2].GetUInt32();
                    row.itemId = fields[3].GetUInt32();
                    row.count = fields[4].GetUInt32();
                    row.enchant = uint32(strtoul(fields[5].GetCppString().c_str(), nullptr, 10));
                    row.suffix = fields[6].GetInt32();
                    rows.push_back(row);

                    if (row.bag == 0 && row.slot >= INVENTORY_SLOT_BAG_START && row.slot < INVENTORY_SLOT_BAG_END)
                        equippedBags.push_back(row.itemGuid);
                }
                while (result->NextRow());
            }

            for (Row const& row : rows)
            {
                if (row.bag == 0 && row.slot < INVENTORY_SLOT_BAG_END)
                {
                    equipped++;
                    lines.push_back(Format("gearitem name=%s slot=%u item=%u enchant=%u suffix=%d",
                        name.c_str(), row.slot, row.itemId, row.enchant, row.suffix));
                }
                else if ((row.bag == 0 && row.slot >= INVENTORY_SLOT_ITEM_START && row.slot < INVENTORY_SLOT_ITEM_END) ||
                         std::find(equippedBags.begin(), equippedBags.end(), row.bag) != equippedBags.end())
                    carried[{ row.itemId, row.enchant }] += row.count;
            }

            // What the character had when it was last saved on logout, which is only there when
            // PlayerSave.Stats.MinLevel is set. The power columns are max_power1 to 5 by Powers.
            std::unique_ptr<QueryResult> stats(CharacterDatabase.PQuery(
                "SELECT c.`level`, c.`class`, s.`guid`, s.`max_health`, s.`max_power1`, s.`max_power2`, s.`max_power4`,"
                " s.`strength`, s.`agility`, s.`stamina`, s.`intellect`, s.`spirit`, s.`armor`,"
                " s.`fire_res`, s.`nature_res`, s.`frost_res`, s.`shadow_res`, s.`arcane_res`,"
                " s.`block_chance`, s.`dodge_chance`, s.`parry_chance`, s.`crit_chance`, s.`ranged_crit_chance`,"
                " s.`spell_crit_chance`, s.`attack_power`, s.`ranged_attack_power`, s.`spell_damage`, s.`spell_healing`"
                " FROM `characters` c LEFT JOIN `character_stats` s ON s.`guid` = c.`guid` WHERE c.`guid` = %u",
                pMember->guid));
            if (stats)
            {
                Field* f = stats->Fetch();
                uint32 const level = f[0].GetUInt32();
                uint32 const classId = f[1].GetUInt32();
                if (!f[2].GetUInt32())
                    lines.push_back(Format("gearstats name=%s live=0 saved=0 level=%u", name.c_str(), level));
                else
                {
                    Powers const power = classId == CLASS_WARRIOR ? POWER_RAGE :
                                         classId == CLASS_ROGUE ? POWER_ENERGY : POWER_MANA;
                    uint32 const maxPower = power == POWER_RAGE ? f[5].GetUInt32() :
                                            power == POWER_ENERGY ? f[6].GetUInt32() : f[4].GetUInt32();
                    lines.push_back(Format("gearstats name=%s live=0 saved=1 level=%u health=%u power=%u powertype=%u"
                        " str=%u agi=%u sta=%u int=%u spi=%u armor=%d", name.c_str(), level, f[3].GetUInt32(),
                        maxPower, uint32(power), uint32(f[7].GetFloat()), uint32(f[8].GetFloat()),
                        uint32(f[9].GetFloat()), uint32(f[10].GetFloat()), uint32(f[11].GetFloat()), f[12].GetInt32()));
                    lines.push_back(Format("gearcombat name=%s ap=%u rap=%u crit=%.2f rcrit=%.2f scrit=%.2f dodge=%.2f"
                        " parry=%.2f block=%.2f spdmg=%u heal=%d res=%d,%d,%d,%d,%d", name.c_str(),
                        f[24].GetUInt32(), f[25].GetUInt32(), f[21].GetFloat(), f[22].GetFloat(), f[23].GetFloat(),
                        f[19].GetFloat(), f[20].GetFloat(), f[18].GetFloat(), f[26].GetUInt32(), f[27].GetInt32(),
                        f[13].GetInt32(), f[14].GetInt32(), f[15].GetInt32(), f[16].GetInt32(), f[17].GetInt32()));
                }
            }
        }

        for (auto const& itr : carried)
            lines.push_back(Format("carried name=%s item=%u count=%u enchant=%u", name.c_str(),
                itr.first.first, itr.second, itr.first.second));

        lines.push_back(Format("gear name=%s equipped=%u carried=%u", name.c_str(), equipped, uint32(carried.size())));
        ReplyTo(replyGuid, lines);
    });
    return true;
}

// .raidguild rename <name> <newname>
// Renames a member that is not in the world: the character, the roster row, the name cache
// and the guild's member list together, so no name ever answers for two characters.
bool ChatHandler::HandleRaidGuildRenameCommand(char* args)
{
    char* oldStr = ExtractArg(&args);
    char* newStr = ExtractArg(&args);
    if (!oldStr || !newStr)
    {
        SendSysMessage("Syntax: .raidguild rename <name> <newname>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string oldName = oldStr;
    std::string newName = newStr;
    normalizePlayerName(oldName);
    normalizePlayerName(newName);

    ObjectGuid const replyGuid = RaidGuildReplyGuid();
    sRaidGuildMgr.Defer([oldName, newName, replyGuid]()
    {
        std::string error;
        if (!sRaidGuildMgr.RenameMember(oldName, newName, error))
            return ReplyTo(replyGuid, "RaidGuild: cannot rename '" + oldName + "', " + error + ".");

        ReplyTo(replyGuid, "renamed name=" + oldName + " newname=" + newName);
    });
    return true;
}

// .raidguild retire <name>
// Off the roster, and the character deleted for good with everything it carries, for a member
// that is not in the world. The name is free for a new member of any race and class.
bool ChatHandler::HandleRaidGuildRetireCommand(char* args)
{
    char* nameStr = ExtractArg(&args);
    if (!nameStr)
    {
        SendSysMessage("Syntax: .raidguild retire <name>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string name = nameStr;
    normalizePlayerName(name);

    ObjectGuid const replyGuid = RaidGuildReplyGuid();
    sRaidGuildMgr.Defer([name, replyGuid]()
    {
        std::string error;
        if (!sRaidGuildMgr.RetireMember(name, error))
            return ReplyTo(replyGuid, "RaidGuild: cannot retire '" + name + "', " + error + ".");

        ReplyTo(replyGuid, "retired name=" + name);
    });
    return true;
}

// ---------------------------------------------------------------------------------------------
// Talent builds
//
// A build is a premade spec template: one row per talent point, in the order the points are
// spent, so the first N rows are the build for a character holding N points. Builds authored
// here take entries from RAIDGUILD_AUTHORED_BUILD_BASE up, which is what keeps them apart from
// the shipped ones: those are left read-only, because the bots' role defaults name them and an
// edit to one would live only in this database, outside every migration.
//
// A build arrives over several commands because a chat line is 255 characters and a 51 point
// build written as talent ids is longer than that. begin opens a draft, add appends points, and
// save checks every prefix of the order and writes it.
// ---------------------------------------------------------------------------------------------

namespace
{
    uint32 const RAIDGUILD_AUTHORED_BUILD_BASE = 1000;
    uint32 const RAIDGUILD_BUILD_MAX_POINTS = 51;
    uint32 const RAIDGUILD_BUILD_TALENTS_PER_LINE = 24;

    struct BuildDraft
    {
        uint8 classId = 0;
        CombatBotRoles role = ROLE_INVALID;
        std::string weights;
        std::string name;
        std::vector<uint32> talents;
    };

    // Keyed by account, so two people authoring at once cannot add to each other's draft. The
    // console and SOAP share key zero.
    std::mutex g_buildDraftLock;
    std::map<uint32, BuildDraft> g_buildDrafts;

    uint32 BuildDraftKey(ChatHandler* handler)
    {
        return handler->GetSession() ? handler->GetSession()->GetAccountId() : 0;
    }

    bool IsBuildNameUsable(std::string const& name)
    {
        if (name.empty() || name.size() > 48)
            return false;

        for (char c : name)
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
                return false;

        return true;
    }

    PlayerPremadeSpecTemplate const* FindBuild(uint8 classId, std::string const& name)
    {
        for (auto const& itr : sObjectMgr.GetPlayerPremadeSpecTemplates())
            if (itr.second.requiredClass == classId && itr.second.name == name)
                return &itr.second;

        return nullptr;
    }

    PlayerPremadeSpecTemplate const* FindBuild(uint32 entry)
    {
        auto const& builds = sObjectMgr.GetPlayerPremadeSpecTemplates();
        auto itr = builds.find(entry);
        return itr != builds.end() ? &itr->second : nullptr;
    }

    uint32 CountMembersOnBuild(uint8 classId, std::string const& name)
    {
        uint32 count = 0;
        for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
            if (member.classId == classId && member.spec == name)
                count++;

        return count;
    }

    uint32 TalentMaxRank(TalentEntry const* pTalent)
    {
        uint32 rank = 0;
        for (uint32 i = 0; i < MAX_TALENT_RANK; ++i)
            if (pTalent->RankID[i])
                rank = i + 1;

        return rank;
    }

    // Checks the order a point at a time, which is checking every prefix: what a character on
    // the way to sixty is given is a prefix, so an order that is only legal once it is finished
    // still hands out illegal builds at every level before that. The same rules the client's
    // talent frame enforces, because talents reach a bot through LearnSpell, which checks none.
    bool ValidateBuildOrder(uint8 classId, std::vector<uint32> const& talents,
        std::vector<uint32>& spells, std::string& error)
    {
        uint32 const classMask = 1 << (classId - 1);

        if (talents.empty())
        {
            error = "it has no points";
            return false;
        }

        if (talents.size() > RAIDGUILD_BUILD_MAX_POINTS)
        {
            error = Format("it spends %u points and a level sixty has %u", uint32(talents.size()),
                RAIDGUILD_BUILD_MAX_POINTS);
            return false;
        }

        std::map<uint32, uint32> rankOf;
        std::map<uint32, std::map<uint32, uint32>> spentByTabRow;

        for (uint32 point = 0; point < talents.size(); ++point)
        {
            uint32 const talentId = talents[point];
            TalentEntry const* pTalent = sTalentStore.LookupEntry(talentId);
            if (!pTalent)
            {
                error = Format("point %u is talent %u, which does not exist", point + 1, talentId);
                return false;
            }

            TalentTabEntry const* pTab = sTalentTabStore.LookupEntry(pTalent->TalentTab);
            if (!pTab || !(pTab->ClassMask & classMask))
            {
                error = Format("point %u is talent %u, which belongs to another class", point + 1, talentId);
                return false;
            }

            uint32 const rank = rankOf[talentId] + 1;
            if (rank > TalentMaxRank(pTalent))
            {
                error = Format("point %u takes talent %u past its %u ranks", point + 1, talentId,
                    TalentMaxRank(pTalent));
                return false;
            }

            uint32 above = 0;
            for (auto const& row : spentByTabRow[pTalent->TalentTab])
                if (row.first < pTalent->Row)
                    above += row.second;

            if (above < pTalent->Row * 5)
            {
                error = Format("point %u is talent %u on row %u, which needs %u points above it and has %u",
                    point + 1, talentId, pTalent->Row + 1, pTalent->Row * 5, above);
                return false;
            }

            if (pTalent->DependsOn && rankOf[pTalent->DependsOn] <= pTalent->DependsOnRank)
            {
                error = Format("point %u is talent %u, which needs talent %u at rank %u first",
                    point + 1, talentId, pTalent->DependsOn, pTalent->DependsOnRank + 1);
                return false;
            }

            rankOf[talentId] = rank;
            spentByTabRow[pTalent->TalentTab][pTalent->Row]++;
            spells.push_back(pTalent->RankID[rank - 1]);
        }

        return true;
    }

    // Both tables are read by bots on every map, so they are only ever reloaded from the world
    // thread, after the writes that changed them have landed.
    void ReloadBuildsThen(ObjectGuid replyGuid, std::string const& reply)
    {
        sRaidGuildMgr.Defer([replyGuid, reply]()
        {
            sObjectMgr.LoadPlayerPremadeTemplates();
            sItemEvaluator.Load();
            ReplyTo(replyGuid, reply);
        });
    }

    char const* const STAT_WEIGHT_COLUMNS =
        "`avg_hit`, `dps`, `speed`, `armor`, `stam`, `spi`, `intellect`, `str`, `agi`,"
        " `ap`, `hit`, `crit`, `weapon_skill`, `defense`, `dodge`, `parry`, `block`,"
        " `block_value`, `ranged_ap`, `spdmg`, `sppen`, `sphit`, `spcrit`, `spheal`, `mp5`,"
        " `fire_res`, `nat_res`, `frost_res`, `hit_cap`, `sphit_cap`, `weapon_skill_cap`";
}

// .raidguild build list
// Every build, every gear profile a build can borrow weights from, then a summary line.
bool ChatHandler::HandleRaidGuildBuildListCommand(char* /*args*/)
{
    std::vector<PlayerPremadeSpecTemplate const*> builds;
    for (auto const& itr : sObjectMgr.GetPlayerPremadeSpecTemplates())
        builds.push_back(&itr.second);

    std::sort(builds.begin(), builds.end(), [](PlayerPremadeSpecTemplate const* a, PlayerPremadeSpecTemplate const* b)
    {
        return a->entry < b->entry;
    });

    for (PlayerPremadeSpecTemplate const* pBuild : builds)
    {
        PSendSysMessage("buildinfo entry=%u class=%u role=%u level=%u ordered=%u points=%u weights=%u inuse=%u authored=%u name=%s",
            pBuild->entry, uint32(pBuild->requiredClass), uint32(pBuild->role), uint32(pBuild->level),
            pBuild->ordered ? 1 : 0, uint32(pBuild->spells.size()),
            sItemEvaluator.HasWeights(pBuild->requiredClass, pBuild->name) ? 1 : 0,
            CountMembersOnBuild(pBuild->requiredClass, pBuild->name),
            pBuild->entry >= RAIDGUILD_AUTHORED_BUILD_BASE ? 1 : 0, pBuild->name.c_str());
    }

    uint32 profiles = 0;
    std::unique_ptr<QueryResult> result(WorldDatabase.Query(
        "SELECT `class`, `spec` FROM `raidguild_stat_weight` ORDER BY `class`, `spec`"));
    if (result)
    {
        do
        {
            Field* fields = result->Fetch();
            PSendSysMessage("buildweights class=%u spec=%s", fields[0].GetUInt32(), fields[1].GetCppString().c_str());
            profiles++;
        }
        while (result->NextRow());
    }

    PSendSysMessage("builds count=%u weights=%u", uint32(builds.size()), profiles);
    return true;
}

// .raidguild build show <entry>
// A build's points as talent ids, in spend order when it has one. Several buildpoints lines,
// then a buildshow line that ends it.
bool ChatHandler::HandleRaidGuildBuildShowCommand(char* args)
{
    uint32 entry = 0;
    if (!ExtractUInt32(&args, entry))
    {
        SendSysMessage("Syntax: .raidguild build show <entry>");
        SetSentErrorMessage(true);
        return false;
    }

    PlayerPremadeSpecTemplate const* pBuild = FindBuild(entry);
    if (!pBuild)
    {
        PSendSysMessage("RaidGuild: no build has entry %u.", entry);
        SetSentErrorMessage(true);
        return false;
    }

    // An ordered build is one spell per point already. An unordered one is a finished set of
    // top ranks, which is expanded into a point per rank; the client puts those in an order.
    std::vector<uint32> points;
    for (uint32 spellId : pBuild->spells)
    {
        TalentSpellPos const* pPos = GetTalentSpellPos(spellId);
        if (!pPos)
            continue;

        uint32 const count = pBuild->ordered ? 1 : uint32(pPos->rank) + 1;
        for (uint32 i = 0; i < count; ++i)
            points.push_back(pPos->talent_id);
    }

    for (size_t start = 0; start < points.size(); start += RAIDGUILD_BUILD_TALENTS_PER_LINE)
    {
        std::ostringstream line;
        for (size_t i = start; i < points.size() && i < start + RAIDGUILD_BUILD_TALENTS_PER_LINE; ++i)
            line << (i == start ? "" : ",") << points[i];

        PSendSysMessage("buildpoints entry=%u talents=%s", entry, line.str().c_str());
    }

    PSendSysMessage("buildshow entry=%u class=%u role=%u ordered=%u points=%u name=%s", entry,
        uint32(pBuild->requiredClass), uint32(pBuild->role), pBuild->ordered ? 1 : 0,
        uint32(points.size()), pBuild->name.c_str());
    return true;
}

// .raidguild build begin <class id> <role> <weights|keep> <name>
// Opens a draft. The weights name a gear profile for the build to copy its stat weights from,
// because a build's name is also the key its gear is scored under, and a new name has none.
// keep is for saving over an authored build that already has its own.
bool ChatHandler::HandleRaidGuildBuildBeginCommand(char* args)
{
    uint32 classId = 0;
    char* roleStr = nullptr;
    char* weightsStr = nullptr;
    char* nameStr = nullptr;
    if (!ExtractUInt32(&args, classId) || !(roleStr = ExtractArg(&args)) ||
        !(weightsStr = ExtractArg(&args)) || !(nameStr = ExtractArg(&args)))
    {
        SendSysMessage("Syntax: .raidguild build begin <class id> <role> <weights|keep> <name>");
        SetSentErrorMessage(true);
        return false;
    }

    BuildDraft draft;
    draft.classId = uint8(classId);
    draft.weights = weightsStr;
    draft.name = nameStr;

    if (!classId || classId >= MAX_CLASSES || !((1 << (classId - 1)) & CLASSMASK_ALL_PLAYABLE))
    {
        PSendSysMessage("RaidGuild: %u is not a playable class.", classId);
        SetSentErrorMessage(true);
        return false;
    }

    if (!ExtractRole(roleStr, draft.role) || draft.role == ROLE_INVALID)
    {
        SendSysMessage("RaidGuild: role is tank, healer, meleedps or rangedps.");
        SetSentErrorMessage(true);
        return false;
    }

    if (!IsBuildNameUsable(draft.name))
    {
        SendSysMessage("RaidGuild: a build name is lower case letters, digits, - and _, up to 48 long.");
        SetSentErrorMessage(true);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_buildDraftLock);
        g_buildDrafts[BuildDraftKey(this)] = draft;
    }

    PSendSysMessage("buildbegin class=%u name=%s", classId, draft.name.c_str());
    return true;
}

// .raidguild build add <talent id> [talent id...]
// Appends points to the open draft, one talent id per point, so a talent taken to rank three is
// its id three times.
bool ChatHandler::HandleRaidGuildBuildAddCommand(char* args)
{
    std::vector<uint32> added;
    uint32 talentId = 0;
    while (ExtractUInt32(&args, talentId))
        added.push_back(talentId);

    std::lock_guard<std::mutex> lock(g_buildDraftLock);
    auto itr = g_buildDrafts.find(BuildDraftKey(this));
    if (itr == g_buildDrafts.end())
    {
        SendSysMessage("RaidGuild: no build is open; start one with .raidguild build begin.");
        SetSentErrorMessage(true);
        return false;
    }

    itr->second.talents.insert(itr->second.talents.end(), added.begin(), added.end());
    PSendSysMessage("buildadd points=%u", uint32(itr->second.talents.size()));
    return true;
}

// .raidguild build save
// Checks the open draft point by point and writes it. Refuses a shipped build's name, and
// saves over an authored build of the same name and class in place.
bool ChatHandler::HandleRaidGuildBuildSaveCommand(char* /*args*/)
{
    BuildDraft draft;
    {
        std::lock_guard<std::mutex> lock(g_buildDraftLock);
        auto itr = g_buildDrafts.find(BuildDraftKey(this));
        if (itr == g_buildDrafts.end())
        {
            SendSysMessage("RaidGuild: no build is open; start one with .raidguild build begin.");
            SetSentErrorMessage(true);
            return false;
        }

        draft = itr->second;
        g_buildDrafts.erase(itr);
    }

    std::vector<uint32> spells;
    std::string error;
    if (!ValidateBuildOrder(draft.classId, draft.talents, spells, error))
    {
        PSendSysMessage("RaidGuild: build '%s' was not saved, %s.", draft.name.c_str(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    uint32 entry = 0;
    if (PlayerPremadeSpecTemplate const* pExisting = FindBuild(draft.classId, draft.name))
    {
        if (pExisting->entry < RAIDGUILD_AUTHORED_BUILD_BASE)
        {
            PSendSysMessage("RaidGuild: '%s' is a shipped build; save the copy under a new name.", draft.name.c_str());
            SetSentErrorMessage(true);
            return false;
        }
        entry = pExisting->entry;
    }
    else
    {
        std::unique_ptr<QueryResult> result(WorldDatabase.PQuery(
            "SELECT MAX(`entry`) FROM `player_premade_spell_template` WHERE `entry` >= %u",
            RAIDGUILD_AUTHORED_BUILD_BASE));
        uint32 const highest = result ? result->Fetch()[0].GetUInt32() : 0;
        entry = highest >= RAIDGUILD_AUTHORED_BUILD_BASE ? highest + 1 : RAIDGUILD_AUTHORED_BUILD_BASE;
    }

    std::string escapedName = draft.name;
    WorldDatabase.escape_string(escapedName);

    if (draft.weights == "keep")
    {
        if (!sItemEvaluator.HasWeights(draft.classId, draft.name))
        {
            PSendSysMessage("RaidGuild: '%s' has no stat weights of its own to keep; name a gear profile.",
                draft.name.c_str());
            SetSentErrorMessage(true);
            return false;
        }
    }
    else
    {
        if (!sItemEvaluator.HasWeights(draft.classId, draft.weights))
        {
            PSendSysMessage("RaidGuild: there is no gear profile '%s' for class %u.", draft.weights.c_str(),
                uint32(draft.classId));
            SetSentErrorMessage(true);
            return false;
        }

        std::string escapedWeights = draft.weights;
        WorldDatabase.escape_string(escapedWeights);

        // Copied rather than referenced, so the build's gear scoring can be tuned later without
        // moving the profile it started from.
        if (draft.weights != draft.name)
        {
            WorldDatabase.DirectPExecute("DELETE FROM `raidguild_stat_weight` WHERE `class` = %u AND `spec` = '%s'",
                uint32(draft.classId), escapedName.c_str());
            WorldDatabase.DirectPExecute(
                "INSERT INTO `raidguild_stat_weight` (`class`, `spec`, %s) SELECT `class`, '%s', %s"
                " FROM `raidguild_stat_weight` WHERE `class` = %u AND `spec` = '%s'",
                STAT_WEIGHT_COLUMNS, escapedName.c_str(), STAT_WEIGHT_COLUMNS, uint32(draft.classId),
                escapedWeights.c_str());
        }
    }

    WorldDatabase.DirectPExecute("DELETE FROM `player_premade_spell` WHERE `entry` = %u", entry);
    WorldDatabase.DirectPExecute("DELETE FROM `player_premade_spell_template` WHERE `entry` = %u", entry);
    WorldDatabase.DirectPExecute(
        "INSERT INTO `player_premade_spell_template` (`entry`, `class`, `level`, `role`, `name`)"
        " VALUES (%u, %u, 60, %u, '%s')", entry, uint32(draft.classId), uint32(draft.role), escapedName.c_str());

    std::ostringstream rows;
    for (size_t i = 0; i < spells.size(); ++i)
        rows << (i ? ", " : "") << "(" << entry << ", " << spells[i] << ", " << (i + 1) << ")";

    WorldDatabase.DirectPExecute("INSERT INTO `player_premade_spell` (`entry`, `spell`, `spend_order`) VALUES %s",
        rows.str().c_str());

    ReloadBuildsThen(RaidGuildReplyGuid(), Format("buildsaved entry=%u class=%u points=%u name=%s",
        entry, uint32(draft.classId), uint32(spells.size()), draft.name.c_str()));
    return true;
}

// .raidguild build rename <entry> <newname>
// Renames an authored build, its stat weights and every roster member on it together.
bool ChatHandler::HandleRaidGuildBuildRenameCommand(char* args)
{
    uint32 entry = 0;
    char* nameStr = nullptr;
    if (!ExtractUInt32(&args, entry) || !(nameStr = ExtractArg(&args)))
    {
        SendSysMessage("Syntax: .raidguild build rename <entry> <newname>");
        SetSentErrorMessage(true);
        return false;
    }

    std::string const newName = nameStr;
    PlayerPremadeSpecTemplate const* pBuild = FindBuild(entry);
    if (!pBuild || entry < RAIDGUILD_AUTHORED_BUILD_BASE)
    {
        PSendSysMessage("RaidGuild: %u is not an authored build.", entry);
        SetSentErrorMessage(true);
        return false;
    }

    if (!IsBuildNameUsable(newName) || FindBuild(pBuild->requiredClass, newName))
    {
        PSendSysMessage("RaidGuild: '%s' is not a usable name, or another build of the class has it.", newName.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    uint8 const classId = pBuild->requiredClass;
    std::string const oldName = pBuild->name;
    std::string escapedOld = oldName;
    std::string escapedNew = newName;
    WorldDatabase.escape_string(escapedOld);
    WorldDatabase.escape_string(escapedNew);

    WorldDatabase.DirectPExecute("UPDATE `player_premade_spell_template` SET `name` = '%s' WHERE `entry` = %u",
        escapedNew.c_str(), entry);
    WorldDatabase.DirectPExecute("UPDATE `raidguild_stat_weight` SET `spec` = '%s' WHERE `class` = %u AND `spec` = '%s'",
        escapedNew.c_str(), uint32(classId), escapedOld.c_str());

    uint32 moved = 0;
    std::vector<std::string> members;
    for (RaidGuildMember const& member : sRaidGuildMgr.GetRoster())
        if (member.classId == classId && member.spec == oldName)
            members.push_back(member.name);

    for (std::string const& member : members)
    {
        std::string error;
        if (sRaidGuildMgr.SetMemberSpec(member, newName, error))
            moved++;
    }

    ReloadBuildsThen(RaidGuildReplyGuid(), Format("buildrenamed entry=%u members=%u name=%s",
        entry, moved, newName.c_str()));
    return true;
}

// .raidguild build delete <entry>
// Deletes an authored build and its stat weights. Refused while any roster member is on it.
bool ChatHandler::HandleRaidGuildBuildDeleteCommand(char* args)
{
    uint32 entry = 0;
    if (!ExtractUInt32(&args, entry))
    {
        SendSysMessage("Syntax: .raidguild build delete <entry>");
        SetSentErrorMessage(true);
        return false;
    }

    PlayerPremadeSpecTemplate const* pBuild = FindBuild(entry);
    if (!pBuild || entry < RAIDGUILD_AUTHORED_BUILD_BASE)
    {
        PSendSysMessage("RaidGuild: %u is not an authored build.", entry);
        SetSentErrorMessage(true);
        return false;
    }

    if (uint32 const inUse = CountMembersOnBuild(pBuild->requiredClass, pBuild->name))
    {
        PSendSysMessage("RaidGuild: %u roster member%s still on '%s'; move them to another build first.",
            inUse, inUse == 1 ? " is" : "s are", pBuild->name.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    std::string escapedName = pBuild->name;
    WorldDatabase.escape_string(escapedName);
    uint32 const classId = pBuild->requiredClass;

    WorldDatabase.DirectPExecute("DELETE FROM `player_premade_spell` WHERE `entry` = %u", entry);
    WorldDatabase.DirectPExecute("DELETE FROM `player_premade_spell_template` WHERE `entry` = %u", entry);
    WorldDatabase.DirectPExecute("DELETE FROM `raidguild_stat_weight` WHERE `class` = %u AND `spec` = '%s'",
        classId, escapedName.c_str());

    ReloadBuildsThen(RaidGuildReplyGuid(), Format("builddeleted entry=%u", entry));
    return true;
}

// .raidguild resist on|off [leader]
// Tells every bot in the leader's group that a boss here calls for a resistance set to put it on,
// or everyone to go back to their everyday gear. The boss is the nearest living one in
// GetResistGearWants on the leader's map, or the map's first entry when none is up yet: Ragnaros
// does not exist until Majordomo summons him. Bots out of combat change at once; one in a fight
// changes when it ends, since armour cannot be changed in combat.
bool ChatHandler::HandleRaidGuildResistCommand(char* args)
{
    char* modeStr = ExtractLiteralArg(&args);
    std::string const mode = modeStr ? modeStr : "";
    if (mode != "on" && mode != "off")
    {
        SendSysMessage("Syntax: .raidguild resist on|off [leader]");
        SetSentErrorMessage(true);
        return false;
    }

    Player* pLeader = RaidGuildResolveLeader(&args);
    if (!pLeader)
    {
        SetSentErrorMessage(true);
        return false;
    }
    Group* pGroup = pLeader->GetGroup();
    if (!pGroup)
    {
        PSendSysMessage("RaidGuild: %s is not in a group.", pLeader->GetName());
        SetSentErrorMessage(true);
        return false;
    }

    DungeonResistGearWant const* pWant = nullptr;
    char const* bossName = "-";
    if (mode == "on")
    {
        float best = 0.0f;
        for (DungeonResistGearWant const& want : GetResistGearWants())
        {
            if (want.mapId != pLeader->GetMapId())
                continue;
            if (Creature* pBoss = pLeader->FindNearestCreature(want.creatureEntry, 2000.0f, true))
            {
                float const dist = pLeader->GetDistance(pBoss);
                if (!pWant || dist < best)
                {
                    pWant = &want;
                    best = dist;
                    bossName = pBoss->GetName();
                }
            }
        }
        if (!pWant)
        {
            for (DungeonResistGearWant const& want : GetResistGearWants())
            {
                if (want.mapId == pLeader->GetMapId())
                {
                    pWant = &want;
                    if (CreatureInfo const* pInfo = sObjectMgr.GetCreatureTemplate(want.creatureEntry))
                        bossName = pInfo->name.c_str();
                    break;
                }
            }
        }
        if (!pWant)
        {
            SendSysMessage("RaidGuild: no boss on this map calls for a resistance set.");
            SetSentErrorMessage(true);
            return false;
        }
    }

    static char const* const schoolNames[] = { "physical", "holy", "fire", "nature", "frost", "shadow", "arcane" };
    std::string dressed;
    uint32 dressing = 0;
    uint32 unchanged = 0;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsBot())
            continue;
        PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI());
        if (!pAI)
            continue;

        uint16 target = 0;
        if (pWant && (pWant->roles & pAI->ResistRoleBit()))
            target = (pAI->ResistRoleBit() == DT_RESIST_TANK) ? pWant->tankTarget : pWant->otherTarget;
        pAI->SetResistanceSet(target ? pWant->school : 0, target, bossName);

        if (target)
        {
            ++dressing;
            char buf[48];
            snprintf(buf, sizeof(buf), "%s%s (%u)", dressed.empty() ? "" : ", ", pMember->GetName(), uint32(target));
            dressed += buf;
        }
        else
            ++unchanged;
    }

    if (mode == "on")
        PSendSysMessage("resist on: %s, %s resistance. Dressing %u: %s. %u others keep their gear.",
                        bossName, schoolNames[pWant->school], dressing, dressed.empty() ? "nobody" : dressed.c_str(),
                        unchanged);
    else
        PSendSysMessage("resist off: %u bots back to their everyday gear.", unchanged);
    return true;
}

// .raidguild start <boss|off> [leader]
// Sends every bot in the leader's group to its spot in a boss's fixed plan (DungeonBossFormation)
// and has it wait there until the boss can be fought. Made for Ragnaros, whose fight is started by
// talking to Majordomo rather than by an attack order: give this, wait for the walk to finish,
// then start the event. The plan is also taken up on its own once the boss is in the room, so this
// only buys the time. An order is obeyed within 250 yards of the boss's spot, ends when the boss
// dies, and "off" cancels it.
bool ChatHandler::HandleRaidGuildStartCommand(char* args)
{
    char* nameStr = ExtractLiteralArg(&args);
    std::string name = nameStr ? nameStr : "";
    std::transform(name.begin(), name.end(), name.begin(), ::tolower);

    // Shazzrah is fought on the move -- Gate of Shazzrah puts him on a random player -- so there is
    // no fixed plan to walk to, only the ring round him: every ranged bot and healer to its own slot
    // a little outside Arcane Explosion, holding there until he is pulled (PartyBotAI::UpdateRingStage).
    if (name == "shazzrah" || name == "shaz")
    {
        Player* pLeader = RaidGuildResolveLeader(&args);
        if (!pLeader)
        {
            SetSentErrorMessage(true);
            return false;
        }
        Group* pGroup = pLeader->GetGroup();
        Creature* pBoss = pLeader->FindNearestCreature(12264, 200.0f);
        if (!pGroup || !pBoss || pBoss->IsInCombat())
        {
            SendSysMessage(!pGroup ? "RaidGuild: the leader is not in a group." :
                           !pBoss ? "RaidGuild: Shazzrah is not alive within 200 yards of the leader." :
                                    "RaidGuild: Shazzrah is already in combat.");
            SetSentErrorMessage(true);
            return false;
        }
        uint32 staged = 0;
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || !pMember->IsBot() || !pMember->IsAlive() || !pMember->IsInMap(pLeader))
                continue;
            PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI());
            if (!pAI)
                continue;
            CombatBotRoles const role = pAI->GetRole();
            if (role != ROLE_RANGE_DPS && role != ROLE_HEALER)
                continue;
            pAI->SetRingStage(pBoss->GetObjectGuid());
            ++staged;
        }
        PSendSysMessage("start shazzrah: %u ranged and healers walking to their slots on a 37 yard ring "
                        "round him, holding until he is pulled. Melee and tanks stay with you; pull "
                        "when they have stopped. \".raidguild start off\" cancels.", staged);
        return true;
    }

    DungeonBossFormation const* pFormation = nullptr;
    if (name != "off")
    {
        pFormation = name.empty() ? nullptr : FindBossFormationByName(name.c_str());
        if (!pFormation)
        {
            SendSysMessage("Syntax: .raidguild start ragnaros|shazzrah|off [leader]");
            SetSentErrorMessage(true);
            return false;
        }
    }

    Player* pLeader = RaidGuildResolveLeader(&args);
    if (!pLeader)
    {
        SetSentErrorMessage(true);
        return false;
    }
    Group* pGroup = pLeader->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("RaidGuild: the leader is not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    uint32 ordered = 0;
    uint32 tooFar = 0;
    std::string far;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsBot())
            continue;
        PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI());
        if (!pAI)
            continue;
        if (!pFormation)
        {
            // Off cancels everything the bots were told to do, not only the formation.
            pAI->CancelOrders();
            pAI->SetFormationOrder(nullptr);
            continue;
        }
        pAI->SetFormationOrder(pFormation);
        ++ordered;
        if (pMember->GetMapId() != pFormation->mapId ||
            pMember->GetDistance2d(pFormation->bossX, pFormation->bossY) > 250.0f)
        {
            ++tooFar;
            far += far.empty() ? "" : ", ";
            far += pMember->GetName();
        }
    }

    if (!pFormation)
    {
        PSendSysMessage("start off: the bots fight the ordinary way again, his plan included, until "
                        "the next .raidguild start.");
        return true;
    }

    PSendSysMessage("start %s: %u bots walking to their spots and waiting there until he can be hit.",
                    pFormation->name, ordered);
    if (tooFar)
        PSendSysMessage("%u are more than 250 yards from his spot and will go when they are inside it: %s",
                        tooFar, far.c_str());
    return true;
}

// .raidguild give <from> <to|auto> <item entry | item link | "item name">
// Moves one carried item, as a trade would, between two characters in the world: the way to hand
// a bot something without a trade window, soulbound items included. Worn items are not taken.
// A name is matched against what the giver carries, exactly first and then as a part of the name,
// so "Cenarion Leggings" and "cenarion leg" both find item 16835; two different items matching a
// partial name are listed rather than guessed between.
bool ChatHandler::HandleRaidGuildGiveCommand(char* args)
{
    char* fromStr = ExtractArg(&args);
    char* toStr = ExtractArg(&args);
    uint32 entry = 0;
    std::string wanted;
    if (fromStr && toStr && args && *args)
    {
        while (*args == ' ')
            ++args;
        // A number or a shift-clicked link goes to the link parser; anything else is a name. The
        // link parser writes into the text even when it fails, so it is never tried on a name.
        if (std::isdigit((unsigned char)*args) || *args == '|')
        {
            if (!ExtractUint32KeyFromLink(&args, "Hitem", entry))
                entry = 0;
        }
        else if (*args == '"')
        {
            if (char* nameStr = ExtractQuotedArg(&args))
                wanted = nameStr;
        }
        else
        {
            // Unquoted, the name is the rest of the line, spaces and all.
            wanted = args;
            while (!wanted.empty() && wanted.back() == ' ')
                wanted.pop_back();
        }
    }
    if (!fromStr || !toStr || (!entry && wanted.empty()))
    {
        SendSysMessage("Syntax: .raidguild give <from> <to|auto> <item entry | item link | \"item name\">");
        SetSentErrorMessage(true);
        return false;
    }
    std::string fromName = fromStr, toName = toStr;
    std::string lowerTo = toName;
    std::transform(lowerTo.begin(), lowerTo.end(), lowerTo.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    bool const automatic = lowerTo == "auto";
    normalizePlayerName(fromName);
    normalizePlayerName(toName);
    Player* pFrom = ObjectAccessor::FindPlayerByName(fromName.c_str());
    Player* pTo = automatic ? pFrom : ObjectAccessor::FindPlayerByName(toName.c_str());
    if (automatic && pFrom && !pFrom->GetGroup())
    {
        SendSysMessage("RaidGuild: give auto hands out to the giver's group, and they are in none.");
        SetSentErrorMessage(true);
        return false;
    }
    if (!pFrom || !pTo || !pFrom->IsInWorld() || !pTo->IsInWorld() || (pFrom == pTo && !automatic))
    {
        SendSysMessage("RaidGuild: both characters must be in the world, and different.");
        SetSentErrorMessage(true);
        return false;
    }

    std::vector<Item*> carried;
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        if (Item* p = pFrom->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            carried.push_back(p);
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = dynamic_cast<Bag*>(pFrom->GetItemByPos(INVENTORY_SLOT_BAG_0, bag)))
            for (uint32 i = 0; i < pBag->GetBagSize(); ++i)
                if (Item* p = pBag->GetItemByPos(uint8(i)))
                    carried.push_back(p);

    Item* pItem = nullptr;
    if (entry)
    {
        for (Item* p : carried)
            if (p->GetEntry() == entry)
            {
                pItem = p;
                break;
            }
    }
    else
    {
        auto const lower = [](std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        };
        std::string const needle = lower(wanted);
        std::vector<Item*> partial;
        for (Item* p : carried)
        {
            std::string const name = lower(p->GetProto()->Name1);
            if (name == needle)
            {
                pItem = p;
                break;
            }
            if (name.find(needle) != std::string::npos &&
                std::none_of(partial.begin(), partial.end(), [p](Item* q) { return q->GetEntry() == p->GetEntry(); }))
                partial.push_back(p);
        }
        if (!pItem && partial.size() == 1)
            pItem = partial.front();
        else if (!pItem && partial.size() > 1)
        {
            std::string names;
            for (Item* p : partial)
                names += std::string(names.empty() ? "" : ", ") + p->GetProto()->Name1 + " (" + std::to_string(p->GetEntry()) + ")";
            PSendSysMessage("RaidGuild: '%s' matches several items %s carries: %s.", wanted.c_str(), pFrom->GetName(), names.c_str());
            SetSentErrorMessage(true);
            return false;
        }
    }
    if (!pItem)
    {
        if (entry)
            PSendSysMessage("RaidGuild: %s carries no item %u in their bags.", pFrom->GetName(), entry);
        else
            PSendSysMessage("RaidGuild: %s carries nothing called '%s' in their bags.", pFrom->GetName(), wanted.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    // auto: every bot of the giver's group on its map is asked how it would vote if the item had
    // dropped, by the same rules as a real roll (DecideLootRoll), and the item goes to the one
    // that Needs; the best-fit rule leaves one in the ordinary case, and a tie is rolled. A boss
    // chest is looted by one person, so without this every chest item was handed out by hand.
    if (automatic)
    {
        std::vector<std::pair<Player*, PartyBotAI const*>> bots;
        LootItem const li(pItem->GetEntry(), 1, pItem->GetItemRandomPropertyId());
        Roll roll(ObjectGuid(), li);
        for (GroupReference* itr = pFrom->GetGroup()->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || pMember == pFrom || !pMember->IsInWorld() || pMember->GetMap() != pFrom->GetMap())
                continue;
            PartyBotAI const* pAI = pMember->AI() ? dynamic_cast<PartyBotAI const*>(pMember->AI()) : nullptr;
            if (!pAI)
                continue;
            roll.playerVote[pMember->GetObjectGuid()] = ROLL_NOT_EMITED_YET;
            bots.emplace_back(pMember, pAI);
        }
        std::vector<Player*> needs;
        for (auto const& bot : bots)
            if (bot.second->JudgeHandedOutItem(&roll) == ROLL_NEED)
                needs.push_back(bot.first);
        if (needs.empty())
        {
            PSendSysMessage("RaidGuild: none of the %u bots here would need '%s'; %s keeps it.",
                            uint32(bots.size()), pItem->GetProto()->Name1, pFrom->GetName());
            return true;
        }
        pTo = needs[urand(0, uint32(needs.size()) - 1)];
        std::string names;
        for (Player* p : needs)
            names += std::string(names.empty() ? "" : ", ") + p->GetName();
        PSendSysMessage("RaidGuild: '%s' needed by %s; going to %s.", pItem->GetProto()->Name1,
                        names.c_str(), pTo->GetName());
    }

    // A soulbound item answers "not yours" to anyone but its owner, so it is rebound to the
    // receiver for the check and the move, and given back if the receiver has no room.
    ObjectGuid const formerOwner = pItem->GetOwnerGuid();
    pItem->SetOwnerGuid(pTo->GetObjectGuid());

    ItemPosCountVec dest;
    uint8 bagSlot = 0;
    InventoryResult const result = pTo->CanStoreItem(NULL_BAG, NULL_SLOT, dest, pItem, bagSlot, false);
    if (result != EQUIP_ERR_OK)
    {
        pItem->SetOwnerGuid(formerOwner);
        PSendSysMessage("RaidGuild: %s cannot take '%s' (error %u).", pTo->GetName(), pItem->GetProto()->Name1, uint32(result));
        SetSentErrorMessage(true);
        return false;
    }

    pFrom->MoveItemFromInventory(pItem->GetBagSlot(), pItem->GetSlot(), true);
    pTo->StoreItem(dest, pItem, true);
    pFrom->SaveInventoryAndGoldToDB();
    pTo->SaveInventoryAndGoldToDB();

    // As a trade does: the bot weighs what it was handed and puts it on if it is better. Without
    // this four chest items handed out on 2026-12-26 sat in the bags.
    if (pTo->IsBot())
        if (CombatBotBaseAI* pAI = dynamic_cast<CombatBotBaseAI*>(pTo->AI()))
            pAI->EquipOrUseNewItem();

    PSendSysMessage("give: '%s' (%u) from %s to %s", pItem->GetProto()->Name1, entry, pFrom->GetName(), pTo->GetName());
    return true;
}

// ---------------------------------------------------------------------------------------------
// .raidguild enchant: the permanent enchant of an item you carry, put on a bot's item.
// ---------------------------------------------------------------------------------------------

namespace
{
// One item argument as typed: an entry, a shift-clicked link or a "quoted name", or, unquoted, the
// rest of the line as a name. Empty when the line is used up.
struct EnchantItemArg
{
    uint32 entry = 0;
    std::string name;
    bool Given() const { return entry || !name.empty(); }
};

EnchantItemArg ExtractEnchantItemArg(char*& args)
{
    EnchantItemArg arg;
    while (args && *args == ' ')
        ++args;
    if (!args || !*args)
        return arg;
    if (*args == '|')
    {
        char const* h = strstr(args, "Hitem:");
        arg.entry = h ? uint32(atoi(h + 6)) : 0;
        char* end = strstr(args, "|r");
        args = end ? end + 2 : args + strlen(args);
    }
    else if (std::isdigit((unsigned char)*args))
        arg.entry = uint32(strtoul(args, &args, 10));
    else if (*args == '"')
    {
        char* end = strchr(args + 1, '"');
        arg.name.assign(args + 1, end ? end : args + strlen(args));
        args = end ? end + 1 : args + strlen(args);
    }
    else
    {
        arg.name = args;
        while (!arg.name.empty() && arg.name.back() == ' ')
            arg.name.pop_back();
        args += strlen(args);
    }
    return arg;
}

// The item among `items` that the argument names: by entry, or by name exactly first and then as a
// part of the name. Several different items matching is an error that lists them; several copies
// of one item is not, and the first by `better` wins.
template <typename Better>
Item* PickEnchantItem(std::vector<Item*> const& items, EnchantItemArg const& arg, std::string& error, Better better)
{
    auto const lower = [](std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    };
    std::vector<Item*> exact, partial;
    std::string const needle = lower(arg.name);
    for (Item* p : items)
    {
        if (arg.entry)
        {
            if (p->GetEntry() == arg.entry)
                exact.push_back(p);
            continue;
        }
        std::string const name = lower(p->GetProto()->Name1);
        if (name == needle)
            exact.push_back(p);
        else if (name.find(needle) != std::string::npos)
            partial.push_back(p);
    }
    std::vector<Item*>& hits = exact.empty() ? partial : exact;
    if (hits.empty())
    {
        error = arg.entry ? "no item " + std::to_string(arg.entry) : "nothing called '" + arg.name + "'";
        return nullptr;
    }
    std::vector<uint32> entries;
    for (Item* p : hits)
        if (std::find(entries.begin(), entries.end(), p->GetEntry()) == entries.end())
            entries.push_back(p->GetEntry());
    if (entries.size() > 1)
    {
        error = "'" + arg.name + "' matches several:";
        for (uint32 e : entries)
            error += std::string(" ") + sObjectMgr.GetItemPrototype(e)->Name1 + " (" + std::to_string(e) + ")";
        return nullptr;
    }
    return *std::min_element(hits.begin(), hits.end(), better);
}

// Everything in the backpack and the equipped bags, not the bank.
void CollectBagItems(Player* pPlayer, std::vector<Item*>& items)
{
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        if (Item* p = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            items.push_back(p);
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = dynamic_cast<Bag*>(pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, bag)))
            for (uint32 i = 0; i < pBag->GetBagSize(); ++i)
                if (Item* p = pBag->GetItemByPos(uint8(i)))
                    items.push_back(p);
}

// The on-use spell of an item that puts a permanent enchant on another item, with its index among
// the item's spells (for the charges) and the enchant. Null when the item has none.
SpellEntry const* PermanentEnchantSpellOf(Item const* pItem, uint8& spellIndex, uint32& enchantId)
{
    ItemPrototype const* pProto = pItem->GetProto();
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (!pProto->Spells[i].SpellId || pProto->Spells[i].SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;
        SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(pProto->Spells[i].SpellId);
        if (!pSpell)
            continue;
        for (uint8 e = 0; e < MAX_EFFECT_INDEX; ++e)
            if (pSpell->Effect[e] == SPELL_EFFECT_ENCHANT_ITEM && pSpell->EffectMiscValue[e] &&
                sSpellItemEnchantmentStore.LookupEntry(pSpell->EffectMiscValue[e]))
            {
                spellIndex = i;
                enchantId = uint32(pSpell->EffectMiscValue[e]);
                return pSpell;
            }
    }
    return nullptr;
}
}

// .raidguild enchant <member> <their item> [<your enchant item>]
// The Argent Dawn mantles and Zandalar signets carry SPELL_ATTR_EX2_ENCHANT_OWN_ITEM_ONLY, so
// Spell::CheckItems refuses them with SPELL_FAILED_NOT_TRADEABLE on an item in the trade window's
// "will not be traded" slot, as 1.12 did. (Librams and arcanums lack the flag and do work through
// a trade, and an enchanter's spells always do.) This does what the spell would have done had it
// been allowed (Spell::EffectEnchantItemPerm) and uses up the enchant item as the cast would
// (Spell::TakeCastItem), after the same fit and item level checks.
bool ChatHandler::HandleRaidGuildEnchantCommand(char* args)
{
    char* memberStr = ExtractArg(&args);
    EnchantItemArg const targetArg = ExtractEnchantItemArg(args);
    EnchantItemArg const enchantArg = ExtractEnchantItemArg(args);
    Player* pSelf = m_session ? m_session->GetPlayer() : nullptr;
    if (!memberStr || !targetArg.Given())
    {
        SendSysMessage("Syntax: .raidguild enchant <member> <their item> [<your enchant item>]  (items: entry, link or \"name\")");
        SetSentErrorMessage(true);
        return false;
    }
    if (!pSelf)
    {
        SendSysMessage("RaidGuild: enchant uses an item from your bags, so it works in game only.");
        SetSentErrorMessage(true);
        return false;
    }
    std::string memberName = memberStr;
    normalizePlayerName(memberName);
    Player* pBot = ObjectAccessor::FindPlayerByName(memberName.c_str());
    if (!pBot || !pBot->IsInWorld() || !pBot->IsBot())
    {
        PSendSysMessage("RaidGuild: no bot called %s is in the world.", memberName.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    // What the bot wears and carries in its bags. Of several copies, a worn one is taken first, then
    // one with no enchant yet.
    std::vector<Item*> botItems;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (Item* p = pBot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            botItems.push_back(p);
    CollectBagItems(pBot, botItems);
    std::string error;
    Item* pTarget = PickEnchantItem(botItems, targetArg, error, [](Item const* a, Item const* b)
    {
        if (a->IsEquipped() != b->IsEquipped())
            return a->IsEquipped();
        return !a->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) && b->GetEnchantmentId(PERM_ENCHANTMENT_SLOT);
    });
    if (!pTarget)
    {
        PSendSysMessage("RaidGuild: among what %s wears and carries, %s.", pBot->GetName(), error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    // The enchant item, from your bags. Unnamed, it is the one enchant item you carry that fits.
    std::vector<Item*> mine;
    CollectBagItems(pSelf, mine);
    uint8 spellIndex = 0;
    uint32 enchantId = 0;
    Item* pEnchantItem = nullptr;
    if (enchantArg.Given())
        pEnchantItem = PickEnchantItem(mine, enchantArg, error, [](Item const*, Item const*) { return false; });
    else
    {
        std::vector<uint32> fitting;
        for (Item* p : mine)
        {
            SpellEntry const* pSpell = PermanentEnchantSpellOf(p, spellIndex, enchantId);
            if (!pSpell || !pTarget->IsFitToSpellRequirements(pSpell))
                continue;
            if (std::find(fitting.begin(), fitting.end(), p->GetEntry()) == fitting.end())
                fitting.push_back(p->GetEntry());
            if (!pEnchantItem)
                pEnchantItem = p;
        }
        if (fitting.empty())
            error = "no enchant item that fits " + std::string(pTarget->GetProto()->Name1);
        else if (fitting.size() > 1)
        {
            pEnchantItem = nullptr;
            error = "several enchant items that fit it, so name one:";
            for (uint32 e : fitting)
                error += std::string(" ") + sObjectMgr.GetItemPrototype(e)->Name1 + " (" + std::to_string(e) + ")";
        }
    }
    if (!pEnchantItem)
    {
        PSendSysMessage("RaidGuild: in your bags, %s.", error.c_str());
        SetSentErrorMessage(true);
        return false;
    }
    SpellEntry const* pSpell = PermanentEnchantSpellOf(pEnchantItem, spellIndex, enchantId);
    if (!pSpell)
    {
        PSendSysMessage("RaidGuild: %s puts no permanent enchant on an item.", pEnchantItem->GetProto()->Name1);
        SetSentErrorMessage(true);
        return false;
    }
    if (!pTarget->IsFitToSpellRequirements(pSpell))
    {
        PSendSysMessage("RaidGuild: %s cannot be used on %s.", pEnchantItem->GetProto()->Name1, pTarget->GetProto()->Name1);
        SetSentErrorMessage(true);
        return false;
    }
    if (pTarget->GetProto()->ItemLevel < pSpell->baseLevel)
    {
        PSendSysMessage("RaidGuild: %s is below the item level %s needs (%u).", pTarget->GetProto()->Name1,
                        pEnchantItem->GetProto()->Name1, pSpell->baseLevel);
        SetSentErrorMessage(true);
        return false;
    }

    // As Spell::EffectEnchantItemPerm: off with the old enchant's bonuses if worn, on with the new.
    uint32 const oldEnchant = pTarget->GetEnchantmentId(PERM_ENCHANTMENT_SLOT);
    SpellItemEnchantmentEntry const* pOld = oldEnchant ? sSpellItemEnchantmentStore.LookupEntry(oldEnchant) : nullptr;
    SpellItemEnchantmentEntry const* pNew = sSpellItemEnchantmentStore.LookupEntry(enchantId);
    std::string const enchantItemName = pEnchantItem->GetProto()->Name1;
    if (sWorld.getConfig(CONFIG_BOOL_GM_LOG_TRADE) && m_session->GetSecurity() > SEC_PLAYER)
        sLog.Player(m_session, LOG_GM, LOG_LVL_BASIC,
            "GM %s (Account: %u) enchanting(perm) with .raidguild enchant: %s (Entry: %u) for player: %s (Account: %u)",
            pSelf->GetName(), m_session->GetAccountId(), pTarget->GetProto()->Name1, pTarget->GetEntry(),
            pBot->GetName(), pBot->GetSession()->GetAccountId());
    pBot->ApplyEnchantment(pTarget, PERM_ENCHANTMENT_SLOT, false);
    pTarget->SetEnchantment(PERM_ENCHANTMENT_SLOT, enchantId, 0, 0, pSelf->GetObjectGuid());
    pBot->ApplyEnchantment(pTarget, PERM_ENCHANTMENT_SLOT, true);

    // As Spell::TakeCastItem: a charge is spent, and an expendable item with none left is destroyed.
    ItemPrototype const* pProto = pEnchantItem->GetProto();
    int32 const protoCharges = pProto->Spells[spellIndex].SpellCharges;
    if (protoCharges)
    {
        int32 charges = pEnchantItem->GetSpellCharges(spellIndex);
        if (charges)
        {
            (charges > 0) ? --charges : ++charges;
            if (pProto->Stackable < 2)
                pEnchantItem->SetSpellCharges(spellIndex, charges);
            pEnchantItem->SetState(ITEM_CHANGED, pSelf);
        }
        if (protoCharges < 0 && charges == 0)
        {
            uint32 one = 1;
            pSelf->DestroyItemCount(pEnchantItem, one, true);
        }
    }
    pBot->SaveInventoryAndGoldToDB();
    pSelf->SaveInventoryAndGoldToDB();

    // A better item may now win its slot, or a place in a resistance set.
    if (CombatBotBaseAI* pAI = dynamic_cast<CombatBotBaseAI*>(pBot->AI()))
        pAI->EquipOrUseNewItem();

    PSendSysMessage("enchant: %s on %s's %s (%s)%s%s, %s used", pNew ? pNew->description[0] : "?", pBot->GetName(),
                    pTarget->GetProto()->Name1, pTarget->IsEquipped() ? "worn" : "in bags",
                    pOld ? ", replacing " : "", pOld ? pOld->description[0] : "", enchantItemName.c_str());
    return true;
}

// ---------------------------------------------------------------------------------------------
// Professions: .raidguild gather / craft / buy / offer / mats. The work itself is the bot's
// (PartyBotOnyxia.cpp, "Professions"); these only find the bot and hand it the order.
// ---------------------------------------------------------------------------------------------

namespace
{
PartyBotAI* FindProfessionBot(char const* name, Player*& pBot)
{
    pBot = nullptr;
    if (!name)
        return nullptr;
    std::string n = name;
    normalizePlayerName(n);
    pBot = ObjectAccessor::FindPlayerByName(n.c_str());
    if (!pBot || !pBot->IsInWorld() || !pBot->IsBot())
        return nullptr;
    return dynamic_cast<PartyBotAI*>(pBot->AI());
}

std::string LowerText(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

// The rest of the line as an item: an entry, a shift-clicked link, or a name matched against the
// candidates (exactly first, then as a part of the name). 0 when nothing or more than one matches.
uint32 MatchItem(char* args, std::vector<uint32> const& candidates, std::string& error)
{
    while (args && *args == ' ')
        ++args;
    if (!args || !*args)
    {
        error = "no item given";
        return 0;
    }
    if (std::isdigit((unsigned char)*args) || *args == '|')
    {
        uint32 entry = 0;
        char* p = args;
        if (*args == '|')
        {
            char const* h = strstr(args, "Hitem:");
            entry = h ? uint32(atoi(h + 6)) : 0;
        }
        else
            entry = uint32(strtoul(p, nullptr, 10));
        if (!entry)
            error = "could not read the item";
        return entry;
    }
    std::string wanted = args;
    if (!wanted.empty() && wanted.front() == '"')
        wanted.erase(0, 1);
    while (!wanted.empty() && (wanted.back() == ' ' || wanted.back() == '"'))
        wanted.pop_back();
    std::string const needle = LowerText(wanted);
    std::vector<uint32> partial;
    for (uint32 entry : candidates)
    {
        ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(entry);
        if (!pProto)
            continue;
        std::string const name = LowerText(pProto->Name1);
        if (name == needle)
            return entry;
        if (name.find(needle) != std::string::npos && std::find(partial.begin(), partial.end(), entry) == partial.end())
            partial.push_back(entry);
    }
    if (partial.size() == 1)
        return partial.front();
    if (partial.empty())
        error = "nothing called '" + wanted + "'";
    else
    {
        error = "'" + wanted + "' matches several:";
        for (uint32 e : partial)
            error += std::string(" ") + sObjectMgr.GetItemPrototype(e)->Name1 + " (" + std::to_string(e) + ")";
    }
    return 0;
}
}

// .raidguild gather on|off [bot]
// Every bot in your group with Mining (or the one named) mines the deposits you walk within 30
// yards of, when nothing hostile is alive next to them and the way there is free of lava.
bool ChatHandler::HandleRaidGuildGatherCommand(char* args)
{
    char* modeStr = ExtractLiteralArg(&args);
    std::string const mode = modeStr ? modeStr : "";
    if (mode != "on" && mode != "off")
    {
        SendSysMessage("Syntax: .raidguild gather on|off [bot]");
        SetSentErrorMessage(true);
        return false;
    }
    bool const on = mode == "on";
    Player* pSelf = GetSession() ? GetSession()->GetPlayer() : nullptr;

    std::vector<std::pair<Player*, PartyBotAI*>> bots;
    if (char* nameStr = ExtractArg(&args))
    {
        Player* pBot = nullptr;
        PartyBotAI* pAI = FindProfessionBot(nameStr, pBot);
        if (!pAI)
        {
            PSendSysMessage("RaidGuild: '%s' is not a party bot in the world.", nameStr);
            SetSentErrorMessage(true);
            return false;
        }
        bots.push_back({ pBot, pAI });
    }
    else if (Group* pGroup = pSelf ? pSelf->GetGroup() : nullptr)
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || !pMember->IsBot() || !pMember->GetSkillValue(SKILL_MINING))
                continue;
            if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                bots.push_back({ pMember, pAI });
        }
    }

    std::string names;
    for (auto const& b : bots)
    {
        b.second->SetGather(on);
        if (pSelf)
            b.second->SetProfessionReporter(pSelf->GetObjectGuid());
        names += std::string(names.empty() ? "" : ", ") + b.first->GetName() + " (Mining " +
                 std::to_string(b.first->GetSkillValue(SKILL_MINING)) + ")";
    }
    if (bots.empty())
    {
        SendSysMessage("RaidGuild: no bot in your group has Mining.");
        SetSentErrorMessage(true);
        return false;
    }
    PSendSysMessage("gather %s: %s", on ? "on" : "off", names.c_str());
    return true;
}

// .raidguild craft <bot> <recipe | smelt> [count]
// The bot walks to the forge or anvil the recipe needs (within 100 yards) and makes it, as many
// as asked or, with no count, as many as its reagents allow. A recipe is matched by what it makes.
bool ChatHandler::HandleRaidGuildCraftCommand(char* args)
{
    Player* pBot = nullptr;
    PartyBotAI* pAI = FindProfessionBot(ExtractArg(&args), pBot);
    if (!pAI || !args || !*args)
    {
        SendSysMessage("Syntax: .raidguild craft <bot> <item it makes | smelt> [count]   (count last, after the name)");
        SetSentErrorMessage(true);
        return false;
    }

    // A trailing number is the count.
    std::string line = args;
    while (!line.empty() && line.back() == ' ')
        line.pop_back();
    uint32 count = 0;
    size_t const sp = line.find_last_of(' ');
    if (sp != std::string::npos && line.find_first_not_of("0123456789", sp + 1) == std::string::npos)
    {
        count = uint32(std::stoul(line.substr(sp + 1)));
        line.erase(sp);
    }
    if (LowerText(line) == "smelt")
        line = "Dark Iron Bar";

    // What each known recipe makes, to match the name against.
    std::map<uint32, uint32> spellFor;  // item made -> recipe
    std::vector<uint32> makes;
    for (auto const& kv : pBot->GetSpellMap())
    {
        if (kv.second.state == PLAYERSPELL_REMOVED)
            continue;
        SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(kv.first);
        if (!pSpell)
            continue;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (pSpell->Effect[i] == SPELL_EFFECT_CREATE_ITEM && pSpell->EffectItemType[i])
            {
                uint32 const item = uint32(pSpell->EffectItemType[i]);
                if (!spellFor.count(item))
                    makes.push_back(item);
                spellFor[item] = kv.first;
            }
    }
    std::string error;
    std::vector<char> buf(line.begin(), line.end());
    buf.push_back('\0');
    uint32 const item = MatchItem(buf.data(), makes, error);
    if (!item || !spellFor.count(item))
    {
        PSendSysMessage("RaidGuild: %s knows no recipe for that (%s).", pBot->GetName(), error.empty() ? "not known" : error.c_str());
        SetSentErrorMessage(true);
        return false;
    }

    std::string why;
    uint32 const queued = pAI->QueueCraft(spellFor[item], count, why);
    if (!queued)
    {
        PSendSysMessage("RaidGuild: %s %s.", pBot->GetName(), why.c_str());
        SetSentErrorMessage(true);
        return false;
    }
    if (Player* pSelf = GetSession() ? GetSession()->GetPlayer() : nullptr)
        pAI->SetProfessionReporter(pSelf->GetObjectGuid());
    PSendSysMessage("craft: %s will make %u x %s.", pBot->GetName(), queued, sObjectMgr.GetItemPrototype(item)->Name1);
    return true;
}

// .raidguild buy <bot> <item>
// Target the vendor first. The bot walks to it and buys the item with its own money, under its own
// reputation; plans and patterns are read on the spot.
bool ChatHandler::HandleRaidGuildBuyCommand(char* args)
{
    Player* pBot = nullptr;
    PartyBotAI* pAI = FindProfessionBot(ExtractArg(&args), pBot);
    Creature* pVendor = GetSelectedCreature();
    if (!pAI || !args || !*args)
    {
        SendSysMessage("Syntax: .raidguild buy <bot> <item>   (with the vendor targeted)");
        SetSentErrorMessage(true);
        return false;
    }
    if (!pVendor || !pVendor->IsVendor() || pVendor->GetMapId() != pBot->GetMapId() ||
        !pBot->IsWithinDistInMap(pVendor, 60.0f))
    {
        SendSysMessage("RaidGuild: target the vendor first, within 60 yards of the bot.");
        SetSentErrorMessage(true);
        return false;
    }
    std::vector<uint32> sells;
    for (VendorItemData const* pData : { pVendor->GetVendorItems(), pVendor->GetVendorTemplateItems() })
        if (pData)
            for (uint32 i = 0; i < pData->GetItemCount(); ++i)
                if (VendorItem const* pItem = pData->GetItem(i))
                    sells.push_back(pItem->item);
    std::string error;
    uint32 const item = MatchItem(args, sells, error);
    if (!item || std::find(sells.begin(), sells.end(), item) == sells.end())
    {
        PSendSysMessage("RaidGuild: %s does not sell that (%s).", pVendor->GetName(), error.empty() ? "not on the list" : error.c_str());
        SetSentErrorMessage(true);
        return false;
    }
    std::string why;
    if (!pAI->QueueBuy(pVendor, item, why))
    {
        PSendSysMessage("RaidGuild: %s cannot buy %s: %s.", pBot->GetName(), sObjectMgr.GetItemPrototype(item)->Name1, why.c_str());
        SetSentErrorMessage(true);
        return false;
    }
    if (Player* pSelf = GetSession() ? GetSession()->GetPlayer() : nullptr)
        pAI->SetProfessionReporter(pSelf->GetObjectGuid());
    PSendSysMessage("buy: %s is walking to %s for %s.", pBot->GetName(), pVendor->GetName(),
                    sObjectMgr.GetItemPrototype(item)->Name1);
    return true;
}

// .raidguild offer <bot> <item> [count]
// Puts the item (all of it, or count) in the bot's side of the next trade you open with it. What
// the bot crafted is offered without asking.
bool ChatHandler::HandleRaidGuildOfferCommand(char* args)
{
    Player* pBot = nullptr;
    PartyBotAI* pAI = FindProfessionBot(ExtractArg(&args), pBot);
    if (!pAI || !args || !*args)
    {
        SendSysMessage("Syntax: .raidguild offer <bot> <item> [count]");
        SetSentErrorMessage(true);
        return false;
    }
    std::string line = args;
    while (!line.empty() && line.back() == ' ')
        line.pop_back();
    uint32 count = 0;
    size_t const sp = line.find_last_of(' ');
    if (sp != std::string::npos && line.find_first_not_of("0123456789", sp + 1) == std::string::npos)
    {
        count = uint32(std::stoul(line.substr(sp + 1)));
        line.erase(sp);
    }
    std::vector<uint32> carried;
    std::map<uint32, uint32> have;
    auto const note = [&](Item* p)
    {
        if (!have[p->GetEntry()])
            carried.push_back(p->GetEntry());
        have[p->GetEntry()] += p->GetCount();
    };
    for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        if (Item* p = pBot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            note(p);
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = dynamic_cast<Bag*>(pBot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag)))
            for (uint32 i = 0; i < pBag->GetBagSize(); ++i)
                if (Item* p = pBag->GetItemByPos(uint8(i)))
                    note(p);
    std::string error;
    std::vector<char> buf(line.begin(), line.end());
    buf.push_back('\0');
    uint32 const item = MatchItem(buf.data(), carried, error);
    if (!item || !have.count(item))
    {
        PSendSysMessage("RaidGuild: %s carries nothing like that (%s).", pBot->GetName(), error.empty() ? "none" : error.c_str());
        SetSentErrorMessage(true);
        return false;
    }
    pAI->QueueTradeOffer(item, count);
    PSendSysMessage("offer: %s will put %s %s in the next trade you open with them (carrying %u).", pBot->GetName(),
                    count ? std::to_string(count).c_str() : "all", sObjectMgr.GetItemPrototype(item)->Name1, have[item]);
    return true;
}

// .raidguild mats
// The Molten Core crafting materials your group carries, who carries them, and where each smith
// stands with the Thorium Brotherhood.
bool ChatHandler::HandleRaidGuildMatsCommand(char* /*args*/)
{
    Player* pSelf = GetSession() ? GetSession()->GetPlayer() : nullptr;
    Group* pGroup = pSelf ? pSelf->GetGroup() : nullptr;
    static uint32 const kMats[] = { 11370, 11371, 17010, 17011, 17012, 11382 };
    std::vector<Player*> members;
    if (pGroup)
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
            if (Player* p = itr->getSource())
                members.push_back(p);
    }
    else if (pSelf)
        members.push_back(pSelf);

    for (uint32 entry : kMats)
    {
        uint32 total = 0;
        std::string who;
        for (Player* p : members)
            if (uint32 n = p->GetItemCount(entry, p == pSelf))
            {
                total += n;
                who += std::string(who.empty() ? "" : ", ") + p->GetName() + " " + std::to_string(n);
            }
        ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(entry);
        PSendSysMessage("%s: %u%s%s%s", pProto ? pProto->Name1 : "?", total, who.empty() ? "" : " (", who.c_str(),
                        who.empty() ? "" : ")");
    }
    static char const* const kRank[] = { "Hated", "Hostile", "Unfriendly", "Neutral", "Friendly", "Honored", "Revered", "Exalted" };
    for (Player* p : members)
    {
        if (!p->GetSkillValue(SKILL_BLACKSMITHING) && !p->GetSkillValue(SKILL_MINING))
            continue;
        FactionEntry const* pThorium = sObjectMgr.GetFactionEntry(59);
        uint32 const rank = pThorium ? uint32(p->GetReputationMgr().GetRank(pThorium)) : 0;
        PSendSysMessage("%s: Mining %u, Blacksmithing %u, Thorium Brotherhood %s (%d)", p->GetName(),
                        p->GetSkillValue(SKILL_MINING), p->GetSkillValue(SKILL_BLACKSMITHING),
                        rank < 8 ? kRank[rank] : "?", pThorium ? p->GetReputationMgr().GetReputation(pThorium) : 0);
    }
    return true;
}
