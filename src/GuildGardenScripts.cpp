/*
 * mod-guild-garden: herb gardens at mod-guildhouse guild houses.
 */

#include "GuildGarden.h"
#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "GameObject.h"
#include "Guild.h"
#include "GuildScript.h"
#include "Map.h"
#include "Player.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"

using namespace Acore::ChatCommands;

class GuildGardenWorld : public WorldScript
{
public:
    GuildGardenWorld() : WorldScript("GuildGardenWorld") { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        sGuildGarden->LoadConfig();
    }

    void OnStartup() override
    {
        sGuildGarden->LoadData();
    }
};

class GuildGardenMap : public AllMapScript
{
public:
    GuildGardenMap() : AllMapScript("GuildGardenMap") { }

    void OnMapUpdate(Map* map, uint32 diff) override
    {
        if (map->GetId() == GuildGarden::MAP_ID && !map->Instanceable())
            sGuildGarden->Update(map, diff);
    }
};

class GuildGardenPlayer : public PlayerScript
{
public:
    GuildGardenPlayer() : PlayerScript("GuildGardenPlayer") { }

    void OnPlayerLogin(Player* player) override
    {
        if (player->GetZoneId() == GuildGarden::ZONE_ID)
            sGuildGarden->Visit(player);
    }

    void OnPlayerUpdateZone(Player* player, uint32 newZone, uint32 /*newArea*/) override
    {
        if (newZone == GuildGarden::ZONE_ID)
            sGuildGarden->Visit(player);
    }
};

class GuildGardenGuild : public GuildScript
{
public:
    GuildGardenGuild() : GuildScript("GuildGardenGuild") { }

    void OnDisband(Guild* guild) override
    {
        sGuildGarden->OnGuildDisband(guild->GetId());
    }
};

class GuildGardenLoot : public AllGameObjectScript
{
public:
    GuildGardenLoot() : AllGameObjectScript("GuildGardenLoot") { }

    void OnGameObjectLootStateChanged(GameObject* go, uint32 state, Unit* unit) override
    {
        sGuildGarden->OnLootStateChanged(go, state, unit);
    }
};

class go_guild_garden_plot : public GameObjectScript
{
public:
    go_guild_garden_plot() : GameObjectScript("go_guild_garden_plot") { }

    bool OnGossipHello(Player* player, GameObject* go) override
    {
        return sGuildGarden->PlotGossipHello(player, go);
    }

    bool OnGossipSelect(Player* player, GameObject* go, uint32 sender, uint32 action) override
    {
        return sGuildGarden->PlotGossipSelect(player, go, sender, action);
    }
};

class go_guild_garden_crop : public GameObjectScript
{
public:
    go_guild_garden_crop() : GameObjectScript("go_guild_garden_crop") { }

    bool OnGossipHello(Player* player, GameObject* go) override
    {
        return sGuildGarden->CropGossipHello(player, go);
    }
};

class go_guild_garden_barrel : public GameObjectScript
{
public:
    go_guild_garden_barrel() : GameObjectScript("go_guild_garden_barrel") { }

    bool OnGossipHello(Player* player, GameObject* go) override
    {
        return sGuildGarden->BarrelGossipHello(player, go);
    }

    bool OnGossipSelect(Player* player, GameObject* go, uint32 /*sender*/, uint32 action) override
    {
        return sGuildGarden->BarrelGossipSelect(player, go, action);
    }
};

// Water this bed / Water the entire garden (also the Guild Watering Can's use)
class spell_guild_garden_water : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_water);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanWater(player, GetSpellInfo()->Id, GetCastItem() != nullptr) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->Water(player, GetSpellInfo()->Id, GetCastItem() != nullptr);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_water::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_guild_garden_water::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_guild_garden_refill : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_refill);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanRefill(player) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->Refill(player);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_refill::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_guild_garden_refill::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_guild_garden_plant : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_plant);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanPlant(player) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->Plant(player);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_plant::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_guild_garden_plant::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_guild_garden_fertilise : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_fertilise);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanFertilise(player) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->Fertilise(player);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_fertilise::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_guild_garden_fertilise::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_guild_garden_sprinkler : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_sprinkler);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanInstallSprinkler(player) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->InstallSprinkler(player);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_sprinkler::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_guild_garden_sprinkler::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// The Guild Botanist: goods by progression stage, and buying beds
class npc_guild_garden_botanist : public CreatureScript
{
public:
    npc_guild_garden_botanist() : CreatureScript("npc_guild_garden_botanist") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        return sGuildGarden->BotanistGossipHello(player, creature);
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        return sGuildGarden->BotanistGossipSelect(player, creature, action);
    }
};

// Outland and Northrend garden recipes can't be learned before their stage (mod-individual-progression)
class item_guild_garden_recipe : public ItemScript
{
public:
    item_guild_garden_recipe() : ItemScript("item_guild_garden_recipe") { }

    bool OnUse(Player* player, Item* item, SpellCastTargets const& /*targets*/) override
    {
        if (sGuildGarden->CanLearnRecipe(player, item->GetEntry()))
            return false;

        // Stop the learning animation the client has already started, and free the item
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(item->GetTemplate()->Spells[0].SpellId))
            Spell::SendCastResult(player, spellInfo, 0, SPELL_FAILED_DONT_REPORT);
        return true;
    }
};

// Every splicing recipe: progression gate, discovery and the Grafting Knife
class spell_guild_garden_splice : public SpellScript
{
    PrepareSpellScript(spell_guild_garden_splice);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;

        return sGuildGarden->CanSplice(player, GetSpellInfo()->Id) ? SPELL_CAST_OK : SPELL_FAILED_DONT_REPORT;
    }

    void HandleAfterCast()
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            sGuildGarden->Spliced(player, GetSpellInfo()->Id);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_guild_garden_splice::CheckCast);
        AfterCast += SpellCastFn(spell_guild_garden_splice::HandleAfterCast);
    }
};

class guild_garden_commandscript : public CommandScript
{
public:
    guild_garden_commandscript() : CommandScript("guild_garden_commandscript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable bedTable =
        {
            { "add",    HandleBedAdd,    SEC_GAMEMASTER, Console::No },
            { "remove", HandleBedRemove, SEC_GAMEMASTER, Console::No },
        };

        static ChatCommandTable sprinklerTable =
        {
            { "reload", HandleSprinklerReload, SEC_GAMEMASTER, Console::Yes },
        };

        static ChatCommandTable gardenTable =
        {
            { "grow",  HandleGrow,  SEC_GAMEMASTER, Console::No },
            { "stage", HandleStage, SEC_GAMEMASTER, Console::No },
            { "reset", HandleReset, SEC_GAMEMASTER, Console::No },
            { "visual", HandleVisual, SEC_GAMEMASTER, Console::No },
            { "bed",   bedTable },
            { "plot",  HandlePlot,  SEC_GAMEMASTER, Console::No },
            { "spawn", HandleSpawn, SEC_GAMEMASTER, Console::No },
            { "sprinkler", sprinklerTable },
        };

        static ChatCommandTable commandTable =
        {
            { "garden", gardenTable },
        };

        return commandTable;
    }

    static bool HandleReset(ChatHandler* handler, Optional<uint8> bed)
    {
        if (!sGuildGarden->ResetBeds(handler->GetPlayer(), bed.value_or(0)))
        {
            handler->SendErrorMessage("Your guild has no garden loaded. Visit your guild house first.");
            return false;
        }

        if (bed)
            handler->PSendSysMessage("Bed {} of your guild's garden is cleared.", *bed);
        else
            handler->SendSysMessage("Every bed in your guild's garden is cleared.");
        return true;
    }

    static bool HandleVisual(ChatHandler* handler, uint32 kit)
    {
        if (!sGuildGarden->PlayKitNearest(handler->GetPlayer(), kit))
        {
            handler->SendErrorMessage("No garden plot nearby.");
            return false;
        }

        handler->PSendSysMessage("Played visual kit {} on the nearest plot.", kit);
        return true;
    }

    static bool HandleStage(ChatHandler* handler)
    {
        if (!sGuildGarden->GrowAll(handler->GetPlayer(), false))
        {
            handler->SendErrorMessage("Your guild has no garden loaded. Visit your guild house first.");
            return false;
        }

        handler->SendSysMessage("Every crop in your guild's garden moves on to its next stage.");
        return true;
    }

    static bool HandleGrow(ChatHandler* handler)
    {
        if (!sGuildGarden->GrowAll(handler->GetPlayer(), true))
        {
            handler->SendErrorMessage("Your guild has no garden loaded. Visit your guild house first.");
            return false;
        }

        handler->SendSysMessage("Every crop in your guild's garden is now fully grown.");
        return true;
    }

    static bool HandleBedAdd(ChatHandler* handler, uint8 bed)
    {
        if (!sGuildGarden->SetBed(handler->GetPlayer(), bed, true))
        {
            handler->SendErrorMessage("Beds 1 to 7 only, and your guild needs a guild house.");
            return false;
        }

        handler->PSendSysMessage("Bed {} added to your guild's garden.", bed);
        return true;
    }

    static bool HandleBedRemove(ChatHandler* handler, uint8 bed)
    {
        if (!sGuildGarden->SetBed(handler->GetPlayer(), bed, false))
        {
            handler->SendErrorMessage("Beds 1 to 7 only, and your guild needs a guild house.");
            return false;
        }

        handler->PSendSysMessage("Bed {} removed from your guild's garden.", bed);
        return true;
    }

    static bool HandleSprinklerReload(ChatHandler* handler)
    {
        sGuildGarden->ReloadSprinklers();
        handler->SendSysMessage("Sprinkler parts reloaded from guild_garden_sprinkler_part; running sprinklers are rebuilt.");
        return true;
    }

    static bool HandlePlot(ChatHandler* handler, uint32 plotId)
    {
        if (!sGuildGarden->MovePlot(handler->GetPlayer(), plotId))
        {
            handler->SendErrorMessage("No plot with that number.");
            return false;
        }

        handler->PSendSysMessage("Plot {} moved to where you stand.", plotId);
        return true;
    }

    static bool HandleSpawn(ChatHandler* handler, std::string what)
    {
        uint32 entry = 0;
        if (what == "botanist")
            entry = GuildGarden::NPC_BOTANIST;
        else if (what == "barrel")
            entry = GuildGarden::GO_RAIN_BARREL;
        else
        {
            handler->SendErrorMessage("Use: .garden spawn botanist|barrel");
            return false;
        }

        sGuildGarden->MoveSpawn(handler->GetPlayer(), entry);
        handler->PSendSysMessage("The {} now stands where you are.", what);
        return true;
    }
};

void AddGuildGardenScripts()
{
    new GuildGardenWorld();
    new GuildGardenMap();
    new GuildGardenPlayer();
    new GuildGardenGuild();
    new GuildGardenLoot();
    new go_guild_garden_plot();
    new go_guild_garden_crop();
    new go_guild_garden_barrel();
    RegisterSpellScript(spell_guild_garden_water);
    RegisterSpellScript(spell_guild_garden_refill);
    RegisterSpellScript(spell_guild_garden_plant);
    RegisterSpellScript(spell_guild_garden_splice);
    RegisterSpellScript(spell_guild_garden_fertilise);
    RegisterSpellScript(spell_guild_garden_sprinkler);
    new npc_guild_garden_botanist();
    new item_guild_garden_recipe();
    new guild_garden_commandscript();
}
