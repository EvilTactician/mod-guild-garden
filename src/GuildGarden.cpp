/*
 * mod-guild-garden: herb gardens at mod-guildhouse guild houses.
 */

#include "GuildGarden.h"
#if __has_include("ReagentBankApi.h")
#include "ReagentBankApi.h"
#endif
#if __has_include("RetailProfessionsApi.h")
#include "RetailProfessionsApi.h"
#endif
#include "Chat.h"
#include "Common.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "Log.h"
#include "LootMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace GuildGarden
{
    namespace
    {
        constexpr uint32 PROGRESSION_QUEST_BASE = 66000;
        constexpr uint32 PROGRESSION_STAGE_LAST = 18;

        constexpr uint32 ALWAYS_WET = 0xFFFFFFFF; // waterUntil of a pond plot: the pond waters it

        constexpr int32 PAGE_MAIN = -1;     // SendPlotMenu pages; 0-6 are seed tiers
        constexpr int32 PAGE_PLANT = 100;
        constexpr int32 PAGE_FERTILISE = 101;
        constexpr int32 PAGE_SPRINKLER = 102;

        constexpr uint32 BOTANIST_BROWSE = 1;   // Botanist gossip actions
        constexpr uint32 BOTANIST_BUY_BED = 10; // + bed

        // Recipes that need a progression stage: item, expansion
        constexpr std::pair<uint32, uint8> GATED_RECIPES[] = {
            { 952055, 1 }, { 952056, 2 },   // Outland and Northrend Mulch
            { 952059, 1 }, { 952060, 2 },   // Fel Iron and Cobalt Sprinklers
            { 952062, 1 }, { 952063, 2 },   // Fel Iron and Saronite Pruning Shears
        };

        char const* const STAGE_NAMES[] = { "empty", "sprout", "young plant", "growing", "ready to harvest" };
        char const* const NEXT_STAGE_NAMES[] = { "", "Young plant", "Growing", "Ready", "" };

        std::string FormatTime(uint32 seconds)
        {
            if (seconds >= DAY)
            {
                uint32 days = seconds / DAY;
                uint32 hours = (seconds % DAY) / HOUR;
                return hours ? Acore::StringFormat("{} d {} h", days, hours) : Acore::StringFormat("{} d", days);
            }

            uint32 hours = seconds / 3600;
            uint32 minutes = (seconds % 3600 + 59) / 60;
            if (minutes == 60)
            {
                ++hours;
                minutes = 0;
            }

            if (hours && minutes)
                return Acore::StringFormat("{} h {} min", hours, minutes);
            if (hours)
                return Acore::StringFormat("{} h", hours);
            return Acore::StringFormat("{} min", std::max<uint32>(minutes, 1));
        }

        void Tell(Player* player, std::string const& text)
        {
            ChatHandler(player->GetSession()).SendSysMessage(text);
        }

        uint32 GetHerbalismRequirement(uint32 lockId)
        {
            LockEntry const* lock = sLockStore.LookupEntry(lockId);
            if (!lock)
                return 0;

            for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
                if (lock->Type[i] == LOCK_KEY_SKILL && lock->Index[i] == LOCKTYPE_HERBALISM)
                    return lock->Skill[i];

            return 0;
        }

        // What a player has of an item: bags, plus the reagent bank (mod-reagent-bank-account) when it is installed
        uint32 CountOwned(Player* player, uint32 item)
        {
            uint32 count = player->GetItemCount(item);
#if __has_include("ReagentBankApi.h")
            count += ReagentBankApi::GetStoredAmount(player, item);
#endif
            return count;
        }

        // A garden tool in the bags, or in the Gardening card of mod-retail-professions' profession
        // equipment; slotted says which (a slotted one is saved through that module).
        Item* FindTool(Player* player, uint32 entry, bool* slotted = nullptr)
        {
            if (slotted)
                *slotted = false;
            if (Item* item = player->GetItemByEntry(entry))
                return item;
#if __has_include("RetailProfessionsApi.h")
            if (Item* item = RetailProfessionsApi::GardeningTool(player, entry))
            {
                if (slotted)
                    *slotted = true;
                return item;
            }
#endif
            return nullptr;
        }

        // After changing a garden tool (the Watering Can's charges)
        void SaveTool(Player* player, Item* item, [[maybe_unused]] bool slotted)
        {
#if __has_include("RetailProfessionsApi.h")
            if (slotted)
            {
                RetailProfessionsApi::SaveGardeningTool(player, item);
                return;
            }
#endif
            item->SetState(ITEM_CHANGED, player);
        }

        // Uses up items: from the bags first, then the reagent bank. False if there weren't enough.
        bool TakeOwned(Player* player, uint32 item, uint32 count)
        {
            uint32 fromBags = std::min(count, player->GetItemCount(item));
            if (fromBags)
                player->DestroyItemCount(item, fromBags, true);

            uint32 left = count - fromBags;
#if __has_include("ReagentBankApi.h")
            if (left)
                left -= ReagentBankApi::TakeStored(player, item, left);
#endif
            return !left;
        }

        bool IsHerbNode(GameObject const* go)
        {
            uint32 lockId = go->GetGOInfo()->GetLockId();
            LockEntry const* lock = lockId ? sLockStore.LookupEntry(lockId) : nullptr;
            if (!lock)
                return false;

            for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
                if (lock->Type[i] == LOCK_KEY_SKILL && lock->Index[i] == LOCKTYPE_HERBALISM)
                    return true;

            return false;
        }
    }

    Manager* Manager::instance()
    {
        static Manager instance;
        return &instance;
    }

    void Manager::LoadConfig()
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        _enabled = sConfigMgr->GetOption<bool>("GuildGarden.Enable", true);

        char const* const tiers[7] = { "Starter", "Low", "Mid", "High", "Top", "Outland", "Northrend" };
        uint32 const defaults[7] = { 60, 120, 240, 360, 480, 720, 1080 };
        for (uint8 i = 0; i < 7; ++i)
            _growMinutes[i] = std::max<uint32>(1, sConfigMgr->GetOption<uint32>(Acore::StringFormat("GuildGarden.GrowMinutes.{}", tiers[i]), defaults[i]));

        _waterSpeed = std::max(1.0f, sConfigMgr->GetOption<float>("GuildGarden.WaterSpeed", 1.5f));
        _canCharges = std::max<uint32>(1, sConfigMgr->GetOption<uint32>("GuildGarden.WateringCanCharges", 20));
        _seedChanceWorld = sConfigMgr->GetOption<float>("GuildGarden.SeedChance.World", 10.0f);
        _seedChanceHarvest = sConfigMgr->GetOption<float>("GuildGarden.SeedChance.Harvest", 35.0f);
        _ranks[PERM_PLANT] = sConfigMgr->GetOption<uint32>("GuildGarden.Rank.Plant", 1);
        _ranks[PERM_TEND] = sConfigMgr->GetOption<uint32>("GuildGarden.Rank.Tend", 1);
        _ranks[PERM_HARVEST] = sConfigMgr->GetOption<uint32>("GuildGarden.Rank.Harvest", 1);
        _stageTbc = sConfigMgr->GetOption<uint32>("GuildGarden.Progression.TBC", 8);
        _stageWotlk = sConfigMgr->GetOption<uint32>("GuildGarden.Progression.WotLK", 13);
        _updateMs = std::max<uint32>(5, sConfigMgr->GetOption<uint32>("GuildGarden.UpdateSeconds", 30)) * IN_MILLISECONDS;
        _sproutDelayMs = sConfigMgr->GetOption<uint32>("GuildGarden.SeedlingDelayMs", 6000);
        _waterKit = sConfigMgr->GetOption<uint32>("GuildGarden.WaterSplashKit", 136);
        _sapChance = sConfigMgr->GetOption<float>("GuildGarden.SapChance", 25.0f);
        _discoverNext = sConfigMgr->GetOption<float>("GuildGarden.Discovery.Next", 15.0f);
        _discoverAfter = sConfigMgr->GetOption<float>("GuildGarden.Discovery.After", 5.0f);
        _discoverGuarantee = sConfigMgr->GetOption<uint32>("GuildGarden.Discovery.Guarantee", 8);
        _knifeChance = sConfigMgr->GetOption<float>("GuildGarden.GraftingKnifeChance", 15.0f);
        _seedChanceCompost = sConfigMgr->GetOption<float>("GuildGarden.SeedChance.Compost", 55.0f);
        _seedChanceMulch = sConfigMgr->GetOption<float>("GuildGarden.SeedChance.Mulch", 75.0f);
        _lotusBase = sConfigMgr->GetOption<float>("GuildGarden.Lotus.Chance", 1.5f);
        _lotusMulch = sConfigMgr->GetOption<float>("GuildGarden.Lotus.MulchBonus", 3.0f);
        _lotusPerWatering = sConfigMgr->GetOption<float>("GuildGarden.Lotus.WateringBonus", 0.5f);
        _lotusKit = sConfigMgr->GetOption<uint32>("GuildGarden.Lotus.Kit", 267);
        _petOneIn = sConfigMgr->GetOption<uint32>("GuildGarden.PetOneIn", 2000);
        _petOneInPondShaded = sConfigMgr->GetOption<uint32>("GuildGarden.PetOneIn.PondShaded", 400);
        _fertiliseKit = sConfigMgr->GetOption<uint32>("GuildGarden.FertiliseKit", 53);
        _wetDelayMs = sConfigMgr->GetOption<uint32>("GuildGarden.WetMoundDelayMs", 500);
        _ranks[PERM_EXPAND] = sConfigMgr->GetOption<uint32>("GuildGarden.Rank.Expand", 0);
        _subtleMist = sConfigMgr->GetOption<bool>("GuildGarden.Sprinkler.SubtleMist", true);
        uint32 const bedDefaults[BED_LAST + 1] = { 0, 50, 100, 250, 500, 1000, 100, 250 };
        for (uint8 bed = BED_FIRST; bed <= BED_LAST; ++bed)
            _bedCost[bed] = sConfigMgr->GetOption<uint32>(Acore::StringFormat("GuildGarden.BedCost.{}", bed), bedDefaults[bed]);
    }

    void Manager::LoadData()
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        _herbs.clear();
        _herbBySeed.clear();
        _herbByItem.clear();
        _herbByMature.clear();
        _plotTemplates.clear();
        _spawnTemplates.clear();

        if (QueryResult result = WorldDatabase.Query("SELECT `seed`, `herb`, `young_entry`, `mature_entry`, `tier`, `expansion`, `bed_type`, `name`, `growing_entry` FROM `guild_garden_herb` ORDER BY `seed`"))
        {
            do
            {
                Field* fields = result->Fetch();
                Herb herb;
                herb.index = _herbs.size();
                herb.seed = fields[0].Get<uint32>();
                herb.herb = fields[1].Get<uint32>();
                herb.youngEntry = fields[2].Get<uint32>();
                herb.matureEntry = fields[3].Get<uint32>();
                herb.tier = std::min<uint8>(fields[4].Get<uint8>(), 6);
                herb.expansion = fields[5].Get<uint8>();
                herb.bedType = fields[6].Get<uint8>();
                herb.name = fields[7].Get<std::string>();
                herb.growingEntry = fields[8].Get<uint32>();

                GameObjectTemplate const* mature = sObjectMgr->GetGameObjectTemplate(herb.matureEntry);
                if (!mature || !sObjectMgr->GetItemTemplate(herb.seed) || !sObjectMgr->GetGameObjectTemplate(herb.youngEntry) || !sObjectMgr->GetGameObjectTemplate(herb.growingEntry))
                {
                    LOG_ERROR("module", "mod-guild-garden: herb {} (seed {}) is missing its seed item or objects, skipped.", herb.name, herb.seed);
                    continue;
                }

                herb.reqSkill = GetHerbalismRequirement(mature->GetLockId());

                _herbBySeed[herb.seed] = herb.index;
                _herbByItem[herb.herb] = herb.index;
                _herbByMature[herb.matureEntry] = herb.index;
                _herbs.push_back(herb);
            } while (result->NextRow());
        }

        if (QueryResult result = WorldDatabase.Query("SELECT `id`, `bed`, `x`, `y`, `z`, `o` FROM `guild_garden_plot_position`"))
        {
            do
            {
                Field* fields = result->Fetch();
                PlotTemplate plot;
                plot.id = fields[0].Get<uint32>();
                plot.bed = fields[1].Get<uint8>();
                plot.x = fields[2].Get<float>();
                plot.y = fields[3].Get<float>();
                plot.z = fields[4].Get<float>();
                plot.o = fields[5].Get<float>();
                _plotTemplates[plot.id] = plot;
            } while (result->NextRow());
        }

        if (QueryResult result = WorldDatabase.Query("SELECT `entry`, `x`, `y`, `z`, `o` FROM `guild_garden_spawn`"))
        {
            do
            {
                Field* fields = result->Fetch();
                SpawnTemplate spawn;
                spawn.x = fields[1].Get<float>();
                spawn.y = fields[2].Get<float>();
                spawn.z = fields[3].Get<float>();
                spawn.o = fields[4].Get<float>();
                spawn.set = true;
                _spawnTemplates[fields[0].Get<uint32>()] = spawn;
            } while (result->NextRow());
        }

        _splices.clear();
        _spliceBySpell.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT `spell`, `step`, `seed` FROM `guild_garden_splice` ORDER BY `step`"))
        {
            do
            {
                Field* fields = result->Fetch();
                Splice splice;
                splice.spell = fields[0].Get<uint32>();
                splice.step = fields[1].Get<uint32>();
                splice.seed = fields[2].Get<uint32>();
                if (!sSpellMgr->GetSpellInfo(splice.spell) || !GetHerbBySeed(splice.seed))
                    continue;
                _spliceBySpell[splice.spell] = _splices.size();
                _splices.push_back(splice);
            } while (result->NextRow());
        }

        _decor.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT `entry`, `x`, `y`, `z`, `o` FROM `guild_garden_decor` ORDER BY `id`"))
        {
            do
            {
                Field* fields = result->Fetch();
                DecorTemplate decor;
                decor.entry = fields[0].Get<uint32>();
                decor.x = fields[1].Get<float>();
                decor.y = fields[2].Get<float>();
                decor.z = fields[3].Get<float>();
                decor.o = fields[4].Get<float>();
                if (sObjectMgr->GetGameObjectTemplate(decor.entry))
                    _decor.push_back(decor);
            } while (result->NextRow());
        }

        LoadSprinklerParts();

        LOG_INFO("module", ">> mod-guild-garden: loaded {} herbs, {} plots, {} decorations, {} splicing recipes and {} sprinkler parts.", _herbs.size(), _plotTemplates.size(), _decor.size(), _splices.size(), _sprinklerParts.size());
    }

    void Manager::LoadSprinklerParts()
    {
        _sprinklerParts.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT `entry`, `back`, `side`, `up`, `yaw`, `pitch`, `roll`, `scale` FROM `guild_garden_sprinkler_part` ORDER BY `id`"))
        {
            do
            {
                Field* fields = result->Fetch();
                SprinklerPart part;
                part.entry = fields[0].Get<uint32>();
                part.back = fields[1].Get<float>();
                part.side = fields[2].Get<float>();
                part.up = fields[3].Get<float>();
                part.yaw = fields[4].Get<float>() * float(M_PI) / 180.0f;
                part.pitch = fields[5].Get<float>() * float(M_PI) / 180.0f;
                part.roll = fields[6].Get<float>() * float(M_PI) / 180.0f;
                part.scale = std::max(0.01f, fields[7].Get<float>());
                if (sObjectMgr->GetGameObjectTemplate(part.entry))
                    _sprinklerParts.push_back(part);
            } while (result->NextRow());
        }
    }

    // ---------------------------------------------------------------------
    // Gardens
    // ---------------------------------------------------------------------

    bool Manager::GetHouse(uint32 guildId, uint32& phase) const
    {
        QueryResult result = CharacterDatabase.Query("SELECT `phase` FROM `guild_house` WHERE `guild` = {}", guildId);
        if (!result)
            return false;

        phase = result->Fetch()[0].Get<uint32>();
        return phase != 0;
    }

    Garden* Manager::GetGarden(uint32 guildId)
    {
        auto itr = _gardens.find(guildId);
        return itr != _gardens.end() ? &itr->second : nullptr;
    }

    Garden* Manager::LoadGarden(uint32 guildId, uint32 phase)
    {
        if (Garden* garden = GetGarden(guildId))
        {
            garden->phase = phase;
            return garden;
        }

        Garden& garden = _gardens[guildId];
        garden.guildId = guildId;
        garden.phase = phase;
        if (QueryResult result = CharacterDatabase.Query("SELECT `bed`, `sprinkler_until`, `sprinkler_item` FROM `guild_garden_bed` WHERE `guild` = {}", guildId))
        {
            do
            {
                Field* fields = result->Fetch();
                uint8 bed = fields[0].Get<uint8>();
                garden.beds.insert(bed);
                if (uint32 until = fields[1].Get<uint32>())
                    garden.sprinklers[bed] = { until, fields[2].Get<uint32>() };
            } while (result->NextRow());
        }

        if (QueryResult result = CharacterDatabase.Query("SELECT `plot`, `seed`, `progress`, `updated_at`, `water_until`, `fertiliser`, `waterings`, `mutation` FROM `guild_garden_plot` WHERE `guild` = {}", guildId))
        {
            do
            {
                Field* fields = result->Fetch();
                PlotState state;
                state.seed = fields[1].Get<uint32>();
                state.progress = fields[2].Get<double>();
                state.updatedAt = fields[3].Get<uint32>();
                state.waterUntil = fields[4].Get<uint32>();
                state.fertiliser = fields[5].Get<uint8>();
                state.waterings = fields[6].Get<uint8>();
                state.mutation = fields[7].Get<uint8>();
                if (GetHerbBySeed(state.seed))
                    garden.plots[fields[0].Get<uint32>()] = state;
            } while (result->NextRow());
        }

        return &garden;
    }

    void Manager::Visit(Player* player)
    {
        if (!_enabled || !player->GetGuildId())
            return;

        std::lock_guard<std::recursive_mutex> guard(_lock);

        uint32 phase = 0;
        if (!GetHouse(player->GetGuildId(), phase))
            return;

        Garden* garden = LoadGarden(player->GetGuildId(), phase);
        garden->visitors.insert(player->GetGUID());
        garden->active = true;
        garden->dirty = true;
    }

    void Manager::CheckVisitors(Garden& garden)
    {
        for (auto itr = garden.visitors.begin(); itr != garden.visitors.end();)
        {
            Player* player = ObjectAccessor::FindPlayer(*itr);
            if (player && player->IsInWorld() && player->GetMapId() == MAP_ID && player->GetZoneId() == ZONE_ID && player->GetGuildId() == garden.guildId)
                ++itr;
            else
                itr = garden.visitors.erase(itr);
        }

        garden.active = !garden.visitors.empty();

        // The house may have been sold
        uint32 phase = 0;
        if (garden.active && !GetHouse(garden.guildId, phase))
            garden.active = false;
        else if (garden.active && phase != garden.phase)
        {
            garden.phase = phase;
            garden.spawned = false; // respawn in the new phase
        }
    }

    // ---------------------------------------------------------------------
    // Growth
    // ---------------------------------------------------------------------

    Herb const* Manager::GetHerbBySeed(uint32 seed) const
    {
        auto itr = _herbBySeed.find(seed);
        return itr != _herbBySeed.end() ? &_herbs[itr->second] : nullptr;
    }

    double Manager::GrowSeconds(Herb const& herb) const
    {
        return _growMinutes[herb.tier] * 60.0;
    }

    void Manager::Advance(PlotState& state, uint32 now) const
    {
        Herb const* herb = GetHerbBySeed(state.seed);
        if (!herb)
            return;

        if (!state.updatedAt || now <= state.updatedAt)
        {
            if (!state.updatedAt)
                state.updatedAt = now;
            return;
        }

        uint32 start = state.updatedAt;
        uint32 wetEnd = std::min(now, std::max(start, state.waterUntil));
        double wet = double(wetEnd - start);
        double dry = double(now - wetEnd);

        state.progress = std::min(GrowSeconds(*herb), state.progress + wet * _waterSpeed + dry);
        state.updatedAt = now;
    }

    Stage Manager::GetStage(PlotState const& state) const
    {
        Herb const* herb = GetHerbBySeed(state.seed);
        if (!herb)
            return STAGE_EMPTY;

        double fraction = state.progress / GrowSeconds(*herb);
        if (fraction >= 1.0)
            return STAGE_MATURE;
        if (fraction >= 2.0 / 3.0)
            return STAGE_GROWING;
        if (fraction >= 1.0 / 3.0)
            return STAGE_YOUNG;
        return STAGE_SPROUT;
    }

    double Manager::NextStageAt(PlotState const& state) const
    {
        Herb const* herb = GetHerbBySeed(state.seed);
        if (!herb)
            return 0.0;

        double total = GrowSeconds(*herb);
        switch (GetStage(state))
        {
            case STAGE_SPROUT: return total / 3.0;
            case STAGE_YOUNG:  return total * 2.0 / 3.0;
            default:           return total;
        }
    }

    uint8 Manager::GetBedType(uint8 bed)
    {
        switch (bed)
        {
            case 6:  return BED_POND;
            case 7:  return BED_SHADED;
            default: return BED_NORMAL;
        }
    }

    // ---------------------------------------------------------------------
    // Checks
    // ---------------------------------------------------------------------

    bool Manager::HasPermission(Player* player, Permission permission) const
    {
        Guild* guild = sGuildMgr->GetGuildById(player->GetGuildId());
        if (!guild)
            return false;

        Guild::Member const* member = guild->GetMember(player->GetGUID());
        return member && member->IsRankNotLower(uint8(_ranks[permission]));
    }

    bool Manager::HasExpansion(Player const* player, uint8 expansion) const
    {
        if (!expansion)
            return true;

        uint32 stage = expansion >= 2 ? _stageWotlk : _stageTbc;

        // Without mod-individual-progression nothing is gated
        if (!sObjectMgr->GetQuestTemplate(PROGRESSION_QUEST_BASE + stage))
            return true;

        for (uint32 questId = PROGRESSION_QUEST_BASE + stage; questId <= PROGRESSION_QUEST_BASE + PROGRESSION_STAGE_LAST; ++questId)
            if (player->GetQuestStatus(questId) == QUEST_STATUS_REWARDED)
                return true;

        return false;
    }

    bool Manager::IsInGarden(Player* player, Garden*& garden)
    {
        garden = nullptr;
        if (!_enabled || !player->GetGuildId() || player->GetMapId() != MAP_ID || player->GetZoneId() != ZONE_ID)
            return false;

        garden = GetGarden(player->GetGuildId());
        return garden && garden->active;
    }

    uint32 Manager::CountNeedWater(Garden& garden, uint8 bed, uint32 now)
    {
        uint32 count = 0;
        for (auto& [plotId, state] : garden.plots)
        {
            auto tmpl = _plotTemplates.find(plotId);
            if (tmpl == _plotTemplates.end() || !garden.beds.count(tmpl->second.bed))
                continue;
            if (bed && tmpl->second.bed != bed)
                continue;

            Advance(state, now);
            if (GetStage(state) != STAGE_MATURE && state.waterUntil <= now)
                ++count;
        }
        return count;
    }

    uint32 Manager::CountEmpty(Garden& garden, uint8 bed) const
    {
        uint32 count = 0;
        for (auto const& [plotId, tmpl] : _plotTemplates)
            if (tmpl.bed == bed && !garden.plots.count(plotId))
                ++count;
        return count;
    }

    uint32 Manager::WaterAvailable(Player* player, bool /*fromItem*/) const
    {
        uint32 water = player->GetItemCount(ITEM_SPRING_WATER);
        if (Item* can = FindTool(player, ITEM_WATERING_CAN))
            water += std::max<int32>(0, can->GetSpellCharges(0));
        return water;
    }

    // ---------------------------------------------------------------------
    // Database
    // ---------------------------------------------------------------------

    void Manager::SavePlot(uint32 guildId, uint32 plotId, PlotState const& state) const
    {
        CharacterDatabase.Execute("REPLACE INTO `guild_garden_plot` (`guild`, `plot`, `seed`, `progress`, `updated_at`, `water_until`, `fertiliser`, `waterings`, `mutation`) VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {})",
            guildId, plotId, state.seed, state.progress, state.updatedAt, state.waterUntil, state.fertiliser, state.waterings, state.mutation);
    }

    void Manager::DeletePlot(uint32 guildId, uint32 plotId) const
    {
        CharacterDatabase.Execute("DELETE FROM `guild_garden_plot` WHERE `guild` = {} AND `plot` = {}", guildId, plotId);
    }

    // ---------------------------------------------------------------------
    // Spawning (map 1 update only)
    // ---------------------------------------------------------------------

    void Manager::Update(Map* map, uint32 diff)
    {
        if (!_enabled)
            return;

        std::lock_guard<std::recursive_mutex> guard(_lock);

        _timer += diff;
        bool full = _timer >= _updateMs;
        if (full)
            _timer = 0;

        for (auto itr = _gardens.begin(); itr != _gardens.end();)
        {
            Garden& garden = itr->second;
            if (garden.disbanded)
            {
                Despawn(garden, map);
                itr = _gardens.erase(itr);
                continue;
            }
            ++itr;

            if (!garden.active && !garden.spawned)
                continue;

            if (full)
                CheckVisitors(garden);

            if (!garden.active)
            {
                Despawn(garden, map);
                continue;
            }

            if (full || garden.dirty || !garden.spawned)
            {
                garden.dirty = false; // Refresh may set it again
                Refresh(garden, map);
            }
        }
    }

    // A disbanded guild's garden goes with it, so a later guild that gets the same ID starts
    // with none. Its objects are removed by the map update, on the map's own thread.
    void Manager::OnGuildDisband(uint32 guildId)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        CharacterDatabase.Execute("DELETE FROM `guild_garden_plot` WHERE `guild` = {}", guildId);
        CharacterDatabase.Execute("DELETE FROM `guild_garden_bed` WHERE `guild` = {}", guildId);

        auto itr = _gardens.find(guildId);
        if (itr != _gardens.end())
        {
            itr->second.disbanded = true;
            itr->second.active = false;
            itr->second.visitors.clear();
        }
    }

    GameObject* Manager::SpawnObject(Map* map, uint32 entry, uint32 phase, float x, float y, float z, float o, bool ground, float pitch, float roll, float scale)
    {
        if (!sObjectMgr->GetGameObjectTemplate(entry))
            return nullptr;

        if (ground)
        {
            float height = map->GetHeight(phase, x, y, z + 5.0f, true, 15.0f);
            if (height > INVALID_HEIGHT)
                z = height;
        }

        GameObject* go = new GameObject();
        G3D::Quat rotation = pitch == 0.0f && roll == 0.0f ? G3D::Quat::fromAxisAngleRotation(G3D::Vector3::unitZ(), o)
            : G3D::Quat(G3D::Matrix3::fromEulerAnglesZYX(o, pitch, roll));
        if (!go->Create(map->GenerateLowGuid<HighGuid::GameObject>(), entry, map, phase, x, y, z, o, rotation, 100, GO_STATE_READY))
        {
            delete go;
            return nullptr;
        }

        // The client only takes an object's size when it first sees it, so it is set before the object appears
        if (scale != 1.0f)
            go->SetObjectScale(go->GetGOInfo()->size * scale);

        // Not spawned by default and no respawn delay: visible from the start, and gone for good when deleted
        go->SetSpawnedByDefault(false);
        go->SetRespawnTime(0);
        if (!map->AddToMap(go))
        {
            delete go;
            return nullptr;
        }

        return go;
    }

    void Manager::RemoveObject(Map* map, ObjectGuid& guid)
    {
        if (!guid)
            return;

        _objects.erase(guid);

        if (guid.IsGameObject())
        {
            // Removed at once: Delete() would play the model's despawn animation (the dry mound's is a
            // sprout springing up), leaving the old object showing beside its replacement
            if (GameObject* go = map->GetGameObject(guid))
                go->AddObjectToRemoveList();
        }
        else if (Creature* creature = map->GetCreature(guid))
            creature->AddObjectToRemoveList();

        guid.Clear();
    }

    void Manager::Despawn(Garden& garden, Map* map)
    {
        for (auto& [plotId, spawn] : garden.spawns)
        {
            RemoveObject(map, spawn.mound);
            RemoveObject(map, spawn.crop);
        }
        garden.spawns.clear();
        RemoveObject(map, garden.botanist);
        RemoveObject(map, garden.barrel);
        for (ObjectGuid& guid : garden.decor)
            RemoveObject(map, guid);
        garden.decor.clear();
        for (auto& [bed, parts] : garden.sprinklerParts)
            for (ObjectGuid& guid : parts)
                RemoveObject(map, guid);
        garden.sprinklerParts.clear();
        garden.spawned = false;
    }

    void Manager::Refresh(Garden& garden, Map* map)
    {
        uint32 now = GameTime::GetGameTime().count();
        uint64 nowMs = GameTime::GetGameTimeMS().count();

        if (!garden.spawned)
            Despawn(garden, map); // clears objects left in an old phase

        for (auto const& [plotId, tmpl] : _plotTemplates)
        {
            PlotSpawn& spawn = garden.spawns[plotId];

            uint32 moundEntry = 0;
            uint32 cropEntry = 0;

            if (garden.beds.count(tmpl.bed))
            {
                // The pond keeps its plots wet, and a running sprinkler its whole bed, planted or not
                bool pond = GetBedType(tmpl.bed) == BED_POND;
                moundEntry = pond || GetSprinkler(garden, tmpl.bed, now) ? GO_MOUND_WET : GO_MOUND_DRY;

                auto itr = garden.plots.find(plotId);
                if (itr != garden.plots.end())
                {
                    PlotState& state = itr->second;
                    Advance(state, now);

                    if (pond)
                        state.waterUntil = ALWAYS_WET;

                    // A running sprinkler keeps the whole bed watered
                    if (BedSprinkler const* sprinkler = GetSprinkler(garden, tmpl.bed, now))
                        state.waterUntil = std::max(state.waterUntil, sprinkler->until);

                    if (state.waterUntil > now)
                    {
                        // Stays dry until the splash has played on it
                        auto wet = garden.wetAt.find(plotId);
                        if (wet != garden.wetAt.end() && wet->second > nowMs)
                            garden.dirty = true;
                        else
                        {
                            moundEntry = GO_MOUND_WET;
                            if (wet != garden.wetAt.end())
                                garden.wetAt.erase(wet);
                        }
                    }

                    Herb const* herb = GetHerbBySeed(state.seed);
                    switch (GetStage(state))
                    {
                        case STAGE_SPROUT: cropEntry = GO_SPROUT; break;
                        case STAGE_YOUNG:  cropEntry = herb->youngEntry; break;
                        case STAGE_GROWING: cropEntry = herb->growingEntry; break;
                        case STAGE_MATURE:
                            if (state.mutation == MUTATION_UNROLLED)
                                RollMutation(garden, plotId, state, map);
                            cropEntry = state.mutation == MUTATION_LOTUS ? GO_LOTUS_FIRST + (herb->tier - 4) : herb->matureEntry;
                            break;
                        default: break;
                    }
                }
            }

            // Objects can vanish (GM commands, map unloads); respawn them
            if (spawn.mound && !map->GetGameObject(spawn.mound))
                spawn.mound.Clear(), spawn.moundEntry = 0;
            if (spawn.crop && !map->GetGameObject(spawn.crop))
                spawn.crop.Clear(), spawn.cropEntry = 0;

            if (spawn.moundEntry != moundEntry)
            {
                RemoveObject(map, spawn.mound);
                spawn.moundEntry = 0;
                if (moundEntry)
                    if (GameObject* go = SpawnObject(map, moundEntry, garden.phase, tmpl.x, tmpl.y, tmpl.z, tmpl.o, true))
                    {
                        spawn.mound = go->GetGUID();
                        spawn.moundEntry = moundEntry;
                        _objects[spawn.mound] = { garden.guildId, plotId };
                    }
            }

            // A freshly planted seedling appears as the sprouting effect ends
            auto sprout = garden.sproutAt.find(plotId);
            if (sprout != garden.sproutAt.end())
            {
                if (sprout->second > nowMs && cropEntry == GO_SPROUT)
                {
                    cropEntry = 0;
                    garden.dirty = true; // look again on the next update
                }
                else
                    garden.sproutAt.erase(sprout);
            }

            if (spawn.cropEntry != cropEntry)
            {
                RemoveObject(map, spawn.crop);
                spawn.cropEntry = 0;
                if (cropEntry)
                {
                    // Fertilised crops grow bigger
                    float scale = 1.0f;
                    auto plot = garden.plots.find(plotId);
                    if (IsGardenCrop(cropEntry) && plot != garden.plots.end() && plot->second.fertiliser)
                        scale = plot->second.fertiliser == FERTILISER_MULCH ? 1.3f : 1.15f;

                    if (GameObject* go = SpawnObject(map, cropEntry, garden.phase, tmpl.x, tmpl.y, tmpl.z, tmpl.o, true, 0.0f, 0.0f, scale))
                    {
                        spawn.crop = go->GetGUID();
                        spawn.cropEntry = cropEntry;
                        _objects[spawn.crop] = { garden.guildId, plotId };
                    }
                }
            }
        }

        RefreshSprinklers(garden, map, now);

        if (garden.respawnExtras)
        {
            RemoveObject(map, garden.botanist);
            RemoveObject(map, garden.barrel);
            garden.respawnExtras = false;
        }

        // Rain Barrel
        if (garden.barrel && !map->GetGameObject(garden.barrel))
            garden.barrel.Clear();
        if (!garden.barrel)
        {
            auto itr = _spawnTemplates.find(GO_RAIN_BARREL);
            if (itr != _spawnTemplates.end())
                if (GameObject* go = SpawnObject(map, GO_RAIN_BARREL, garden.phase, itr->second.x, itr->second.y, itr->second.z, itr->second.o, false))
                {
                    garden.barrel = go->GetGUID();
                    _objects[garden.barrel] = { garden.guildId, 0 };
                }
        }

        // Decorations
        if (garden.decor.size() != _decor.size())
        {
            for (ObjectGuid& guid : garden.decor)
                RemoveObject(map, guid);
            garden.decor.assign(_decor.size(), ObjectGuid::Empty);
        }
        for (size_t i = 0; i < _decor.size(); ++i)
        {
            if (garden.decor[i] && map->GetGameObject(garden.decor[i]))
                continue;

            DecorTemplate const& decor = _decor[i];
            garden.decor[i].Clear();
            if (GameObject* go = SpawnObject(map, decor.entry, garden.phase, decor.x, decor.y, decor.z, decor.o, false))
                garden.decor[i] = go->GetGUID();
        }

        // Botanist
        if (garden.botanist && !map->GetCreature(garden.botanist))
            garden.botanist.Clear();
        if (!garden.botanist)
        {
            auto itr = _spawnTemplates.find(NPC_BOTANIST);
            if (itr != _spawnTemplates.end() && sObjectMgr->GetCreatureTemplate(NPC_BOTANIST))
            {
                Creature* creature = new Creature();
                if (creature->Create(map->GenerateLowGuid<HighGuid::Unit>(), map, garden.phase, NPC_BOTANIST, 0, itr->second.x, itr->second.y, itr->second.z, itr->second.o))
                {
                    creature->SetHomePosition(itr->second.x, itr->second.y, itr->second.z, itr->second.o);
                    if (map->AddToMap(creature))
                    {
                        garden.botanist = creature->GetGUID();
                        _objects[garden.botanist] = { garden.guildId, 0 };
                    }
                    else
                        delete creature;
                }
                else
                    delete creature;
            }
        }

        garden.spawned = true;
    }

    // ---------------------------------------------------------------------
    // Gossip
    // ---------------------------------------------------------------------

    bool Manager::PlotGossipHello(Player* player, GameObject* go)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto obj = _objects.find(go->GetGUID());
        if (obj == _objects.end())
            return true;

        uint32 guildId = obj->second.first;
        uint32 plotId = obj->second.second;
        Garden* garden = GetGarden(guildId);
        auto tmpl = _plotTemplates.find(plotId);
        if (!garden || tmpl == _plotTemplates.end())
            return true;

        if (player->GetGuildId() != guildId)
        {
            Tell(player, "This garden belongs to another guild.");
            return true;
        }

        SendPlotMenu(player, go, *garden, plotId, -1);
        return true;
    }

    void Manager::SendPlotMenu(Player* player, GameObject* go, Garden& garden, uint32 plotId, int32 page)
    {
        uint8 bed = _plotTemplates[plotId].bed;
        uint8 bedType = GetBedType(bed);
        uint32 now = GameTime::GetGameTime().count();

        ClearGossipMenuFor(player);

        auto seedLine = [&](Herb const& herb, char const* prefix)
        {
            AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1,
                Acore::StringFormat("{}: {} Seeds (You have {})", prefix, herb.name, CountOwned(player, herb.seed)),
                plotId, ACTION_PLANT_BASE + herb.index);
        };

        // What this player could plant, fertilise with or install here
        std::vector<Herb const*> seeds;
        if (HasPermission(player, PERM_PLANT) && CountEmpty(garden, bed))
            for (Herb const& herb : _herbs)
                if (herb.bedType == bedType && CountOwned(player, herb.seed))
                    seeds.push_back(&herb);

        std::vector<uint32> fertilisers;
        std::vector<uint32> sprinklers;
        if (HasPermission(player, PERM_TEND))
        {
            for (uint32 item : { ITEM_COMPOST, ITEM_MULCH_FIRST, ITEM_MULCH_FIRST + 1, ITEM_MULCH_FIRST + 2 })
                if (CountOwned(player, item) && CountFertilisable(garden, bed, item, now))
                    fertilisers.push_back(item);
            if (bedType != BED_POND) // the pond waters itself
                for (SprinklerInfo const& info : SPRINKLERS)
                    if (CountOwned(player, info.item))
                        sprinklers.push_back(info.item);
        }

        auto fertiliseLine = [&](uint32 item)
        {
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1,
                    Acore::StringFormat("Fertilise this bed: {} (You have {})", proto->Name1, CountOwned(player, item)),
                    plotId, ACTION_FERTILISE_BASE + (item - ITEM_COMPOST));
        };

        auto sprinklerLine = [&](uint32 item)
        {
            uint32 days = 0;
            for (SprinklerInfo const& info : SPRINKLERS)
                if (info.item == item)
                    days = info.days;
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1,
                    Acore::StringFormat("Install a sprinkler: {} for {} day{} (You have {})", proto->Name1, days, days == 1 ? "" : "s", CountOwned(player, item)),
                    plotId, ACTION_SPRINKLER_BASE + (item - SPRINKLERS[0].item));
        };

        auto back = [&]()
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Back", plotId, ACTION_BACK);
            SendGossipMenuFor(player, NPC_TEXT_PLOT, go->GetGUID());
        };

        // One tier's seeds
        if (page >= 0 && page < 7)
        {
            for (Herb const* herb : seeds)
                if (herb->tier == page)
                    seedLine(*herb, "Plant this bed");
            back();
            return;
        }

        // Every seed, or one line per tier when there are too many kinds to list
        if (page == PAGE_PLANT)
        {
            if (seeds.size() <= MAX_SEEDS_LISTED)
            {
                for (Herb const* herb : seeds)
                    seedLine(*herb, "Plant this bed");
            }
            else
            {
                char const* const tierNames[7] = { "Starter", "Low", "Mid", "High", "Top", "Outland", "Northrend" };
                std::set<uint8> tiers;
                for (Herb const* herb : seeds)
                    tiers.insert(herb->tier);
                for (uint8 t : tiers)
                {
                    // The Herbalism range of the tier's herbs, as a clue to which seeds it holds
                    uint32 low = 0, high = 0;
                    for (Herb const& herb : _herbs)
                        if (herb.tier == t)
                        {
                            uint32 skill = std::max<uint32>(herb.reqSkill, 1);
                            low = low ? std::min(low, skill) : skill;
                            high = std::max(high, skill);
                        }
                    AddGossipItemFor(player, GOSSIP_ICON_TALK, Acore::StringFormat("Plant this bed: {} seeds ({}-{} Herbalism)", tierNames[t], low, high), plotId, ACTION_TIER_BASE + t);
                }
            }
            back();
            return;
        }

        if (page == PAGE_FERTILISE)
        {
            for (uint32 item : fertilisers)
                fertiliseLine(item);
            back();
            return;
        }

        if (page == PAGE_SPRINKLER)
        {
            for (uint32 item : sprinklers)
                sprinklerLine(item);
            back();
            return;
        }

        // Main page: one line per action; an action with a single choice acts straight away
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Inspect this plot", plotId, ACTION_INSPECT);

        if (!seeds.empty())
        {
            // The seed this player planted last, first
            Herb const* last = nullptr;
            auto lastSeed = _lastSeed.find(player->GetGUID());
            if (lastSeed != _lastSeed.end())
                if (Herb const* herb = GetHerbBySeed(lastSeed->second))
                    if (std::find(seeds.begin(), seeds.end(), herb) != seeds.end())
                        last = herb;

            if (last)
                seedLine(*last, "Plant again");

            if (seeds.size() == 1 && !last)
                seedLine(*seeds.front(), "Plant this bed");
            else if (seeds.size() > 1)
                AddGossipItemFor(player, GOSSIP_ICON_TALK, "Plant this bed...", plotId, ACTION_PAGE_PLANT);
        }

        if (fertilisers.size() == 1)
            fertiliseLine(fertilisers.front());
        else if (fertilisers.size() > 1)
            AddGossipItemFor(player, GOSSIP_ICON_TALK, "Fertilise this bed...", plotId, ACTION_PAGE_FERTILISE);

        if (sprinklers.size() == 1)
            sprinklerLine(sprinklers.front());
        else if (sprinklers.size() > 1)
            AddGossipItemFor(player, GOSSIP_ICON_TALK, "Install a sprinkler...", plotId, ACTION_PAGE_SPRINKLER);

        if (HasPermission(player, PERM_TEND))
        {
            if (CountNeedWater(garden, bed, now))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Water this bed", plotId, ACTION_WATER_BED);
            if (CountNeedWater(garden, 0, now))
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Water the entire garden", plotId, ACTION_WATER_GARDEN);
        }

        SendGossipMenuFor(player, NPC_TEXT_PLOT, go->GetGUID());
    }

    bool Manager::PlotGossipSelect(Player* player, GameObject* go, uint32 sender, uint32 action)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto obj = _objects.find(go->GetGUID());
        Garden* garden = obj != _objects.end() && player->GetGuildId() == obj->second.first ? GetGarden(obj->second.first) : nullptr;
        auto tmpl = _plotTemplates.find(sender);
        if (!garden || tmpl == _plotTemplates.end())
        {
            CloseGossipMenuFor(player);
            return true;
        }

        // Moving between the menu's pages keeps it open
        int32 page = PAGE_MAIN - 1;
        if (action == ACTION_BACK)
            page = PAGE_MAIN;
        else if (action == ACTION_PAGE_PLANT)
            page = PAGE_PLANT;
        else if (action == ACTION_PAGE_FERTILISE)
            page = PAGE_FERTILISE;
        else if (action == ACTION_PAGE_SPRINKLER)
            page = PAGE_SPRINKLER;
        else if (action >= ACTION_TIER_BASE && action < ACTION_TIER_BASE + 7)
            page = int32(action - ACTION_TIER_BASE);
        if (page >= PAGE_MAIN)
        {
            SendPlotMenu(player, go, *garden, sender, page);
            return true;
        }

        CloseGossipMenuFor(player);

        uint8 bed = tmpl->second.bed;

        if (action == ACTION_INSPECT)
        {
            SendInspect(player, *garden, sender);
            return true;
        }

        if (action >= ACTION_SPRINKLER_BASE && action < ACTION_SPRINKLER_BASE + 4)
        {
            _pendingSprinkler[player->GetGUID()] = { bed, SPRINKLERS[action - ACTION_SPRINKLER_BASE].item };
            player->CastSpell(player, SPELL_SPRINKLER, false);
            return true;
        }

        if (action >= ACTION_FERTILISE_BASE && action < ACTION_FERTILISE_BASE + 4)
        {
            _pendingFertilise[player->GetGUID()] = { bed, ITEM_COMPOST + (action - ACTION_FERTILISE_BASE) };
            player->CastSpell(player, SPELL_FERTILISE, false);
            return true;
        }

        if (action == ACTION_WATER_BED || action == ACTION_WATER_GARDEN)
        {
            _pendingBed[player->GetGUID()] = action == ACTION_WATER_BED ? bed : 0;
            player->CastSpell(player, action == ACTION_WATER_BED ? SPELL_WATER_BED : SPELL_WATER_GARDEN, false);
            return true;
        }

        if (action >= ACTION_PLANT_BASE && action < ACTION_PLANT_BASE + _herbs.size())
        {
            // Planting is a short cast (kneeling); the seeds go in when it finishes
            _pendingPlant[player->GetGUID()] = { bed, action - ACTION_PLANT_BASE };
            player->CastSpell(player, SPELL_PLANT, false);
            return true;
        }

        return true;
    }

    bool Manager::CanPlant(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingPlant.find(player->GetGUID());
        if (pending == _pendingPlant.end())
            return false;

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
        {
            Tell(player, "You can only plant in your guild's garden, at your guild house.");
            return false;
        }

        if (!HasPermission(player, PERM_PLANT))
        {
            Tell(player, "Your guild rank can't plant in the garden.");
            return false;
        }

        uint8 bed = uint8(pending->second.first);
        Herb const& herb = _herbs[pending->second.second];
        if (herb.bedType != GetBedType(bed))
        {
            Tell(player, Acore::StringFormat("{} doesn't grow in this bed.", herb.name));
            return false;
        }

        if (!HasExpansion(player, herb.expansion))
        {
            Tell(player, "You don't know how to tend this plant yet.");
            return false;
        }

        if (player->GetSkillValue(SKILL_HERBALISM) < herb.reqSkill)
        {
            Tell(player, Acore::StringFormat("You need {} Herbalism to grow {}.", herb.reqSkill, herb.name));
            return false;
        }

        if (!CountOwned(player, herb.seed))
        {
            Tell(player, Acore::StringFormat("You have no {} Seeds.", herb.name));
            return false;
        }

        if (!CountEmpty(*garden, bed))
        {
            Tell(player, "This bed is already planted.");
            return false;
        }

        return true;
    }

    void Manager::Plant(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingPlant.find(player->GetGUID());
        if (pending == _pendingPlant.end())
            return;

        uint8 bed = uint8(pending->second.first);
        Herb const& herb = _herbs[pending->second.second];
        _pendingPlant.erase(pending);

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
            return;

        uint32 now = GameTime::GetGameTime().count();
        uint32 planted = 0;
        for (auto const& [plotId, plot] : _plotTemplates)
        {
            if (plot.bed != bed || garden->plots.count(plotId))
                continue;
            if (!TakeOwned(player, herb.seed, 1))
                break;

            PlotState state;
            state.seed = herb.seed;
            state.updatedAt = now;
            if (GetBedType(bed) == BED_POND)
                state.waterUntil = ALWAYS_WET;
            else if (BedSprinkler const* sprinkler = GetSprinkler(*garden, bed, now))
                state.waterUntil = sprinkler->until;
            garden->plots[plotId] = state;
            SavePlot(garden->guildId, plotId, state);
            ++planted;

            // The dry mound's despawn animation is a sprout springing up: replace the mound with
            // that animation (a fresh one appears in its place), and show the seedling as it ends
            garden->sproutAt[plotId] = GameTime::GetGameTimeMS().count() + _sproutDelayMs;
            auto spawn = garden->spawns.find(plotId);
            if (spawn != garden->spawns.end() && spawn->second.mound)
            {
                if (GameObject* mound = player->GetMap()->GetGameObject(spawn->second.mound))
                {
                    _objects.erase(mound->GetGUID());
                    mound->SetRespawnTime(0);
                    mound->Delete();
                }
                spawn->second.mound.Clear();
                spawn->second.moundEntry = 0;
            }
        }

        if (planted)
        {
            _lastSeed[player->GetGUID()] = herb.seed;
            Tell(player, Acore::StringFormat("You plant {} {} Seed{}.", planted, herb.name, planted > 1 ? "s" : ""));
            garden->dirty = true;
        }
    }

    void Manager::SendInspect(Player* player, Garden& garden, uint32 plotId)
    {
        // GMs see the bed and plot number, for .garden plot
        auto tmpl = _plotTemplates.find(plotId);
        std::string prefix = player->GetSession()->GetSecurity() >= SEC_GAMEMASTER && tmpl != _plotTemplates.end()
            ? Acore::StringFormat("Bed {}, plot {}: ", tmpl->second.bed, plotId) : "";

        uint32 now = GameTime::GetGameTime().count();

        // The bed's sprinkler, if one is running
        std::string sprinklerText;
        if (BedSprinkler const* sprinkler = tmpl != _plotTemplates.end() ? GetSprinkler(garden, tmpl->second.bed, now) : nullptr)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(sprinkler->item);
            sprinklerText = Acore::StringFormat(" {} running for {}.", proto ? proto->Name1 : "Sprinkler", FormatTime(sprinkler->until - now));
        }

        auto itr = garden.plots.find(plotId);
        if (itr == garden.plots.end())
        {
            Tell(player, prefix + "This plot is empty." + sprinklerText);
            return;
        }

        PlotState& state = itr->second;
        Advance(state, now);

        Herb const* herb = GetHerbBySeed(state.seed);
        Stage stage = GetStage(state);
        double total = GrowSeconds(*herb);
        uint32 percent = uint32(std::floor(state.progress * 100.0 / total));

        std::string text = Acore::StringFormat("{}: {}% grown ({}).", herb->name, std::min<uint32>(percent, 100), STAGE_NAMES[stage]);
        if (state.fertiliser)
            text += state.fertiliser == FERTILISER_MULCH ? " Mulched." : " Composted.";

        if (stage != STAGE_MATURE)
        {
            double left = NextStageAt(state) - state.progress;

            // Real time left, counting the water still in the soil
            double wetLeft = state.waterUntil > now ? double(state.waterUntil - now) : 0.0;
            double seconds = left <= wetLeft * _waterSpeed ? left / _waterSpeed : wetLeft + (left - wetLeft * _waterSpeed);
            text += Acore::StringFormat(" {} in {}.", NEXT_STAGE_NAMES[stage], FormatTime(uint32(std::ceil(seconds))));

            if (state.waterUntil == ALWAYS_WET)
                text += " The pond keeps it watered.";
            else if (state.waterUntil > now)
                text += Acore::StringFormat(" Watered for {}.", FormatTime(state.waterUntil - now));
            else
                text += " Needs water.";
        }

        Tell(player, prefix + text + sprinklerText);
    }

    bool Manager::BarrelGossipHello(Player* player, GameObject* go)
    {
        ClearGossipMenuFor(player);
        if (Item* can = FindTool(player, ITEM_WATERING_CAN))
        {
            if (uint32(std::max<int32>(0, can->GetSpellCharges(0))) < _canCharges)
                AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Refill your Guild Watering Can", 0, ACTION_REFILL);
        }
        SendGossipMenuFor(player, NPC_TEXT_BARREL, go->GetGUID());
        return true;
    }

    bool Manager::BarrelGossipSelect(Player* player, GameObject* /*go*/, uint32 action)
    {
        CloseGossipMenuFor(player);
        if (action == ACTION_REFILL)
            player->CastSpell(player, SPELL_REFILL_CAN, false);
        return true;
    }

    bool Manager::CropGossipHello(Player* player, GameObject* go)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto obj = _objects.find(go->GetGUID());
        if (obj == _objects.end())
            return true;

        if (player->GetGuildId() != obj->second.first)
        {
            Tell(player, "This garden belongs to another guild.");
            return true;
        }

        if (!HasPermission(player, PERM_HARVEST))
        {
            Tell(player, "Your guild rank can't harvest the garden.");
            return true;
        }

        Garden* garden = GetGarden(obj->second.first);
        auto plot = garden ? garden->plots.find(obj->second.second) : decltype(garden->plots.end()){};
        Herb const* herb = garden && plot != garden->plots.end() ? GetHerbBySeed(plot->second.seed) : nullptr;
        if (herb && !HasExpansion(player, herb->expansion))
        {
            Tell(player, "You don't know how to tend this plant yet.");
            return true;
        }

        return false; // gather as normal
    }

    // ---------------------------------------------------------------------
    // Loot
    // ---------------------------------------------------------------------

    void Manager::OnLootStateChanged(GameObject* go, uint32 state, Unit* unit)
    {
        if (!_enabled || go->GetGoType() != GAMEOBJECT_TYPE_CHEST)
            return;

        if (state != GO_ACTIVATED && state != GO_JUST_DEACTIVATED)
            return;

        std::lock_guard<std::recursive_mutex> guard(_lock);

        bool crop = IsGardenCrop(go->GetEntry());

        if (state == GO_ACTIVATED)
        {
            Player* player = unit ? unit->ToPlayer() : nullptr;
            if (!player)
                return;

            // Only once per loot generation (a partly looted node is set active again on release)
            uint32 generated = go->GetLootGenerationTime();
            auto handled = _lootGenerated.find(go->GetGUID());
            if (handled != _lootGenerated.end() && handled->second == generated)
                return;
            _lootGenerated[go->GetGUID()] = generated;

            if (crop)
            {
                auto obj = _objects.find(go->GetGUID());
                Garden* garden = obj != _objects.end() ? GetGarden(obj->second.first) : nullptr;
                auto plot = garden ? garden->plots.find(obj->second.second) : decltype(garden->plots.end()){};
                if (!garden || plot == garden->plots.end())
                    return;

                PlotState const& ps = plot->second;
                Herb const* herb = GetHerbBySeed(ps.seed);
                if (!herb)
                    return;

                auto add = [go](uint32 item, uint8 min, uint8 max)
                {
                    go->loot.AddItem(LootStoreItem(item, 0, 100.0f, false, LOOT_MODE_DEFAULT, 0, min, max));
                };

                // A Lotus still gives the crop's own herbs
                if (ps.mutation == MUTATION_LOTUS)
                    add(herb->herb, 2, 4);

                // Fertiliser: Compost +50% yield, Mulch +100%. Added to the crop's own stack, so a
                // gathering companion (mod-companion-auras) gives its bonus once per harvest.
                if (ps.fertiliser)
                {
                    uint32 extra = ps.fertiliser == FERTILISER_MULCH ? urand(2, 4) : urand(1, 2);
                    bool stacked = false;
                    for (LootItem& item : go->loot.items)
                        if (item.itemid == herb->herb)
                        {
                            item.count += extra;
                            stacked = true;
                            break;
                        }
                    if (!stacked)
                        add(herb->herb, uint8(extra), uint8(extra));
                }

                float seedChance = ps.fertiliser == FERTILISER_MULCH ? _seedChanceMulch : ps.fertiliser == FERTILISER_COMPOST ? _seedChanceCompost : _seedChanceHarvest;

                // The best Pruning Shears the harvester carries
                for (ShearsInfo const& shears : SHEARS)
                    if (FindTool(player, shears.item))
                    {
                        seedChance += shears.bonus;
                        break;
                    }
                if (roll_chance_f(seedChance))
                    add(herb->seed, 1, 1);
                if (roll_chance_f(_sapChance))
                    add(ITEM_GARDEN_SAP, 1, 1);

                // A very rare pet the harvester doesn't know yet, by the kind of bed. Pond and
                // shaded beds have two plots each, so they roll at their own chance.
                uint8 bedType = GetBedType(_plotTemplates[obj->second.second].bed);
                uint32 petOneIn = bedType == BED_POND || bedType == BED_SHADED ? _petOneInPondShaded : _petOneIn;
                if (petOneIn && urand(1, petOneIn) == 1)
                {
                    static std::array<std::pair<uint32, uint32>, 5> const normalPets = { { { 33154, 42609 }, { 44810, 61773 }, { 44794, 61725 }, { 44965, 62491 }, { 44984, 62562 } } };
                    static std::array<std::pair<uint32, uint32>, 2> const pondPets = { { { 11026, 10704 }, { 11027, 10703 } } };
                    static std::array<std::pair<uint32, uint32>, 2> const shadedPets = { { { 29960, 36034 }, { 34478, 45082 } } };

                    std::vector<uint32> pets;
                    auto collect = [&](auto const& list)
                    {
                        for (auto const& [item, spell] : list)
                            if (!player->HasSpell(spell) && !player->HasItemCount(item, 1, true))
                                pets.push_back(item);
                    };
                    switch (bedType)
                    {
                        case BED_POND:   collect(pondPets); break;
                        case BED_SHADED: collect(shadedPets); break;
                        default:         collect(normalPets); break;
                    }
                    if (!pets.empty())
                        add(pets[urand(0, pets.size() - 1)], 1, 1);
                }
                return;
            }

            if (!IsHerbNode(go))
                return;

            for (LootItem const& item : go->loot.items)
            {
                auto herb = _herbByItem.find(item.itemid);
                if (herb == _herbByItem.end())
                    continue;

                if (roll_chance_f(_seedChanceWorld))
                    go->loot.AddItem(LootStoreItem(_herbs[herb->second].seed, 0, 100.0f, false, LOOT_MODE_DEFAULT, 0, 1, 1));
                break;
            }
            return;
        }

        // Fully looted: a garden crop is harvested
        _lootGenerated.erase(go->GetGUID());
        if (!crop)
            return;

        auto obj = _objects.find(go->GetGUID());
        if (obj == _objects.end())
            return;

        uint32 guildId = obj->second.first;
        uint32 plotId = obj->second.second;
        _objects.erase(obj);

        if (Garden* garden = GetGarden(guildId))
        {
            garden->plots.erase(plotId);
            DeletePlot(guildId, plotId);

            auto spawn = garden->spawns.find(plotId);
            if (spawn != garden->spawns.end() && spawn->second.crop == go->GetGUID())
            {
                spawn->second.crop.Clear();
                spawn->second.cropEntry = 0;
            }
            garden->dirty = true;
        }

        go->SetRespawnTime(0);
        go->Delete();
    }

    // ---------------------------------------------------------------------
    // Watering
    // ---------------------------------------------------------------------

    bool Manager::CanWater(Player* player, uint32 spellId, bool fromItem)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
        {
            Tell(player, "You can only water your guild's garden, at your guild house.");
            return false;
        }

        if (!HasPermission(player, PERM_TEND))
        {
            Tell(player, "Your guild rank can't tend the garden.");
            return false;
        }

        uint8 bed = 0;
        if (spellId == SPELL_WATER_BED)
        {
            auto itr = _pendingBed.find(player->GetGUID());
            if (itr == _pendingBed.end())
                return false;
            bed = itr->second;
        }

        if (!CountNeedWater(*garden, bed, GameTime::GetGameTime().count()))
        {
            Tell(player, "Nothing here needs water right now.");
            return false;
        }

        if (!WaterAvailable(player, fromItem))
        {
            Tell(player, "You have no water. Refill your Guild Watering Can at the rain barrel, or carry Refreshing Spring Water.");
            return false;
        }

        return true;
    }

    void Manager::Water(Player* player, uint32 spellId, bool fromItem)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
            return;

        uint8 bed = 0;
        if (spellId == SPELL_WATER_BED)
        {
            auto itr = _pendingBed.find(player->GetGUID());
            if (itr == _pendingBed.end())
                return;
            bed = itr->second;
        }
        _pendingBed.erase(player->GetGUID());

        uint32 now = GameTime::GetGameTime().count();

        bool canSlotted = false;
        Item* can = FindTool(player, ITEM_WATERING_CAN, &canSlotted);
        uint32 canWater = can ? uint32(std::max<int32>(0, can->GetSpellCharges(0))) : 0;
        uint32 springWater = player->GetItemCount(ITEM_SPRING_WATER);

        uint32 fromCan = 0;
        uint32 fromSpring = 0;
        for (auto& [plotId, state] : garden->plots)
        {
            auto tmpl = _plotTemplates.find(plotId);
            if (tmpl == _plotTemplates.end() || !garden->beds.count(tmpl->second.bed))
                continue;
            if (bed && tmpl->second.bed != bed)
                continue;

            Advance(state, now);
            if (GetStage(state) == STAGE_MATURE || state.waterUntil > now)
                continue;

            if (fromCan < canWater)
                ++fromCan;
            else if (fromSpring < springWater)
                ++fromSpring;
            else
                break;

            // Watered until the plant reaches its next stage
            state.waterUntil = now + uint32(std::ceil((NextStageAt(state) - state.progress) / _waterSpeed)) + 1;
            state.waterings = std::min<uint8>(state.waterings + 1, 3);
            SavePlot(garden->guildId, plotId, state);

            // Splash on the dry mound (one the client already knows), then it turns wet
            auto spawn = garden->spawns.find(plotId);
            if (spawn != garden->spawns.end())
                if (GameObject* mound = player->GetMap()->GetGameObject(spawn->second.mound))
                    Splash(mound);
            garden->wetAt[plotId] = GameTime::GetGameTimeMS().count() + _wetDelayMs;
        }

        // A cast from the can itself also has the core take one charge afterwards
        if (can)
        {
            int32 charges = int32(canWater - fromCan) + (fromItem && !canSlotted ? 1 : 0);
            can->SetSpellCharges(0, charges);
            SaveTool(player, can, canSlotted);
        }

        if (fromSpring)
            player->DestroyItemCount(ITEM_SPRING_WATER, fromSpring, true);

        uint32 watered = fromCan + fromSpring;
        if (watered)
        {
            Tell(player, Acore::StringFormat("You water {} plot{}.", watered, watered > 1 ? "s" : ""));
            garden->dirty = true;
        }
        else
            Tell(player, "Nothing was watered.");
    }

    bool Manager::CanRefill(Player* player)
    {
        Item* can = FindTool(player, ITEM_WATERING_CAN);
        if (!can)
        {
            Tell(player, "You need a Guild Watering Can. The Guild Botanist sells them.");
            return false;
        }

        if (uint32(std::max<int32>(0, can->GetSpellCharges(0))) >= _canCharges)
        {
            Tell(player, "Your Guild Watering Can is already full.");
            return false;
        }

        return true;
    }

    void Manager::Refill(Player* player)
    {
        bool slotted = false;
        if (Item* can = FindTool(player, ITEM_WATERING_CAN, &slotted))
        {
            can->SetSpellCharges(0, int32(_canCharges));
            SaveTool(player, can, slotted);
            Tell(player, "You refill your Guild Watering Can.");
        }
    }

    // ---------------------------------------------------------------------
    // GM commands
    // ---------------------------------------------------------------------

    bool Manager::GrowAll(Player* player, bool full)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        Garden* garden = player->GetGuildId() ? GetGarden(player->GetGuildId()) : nullptr;
        if (!garden)
            return false;

        uint32 now = GameTime::GetGameTime().count();
        for (auto& [plotId, state] : garden->plots)
        {
            Herb const* herb = GetHerbBySeed(state.seed);
            if (!herb)
                continue;

            Advance(state, now);
            double total = GrowSeconds(*herb);
            state.progress = full ? total : std::max(state.progress, NextStageAt(state));
            state.updatedAt = now;
            state.waterUntil = std::min(state.waterUntil, now); // water lasts until the next stage
            SavePlot(garden->guildId, plotId, state);
        }

        garden->dirty = true;
        return true;
    }

    bool Manager::SetBed(Player* player, uint8 bed, bool owned)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        if (bed < BED_FIRST || bed > BED_LAST || !player->GetGuildId())
            return false;

        uint32 phase = 0;
        if (!GetHouse(player->GetGuildId(), phase))
            return false;

        Garden* garden = LoadGarden(player->GetGuildId(), phase);
        if (owned)
        {
            garden->beds.insert(bed);
            CharacterDatabase.Execute("INSERT IGNORE INTO `guild_garden_bed` (`guild`, `bed`) VALUES ({}, {})", garden->guildId, bed);
        }
        else
        {
            garden->beds.erase(bed);
            garden->sprinklers.erase(bed);
            CharacterDatabase.Execute("DELETE FROM `guild_garden_bed` WHERE `guild` = {} AND `bed` = {}", garden->guildId, bed);
        }

        garden->dirty = true;
        return true;
    }

    bool Manager::MovePlot(Player* player, uint32 plotId)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto itr = _plotTemplates.find(plotId);
        if (itr == _plotTemplates.end())
            return false;

        PlotTemplate& plot = itr->second;
        plot.x = player->GetPositionX();
        plot.y = player->GetPositionY();
        plot.z = player->GetPositionZ();
        plot.o = player->GetOrientation();

        WorldDatabase.Execute("UPDATE `guild_garden_plot_position` SET `x` = {}, `y` = {}, `z` = {}, `o` = {} WHERE `id` = {}", plot.x, plot.y, plot.z, plot.o, plotId);

        // Respawn this plot everywhere
        for (auto& [guildId, garden] : _gardens)
        {
            auto spawn = garden.spawns.find(plotId);
            if (spawn != garden.spawns.end())
            {
                spawn->second.moundEntry = uint32(-1);
                spawn->second.cropEntry = uint32(-1);
            }
            garden.dirty = true;
        }
        return true;
    }

    // ---------------------------------------------------------------------
    // Fertiliser and mutations
    // ---------------------------------------------------------------------

    bool Manager::IsGardenCrop(uint32 entry) const
    {
        return _herbByMature.count(entry) || (entry >= GO_LOTUS_FIRST && entry < GO_LOTUS_FIRST + 3);
    }

    uint32 Manager::FertiliserFits(uint32 item, Herb const& herb) const
    {
        if (item == ITEM_COMPOST)
            return FERTILISER_COMPOST;
        // A Mulch's tier must match or exceed the crop's expansion
        if (item >= ITEM_MULCH_FIRST && item < ITEM_MULCH_FIRST + 3 && item - ITEM_MULCH_FIRST >= herb.expansion)
            return FERTILISER_MULCH;
        return 0;
    }

    uint32 Manager::CountFertilisable(Garden& garden, uint8 bed, uint32 item, uint32 now)
    {
        uint32 count = 0;
        for (auto& [plotId, state] : garden.plots)
        {
            auto tmpl = _plotTemplates.find(plotId);
            if (tmpl == _plotTemplates.end() || tmpl->second.bed != bed || state.fertiliser)
                continue;

            Herb const* herb = GetHerbBySeed(state.seed);
            Advance(state, now);
            Stage stage = GetStage(state);
            if (herb && (stage == STAGE_SPROUT || stage == STAGE_YOUNG) && FertiliserFits(item, *herb))
                ++count;
        }
        return count;
    }

    bool Manager::CanFertilise(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingFertilise.find(player->GetGUID());
        if (pending == _pendingFertilise.end())
            return false;

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
        {
            Tell(player, "You can only fertilise your guild's garden, at your guild house.");
            return false;
        }

        if (!HasPermission(player, PERM_TEND))
        {
            Tell(player, "Your guild rank can't tend the garden.");
            return false;
        }

        if (!CountOwned(player, pending->second.second))
        {
            Tell(player, "You have none of that fertiliser left.");
            return false;
        }

        if (!CountFertilisable(*garden, uint8(pending->second.first), pending->second.second, GameTime::GetGameTime().count()))
        {
            Tell(player, "Nothing in this bed can take that fertiliser.");
            return false;
        }
        return true;
    }

    void Manager::Fertilise(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingFertilise.find(player->GetGUID());
        if (pending == _pendingFertilise.end())
            return;

        uint8 bed = uint8(pending->second.first);
        uint32 item = pending->second.second;
        _pendingFertilise.erase(pending);

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
            return;

        uint32 now = GameTime::GetGameTime().count();
        uint32 done = 0;
        for (auto& [plotId, state] : garden->plots)
        {
            auto tmpl = _plotTemplates.find(plotId);
            if (tmpl == _plotTemplates.end() || tmpl->second.bed != bed || state.fertiliser)
                continue;

            Herb const* herb = GetHerbBySeed(state.seed);
            Advance(state, now);
            Stage stage = GetStage(state);
            uint32 type = herb && (stage == STAGE_SPROUT || stage == STAGE_YOUNG) ? FertiliserFits(item, *herb) : 0;
            if (!type || !TakeOwned(player, item, 1))
                continue;

            state.fertiliser = uint8(type);
            SavePlot(garden->guildId, plotId, state);
            ++done;

            auto spawn = garden->spawns.find(plotId);
            if (_fertiliseKit && spawn != garden->spawns.end())
                if (GameObject* mound = player->GetMap()->GetGameObject(spawn->second.mound))
                    PlayKit(mound, _fertiliseKit);
        }

        if (done)
            Tell(player, Acore::StringFormat("You fertilise {} plot{}.", done, done > 1 ? "s" : ""));
    }

    void Manager::RollMutation(Garden& garden, uint32 plotId, PlotState& state, Map* map)
    {
        Herb const* herb = GetHerbBySeed(state.seed);

        // Only top classic, Outland and Northrend crops can mutate
        float chance = 0.0f;
        if (herb && herb->tier >= 4)
        {
            // A crop that matures under a running sprinkler counts as watered at every stage
            uint8 waterings = state.waterings;
            for (auto const& [plot, tmpl] : _plotTemplates)
                if (plot == plotId && GetSprinkler(garden, tmpl.bed, GameTime::GetGameTime().count()))
                    waterings = 3;
            chance = _lotusBase + (state.fertiliser == FERTILISER_MULCH ? _lotusMulch : 0.0f) + std::min<uint8>(waterings, 3) * _lotusPerWatering;
        }

        state.mutation = chance > 0.0f && roll_chance_f(chance) ? MUTATION_LOTUS : MUTATION_NONE;
        SavePlot(garden.guildId, plotId, state);

        if (state.mutation != MUTATION_LOTUS)
            return;

        static char const* const lotusNames[3] = { "Black Lotus", "Fel Lotus", "Frost Lotus" };
        std::string text = Acore::StringFormat("|cff40ff40[Guild]|r A {} has bloomed in the guild garden!", lotusNames[herb->tier - 4]);
        if (Guild* guild = sGuildMgr->GetGuildById(garden.guildId))
        {
            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_SYSTEM, LANG_UNIVERSAL, nullptr, nullptr, text);
            guild->BroadcastPacket(&data);
        }

        auto spawn = garden.spawns.find(plotId);
        if (_lotusKit && spawn != garden.spawns.end())
            if (GameObject* mound = map->GetGameObject(spawn->second.mound))
                PlayKit(mound, _lotusKit);
    }

    // ---------------------------------------------------------------------
    // Splicing
    // ---------------------------------------------------------------------

    bool Manager::CanSplice(Player* player, uint32 spellId)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto itr = _spliceBySpell.find(spellId);
        if (itr == _spliceBySpell.end())
            return true;

        Herb const* herb = GetHerbBySeed(_splices[itr->second].seed);
        if (herb && !HasExpansion(player, herb->expansion))
        {
            Tell(player, "You don't know how to tend this plant yet.");
            return false;
        }
        return true;
    }

    void Manager::Spliced(Player* player, uint32 spellId)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto itr = _spliceBySpell.find(spellId);
        if (itr == _spliceBySpell.end())
            return;

        // The Grafting Knife may save the Garden Sap; mod-retail-professions reports it as it does
        // Resourcefulness, in its window and proc log
        if (FindTool(player, ITEM_GRAFTING_KNIFE) && roll_chance_f(_knifeChance) && player->AddItem(ITEM_GARDEN_SAP, 1))
        {
#if __has_include("RetailProfessionsApi.h")
            RetailProfessionsApi::ReportRefund(player, spellId, ITEM_GARDEN_SAP, 1);
#else
            Tell(player, "Your Grafting Knife saves the Garden Sap.");
#endif
        }

        // Discovery: the recipes one and two steps on, if the player doesn't know them and has
        // reached their expansion
        std::vector<std::pair<uint32, float>> candidates;
        for (uint32 ahead = 1; ahead <= 2; ++ahead)
        {
            size_t next = itr->second + ahead;
            if (next >= _splices.size())
                break;

            Splice const& splice = _splices[next];
            Herb const* herb = GetHerbBySeed(splice.seed);
            if (player->HasSpell(splice.spell) || !herb || !HasExpansion(player, herb->expansion))
                continue;
            candidates.push_back({ splice.spell, ahead == 1 ? _discoverNext : _discoverAfter });
        }

        if (candidates.empty())
            return;

        auto misses = _misses.find(player->GetGUID());
        if (misses == _misses.end())
        {
            uint32 stored = 0;
            if (QueryResult result = CharacterDatabase.Query("SELECT `misses` FROM `guild_garden_discovery` WHERE `guid` = {}", player->GetGUID().GetCounter()))
                stored = result->Fetch()[0].Get<uint32>();
            misses = _misses.emplace(player->GetGUID(), stored).first;
        }

        uint32 discovered = 0;
        for (auto const& [spell, chance] : candidates)
            if (roll_chance_f(chance))
            {
                discovered = spell;
                break;
            }

        // Bad-luck protection
        if (!discovered && _discoverGuarantee && misses->second >= _discoverGuarantee)
            discovered = candidates.front().first;

        misses->second = discovered ? 0 : misses->second + 1;
        CharacterDatabase.Execute("REPLACE INTO `guild_garden_discovery` (`guid`, `misses`) VALUES ({}, {})", player->GetGUID().GetCounter(), misses->second);

        if (discovered)
        {
            player->learnSpell(discovered);
            if (SpellInfo const* info = sSpellMgr->GetSpellInfo(discovered))
                Tell(player, Acore::StringFormat("You have discovered a new splicing recipe: {}!", info->SpellName[0]));
        }
    }

    void Manager::PlayKit(GameObject* go, uint32 kit) const
    {
        // Objects don't play visual kits sent to them: play it on an invisible helper standing there,
        // once the client has had a moment to learn about the helper
        TempSummon* helper = go->GetMap()->SummonCreature(NPC_VISUAL_HELPER, go->GetPosition(), nullptr, 4000);
        if (!helper)
            return;

        helper->SetPhaseMask(go->GetPhaseMask(), true);
        helper->m_Events.AddEventAtOffset([helper, kit]() { helper->SendPlaySpellVisual(kit); }, 500ms);
    }

    void Manager::Splash(GameObject* mound) const
    {
        if (_waterKit)
            PlayKit(mound, _waterKit);
    }

    bool Manager::PlayKitNearest(Player* player, uint32 kit)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        Garden* garden = player->GetGuildId() ? GetGarden(player->GetGuildId()) : nullptr;
        if (!garden)
            return false;

        GameObject* nearest = nullptr;
        for (auto& [plotId, spawn] : garden->spawns)
            if (GameObject* mound = spawn.mound ? player->GetMap()->GetGameObject(spawn.mound) : nullptr)
                if (!nearest || player->GetDistance(mound) < player->GetDistance(nearest))
                    nearest = mound;

        if (!nearest)
            return false;

        PlayKit(nearest, kit);
        return true;
    }

    bool Manager::ResetBeds(Player* player, uint8 bed)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        Garden* garden = player->GetGuildId() ? GetGarden(player->GetGuildId()) : nullptr;
        if (!garden)
            return false;

        for (auto itr = garden->plots.begin(); itr != garden->plots.end();)
        {
            auto tmpl = _plotTemplates.find(itr->first);
            if (bed && (tmpl == _plotTemplates.end() || tmpl->second.bed != bed))
            {
                ++itr;
                continue;
            }

            DeletePlot(garden->guildId, itr->first);
            garden->sproutAt.erase(itr->first);
            garden->wetAt.erase(itr->first);
            itr = garden->plots.erase(itr);
        }

        garden->dirty = true;
        return true;
    }

    bool Manager::MoveSpawn(Player* player, uint32 entry)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        SpawnTemplate& spawn = _spawnTemplates[entry];
        spawn.x = player->GetPositionX();
        spawn.y = player->GetPositionY();
        spawn.z = player->GetPositionZ();
        spawn.o = player->GetOrientation();
        spawn.set = true;

        WorldDatabase.Execute("REPLACE INTO `guild_garden_spawn` (`entry`, `x`, `y`, `z`, `o`) VALUES ({}, {}, {}, {}, {})", entry, spawn.x, spawn.y, spawn.z, spawn.o);

        for (auto& [guildId, garden] : _gardens)
        {
            garden.respawnExtras = true;
            garden.dirty = true;
        }
        return true;
    }

    // ---------------------------------------------------------------------
    // Sprinklers
    // ---------------------------------------------------------------------

    BedSprinkler const* Manager::GetSprinkler(Garden const& garden, uint8 bed, uint32 now) const
    {
        auto itr = garden.sprinklers.find(bed);
        if (itr == garden.sprinklers.end() || itr->second.until <= now || !garden.beds.count(bed))
            return nullptr;
        return &itr->second;
    }

    void Manager::RemoveSprinkler(Garden& garden, Map* map, uint8 bed)
    {
        auto itr = garden.sprinklerParts.find(bed);
        if (itr == garden.sprinklerParts.end())
            return;

        for (ObjectGuid& guid : itr->second)
            RemoveObject(map, guid);
        garden.sprinklerParts.erase(itr);
    }

    void Manager::RefreshSprinklers(Garden& garden, Map* map, uint32 now)
    {
        // Parts of a sprinkler that has stopped, or all of them after .garden sprinkler reload
        std::vector<uint8> stale;
        for (auto const& [bed, parts] : garden.sprinklerParts)
            if (garden.respawnSprinklers || !GetSprinkler(garden, bed, now))
                stale.push_back(bed);
        for (uint8 bed : stale)
            RemoveSprinkler(garden, map, bed);
        garden.respawnSprinklers = false;

        for (auto const& [bed, sprinkler] : garden.sprinklers)
        {
            if (!GetSprinkler(garden, bed, now))
                continue;

            std::vector<ObjectGuid>& parts = garden.sprinklerParts[bed];
            bool complete = parts.size() == _sprinklerParts.size();
            for (ObjectGuid const& guid : parts)
                if (!guid || !map->GetGameObject(guid))
                    complete = false;
            if (complete)
                continue;

            for (ObjectGuid& guid : parts)
                RemoveObject(map, guid);
            parts.clear();

            // The bed's first plot, and the direction along the bed towards its second
            PlotTemplate const* first = nullptr;
            PlotTemplate const* second = nullptr;
            for (auto const& [plotId, tmpl] : _plotTemplates)
                if (tmpl.bed == bed)
                {
                    if (!first)
                        first = &tmpl;
                    else
                    {
                        second = &tmpl;
                        break;
                    }
                }
            if (!first)
                continue;

            float dx = second ? second->x - first->x : std::cos(first->o);
            float dy = second ? second->y - first->y : std::sin(first->o);
            float length = std::sqrt(dx * dx + dy * dy);
            if (length < 0.01f)
            {
                dx = std::cos(first->o);
                dy = std::sin(first->o);
                length = 1.0f;
            }
            dx /= length;
            dy /= length;
            float facing = std::atan2(dy, dx);

            float ground = first->z;
            float height = map->GetHeight(garden.phase, first->x, first->y, first->z + 5.0f, true, 15.0f);
            if (height > INVALID_HEIGHT)
                ground = height;

            for (SprinklerPart const& part : _sprinklerParts)
            {
                uint32 entry = part.entry == GO_SPRINKLER_MIST && _subtleMist ? GO_SPRINKLER_MIST_SUBTLE : part.entry;
                // Behind plot 1 is against the bed's direction; right of it is (dy, -dx)
                float x = first->x - dx * part.back + dy * part.side;
                float y = first->y - dy * part.back - dx * part.side;
                float z = ground + part.up;
                float o = Position::NormalizeOrientation(facing + part.yaw);

                ObjectGuid guid;
                if (GameObject* go = SpawnObject(map, entry, garden.phase, x, y, z, o, false, part.pitch, part.roll, part.scale))
                    guid = go->GetGUID();
                parts.push_back(guid);
            }
        }
    }

    bool Manager::CanInstallSprinkler(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingSprinkler.find(player->GetGUID());
        if (pending == _pendingSprinkler.end())
            return false;

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden))
        {
            Tell(player, "You can only install a sprinkler in your guild's garden, at your guild house.");
            return false;
        }

        if (!HasPermission(player, PERM_TEND))
        {
            Tell(player, "Your guild rank can't tend the garden.");
            return false;
        }

        if (!garden->beds.count(uint8(pending->second.first)) || GetBedType(uint8(pending->second.first)) == BED_POND)
            return false;

        if (!CountOwned(player, pending->second.second))
        {
            Tell(player, "You have no sprinkler of that kind left.");
            return false;
        }
        return true;
    }

    void Manager::InstallSprinkler(Player* player)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        auto pending = _pendingSprinkler.find(player->GetGUID());
        if (pending == _pendingSprinkler.end())
            return;

        uint8 bed = uint8(pending->second.first);
        uint32 item = pending->second.second;
        _pendingSprinkler.erase(pending);

        Garden* garden = nullptr;
        if (!IsInGarden(player, garden) || !garden->beds.count(bed) || !CountOwned(player, item))
            return;

        uint32 days = 0;
        for (SprinklerInfo const& info : SPRINKLERS)
            if (info.item == item)
                days = info.days;
        if (!days)
            return;

        if (!TakeOwned(player, item, 1))
            return;

        // A new sprinkler replaces a running one, with its full time
        uint32 now = GameTime::GetGameTime().count();
        uint32 until = now + days * DAY;
        garden->sprinklers[bed] = { until, item };
        CharacterDatabase.Execute("UPDATE `guild_garden_bed` SET `sprinkler_until` = {}, `sprinkler_item` = {} WHERE `guild` = {} AND `bed` = {}", until, item, garden->guildId, bed);

        for (auto& [plotId, state] : garden->plots)
        {
            auto tmpl = _plotTemplates.find(plotId);
            if (tmpl == _plotTemplates.end() || tmpl->second.bed != bed)
                continue;

            Advance(state, now);
            state.waterUntil = until;
            SavePlot(garden->guildId, plotId, state);
        }

        garden->dirty = true;

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item);
        Tell(player, Acore::StringFormat("Your {} will water {} for {}.", proto ? proto->Name1 : "sprinkler", BedName(bed), FormatTime(days * DAY)));
    }

    void Manager::ReloadSprinklers()
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        LoadSprinklerParts();
        for (auto& [guildId, garden] : _gardens)
        {
            garden.respawnSprinklers = true;
            garden.dirty = true;
        }
    }

    // ---------------------------------------------------------------------
    // Botanist: goods and beds
    // ---------------------------------------------------------------------

    std::string Manager::BedName(uint8 bed)
    {
        switch (bed)
        {
            case 6:  return "the pond bed";
            case 7:  return "the shaded bed";
            default: return Acore::StringFormat("bed {}", bed);
        }
    }

    uint32 Manager::GetBedCost(uint8 bed) const
    {
        return bed >= BED_FIRST && bed <= BED_LAST ? _bedCost[bed] * GOLD : 0;
    }

    bool Manager::CanBuyBed(Garden const& garden, uint8 bed) const
    {
        if (bed < BED_FIRST || bed > BED_LAST || garden.beds.count(bed))
            return false;

        // Normal beds in order; the pond needs bed 2 and the shaded bed bed 3
        switch (bed)
        {
            case 1:  return true;
            case 6:  return garden.beds.count(2) > 0;
            case 7:  return garden.beds.count(3) > 0;
            default: return garden.beds.count(bed - 1) > 0;
        }
    }

    bool Manager::BotanistGossipHello(Player* player, Creature* creature)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Let me browse your goods.", 0, BOTANIST_BROWSE);

        uint32 phase = 0;
        if (_enabled && player->GetGuildId() && HasPermission(player, PERM_EXPAND) && GetHouse(player->GetGuildId(), phase))
        {
            Garden* garden = LoadGarden(player->GetGuildId(), phase);
            for (uint8 bed = BED_FIRST; bed <= BED_LAST; ++bed)
                if (CanBuyBed(*garden, bed))
                {
                    std::string name = BedName(bed);
                    AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG,
                        Acore::StringFormat("Buy {} for the guild garden ({} gold)", name, _bedCost[bed]),
                        0, BOTANIST_BUY_BED + bed, Acore::StringFormat("Buy {} for the guild garden?", name), GetBedCost(bed), false);
                }
        }

        SendGossipMenuFor(player, NPC_TEXT_BOTANIST, creature->GetGUID());
        return true;
    }

    bool Manager::BotanistGossipSelect(Player* player, Creature* creature, uint32 action)
    {
        std::lock_guard<std::recursive_mutex> guard(_lock);

        CloseGossipMenuFor(player);

        // The Botanist's list leaves out recipes above the player's progression stage
        if (action == BOTANIST_BROWSE)
        {
            uint32 list = HasExpansion(player, 2) ? VENDOR_NORTHREND : HasExpansion(player, 1) ? VENDOR_OUTLAND : VENDOR_CLASSIC;
            player->GetSession()->SendListInventory(creature->GetGUID(), list);
            return true;
        }

        if (action <= BOTANIST_BUY_BED || action > BOTANIST_BUY_BED + BED_LAST)
            return true;

        uint8 bed = uint8(action - BOTANIST_BUY_BED);
        if (!player->GetGuildId() || !HasPermission(player, PERM_EXPAND))
        {
            Tell(player, "Your guild rank can't buy beds for the garden.");
            return true;
        }

        uint32 phase = 0;
        if (!GetHouse(player->GetGuildId(), phase))
        {
            Tell(player, "Your guild needs a guild house first.");
            return true;
        }

        Garden* garden = LoadGarden(player->GetGuildId(), phase);
        if (!CanBuyBed(*garden, bed))
            return true;

        uint32 cost = GetBedCost(bed);
        if (!player->HasEnoughMoney(cost))
        {
            player->SendBuyError(BUY_ERR_NOT_ENOUGHT_MONEY, creature, 0, 0);
            return true;
        }

        player->ModifyMoney(-int32(cost));
        garden->beds.insert(bed);
        CharacterDatabase.Execute("INSERT IGNORE INTO `guild_garden_bed` (`guild`, `bed`) VALUES ({}, {})", garden->guildId, bed);
        garden->dirty = true;

        Tell(player, Acore::StringFormat("Your guild garden now has {}.", BedName(bed)));
        return true;
    }

    bool Manager::CanLearnRecipe(Player* player, uint32 itemId)
    {
        for (auto const& [item, expansion] : GATED_RECIPES)
            if (item == itemId && !HasExpansion(player, expansion))
            {
                Tell(player, expansion >= 2 ? "You need to reach Northrend before you can learn this." : "You need to reach Outland before you can learn this.");
                return false;
            }
        return true;
    }
}
