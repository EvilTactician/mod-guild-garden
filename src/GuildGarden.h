/*
 * mod-guild-garden: herb gardens at mod-guildhouse guild houses.
 */

#ifndef MOD_GUILD_GARDEN_H
#define MOD_GUILD_GARDEN_H

#include "Define.h"
#include "ObjectGuid.h"
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Creature;
class GameObject;
class Map;
class Player;
class Unit;

namespace GuildGarden
{
    constexpr uint32 MAP_ID = 1;
    constexpr uint32 ZONE_ID = 876;

    constexpr uint32 GO_MOUND_DRY = 952000;
    constexpr uint32 GO_MOUND_WET = 952001;
    constexpr uint32 GO_SPROUT = 952002;
    constexpr uint32 GO_RAIN_BARREL = 952003;
    constexpr uint32 NPC_BOTANIST = 952000;
    constexpr uint32 NPC_VISUAL_HELPER = 15214; // Invisible Stalker

    constexpr uint32 ITEM_WATERING_CAN = 952000;
    constexpr uint32 ITEM_SPRING_WATER = 159;
    constexpr uint32 ITEM_GARDEN_SAP = 952001;
    constexpr uint32 ITEM_GRAFTING_KNIFE = 952002;
    constexpr uint32 ITEM_COMPOST = 952003;
    constexpr uint32 ITEM_MULCH_FIRST = 952004; // classic, Outland, Northrend

    constexpr uint32 GO_LOTUS_FIRST = 952290;  // Black, Fel, Frost Lotus
    constexpr uint32 SPELL_FERTILISE = 952006;
    constexpr uint32 SPELL_SPRINKLER = 952007;

    constexpr uint32 GO_SPRINKLER_MIST = 952282;
    constexpr uint32 GO_SPRINKLER_MIST_SUBTLE = 952283;
    constexpr uint32 NPC_TEXT_BOTANIST = 952002;

    // Sprinklers: item, days, and Pruning Shears: item, seed chance bonus (best first)
    struct SprinklerInfo { uint32 item; uint32 days; };
    constexpr SprinklerInfo SPRINKLERS[4] = { { 952007, 1 }, { 952008, 3 }, { 952009, 5 }, { 952010, 7 } };
    struct ShearsInfo { uint32 item; float bonus; };
    constexpr ShearsInfo SHEARS[3] = { { 952013, 15.0f }, { 952012, 10.0f }, { 952011, 5.0f } };

    // Botanist's lists: classic, + Outland, + Northrend recipes
    constexpr uint32 VENDOR_CLASSIC = 952000;
    constexpr uint32 VENDOR_OUTLAND = 952001;
    constexpr uint32 VENDOR_NORTHREND = 952002;

    enum Fertiliser : uint8
    {
        FERTILISER_NONE    = 0,
        FERTILISER_COMPOST = 1,
        FERTILISER_MULCH   = 2
    };

    enum Mutation : uint8
    {
        MUTATION_UNROLLED = 0,
        MUTATION_NONE     = 1,
        MUTATION_LOTUS    = 2
    };

    constexpr uint32 SPELL_WATER_BED = 952002;
    constexpr uint32 SPELL_WATER_GARDEN = 952003;
    constexpr uint32 SPELL_REFILL_CAN = 952004;
    constexpr uint32 SPELL_PLANT = 952005;

    constexpr uint32 NPC_TEXT_PLOT = 952000;
    constexpr uint32 NPC_TEXT_BARREL = 952001;

    constexpr uint32 MAX_SEEDS_LISTED = 8; // more kinds of seed than this are grouped by tier
    constexpr uint8 BED_FIRST = 1;
    constexpr uint8 BED_LAST = 7;

    enum BedType : uint8
    {
        BED_NORMAL = 0,
        BED_POND   = 1,
        BED_SHADED = 2
    };

    enum Stage : uint8
    {
        STAGE_EMPTY  = 0,
        STAGE_SPROUT = 1,
        STAGE_YOUNG   = 2,
        STAGE_GROWING = 3,
        STAGE_MATURE  = 4
    };

    enum Action : uint32
    {
        ACTION_INSPECT      = 1,
        ACTION_WATER_BED    = 2,
        ACTION_WATER_GARDEN = 3,
        ACTION_REFILL       = 4,
        ACTION_BACK         = 5,
        ACTION_PAGE_PLANT   = 6,
        ACTION_PAGE_FERTILISE = 7,
        ACTION_PAGE_SPRINKLER = 8,
        ACTION_FERTILISE_BASE = 600,
        ACTION_SPRINKLER_BASE = 700,
        ACTION_TIER_BASE    = 500,
        ACTION_PLANT_BASE   = 1000
    };

    enum Permission : uint8
    {
        PERM_PLANT   = 0,
        PERM_TEND    = 1,
        PERM_HARVEST = 2,
        PERM_EXPAND  = 3,
        PERM_MAX
    };

    struct Herb
    {
        uint32 index = 0;
        uint32 seed = 0;
        uint32 herb = 0;
        uint32 youngEntry = 0;
        uint32 growingEntry = 0;
        uint32 matureEntry = 0;
        uint8 tier = 0;
        uint8 expansion = 0;
        uint8 bedType = BED_NORMAL;
        uint32 reqSkill = 0;
        std::string name;
    };

    struct PlotTemplate
    {
        uint32 id = 0;
        uint8 bed = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float o = 0.0f;
    };

    struct SpawnTemplate
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float o = 0.0f;
        bool set = false;
    };

    struct DecorTemplate
    {
        uint32 entry = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float o = 0.0f;
    };

    struct PlotState
    {
        uint32 seed = 0;        // seed item, 0 = empty
        double progress = 0.0;  // growth seconds so far
        uint32 updatedAt = 0;   // unix time progress was worked out at
        uint32 waterUntil = 0;  // unix time the water runs out (when the plant reaches its next stage)
        uint8 fertiliser = FERTILISER_NONE;
        uint8 waterings = 0;    // times watered this crop, for the Lotus chance
        uint8 mutation = MUTATION_UNROLLED;
    };

    struct SprinklerPart
    {
        uint32 entry = 0;
        float back = 0.0f;   // yards behind plot 1, away from the bed
        float side = 0.0f;   // yards to the right, looking along the bed
        float up = 0.0f;     // yards above the ground
        float yaw = 0.0f;    // radians; 0 faces along the bed
        float pitch = 0.0f;  // radians; tips the part forward
        float roll = 0.0f;   // radians
        float scale = 1.0f;
    };

    struct BedSprinkler
    {
        uint32 until = 0; // unix time it stops
        uint32 item = 0;
    };

    struct PlotSpawn
    {
        ObjectGuid mound;
        ObjectGuid crop;
        uint32 moundEntry = 0;
        uint32 cropEntry = 0;
    };

    struct Garden
    {
        uint32 guildId = 0;
        uint32 phase = 0;
        bool active = false;
        bool spawned = false;
        bool dirty = false;
        bool respawnExtras = false;
        bool disbanded = false; // the guild is gone: despawned and dropped at the next map update
        std::set<uint8> beds;
        std::map<uint8, BedSprinkler> sprinklers;
        std::map<uint8, std::vector<ObjectGuid>> sprinklerParts;
        bool respawnSprinklers = false;
        std::map<uint32, PlotState> plots;
        std::map<uint32, PlotSpawn> spawns;
        std::set<ObjectGuid> visitors;
        std::map<uint32, uint64> sproutAt; // planted plot -> game time (ms) its seedling appears
        std::map<uint32, uint64> wetAt;    // watered plot -> game time (ms) its mound turns wet, after the splash
        ObjectGuid botanist;
        ObjectGuid barrel;
        std::vector<ObjectGuid> decor;
    };

    class Manager
    {
    public:
        static Manager* instance();

        void LoadConfig();
        void LoadData();

        // Map 1 update: spawning, despawning and stage changes all happen here
        void Update(Map* map, uint32 diff);

        // A guild member arrived at the guild house
        void Visit(Player* player);

        // Gossip
        bool PlotGossipHello(Player* player, GameObject* go);
        bool PlotGossipSelect(Player* player, GameObject* go, uint32 sender, uint32 action);
        bool BarrelGossipHello(Player* player, GameObject* go);
        bool BarrelGossipSelect(Player* player, GameObject* go, uint32 action);
        bool CropGossipHello(Player* player, GameObject* go);

        // Loot
        void OnLootStateChanged(GameObject* go, uint32 state, Unit* unit);

        // Spells
        bool CanWater(Player* player, uint32 spellId, bool fromItem);
        void Water(Player* player, uint32 spellId, bool fromItem);
        bool CanRefill(Player* player);
        bool CanPlant(Player* player);
        bool CanFertilise(Player* player);
        void Fertilise(Player* player);
        bool CanInstallSprinkler(Player* player);
        void InstallSprinkler(Player* player);

        // Botanist: goods by progression stage, and buying beds
        bool BotanistGossipHello(Player* player, Creature* creature);
        bool BotanistGossipSelect(Player* player, Creature* creature, uint32 action);

        // Gated recipes (mod-individual-progression only)
        bool CanLearnRecipe(Player* player, uint32 itemId);

        // Splicing
        bool CanSplice(Player* player, uint32 spellId);
        void Spliced(Player* player, uint32 spellId);
        void Plant(Player* player);
        void Refill(Player* player);

        // GM commands
        bool GrowAll(Player* player, bool full);
        bool SetBed(Player* player, uint8 bed, bool owned);
        bool MovePlot(Player* player, uint32 plotId);
        bool MoveSpawn(Player* player, uint32 entry);
        bool ResetBeds(Player* player, uint8 bed);
        bool PlayKitNearest(Player* player, uint32 kit);
        void ReloadSprinklers();
        void OnGuildDisband(uint32 guildId);

    private:
        Manager() = default;

        Garden* GetGarden(uint32 guildId);
        Garden* LoadGarden(uint32 guildId, uint32 phase);
        bool GetHouse(uint32 guildId, uint32& phase) const;

        Herb const* GetHerbBySeed(uint32 seed) const;
        double GrowSeconds(Herb const& herb) const;
        void Advance(PlotState& state, uint32 now) const;
        Stage GetStage(PlotState const& state) const;
        double NextStageAt(PlotState const& state) const; // growth seconds at which the next stage starts

        static uint8 GetBedType(uint8 bed);
        bool HasPermission(Player* player, Permission permission) const;
        bool HasExpansion(Player const* player, uint8 expansion) const;
        bool IsInGarden(Player* player, Garden*& garden);

        uint32 CountNeedWater(Garden& garden, uint8 bed, uint32 now);
        uint32 WaterAvailable(Player* player, bool fromItem) const;
        uint32 CountEmpty(Garden& garden, uint8 bed) const;

        void SavePlot(uint32 guildId, uint32 plotId, PlotState const& state) const;
        void DeletePlot(uint32 guildId, uint32 plotId) const;

        void CheckVisitors(Garden& garden);
        void Refresh(Garden& garden, Map* map);
        void Despawn(Garden& garden, Map* map);
        void RemoveObject(Map* map, ObjectGuid& guid);
        GameObject* SpawnObject(Map* map, uint32 entry, uint32 phase, float x, float y, float z, float o, bool ground, float pitch = 0.0f, float roll = 0.0f, float scale = 1.0f);
        void RefreshSprinklers(Garden& garden, Map* map, uint32 now);
        void RemoveSprinkler(Garden& garden, Map* map, uint8 bed);
        BedSprinkler const* GetSprinkler(Garden const& garden, uint8 bed, uint32 now) const;
        void LoadSprinklerParts();
        uint32 GetBedCost(uint8 bed) const;
        bool CanBuyBed(Garden const& garden, uint8 bed) const;
        static std::string BedName(uint8 bed);

        void SendInspect(Player* player, Garden& garden, uint32 plotId);
        void PlayKit(GameObject* go, uint32 kit) const;   // on an invisible helper at the object
        void Splash(GameObject* mound) const;
        void SendPlotMenu(Player* player, GameObject* go, Garden& garden, uint32 plotId, int32 page);

        std::recursive_mutex _lock;

        std::vector<Herb> _herbs;
        std::unordered_map<uint32, uint32> _herbBySeed;  // seed item -> herb index
        std::unordered_map<uint32, uint32> _herbByItem;  // herb item -> herb index
        std::unordered_map<uint32, uint32> _herbByMature; // mature entry -> herb index
        std::map<uint32, PlotTemplate> _plotTemplates;
        std::map<uint32, SpawnTemplate> _spawnTemplates; // creature or object entry -> position
        std::vector<DecorTemplate> _decor;

        std::unordered_map<uint32, Garden> _gardens;
        std::unordered_map<ObjectGuid, std::pair<uint32, uint32>> _objects; // spawned object -> guild, plot
        std::unordered_map<ObjectGuid, uint32> _pendingBed;  // player -> bed to water
        std::unordered_map<ObjectGuid, std::pair<uint32, uint32>> _pendingPlant; // player -> bed, herb index
        std::unordered_map<ObjectGuid, uint32> _lastSeed; // player -> seed they planted last
        std::unordered_map<ObjectGuid, std::pair<uint32, uint32>> _pendingFertilise; // player -> bed, item
        std::unordered_map<ObjectGuid, std::pair<uint32, uint32>> _pendingSprinkler; // player -> bed, item
        std::vector<SprinklerPart> _sprinklerParts;

        bool IsGardenCrop(uint32 entry) const;
        uint32 FertiliserFits(uint32 item, Herb const& herb) const; // fertiliser type, or 0 if it doesn't suit
        uint32 CountFertilisable(Garden& garden, uint8 bed, uint32 item, uint32 now);
        void RollMutation(Garden& garden, uint32 plotId, PlotState& state, Map* map);
        std::unordered_map<ObjectGuid, uint32> _lootGenerated; // herb node -> loot generation time already handled

        struct Splice
        {
            uint32 spell = 0;
            uint32 step = 0;
            uint32 seed = 0;
        };
        std::vector<Splice> _splices;                        // in step order
        std::unordered_map<uint32, uint32> _spliceBySpell;   // spell -> index in _splices
        std::unordered_map<ObjectGuid, uint32> _misses;      // player -> splices since the last discovery

        uint32 _timer = 0;

        // Config
        bool _enabled = true;
        uint32 _growMinutes[7] = { 60, 120, 240, 360, 480, 720, 1080 };
        float _waterSpeed = 1.5f;
        uint32 _canCharges = 20;
        float _seedChanceWorld = 10.0f;
        float _seedChanceHarvest = 35.0f;
        uint32 _ranks[PERM_MAX] = { 1, 1, 1, 0 };
        uint32 _stageTbc = 8;
        uint32 _stageWotlk = 13;
        uint32 _updateMs = 30000;
        uint32 _sproutDelayMs = 6000;
        uint32 _waterKit = 136;
        float _sapChance = 25.0f;
        float _discoverNext = 15.0f;
        float _discoverAfter = 5.0f;
        uint32 _discoverGuarantee = 8;
        float _knifeChance = 15.0f;
        float _seedChanceCompost = 55.0f;
        float _seedChanceMulch = 75.0f;
        float _lotusBase = 1.5f;
        float _lotusMulch = 3.0f;
        float _lotusPerWatering = 0.5f;
        uint32 _lotusKit = 267;
        uint32 _fertiliseKit = 53;
        uint32 _petOneIn = 2000;
        uint32 _petOneInPondShaded = 400;
        uint32 _wetDelayMs = 500;
        bool _subtleMist = true;
        uint32 _bedCost[BED_LAST + 1] = { 0, 50, 100, 250, 500, 1000, 100, 250 }; // gold
    };
}

#define sGuildGarden GuildGarden::Manager::instance()

#endif
