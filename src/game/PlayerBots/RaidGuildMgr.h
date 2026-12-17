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

#ifndef MANGOS_RAIDGUILDMGR_H
#define MANGOS_RAIDGUILDMGR_H

#include "Common.h"
#include "SharedDefines.h"
#include "ObjectGuid.h"
#include "Policies/Singleton.h"

#include <functional>
#include <mutex>
#include <string>
#include <vector>

class CombatBotBaseAI;
class Group;
class Player;

// What dressing a bot for its level did, slot counts as `.raidguild outfit` reports them.
struct RaidGuildOutfitResult
{
    uint32 cleared = 0;
    uint32 filled = 0;
    uint32 empty = 0;
    uint32 bags = 0;
};

// The Gear Up pass, shared by `.raidguild outfit` and the harness so a test bot is dressed by
// exactly the code a roster member is. The caller has already refused a bot in combat or one
// with no stat weights.
RaidGuildOutfitResult OutfitBotForLevel(Player* pPlayer, CombatBotBaseAI* pAI, bool reset, bool topTier);

// A stable of real, saved characters that gear up over time, as opposed to the throwaway
// characters `.partybot add` generates. The distinction is not a matter of degree: a
// generated bot goes through Player::Create, which sets m_saveDisabled unconditionally and
// nothing ever clears it, so it cannot persist anything at all. Roster members are written
// to the `characters` table up front and spawned only through the database load path.
struct RaidGuildMember
{
    std::string name;
    uint8 race = 0;
    uint8 classId = 0;
    uint8 gender = GENDER_MALE;
    CombatBotRoles role = ROLE_INVALID;
    std::string spec;
    uint8 lootGroup = 0;

    // One based, so that zero can mean "put it wherever there is room". The engine counts
    // subgroups from zero, and conflating "the first subgroup" with "no preference" would
    // make the common case of an unplanned roster silently pile everyone into subgroup one.
    uint8 subGroup = 0;

    // Both zero until the member is provisioned, which is the one thing that distinguishes
    // an authored roster row from a character that exists.
    uint32 guid = 0;
    uint32 accountId = 0;

    bool IsProvisioned() const { return guid != 0; }
};

class RaidGuildMgr
{
    public:
        void Load();

        std::vector<RaidGuildMember> const& GetRoster() const { return m_roster; }
        RaidGuildMember const* FindMember(std::string const& name) const;

        // Authoring. Each writes the row through immediately, since a roster half in memory
        // and half on disk is the kind of state a crash mid-session turns into a mystery.
        bool AddMember(RaidGuildMember const& member, std::string& error);
        bool RemoveMember(std::string const& name, std::string& error);

        // The spec decides which stat weight row scores a member's gear and which premade
        // talent build it is rebuilt from, so it is worth changing without taking the member
        // off the roster and losing everything it has earned.
        bool SetMemberSpec(std::string const& name, std::string const& spec, std::string& error);
        bool SetMemberRole(std::string const& name, CombatBotRoles role, std::string& error);
        bool SetMemberSubGroup(std::string const& name, uint8 subGroup, std::string& error);
        bool SetMemberLootGroup(std::string const& name, uint8 lootGroup, std::string& error);

        // Both touch the name cache or a guild, which map threads read while they update, so
        // they must run on the world thread: call them from a deferred job, never from a
        // command handler directly. Each refuses a member that is in the world.
        bool RenameMember(std::string const& oldName, std::string const& newName, std::string& error);
        bool RetireMember(std::string const& name, std::string& error);

        // Runs a job on the world thread at the next update, after every map has finished its
        // own. A command typed in /say is handled on its map's thread, so anything that
        // rewrites shared state - the premade spec table, the stat weights, the name cache - is
        // handed over here rather than done in place.
        void Defer(std::function<void()> job);

        // Creates the `characters` row for a member that has none, and records the guid and
        // account it was given. Provisioning an already provisioned member is a no-op rather
        // than an error, so the command can be run over the whole roster repeatedly.
        bool ProvisionMember(std::string const& name, std::string& error);

        // Brings members into the world through the database load path, which is the only
        // one that can save them again. The leader's group is prepared once, up front, so
        // that no member ever has to create it and two arriving on the same tick cannot
        // both decide to.
        bool PrepareGroup(Player* pLeader, uint32 expectedSize, std::string& error);
        bool SummonMember(std::string const& name, Player* pLeader, std::string& error);
        bool DismissMember(std::string const& name, std::string& error);

        // A player logging in as the leader of a group gets back every roster member still in
        // it. Dismissing takes a member out of the group, so one that is still there went down
        // with the server rather than being sent away.
        void ResummonGroupFor(ObjectGuid leaderGuid, uint32 attemptsLeft = 200);

        // Whether a member is in the world right now, which is a different question from
        // whether it is provisioned.
        Player* FindSummonedMember(RaidGuildMember const& member) const;

        // Finds or founds the named guild and puts every provisioned member in it. Members
        // that are not in the world are added straight to the guild tables, which is the
        // point: a roster of forty should not have to be summoned to be guilded.
        bool FormGuild(std::string const& guildName, Player* pMaster, uint32& added,
            uint32& failed, std::string& error);

        // Drops a member's personal instance binds. A roster member is a body following the
        // leader and not a raider with a lockout of its own, so the group's bind should be
        // the only thing deciding which copy of a map it walks into. An offline member
        // loses all of them, which is safe precisely because the group bind still routes
        // it; one already in the world keeps the bind for the map it is standing on and any
        // that the group agrees with, since unbinding those would be churn at best. Returns
        // how many were dropped.
        uint32 ClearMemberBinds(RaidGuildMember const& member, Group* pGroup);

        // How many personal binds a summoned member is holding, which should be nothing it
        // did not earn by walking through a door with the group.
        uint32 CountMemberBinds(RaidGuildMember const& member) const;

        // Puts a member on the leader's level before it is summoned. Level is a free
        // parameter for a roster and gear is the progression: the human levels alone and
        // calls the guild in for the hard parts, so bots can never earn enough experience
        // to keep pace and are simply set to whatever the human is. Returns whether it
        // changed anything.
        bool MatchMemberLevel(RaidGuildMember const& member, uint32 level) const;

        // Gives a member every quest and item an instance doorway asks for that the leader
        // already has. Entry conditions are evaluated against each entering player, so a
        // chain the human ran once would otherwise have to be run forty more times.
        uint32 MirrorAttunements(Player* pLeader, Player* pMember) const;

        void Update(uint32 diff);

    private:
        RaidGuildMember* FindMemberInternal(std::string const& name);
        uint32 AllocateAccountId() const;
        void SaveProvisioning(RaidGuildMember const& member) const;
        bool WriteMemberColumn(RaidGuildMember* pMember, char const* column, uint32 value, std::string& error);

        std::mutex m_deferredLock;
        std::vector<std::function<void()>> m_deferred;

        std::vector<RaidGuildMember> m_roster;

        // Subgroups cannot be set when a member is summoned, because it is not in the group
        // yet: the bot joins on its own first tick, some seconds later. So placement is
        // reconciled from here rather than commanded at the point of spawning.
        uint32 m_reconcileTimer = 0;
};

#define sRaidGuildMgr MaNGOS::Singleton<RaidGuildMgr>::Instance()

#endif
