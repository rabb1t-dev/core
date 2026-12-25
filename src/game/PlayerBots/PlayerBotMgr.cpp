#include "Common.h"
#include "Policies/SingletonImp.h"
#include "PlayerBotMgr.h"
#include "ObjectMgr.h"
#include "World.h"
#include "WorldSession.h"
#include "AccountMgr.h"
#include "Config/Config.h"
#include "Chat.h"
#include "Player.h"
#include "Group.h"
#include "PlayerBotAI.h"
#include "PartyBotAI.h"
#include "BattleBotAI.h"
#include "BattleBotWaypoints.h"
#include "BattleGroundMgr.h"
#include "MapManager.h"
#include "Language.h"
#include "Utilities/Random.h"
#include "Spell.h"
#include "MotionMaster.h"
#include <algorithm>
#include <mutex>

INSTANTIATE_SINGLETON_1(PlayerBotMgr);


PlayerBotMgr::PlayerBotMgr()
{
    m_totalChance = 0;
    m_maxAccountId = 0;

    // Config
    m_confMinRandomBots         = 3;
    m_confMaxRandomBots         = 10;
    m_confRandomBotsRefresh     = 60000;
    m_confUpdateDiff            = 10000;
    m_confEnableRandomBots      = false;
    m_confDebug                 = false;
    m_confBattleBotAutoJoin     = false;

    // Time
    m_elapsedTime = 0;
    m_lastBotsRefresh = 0;
    m_lastUpdate = 0;
    m_lastBattleBotQueueUpdate = 0;
}

PlayerBotMgr::~PlayerBotMgr()
{

}

void PlayerBotMgr::LoadConfig()
{
    m_confEnableRandomBots = sConfig.GetBoolDefault("RandomBot.Enable", false);
    m_confMinRandomBots = sConfig.GetIntDefault("RandomBot.MinBots", 3);
    m_confMaxRandomBots = sConfig.GetIntDefault("RandomBot.MaxBots", 10);
    m_confRandomBotsRefresh = sConfig.GetIntDefault("RandomBot.Refresh", 60000);
    m_confAllowSaving = sConfig.GetBoolDefault("PlayerBot.AllowSaving", false);
    m_confDebug = sConfig.GetBoolDefault("PlayerBot.Debug", false);
    m_confUpdateDiff = sConfig.GetIntDefault("PlayerBot.UpdateMs", 10000);
    m_confBattleBotAutoJoin = sConfig.GetBoolDefault("BattleBot.AutoJoin", false);

    if (!sWorld.getConfig(CONFIG_BOOL_FORCE_LOGOUT_DELAY))
        m_tempBots.clear();
}

void PlayerBotMgr::Load()
{
    // 1- Clean
    DeleteAll();
    m_bots.clear();
    m_tempBots.clear();
    m_totalChance = 0;

    // 2- Configuration
    LoadConfig();

    // 3- Load usable account ID
    std::unique_ptr<QueryResult> result = LoginDatabase.PQuery(
                              "SELECT MAX(`id`)"
                              " FROM `account`");
    if (!result)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "Playerbot: unable to load max account id.");
        return;
    }
    Field* fields = result->Fetch();
    m_maxAccountId = fields[0].GetUInt32() + 10000;

    // 4- LoadFromDB
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> [PlayerBotMgr] Loading Bots ...");
    result = CharacterDatabase.PQuery(
                 "SELECT char_guid, chance, ai"
                 " FROM playerbot");
    if (!result)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "Table `playerbot` is empty.");
    else
    {
        do
        {
            fields = result->Fetch();
            uint32 guid = fields[0].GetUInt32();
            uint32 acc = GenBotAccountId();
            uint32 chance = fields[1].GetUInt32();

            std::shared_ptr<PlayerBotEntry> entry = std::make_shared<PlayerBotEntry>(guid, acc, chance);
            entry->ai.reset(CreatePlayerBotAI(fields[2].GetCppString()));
            entry->ai->botEntry = entry.get();
            if (!sObjectMgr.GetPlayerNameByGUID(guid, entry->name))
                entry->name = "<Unknown>";
            entry->ai->OnBotEntryLoad(entry.get());
            m_bots.insert({ entry->playerGUID, entry });
            m_totalChance += chance;
        }
        while (result->NextRow());
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "%u bots loaded", m_bots.size());
    }

    // 5- Check config/DB
    if (m_confMinRandomBots >= m_bots.size() && !m_bots.empty())
        m_confMinRandomBots = m_bots.size() - 1;
    if (m_confMaxRandomBots > m_bots.size())
        m_confMaxRandomBots = m_bots.size();
    if (m_confMaxRandomBots <= m_confMinRandomBots)
        m_confMaxRandomBots = m_confMinRandomBots + 1;

    // 6- Start initial bots
    if (m_confEnableRandomBots)
    {
        for (uint32 i = 0; i < m_confMinRandomBots; i++)
            AddRandomBot();
    }

    // 7- Fill stats info
    m_stats.confMaxOnline = m_confMaxRandomBots;
    m_stats.confMinOnline = m_confMinRandomBots;
    m_stats.totalBots = m_bots.size();
    m_stats.confRandomBotsRefresh = m_confRandomBotsRefresh;
    m_stats.confUpdateDiff = m_confUpdateDiff;

    // 8- Show stats if debug
    if (m_confDebug)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[PlayerBotMgr] Between %u and %u bots online", m_confMinRandomBots, m_confMaxRandomBots);
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[PlayerBotMgr] %u now loading", m_stats.loadingCount);
    }
}

void PlayerBotMgr::DeleteAll()
{
    m_stats.onlineCount = 0;
    m_stats.loadingCount = 0;

    for (auto i = m_bots.begin(); i != m_bots.end(); i++)
    {
        if (i->second->state != PB_STATE_OFFLINE)
        {
            OnBotLogout(i->second.get());
            m_totalChance += i->second->chance;
        }
    }
    m_tempBots.clear();

    if (m_confDebug)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[PlayerBotMgr] Deleting all bots [OK]");
}

void PlayerBotMgr::OnBotLogin(PlayerBotEntry *e)
{
    e->state = PB_STATE_ONLINE;
    if (m_confDebug)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[PlayerBot][Login]  '%s' GUID:%u Acc:%u", e->name.c_str(), e->playerGUID, e->accountId);
}
void PlayerBotMgr::OnBotLogout(PlayerBotEntry *e)
{
    e->state = PB_STATE_OFFLINE;
    if (m_confDebug)
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[PlayerBot][Logout] '%s' GUID:%u Acc:%u", e->name.c_str(), e->playerGUID, e->accountId);
}

void PlayerBotMgr::OnPlayerInWorld(Player* player)
{
    if (PlayerBotEntry* e = player->GetSession()->GetBot())
    {
        player->SetAI(e->ai.get());
        e->ai->SetPlayer(player);
        e->ai->OnPlayerLogin();
    }
}

void PlayerBotMgr::Update(uint32 diff)
{
    // Temporary bots.
    std::map<uint32, uint32>::iterator it;
    for (it = m_tempBots.begin(); it != m_tempBots.end(); ++it)
    {
        if (it->second < diff)
            it->second = 0;
        else
            it->second -= diff;
    }
    it = m_tempBots.begin();
    while (it != m_tempBots.end())
    {
        if (!it->second)
        {
            // Update of "chatBot" too.
            for (auto iter = m_bots.begin(); iter != m_bots.end(); ++iter)
                if (iter->second->accountId == it->first)
                {
                    iter->second->state = PB_STATE_OFFLINE; // Will get logged out at next WorldSession::Update call
                    m_bots.erase(iter);
                    break;
                }
            m_tempBots.erase(it);
            it = m_tempBots.begin();
        }
        else
            ++it;
    }

    m_elapsedTime += diff;
    if (!((m_elapsedTime - m_lastUpdate) > m_confUpdateDiff))
        return; // No need to update
    m_lastUpdate = m_elapsedTime;

    for (auto iter = m_bots.begin(); iter != m_bots.end();)
    {
        if (!m_confEnableRandomBots && !iter->second->customBot)
        {
            ++iter;
            continue;
        }

        if (iter->second->state == PB_STATE_ONLINE)
        {
            if (iter->second->requestRemoval)
            {
                if (iter->second->ai && iter->second->ai->me)
                {
                    if (!iter->second->ai->me->IsAlive())
                    {
                        // don't leave permanent corpse
                        iter->second->ai->me->ResurrectPlayer(1.0f);
                        iter->second->ai->me->SpawnCorpseBones();
                    }
                    iter->second->ai->me->RemoveFromGroup();
                }

                DeleteBot(iter);

                if (WorldSession* sess = sWorld.FindSession(iter->second->accountId))
                    sess->LogoutPlayer(m_confAllowSaving);

                iter->second->requestRemoval = false;

                if (iter->second->customBot)
                    iter = m_bots.erase(iter);
                else
                    ++iter;
                continue;
            }
        }

        // Connection of pending bots
        if (iter->second->state != PB_STATE_LOADING)
        {
            ++iter;
            continue;
        }

        WorldSession* sess = sWorld.FindSession(iter->second->accountId);

        if (!sess)
        {
            // This may happen : just wait for the World to add the session.
            ++iter;
            continue;
        }

        if (iter->second->ai->OnSessionLoaded(iter->second.get(), sess))
        {
            OnBotLogin(iter->second.get());
            m_stats.loadingCount--;

            if (iter->second->isChatBot)
                m_stats.onlineChat++;
            else
                m_stats.onlineCount++;
        }
        else
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "PLAYERBOT: Unable to load session id %u", iter->second->accountId);
            DeleteBot(iter);

            if (iter->second->customBot)
                iter = m_bots.erase(iter);
            else
                ++iter;
            continue;
        }

        ++iter;
    }

    if (m_confBattleBotAutoJoin && (m_lastBattleBotQueueUpdate <= (sWorld.GetGameTime() - 10)))
    {
        m_lastBattleBotQueueUpdate = sWorld.GetGameTime();
        for (uint32 queueType = BATTLEGROUND_QUEUE_AV; queueType < MAX_BATTLEGROUND_QUEUE_TYPES; ++queueType)
        {
            bool hasPlayerInQueue[MAX_BATTLEGROUND_BRACKETS] = {};
            uint32 queuedAllianceCount[MAX_BATTLEGROUND_BRACKETS] = {};
            uint32 queuedHordeCount[MAX_BATTLEGROUND_BRACKETS] = {};
            BattleGroundQueue const& bgQueue = sBattleGroundMgr.m_battleGroundQueues[queueType];
            for (auto const& itr : bgQueue.m_queuedPlayers)
            {
                if (itr.second.groupInfo->isInvitedToBgInstanceGuid)
                    continue;

                if (Player* pPlayer = sObjectAccessor.FindPlayer(itr.first))
                {
                    BattleGroundTypeId bgTypeId = itr.second.groupInfo->bgTypeId;
                    BattleGroundBracketId bgBracketId = pPlayer->GetBattleGroundBracketIdFromLevel(bgTypeId);
                    if (bgBracketId == BG_BRACKET_ID_NONE)
                        continue;

                    if (itr.second.groupInfo->groupTeam == ALLIANCE)
                        ++queuedAllianceCount[bgBracketId];
                    else
                        ++queuedHordeCount[bgBracketId];

                    if (!pPlayer->IsBot())
                        hasPlayerInQueue[bgBracketId] = true;
                }
            }

            for (uint32 bracketId = BG_BRACKET_ID_FIRST; bracketId < MAX_BATTLEGROUND_BRACKETS; ++bracketId)
            {
                if (!hasPlayerInQueue[bracketId])
                    continue;

                if (!queuedAllianceCount[bracketId] && !queuedHordeCount[bracketId])
                    continue;

                BattleGroundTypeId bgTypeId = BattleGroundMgr::BgTemplateId(BattleGroundQueueTypeId(queueType));
                BattleGround* bg = sBattleGroundMgr.GetBattleGroundTemplate(bgTypeId);
                ASSERT(bg);

                uint32 const minLevel = bg->GetMinLevel() + 10 * bracketId;
                ASSERT(minLevel <= PLAYER_MAX_LEVEL);
                uint32 const maxLevel = std::min<uint32>(minLevel + 9, PLAYER_MAX_LEVEL);

                for (uint32 i = queuedAllianceCount[bracketId]; i < bg->GetMinPlayersPerTeam(); ++i)
                {
                    uint32 const botLevel = urand(minLevel, maxLevel);
                    AddBattleBot(BattleGroundQueueTypeId(queueType), ALLIANCE, botLevel, true);
                }
                for (uint32 i = queuedHordeCount[bracketId]; i < bg->GetMinPlayersPerTeam(); ++i)
                {
                    uint32 const botLevel = urand(minLevel, maxLevel);
                    AddBattleBot(BattleGroundQueueTypeId(queueType), HORDE, botLevel, true);
                }
            }
        }
    }

    if (m_confEnableRandomBots)
    {
        uint32 updatesCount = (m_elapsedTime - m_lastBotsRefresh) / m_confRandomBotsRefresh;
        for (uint32 i = 0; i < updatesCount; ++i)
        {
            AddOrRemoveBot();
            m_lastBotsRefresh += m_confRandomBotsRefresh;
        }
    }
}

/*
Toutes les X minutes, ajoute ou enleve un bot.
*/
bool PlayerBotMgr::AddOrRemoveBot()
{
    uint32 alea = urand(m_confMinRandomBots, m_confMaxRandomBots);
    /*
    10 --- --- --- --- --- --- --- --- --- --- 20 bots
                NumActuel
    [alea ici : remove    ][    ici, add    ]
    */
    if (alea > m_stats.onlineCount)
        return AddRandomBot();
    else
        return DeleteRandomBot();

}

bool PlayerBotMgr::AddBot(PlayerBotAI* ai)
{
    // Find a correct accountid ?
    std::shared_ptr<PlayerBotEntry> e = std::make_shared<PlayerBotEntry>();
    e->ai.reset(ai);
    e->accountId = GenBotAccountId();
    e->playerGUID = sObjectMgr.GeneratePlayerLowGuid();
    e->customBot = true;
    ai->botEntry = e.get();
    m_bots.insert({ e->playerGUID, e });
    return AddBot(e->playerGUID, false);
}

bool PlayerBotMgr::AddBot(uint32 playerGUID, bool chatBot, PlayerBotAI* pAI)
{
    uint32 accountId = 0;
    auto iter = m_bots.find(playerGUID);
    if (iter == m_bots.end())
        accountId = sObjectMgr.GetPlayerAccountIdByGUID(playerGUID);
    else
        accountId = iter->second->accountId;

    if (!accountId)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL, "Player account %u not found...", playerGUID);
        return false;
    }

    if (sWorld.FindSession(accountId))
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "[PlayerBotMgr] Account %u is already online!", accountId);
        return false;
    }

    std::shared_ptr<PlayerBotEntry> e;
    if (iter != m_bots.end())
    {
        e = iter->second;

        if (pAI) // new AI
        {
            e->ai.reset(pAI);
            e->customBot = true;
        }
    }
    else
    {
        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL, "[PlayerBotMgr] Adding temporary PlayerBot with GUID %u.", playerGUID);
        e = std::make_shared<PlayerBotEntry>();
        e->state        = PB_STATE_LOADING;
        e->playerGUID   = playerGUID;
        e->chance       = 10;
        e->accountId    = accountId;
        e->isChatBot    = chatBot;
        if (pAI)
        {
            e->ai.reset(pAI);
            e->customBot = true;
        }
        else
        {
            e->ai.reset(new PlayerBotAI(nullptr));
            e->customBot = false;
        }
        m_bots.insert({ playerGUID , e });
    }

    e->ai->botEntry = e.get();
    e->state = PB_STATE_LOADING;
    WorldSession* session = new WorldSession(accountId, nullptr, sAccountMgr.GetSecurity(accountId), 0, LOCALE_enUS);
    session->SetBot(e);
    sWorld.AddSession(session);
    m_stats.loadingCount++;
    if (chatBot)
        AddTempBot(accountId, 20000);

    return true;
}

bool PlayerBotMgr::AddRandomBot()
{
    uint32 alea = urand(0, m_totalChance);
    bool done = false;
    for (auto it = m_bots.begin(); it != m_bots.end() && !done; it++)
    {
        if (it->second->state != PB_STATE_OFFLINE)
            continue;
        if (it->second->customBot)
            continue;
        uint32 chance = it->second->chance;

        if (chance >= alea)
        {
            AddBot(it->first);
            done = true;
        }
        alea -= chance;
    }
    return done;
}

void PlayerBotMgr::AddTempBot(uint32 account, uint32 time)
{
    m_tempBots[account] = time;
}

void PlayerBotMgr::RefreshTempBot(uint32 account)
{
    if (m_tempBots.find(account) != m_tempBots.end())
    {
        uint32& delay = m_tempBots[account];
        if (delay < 1000)
            delay = 1000;
    }
}

bool PlayerBotMgr::DeleteBot(uint32 playerGUID)
{
    auto iter = m_bots.find(playerGUID);
    if (iter == m_bots.end())
        return false;

    return DeleteBot(iter);
}

bool PlayerBotMgr::DeleteBot(std::map<uint64, std::shared_ptr<PlayerBotEntry>>::iterator iter)
{
    if (iter->second->state == PB_STATE_LOADING)
        m_stats.loadingCount--;
    else if (iter->second->state == PB_STATE_ONLINE)
        m_stats.onlineCount--;

    OnBotLogout(iter->second.get());
    return true;
}

bool PlayerBotMgr::DeleteRandomBot()
{
    if (m_stats.onlineCount < 1)
        return false;
    uint32 idDelete = urand(0, m_stats.onlineCount);
    uint32 onlinePassed = 0;
    std::map<uint32, PlayerBotEntry*>::iterator iter;
    for (auto iter = m_bots.begin(); iter != m_bots.end(); iter++)
    {
        if (!iter->second->customBot && !iter->second->isChatBot && iter->second->state == PB_STATE_ONLINE)
        {
            onlinePassed++;
            if (onlinePassed == idDelete)
            {
                OnBotLogout(iter->second.get());
                m_stats.onlineCount--;
                return true;
            }
        }
    }
    return false;
}

// Which races a class is allowed to roll, over and above what the game itself permits.
//
// Preference rather than mechanics: the classes below always look the same way, so a group
// assembled out of bots reads like one somebody actually rolled. Returning an empty list means no
// restriction and every race the game allows stays in play, which is what happens for Alliance.
static void GetPreferredRacesForClass(uint8 playerClass, Team playerTeam, std::vector<uint32>& races)
{
    races.clear();

    if (playerTeam != HORDE)
        return;

    switch (playerClass)
    {
        case CLASS_DRUID:
            races = { RACE_TAUREN };
            break;
        case CLASS_ROGUE:
        case CLASS_WARLOCK:
            races = { RACE_UNDEAD };
            break;
        case CLASS_WARRIOR:
            races = { RACE_UNDEAD, RACE_ORC };
            break;
        case CLASS_MAGE:
            // Undead and troll are the only Horde mages, and trolls are reserved for priests.
            races = { RACE_UNDEAD };
            break;
        case CLASS_PRIEST:
            races = { RACE_UNDEAD, RACE_TROLL };
            break;
        default:
            // Hunter and shaman keep their full spread minus trolls, which is handled below.
            break;
    }
}

uint8 SelectRandomRaceForClass(uint8 playerClass, Team playerTeam)
{
    std::vector<uint32> preferred;
    GetPreferredRacesForClass(playerClass, playerTeam, preferred);

    std::vector<uint32> validRaces;
    for (uint32 raceId = 1; raceId < MAX_RACES; ++raceId)
    {
        if (playerTeam == ALLIANCE)
        {
            if (!((1 << (raceId - 1)) & RACEMASK_ALLIANCE))
                continue;
        }
        else if (playerTeam == HORDE)
        {
            if (!((1 << (raceId - 1)) & RACEMASK_HORDE))
                continue;

            // Trolls exist only as priests.
            if (raceId == RACE_TROLL && playerClass != CLASS_PRIEST)
                continue;
        }

        if (!preferred.empty() &&
            std::find(preferred.begin(), preferred.end(), raceId) == preferred.end())
            continue;

        if (sObjectMgr.GetPlayerInfo(raceId, playerClass))
            validRaces.push_back(raceId);
    }

    // A preference that turns out to name nothing the game will accept is worse than no
    // preference, so fall back rather than refusing to make the bot at all.
    if (validRaces.empty() && (!preferred.empty() || playerTeam == HORDE))
    {
        for (uint32 raceId = 1; raceId < MAX_RACES; ++raceId)
        {
            if (playerTeam == ALLIANCE && !((1 << (raceId - 1)) & RACEMASK_ALLIANCE))
                continue;
            if (playerTeam == HORDE && !((1 << (raceId - 1)) & RACEMASK_HORDE))
                continue;

            if (sObjectMgr.GetPlayerInfo(raceId, playerClass))
                validRaces.push_back(raceId);
        }
    }

    if (validRaces.empty())
        return 0;

    return SelectRandomContainerElement(validRaces);
}

// Gender follows from the race and class together, so it cannot be rolled independently of them.
uint8 SelectGenderForBot(uint8 playerClass, uint8 race)
{
    // A troll is only ever a priest, and always female.
    if (race == RACE_TROLL)
        return GENDER_FEMALE;

    // Orcs and tauren are always male, whatever they rolled as.
    if (race == RACE_ORC || race == RACE_TAUREN)
        return GENDER_MALE;

    // Everything else is male except the three caster classes, which are free to be either.
    switch (playerClass)
    {
        case CLASS_PRIEST:
        case CLASS_MAGE:
        case CLASS_WARLOCK:
            return urand(0, 1) ? GENDER_FEMALE : GENDER_MALE;
    }

    return GENDER_MALE;
}

void PlayerBotMgr::AddBattleBot(BattleGroundQueueTypeId queueType, Team botTeam, uint32 botLevel, bool temporary)
{
    std::vector<uint32> availableClasses = { CLASS_WARRIOR, CLASS_HUNTER, CLASS_ROGUE, CLASS_MAGE, CLASS_WARLOCK, CLASS_PRIEST, CLASS_DRUID };
    if (botTeam == HORDE)
        availableClasses.push_back(CLASS_SHAMAN);
    else
        availableClasses.push_back(CLASS_PALADIN);

    uint8 botClass = SelectRandomContainerElement(availableClasses);
    uint8 botRace = SelectRandomRaceForClass(botClass, botTeam);
    if (!botRace)
        return;

    // Spawn bot on GM Island
    uint32 const instanceId = sMapMgr.GetContinentInstanceId(1, 16224.356f, 16284.763f);
    BattleBotAI* ai = new BattleBotAI(botRace, botClass, botLevel, 1, instanceId, 16224.356f, 16284.763f, 13.175f, 4.56f, queueType, temporary);
    AddBot(ai);

    if (botTeam == ALLIANCE)
    {
        if (temporary)
        {
            sWorld.SendWorldTextToBGAndQueue(LANG_ALLIANCE_BATTLEBOT_TEMP_ADDED, botLevel, queueType, botLevel, queueType);
            sLog.Out(LOG_BG, LOG_LVL_BASIC, "[PlayerBotMgr] Adding temporary level %u alliance battlebot to bg queue %u.", botLevel, queueType);
        }
        else
        {
            sWorld.SendWorldTextToBGAndQueue(LANG_ALLIANCE_BATTLEBOT_ADDED, botLevel, queueType, botLevel, queueType);
            sLog.Out(LOG_BG, LOG_LVL_BASIC, "[PlayerBotMgr] Adding level %u alliance battlebot to bg queue %u.", botLevel, queueType);
        }
    }
    else
    {
        if (temporary)
        {
            sWorld.SendWorldTextToBGAndQueue(LANG_HORDE_BATTLEBOT_TEMP_ADDED, botLevel, queueType, botLevel, queueType);
            sLog.Out(LOG_BG, LOG_LVL_BASIC, "[PlayerBotMgr] Adding temporary level %u horde battlebot to bg queue %u.", botLevel, queueType);
        }
        else
        {
            sWorld.SendWorldTextToBGAndQueue(LANG_HORDE_BATTLEBOT_ADDED, botLevel, queueType, botLevel, queueType);
            sLog.Out(LOG_BG, LOG_LVL_BASIC, "[PlayerBotMgr] Adding level %u horde battlebot to bg queue %u.", botLevel, queueType);
        }
    }
}

void PlayerBotMgr::DeleteBattleBots()
{
    for (auto const& itr : m_bots)
    {
        if (dynamic_cast<BattleBotAI*>(itr.second->ai.get()))
            itr.second->requestRemoval = true;
    }
    m_confBattleBotAutoJoin = false;
}

bool PlayerBotMgr::ForceAccountConnection(WorldSession* sess)
{
    if (sess->GetBot())
        return sess->GetBot()->state != PB_STATE_OFFLINE;

    // Temporary bots.
    return m_tempBots.find(sess->GetAccountId()) != m_tempBots.end();
}

bool PlayerBotMgr::IsPermanentBot(uint32 playerGUID)
{
    auto iter = m_bots.find(playerGUID);
    return iter != m_bots.end();
}

bool PlayerBotMgr::IsChatBot(uint32 playerGuid)
{
    auto iter = m_bots.find(playerGuid);
    return iter != m_bots.end() && iter->second->isChatBot;
}

void PlayerBotMgr::AddAllBots()
{
    for (auto it = m_bots.begin(); it != m_bots.end(); it++)
    {
        if (!it->second->isChatBot && it->second->state == PB_STATE_OFFLINE)
            AddBot(it->first);
    }
}

bool ChatHandler::HandleBotReloadCommand(char * args)
{
    sPlayerBotMgr.Load();
    SendSysMessage("PlayerBot system reloaded");
    return true;
}

bool ChatHandler::HandleBotAddRandomCommand(char * args)
{
    uint32 count = 1;
    char* sCount = strtok((char*)args, " ");
    if (sCount)
        count = uint32(atoi(sCount));
    for (uint32 i = 0; i < count; ++i)
        sPlayerBotMgr.AddRandomBot();
    PSendSysMessage("%u bots added", count);
    return true;
}

bool ChatHandler::HandleBotStopCommand(char * args)
{
    sPlayerBotMgr.DeleteAll();
    SendSysMessage("All the bots have been unloaded.");
    return true;
}

bool ChatHandler::HandleBotAddAllCommand(char * args)
{
    sPlayerBotMgr.AddAllBots();
    SendSysMessage("All bots have been loaded.");
    return true;
}

bool ChatHandler::HandleBotAddCommand(char* args)
{
    uint32 guid = 0;
    char *charname = nullptr;
    if (*args)
    {
        charname = strtok((char*)args, " ");
        if (charname && strcmp(charname, "") == 0)
            return false;

        guid = sObjectMgr.GetPlayerGuidByName(charname).GetCounter();
        if (!guid)
        {
            PSendSysMessage("Player not found : '%s'", charname);
            SetSentErrorMessage(true);
            return false;
        }
    }
    if (!guid || !sPlayerBotMgr.AddBot(guid))
    {
        SendSysMessage("[PlayerBotMgr] Unable to load bot.");
        return true;
    }
    PSendSysMessage("[PlayerBotMgr] Bot added : '%s', GUID=%u", charname ? charname : "NULL", guid);
    return true;
}

bool ChatHandler::HandleBotDeleteCommand(char * args)
{
    char *charname = strtok((char*)args, " ");

    if (!charname || strcmp(charname, "") == 0)
    {
        SendSysMessage("Syntax : $playerName");
        SetSentErrorMessage(true);
        return false;
    }
    uint32 lowGuid = sObjectMgr.GetPlayerGuidByName(charname).GetCounter();
    if (!lowGuid)
    {
        PSendSysMessage("Unable to find player: '%s'", charname);
        SetSentErrorMessage(true);
        return false;
    }
    if (sPlayerBotMgr.DeleteBot(lowGuid))
    {
        PSendSysMessage("Bot %s (GUID:%u) disconnected.", charname, lowGuid);
        return true;
    }
    else
    {
        PSendSysMessage("Bot %s (GUID:%u) : unable to disconnect.", charname, lowGuid);
        SetSentErrorMessage(true);
        return false;
    }
}

bool ChatHandler::HandleBotInfoCommand(char * args)
{
    uint32 online = sWorld.GetActiveSessionCount();

    PlayerBotStats stats = sPlayerBotMgr.GetStats();
    SendSysMessage("-- PlayerBot stats --");
    PSendSysMessage("Min:%u Max:%u Total:%u", stats.confMinOnline, stats.confMaxOnline, stats.totalBots);
    PSendSysMessage("Loading : %u, Online : %u, Chat : %u", stats.loadingCount, stats.onlineCount, stats.onlineChat);
    PSendSysMessage("%up + %ub = %u",
                    (online - stats.onlineCount), stats.onlineCount, online);
    return true;
}

bool ChatHandler::HandleBotStartCommand(char * args)
{
    sPlayerBotMgr.Start();
    return true;
}

bool ChatHandler::PartyBotAddRequirementCheck(Player const* pPlayer, Player const* pTarget)
{
    if (pPlayer->IsTaxiFlying())
    {
        SendSysMessage("Cannot add bots while flying.");
        return false;
    }

    // Spawning bots inside BG will cause server crash on BG end.
    if (pPlayer->InBattleGround())
    {
        SendSysMessage("Cannot add bots inside battlegrounds.");
        return false;
    }

    if (Group const* pGroup = pPlayer->GetGroup())
    {
        // A full party is not the ceiling, since the group is promoted to a raid on join.
        if (pGroup->GetMembersCount() >= MAX_RAID_SIZE)
        {
            SendSysMessage("Cannot add more bots. Group is full.");
            return false;
        }

        uint32 const maxBots = sWorld.getConfig(CONFIG_UINT32_PARTY_BOT_MAX_BOTS);
        if (maxBots && (pGroup->GetMembersCount() - 1 >= maxBots))
        {
            SendSysMessage("Cannot add more bots. Bot limit reached.");
            return false;
        }
    }

    if (Map const* pMap = pPlayer->GetMap())
    {
        if (pMap->IsDungeon() &&
            pMap->GetPlayers().getSize() >= pMap->GetMapEntry()->maxPlayers)
        {
            SendSysMessage("Cannot add more bots. Instance is full.");
            return false;
        }
    }

    if (pTarget && pTarget->GetTeam() != pPlayer->GetTeam())
    {
        SendSysMessage("Cannot clone enemy faction characters.");
        return false;
    }

    // Restrictions when the command is made public to avoid abuse. Asked of the handler and not
    // of the session, for the same reason as the level argument below: a driven command runs in
    // the puppet's session with the caller's authority, and the puppet has no reason to be a game
    // master. Read off the session, these refuse a scripted setup step for being in a dungeon --
    // which is where a raid test necessarily starts.
    if (GetAccessLevel() <= SEC_PLAYER && !sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_SKIP_CHECKS))
    {
        if (pPlayer->IsDead())
        {
            SendSysMessage("Cannot add bots while dead.");
            return false;
        }

        if (pPlayer->IsInCombat())
        {
            SendSysMessage("Cannot add bots while in combat.");
            return false;
        }

        if (pPlayer->GetMap()->IsDungeon())
        {
            SendSysMessage("Cannot add bots while inside instances.");
            return false;
        }

        // Clone command.
        if (pTarget)
        {
            if (pTarget->IsDead())
            {
                SendSysMessage("Cannot clone dead characters.");
                return false;
            }

            if (pTarget->IsInCombat())
            {
                SendSysMessage("Cannot clone characters that are in combat.");
                return false;
            }

            if (pTarget->GetLevel() > pPlayer->GetLevel() + 10)
            {
                SendSysMessage("Cannot clone higher level characters.");
                return false;
            }
        }
    }

    return true;
}

// Where to put a bot that is about to appear beside a player.
//
// This used to be five yards at a rolled angle, and a rolled angle puts the body on the mob side of
// the player about as often as not. A bot arriving is a player arriving: it is aggroed on sight,
// before its AI has had a single tick in which to decide anything. A tank spawned 4.8 yards from a
// full health Ghostly Raider and its very first tick already read attackers=1 with mythreat=0 and
// topthreat=0 -- it had done nothing, and was being hit. The rest of the group then joined through
// the ordinary "a party member is under attack" path, which is correct behaviour, and the player
// saw a party that spawned and immediately pulled a pack they had been careful to avoid.
//
// Nothing in the combat AI was choosing that fight. SelectAttackTarget already refuses anything the
// group is not fighting; the group was simply put somewhere it would be attacked. So the angle is
// chosen rather than rolled, using the same question the movement code asks before it steps
// anywhere: would standing here wake something that is not already fighting us.
//
// Rings are tried inside-out from the usual five yards, because the nearer spots are the ones the
// player expects and a bot appearing eleven yards away looks broken in open ground. If every
// direction is compromised the player is standing in the pack already, and the honest answer is the
// first candidate rather than a refusal to spawn -- declining to add the bot would be worse than
// adding it where the player is standing anyway.
static void PickPartyBotSpawnPoint(Player* pPlayer, float& x, float& y, float& z)
{
    // The margin the bot's own movement checks use, so the spawn agrees with what the bot will
    // consider a safe place to stand a moment later.
    static constexpr float SPAWN_AGGRO_MARGIN = 3.0f;
    static constexpr float SPAWN_RINGS[] = { 5.0f, 7.0f, 9.0f };
    static constexpr int SPAWN_ANGLE_STEPS = 12;

    // Still randomised, so a party of four does not stack on one bearing; only the search order is.
    float const baseAngle = frand(0.0f, 2.0f * M_PI_F);

    bool haveFallback = false;
    float fallbackX = 0.0f, fallbackY = 0.0f, fallbackZ = 0.0f;

    for (float const ring : SPAWN_RINGS)
    {
        for (int step = 0; step < SPAWN_ANGLE_STEPS; ++step)
        {
            float const angle = baseAngle + (2.0f * M_PI_F * float(step)) / float(SPAWN_ANGLE_STEPS);

            float cx, cy, cz;
            pPlayer->GetNearPoint(pPlayer, cx, cy, cz, 0, ring, angle);

            if (!haveFallback)
            {
                fallbackX = cx;
                fallbackY = cy;
                fallbackZ = cz;
                haveFallback = true;
            }

            if (!pPlayer->FindUnengagedCreatureAggroedByPosition(cx, cy, cz, SPAWN_AGGRO_MARGIN))
            {
                x = cx;
                y = cy;
                z = cz;
                return;
            }
        }
    }

    x = fallbackX;
    y = fallbackY;
    z = fallbackZ;
}

bool ChatHandler::HandlePartyBotAddCommand(char* args)
{
    Player* pPlayer = m_session->GetPlayer();
    if (!pPlayer)
        return false;

    if (!PartyBotAddRequirementCheck(pPlayer, nullptr))
    {
        SetSentErrorMessage(true);
        return false;
    }

    if (!args)
    {
        SendSysMessage("Incorrect syntax. Expected role or class.");
        SetSentErrorMessage(true);
        return false;
    }

    uint8 botClass = 0;
    uint32 botLevel = pPlayer->GetLevel();
    CombatBotRoles botRole = ROLE_INVALID;
    std::string botSpec;

    if (char* arg1 = ExtractArg(&args))
    {
        std::string option = arg1;
        if (option == "warrior")
            botClass = CLASS_WARRIOR;
        else if (option == "paladin" && pPlayer->GetTeam() == ALLIANCE)
            botClass = CLASS_PALADIN;
        else if (option == "hunter")
            botClass = CLASS_HUNTER;
        else if (option == "rogue")
            botClass = CLASS_ROGUE;
        else if (option == "priest")
            botClass = CLASS_PRIEST;
        else if (option == "shaman" && pPlayer->GetTeam() == HORDE)
            botClass = CLASS_SHAMAN;
        else if (option == "mage")
            botClass = CLASS_MAGE;
        else if (option == "warlock")
            botClass = CLASS_WARLOCK;
        else if (option == "druid")
            botClass = CLASS_DRUID;
        else if (option == "dps")
        {
            botClass = PickRandomValue(CLASS_WARRIOR, CLASS_HUNTER, CLASS_ROGUE, CLASS_MAGE, CLASS_WARLOCK);
            botRole = CombatBotBaseAI::IsMeleeDamageClass(botClass) ? ROLE_MELEE_DPS : ROLE_RANGE_DPS;
        }
        else if (option == "healer")
        {
            std::vector<uint32> dpsClasses = { CLASS_PRIEST, CLASS_DRUID };
            if (pPlayer->GetTeam() == HORDE)
                dpsClasses.push_back(CLASS_SHAMAN);
            else
                dpsClasses.push_back(CLASS_PALADIN);
            botClass = SelectRandomContainerElement(dpsClasses);
            botRole = ROLE_HEALER;
        }
        else if (option == "tank")
        {
            botClass = CLASS_WARRIOR;
            botRole = ROLE_TANK;
        }

        // An explicit role after the class, so that the classes with more than one job can be
        // asked for the one that is wanted. Without this the role came from AutoAssignRole, which
        // infers it from talents, and at low level the only templates authored are damage twinks -
        // so a shaman asked for as a healer arrived as enhancement, and a druid as balance.
        //
        // Only consumed when it really is a role name: the next argument is otherwise a level, and
        // taking it for a role would eat it. The longer of two words that share a prefix is
        // always tried first -- "healer" before "heal", "meleedps" before "melee" -- though
        // ExtractLiteralArg would reject the short form anyway, since it requires whitespace or
        // end of string after the literal.
        if (botClass && botRole == ROLE_INVALID)
        {
            // Matched literal by literal rather than pulled off and compared, because pulling it
            // off cannot be undone. ExtractArg reaches strtok, which writes its terminator over
            // the separator in the caller's buffer, so "mage 60 fire-pve" becomes "mage\0" then
            // "60\0fire-pve"; putting the pointer back to the start of "60" restores the position
            // and not the string, and the level parse below then runs into the terminator and the
            // spec is unreachable. That is `.partybot add mage 60 fire-pve` silently arriving with
            // no spec at all: six of the nine authored specs failed their own test that way, each
            // reporting a build belonging to whichever template the fallback happened to pick.
            //
            // ExtractLiteralArg only touches the buffer when the literal matches, which is exactly
            // the lookahead this wants.
            static struct { char const* word; CombatBotRoles role; } const roleWords[] =
            {
                { "tank",     ROLE_TANK       },
                { "healer",   ROLE_HEALER     },
                { "heal",     ROLE_HEALER     },
                { "meleedps", ROLE_MELEE_DPS  },
                { "melee",    ROLE_MELEE_DPS  },
                { "rangedps", ROLE_RANGE_DPS  },
                { "ranged",   ROLE_RANGE_DPS  },
                { "caster",   ROLE_RANGE_DPS  },
            };

            CombatBotRoles requested = ROLE_INVALID;
            char const* roleWord = nullptr;

            for (auto const& entry : roleWords)
            {
                if (ExtractLiteralArg(&args, entry.word))
                {
                    requested = entry.role;
                    roleWord = entry.word;
                    break;
                }
            }

            // Last, because "dps" is a prefix of nothing here but is resolved against the class
            // rather than named outright, and keeping it out of the table above keeps the table a
            // plain mapping.
            if (requested == ROLE_INVALID && ExtractLiteralArg(&args, "dps"))
            {
                requested = CombatBotBaseAI::IsMeleeDamageClass(botClass) ? ROLE_MELEE_DPS
                                                                         : ROLE_RANGE_DPS;
                roleWord = "dps";
            }

            if (requested != ROLE_INVALID)
            {
                std::string const roleOption = roleWord;
                if (!CombatBotBaseAI::GetDefaultSpecNameForRole(botClass, requested))
                {
                    // Refused rather than quietly ignored. A mage asked to tank has no talent
                    // tree, no armour and no threat tools for it, and spawning something that
                    // cannot do the job is worse than saying so.
                    PSendSysMessage("That class cannot fill the %s role.", roleOption.c_str());
                    SetSentErrorMessage(true);
                    return false;
                }

                botRole = requested;
            }
        }

        // Prevent setting a custom level for bots unless the account is a GM or skipping checks is
        // enabled. Asked of the handler rather than of the session, because those are different
        // questions the moment a command is being driven rather than typed: `.harness exec` runs
        // in the puppet character's session with the caller's authority, and reading the session
        // asks whether the puppet is a game master, which it has no reason to be.
        //
        // Silently, and that is what made it worth finding. The level was left unconsumed and the
        // spec parse below took it: `.partybot add mage 60 fire-pve` set the spec name to "60",
        // which FindPremadeSpecByName accepts as an entry id, so the bot came back wearing
        // premade template sixty and the fire build was never applied. Six of the nine authored
        // specs failed their own test that way, each reporting a build belonging to some other
        // spec entirely, and nothing anywhere said the argument had been misread.
        if (GetAccessLevel() > SEC_PLAYER || sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_SKIP_CHECKS))
            ExtractUInt32(&args, botLevel);

        // Optional trailing spec, by name or entry. Role cannot express which of two builds
        // sharing it is wanted, so `.partybot add mage fire-pve` is the only way to insist.
        if (char* arg2 = ExtractArg(&args))
            botSpec = arg2;
    }

    if (!botClass)
    {
        SendSysMessage("Incorrect syntax. Expected role or class.");
        SetSentErrorMessage(true);
        return false;
    }

    uint8 botRace = SelectRandomRaceForClass(botClass, pPlayer->GetTeam());
    if (!botRace)
    {
        SendSysMessage("Unable to select race for bot.");
        SetSentErrorMessage(true);
        return false;
    }

    float x, y, z;
    PickPartyBotSpawnPoint(pPlayer, x, y, z);

    PartyBotAI* ai = new PartyBotAI(pPlayer, nullptr, botRole, botRace, botClass, botLevel, pPlayer->GetMapId(), pPlayer->GetMap()->GetInstanceId(), x, y, z, pPlayer->GetOrientation());
    ai->m_specName = botSpec;
    if (sPlayerBotMgr.AddBot(ai))
        SendSysMessage("New party bot added.");
    else
    {
        delete ai;
        SendSysMessage("Error spawning bot.");
        SetSentErrorMessage(true);
        return false;
    }

    return true;
}

bool ChatHandler::HandlePartyBotCloneCommand(char* args)
{
    Player* pPlayer = m_session->GetPlayer();
    if (!pPlayer)
        return false;

    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    if (!PartyBotAddRequirementCheck(pPlayer, pTarget))
    {
        SetSentErrorMessage(true);
        return false;
    }

    uint8 botRace = pTarget->GetRace();
    uint8 botClass = pTarget->GetClass();

    float x, y, z;
    PickPartyBotSpawnPoint(pPlayer, x, y, z);

    PartyBotAI* ai = new PartyBotAI(pPlayer, pTarget, ROLE_INVALID, botRace, botClass, pPlayer->GetLevel(), pPlayer->GetMapId(), pPlayer->GetMap()->GetInstanceId(), x, y, z, pPlayer->GetOrientation());
    if (sPlayerBotMgr.AddBot(ai))
        SendSysMessage("New party bot added.");
    else
    {
        delete ai;
        SendSysMessage("Error spawning bot.");
        SetSentErrorMessage(true);
        return false;
    }

    return true;
}

bool ChatHandler::HandlePartyBotLoadCommand(char* args)
{
    Player* pPlayer = m_session->GetPlayer();
    if (!pPlayer)
        return false;

    std::string name = ExtractPlayerNameFromLink(&args);
    if (name.empty())
    {
        SendSysMessage(LANG_PLAYER_NOT_FOUND);
        SetSentErrorMessage(true);
        return false;
    }

    ObjectGuid guid = sObjectMgr.GetPlayerGuidByName(name).GetCounter();
    if (!guid)
    {
        SendSysMessage(LANG_PLAYER_NOT_FOUND);
        SetSentErrorMessage(true);
        return false;
    }

    if (sObjectAccessor.FindPlayerNotInWorld(guid))
    {
        SendSysMessage("Player is already online!");
        SetSentErrorMessage(true);
        return false;
    }

    float x, y, z;
    PickPartyBotSpawnPoint(pPlayer, x, y, z);

    PartyBotAI* pAI = new PartyBotAI(pPlayer, pPlayer->GetMapId(), pPlayer->GetMap()->GetInstanceId(), x, y, z, pPlayer->GetOrientation());

    if (!sPlayerBotMgr.AddBot(guid, false, pAI))
    {
        delete pAI;
        SendSysMessage("Error spawning bot.");
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("Loading %s as party bot.", name.c_str());
    return true;
}

bool ChatHandler::HandlePartyBotSetRoleCommand(char* args)
{
    if (!args)
        return false;

    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    CombatBotRoles role = ROLE_INVALID;
    std::string roleStr = args;

    if (roleStr == "tank")
        role = ROLE_TANK;
    else if (roleStr == "dps")
        role = CombatBotBaseAI::IsMeleeDamageClass(pTarget->GetClass()) ? ROLE_MELEE_DPS : ROLE_RANGE_DPS;
    else if (roleStr == "meleedps")
        role = ROLE_MELEE_DPS;
    else if (roleStr == "rangedps")
        role = ROLE_RANGE_DPS;
    else if (roleStr == "healer")
        role = ROLE_HEALER;

    if (role == ROLE_INVALID)
        return false;

    if (pTarget->AI())
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
        {
            pAI->m_role = role;
            pAI->ResetSpellData();
            pAI->PopulateSpellData();
            PSendSysMessage("%s is now a %s.", pTarget->GetName(), roleStr.c_str());
            return true;
        }
    }

    SendSysMessage("Target is not a party bot.");
    SetSentErrorMessage(true);
    return false;
}

bool ChatHandler::HandlePartyBotAttackStartCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Unit* pTarget = GetSelectedUnit();
    if (!pTarget || (pTarget == pPlayer))
    {
        SendSysMessage(LANG_SELECT_CHAR_OR_CREATURE);
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    // A boss whose adds are held and banished, not yet pulled: the raid's opening is planned
    // instead -- banishes, tanks on their adds and the main tank on the boss, all at once.
    if (Creature* pBoss = pTarget->ToCreature())
    {
        // A boss that patrols past another one. Every bot runs to the target on this order, and
        // gathered on Baron Geddon beside Shazzrah the raid is standing in both.
        std::string tooClose;
        if (PartyBotAI::IsPullTooCloseToAnotherBoss(pBoss, &tooClose))
        {
            SendSysMessage(tooClose.c_str());
            SetSentErrorMessage(true);
            return false;
        }

        std::string refusal;
        if (PartyBotAI::StartPackOpener(pGroup, pBoss, pPlayer, &refusal))
        {
            PSendSysMessage("Opening on %s: tanks and warlocks take their places, the main tank pulls the pack "
                            "back to them, warlocks banish as it comes. Stay where you are.", pBoss->GetName());
            return true;
        }
        // Refused for a reason that makes the pull unsafe: nobody attacks, rather than every bot
        // running at the boss with no opener at all.
        if (!refusal.empty())
        {
            SendSysMessage(refusal.c_str());
            SetSentErrorMessage(true);
            return false;
        }
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    if (pMember->IsValidAttackTarget(pTarget))
                    {
                        // An order to attack outranks whatever the bot was told to wait for, and
                        // both of these states refuse movement on every tick, so leaving either in
                        // place accepts the order and then declines to act on it: the bot stands
                        // where it was, and its pet stays passive along with it.
                        if (pAI->IsPulling())
                            pAI->EndPull();

                        if (pAI->IsHolding())
                            pAI->ReleaseHold();

                        // Told to go, so the aggro rule stands aside for the trip. Without this the
                        // order is accepted and then quietly declined: the route to anything nobody
                        // is fighting yet runs into that mob's own radius, which was enough to
                        // refuse it.
                        //
                        // This is the movement exemption only, and it expires when the mob enters
                        // combat because that is when the bot no longer needs it. What the group is
                        // to kill is a separate, longer lived instruction, set below.
                        pAI->SetGroupAttackOrder(pTarget->GetObjectGuid());

                        // The kill target is the damage dealers'; a tank holding a boss the
                        // instance wants held stays on it, as does one holding an add while
                        // another tank has the ordered mob.
                        if (pAI->KeepsBossOverOrder(pTarget) || pAI->KeepsHeldMobOverOrder(pTarget))
                            continue;

                        pMember->SetAttackOrders(pTarget->GetObjectGuid());
                        pAI->AttackStart(pTarget);
                    }
                }
            }
        }
    }

    PSendSysMessage("All party bots are now attacking %s.", pTarget->GetName());
    return true;
}

void StopPartyBotAttackHelper(PartyBotAI* pAI, Player* pBot)
{
    // Told to stop, so the standing instruction goes with it. Left in place it would put the bot
    // straight back on the same mob on the next tick, which is the order surviving the countermand.
    pAI->ClearGroupAttackOrder();

    // And the pet, which took none of this. A stopped warlock used to stand still while its
    // voidwalker carried on, holding the mob in combat and its own threat on it, which reads from
    // the outside as the order being ignored.
    pAI->StopPet();

    pBot->AttackStop(true);
    pBot->InterruptNonMeleeSpells(false);
    if (!pBot->IsStopped())
        pBot->StopMoving();
    // Chase was the only way a bot in combat used to travel, so clearing it was enough to stop
    // one. It no longer is: a bot steering round a pack is on a point movement instead, and that
    // survived this untouched -- the bot kept walking to a destination chosen for a fight it had
    // just been told to leave, which from the outside is a bot ignoring the order.
    MovementGeneratorType const moving = pBot->GetMotionMaster()->GetCurrentMovementGeneratorType();
    if (moving == CHASE_MOTION_TYPE || moving == POINT_MOTION_TYPE)
        pBot->GetMotionMaster()->Clear();
    if (pAI->m_updateTimer.GetExpiry() < 3000)
        pAI->m_updateTimer.Reset(3000);
}

bool ChatHandler::HandlePartyBotAttackStopCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Unit* pTarget = GetSelectedUnit();
    if (!pTarget || (pTarget == pPlayer))
    {
        SendSysMessage(LANG_SELECT_CHAR_OR_CREATURE);
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    if (pMember->GetVictim() == pTarget)
                        StopPartyBotAttackHelper(pAI, pMember);
                }
            }
        }
    }

    PSendSysMessage("All party bots have stopped attacking %s.", pTarget->GetName());
    return true;
}

bool ChatHandler::HandlePartyBotAoECommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Unit* pTarget = GetSelectedUnit();
    if (!pTarget || !pPlayer->IsValidAttackTarget(pTarget, true))
    {
        SendSysMessage(LANG_SELECT_CHAR_OR_CREATURE);
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    for (auto const& pSpell : pAI->m_spells.raw.spells)
                    {
                        if (pSpell && pSpell->IsAreaOfEffectSpell() &&
                           !pSpell->IsPositiveSpell() &&
                            pSpell->IsTargetInRange(pMember, pTarget))
                        {
                            if (pMember->GetCurrentSpell(CURRENT_GENERIC_SPELL) &&
                               !pMember->GetCurrentSpell(CURRENT_GENERIC_SPELL)->m_spellInfo->IsAreaOfEffectSpell())
                                pMember->InterruptSpell(CURRENT_GENERIC_SPELL);

                            if (pMember->CastSpell(pTarget, pSpell, false) == SPELL_CAST_OK)
                                break;
                        }
                    }
                }
            }
        }
    }

    PSendSysMessage("All party bots are casting AoE spells at %s.", pTarget->GetName());
    return true;
}

bool ChatHandler::HandlePartyBotStartCastingCommand(char * args)
{
    return HandlePartyBotToggleCastingCommand(true);
}

bool ChatHandler::HandlePartyBotStopCastingCommand(char * args)
{
    return HandlePartyBotToggleCastingCommand(false);
}

bool ChatHandler::HandlePartyBotToggleCastingCommand(bool allowCasting)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    if (pTarget && (pTarget != pPlayer))
    {
        if (pTarget->AI())
        {
            if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
            {
                if (allowCasting)
                {
                    pAI->m_preventCasting = false;
                    PSendSysMessage("%s will be allowed to cast spells.", pTarget->GetName());
                }
                else
                {
                    pAI->m_preventCasting = true;
                    pTarget->InterruptNonMeleeSpells(false);
                    PSendSysMessage("%s will no longer cast spells.", pTarget->GetName());
                }
                return true;
            }
        }
        SendSysMessage("Target is not a party bot.");
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    if (allowCasting)
                    {
                        pAI->m_preventCasting = false;
                    }
                    else
                    {
                        pAI->m_preventCasting = true;
                        pMember->InterruptNonMeleeSpells(false);
                    }
                }
            }
        }
    }

    if (allowCasting)
        SendSysMessage("All bots are now allowed to cast spells again.");
    else
        SendSysMessage("All bots are now forbidden from casting spells.");

    return true;
}

static std::map<std::string, RaidTargetIcon> raidTargetIcons =
{
    { "star",     RAID_TARGET_ICON_STAR     },
    { "circle",   RAID_TARGET_ICON_CIRCLE   },
    { "diamond",  RAID_TARGET_ICON_DIAMOND  },
    { "triangle", RAID_TARGET_ICON_TRIANGLE },
    { "moon",     RAID_TARGET_ICON_MOON     },
    { "square",   RAID_TARGET_ICON_SQUARE   },
    { "cross",    RAID_TARGET_ICON_CROSS    },
    { "skull",    RAID_TARGET_ICON_SKULL    },
};

bool ChatHandler::HandlePartyBotControlMarkCommand(char* args)
{
    std::string mark = args;
    auto itrMark = raidTargetIcons.find(mark);
    if (itrMark == raidTargetIcons.end())
    {
        SendSysMessage("Unknown target mark. Valid names are: star, circle, diamond, triangle, moon, square, cross, skull");
        SetSentErrorMessage(true);
        return false;
    }

    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    if (pTarget && (pTarget != pPlayer))
    {
        if (pTarget->AI())
        {
            if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
            {
                PSendSysMessage("%s will crowd control %s.", pTarget->GetName(), args);
                pAI->m_marksToCC.push_back(itrMark->second);
                return true;
            }
        }
        SendSysMessage("Target is not a party bot.");
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    pAI->m_marksToCC.push_back(itrMark->second);
                }
            }
        }
    }

    PSendSysMessage("All party bots will crowd control %s.", args);
    return true;
}

bool ChatHandler::HandlePartyBotFocusMarkCommand(char* args)
{
    std::string mark = args;
    auto itrMark = raidTargetIcons.find(mark);
    if (itrMark == raidTargetIcons.end())
    {
        SendSysMessage("Unknown target mark. Valid names are: star, circle, diamond, triangle, moon, square, cross, skull");
        SetSentErrorMessage(true);
        return false;
    }

    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    if (pTarget && (pTarget != pPlayer))
    {
        if (pTarget->AI())
        {
            if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
            {
                if (std::find(pAI->m_marksToFocus.begin(), pAI->m_marksToFocus.end(), itrMark->second) != pAI->m_marksToFocus.end())
                {
                    PSendSysMessage("%s already have focus %s.", pTarget->GetName(), args);
                    return false;
                }

                PSendSysMessage("%s will focus %s.", pTarget->GetName(), args);
                pAI->m_marksToFocus.push_back(itrMark->second);
                return true;
            }
        }
        SendSysMessage("Target is not a party bot.");
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    if (std::find(pAI->m_marksToFocus.begin(), pAI->m_marksToFocus.end(), itrMark->second) != pAI->m_marksToFocus.end())
                    {
                        // Already have focus mark
                        continue;
                    }
                    pAI->m_marksToFocus.push_back(itrMark->second);
                }
            }
        }
    }

    PSendSysMessage("All party bots will focus %s.", args);
    return true;
}

bool ChatHandler::HandlePartyBotClearMarksCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    if (pTarget && (pTarget != pPlayer))
    {
        if (pTarget->AI())
        {
            if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
            {
                PSendSysMessage("All mark assignments cleared for %s.", pTarget->GetName());
                pAI->m_marksToCC.clear();
                pAI->m_marksToFocus.clear();
                return true;
            }
        }
        SendSysMessage("Target is not a party bot.");
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            if (pMember == pPlayer)
                continue;

            if (pMember->AI())
            {
                if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
                {
                    pAI->m_marksToCC.clear();
                    pAI->m_marksToFocus.clear();
                }
            }
        }
    }

    SendSysMessage("Mark assignments cleared for all bots.");
    return true;
}

bool HandlePartyBotComeToMeHelper(Player* pBot, Player* pPlayer)
{
    if (pBot->AI() && pBot->IsAlive() && pBot->IsInMap(pPlayer) && !pBot->HasUnitState(UNIT_STATE_NO_FREE_MOVE))
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pBot->AI()))
        {
            if (pBot->GetVictim())
                StopPartyBotAttackHelper(pAI, pBot);

            if (pBot->GetStandState() != UNIT_STAND_STATE_STAND)
                pBot->SetStandState(UNIT_STAND_STATE_STAND);

            // Being sent for ends whatever was keeping it in place. A bot still holding from an
            // earlier pull arrived and then stood exactly where it landed, because the follow in
            // UpdateAI is skipped for a held bot, and standing at the commander's feet ignoring
            // them is not what asking it to come over means. Ordinary AI issues the follow once it
            // finds the bot standing still, so clearing these is all that is needed for it to fall
            // back in behind the group on arrival.
            // And every other standing instruction: the group's attack order, a pack opener, a
            // boss formation order. A boss order outlived every wipe and nothing cancelled it.
            pAI->CancelOrders();

            pBot->InterruptSpellsWithInterruptFlags(SPELL_INTERRUPT_FLAG_MOVEMENT);

            // Straight there if the line is clear, and a leg round the side if it is not. This
            // used to be an unconditional MonsterMove, which in a tight instance means the bot
            // walks the shortest line to its commander through whatever happens to be standing on
            // it. SafeMoveTo takes the first safe leg instead; the follow that resumes on arrival
            // closes the rest, re-judging as it goes.
            if (!pAI->SafeMoveTo(pPlayer->GetPositionX(), pPlayer->GetPositionY(),
                                 pPlayer->GetPositionZ()))
            {
                // No way round, so straight there. Refusing was wrong: this is not the AI choosing
                // to close on something, it is a player saying come here, and pull avoidance has
                // no business overruling that. In a corridor with mobs down both sides no bot
                // finds a clean leg, so every one of them refused at once and the command reported
                // that nobody in the group could move -- which read as the bots being broken.
                //
                // The player can see what is between them and their group; let them own the call.
                pBot->GetMotionMaster()->MovePoint(0, pPlayer->GetPositionX(), pPlayer->GetPositionY(),
                                                   pPlayer->GetPositionZ(),
                                                   MOVE_PATHFINDING | MOVE_RUN_MODE);
            }

            return true;
        }
    }

    return false;
}

bool ChatHandler::HandlePartyBotComeToMeCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    bool ok = false;

    if (pTarget && pTarget != pPlayer)
    {
        if (ok = HandlePartyBotComeToMeHelper(pTarget, pPlayer))
            PSendSysMessage("%s is coming to your position.", pTarget->GetName());
        else
            PSendSysMessage("%s is not a party bot or it cannot move.", pTarget->GetName());
        return ok;
    }
    else if (Group* pGroup = pPlayer->GetGroup())
    {
        bool ok = false;
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            if (Player* pMember = itr->getSource())
            {
                if (pMember == pPlayer)
                    continue;

                ok = HandlePartyBotComeToMeHelper(pMember, pPlayer) || ok;
            }
        }

        if (ok)
            SendSysMessage("All party bots are coming to your position.");
        else
            SendSysMessage("There are no party bots in the group or they cannot move.");
        return ok;
    }

    SendSysMessage("You are not in a group.");
    SetSentErrorMessage(true);
    return false;
}

bool HandlePartyBotUseGObjectHelper(Player* pTarget, GameObject* pGo)
{
    if (pTarget->AI())
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
        {
            if (pTarget->IsWithinDist(pGo, INTERACTION_DISTANCE))
            {
                pGo->Use(pTarget);
                return true;
            }
        }
    }

    return false;
}

// Whether following the player through this object is sensible, or merely possible.
//
// The case this exists for is a buff shrine: the player clicks it, and the four bots standing
// behind him should not be the only ones in the group without the buff. Copying every use
// would be wrong though -- a chest would be looted five times over, and the Altar of the
// Deeps behind Aku'mai would teleport the whole group out from under the player. So the test
// is narrow: a button or goober whose linked trap casts something that is not a teleport.
static bool IsWorthCopyingToPartyBots(GameObject const* pGo)
{
    GameObjectInfo const* pInfo = pGo->GetGOInfo();
    if (!pInfo)
        return false;

    if (pInfo->type != GAMEOBJECT_TYPE_BUTTON && pInfo->type != GAMEOBJECT_TYPE_GOOBER)
        return false;

    uint32 const trapEntry = pInfo->GetLinkedGameObjectEntry();
    if (!trapEntry)
        return false;

    GameObjectInfo const* pTrapInfo = sObjectMgr.GetGameObjectTemplate(trapEntry);
    if (!pTrapInfo || pTrapInfo->type != GAMEOBJECT_TYPE_TRAP || !pTrapInfo->trap.spellId)
        return false;

    SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(pTrapInfo->trap.spellId);
    if (!pSpell)
        return false;

    // A teleport is the one effect that moving the whole group through would be a surprise
    // rather than a convenience, so it is the one that disqualifies the object.
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        if (pSpell->Effect[i] == SPELL_EFFECT_TELEPORT_UNITS)
            return false;

    return true;
}

// Make up the numbers on a summoning ritual the player has just started.
//
// Blackrock Spire's altar is the case: the Blackrock Altar (175706) is a world-spawned ritual
// needing three participants, and its spell is what starts Pyroguard Emberseer's event. A player
// with bots has nobody else to click it, so the encounter could not be started at all. The
// player's click is taken as the instruction, and the nearest bots join until the count is met.
//
// Only an ownerless ritual. One a player created -- Ritual of Summoning, Ritual of Doom -- has its
// own rules about who may join, and a bot joining a Ritual of Doom is a bot volunteering to be the
// one it kills.
static void PartyBotsJoinSummoningRitual(Player* pUser, GameObject* pGo, Group* pGroup)
{
    GameObjectInfo const* pInfo = pGo->GetGOInfo();
    if (!pInfo || pGo->GetOwnerGuid() || !pInfo->summoningRitual.reqParticipants)
        return;

    // Deliberately wider than for a shrine. Everybody is standing round the altar rather than
    // queued at a button, and the nearest bots are the ones taken.
    float const range = INTERACTION_DISTANCE * 6.0f;

    std::vector<std::pair<float, Player*>> candidates;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == pUser || !pMember->IsInWorld() || !pMember->IsAlive())
            continue;

        if (pMember->GetMap() != pGo->GetMap() || !pMember->IsWithinDist(pGo, range))
            continue;

        if (pMember->IsInCombat() || pGo->HasUniqueUser(pMember))
            continue;

        if (!dynamic_cast<PartyBotAI*>(pMember->AI()))
            continue;

        candidates.emplace_back(pMember->GetDistance(pGo), pMember);
    }

    std::sort(candidates.begin(), candidates.end(),
              [](std::pair<float, Player*> const& a, std::pair<float, Player*> const& b)
              {
                  return a.first < b.first;
              });

    uint32 joined = 0;
    for (auto const& candidate : candidates)
    {
        if (pGo->GetUniqueUseCount() >= pInfo->summoningRitual.reqParticipants)
            break;
        ++joined;

        Player* pMember = candidate.second;

        // Standing still and doing nothing else, which is what the channel it is about to start
        // requires: the visual is broken by movement, and the ritual's own spell is cancelled if
        // a participant drops out before it completes.
        pMember->InterruptNonMeleeSpells(false);
        if (!pMember->IsStopped())
            pMember->StopMoving();
        pMember->GetMotionMaster()->Clear(false, true);
        pMember->GetMotionMaster()->MoveIdle();
        pMember->SetFacingToObject(pGo);

        pGo->Use(pMember);
    }

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
             "[BotCombat] ritual leader='%s' go=%u joined=%u of %u candidates, users now %u of %u, "
             "spell %u",
             pUser->GetName(), pGo->GetEntry(), joined, uint32(candidates.size()),
             pGo->GetUniqueUseCount(), pInfo->summoningRitual.reqParticipants,
             pInfo->summoningRitual.spellId);
}

void PartyBotsCopyGameObjectUse(Player* pUser, GameObject* pGo)
{
    // Party bots never start a copy themselves. Asked of the AI rather than IsBot, which is also
    // true of a harness-driven leader standing in for the player.
    if (!pUser || !pGo || dynamic_cast<PartyBotAI*>(pUser->AI()))
        return;

    Group* pGroup = pUser->GetGroup();
    if (!pGroup)
        return;

    if (pGo->GetGoType() == GAMEOBJECT_TYPE_SUMMONING_RITUAL)
    {
        PartyBotsJoinSummoningRitual(pUser, pGo, pGroup);
        return;
    }

    if (!IsWorthCopyingToPartyBots(pGo))
        return;

    // Deliberately wider than INTERACTION_DISTANCE. Bots follow at a few yards and arrive
    // strung out, so requiring the player's own five yards would buff whichever two happened
    // to be closest and silently skip the rest -- which reads as the feature being broken.
    float const range = INTERACTION_DISTANCE * 4.0f;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == pUser)
            continue;

        if (!pMember->IsInWorld() || !pMember->IsAlive() || pMember->GetMap() != pGo->GetMap())
            continue;

        if (!pMember->IsWithinDist(pGo, range))
            continue;

        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
            pGo->Use(pMember);
    }
}

bool ChatHandler::HandlePartyBotUseGObjectCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Player* pTarget = GetSelectedPlayer();

    GameObject* pGo = getSelectedGameObject();
    if (!pGo)
    {
        SendSysMessage(LANG_COMMAND_NOGAMEOBJECTFOUND);
        return false;
    }

    bool ok = false;

    if (pTarget && pTarget != pPlayer)
    {
        if (ok = HandlePartyBotUseGObjectHelper(pTarget, pGo))
            PSendSysMessage("%s has used the object.", pTarget->GetName());
        else
            PSendSysMessage("%s is not in range or is not a party bot.", pTarget->GetName());
        return ok;
    }
    else if (Group* pGroup = pPlayer->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            if (Player* pMember = itr->getSource())
                ok = HandlePartyBotUseGObjectHelper(pMember, pGo) || ok;
        }

        if (ok)
            SendSysMessage("All party bots in range have used the object.");
        else
            SendSysMessage("There are no party bots in range of the object.");
        return ok;
    }

    SendSysMessage("You are not in a group.");
    SetSentErrorMessage(true);
    return false;
}

bool HandlePartyBotPauseApplyHelper(Player* pTarget, uint32 duration)
{
    if (pTarget->AI())
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
        {
            pAI->m_updateTimer.Reset(duration);

            if (duration)
            {
                pTarget->StopMoving();
                pTarget->GetMotionMaster()->MoveIdle();

                // The pet too, and this one matters more here than anywhere else: pausing stops
                // the bot's tick, so UpdatePetCombat never runs again to call the pet off. A
                // paused warlock's voidwalker would fight on by itself for the whole five minutes
                // with nothing left able to recall it.
                pAI->StopPet();
            }

            return true;
        }
    }

    return false;
}

bool ChatHandler::HandlePartyBotPauseHelper(char* args, bool pause)
{
    bool all = false;
    uint32 duration = 0;
    if (char* arg1 = ExtractArg(&args))
    {
        if (!(all = (strcmp(arg1, "all") == 0)) && pause)
            duration = atoi(arg1);

        if (char* arg2 = ExtractArg(&args))
        {
            if (!duration && pause)
                duration = atoi(arg2);
            else if (!all)
                all = strcmp(arg2, "all") == 0;
        }
    }

    if (pause && !duration)
        duration = 5 * MINUTE * IN_MILLISECONDS;

    if (all)
    {
        Player* pPlayer = GetSession()->GetPlayer();
        Group* pGroup = pPlayer->GetGroup();
        if (!pGroup)
        {
            SendSysMessage("You are not in a group.");
            SetSentErrorMessage(true);
            return false;
        }

        bool success = false;
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            if (Player* pMember = itr->getSource())
            {
                if (pMember == pPlayer)
                    continue;

                if (HandlePartyBotPauseApplyHelper(pMember, duration))
                    success = true;
            }
        }

        if (success)
        {
            if (pause)
                PSendSysMessage("All party bots paused for %u seconds.", (duration / IN_MILLISECONDS));
            else
                SendSysMessage("All party bots unpaused.");
        }
        else
            SendSysMessage("No party bots in group.");
    }
    else
    {
        Player* pTarget = GetSelectedPlayer();
        if (!pTarget)
        {
            SendSysMessage(LANG_NO_CHAR_SELECTED);
            SetSentErrorMessage(true);
            return false;
        }

        if (HandlePartyBotPauseApplyHelper(pTarget, duration))
        {
            if (pause)
                PSendSysMessage("%s paused for %u seconds.", pTarget->GetName(), (duration / IN_MILLISECONDS));
            else
                PSendSysMessage("%s unpaused.", pTarget->GetName());
        }

        else
            SendSysMessage("Target is not a party bot.");
    }

    return true;
}

bool ChatHandler::HandlePartyBotPauseCommand(char* args)
{
    return HandlePartyBotPauseHelper(args, true);
}

bool ChatHandler::HandlePartyBotUnpauseCommand(char* args)
{
    return HandlePartyBotPauseHelper(args, false);
}

// The party bot AI behind a group member, or nothing if that member is a real player.
static PartyBotAI* GetPartyBotAI(Player* pMember)
{
    if (!pMember || !pMember->AI())
        return nullptr;

    return dynamic_cast<PartyBotAI*>(pMember->AI());
}

// The bot in the group answering to a name, or nothing if the name belongs to nobody there.
static Player* FindGroupBot(Player* pCommander, std::string name)
{
    if (!normalizePlayerName(name))
        return nullptr;

    Player* pNamed = ObjectAccessor::FindPlayerByName(name.c_str());
    if (!pNamed || !pNamed->IsInSameGroupWith(pCommander) || !GetPartyBotAI(pNamed))
        return nullptr;

    return pNamed;
}

// The puller each group has settled on, remembered until it is changed.
//
// Kept here rather than on the group itself because it means nothing to the rest of the group code,
// and keyed by group id because that is what a party and a raid have in common. Nothing cleans this
// up when a group breaks apart: a stale entry names a bot that is no longer a member, which the
// lookup below already has to handle, and it is dropped the first time it is asked for.
//
// Guarded because maps update on a thread pool, so two groups on two maps reach this at once.
static std::unordered_map<uint32 /*groupId*/, ObjectGuid> s_designatedPullers;
static std::mutex s_designatedPullersLock;

// The bot this group has been told to pull with, or nothing if the choice is still automatic. A
// designation outlives the state of the bot it names, so all of it is checked again on the way out:
// the bot can have left the group, logged out, or stopped being a bot since it was set.
static Player* GetDesignatedPuller(Group* pGroup)
{
    std::lock_guard<std::mutex> guard(s_designatedPullersLock);
    auto itr = s_designatedPullers.find(pGroup->GetId());
    if (itr == s_designatedPullers.end())
        return nullptr;

    Player* pPuller = ObjectAccessor::FindPlayer(itr->second);
    if (!pPuller || !pGroup->IsMember(itr->second) || !GetPartyBotAI(pPuller))
    {
        s_designatedPullers.erase(itr);
        return nullptr;
    }

    return pPuller;
}

// Which bot should do the pulling.
//
// Preference is about who can pull without walking into the pack, and then about who the mob comes
// back to. A tank with a gun or a bow is both at once, so it goes first: the mob arrives on the one
// member meant to hold it, where a hunter's or a mage's pull hands the tank a mob to take back. A
// hunter is next, then anyone else with something to shoot -- a wand counts -- and a tank with
// nothing to shoot is the fallback, because it can afford to be hit on the way back from a body pull.
static Player* SelectPuller(Group* pGroup, Player* pCommander)
{
    Player* pHunter = nullptr;
    Player* pRangedPuller = nullptr;
    Player* pRangedTank = nullptr;
    Player* pTank = nullptr;

    // Among tanks, the main tank: the lowest guid, as every bot works it out. Group order gave
    // Drakkisath to the second tank and left the main tank to pick up a guard.
    auto const lower = [](Player* pA, Player* pB) { return !pB || pA->GetGUIDLow() < pB->GetGUIDLow(); };

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (pMember == pCommander)
            continue;

        PartyBotAI* pAI = GetPartyBotAI(pMember);
        if (!pAI)
            continue;

        if (pAI->GetRangedAttackSpellId())
        {
            if (pAI->m_role == ROLE_TANK)
            {
                if (lower(pMember, pRangedTank))
                    pRangedTank = pMember;
                continue;
            }

            if (pMember->GetClass() == CLASS_HUNTER)
            {
                if (!pHunter)
                    pHunter = pMember;
            }
            else if (!pRangedPuller)
                pRangedPuller = pMember;
        }
        else if (pAI->m_role == ROLE_TANK && lower(pMember, pTank))
        {
            pTank = pMember;
        }
    }

    if (pRangedTank)
        return pRangedTank;

    if (pHunter)
        return pHunter;

    return pRangedPuller ? pRangedPuller : pTank;
}

// Hold every bot in the group except the puller, anchored where each already stands.
static uint32 HoldGroupForPull(Group* pGroup, Player* pCommander, Player* pPuller, ObjectGuid pullTargetGuid)
{
    uint32 held = 0;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (pMember == pCommander || pMember == pPuller)
            continue;

        if (PartyBotAI* pAI = GetPartyBotAI(pMember))
        {
            // Anchored where the bot is standing rather than on the commander, so that a group
            // already spread out over its formation stays spread out instead of piling onto one
            // spot the moment it is told to wait.
            pAI->BeginHold(pMember->GetPositionX(), pMember->GetPositionY(), pMember->GetPositionZ(),
                           pullTargetGuid);
            ++held;
        }
    }

    return held;
}

bool ChatHandler::HandlePartyBotPullCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();
    Unit* pTarget = GetSelectedUnit();
    if (!pTarget || !pPlayer->IsValidAttackTarget(pTarget, true))
    {
        SendSysMessage(LANG_SELECT_CHAR_OR_CREATURE);
        SetSentErrorMessage(true);
        return false;
    }

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    // Named bot if one was given, otherwise whoever setpuller nominated, otherwise the best
    // available. Taking a name rather than a selection because the selection is already spoken for:
    // it is the mob being pulled.
    Player* pPuller = nullptr;
    char* nameArg = ExtractArg(&args);

    // This used to take a number of seconds to pause the damage dealers for. It no longer waits on a
    // clock, so a number here is old habit rather than a bot nobody can find, and saying so is more
    // use than reporting that "10" is not in the group.
    if (nameArg && *nameArg && strspn(nameArg, "0123456789") == strlen(nameArg))
    {
        SendSysMessage("Pull no longer takes a duration; the group now waits until the mob reaches "
                       "it. Pass a bot name to choose the puller, or nothing to pick one.");
        nameArg = nullptr;
    }

    if (nameArg)
    {
        // A name here is a one-off for this pull and deliberately does not change the standing
        // choice, so that reaching for a different bot once does not quietly reassign the job.
        pPuller = FindGroupBot(pPlayer, nameArg);
        if (!pPuller)
        {
            PSendSysMessage("%s is not a party bot in your group.", nameArg);
            SetSentErrorMessage(true);
            return false;
        }
    }
    else if (Player* pDesignated = GetDesignatedPuller(pGroup))
    {
        // A corpse cannot pull, and refusing outright would mean re-nominating somebody every time
        // the usual puller goes down. The designation is left alone so it comes back with the bot.
        if (pDesignated->IsAlive())
            pPuller = pDesignated;
        else
            PSendSysMessage("%s is your puller but is dead, so this one goes to somebody else.",
                            pDesignated->GetName());
    }

    if (!pPuller)
        pPuller = SelectPuller(pGroup, pPlayer);

    if (!pPuller)
    {
        SendSysMessage("No party bot in the group can pull.");
        SetSentErrorMessage(true);
        return false;
    }

    PartyBotAI* pPullerAI = GetPartyBotAI(pPuller);
    if (!pPuller->IsValidAttackTarget(pTarget) ||
        !pPullerAI->BeginPull(pTarget, pPlayer->GetPositionX(), pPlayer->GetPositionY(), pPlayer->GetPositionZ()))
    {
        PSendSysMessage("%s cannot pull %s.", pPuller->GetName(), pTarget->GetName());
        SetSentErrorMessage(true);
        return false;
    }

    uint32 const held = HoldGroupForPull(pGroup, pPlayer, pPuller, pTarget->GetObjectGuid());
    bool const ranged = pPullerAI->GetRangedAttackSpellId() != 0;

    PSendSysMessage("%s is pulling %s (%s); %u other party bot%s holding until it arrives.",
                    pPuller->GetName(), pTarget->GetName(), ranged ? "at range" : "in melee",
                    held, held == 1 ? " is" : "s are");

    // Worth saying rather than leaving to be inferred from the bot walking up and swinging. A hunter
    // with an empty ranged slot reads as a ranged puller from the outside, since the class implies
    // the bow, and the fix for it is one item away.
    if (!ranged)
    {
        PSendSysMessage("%s has no ranged weapon it can fire, so that is a body pull. Give it a bow "
                        "or gun with ammo for a clean one.", pPuller->GetName());
    }

    // Said out loud, because a puller walking is the thing that looks most like a puller ignoring
    // the order, and the distance is the whole reason for it. A shot cannot be taken from further
    // away than the weapon reaches, so the alternative to those yards is no pull at all.
    float const standoff = pPullerAI->GetPullStandoffDistance();
    float const distance = pPuller->GetDistance(pTarget);
    if (standoff > 0.0f && distance > standoff)
    {
        PSendSysMessage("%s is %.0f yards away and can shoot from %.0f, so it has to close about "
                        "%.0f yards first.", pPuller->GetName(), distance, standoff,
                        distance - standoff);
    }

    return true;
}

bool ChatHandler::HandlePartyBotSetPullerCommand(char* args)
{
    Player* pPlayer = GetSession()->GetPlayer();

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    char* nameArg = ExtractArg(&args);

    if (nameArg && *nameArg)
    {
        std::string word = nameArg;
        strToLower(word);

        if (word == "none" || word == "clear" || word == "off" || word == "auto")
        {
            {
                std::lock_guard<std::mutex> guard(s_designatedPullersLock);
                s_designatedPullers.erase(pGroup->GetId());
            }
            SendSysMessage("Puller cleared; pull picks the best available bot again.");
            return true;
        }
    }

    Player* pPuller = nullptr;

    if (nameArg && *nameArg)
    {
        pPuller = FindGroupBot(pPlayer, nameArg);
        if (!pPuller)
        {
            PSendSysMessage("%s is not a party bot in your group.", nameArg);
            SetSentErrorMessage(true);
            return false;
        }
    }
    else
    {
        // No name, so the selection speaks: pointing at a bot and running this reads as naming it.
        // Unlike pull, nothing else here wants the selection, so there is no conflict in using it.
        Unit* pSelected = GetSelectedUnit();
        if (pSelected && pSelected->IsPlayer())
            pPuller = FindGroupBot(pPlayer, pSelected->GetName());

        // Neither a name nor a bot to point at, which is a question rather than an instruction.
        if (!pPuller)
        {
            if (Player* pCurrent = GetDesignatedPuller(pGroup))
                PSendSysMessage("%s is your puller.", pCurrent->GetName());
            else
                SendSysMessage("No puller set; pull picks the best available bot. Name one or "
                               "select it to set it, or pass none to go back to picking.");

            return true;
        }
    }

    {
        std::lock_guard<std::mutex> guard(s_designatedPullersLock);
        s_designatedPullers[pGroup->GetId()] = pPuller->GetObjectGuid();
    }

    PartyBotAI* pPullerAI = GetPartyBotAI(pPuller);
    if (pPullerAI->GetRangedAttackSpellId())
        PSendSysMessage("%s is your puller and will pull at range.", pPuller->GetName());
    else
    {
        // Same warning pull gives, said at the point the choice is made rather than at the point it
        // goes wrong, because that is when there is time to hand the bot something to shoot with.
        PSendSysMessage("%s is your puller, but has no ranged weapon it can fire, so its pulls are "
                        "body pulls until it gets a bow or gun with ammo.", pPuller->GetName());
    }

    return true;
}

bool ChatHandler::HandlePartyBotHoldCommand(char* /*args*/)
{
    Player* pPlayer = GetSession()->GetPlayer();

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    // No pull target, so the hold waits to be told rather than waiting for a mob. That is the point
    // of having it separately: pull with whatever you like and the group will not run out to meet it.
    uint32 const held = HoldGroupForPull(pGroup, pPlayer, nullptr, ObjectGuid());
    if (!held)
    {
        SendSysMessage("There are no party bots in the group.");
        SetSentErrorMessage(true);
        return false;
    }

    PSendSysMessage("%u party bot%s holding position. They will still heal and fight what reaches "
                    "them, and will break if attacked.", held, held == 1 ? " is" : "s are");
    return true;
}

bool ChatHandler::HandlePartyBotReleaseCommand(char* /*args*/)
{
    Player* pPlayer = GetSession()->GetPlayer();

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    uint32 released = 0;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (pMember == pPlayer)
            continue;

        if (PartyBotAI* pAI = GetPartyBotAI(pMember))
        {
            // Abandons a pull in progress as well as a plain hold, so that one command undoes
            // whatever the group was told to do and there is no half-released state to reason about.
            if (pAI->IsPulling())
                pAI->EndPull();

            if (pAI->IsHolding())
            {
                pAI->ReleaseHold();
                ++released;
            }
        }
    }

    PSendSysMessage("%u party bot%s released.", released, released == 1 ? " was" : "s were");
    return true;
}

bool ChatHandler::HandlePartyBotUnequipCommand(char* args)
{
    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    char* cId = ExtractKeyFromLink(&args, "Hitem");
    if (!cId)
        return false;

    uint32 itemId = 0;
    if (!ExtractUInt32(&cId, itemId))
        return false;

    uint32 count = pTarget->GetItemCount(itemId, false);
    if (!count)
    {
        SendSysMessage("Target does not have that item.");
        SetSentErrorMessage(true);
        return false;
    }

    if (pTarget->AI())
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
        {
            pTarget->DestroyItemCount(itemId, count, true);
            return true;
        }
    }

    SendSysMessage("Target is not a party bot.");
    SetSentErrorMessage(true);
    return false;
}

// Send every party bot in the group away at once.
//
// The single-target form needs a selection, which is fine typed by hand and awkward for anything
// driving these commands from a list: dismissing a party of four means selecting four characters by
// name first, and a name that fails to select silently leaves a bot behind.
bool ChatHandler::HandlePartyBotRemoveAllCommand(char* /*args*/)
{
    Player* pPlayer = m_session ? m_session->GetPlayer() : nullptr;
    if (!pPlayer)
        return false;

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    uint32 removed = 0;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == pPlayer || !pMember->AI())
            continue;

        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pMember->AI()))
        {
            pAI->botEntry->requestRemoval = true;
            ++removed;
        }
    }

    PSendSysMessage("Removed %u party bot%s.", removed, removed == 1 ? "" : "s");
    return true;
}

// Call the wipe: every party bot in the group still standing dies on the spot.
//
// For a fight the leader has already judged lost. Left alone, the bots fight it to the last man,
// which is the slow way to the same wipe. Any self resurrection the death grants is declined, since
// a soulstone or an Ankh spent here would only stand somebody back up inside the fight being
// abandoned. From there the bots recover exactly as from any other wipe.
bool ChatHandler::HandlePartyBotWipeCommand(char* /*args*/)
{
    Player* pPlayer = m_session ? m_session->GetPlayer() : nullptr;
    if (!pPlayer)
        return false;

    Group* pGroup = pPlayer->GetGroup();
    if (!pGroup)
    {
        SendSysMessage("You are not in a group.");
        SetSentErrorMessage(true);
        return false;
    }

    uint32 killed = 0;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == pPlayer || !pMember->AI() || !pMember->IsAlive())
            continue;

        if (!dynamic_cast<PartyBotAI*>(pMember->AI()))
            continue;

        pMember->DealDamage(pMember, pMember->GetHealth(), nullptr, DIRECT_DAMAGE, SPELL_SCHOOL_MASK_NORMAL, nullptr, false);
        pMember->SetUInt32Value(PLAYER_SELF_RES_SPELL, 0);
        ++killed;
    }

    PSendSysMessage("Wiped %u party bot%s.", killed, killed == 1 ? "" : "s");
    return true;
}

bool ChatHandler::HandlePartyBotRemoveCommand(char* args)
{
    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    if (pTarget->AI())
    {
        if (PartyBotAI* pAI = dynamic_cast<PartyBotAI*>(pTarget->AI()))
        {
            pAI->botEntry->requestRemoval = true;
            return true;
        }
    }

    SendSysMessage("Target is not a party bot.");
    SetSentErrorMessage(true);
    return false;
}

bool ChatHandler::HandleBattleBotAddAlteracCommand(char* args)
{
    return HandleBattleBotAddCommand(args, BATTLEGROUND_QUEUE_AV);
}

bool ChatHandler::HandleBattleBotAddArathiCommand(char* args)
{
    return HandleBattleBotAddCommand(args, BATTLEGROUND_QUEUE_AB);
}

bool ChatHandler::HandleBattleBotAddWarsongCommand(char* args)
{
    return HandleBattleBotAddCommand(args, BATTLEGROUND_QUEUE_WS);
}

bool ChatHandler::HandleBattleBotAddCommand(char* args, uint8 bg)
{
    if (!*args)
    {
        SendSysMessage("Incorrect syntax. Expected faction");
        SetSentErrorMessage(true);
        return false;
    }

    Team botTeam = HORDE;
    uint32 botLevel = sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);
    bool isTemporary = false;
    std::string option;
    if (char* arg1 = ExtractArg(&args))
    {
        option = arg1;
        if (option == "horde")
            botTeam = HORDE;
        else if (option == "alliance")
            botTeam = ALLIANCE;
        else
        {
            SendSysMessage("Incorrect syntax. Expected faction");
            SetSentErrorMessage(true);
            return false;
        }


        ExtractUInt32(&args, botLevel);


        if (char* tempStr = ExtractArg(&args))
        {
            if (strcmp(tempStr, "temp") == 0)
                isTemporary = true;
        }
    }

    sPlayerBotMgr.AddBattleBot(BattleGroundQueueTypeId(bg), botTeam, botLevel, isTemporary);
    return true;
}

bool ChatHandler::HandleBattleBotRemoveCommand(char* args)
{
    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    if (pTarget->AI())
    {
        if (BattleBotAI* pAI = dynamic_cast<BattleBotAI*>(pTarget->AI()))
        {
            pAI->botEntry->requestRemoval = true;
            return true;
        }
    }

    SendSysMessage("Target is not a battle bot.");
    SetSentErrorMessage(true);
    return false;
}

bool ChatHandler::HandleBattleBotRemoveAllCommand(char* args)
{
    sPlayerBotMgr.DeleteBattleBots();
    SendSysMessage("Removed all battlebots.");
    return true;
}

#define SPELL_RED_GLOW 20370

void ShowBattleBotPathHelper(Map* pMap, BattleBotPath* pPath, uint32 id)
{
    for (const auto& point : *pPath)
    {
        if (Creature* pWaypoint = pMap->SummonCreature(VISUAL_WAYPOINT, point.x, point.y, point.z, 0.0f, TEMPSUMMON_TIMED_DESPAWN, 120000, true))
        {
            // Show path id as level to distinguish individual paths.
            pWaypoint->SetUInt32Value(UNIT_FIELD_LEVEL, id);

            // Mark points that have script attached.
            if (point.pFunc)
                pWaypoint->CastSpell(pWaypoint, SPELL_RED_GLOW, true);
        }
    }
}

bool ChatHandler::HandleBattleBotShowPathCommand(char* args)
{
    Player* pTarget = GetSelectedPlayer();
    if (!pTarget)
    {
        SendSysMessage(LANG_NO_CHAR_SELECTED);
        SetSentErrorMessage(true);
        return false;
    }

    if (pTarget->AI())
    {
        if (BattleBotAI* pAI = dynamic_cast<BattleBotAI*>(pTarget->AI()))
        {
            if (pAI->m_currentPath)
                ShowBattleBotPathHelper(pTarget->GetMap(), pAI->m_currentPath, 1);
            else
                SendSysMessage("Target is not following a path.");

            return true;
        }
    }

    SendSysMessage("Target is not a battle bot.");
    SetSentErrorMessage(true);
    return false;
}

bool ChatHandler::HandleBattleBotShowAllPathsCommand(char* args)
{
    Player* pPlayer = m_session->GetPlayer();
    BattleGround* pBG = pPlayer->GetBattleGround();
    if (!pBG)
    {
        SendSysMessage("You are not in a battleground.");
        return false;
    }

    std::vector<BattleBotPath*> const* pPaths;

    switch (pBG->GetTypeID())
    {
        case BATTLEGROUND_AB:
        {
            pPaths = &vPaths_AB;
            break;
        }
        case BATTLEGROUND_AV:
        {
            pPaths = &vPaths_AV;
            break;
        }
        case BATTLEGROUND_WS:
        {
            pPaths = &vPaths_WS;
            break;
        }
        default:
            return false;
    }

    uint32 id = 1;
    for (const auto& path : *pPaths)
    {
        ShowBattleBotPathHelper(pPlayer->GetMap(), path, id++);
    }

    PSendSysMessage("Showing %u paths for battleground.", id);
    return true;
}
