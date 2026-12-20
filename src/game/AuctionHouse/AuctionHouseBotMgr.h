#ifndef _AUCTION_HOUSE_BOT_MGR_H
#define _AUCTION_HOUSE_BOT_MGR_H

#include "Policies/Singleton.h"
#include "SharedDefines.h"

#include <vector>
#include <memory>
#include <unordered_map>
#include <string>
#include <set>

class Player;
class AuctionHouseObject;
struct AuctionEntry;
struct AuctionHouseEntry;

struct AuctionHouseBotEntry
{
    uint32 item;
    uint32 stack;
    uint32 bid;
    uint32 buyout;
};

struct AuctionHouseBotConfig
{
    uint32 itemcount;
    uint32 ahfid;

    bool enable;
};

// One row of `auction_market_price`: what an item goes for and how often it sells. The price is
// already calibrated to the vanilla economy by contrib/auctionhouse/market_prices.py; the server
// takes it as given.
struct AuctionMarketItem
{
    uint32 item;
    uint32 price;           // copper per unit
    float soldPerDay;       // units, on one live realm
    float saleRate;         // share of listings that sell
    // Raid maps an item comes only from: simulated sellers do not list it until the last boss has
    // died in every one of them (`auction_market_unlock`). Empty for anything obtainable elsewhere.
    std::vector<uint32> requiresMaps;
    // A vanilla staple: a material or consumable that every 1.12 house had on its shelves. The
    // sellers keep a few listed at all times; everything else comes and goes at random.
    bool staple = false;
};

struct AuctionMarketConfig
{
    bool enable = false;
    std::vector<uint32> houseFactions;
    uint32 listingsPerHouse = 0;
    uint32 maxNewPerTick = 0;
    uint32 maxPerItem = 0;
    float demandScale = 1.0f;
    float sellerSpread = 0.0f;
    float buyerSpread = 0.0f;
    float neutralShare = 0.0f;
    float pressure = 0.0f;
    float revertDays = 0.0f;
    float maxSwing = 0.0f;
    float undercutChance = 0.0f;
    uint32 stapleListings = 0;
};

// Where an item's price stands in one house today, as a log factor on its reference price.
// Demand pushes it up, extra supply pushes it down, and it drifts back toward the reference.
struct AuctionMarketState
{
    float drift = 0.0f;
    time_t updated = 0;
    bool dirty = false;
};

class AuctionHouseBotMgr
{
    public :
        AuctionHouseBotMgr() = default;
        ~AuctionHouseBotMgr();

        void Load();

        // force - put items in AH even if bot is disabled
        void Update(bool force = false);
        void AddItem(AuctionHouseBotEntry e, AuctionHouseObject *auctionHouse);

        // The simulated market, when AHBot.Market.Enable is on. A summary for `.ahbot update`.
        std::string MarketSummary() const;

        // A raid boss died with a player, not only bots, in the instance. When it is the raid's
        // last boss, the market lists what that raid yields from then on.
        void OnRaidBossKilled(uint32 mapId, uint32 creatureEntry);

    protected:
        std::vector<AuctionHouseBotEntry> m_items;
        std::unique_ptr<AuctionHouseBotConfig> m_config;
        AuctionHouseEntry const* m_auctionHouseEntry = nullptr;

        bool m_loaded = false;

    private:
        void LoadMarket();
        void UpdateMarket();
        void UpdateMarketHouse(AuctionHouseEntry const* houseEntry, AuctionHouseObject* house, float share);
        void SimulatedBuyout(AuctionHouseObject* house, AuctionEntry* auction);
        bool ListMarketItem(AuctionHouseEntry const* houseEntry, AuctionHouseObject* house, AuctionMarketItem const& market,
                            uint32 cheapestUnit);
        AuctionMarketState& StateFor(uint32 houseId, uint32 item, time_t now);
        double BuyersPerDay(uint32 houseId, AuctionMarketItem const& market) const;
        double CurrentPrice(uint32 houseId, AuctionMarketItem const& market, time_t now);
        void Nudge(uint32 houseId, uint32 item, float amount, time_t now);
        void LoadMarketState();
        void SaveMarketState(bool all);

        AuctionMarketConfig m_market;
        std::unordered_map<uint32, AuctionMarketItem> m_marketItems;
        // For picking what the simulated sellers list: entries and the running total of their
        // weights, searched with a uniform draw.
        std::vector<uint32> m_sellOrder;
        std::vector<double> m_sellWeights;
        uint32 m_marketSold = 0;
        uint64 m_marketSoldCopper = 0;
        uint32 m_marketPlayerSold = 0;
        uint64 m_marketPlayerSoldCopper = 0;
        uint32 m_marketListed = 0;
        std::unordered_map<uint64, AuctionMarketState> m_state;
        // Player auctions already counted as new supply, so each is counted once.
        std::unordered_map<uint32, time_t> m_seenPlayerItems;   // item guid -> last seen on sale
        bool m_playerItemsPrimed = false;
        time_t m_lastStateSave = 0;
        // Each house's share of the realm's buyers, by AuctionHouse.dbc id.
        std::unordered_map<uint32, float> m_houseShare;
        std::set<uint32> m_unlockedRaids;
        bool IsUnlocked(AuctionMarketItem const& market) const;
        float m_lastTickMs = 0.0f;
        float m_maxTickMs = 0.0f;
};

#define sAuctionHouseBotMgr MaNGOS::Singleton< AuctionHouseBotMgr >::Instance()
#endif
