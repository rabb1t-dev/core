#include "Database/DatabaseEnv.h"
#include "Log.h"
#include "Policies/SingletonImp.h"
#include "Item.h"
#include "AuctionHouseMgr.h"
#include "ObjectMgr.h"
#include "AuctionHouseBotMgr.h"
#include "Config/Config.h"
#include "Chat.h"
#include "Utilities/Random.h"
#include "World.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <sstream>

INSTANTIATE_SINGLETON_1(AuctionHouseBotMgr);

AuctionHouseBotMgr::~AuctionHouseBotMgr()
{
    m_items.clear();

    if (m_config)
        m_config.reset();
}

void AuctionHouseBotMgr::Load()
{
    /* 1 - DELETE */
    m_items.clear();
    m_loaded = false;

    if (m_config)
        m_config.reset();

    LoadMarket();

    /*2 - LOAD */
    std::unique_ptr<QueryResult> result(WorldDatabase.Query("SELECT `item`, `stack`, `bid`, `buyout` FROM `auctionhousebot`"));

    if (!result)
    {
        BarGoLink bar(1);
        bar.step();

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "");
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 AuctionHouseBot items");
        return;
    }

    uint32 count = 0;
    BarGoLink bar(result->GetRowCount());

    Field* fields;
    do
    {
        bar.step();
        AuctionHouseBotEntry e;
        fields    = result->Fetch();
        e.item    = fields[0].GetUInt32();
        e.stack   = fields[1].GetUInt32();
        e.bid     = fields[2].GetUInt32();
        e.buyout  = fields[3].GetUInt32();

        m_items.push_back(e);

        ++count;
    }
    while (result->NextRow());

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "");
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded %u AuctionHouseBot items", count);

    /* CONFIG */
    m_config                 = std::make_unique<AuctionHouseBotConfig>();
    m_config->enable         = sConfig.GetBoolDefault("AHBot.Enable", false);
    m_config->ahfid          = sConfig.GetIntDefault("AHBot.ah.fid", 120);
    m_config->itemcount      = sConfig.GetIntDefault("AHBot.itemcount", 2);

    m_auctionHouseEntry = sAuctionMgr.GetAuctionHouseEntry(m_config->ahfid);
    if (!m_auctionHouseEntry)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot::Load() : No auction house for faction %u.", m_config->ahfid);
        return;
    }
    m_loaded = true;
}

void AuctionHouseBotMgr::Update(bool force /* = false */)
{
    if (m_market.enable)
        UpdateMarket();

    if (!m_loaded)
        return;

    ASSERT(m_config);
    ASSERT(m_auctionHouseEntry);

    if (!(m_config->enable || force))
        return;

    if (m_items.empty())
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "AHBot::Update() : Bad config or empty table.");
        return;
    }

    AuctionHouseObject* auctionHouse = sAuctionMgr.GetAuctionsMap(m_auctionHouseEntry);
    if (!auctionHouse)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "AHBot::Update() : No auction house for faction %u.", m_config->ahfid);
        return;
    }

    uint32 auctions     = auctionHouse->GetCount();
    uint32 items        = m_config->itemcount;
    uint32 entriesCount = m_items.size();

    while (auctions < items)
    {
        AuctionHouseBotEntry item = m_items[urand(0, entriesCount - 1)];
        AddItem(item, auctionHouse);
        auctions++;
    }
}

void AuctionHouseBotMgr::AddItem(AuctionHouseBotEntry e, AuctionHouseObject *auctionHouse)
{
    ASSERT(m_auctionHouseEntry);

    ItemPrototype const* prototype = sObjectMgr.GetItemPrototype(e.item);
    if (prototype == nullptr)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot::AddItem() : Item %u does not exist.", e.item);
        return;
    }

    Item* item = Item::CreateItem(e.item, 1);
    if (!item)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot::AddItem() : Cannot create item.");
        return;
    }

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot::AddItem() : Adding item %u.", e.item);

    uint32 randomPropertyId = Item::GenerateItemRandomPropertyId(e.item);
    if (randomPropertyId != 0)
        item->SetItemRandomProperties(randomPropertyId);

    uint32 etime = urand(1, 3);
    switch (etime)
    {
        case 1:
            etime = 43200;
            break;
        case 2:
            etime = 86400;
            break;
        case 3:
            etime = 172800;
            break;
        default:
            etime = 86400;
            break;
    }
    item->SetCount(e.stack);

    uint32 dep = sAuctionMgr.GetAuctionDeposit(m_auctionHouseEntry, etime, item);

    AuctionEntry* auctionEntry       = new AuctionEntry;
    auctionEntry->Id                 = sObjectMgr.GenerateAuctionID();
    auctionEntry->auctionHouseEntry  = m_auctionHouseEntry;
    auctionEntry->itemGuidLow        = item->GetGUIDLow();
    auctionEntry->itemTemplate       = item->GetEntry();
    auctionEntry->owner              = 0;
    auctionEntry->startbid           = e.bid;
    auctionEntry->buyout             = e.buyout;
    auctionEntry->bidder             = 0;
    auctionEntry->bid                = 0;
    auctionEntry->deposit            = dep;
    auctionEntry->depositTime        = time(nullptr);
    auctionEntry->expireTime         = (time_t) etime + time(nullptr);

    item->SaveToDB();

    sAuctionMgr.AddAItem(item);
    auctionHouse->AddAuction(auctionEntry);
    auctionEntry->SaveToDB();
}

bool ChatHandler::HandleAHBotUpdateCommand(char *args)
{
    sAuctionHouseBotMgr.Update(true);
    SendSysMessage("[AHBot] Update finished.");
    SendSysMessage(sAuctionHouseBotMgr.MarketSummary().c_str());
    return true;
}

bool ChatHandler::HandleAHBotReloadCommand(char *args)
{
    sAuctionHouseBotMgr.Load();
    SendSysMessage("[AHBot] Reload finished.");
    return true;
}

// ------------------------------------------------------------------------------------------------
// The simulated market
//
// Every auction house gets simulated sellers, who keep it stocked with what a live realm trades,
// and simulated buyers, who buy from it at the rate that realm buys. Both run from
// `auction_market_price`, which contrib/auctionhouse/market_prices.py fills from TradeSkillMaster's
// Classic Era region data and calibrates to vanilla prices.
//
// Prices move. Each item has a reference price from that table and, per house, a drift away from
// it that the market itself pushes around:
//   * every buyer who turns up is demand and nudges it up; demand comes and goes with the hour of
//     the day and, for consumables, the raid week, so busy evenings and raid nights run dear;
//   * a buyer who finds nothing listed nudges it up harder, since scarcity is what raises prices;
//   * a player listing is new supply and nudges it down by its share of a day's trade, so
//     flooding the house with something drags its price;
//   * between all that it relaxes back toward the reference, and it never strays further than
//     AHBot.Market.MaxSwing either way.
// Rarely traded items move in bigger steps than staples, because one buyer is a larger share of
// their day, which is how it was. Simulated sellers price at the current figure, and most of the
// time undercut the cheapest listing when it is anywhere near it, as people did.
//
// Buyers arrive at random at the item's sales rate, will pay up to a price drawn around the
// current price, take the cheapest listing per unit and walk away when even that is too dear. So a
// player's listing sells about as fast as it would have on a live realm. Anything listed under the
// vendor price goes at once. Only buyouts are taken; a bid-only listing runs to expiry.
// ------------------------------------------------------------------------------------------------

namespace
{
    // A standard normal draw, Box-Muller.
    double NormalDraw()
    {
        double u1 = std::max(rand_norm(), 1e-12);
        double u2 = rand_norm();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * M_PI * u2);
    }

    // How many buyers arrive in one tick, for an expected number that is usually well under one.
    uint32 PoissonDraw(double mean)
    {
        if (mean <= 0.0)
            return 0;
        double const limit = std::exp(-mean);
        double product = rand_norm();
        uint32 count = 0;
        while (product > limit && count < 50)
        {
            product *= rand_norm();
            ++count;
        }
        return count;
    }

    uint32 StackOf(AuctionEntry const* auction)
    {
        Item* item = sAuctionMgr.GetAItem(auction->itemGuidLow);
        return item ? std::max<uint32>(1, item->GetCount()) : 1;
    }

    uint32 UnitPrice(AuctionEntry const* auction)
    {
        return auction->buyout / StackOf(auction);
    }

    // How busy the realm is at this hour, local server time: quiet before dawn, busiest in the
    // evening. Averages one over the day.
    double HourFactor(tm const& local)
    {
        static double const hours[24] = {
            0.9, 0.6, 0.4, 0.3, 0.25, 0.25, 0.3, 0.45, 0.6, 0.75, 0.85, 0.95,
            1.0, 1.05, 1.1, 1.15, 1.25, 1.4, 1.6, 1.75, 1.8, 1.7, 1.5, 1.2 };
        return hours[local.tm_hour] / (24.66 / 24.0);
    }

    // Consumables sell on raid nights: the week starts with the Tuesday reset. Weekends are
    // busier for everything. Each averages about one over the week.
    double DayFactor(tm const& local, bool consumable)
    {
        static double const consumables[7] = { 1.05, 0.85, 1.3, 1.2, 1.0, 0.85, 0.95 };   // Sun..Sat
        static double const everything[7]  = { 1.15, 0.9, 0.95, 0.95, 0.95, 0.95, 1.15 };
        return consumable ? consumables[local.tm_wday] : everything[local.tm_wday];
    }

    uint64 StateKey(uint32 houseId, uint32 item)
    {
        return (uint64(houseId) << 32) | item;
    }
}

void AuctionHouseBotMgr::LoadMarket()
{
    if (m_market.enable)
        SaveMarketState(true);

    m_market = AuctionMarketConfig();
    m_marketItems.clear();
    m_sellOrder.clear();
    m_sellWeights.clear();

    m_market.enable           = sConfig.GetBoolDefault("AHBot.Market.Enable", false);
    m_market.listingsPerHouse = sConfig.GetIntDefault("AHBot.Market.ListingsPerHouse", 2500);
    m_market.stapleListings   = sConfig.GetIntDefault("AHBot.Market.StapleListings", 2);
    m_market.maxNewPerTick    = sConfig.GetIntDefault("AHBot.Market.MaxNewPerTick", 150);
    m_market.maxPerItem       = sConfig.GetIntDefault("AHBot.Market.MaxPerItem", 12);
    m_market.demandScale      = sConfig.GetFloatDefault("AHBot.Market.DemandScale", 1.0f);
    m_market.sellerSpread     = sConfig.GetFloatDefault("AHBot.Market.SellerSpread", 0.12f);
    m_market.buyerSpread      = sConfig.GetFloatDefault("AHBot.Market.BuyerSpread", 0.25f);
    m_market.neutralShare     = sConfig.GetFloatDefault("AHBot.Market.NeutralShare", 0.1f);
    m_market.pressure         = sConfig.GetFloatDefault("AHBot.Market.Pressure", 0.08f);
    m_market.revertDays       = sConfig.GetFloatDefault("AHBot.Market.RevertDays", 4.0f);
    m_market.maxSwing         = sConfig.GetFloatDefault("AHBot.Market.MaxSwing", 0.4f);
    m_market.undercutChance   = sConfig.GetFloatDefault("AHBot.Market.UndercutChance", 0.6f);

    std::istringstream houses(sConfig.GetStringDefault("AHBot.Market.Houses", "55 29 120"));
    uint32 faction = 0;
    while (houses >> faction)
        m_market.houseFactions.push_back(faction);

    if (!m_market.enable)
        return;

    std::unique_ptr<QueryResult> result(WorldDatabase.Query(
        "SELECT `item`, `price`, `sold_per_day`, `sale_rate`, `requires_maps`, `staple` FROM `auction_market_price` WHERE `price` > 0"));
    if (!result)
    {
        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "AHBot market: `auction_market_price` is empty; the market stays closed.");
        m_market.enable = false;
        return;
    }

    double total = 0.0;
    do
    {
        Field* fields = result->Fetch();
        AuctionMarketItem market;
        market.item       = fields[0].GetUInt32();
        market.price      = fields[1].GetUInt32();
        market.soldPerDay = fields[2].GetFloat();
        market.saleRate   = fields[3].GetFloat();
        std::istringstream maps(fields[4].GetCppString());
        std::string map;
        while (std::getline(maps, map, ','))
            if (!map.empty())
                market.requiresMaps.push_back(uint32(std::stoul(map)));
        market.staple     = fields[5].GetUInt32() != 0;

        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(market.item);
        if (!proto)
            continue;                   // not in this patch
        m_marketItems[market.item] = market;

        // Only what could really be on a 1.12 auction house is listed by the sellers: nothing
        // soulbound on pickup and nothing for a quest. Players can still sell anything priced.
        if (proto->Bonding == BIND_WHEN_PICKED_UP || proto->Bonding == BIND_QUEST_ITEM ||
            proto->Bonding == BIND_QUEST_ITEM1 || market.soldPerDay <= 0.0f)
            continue;

        // What sells more is listed more, but less than in proportion, so the house has the long
        // tail a real one has rather than a wall of the ten best sellers.
        total += std::sqrt(double(market.soldPerDay));
        m_sellOrder.push_back(market.item);
        m_sellWeights.push_back(total);
    }
    while (result->NextRow());

    LoadMarketState();

    m_unlockedRaids.clear();
    if (std::unique_ptr<QueryResult> unlocked{CharacterDatabase.Query("SELECT `map` FROM `auction_market_unlock`")})
    {
        do
            m_unlockedRaids.insert(unlocked->Fetch()[0].GetUInt32());
        while (unlocked->NextRow());
    }

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> AHBot market: %u priced items, %u the sellers list, %u price states",
             uint32(m_marketItems.size()), uint32(m_sellOrder.size()), uint32(m_state.size()));
}

void AuctionHouseBotMgr::LoadMarketState()
{
    m_state.clear();
    std::unique_ptr<QueryResult> result(CharacterDatabase.Query(
        "SELECT `house`, `item`, `drift`, `updated` FROM `auction_market_state`"));
    if (!result)
        return;
    do
    {
        Field* fields = result->Fetch();
        AuctionMarketState state;
        state.drift = fields[2].GetFloat();
        state.updated = time_t(fields[3].GetUInt64());
        m_state[StateKey(fields[0].GetUInt32(), fields[1].GetUInt32())] = state;
    }
    while (result->NextRow());
}

void AuctionHouseBotMgr::SaveMarketState(bool all)
{
    std::ostringstream values;
    uint32 rows = 0;
    auto flush = [&]()
    {
        if (rows)
            CharacterDatabase.PExecute("REPLACE INTO `auction_market_state` (`house`, `item`, `drift`, `updated`) VALUES %s",
                                       values.str().c_str());
        values.str("");
        values.clear();
        rows = 0;
    };
    for (auto& itr : m_state)
    {
        if (!itr.second.dirty && !all)
            continue;
        itr.second.dirty = false;
        values << (rows ? "," : "") << "(" << uint32(itr.first >> 32) << "," << uint32(itr.first & 0xFFFFFFFF)
               << "," << itr.second.drift << "," << uint64(itr.second.updated) << ")";
        if (++rows >= 500)
            flush();
    }
    flush();
    m_lastStateSave = time(nullptr);
}

// Buyers a day for an item in one house, counting a buyer as one typical purchase: a single for
// gear, a small stack for materials.
double AuctionHouseBotMgr::BuyersPerDay(uint32 houseId, AuctionMarketItem const& market) const
{
    auto const share = m_houseShare.find(houseId);
    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(market.item);
    double const stack = (proto && proto->Stackable > 1) ? std::min<double>(proto->Stackable, 5.0) : 1.0;
    return market.soldPerDay * m_market.demandScale * (share != m_houseShare.end() ? share->second : 0.0f) / stack;
}

// The state brought up to now, worked out for the whole time since it was last touched rather
// than ticked every minute, so an item nobody is trading costs nothing. Over that time it takes
// the steady step down that balances the buyers the market expects (each arrival is a step up,
// in UpdateMarketHouse), and relaxes toward the reference.
AuctionMarketState& AuctionHouseBotMgr::StateFor(uint32 houseId, uint32 item, time_t now)
{
    AuctionMarketState& state = m_state[StateKey(houseId, item)];
    if (state.updated == 0)
        state.updated = now;
    if (now > state.updated)
    {
        double const days = double(now - state.updated) / DAY;
        auto const market = m_marketItems.find(item);
        if (market != m_marketItems.end())
        {
            double const buyers = BuyersPerDay(houseId, market->second);
            double const expected = m_market.pressure * std::min(1.0, buyers / 0.5);
            state.drift -= float(expected * days);
        }
        state.drift = float(state.drift * std::exp(-days / std::max(0.1f, m_market.revertDays)));
        float const limit = std::log(1.0f + m_market.maxSwing);
        state.drift = std::max(-limit, std::min(limit, state.drift));
        state.dirty = true;
    }
    state.updated = now;
    return state;
}

double AuctionHouseBotMgr::CurrentPrice(uint32 houseId, AuctionMarketItem const& market, time_t now)
{
    return market.price * std::exp(double(StateFor(houseId, market.item, now).drift));
}

void AuctionHouseBotMgr::Nudge(uint32 houseId, uint32 item, float amount, time_t now)
{
    AuctionMarketState& state = StateFor(houseId, item, now);
    float const limit = std::log(1.0f + m_market.maxSwing);
    state.drift = std::max(-limit, std::min(limit, state.drift + amount));
    state.dirty = true;
}

bool AuctionHouseBotMgr::IsUnlocked(AuctionMarketItem const& market) const
{
    for (uint32 map : market.requiresMaps)
        if (!m_unlockedRaids.count(map))
            return false;
    return true;
}

void AuctionHouseBotMgr::OnRaidBossKilled(uint32 mapId, uint32 creatureEntry)
{
    // Each raid's last boss. A raid counts as done, and its loot as in circulation, once it dies.
    static std::map<uint32, uint32> const lastBoss = {
        { 249, 10184 },     // Onyxia's Lair: Onyxia
        { 409, 11502 },     // Molten Core: Ragnaros
        { 309, 14834 },     // Zul'Gurub: Hakkar
        { 509, 15339 },     // Ruins of Ahn'Qiraj: Ossirian the Unscarred
        { 469, 11583 },     // Blackwing Lair: Nefarian
        { 531, 15727 },     // Temple of Ahn'Qiraj: C'Thun
        { 533, 15990 },     // Naxxramas: Kel'Thuzad
    };
    auto const last = lastBoss.find(mapId);
    if (last == lastBoss.end() || last->second != creatureEntry)
        return;
    if (!m_unlockedRaids.insert(mapId).second)
        return;
    CharacterDatabase.PExecute("INSERT IGNORE INTO `auction_market_unlock` (`map`, `unlocked`) VALUES (%u, NOW())", mapId);
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot market: last boss of map %u down; its loot can now reach the auction house.", mapId);
}

std::string AuctionHouseBotMgr::MarketSummary() const
{
    std::ostringstream out;
    if (!m_market.enable)
    {
        out << "[AHBot] Market off (AHBot.Market.Enable = 0, or no prices loaded).";
        return out.str();
    }
    uint32 up = 0, down = 0;
    for (auto const& itr : m_state)
    {
        if (itr.second.drift > 0.0953f)          // over +10%
            ++up;
        else if (itr.second.drift < -0.1054f)    // under -10%
            ++down;
    }
    out.setf(std::ios::fixed);
    out.precision(1);
    out << "[AHBot] Market: " << m_marketItems.size() << " priced items; " << up << " running over 10% dear, "
        << down << " over 10% cheap. Since start: " << m_marketListed << " listed by sellers, " << m_marketSold
        << " sold for " << m_marketSoldCopper / 10000 << "g, of which " << m_marketPlayerSold
        << " player listings for " << m_marketPlayerSoldCopper / 10000 << "g. Last tick " << m_lastTickMs
        << " ms, slowest " << m_maxTickMs << " ms; " << m_state.size() << " price states. Raids unlocked:";
    for (uint32 map : m_unlockedRaids)
        out << " " << map;
    if (m_unlockedRaids.empty())
        out << " none";
    out << ".";
    return out.str();
}

void AuctionHouseBotMgr::UpdateMarket()
{
    auto const started = std::chrono::steady_clock::now();

    // The houses to run, once each: with cross-faction auctions every faction maps to one house.
    std::vector<std::pair<AuctionHouseEntry const*, AuctionHouseObject*>> houses;
    float weights = 0.0f;
    std::vector<float> houseWeights;
    for (uint32 faction : m_market.houseFactions)
    {
        AuctionHouseEntry const* entry = sAuctionMgr.GetAuctionHouseEntry(faction);
        AuctionHouseObject* house = entry ? sAuctionMgr.GetAuctionsMap(entry) : nullptr;
        if (!house)
            continue;
        bool seen = false;
        for (auto const& h : houses)
            seen = seen || h.second == house;
        if (seen)
            continue;
        houses.emplace_back(entry, house);
        // The goblin houses were the quiet ones.
        float const weight = (faction == 120) ? m_market.neutralShare : 1.0f;
        houseWeights.push_back(weight);
        weights += weight;
    }

    for (size_t i = 0; i < houses.size(); ++i)
        m_houseShare[houses[i].first->houseId] = weights > 0.0f ? houseWeights[i] / weights : 0.0f;
    for (size_t i = 0; i < houses.size(); ++i)
        UpdateMarketHouse(houses[i].first, houses[i].second, m_houseShare[houses[i].first->houseId]);

    if (time(nullptr) - m_lastStateSave >= 10 * MINUTE)
    {
        SaveMarketState(false);
        // Forget player items not on sale for a few days. Until then an expired item put back up
        // is the same supply again, not more of it.
        time_t const now = time(nullptr);
        for (auto itr = m_seenPlayerItems.begin(); itr != m_seenPlayerItems.end();)
            itr = (now - itr->second > 3 * DAY) ? m_seenPlayerItems.erase(itr) : std::next(itr);
    }
    m_playerItemsPrimed = true;

    m_lastTickMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
    m_maxTickMs = std::max(m_maxTickMs, m_lastTickMs);
}

void AuctionHouseBotMgr::UpdateMarketHouse(AuctionHouseEntry const* houseEntry, AuctionHouseObject* house, float share)
{
    time_t const now = time(nullptr);
    tm const local = *localtime(&now);
    uint32 const houseId = houseEntry->houseId;
    double const ticksPerDay = 1440.0;

    // What is for sale, by item: only buyouts with no bid on them. Player listings not seen
    // before are new supply.
    std::map<uint32, std::vector<AuctionEntry*>> forSale;
    std::vector<AuctionEntry*> underVendor;
    uint32 sellerListings = 0;
    std::map<uint32, uint32> sellerPerItem;
    for (auto const& itr : *house->GetAuctions())
    {
        AuctionEntry* auction = itr.second;
        auto const market = m_marketItems.find(auction->itemTemplate);
        if (auction->owner == 0)
        {
            ++sellerListings;
            ++sellerPerItem[auction->itemTemplate];
        }
        else if (market != m_marketItems.end())
        {
            // New supply is an item not seen on sale before, keyed by the item rather than the
            // auction so relisting what expired does not count twice. What is already up when the
            // server starts was counted by the run before. One listing moves the price a few
            // percent at most: a player selling three belts is not a market crash.
            auto const seen = m_seenPlayerItems.find(auction->itemGuidLow);
            if (seen == m_seenPlayerItems.end() && m_playerItemsPrimed)
            {
                double const daily = std::max(0.5, double(market->second.soldPerDay) * m_market.demandScale * share);
                Nudge(houseId, auction->itemTemplate,
                      -float(std::min(0.03, m_market.pressure * StackOf(auction) / daily)), now);
            }
            m_seenPlayerItems[auction->itemGuidLow] = now;
        }
        if (auction->buyout == 0 || auction->bidder != 0)
            continue;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(auction->itemTemplate);
        if (auction->owner != 0 && proto && proto->SellPrice > 0 && UnitPrice(auction) < proto->SellPrice)
        {
            underVendor.push_back(auction);
            continue;
        }
        if (market != m_marketItems.end())
            forSale[auction->itemTemplate].push_back(auction);
    }

    for (AuctionEntry* auction : underVendor)
    {
        m_seenPlayerItems.erase(auction->itemGuidLow);
        SimulatedBuyout(house, auction);
    }

    // The buyers, for every traded item, listed or not: one tick is one minute of the realm's day.
    double const hour = HourFactor(local);
    for (auto const& itr : m_marketItems)
    {
        AuctionMarketItem const& market = itr.second;
        if (market.soldPerDay <= 0.0f)
            continue;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(market.item);
        bool const consumable = proto && proto->Class == ITEM_CLASS_CONSUMABLE;

        auto listed = forSale.find(market.item);
        std::vector<AuctionEntry*>* listings = listed != forSale.end() ? &listed->second : nullptr;

        double const buyersPerDay = BuyersPerDay(houseId, market);
        if (buyersPerDay <= 0.0)
            continue;
        // Bargain hunters. A player listing under the going price draws buyers beyond the item's
        // ordinary trade, more the deeper the discount, as a live house's snipers and flippers
        // did: Nox's Dungeon Set belts and bracers went up at 8 to 14 gold against 16 to 22, three
        // times each, and every one expired, because the arrival rate took no notice of price and
        // a gear item sees under one buyer a day in a house. At least one a day for a player
        // listing at or under the price, then the square of the discount, at most eight times.
        double arrivalsPerDay = buyersPerDay;
        if (listings && !listings->empty())
        {
            uint32 cheapestPlayer = 0;
            for (AuctionEntry const* auction : *listings)
                if (auction->owner != 0 && (!cheapestPlayer || UnitPrice(auction) < cheapestPlayer))
                    cheapestPlayer = UnitPrice(auction);
            double const going = CurrentPrice(houseId, market, now);
            if (cheapestPlayer && cheapestPlayer <= going)
            {
                double const ratio = going / std::max<double>(1.0, cheapestPlayer);
                arrivalsPerDay = std::max(buyersPerDay, 1.0) * std::min(8.0, ratio * ratio);
            }
        }
        uint32 arrivals = PoissonDraw(arrivalsPerDay * hour * DayFactor(local, consumable) / ticksPerDay);
        if (!arrivals)
            continue;

        // Each arrival is a step up. The steady step down that balances the buyers expected over
        // a day is applied in StateFor, so a normal day nets nothing, a busy evening runs dear
        // and the small hours cheap.
        float const step = float(m_market.pressure / std::max(0.5, buyersPerDay));
        while (arrivals--)
        {
            // Only the item's ordinary buyers move its price; a bargain hunter drawn in by one
            // cheap listing is not demand for the item at the going rate.
            bool const ordinary = arrivalsPerDay <= buyersPerDay || rand_norm() < buyersPerDay / arrivalsPerDay;
            if (!listings || listings->empty())
            {
                if (ordinary)
                    Nudge(houseId, market.item, 1.5f * step, now);     // wanted it, found none
                continue;
            }
            if (ordinary)
                Nudge(houseId, market.item, step, now);

            double const willing = CurrentPrice(houseId, market, now) * std::exp(m_market.buyerSpread * NormalDraw());
            auto cheapest = std::min_element(listings->begin(), listings->end(),
                [](AuctionEntry* a, AuctionEntry* b) { return UnitPrice(a) < UnitPrice(b); });
            if (UnitPrice(*cheapest) > willing)
                continue;
            AuctionEntry* sold = *cheapest;
            listings->erase(cheapest);
            if (sold->owner == 0 && sellerPerItem[sold->itemTemplate])
            {
                --sellerPerItem[sold->itemTemplate];
                --sellerListings;
            }
            m_seenPlayerItems.erase(sold->itemGuidLow);
            SimulatedBuyout(house, sold);
        }
    }

    // The sellers top the house back up, a few at a time so a fresh start does not flood it.
    uint32 const target = uint32(m_market.listingsPerHouse * std::min(1.0f, share * 2.0f));
    if (m_sellOrder.empty())
        return;

    // The staples first: a 1.12 house always had the materials and consumables everyone used,
    // whatever Era happens to trade. The rest is drawn at random by how much it sells, so what
    // else is on the shelves changes from one visit to the next.
    std::vector<uint32> missing;
    if (share >= 0.25f)     // the faction houses; the goblin one stays thin
    {
        for (uint32 entry : m_sellOrder)
        {
            AuctionMarketItem const& market = m_marketItems[entry];
            if (!market.staple || !IsUnlocked(market))
                continue;
            auto const listed = forSale.find(entry);
            uint32 const onSale = listed != forSale.end() ? uint32(listed->second.size()) : 0;
            if (onSale < m_market.stapleListings)
                missing.push_back(entry);
        }
    }
    for (size_t i = missing.size(); i > 1; --i)
        std::swap(missing[i - 1], missing[urand(0, i - 1)]);

    auto list = [&](uint32 entry) -> bool
    {
        if (sellerPerItem[entry] >= m_market.maxPerItem || !IsUnlocked(m_marketItems[entry]))
            return false;
        uint32 cheapest = 0;
        auto listed = forSale.find(entry);
        if (listed != forSale.end())
            for (AuctionEntry* auction : listed->second)
                if (!cheapest || UnitPrice(auction) < cheapest)
                    cheapest = UnitPrice(auction);
        if (!ListMarketItem(houseEntry, house, m_marketItems[entry], cheapest))
            return false;
        ++sellerPerItem[entry];
        return true;
    };

    // Staples are restocked even when the house is full; the rest only fills up to the target.
    uint32 budget = m_market.maxNewPerTick;
    for (size_t i = 0; i < missing.size() && budget; ++i)
        if (list(missing[i]))
        {
            --budget;
            ++sellerListings;
        }

    if (sellerListings >= target)
        return;
    uint32 toList = std::min(target - sellerListings, budget);

    uint32 attempts = toList * 4;
    while (toList && attempts--)
    {
        double const draw = rand_norm() * m_sellWeights.back();
        size_t const index = std::lower_bound(m_sellWeights.begin(), m_sellWeights.end(), draw) - m_sellWeights.begin();
        if (list(m_sellOrder[std::min(index, m_sellOrder.size() - 1)]))
            --toList;
    }
}

// A buyout by nobody in particular: the seller is paid by mail exactly as for a real buyer, less
// the house's cut, and the item leaves the world.
void AuctionHouseBotMgr::SimulatedBuyout(AuctionHouseObject* house, AuctionEntry* auction)
{
    auction->bid = auction->buyout;

    ++m_marketSold;
    m_marketSoldCopper += auction->buyout;
    if (auction->owner != 0)
    {
        ++m_marketPlayerSold;
        m_marketPlayerSoldCopper += auction->buyout;
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "AHBot market: player %u's auction %u (item %u) bought out for %u copper.",
                 auction->owner, auction->Id, auction->itemTemplate, auction->buyout);
        sAuctionMgr.SendAuctionSuccessfulMail(auction);
    }

    if (Item* item = sAuctionMgr.GetAItem(auction->itemGuidLow))
    {
        CharacterDatabase.PExecute("DELETE FROM `item_instance` WHERE `guid` = '%u'", item->GetGUIDLow());
        sAuctionMgr.RemoveAItem(item->GetGUIDLow());
        delete item;
    }

    auction->DeleteFromDB();
    house->RemoveAuction(auction);
    delete auction;
}

bool AuctionHouseBotMgr::ListMarketItem(AuctionHouseEntry const* houseEntry, AuctionHouseObject* house,
                                        AuctionMarketItem const& market, uint32 cheapestUnit)
{
    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(market.item);
    if (!proto)
        return false;

    // Stacks the way people sold them: singles for gear, round numbers for materials.
    uint32 count = 1;
    if (proto->Stackable > 1)
    {
        static uint32 const sizes[] = { 1, 5, 10, 20 };
        std::vector<uint32> fits;
        for (uint32 size : sizes)
            if (size <= proto->Stackable)
                fits.push_back(size);
        fits.push_back(proto->Stackable);
        count = fits[urand(0, fits.size() - 1)];
    }

    // At the going rate, or just under the cheapest listing when that is anywhere near it.
    double const current = CurrentPrice(houseEntry->houseId, market, time(nullptr));
    double unit = current * std::exp(m_market.sellerSpread * NormalDraw());
    if (cheapestUnit && cheapestUnit > current * 0.8 && cheapestUnit < current * 1.25 &&
        rand_norm() < m_market.undercutChance)
        unit = cheapestUnit * (1.0 - frand(0.0f, 0.05f));
    // Nobody lists under what the vendor pays.
    unit = std::max(unit, double(proto->SellPrice) * 1.1);
    uint32 const buyout = uint32(std::max(1.0, unit * count));

    Item* item = Item::CreateItem(market.item, count);
    if (!item)
        return false;
    if (int32 const randomProperty = Item::GenerateItemRandomPropertyId(market.item))
        item->SetItemRandomProperties(randomProperty);

    static uint32 const durations[] = { 2 * HOUR, 8 * HOUR, 24 * HOUR };
    uint32 const duration = durations[urand(0, 2)];

    AuctionEntry* auction      = new AuctionEntry;
    auction->Id                = sObjectMgr.GenerateAuctionID();
    auction->auctionHouseEntry = houseEntry;
    auction->itemGuidLow       = item->GetGUIDLow();
    auction->itemTemplate      = item->GetEntry();
    auction->owner             = 0;
    auction->ownerAccount      = 0;
    auction->startbid          = std::max<uint32>(1, uint32(buyout * frand(0.75f, 0.95f)));
    auction->buyout            = buyout;
    auction->bidder            = 0;
    auction->bid               = 0;
    auction->deposit           = sAuctionMgr.GetAuctionDeposit(houseEntry, duration, item);
    auction->depositTime       = time(nullptr);
    auction->expireTime        = time_t(duration) + time(nullptr);

    item->SaveToDB();
    sAuctionMgr.AddAItem(item);
    house->AddAuction(auction);
    auction->SaveToDB();
    ++m_marketListed;
    return true;
}
