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

#include "RaidGuildMgr.h"

#include "AccountMgr.h"
#include "Conditions.h"
#include "Database/DatabaseEnv.h"
#include "Database/DBCStores.h"
#include "Database/SQLStorages.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "PartyBotAI.h"
#include "Player.h"
#include "PlayerBotMgr.h"
#include "Policies/SingletonImp.h"
#include "Util.h"
#include "Utilities/Random.h"
#include "World.h"
#include "WorldSession.h"

#include <map>

INSTANTIATE_SINGLETON_1(RaidGuildMgr);

// Roster members are given an account of their own, but no `realmd` row to go with it.
// Nothing in the bot login path consults one: AccountMgr::GetSecurity falls back to
// SEC_PLAYER for an unknown id, and LoadFromDB skips the account ownership check for bots.
// Confirmed by logging in a character whose account number exists in no table anywhere.
//
// The account still has to be distinct per member, because PlayerBotMgr::AddBot refuses a
// bot whose account already has a session, and a shared account would therefore let the
// first member of the roster block all the others.
//
// The base sits far clear of the range generated bots draw from. That range starts at the
// highest real account plus ten thousand and rises by one per bot spawned, so reaching this
// would take five million spawns in a single uptime.
static uint32 const RAIDGUILD_ACCOUNT_BASE = 5000000;

// How often summoned members are checked against the subgroup the roster asks for. Only
// worth doing while members are arriving, which is a few seconds after a summon, so this
// wants to be often enough not to be noticed and rare enough not to matter.
static uint32 const RAIDGUILD_RECONCILE_INTERVAL = 1000;

void RaidGuildMgr::Load()
{
    m_roster.clear();

    std::unique_ptr<QueryResult> result(CharacterDatabase.Query(
        "SELECT `name`, `race`, `class`, `gender`, `role`, `spec`, `loot_group`, `subgroup`, `guid`, `account`"
        " FROM `raidguild_member` ORDER BY `subgroup`, `name`"));

    if (!result)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 raid guild members");
        return;
    }

    uint32 provisioned = 0;
    do
    {
        Field* fields = result->Fetch();

        RaidGuildMember member;
        member.name = fields[0].GetCppString();
        member.race = fields[1].GetUInt8();
        member.classId = fields[2].GetUInt8();
        member.gender = fields[3].GetUInt8();
        member.role = CombatBotRoles(fields[4].GetUInt8());
        member.spec = fields[5].GetCppString();
        member.lootGroup = fields[6].GetUInt8();
        member.subGroup = fields[7].GetUInt8();
        member.guid = fields[8].GetUInt32();
        member.accountId = fields[9].GetUInt32();

        // A roster row claiming a character that is no longer there would otherwise be
        // spawned as an empty guid and fail somewhere much further along. Reported rather
        // than corrected, since deleting the character may well have been the mistake.
        if (member.IsProvisioned() && !sObjectMgr.GetPlayerAccountIdByGUID(ObjectGuid(HIGHGUID_PLAYER, member.guid)))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                "[RaidGuild] '%s' is provisioned as character %u, which does not exist. "
                "Provision it again to recreate it.", member.name.c_str(), member.guid);
            member.guid = 0;
            member.accountId = 0;
        }

        // The other way a row and its character disagree: a row remade as another class that
        // adopted the old character by name, before provisioning refused to. Reported rather
        // than corrected, for the same reason; retiring the member deletes the character.
        if (member.IsProvisioned())
        {
            PlayerCacheData const* pData = sObjectMgr.GetPlayerDataByGUID(member.guid);
            if (pData && (pData->uiRace != member.race || pData->uiClass != member.classId))
                sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                    "[RaidGuild] '%s' is race %u class %u on the roster, but character %u is race %u class %u.",
                    member.name.c_str(), uint32(member.race), uint32(member.classId), member.guid,
                    pData->uiRace, pData->uiClass);
        }

        if (member.IsProvisioned())
            provisioned++;

        m_roster.push_back(member);
    }
    while (result->NextRow());

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded %u raid guild members, %u provisioned",
        uint32(m_roster.size()), provisioned);
}

RaidGuildMember const* RaidGuildMgr::FindMember(std::string const& name) const
{
    return const_cast<RaidGuildMgr*>(this)->FindMemberInternal(name);
}

RaidGuildMember* RaidGuildMgr::FindMemberInternal(std::string const& name)
{
    for (RaidGuildMember& member : m_roster)
        if (member.name == name)
            return &member;

    return nullptr;
}

uint32 RaidGuildMgr::AllocateAccountId() const
{
    // Counted from the roster rather than from a stored high-water mark, so removing the
    // last member and adding another does not hand out an account still referenced by a
    // character row that a stale roster no longer mentions.
    uint32 highest = RAIDGUILD_ACCOUNT_BASE;
    for (RaidGuildMember const& member : m_roster)
        if (member.accountId > highest)
            highest = member.accountId;

    return highest + 1;
}

bool RaidGuildMgr::AddMember(RaidGuildMember const& member, std::string& error)
{
    if (FindMemberInternal(member.name))
    {
        error = "already on the roster";
        return false;
    }

    if (!sObjectMgr.GetPlayerInfo(member.race, member.classId))
    {
        error = "not a valid race and class combination";
        return false;
    }

    if (member.gender != GENDER_MALE && member.gender != GENDER_FEMALE)
    {
        error = "gender must be 0 for male or 1 for female";
        return false;
    }

    if (ObjectMgr::CheckPlayerName(member.name, true) != CHAR_NAME_SUCCESS)
    {
        error = "not a usable character name";
        return false;
    }

    std::string escapedName = member.name;
    std::string escapedSpec = member.spec;
    CharacterDatabase.escape_string(escapedName);
    CharacterDatabase.escape_string(escapedSpec);

    if (!CharacterDatabase.PExecute(
        "INSERT INTO `raidguild_member` (`name`, `race`, `class`, `gender`, `role`, `spec`, `loot_group`, `subgroup`)"
        " VALUES ('%s', %u, %u, %u, %u, '%s', %u, %u)",
        escapedName.c_str(), uint32(member.race), uint32(member.classId), uint32(member.gender),
        uint32(member.role), escapedSpec.c_str(), uint32(member.lootGroup), uint32(member.subGroup)))
    {
        error = "the roster row could not be written";
        return false;
    }

    m_roster.push_back(member);
    return true;
}

bool RaidGuildMgr::SetMemberSpec(std::string const& name, std::string const& spec, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    std::string escapedName = name;
    std::string escapedSpec = spec;
    CharacterDatabase.escape_string(escapedName);
    CharacterDatabase.escape_string(escapedSpec);

    if (!CharacterDatabase.PExecute("UPDATE `raidguild_member` SET `spec` = '%s' WHERE `name` = '%s'",
        escapedSpec.c_str(), escapedName.c_str()))
    {
        error = "the roster row could not be written";
        return false;
    }

    pMember->spec = spec;

    // A member already in the world keeps its old spec until it is next summoned, because
    // gear it is already wearing was chosen under the old weights and re-optimising here would
    // make a roster edit reshuffle a raid mid-run.
    return true;
}

bool RaidGuildMgr::WriteMemberColumn(RaidGuildMember* pMember, char const* column, uint32 value, std::string& error)
{
    std::string escapedName = pMember->name;
    CharacterDatabase.escape_string(escapedName);

    if (!CharacterDatabase.PExecute("UPDATE `raidguild_member` SET `%s` = %u WHERE `name` = '%s'",
        column, value, escapedName.c_str()))
    {
        error = "the roster row could not be written";
        return false;
    }

    return true;
}

// Like the spec, a role change waits for the next summon. Spell data and threat rules are
// built from the role when a bot initialises, and changing it under a running AI leaves the
// two disagreeing until something happens to rebuild them.
bool RaidGuildMgr::SetMemberRole(std::string const& name, CombatBotRoles role, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (!WriteMemberColumn(pMember, "role", uint32(role), error))
        return false;

    pMember->role = role;
    return true;
}

// Takes effect live: Update moves a summoned member to the subgroup the roster asks for.
bool RaidGuildMgr::SetMemberSubGroup(std::string const& name, uint8 subGroup, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (subGroup > MAX_RAID_SUBGROUPS)
    {
        error = "a subgroup is 0 for anywhere, or 1 to 8";
        return false;
    }

    if (!WriteMemberColumn(pMember, "subgroup", subGroup, error))
        return false;

    pMember->subGroup = subGroup;
    return true;
}

bool RaidGuildMgr::SetMemberLootGroup(std::string const& name, uint8 lootGroup, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (!WriteMemberColumn(pMember, "loot_group", lootGroup, error))
        return false;

    pMember->lootGroup = lootGroup;
    return true;
}

bool RaidGuildMgr::RenameMember(std::string const& oldName, std::string const& newName, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(oldName);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    // A loaded Player carries its name in memory and writes it back on every save, so renaming
    // one in the world would be undone by the next periodic save.
    if (FindSummonedMember(*pMember))
    {
        error = "in the world; dismiss it first";
        return false;
    }

    if (ObjectMgr::CheckPlayerName(newName, true) != CHAR_NAME_SUCCESS)
    {
        error = "the new name is not a usable character name";
        return false;
    }

    if (FindMemberInternal(newName))
    {
        error = "the new name is already on the roster";
        return false;
    }

    // The table rather than the cache, for the reason ProvisionMember gives: the two can
    // disagree, and the cache saying a name is free is how two characters end up sharing one.
    std::string escapedNew = newName;
    std::string escapedOld = oldName;
    CharacterDatabase.escape_string(escapedNew);
    CharacterDatabase.escape_string(escapedOld);

    std::unique_ptr<QueryResult> taken(CharacterDatabase.PQuery(
        "SELECT `guid` FROM `characters` WHERE `name` = '%s'", escapedNew.c_str()));
    if (taken)
    {
        error = "a character with the new name already exists";
        return false;
    }

    // Direct rather than queued, so the roster, the character and the cache cannot be seen
    // disagreeing by anything that runs between this and the async queue draining.
    if (pMember->IsProvisioned() &&
        !CharacterDatabase.DirectPExecute("UPDATE `characters` SET `name` = '%s' WHERE `guid` = %u",
            escapedNew.c_str(), pMember->guid))
    {
        error = "the character could not be renamed";
        return false;
    }

    if (!CharacterDatabase.DirectPExecute("UPDATE `raidguild_member` SET `name` = '%s' WHERE `name` = '%s'",
        escapedNew.c_str(), escapedOld.c_str()))
    {
        error = "the roster row could not be renamed";
        return false;
    }

    pMember->name = newName;

    if (pMember->IsProvisioned())
    {
        ObjectGuid const guid(HIGHGUID_PLAYER, pMember->guid);
        sObjectMgr.ChangePlayerNameInCache(pMember->guid, oldName, newName);

        // The guild roster frame reads names from the guild's own member list, not the cache.
        if (uint32 const guildId = Player::GetGuildIdFromDB(guid))
            if (Guild* pGuild = sGuildMgr.GetGuildById(guildId))
                if (MemberSlot* pSlot = pGuild->GetMemberSlot(guid))
                    pSlot->Name = newName;

        // Clients cache names by guid and would otherwise keep showing the old one.
        sWorld.InvalidatePlayerDataToAllClient(guid);
    }

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] renamed '%s' to '%s'.", oldName.c_str(), newName.c_str());
    return true;
}

// Off the roster, and the character deleted for good. Retiring used to keep the character, as
// RemoveMember does, on the theory that its gear was a record of what the guild earned. In
// practice a retired name is made again as a different class, and provisioning that row adopted
// the old character by name: a member remade in the addon as a warrior logged in as the level 60
// mage it had been, gear and all. Retiring is how a member is let go, so it now lets go of the body.
//
// The deletion is Player::DeleteFromDB, the same path a character list delete and
// `.character erase` take: guild, group, petitions, mail, pet, items and every character table,
// and the name cache entry. Nothing else in the raid guild holds the guid: the roster row is the
// only table keyed to it, and it goes with RemoveMember below.
bool RaidGuildMgr::RetireMember(std::string const& name, std::string& error)
{
    RaidGuildMember const* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    // Refused rather than logged out here. A logout saves the character on its way out, and a
    // save that lands after the delete writes the rows straight back. A session still opening,
    // which is a summon a moment old with no Player yet, counts as in the world for the same
    // reason.
    if (FindSummonedMember(*pMember) || (pMember->accountId && sWorld.FindSession(pMember->accountId)))
    {
        error = "in the world; dismiss it first";
        return false;
    }

    uint32 const deletedGuid = pMember->guid;
    if (pMember->IsProvisioned())
    {
        // Final, whatever CharDelete.Method says: a soft delete keeps the rows and frees the name,
        // which leaves a character nobody can reach. No realm count to update either, since
        // roster accounts have no realmd row.
        Player::DeleteFromDB(ObjectGuid(HIGHGUID_PLAYER, deletedGuid), pMember->accountId, false, true);

        // DeleteFromDB queues its deletes, and ProvisionMember asks the table, not the queue,
        // whether the name is taken. The `characters` row goes now as well, so a name added
        // again straight after retiring cannot find the old character still there and adopt
        // it. The queued delete of the same row is then a no-op.
        CharacterDatabase.DirectPExecute("DELETE FROM `characters` WHERE `guid` = %u", deletedGuid);
    }

    if (!RemoveMember(name, error))
        return false;

    if (deletedGuid)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] retired '%s' and deleted character %u.", name.c_str(), deletedGuid);
    else
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] retired '%s', which had no character.", name.c_str());

    return true;
}

void RaidGuildMgr::Defer(std::function<void()> job)
{
    std::lock_guard<std::mutex> lock(m_deferredLock);
    m_deferred.push_back(std::move(job));
}

bool RaidGuildMgr::RemoveMember(std::string const& name, std::string& error)
{
    RaidGuildMember const* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    // The character itself is left alone. Taking a member off the roster is a statement
    // about who is in the guild, and deleting a geared character is not something to do as
    // a side effect of it.
    std::string escapedName = name;
    CharacterDatabase.escape_string(escapedName);
    if (!CharacterDatabase.PExecute("DELETE FROM `raidguild_member` WHERE `name` = '%s'", escapedName.c_str()))
    {
        error = "the roster row could not be deleted";
        return false;
    }

    for (auto itr = m_roster.begin(); itr != m_roster.end(); ++itr)
    {
        if (itr->name == name)
        {
            m_roster.erase(itr);
            break;
        }
    }

    return true;
}

void RaidGuildMgr::SaveProvisioning(RaidGuildMember const& member) const
{
    std::string escapedName = member.name;
    CharacterDatabase.escape_string(escapedName);
    CharacterDatabase.PExecute("UPDATE `raidguild_member` SET `guid` = %u, `account` = %u WHERE `name` = '%s'",
        member.guid, member.accountId, escapedName.c_str());
}

// Puts a member just provisioned into the guild the rest of the roster belongs to.
//
// Creating a member from the addon is `add` followed by `provision`, and neither ever touched a
// guild. Joining was a separate command run by hand, so every member made after the last run sat
// outside the guild they were made for -- twenty-three of thirty-two at the time it was noticed.
//
// The guild is the one most of the roster is already in rather than a name written down here, so
// there is nothing to configure and nothing to go stale. A roster in no guild yet is left alone:
// founding one needs a character in the world and stays an explicit step.
static void JoinRosterGuild(RaidGuildMember const& member, std::vector<RaidGuildMember> const& roster)
{
    std::map<uint32, uint32> byGuild;
    for (RaidGuildMember const& other : roster)
    {
        if (!other.IsProvisioned() || other.guid == member.guid)
            continue;

        if (uint32 const guildId = Player::GetGuildIdFromDB(ObjectGuid(HIGHGUID_PLAYER, other.guid)))
            ++byGuild[guildId];
    }

    uint32 bestGuild = 0;
    uint32 bestCount = 0;
    for (auto const& entry : byGuild)
    {
        if (entry.second > bestCount)
        {
            bestGuild = entry.first;
            bestCount = entry.second;
        }
    }

    Guild* pGuild = bestGuild ? sGuildMgr.GetGuildById(bestGuild) : nullptr;
    if (!pGuild)
        return;

    ObjectGuid const guid(HIGHGUID_PLAYER, member.guid);
    if (pGuild->GetRank(guid) != -1)
        return;

    // Guild::AddMember refuses a character the player cache has no entry for, which a character
    // saved a moment ago does not always have yet.
    if (!sObjectMgr.GetPlayerDataByGUID(member.guid))
        sObjectMgr.LoadPlayerCacheData(member.guid);

    if (pGuild->AddMember(guid, GR_MEMBER) != GuildAddStatus::OK)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "[RaidGuild] '%s' was provisioned but could not be added to its guild.",
            member.name.c_str());
    }
}

bool RaidGuildMgr::ProvisionMember(std::string const& name, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (pMember->IsProvisioned())
        return true;

    // A character of that name may already exist without the roster knowing, which is the
    // normal state after the roster table is rebuilt or a member is re-added. Adopt it
    // rather than failing, since the alternative is a member that can never be provisioned
    // under the name it is supposed to have.
    //
    // Asked of the table rather than of the name cache, which is the obvious way to do it
    // and is wrong. The two can disagree, and a deletion that clears the cache entry while
    // leaving the row is enough to do it; asking the cache then reports the name free and
    // SaveNewPlayer, which is a REPLACE keyed on guid, cheerfully writes a second character
    // with the same name. Two characters answering to one name is a bad state to be in, and
    // a quiet one: from then on everything that addresses a player by name reaches whichever
    // the lookup happens to find.
    std::string escapedName = pMember->name;
    CharacterDatabase.escape_string(escapedName);
    std::unique_ptr<QueryResult> existing(CharacterDatabase.PQuery(
        "SELECT `guid`, `account`, `race`, `class` FROM `characters` WHERE `name` = '%s'", escapedName.c_str()));

    if (existing)
    {
        Field* fields = existing->Fetch();

        // Adopting a character of another race or class would give the roster row a body that
        // does not match it: the addon shows the row, while the bot that logs in is the old
        // character, with the row's role and spec laid over the wrong class. That is how a
        // name retired before retiring deleted anything came back. Refused, so the leftover is
        // dealt with on purpose rather than worn.
        if (fields[2].GetUInt8() != pMember->race || fields[3].GetUInt8() != pMember->classId)
        {
            error = "a character of that name already exists (character " + std::to_string(fields[0].GetUInt32()) +
                ") as another race or class; erase it with .character erase " + pMember->name + ", or pick another name";
            return false;
        }

        pMember->guid = fields[0].GetUInt32();
        pMember->accountId = fields[1].GetUInt32();
        SaveProvisioning(*pMember);

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] '%s' already existed as character %u; adopted it.",
            pMember->name.c_str(), pMember->guid);
        JoinRosterGuild(*pMember, m_roster);
        return true;
    }

    if (!sObjectMgr.GetPlayerInfo(pMember->race, pMember->classId))
    {
        error = "not a valid race and class combination";
        return false;
    }

    if (!Player::ValidateAppearance(pMember->race, pMember->gender, 0, 0, 0, 0, 0))
    {
        error = "the default appearance is not valid for that race and gender";
        return false;
    }

    uint32 const accountId = AllocateAccountId();

    // Supplies nothing but the account, security and locale that SaveNewPlayer records. It
    // is never registered with the world, and its destructor is a no-op without a player.
    WorldSession provisioningSession(accountId, nullptr, sAccountMgr.GetSecurity(accountId), 0, LOCALE_enUS);

    uint32 const guidLow = sObjectMgr.GeneratePlayerLowGuid();
    if (!Player::SaveNewPlayer(&provisioningSession, guidLow, pMember->name, pMember->race,
        pMember->classId, pMember->gender, 0, 0, 0, 0, 0))
    {
        error = "the character could not be created";
        return false;
    }

    pMember->guid = guidLow;
    pMember->accountId = accountId;
    SaveProvisioning(*pMember);

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] provisioned '%s' as character %u on account %u.",
        pMember->name.c_str(), guidLow, accountId);
    JoinRosterGuild(*pMember, m_roster);
    return true;
}

Player* RaidGuildMgr::FindSummonedMember(RaidGuildMember const& member) const
{
    if (!member.IsProvisioned())
        return nullptr;

    // Not FindPlayer, which only answers for a player already in the world. A member that
    // is still loading is very much summoned, and summoning it a second time would be
    // refused by AddBot as an account that is already online.
    return sObjectAccessor.FindPlayerNotInWorld(ObjectGuid(HIGHGUID_PLAYER, member.guid));
}

bool RaidGuildMgr::PrepareGroup(Player* pLeader, uint32 expectedSize, std::string& error)
{
    Group* pGroup = pLeader->GetGroup();
    bool const created = !pGroup;
    if (created)
    {
        pGroup = new Group;
        if (!pGroup->Create(pLeader->GetObjectGuid(), pLeader->GetName()))
        {
            delete pGroup;
            error = "the group could not be created";
            return false;
        }

        sObjectMgr.AddGroup(pGroup);
    }

    if (!pGroup->IsLeader(pLeader->GetObjectGuid()))
    {
        error = "is not the leader of the group it is in";
        return false;
    }

    // Promoted before anyone joins rather than when the sixth member is turned away. Doing
    // it here also settles the question once, for the whole summon, instead of leaving each
    // arriving bot to notice the group is full and convert it, which is a race when two
    // arrive on the same tick.
    //
    // Only when the party will not hold them, since a raid group of three is not what a
    // player would form for a five man and it changes how the group reads to everything
    // downstream.
    if (expectedSize > MAX_GROUP_SIZE && !pGroup->isRaidGroup())
        pGroup->ConvertToRaid();

    // Stated rather than inherited when the group is new, because Group::Create hardcodes
    // them. A group that already exists keeps whatever the leader chose: summoning one more
    // member must not quietly turn master loot back into group loot.
    if (created)
    {
        pGroup->SetLootMethod(GROUP_LOOT);
        pGroup->SetLooterGuid(ObjectGuid());
        pGroup->SetLootThreshold(ITEM_QUALITY_UNCOMMON);
    }
    pGroup->SendUpdate();
    return true;
}

bool RaidGuildMgr::SummonMember(std::string const& name, Player* pLeader, std::string& error)
{
    RaidGuildMember* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (!pMember->IsProvisioned())
    {
        error = "not provisioned yet";
        return false;
    }

    if (FindSummonedMember(*pMember))
    {
        error = "already in the world";
        return false;
    }

    // Before the session loads, so the bot comes up carrying nothing that can disagree
    // with the group. A personal bind beats a group bind in
    // GetBoundInstanceSaveForSelfOrGroup, and DungeonMap::BindPlayerOrGroupOnEnter answers
    // a disagreement with MANGOS_ASSERT rather than an error, so this is a crash the roster
    // would otherwise walk into at the door of a raid the leader is saved to.
    ClearMemberBinds(*pMember, pLeader->GetGroup());

    MatchMemberLevel(*pMember, pLeader->GetLevel());

    float x, y, z;
    pLeader->GetNearPoint(pLeader, x, y, z, 0, 5.0f, frand(0.0f, 6.0f));

    // The load constructor, which leaves race and class zero. That is not an omission: it
    // is what keeps the bot off the init branch that unequips every slot, resets talents
    // and re-rolls gear, and so it is the only constructor a member carrying earned gear
    // may ever be spawned through.
    PartyBotAI* pAI = new PartyBotAI(pLeader, pLeader->GetMapId(),
        pLeader->GetMap()->GetInstanceId(), x, y, z, pLeader->GetOrientation());

    // The roster's word beats the spell book. Left invalid, the bot works its role out from
    // which talents it happens to have, which is a reasonable guess and not a decision.
    if (pMember->role != ROLE_INVALID)
        pAI->m_role = pMember->role;

    // The spec decides which stat weight row scores this member's gear, and which premade
    // talent build it is rebuilt from after a level match. Without it the evaluator falls
    // back to some other row for the class, so a roster that names 'protection-pve' would
    // have its tank gearing to whatever weights happened to be first.
    pAI->m_specName = pMember->spec;

    if (!sPlayerBotMgr.AddBot(pMember->guid, false, pAI))
    {
        delete pAI;
        error = "the bot session could not be started";
        return false;
    }

    return true;
}

bool RaidGuildMgr::DismissMember(std::string const& name, std::string& error)
{
    RaidGuildMember const* pMember = FindMemberInternal(name);
    if (!pMember)
    {
        error = "not on the roster";
        return false;
    }

    if (!FindSummonedMember(*pMember))
    {
        error = "not in the world";
        return false;
    }

    // Out of the group before the session goes, because a group keeps its offline members --
    // which is right for a real raid, whose members log in again, and wrong for a roster, whose
    // members were summoned to a body and dismissed from it. Left in, a dismissed roster holds
    // all forty seats forever: the leader is alone in the world and `.partybot add` answers
    // "Cannot add more bots. Group is full." with one member visible and a count of forty.
    //
    // Ahead of the logout rather than after it, because after it there is no Player to remove
    // and the group would have to be edited through the database instead.
    if (Player* pPlayer = FindSummonedMember(*pMember))
    {
        if (Group* pGroup = pPlayer->GetGroup())
            pGroup->RemoveMember(pPlayer->GetObjectGuid(), 0);
    }

    // Logging out is what saves the character, so this is the only way a member may be
    // sent away. Killing the session instead loses everything since the last periodic save,
    // which is up to fifteen minutes of a raid night.
    if (!sPlayerBotMgr.DeleteBot(pMember->guid))
    {
        error = "the bot session could not be stopped";
        return false;
    }

    return true;
}

void RaidGuildMgr::ResummonGroupFor(ObjectGuid leaderGuid, uint32 attemptsLeft)
{
    Defer([this, leaderGuid, attemptsLeft]()
    {
        // Asked from the login handler, which can run before the player has reached the world.
        Player* pLeader = sObjectAccessor.FindPlayer(leaderGuid);
        if (!pLeader || !pLeader->IsInWorld() || pLeader->IsBeingTeleported())
        {
            if (attemptsLeft)
                ResummonGroupFor(leaderGuid, attemptsLeft - 1);
            return;
        }

        Group* pGroup = pLeader->GetGroup();
        if (!pGroup || !pGroup->IsLeader(leaderGuid))
            return;

        std::vector<std::string> names;
        for (RaidGuildMember const& member : m_roster)
            if (member.IsProvisioned() && !FindSummonedMember(member) &&
                pGroup->IsMember(ObjectGuid(HIGHGUID_PLAYER, member.guid)))
                names.push_back(member.name);

        if (names.empty())
            return;

        std::string error;
        if (!PrepareGroup(pLeader, pGroup->GetMembersCount(), error))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] resummon leader=%s refused: %s",
                     pLeader->GetName(), error.c_str());
            return;
        }

        uint32 summoned = 0;
        for (std::string const& name : names)
        {
            if (SummonMember(name, pLeader, error))
                summoned++;
            else
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] resummon leader=%s member=%s failed: %s",
                         pLeader->GetName(), name.c_str(), error.c_str());
        }

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] resummon leader=%s summoned=%u of %u",
                 pLeader->GetName(), summoned, uint32(names.size()));
    });
}

bool RaidGuildMgr::FormGuild(std::string const& guildName, Player* pMaster, uint32& added,
    uint32& failed, std::string& error)
{
    added = 0;
    failed = 0;

    Guild* pGuild = sGuildMgr.GetGuildByName(guildName);
    if (!pGuild)
    {
        // Founding needs a character in the world, because Guild::Create reads the locale
        // off its session to name the default ranks. Filling the tables by hand instead
        // would skip that and leave a guild with no ranks, so the requirement is kept and
        // stated rather than worked around.
        if (!pMaster)
        {
            error = "no guild of that name exists, and no character was given to found one";
            return false;
        }

        if (pMaster->GetGuildId())
        {
            error = "the founder is already in a guild";
            return false;
        }

        pGuild = new Guild;
        if (!pGuild->Create(pMaster, guildName))
        {
            delete pGuild;
            error = "the guild could not be created";
            return false;
        }

        sGuildMgr.AddGuild(pGuild);
    }

    for (RaidGuildMember const& member : m_roster)
    {
        if (!member.IsProvisioned())
            continue;

        ObjectGuid const guid(HIGHGUID_PLAYER, member.guid);
        if (pGuild->GetRank(guid) != -1)
            continue;

        // Guild::AddMember reads an offline character's name, level and class out of the
        // player cache and refuses it outright if there is no entry. A provisioned member
        // normally has one, but an adopted character need not: adoption reads the
        // `characters` table precisely because the cache can be missing a row that exists.
        // So the cache is filled from the table first rather than the add failing for a
        // character that is demonstrably there.
        if (!sObjectMgr.GetPlayerDataByGUID(member.guid))
            sObjectMgr.LoadPlayerCacheData(member.guid);

        // Member rather than the lowest rank. Initiate is what a guild gives someone it is
        // still deciding about, and every one of these was written down on purpose.
        if (pGuild->AddMember(guid, GR_MEMBER) == GuildAddStatus::OK)
        {
            added++;
            continue;
        }

        failed++;
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "[RaidGuild] '%s' could not be added to guild '%s'.",
            member.name.c_str(), guildName.c_str());
    }

    return true;
}

namespace
{
    // How deep a condition tree is followed. Composites nest a level or two in practice and
    // the storage is hand written, so this exists to make a loop terminate rather than to
    // express a real limit.
    uint32 const RAIDGUILD_CONDITION_MAX_DEPTH = 8;

    // Collects the quest and item leaves of a condition tree. Whether a composite is an AND
    // or an OR is deliberately not considered: what gets granted is decided by what the
    // leader already satisfies, and a member holding everything the leader holds satisfies
    // whatever the leader satisfies, whichever way the tree is wired.
    void CollectAttunementLeaves(uint32 conditionId, std::vector<ConditionEntry const*>& leaves, uint32 depth = 0)
    {
        if (!conditionId || depth > RAIDGUILD_CONDITION_MAX_DEPTH)
            return;

        ConditionEntry const* pCondition = sConditionStorage.LookupEntry<ConditionEntry>(conditionId);
        if (!pCondition)
            return;

        switch (pCondition->GetType())
        {
            case CONDITION_QUESTREWARDED:
            case CONDITION_ITEM:
                leaves.push_back(pCondition);
                return;
            case CONDITION_AND:
            case CONDITION_OR:
            case CONDITION_NOT:
                CollectAttunementLeaves(pCondition->GetValue1(), leaves, depth + 1);
                CollectAttunementLeaves(pCondition->GetValue2(), leaves, depth + 1);
                CollectAttunementLeaves(pCondition->GetValue3(), leaves, depth + 1);
                CollectAttunementLeaves(pCondition->GetValue4(), leaves, depth + 1);
                return;
            default:
                // Everything else describes the world or the character rather than
                // something earned: the patch, a race and class mask, whether a game event
                // is running. None of it is transferable, and the Ahn'Qiraj gates are the
                // notable case, being server wide state with nothing to mirror.
                return;
        }
    }
}

uint32 RaidGuildMgr::MirrorAttunements(Player* pLeader, Player* pMember) const
{
    if (!pLeader || !pMember || pLeader == pMember)
        return 0;

    uint32 granted = 0;

    // Read out of the doorways rather than from a list kept here, because a list here would
    // be wrong. The one in the plan had Naxxramas gated on quests 9121 to 9123 when this
    // server's own trigger asks for 9378, and a hand written manifest has no way to notice.
    for (auto const& itr : sObjectMgr.GetAreaTriggerTeleports())
    {
        AreaTriggerTeleport const& trigger = itr.second;
        if (!trigger.requiredCondition)
            continue;

        MapEntry const* pMapEntry = sMapStorage.LookupEntry<MapEntry>(trigger.destination.mapId);
        if (!pMapEntry || !pMapEntry->IsDungeon())
            continue;

        std::vector<ConditionEntry const*> leaves;
        CollectAttunementLeaves(trigger.requiredCondition, leaves);

        for (ConditionEntry const* pLeaf : leaves)
        {
            if (pLeaf->GetType() == CONDITION_QUESTREWARDED)
            {
                uint32 const questId = uint32(pLeaf->GetValue1());
                if (!pLeader->GetQuestRewardStatus(questId) || pMember->GetQuestRewardStatus(questId))
                    continue;

                Quest const* pQuest = sObjectMgr.GetQuestTemplate(questId);
                if (!pQuest)
                    continue;

                if (pMember->GetQuestStatus(questId) == QUEST_STATUS_NONE)
                {
                    // AddQuest asserts on a full log rather than refusing, and taking the
                    // server down over an attunement would be a poor trade.
                    if (!pMember->CanAddQuest(pQuest, false))
                        continue;

                    pMember->AddQuest(pQuest, nullptr);
                }

                // Objectives before the reward, since RewardQuest takes the required items
                // back off the player.
                pMember->FullQuestComplete(questId);
                pMember->RewardQuest(pQuest, 0, pMember, false);
                granted++;
            }
            else if (pLeaf->GetType() == CONDITION_ITEM)
            {
                uint32 const itemId = uint32(pLeaf->GetValue1());
                uint32 const wanted = std::max(uint32(pLeaf->GetValue2()), uint32(1));
                if (!pLeader->HasItemCount(itemId, wanted) || pMember->HasItemCount(itemId, wanted))
                    continue;

                uint32 const missing = wanted - pMember->GetItemCount(itemId);

                ItemPosCountVec dest;
                if (pMember->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, missing) != EQUIP_ERR_OK)
                    continue;

                pMember->StoreNewItem(dest, itemId, true);
                granted++;
            }
        }
    }

    if (granted)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] mirrored %u attunements from '%s' onto '%s'.",
            granted, pLeader->GetName(), pMember->GetName());

    return granted;
}

bool RaidGuildMgr::MatchMemberLevel(RaidGuildMember const& member, uint32 level) const
{
    if (!member.IsProvisioned() || !level || level > PLAYER_STRONG_MAX_LEVEL)
        return false;

    // Written to the table rather than applied to a Player, because this runs before the
    // session loads and that is the point. Level is a free parameter here, so a member
    // arriving at the wrong one and being corrected a second later would be visible as a
    // bot that spawns, then re-rolls its stats and loses talents in front of everyone.
    // Doing it first means it simply arrives right.
    //
    // The offline branch of .character level is the same write, and its comment is the
    // reason this is safe: everything else is recomputed at loading. That includes
    // InitTalentForLevel, which LoadFromDB calls after spells, so a member brought down to
    // a level it cannot afford its talents at has them refunded rather than kept.
    std::unique_ptr<QueryResult> result(CharacterDatabase.PQuery(
        "SELECT `level` FROM `characters` WHERE `guid` = '%u'", member.guid));
    if (!result || result->Fetch()[0].GetUInt32() == level)
        return false;

    CharacterDatabase.PExecute("UPDATE `characters` SET `level` = '%u', `xp` = 0 WHERE `guid` = '%u'",
        level, member.guid);
    return true;
}

uint32 RaidGuildMgr::CountMemberBinds(RaidGuildMember const& member) const
{
    if (!member.IsProvisioned())
        return 0;

    if (Player* pPlayer = FindSummonedMember(member))
        return uint32(pPlayer->GetBoundInstances().size());

    std::unique_ptr<QueryResult> result(CharacterDatabase.PQuery(
        "SELECT COUNT(*) FROM `character_instance` WHERE `guid` = '%u'", member.guid));
    return result ? result->Fetch()[0].GetUInt32() : 0;
}

uint32 RaidGuildMgr::ClearMemberBinds(RaidGuildMember const& member, Group* pGroup)
{
    if (!member.IsProvisioned())
        return 0;

    uint32 cleared = 0;
    Player* pPlayer = FindSummonedMember(member);

    if (!pPlayer)
    {
        // Deleting the rows of an offline character is how the rest of the server does
        // this too, in Group::ChangeLeader and in ConvertInstancesToGroup. Doing it before
        // the session loads is also the only race-free moment: after login the bot is
        // teleported to the leader within a couple of seconds, and if that lands it at an
        // instance door with a stale bind the answer is an assert rather than an error.
        std::unique_ptr<QueryResult> result(CharacterDatabase.PQuery(
            "SELECT COUNT(*) FROM `character_instance` WHERE `guid` = '%u'", member.guid));
        if (result)
            cleared = result->Fetch()[0].GetUInt32();

        if (cleared)
            CharacterDatabase.PExecute("DELETE FROM `character_instance` WHERE `guid` = '%u'", member.guid);

        return cleared;
    }

    Player::BoundInstancesMap& binds = pPlayer->GetBoundInstances();
    for (Player::BoundInstancesMap::iterator itr = binds.begin(); itr != binds.end();)
    {
        uint32 const mapId = itr->first;

        // Never the map it is standing on. Unbinding that is how a character ends up
        // inside an instance it has no claim to, which is a worse state than the stale
        // bind this is here to remove.
        if (pPlayer->IsInWorld() && pPlayer->GetMapId() == mapId)
        {
            ++itr;
            continue;
        }

        if (pGroup)
        {
            if (InstanceGroupBind* pGroupBind = pGroup->GetBoundInstance(mapId))
            {
                if (pGroupBind->state == itr->second.state)
                {
                    ++itr;
                    continue;
                }
            }
        }

        // Increments the iterator itself, since it erases through it.
        pPlayer->UnbindInstance(itr, false);
        cleared++;
    }

    return cleared;
}

void RaidGuildMgr::Update(uint32 diff)
{
    // Swapped out under the lock and run outside it, so a job that defers another does not
    // deadlock, and the new one waits for the next update rather than extending this one.
    std::vector<std::function<void()>> jobs;
    {
        std::lock_guard<std::mutex> lock(m_deferredLock);
        jobs.swap(m_deferred);
    }
    for (std::function<void()>& job : jobs)
        job();

    if (m_reconcileTimer > diff)
    {
        m_reconcileTimer -= diff;
        return;
    }

    m_reconcileTimer = RAIDGUILD_RECONCILE_INTERVAL;

    for (RaidGuildMember const& member : m_roster)
    {
        if (!member.subGroup)
            continue;

        Player* pPlayer = FindSummonedMember(member);
        if (!pPlayer || !pPlayer->IsInWorld())
            continue;

        Group* pGroup = pPlayer->GetGroup();
        if (!pGroup || !pGroup->isRaidGroup())
            continue;

        uint8 const wanted = member.subGroup - 1;
        if (pGroup->GetMemberGroup(pPlayer->GetObjectGuid()) == wanted)
            continue;

        // Silently declines a subgroup that is already full, which is the right answer to a
        // roster that asks for nine people in one of them. The member keeps the slot it was
        // given rather than the run stopping over a seating plan.
        pGroup->ChangeMembersGroup(pPlayer, wanted);
    }
}
