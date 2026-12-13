#!/usr/bin/env python3
"""
mod-guild-garden: client patch and world SQL.

The 3.3.5a client needs the garden's spells (watering, refilling) in Spell.dbc and its items (seeds,
the Guild Watering Can) in Item.dbc. A patch MPQ replaces whole files, so the patch starts from the
newest copy of each file the client already loads from your custom patches, keeping their changes.
Give every custom patch MPQ, oldest first; the newest copy of each file wins:

    python3 tools/build_patch.py --mpq patch-enUS-4.MPQ --mpq patch-enUS-5.MPQ --mpq patch-enUS-6.MPQ \
        --out patch-enUS-7.MPQ --sql

--out writes the patch (Spell.dbc, Item.dbc and SkillLineAbility.dbc, with the garden's rows appended after
the file's own rows, which keep their order). Run on a patch that already holds the garden's rows, it replaces them
where they are. --sql rewrites data/sql/db-world/mod_guild_garden_world.sql from the same Spell.dbc.

Packing needs StormLib (libstorm). Point STORMLIB at it if it isn't next to this script.
"""

import argparse
import ctypes
import math
import struct
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from dbc import Dbc  # noqa: E402

# name, herb item, node entry, tier, expansion, bed type, node display, node size, node lock
HERBS = [
    ('Peacebloom', 2447, 1618, 0, 0, 0, 269, 0.5, 29),
    ('Silverleaf', 765, 1617, 0, 0, 0, 270, 0.6, 29),
    ('Earthroot', 2449, 1619, 0, 0, 0, 414, 0.4, 30),
    ('Bloodthistle', 22710, 181166, 0, 0, 0, 6777, 0.8, 29),
    ('Mageroyal', 785, 1620, 1, 0, 0, 268, 0.3, 9),
    ('Briarthorn', 2450, 1621, 1, 0, 0, 271, 0.4, 31),
    ('Bruiseweed', 2453, 1622, 1, 0, 0, 358, 0.7, 11),
    ('Stranglekelp', 3820, 2045, 1, 0, 1, 700, 0.5, 519),
    ('Wild Steelbloom', 3355, 1623, 2, 0, 0, 371, 0.4, 32),
    ('Grave Moss', 3369, 1628, 2, 0, 0, 357, 1.0, 33),
    ('Kingsblood', 3356, 1624, 2, 0, 0, 320, 0.4, 45),
    ('Liferoot', 3357, 2041, 2, 0, 0, 677, 0.6, 27),
    ('Fadeleaf', 3818, 2042, 2, 0, 0, 697, 0.4, 47),
    ('Goldthorn', 3821, 2046, 2, 0, 0, 698, 1.0, 521),
    ("Khadgar's Whisker", 3358, 2043, 3, 0, 0, 701, 0.5, 49),
    ('Wintersbite', 3819, 2044, 3, 0, 0, 699, 0.3, 51),
    ('Firebloom', 4625, 2866, 3, 0, 0, 2312, 1.0, 50),
    ('Purple Lotus', 8831, 142140, 3, 0, 0, 2314, 1.0, 439),
    ("Arthas' Tears", 8836, 142141, 3, 0, 0, 2310, 1.3, 440),
    ('Sungrass', 8838, 142142, 3, 0, 0, 2315, 1.8, 441),
    ('Blindweed', 8839, 142143, 4, 0, 0, 2311, 1.5, 442),
    ('Ghost Mushroom', 8845, 142144, 4, 0, 2, 389, 0.3, 443),
    ('Gromsblood', 8846, 142145, 4, 0, 0, 2313, 1.0, 444),
    ('Golden Sansam', 13464, 176583, 4, 0, 0, 4652, 1.0, 1119),
    ('Dreamfoil', 13463, 176584, 4, 0, 0, 4635, 1.0, 1120),
    ('Mountain Silversage', 13465, 176586, 4, 0, 0, 4633, 1.8, 1121),
    ('Plaguebloom', 13466, 176587, 4, 0, 0, 4632, 1.8, 1122),
    ('Icecap', 13467, 176588, 4, 0, 0, 4634, 1.0, 1123),
    ('Felweed', 22785, 181270, 5, 1, 0, 6968, 1.0, 1124),
    ('Dreaming Glory', 22786, 181271, 5, 1, 0, 6948, 1.0, 1639),
    ('Ragveil', 22787, 181275, 5, 1, 0, 6949, 1.0, 1641),
    ('Terocone', 22789, 181277, 5, 1, 0, 6969, 1.0, 1641),
    ('Ancient Lichen', 22790, 181278, 5, 1, 2, 6967, 1.0, 1643),
    ('Flame Cap', 22788, 181276, 5, 1, 0, 6966, 1.0, 1642),
    ('Netherbloom', 22791, 181279, 5, 1, 0, 6947, 1.0, 1644),
    ('Nightmare Vine', 22792, 181280, 5, 1, 0, 6946, 1.0, 1645),
    ('Mana Thistle', 22793, 181281, 5, 1, 0, 6945, 1.0, 1646),
    ('Goldclover', 36901, 189973, 6, 2, 0, 7844, 1.5, 1644),
    ('Firethorn', 39970, 191303, 6, 2, 0, 2313, 1.5, 1786),
    ('Tiger Lily', 36904, 190169, 6, 2, 0, 7864, 1.0, 1646),
    ("Talandra's Rose", 36907, 190170, 6, 2, 0, 7865, 0.35, 1787),
    ("Adder's Tongue", 36903, 191019, 6, 2, 0, 8084, 2.0, 1788),
    ('Lichbloom', 36905, 190171, 6, 2, 0, 8087, 1.25, 1789),
    ('Icethorn', 36906, 190172, 6, 2, 0, 8086, 1.0, 1790),
]

STARTER_SEEDS = ('Peacebloom', 'Silverleaf', 'Earthroot')  # sold by the Botanist

# Splicing, in discovery order: result, 2 of this seed, 1 of this seed, extra reagent (bridges),
# Herbalism needed (the herb's own gathering skill)
MOTE_OF_LIFE, CRYSTALLIZED_LIFE = 22575, 37704
SPLICES = [
    ('Mageroyal', 'Silverleaf', 'Earthroot', 0, 50),
    ('Briarthorn', 'Earthroot', 'Mageroyal', 0, 70),
    ('Bruiseweed', 'Mageroyal', 'Briarthorn', 0, 100),
    ('Wild Steelbloom', 'Briarthorn', 'Bruiseweed', 0, 115),
    ('Grave Moss', 'Bruiseweed', 'Wild Steelbloom', 0, 120),
    ('Kingsblood', 'Wild Steelbloom', 'Grave Moss', 0, 125),
    ('Liferoot', 'Grave Moss', 'Kingsblood', 0, 150),
    ('Fadeleaf', 'Kingsblood', 'Liferoot', 0, 160),
    ('Goldthorn', 'Liferoot', 'Fadeleaf', 0, 170),
    ("Khadgar's Whisker", 'Fadeleaf', 'Goldthorn', 0, 185),
    ('Wintersbite', 'Goldthorn', "Khadgar's Whisker", 0, 195),
    ('Firebloom', "Khadgar's Whisker", 'Wintersbite', 0, 205),
    ('Purple Lotus', 'Wintersbite', 'Firebloom', 0, 210),
    ("Arthas' Tears", 'Firebloom', 'Purple Lotus', 0, 220),
    ('Sungrass', 'Purple Lotus', "Arthas' Tears", 0, 230),
    ('Blindweed', "Arthas' Tears", 'Sungrass', 0, 235),
    ('Gromsblood', 'Sungrass', 'Blindweed', 0, 250),
    ('Golden Sansam', 'Blindweed', 'Gromsblood', 0, 260),
    ('Dreamfoil', 'Gromsblood', 'Golden Sansam', 0, 270),
    ('Mountain Silversage', 'Golden Sansam', 'Dreamfoil', 0, 280),
    ('Plaguebloom', 'Dreamfoil', 'Mountain Silversage', 0, 285),
    ('Icecap', 'Mountain Silversage', 'Plaguebloom', 0, 290),
    ('Felweed', 'Plaguebloom', 'Icecap', MOTE_OF_LIFE, 300),
    ('Dreaming Glory', 'Felweed', 'Icecap', 0, 315),
    ('Ragveil', 'Felweed', 'Dreaming Glory', 0, 325),
    ('Terocone', 'Dreaming Glory', 'Ragveil', 0, 325),
    ('Flame Cap', 'Ragveil', 'Terocone', 0, 335),
    ('Netherbloom', 'Terocone', 'Flame Cap', 0, 350),
    ('Nightmare Vine', 'Flame Cap', 'Netherbloom', 0, 365),
    ('Mana Thistle', 'Netherbloom', 'Nightmare Vine', 0, 375),
    ('Goldclover', 'Nightmare Vine', 'Mana Thistle', CRYSTALLIZED_LIFE, 350),
    ('Firethorn', 'Goldclover', 'Mana Thistle', 0, 360),
    ('Tiger Lily', 'Goldclover', 'Firethorn', 0, 375),
    ("Talandra's Rose", 'Firethorn', 'Tiger Lily', 0, 385),
    ("Adder's Tongue", 'Tiger Lily', "Talandra's Rose", 0, 400),
    ('Lichbloom', "Talandra's Rose", "Adder's Tongue", 0, 425),
    ('Icethorn', "Adder's Tongue", 'Lichbloom', 0, 435),
]
SPLICE_FIRST = 952100          # spell id = SPLICE_FIRST + the result's herb index
SPLICE_TEMPLATE = 2330         # Minor Healing Potion: a plain craft, no tools
SPLICE_VISUAL = 3324           # Sharpen Blade: working a whetstone while casting
SPELL_SEED_SPLICING = 952000   # opens the Seed Splicing window (copied from Smelting)
SKILL_HERBALISM = 182

ITEM_SAP = 952001
ITEM_KNIFE = 952002
SAP_DISPLAY = 8283             # Stonetalon Sap
KNIFE_DISPLAY = 3550           # Pruning Knife
SPELL_CRAFT_KNIFE = 952010
KNIFE_TEMPLATE = 2667          # Runed Copper Breastplate: a Blacksmithing craft at an anvil
SKILL_BLACKSMITHING = 164

# Fertiliser: item, name, craft spell, Alchemy rank, reagents (4 made per craft)
SKILL_ALCHEMY = 171
FERTILISERS = [
    (952003, 'Compost', 952011, 60, [(3820, 2), (2447, 2), (ITEM_SAP, 1), (159, 1)],
     'Fertilises a young garden crop: half again the harvest, and a better chance of a seed back.'),
    (952004, 'Mulch', 952012, 225, [(8845, 2), (ITEM_SAP, 1), (11176, 2), (3372, 1)],
     'Fertilises a young classic garden crop: twice the harvest, the best chance of a seed back, and a better chance of a Lotus.'),
    (952005, 'Outland Mulch', 952013, 300, [(22790, 2), (ITEM_SAP, 1), (22445, 1), (MOTE_OF_LIFE, 1), (18256, 1)],
     'Fertilises a young classic or Outland garden crop: twice the harvest, the best chance of a seed back, and a better chance of a Lotus.'),
    (952006, 'Northrend Mulch', 952014, 375, [(22790, 2), (ITEM_SAP, 1), (34054, 1), (CRYSTALLIZED_LIFE, 1), (18256, 1)],
     'Fertilises any young garden crop: twice the harvest, the best chance of a seed back, and a better chance of a Lotus.'),
]
FERTILISER_DISPLAY = 1297      # a wheat sack (INV_Misc_Food_Wheat_01)
FERTILISER_QUALITY = [1, 3, 5, 6]   # Compost white; Mulches blue, then the Outland and Northrend seeds' colours
FERTILISER_TEMPLATE = 2330

# Sprinklers (Engineering): item, name, craft spell, rank, reagents, days, item display, quality
SKILL_ENGINEERING = 202
ENGINEERING_TEMPLATE = 3918    # Rough Blasting Powder: a plain Engineering craft, no anvil
SPRINKLERS = [
    (952007, 'Bronze Sprinkler', 952015, 150, [(4371, 1), (4359, 2)], 1, 19482, 1),
    (952008, 'Thorium Sprinkler', 952016, 260, [(16000, 1), (15994, 1), (7070, 1)], 3, 19481, 2),
    (952009, 'Fel Iron Sprinkler', 952017, 330, [(23782, 1), (23783, 2), (22578, 1)], 5, 40544, 3),
    (952010, 'Cobalt Sprinkler', 952018, 400, [(39681, 2), (37705, 1)], 7, 52198, 3),
]
SPELL_SPRINKLER = 952007       # the kneeling cast that installs one

# Pruning Shears (Blacksmithing): item, name, craft spell, rank, reagents, seed chance bonus, quality
SHEARS = [
    (952011, 'Pruning Shears', 952019, 150, [(3575, 4), (4234, 2), (3466, 1)], 5, 2),
    (952012, 'Fel Iron Pruning Shears', 952020, 325, [(23445, 4), (21887, 2)], 10, 3),
    (952013, 'Saronite Pruning Shears', 952021, 400, [(36913, 4), (33568, 2)], 15, 3),
]
SHEARS_DISPLAY = 6440          # Skinning Knife: there is no shears icon in the game

# Sprinkler parts: object entry, name, display; where each sits is in guild_garden_sprinkler_part
GO_VALVE, GO_PIPE, GO_MIST, GO_MIST_SUBTLE = 952280, 952281, 952282, 952283
SPRINKLER_OBJECTS = [
    (GO_VALVE, 'Garden Sprinkler', 353),         # Main Control Valve: a valve that blows steam
    (GO_PIPE, 'Garden Sprinkler', 6866),         # Steam Pump Part
    (GO_MIST, 'Garden Sprinkler', 7907),         # Steam Main: a spray of mist
    (GO_MIST_SUBTLE, 'Garden Sprinkler', 7191),  # Coilfang steam: a softer mist
]
# id, entry, back, side, up, yaw, pitch, roll (degrees), scale: starting values, tuned in-game
SPRINKLER_PARTS = [
    (1, GO_VALVE, 2.04, 0.03, 0.33, 180.0, 0.0, 0.0, 0.5),
    (2, GO_PIPE, 1.7, 0.0, 0.2, 180.0, 0.0, 0.0, 1.2),
    (3, GO_MIST, 1.1, 0.0, 0.4, 0.0, 90.0, 0.0, 1.0),
]

# Lotus mutations: object entry, name, display, lock, loot item; the Lotus drops from reference entry + LOTUS_REF_OFFSET
LOTUS_REF_OFFSET = 700
GO_LOTUS_FIRST = 952290
LOTUSES = [
    (952290, 'Black Lotus', 4636, 1124, 13468),
    (952291, 'Fel Lotus', 4636, 1124, 22794),
    (952292, 'Frost Lotus', 8088, 1792, 36908),
]

# Recipe items the Botanist sells, at the end of his list: item, name, teaches, skill, rank, price,
# spell needed first
RECIPE_DISPLAY = 15274
# spell needed first, and the item's text, which the tooltip shows after "Use:"
RECIPES = [
    (952050, "Botanist's Notes: Seed Splicing", SPELL_SEED_SPLICING, SKILL_HERBALISM, 1, 1000, 0,
     'Teaches you Seed Splicing, which splices herb seeds into new kinds.'),
    (952051, "Botanist's Notes: Mageroyal", SPLICE_FIRST + 4, SKILL_HERBALISM, 50, 2500, SPELL_SEED_SPLICING,
     'Teaches you how to splice Mageroyal Seeds.'),
    (952052, 'Plans: Grafting Knife', SPELL_CRAFT_KNIFE, SKILL_BLACKSMITHING, 200, 20000, 0,
     'Teaches you how to make a Grafting Knife.'),
    (952053, 'Recipe: Compost', 952011, SKILL_ALCHEMY, 60, 10000, 0, 'Teaches you how to make Compost.'),
    (952054, 'Recipe: Mulch', 952012, SKILL_ALCHEMY, 225, 50000, 0, 'Teaches you how to make Mulch.'),
    (952055, 'Recipe: Outland Mulch', 952013, SKILL_ALCHEMY, 300, 100000, 0, 'Teaches you how to make Outland Mulch.'),
    (952056, 'Recipe: Northrend Mulch', 952014, SKILL_ALCHEMY, 375, 250000, 0, 'Teaches you how to make Northrend Mulch.'),
    (952057, 'Schematic: Bronze Sprinkler', 952015, SKILL_ENGINEERING, 150, 50000, 0, 'Teaches you how to make a Bronze Sprinkler.'),
    (952058, 'Schematic: Thorium Sprinkler', 952016, SKILL_ENGINEERING, 260, 100000, 0, 'Teaches you how to make a Thorium Sprinkler.'),
    (952059, 'Schematic: Fel Iron Sprinkler', 952017, SKILL_ENGINEERING, 330, 250000, 0, 'Teaches you how to make a Fel Iron Sprinkler.'),
    (952060, 'Schematic: Cobalt Sprinkler', 952018, SKILL_ENGINEERING, 400, 500000, 0, 'Teaches you how to make a Cobalt Sprinkler.'),
    (952061, 'Plans: Pruning Shears', 952019, SKILL_BLACKSMITHING, 150, 50000, 0, 'Teaches you how to make Pruning Shears.'),
    (952062, 'Plans: Fel Iron Pruning Shears', 952020, SKILL_BLACKSMITHING, 325, 100000, 0, 'Teaches you how to make Fel Iron Pruning Shears.'),
    (952063, 'Plans: Saronite Pruning Shears', 952021, SKILL_BLACKSMITHING, 400, 250000, 0, 'Teaches you how to make Saronite Pruning Shears.'),
]
# Recipes that need a progression stage (mod-individual-progression only): item -> expansion
RECIPE_EXPANSION = {952055: 1, 952056: 2, 952059: 1, 952060: 2, 952062: 1, 952063: 2}
VENDOR_LISTS = [(952000, 0), (952001, 1), (952002, 2)]   # Botanist's list entry, highest expansion in it

SEED_FIRST = 952100      # item entries
YOUNG_FIRST = 952100     # gameobject entries
MATURE_FIRST = 952200    # gameobject entries and their loot
GROWING_FIRST = 952300   # gameobject entries
ITEM_CAN = 952000
NPC_BOTANIST = 952000
GO_MOUND_DRY, GO_MOUND_WET, GO_SPROUT, GO_BARREL = 952000, 952001, 952002, 952003
SPELL_WATER_BED, SPELL_WATER_GARDEN, SPELL_REFILL, SPELL_PLANT, SPELL_FERTILISE = 952002, 952003, 952004, 952005, 952006
SPELL_INSTALL_SPRINKLER = 952007

SEED_DISPLAY = 7287      # the acorn every seed in the game uses (Maple Seed)
CAN_DISPLAY = 22198      # Water Bucket
CAN_CHARGES = 20

# Watering and planting kneel while casting: Dawn's Gambit's visual plays only the kneel (kit 2149) as its precast.
# SpellVisual.dbc itself is left alone, since other patches (Project Reforged) ship their own.
VISUAL_WATER = 4365

# Spells: copied from Smelting (no target, no tools), then changed
SPELL_TEMPLATE = 2656
SPELLS = [
    # id, name, description, cast time index, SpellVisual, icon
    (SPELL_WATER_BED, 'Water Garden Bed', 'Water one bed of your guild garden.', 20, VISUAL_WATER, 2820),       # 2.5 s, kneels
    (SPELL_WATER_GARDEN, 'Water Guild Garden', 'Water every plot in your guild garden that needs it.', 6, VISUAL_WATER, 2820),  # 5 s
    (SPELL_REFILL, 'Refill Watering Can', 'Refill your Guild Watering Can.', 16, 12483, 2820),        # 1.5 s
    (SPELL_PLANT, 'Plant Seeds', 'Plant seeds in one bed of your guild garden.', 20, VISUAL_WATER, 2820),  # 2.5 s, kneels
    (SPELL_FERTILISE, 'Fertilise Garden Bed', 'Fertilise one bed of your guild garden.', 20, VISUAL_WATER, 2820),  # 2.5 s, kneels
    (SPELL_INSTALL_SPRINKLER, 'Install Sprinkler', 'Install a sprinkler at one bed of your guild garden.', 20, VISUAL_WATER, 2820),  # 2.5 s, kneels
]


# Plot layout on GM Island: five beds of four plots in the bed area, then the pond and shaded beds
BED_AREA = ((16268.06, 16298.36, 14.99), (16285.24, 16317.02, 12.41))
# Pond (bed 6) and shaded (bed 7) plots, placed in-game: id, x, y, z, o
POND_PLOTS = [(17, 16198.1, 16220.9, -0.56, 4.005), (18, 16192.6, 16224.7, -1.06, 3.931)]
SHADED_PLOTS = [(19, 16305.3, 16239.4, 25.46, 2.212), (20, 16302.1, 16243.5, 25.03, 2.279)]
BOTANIST = (16272.45, 16327.31, 13.61, 5.025)
PLOT_ORIENTATION = 6.217   # along the lodge wall: rows run this way, and every mound faces it
DECOR = [
    (186615, 16269.144, 16322.167, 14.022, PLOT_ORIENTATION),   # Water Buckets, by the Rain Barrel
    (180651, 16267.125, 16301.610, 14.825, PLOT_ORIENTATION),   # Shovel
    (161752, 16267.328, 16302.478, 14.726, PLOT_ORIENTATION),   # Tool Bucket
    (24538, 16271.544, 16328.334, 13.471, 4.890),  # Wooden Bench, behind the Botanist
    (180768, 16270.579, 16328.768, 13.394, PLOT_ORIENTATION),   # Lantern
    (179977, 16190.355, 16229.895, 0.342, 3.917),   # Lantern, by the pond bed
    (179977, 16267.496, 16299.043, 14.995, 2.925),  # Lantern
]
BARREL = (16269.55, 16324.90, 13.81, 4.943)
PLOT_SPACING = 3.0
BED_SPACING = 4.5
YOUNG_SCALE = 0.4         # young plants, against the herb's size in the world
GROWING_SCALE = 0.7       # growing plants, the stage before ready to harvest

# Seed quality (colour) by tier: Starter and Low white, then green, blue, purple, orange, gold.
# Grey is left out so 'sell junk' buttons never sell seeds.
SEED_QUALITY = [1, 1, 2, 3, 4, 5, 6]


def plots():
    (x1, y1, z1), (x2, y2, z2) = BED_AREA
    cx, cy = (x1 + x2) / 2, (y1 + y2) / 2
    ca, sa = math.cos(PLOT_ORIENTATION), math.sin(PLOT_ORIENTATION)
    out = []
    pid = 1
    def bed_plots(bed):
        across = (bed - 1.5) * BED_SPACING           # away from the wall
        for p in range(4):
            along = (p - 1.5) * PLOT_SPACING         # along the wall
            x = cx + along * ca - across * sa
            y = cy + along * sa + across * ca
            t = (y - y1) / (y2 - y1)
            yield (bed + 1, x, y, z1 + (z2 - z1) * t, PLOT_ORIENTATION)

    for bed in range(4):
        for plot in bed_plots(bed):
            out.append((pid,) + plot)
            pid += 1
    for bed, plots_ in ((6, POND_PLOTS), (7, SHADED_PLOTS)):
        for plot_id, x, y, z, o in plots_:
            assert plot_id == pid
            out.append((pid, bed, x, y, z, o))
            pid += 1
    # Bed 5 came later: its plots carry on after bed 4 and keep ids after the pond and shaded beds'
    for plot in bed_plots(4):
        out.append((pid,) + plot)
        pid += 1
    return out


# ---------------------------------------------------------------------------
# MPQ
# ---------------------------------------------------------------------------

def storm():
    path = os.environ.get('STORMLIB') or os.path.join(HERE, 'libstorm.so')
    return ctypes.CDLL(path)


def extract_newest(mpqs, name, dest):
    lib = storm()
    found = None
    for mpq in mpqs:
        handle = ctypes.c_void_p()
        if not lib.SFileOpenArchive(mpq.encode(), 0, 0x100, ctypes.byref(handle)):
            sys.exit('Cannot open %s' % mpq)
        if lib.SFileHasFile(handle, ('DBFilesClient\\' + name).encode()):
            if os.path.exists(dest):
                os.remove(dest)
            if not lib.SFileExtractFile(handle, ('DBFilesClient\\' + name).encode(), dest.encode(), 0):
                sys.exit('Cannot extract %s from %s' % (name, mpq))
            found = mpq
        lib.SFileCloseArchive(handle)
    if not found:
        sys.exit('None of the patches holds %s' % name)
    print('%s from %s' % (name, os.path.basename(found)))


def pack(out, files):
    lib = storm()
    if os.path.exists(out):
        os.remove(out)
    handle = ctypes.c_void_p()
    # MPQ_CREATE_LISTFILE | MPQ_CREATE_ATTRIBUTES | MPQ_CREATE_ARCHIVE_V2
    if not lib.SFileCreateArchive(out.encode(), 0x00100000 | 0x00200000 | 0x01000000, 16, ctypes.byref(handle)):
        sys.exit('Cannot create %s' % out)
    for path, name in files:
        # MPQ_FILE_COMPRESS | MPQ_FILE_REPLACEEXISTING, zlib
        if not lib.SFileAddFileEx(handle, path.encode(), ('DBFilesClient\\' + name).encode(), 0x80000200, 0x02, 0x02):
            sys.exit('Cannot add %s' % name)
    lib.SFileCompactArchive(handle, None, 0)
    lib.SFileCloseArchive(handle)


# ---------------------------------------------------------------------------
# DBC rows
# ---------------------------------------------------------------------------

def put(dbc, row):
    """Replace a row with the same id where it is, or append it."""
    rid = dbc.u(row, 0)
    for i, r in enumerate(dbc.recs):
        if dbc.u(r, 0) == rid:
            dbc.recs[i] = row
            return
    dbc.recs.append(row)


def spell_rows(spell):
    rows = []
    template = spell.find(SPELL_TEMPLATE)
    for sid, name, desc, cast, visual, icon in SPELLS:
        r = bytearray(template)
        for i in range(spell.f):
            if i not in (0, 4, 35, 46, 68, 152, 169, 186, 203, 216, 217, 218, 225):
                spell.set(r, i, 0)
        spell.set(r, 0, sid)
        spell.set(r, 4, 0x10)           # SPELL_ATTR0_IS_ABILITY
        spell.set(r, 28, cast)
        spell.set(r, 31, 15)            # interrupted by moving, turning, damage
        spell.set(r, 71, 3)             # Dummy
        spell.set(r, 86, 1)             # on the caster
        spell.set(r, 131, visual)
        spell.set(r, 133, icon)
        spell.set(r, 136, spell.add_str(name))
        spell.set(r, 170, spell.add_str(desc))
        rows.append(r)

    # Seed Splicing: opens the Herbalism recipe window, as Smelting does Mining's
    r = bytearray(spell.find(2656))
    for i in range(136, 204):
        if i not in (152, 169, 186, 203):
            spell.set(r, i, 0)
    spell.set(r, 0, SPELL_SEED_SPLICING)
    spell.set(r, 133, 39)
    spell.set(r, 136, spell.add_str('Seed Splicing'))
    spell.set(r, 170, spell.add_str('Splice herb seeds into new kinds of seeds.'))
    rows.append(r)

    index = {h[0]: n for n, h in enumerate(HERBS)}
    template = spell.find(SPLICE_TEMPLATE)
    for result, a, b, extra, _skill in SPLICES:
        r = bytearray(template)
        for i in range(136, 204):
            if i not in (152, 169, 186, 203):
                spell.set(r, i, 0)
        spell.set(r, 0, SPLICE_FIRST + index[result])
        for i in range(8):
            spell.set(r, 52 + i, 0)
            spell.set(r, 60 + i, 0)
        reagents = [(SEED_FIRST + index[a], 2), (SEED_FIRST + index[b], 1), (ITEM_SAP, 1)]
        if extra:
            reagents.append((extra, 1))
        for i, (item_id, count) in enumerate(reagents):
            spell.set(r, 52 + i, item_id)
            spell.set(r, 60 + i, count)
        spell.set(r, 107, SEED_FIRST + index[result])
        spell.set(r, 80, 1)             # makes 2 seeds (base points + 1 die side)
        spell.set(r, 131, SPLICE_VISUAL)
        spell.set(r, 133, 39)
        spell.set(r, 136, spell.add_str('Splice: ' + result))
        rows.append(r)

    template = spell.find(FERTILISER_TEMPLATE)
    for item_id, name, sid, _rank, reagents, _desc in FERTILISERS:
        r = bytearray(template)
        for i in range(136, 204):
            if i not in (152, 169, 186, 203):
                spell.set(r, i, 0)
        spell.set(r, 0, sid)
        for i in range(8):
            spell.set(r, 52 + i, 0)
            spell.set(r, 60 + i, 0)
        for i, (rid, count) in enumerate(reagents):
            spell.set(r, 52 + i, rid)
            spell.set(r, 60 + i, count)
        spell.set(r, 107, item_id)
        spell.set(r, 80, 3)             # makes 4
        spell.set(r, 136, spell.add_str(name))
        rows.append(r)

    def craft(template, sid, item_id, name, reagents):
        r = bytearray(template)
        for i in range(136, 204):
            if i not in (152, 169, 186, 203):
                spell.set(r, i, 0)
        spell.set(r, 0, sid)
        for i in range(8):
            spell.set(r, 52 + i, 0)
            spell.set(r, 60 + i, 0)
        for i, (rid, count) in enumerate(reagents):
            spell.set(r, 52 + i, rid)
            spell.set(r, 60 + i, count)
        spell.set(r, 80, 0)             # makes 1
        spell.set(r, 107, item_id)
        spell.set(r, 136, spell.add_str(name))
        return r

    engineering = spell.find(ENGINEERING_TEMPLATE)
    for item_id, name, sid, _rank, reagents, _days, _display, _quality in SPRINKLERS:
        rows.append(craft(engineering, sid, item_id, name, reagents))
    anvil = spell.find(KNIFE_TEMPLATE)
    for item_id, name, sid, _rank, reagents, _bonus, _quality in SHEARS:
        rows.append(craft(anvil, sid, item_id, name, reagents))

    r = bytearray(spell.find(KNIFE_TEMPLATE))
    for i in range(136, 204):
        if i not in (152, 169, 186, 203):
            spell.set(r, i, 0)
    spell.set(r, 0, SPELL_CRAFT_KNIFE)
    for i in range(8):
        spell.set(r, 52 + i, 0)
        spell.set(r, 60 + i, 0)
    for i, (item_id, count) in enumerate([(3860, 2), (4304, 1)]):   # Mithril Bar, Thick Leather
        spell.set(r, 52 + i, item_id)
        spell.set(r, 60 + i, count)
    spell.set(r, 107, ITEM_KNIFE)
    spell.set(r, 136, spell.add_str('Grafting Knife'))
    rows.append(r)
    return rows


class SLAStub:
    """Collects SkillLineAbility values as plain lists, for the SQL."""
    rs = 14 * 4

    @staticmethod
    def set(r, i, v):
        struct.pack_into('<i', r, i * 4, v)


def ability_rows(sla):
    """SkillLineAbility rows: which profession window each recipe shows in."""
    rows = []
    index = {h[0]: n for n, h in enumerate(HERBS)}

    def row(spell_id, skill, rank, yellow=0, grey=0):
        r = bytearray(sla.rs)
        for i, v in enumerate([spell_id, skill, spell_id, 0, 0, 0, 0, rank, 0, 0, grey, yellow, 0, 0]):
            sla.set(r, i, v)
        return r

    rows.append(row(SPELL_SEED_SPLICING, SKILL_HERBALISM, 1))
    # No skill-ups from splicing: Herbalism rises by gathering
    for result, _a, _b, _extra, skill in SPLICES:
        rows.append(row(SPLICE_FIRST + index[result], SKILL_HERBALISM, skill))
    rows.append(row(SPELL_CRAFT_KNIFE, SKILL_BLACKSMITHING, 200, 215, 235))
    for _item, _name, sid, rank, _reagents, _desc in FERTILISERS:
        rows.append(row(sid, SKILL_ALCHEMY, rank, rank + 15, rank + 35))
    for sp in SPRINKLERS:
        rows.append(row(sp[2], SKILL_ENGINEERING, sp[3], sp[3] + 15, sp[3] + 35))
    for sh in SHEARS:
        rows.append(row(sh[2], SKILL_BLACKSMITHING, sh[3], sh[3] + 15, sh[3] + 35))
    return rows


def item_rows(item):
    seed = item.find(17034)        # Maple Seed
    rows = []
    r = bytearray(item.rs)
    for i, v in enumerate([ITEM_CAN, 0, 8, -1, 1, CAN_DISPLAY, 0, 0]):
        item.set(r, i, v)
    rows.append(r)
    for n, h in enumerate(HERBS):
        r = bytearray(seed)
        item.set(r, 0, SEED_FIRST + n)
        item.set(r, 1, 7)              # Trade Goods
        item.set(r, 2, 11)             # Other
        item.set(r, 5, SEED_DISPLAY)
        rows.append(r)
    for item_id, cls, sub, mat, display in [(ITEM_SAP, 7, 11, -1, SAP_DISPLAY), (ITEM_KNIFE, 15, 4, 1, KNIFE_DISPLAY)] + \
            [(f[0], 7, 11, -1, FERTILISER_DISPLAY) for f in FERTILISERS] + \
            [(sp[0], 7, 3, 1, sp[6]) for sp in SPRINKLERS] + \
            [(sh[0], 15, 4, 1, SHEARS_DISPLAY) for sh in SHEARS] + \
            [(rec[0], 9, 0, -1, RECIPE_DISPLAY) for rec in RECIPES]:
        r = bytearray(item.rs)
        for i, v in enumerate([item_id, cls, sub, -1, mat, display, 0, 0]):
            item.set(r, i, v)
        rows.append(r)
    return rows


# ---------------------------------------------------------------------------
# SQL
# ---------------------------------------------------------------------------

def q(s):
    return "'" + s.replace("\\", "\\\\").replace("'", "''") + "'"


def spell_sql(spell, rows):
    cols = spell_columns()
    out = []
    for r in rows:
        vals = []
        for i, (name, kind) in enumerate(cols):
            if kind == 'f':
                vals.append(repr(round(spell.fl(r, i), 6)))
            elif kind == 's':
                vals.append(q(spell.str(spell.u(r, i)) if name.endswith('_enUS') else ''))
            else:
                vals.append(str(spell.i32(r, i)))
        out.append('(' + ', '.join(vals) + ')')
    return out


def spell_columns():
    # spell_dbc columns in Spell.dbc order, with their kind: i = int, f = float, s = string
    cols = [tuple(l.split()) for l in open(os.path.join(HERE, 'spell_dbc_columns.txt')) if l.strip()]
    assert len(cols) == 234
    return cols


def write_sql(spell, rows, path):
    L = []
    w = L.append
    w('-- mod-guild-garden world data. Generated by tools/build_patch.py: edit that, not this file.')
    w('')
    w('-- Herbs are fixed data: the table is rebuilt every time')
    w('DROP TABLE IF EXISTS `guild_garden_herb`;')
    w('CREATE TABLE `guild_garden_herb` (')
    w('  `seed` int unsigned NOT NULL,')
    w('  `herb` int unsigned NOT NULL,')
    w('  `young_entry` int unsigned NOT NULL,')
    w('  `growing_entry` int unsigned NOT NULL,')
    w('  `mature_entry` int unsigned NOT NULL,')
    w('  `tier` tinyint unsigned NOT NULL,')
    w("  `expansion` tinyint unsigned NOT NULL COMMENT '0 classic, 1 TBC, 2 WotLK',")
    w("  `bed_type` tinyint unsigned NOT NULL COMMENT '0 normal, 1 pond, 2 shaded',")
    w('  `name` varchar(64) NOT NULL,')
    w('  PRIMARY KEY (`seed`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('')
    w('CREATE TABLE IF NOT EXISTS `guild_garden_plot_position` (')
    w('  `id` int unsigned NOT NULL,')
    w("  `bed` tinyint unsigned NOT NULL COMMENT '1-5 normal, 6 pond, 7 shaded',")
    w('  `x` float NOT NULL,')
    w('  `y` float NOT NULL,')
    w("  `z` float NOT NULL COMMENT 'height hint; plots sit on the ground below it',")
    w('  `o` float NOT NULL,')
    w('  PRIMARY KEY (`id`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('')
    w('CREATE TABLE IF NOT EXISTS `guild_garden_spawn` (')
    w("  `entry` int unsigned NOT NULL COMMENT 'Botanist creature or Rain Barrel object',")
    w('  `x` float NOT NULL,')
    w('  `y` float NOT NULL,')
    w('  `z` float NOT NULL,')
    w('  `o` float NOT NULL,')
    w('  PRIMARY KEY (`entry`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('')

    w('CREATE TABLE IF NOT EXISTS `guild_garden_decor` (')
    w('  `id` int unsigned NOT NULL,')
    w("  `entry` int unsigned NOT NULL COMMENT 'gameobject_template entry',")
    w('  `x` float NOT NULL,')
    w('  `y` float NOT NULL,')
    w('  `z` float NOT NULL,')
    w('  `o` float NOT NULL,')
    w('  PRIMARY KEY (`id`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('')
    w('CREATE TABLE IF NOT EXISTS `guild_garden_sprinkler_part` (')
    w('  `id` int unsigned NOT NULL,')
    w("  `entry` int unsigned NOT NULL COMMENT 'gameobject_template entry',")
    w("  `back` float NOT NULL COMMENT 'yards behind the bed''s first plot, away from the bed',")
    w("  `side` float NOT NULL COMMENT 'yards to the right, looking along the bed',")
    w("  `up` float NOT NULL COMMENT 'yards above the ground',")
    w("  `yaw` float NOT NULL COMMENT 'degrees; 0 faces along the bed',")
    w("  `pitch` float NOT NULL COMMENT 'degrees; tips the part forward',")
    w("  `roll` float NOT NULL COMMENT 'degrees',")
    w('  `scale` float NOT NULL,')
    w('  PRIMARY KEY (`id`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('')
    w('INSERT INTO `guild_garden_herb` (`seed`, `herb`, `young_entry`, `growing_entry`, `mature_entry`, `tier`, `expansion`, `bed_type`, `name`) VALUES')
    w(',\n'.join('(%d, %d, %d, %d, %d, %d, %d, %d, %s)' % (SEED_FIRST + n, h[1], YOUNG_FIRST + n, GROWING_FIRST + n, MATURE_FIRST + n, h[3], h[4], h[5], q(h[0]))
                 for n, h in enumerate(HERBS)) + ';')
    w('')
    w('-- Positions are only added, never overwritten, so plots moved with .garden plot stay put')
    w('INSERT IGNORE INTO `guild_garden_plot_position` (`id`, `bed`, `x`, `y`, `z`, `o`) VALUES')
    w(',\n'.join('(%d, %d, %.2f, %.2f, %.2f, %.3f)' % p for p in plots()) + ';')
    w('INSERT IGNORE INTO `guild_garden_spawn` (`entry`, `x`, `y`, `z`, `o`) VALUES')
    w('(%d, %.2f, %.2f, %.2f, %.3f),' % ((NPC_BOTANIST,) + BOTANIST))
    w('(%d, %.2f, %.2f, %.2f, %.3f);' % ((GO_BARREL,) + BARREL))
    w('-- Tuned in-game: change a row, then .garden sprinkler reload')
    w('INSERT IGNORE INTO `guild_garden_sprinkler_part` (`id`, `entry`, `back`, `side`, `up`, `yaw`, `pitch`, `roll`, `scale`) VALUES')
    w(',\n'.join('(%d, %d, %.2f, %.2f, %.2f, %.1f, %.1f, %.1f, %.2f)' % p for p in SPRINKLER_PARTS) + ';')
    w('INSERT IGNORE INTO `guild_garden_decor` (`id`, `entry`, `x`, `y`, `z`, `o`) VALUES')
    w(',\n'.join('(%d, %d, %.3f, %.3f, %.3f, %.3f)' % ((i + 1,) + d) for i, d in enumerate(DECOR)) + ';')
    w('')

    # Objects
    gcols = '`entry`, `type`, `displayId`, `name`, `size`, `Data0`, `Data1`, `Data2`, `Data3`, `Data4`, `Data5`, `ScriptName`'
    w('DELETE FROM `gameobject_template` WHERE `entry` BETWEEN 952000 AND 952399;')
    w('INSERT INTO `gameobject_template` (%s) VALUES' % gcols)
    objs = [
        (GO_MOUND_DRY, 10, 4951, 'Garden Plot', 0.8, 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'),
        (GO_MOUND_WET, 10, 49, 'Garden Plot', 0.3, 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'),
        (GO_SPROUT, 10, 267, 'Seedling', 0.18, 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'),
        (GO_BARREL, 10, 7483, 'Rain Barrel', 1.0, 0, 0, 0, 0, 0, 0, 'go_guild_garden_barrel'),
    ]
    for n, h in enumerate(HERBS):
        objs.append((YOUNG_FIRST + n, 10, h[6], h[0], round(h[7] * YOUNG_SCALE, 3), 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'))
        objs.append((GROWING_FIRST + n, 10, h[6], h[0], round(h[7] * GROWING_SCALE, 3), 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'))
        # A herb node: the herb's own lock (skill and skill-ups), the garden's loot, used up when looted
        objs.append((MATURE_FIRST + n, 3, h[6], h[0], h[7], h[8], MATURE_FIRST + n, 0, 1, 1, 1, 'go_guild_garden_crop'))
    for entry, name, display, lock, _item in LOTUSES:
        objs.append((entry, 3, display, name, 1.0, lock, entry, 0, 1, 1, 1, 'go_guild_garden_crop'))
    for entry, name, display in SPRINKLER_OBJECTS:
        objs.append((entry, 5, display, name, 1.0, 0, 0, 0, 0, 0, 0, ''))
    objs.sort()
    w(',\n'.join('(%d, %d, %d, %s, %s, %d, %d, %d, %d, %d, %d, %s)' % (o[0], o[1], o[2], q(o[3]), o[4], o[5], o[6], o[7], o[8], o[9], o[10], q(o[11])) for o in objs) + ';')
    w('')
    w('DELETE FROM `gameobject_loot_template` WHERE `Entry` BETWEEN 952200 AND 952299;')
    w('INSERT INTO `gameobject_loot_template` (`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, `GroupId`, `MinCount`, `MaxCount`, `Comment`) VALUES')
    # A Lotus comes through a reference, so gathering companions (mod-companion-auras) don't see it as
    # the node's main item and give a second one; the crop's herbs are added by the module.
    # The reference ids must not be gameobject loot ids: the core looks references up in the
    # gameobject loot store when it checks for quest loot, and a match with itself loops forever.
    w(',\n'.join(['(%d, %d, 0, 100, 0, 1, 0, 2, 4, %s)' % (MATURE_FIRST + n, h[1], q('Guild garden: ' + h[0])) for n, h in enumerate(HERBS)]
                  + ['(%d, %d, %d, 100, 0, 1, 0, 1, 1, %s)' % (entry, entry + LOTUS_REF_OFFSET, entry + LOTUS_REF_OFFSET, q('Guild garden: ' + name)) for entry, name, _d, _l, item in LOTUSES]) + ';')
    w('DELETE FROM `reference_loot_template` WHERE `Entry` BETWEEN 952990 AND 952999;')
    w('INSERT INTO `reference_loot_template` (`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, `GroupId`, `MinCount`, `MaxCount`, `Comment`) VALUES')
    w(',\n'.join('(%d, %d, 0, 100, 0, 1, 0, 1, 1, %s)' % (entry + LOTUS_REF_OFFSET, item, q('Guild garden: ' + name)) for entry, name, _d, _l, item in LOTUSES) + ';')
    w('')

    # Items
    w('DELETE FROM `item_template` WHERE `entry` BETWEEN 952000 AND 952199;')
    w('INSERT INTO `item_template` (`entry`, `class`, `subclass`, `name`, `displayid`, `Quality`, `BuyCount`, `BuyPrice`, `SellPrice`, `ItemLevel`, `maxcount`, `stackable`, `bonding`, `spellid_1`, `spelltrigger_1`, `spellcharges_1`, `description`, `Material`) VALUES')
    items = ['(%d, 0, 8, %s, %d, 1, 1, 500, 0, 1, 1, 1, 1, %d, 0, %d, %s, 1)' % (ITEM_CAN, q('Guild Watering Can'), CAN_DISPLAY, SPELL_WATER_GARDEN, CAN_CHARGES,
             q('Waters your guild garden. Refill it at the rain barrel beside the garden.'))]
    for n, h in enumerate(HERBS):
        price = 100 if h[0] in STARTER_SEEDS else 0
        items.append('(%d, 7, 11, %s, %d, %d, 1, %d, %d, 5, 0, 20, 0, 0, 0, 0, %s, 2)' % (SEED_FIRST + n, q(h[0] + ' Seed'), SEED_DISPLAY, SEED_QUALITY[h[3]], price, 5, q('Plant it in a guild garden plot.')))
    items.append('(%d, 7, 11, %s, %d, 1, 1, 0, 10, 10, 0, 20, 0, 0, 0, 0, %s, -1)' % (ITEM_SAP, q('Garden Sap'), SAP_DISPLAY,
                 q('Drips from a freshly harvested garden crop. Used in splicing and fertiliser.')))
    items.append('(%d, 15, 4, %s, %d, 2, 1, 0, 500, 40, 0, 1, 0, 0, 0, 0, %s, 1)' % (ITEM_KNIFE, q('Grafting Knife'), KNIFE_DISPLAY,
                 q('Carried while splicing: a 15% chance to keep the Garden Sap.')))
    for n, (item_id, name, _sid, _rank, _reagents, desc) in enumerate(FERTILISERS):
        items.append('(%d, 7, 11, %s, %d, %d, 1, 0, 25, 20, 0, 20, 0, 0, 0, 0, %s, -1)' % (item_id, q(name), FERTILISER_DISPLAY, FERTILISER_QUALITY[n], q(desc)))
    for item_id, name, _sid, _rank, _reagents, days, display, quality in SPRINKLERS:
        items.append('(%d, 7, 3, %s, %d, %d, 1, 0, %d, 30, 0, 5, 0, 0, 0, 0, %s, 1)' % (item_id, q(name), display, quality, 500 * days,
                     q('Keeps one bed of your guild garden watered for %d day%s.' % (days, '' if days == 1 else 's'))))
    for item_id, name, _sid, _rank, _reagents, bonus, quality in SHEARS:
        items.append('(%d, 15, 4, %s, %d, %d, 1, 0, %d, 40, 0, 1, 0, 0, 0, 0, %s, 1)' % (item_id, q(name), SHEARS_DISPLAY, quality, 500 * bonus,
                     q('Carried while harvesting the guild garden: +%d%% chance of a seed back.' % bonus)))
    w(',\n'.join(items) + ';')
    # Recipes are used up once learned (charges -1), like the game's own
    # Outland and Northrend recipes can't be used before their stage (item_guild_garden_recipe)
    w('INSERT INTO `item_template` (`entry`, `class`, `subclass`, `name`, `displayid`, `Quality`, `BuyCount`, `BuyPrice`, `SellPrice`, `ItemLevel`, `stackable`, `bonding`, `RequiredSkill`, `RequiredSkillRank`, `requiredspell`, `spellid_1`, `spelltrigger_1`, `spellcharges_1`, `spellcooldown_1`, `spellid_2`, `spelltrigger_2`, `spellcooldown_2`, `description`, `Material`, `ScriptName`) VALUES')
    w(',\n'.join('(%d, 9, 0, %s, %d, 2, 1, %d, %d, 10, 1, 0, %d, %d, %d, 483, 0, -1, -1, %d, 6, -1, %s, -1, %s)' % (rec[0], q(rec[1]), RECIPE_DISPLAY, rec[5], rec[5] // 4, rec[3], rec[4], rec[6], rec[2], q(rec[7]),
                  q('item_guild_garden_recipe' if rec[0] in RECIPE_EXPANSION else ''))
                  for rec in RECIPES) + ';')
    w('DELETE FROM `item_dbc` WHERE `ID` BETWEEN 952000 AND 952199;')
    w('INSERT INTO `item_dbc` (`ID`, `ClassID`, `SubclassID`, `Sound_Override_Subclassid`, `Material`, `DisplayInfoID`, `InventoryType`, `SheatheType`) VALUES')
    w(',\n'.join(['(%d, 0, 8, -1, 1, %d, 0, 0)' % (ITEM_CAN, CAN_DISPLAY)] + ['(%d, 7, 11, -1, 2, %d, 0, 0)' % (SEED_FIRST + n, SEED_DISPLAY) for n, h in enumerate(HERBS)]
                  + ['(%d, 7, 11, -1, -1, %d, 0, 0)' % (ITEM_SAP, SAP_DISPLAY), '(%d, 15, 4, -1, 1, %d, 0, 0)' % (ITEM_KNIFE, KNIFE_DISPLAY)]
                  + ['(%d, 7, 11, -1, -1, %d, 0, 0)' % (f[0], FERTILISER_DISPLAY) for f in FERTILISERS]
                  + ['(%d, 7, 3, -1, 1, %d, 0, 0)' % (sp[0], sp[6]) for sp in SPRINKLERS]
                  + ['(%d, 15, 4, -1, 1, %d, 0, 0)' % (sh[0], SHEARS_DISPLAY) for sh in SHEARS]
                  + ['(%d, 9, 0, -1, -1, %d, 0, 0)' % (rec[0], RECIPE_DISPLAY) for rec in RECIPES]) + ';')
    w('')

    # Botanist
    w('DELETE FROM `creature_template` WHERE `entry` = %d;' % NPC_BOTANIST)
    w('INSERT INTO `creature_template` (`entry`, `name`, `subname`, `minlevel`, `maxlevel`, `faction`, `npcflag`, `unit_class`, `unit_flags`, `type`, `flags_extra`, `ScriptName`) VALUES')
    w("(%d, 'Fern Greenbough', 'Guild Botanist', 80, 80, 35, 129, 1, 768, 7, 2, 'npc_guild_garden_botanist');" % NPC_BOTANIST)
    w('DELETE FROM `creature_template_model` WHERE `CreatureID` = %d;' % NPC_BOTANIST)
    w('INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`)')
    w('SELECT %d, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, 0 FROM `creature_template_model` WHERE `CreatureID` = 28704;' % NPC_BOTANIST)
    # Three lists, picked by the player's progression stage: classic, + Outland, + Northrend recipes
    w('DELETE FROM `npc_vendor` WHERE `entry` BETWEEN 952000 AND 952002;')
    w('INSERT INTO `npc_vendor` (`entry`, `slot`, `item`, `maxcount`, `incrtime`, `ExtendedCost`) VALUES')
    vend = [ITEM_CAN] + [SEED_FIRST + n for n, h in enumerate(HERBS) if h[0] in STARTER_SEEDS] + [rec[0] for rec in RECIPES]
    vrows = []
    for entry, expansion in VENDOR_LISTS:
        items = [v for v in vend if RECIPE_EXPANSION.get(v, 0) <= expansion]
        vrows += ['(%d, %d, %d, 0, 0, 0)' % (entry, i, v) for i, v in enumerate(items)]
    w(',\n'.join(vrows) + ';')
    w('')

    # Gossip texts
    w('DELETE FROM `npc_text` WHERE `ID` IN (952000, 952001, 952002);')
    w('INSERT INTO `npc_text` (`ID`, `text0_0`, `Probability0`) VALUES')
    w("(952000, 'Dark, well-turned soil, ready for whatever the guild cares to grow.', 1),")
    w("(952001, 'Rainwater for the guild garden. Fill your watering can here.', 1),")
    w("(952002, 'Good soil, clean water and a little patience. What can I do for the guild today?', 1);")
    w('')

    # Spells
    w('DELETE FROM `spell_dbc` WHERE `ID` BETWEEN 952000 AND 952299;')
    w('INSERT INTO `spell_dbc` VALUES')
    w(',\n'.join(spell_sql(spell, rows)) + ';')
    w('DELETE FROM `skilllineability_dbc` WHERE `ID` BETWEEN 952000 AND 952299;')
    w('INSERT INTO `skilllineability_dbc` (`ID`, `SkillLine`, `Spell`, `RaceMask`, `ClassMask`, `ExcludeRace`, `ExcludeClass`, `MinSkillLineRank`, `SupercededBySpell`, `AcquireMethod`, `TrivialSkillLineRankHigh`, `TrivialSkillLineRankLow`, `CharacterPoints_1`, `CharacterPoints_2`) VALUES')
    sla = ability_rows(SLAStub())
    w(',\n'.join('(' + ', '.join(str(v) for v in struct.unpack('<14i', bytes(r))) + ')' for r in sla) + ';')
    w('DELETE FROM `spell_script_names` WHERE `spell_id` BETWEEN 952000 AND 952299;')
    w('INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES')
    names = [(SPELL_WATER_BED, 'spell_guild_garden_water'), (SPELL_WATER_GARDEN, 'spell_guild_garden_water'),
             (SPELL_REFILL, 'spell_guild_garden_refill'), (SPELL_PLANT, 'spell_guild_garden_plant'),
             (SPELL_FERTILISE, 'spell_guild_garden_fertilise'), (SPELL_INSTALL_SPRINKLER, 'spell_guild_garden_sprinkler')]
    index = {h[0]: n for n, h in enumerate(HERBS)}
    names += [(SPLICE_FIRST + index[sp[0]], 'spell_guild_garden_splice') for sp in SPLICES]
    w(',\n'.join("(%d, '%s')" % n for n in names) + ';')
    w('')
    w('-- Splicing recipes in discovery order')
    w('DROP TABLE IF EXISTS `guild_garden_splice`;')
    w('CREATE TABLE `guild_garden_splice` (')
    w('  `spell` int unsigned NOT NULL,')
    w('  `step` int unsigned NOT NULL COMMENT \'order on the chart: discovering looks one and two steps on\',')
    w('  `seed` int unsigned NOT NULL COMMENT \'seed it makes\',')
    w('  PRIMARY KEY (`spell`)')
    w(') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;')
    w('INSERT INTO `guild_garden_splice` (`spell`, `step`, `seed`) VALUES')
    w(',\n'.join('(%d, %d, %d)' % (SPLICE_FIRST + index[sp[0]], n + 1, SEED_FIRST + index[sp[0]]) for n, sp in enumerate(SPLICES)) + ';')

    with open(path, 'w', newline='\n') as f:
        f.write('\n'.join(L) + '\n')
    print('Wrote %s' % path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--mpq', action='append', required=True, help='custom patch MPQ, oldest first (repeat)')
    ap.add_argument('--out', help='patch MPQ to write')
    ap.add_argument('--sql', action='store_true', help='rewrite data/sql/db-world/mod_guild_garden_world.sql')
    args = ap.parse_args()

    work = tempfile.mkdtemp()
    for name in ('Spell.dbc', 'Item.dbc', 'SkillLineAbility.dbc'):
        extract_newest(args.mpq, name, os.path.join(work, name))

    spell = Dbc(os.path.join(work, 'Spell.dbc'))
    item = Dbc(os.path.join(work, 'Item.dbc'))
    srows = spell_rows(spell)

    if args.sql:
        write_sql(spell, srows, os.path.join(HERE, '..', 'data', 'sql', 'db-world', 'mod_guild_garden_world.sql'))

    if args.out:
        # Earlier garden rows outside today's set (an old test build) are dropped
        # Garden rows from an earlier build are replaced; ones no longer made are dropped
        keep = {spell.u(r, 0) for r in srows}
        spell.recs = [r for r in spell.recs if not (952000 <= spell.u(r, 0) <= 952299) or spell.u(r, 0) in keep]
        for r in srows:
            put(spell, r)
        for r in item_rows(item):
            put(item, r)
        sla = Dbc(os.path.join(work, 'SkillLineAbility.dbc'))
        arows = ability_rows(sla)
        keep = {sla.u(r, 0) for r in arows}
        sla.recs = [r for r in sla.recs if not (952000 <= sla.u(r, 0) <= 952299) or sla.u(r, 0) in keep]
        for r in arows:
            put(sla, r)
        spell.save(os.path.join(work, 'Spell.out'))
        item.save(os.path.join(work, 'Item.out'))
        sla.save(os.path.join(work, 'SkillLineAbility.out'))
        pack(args.out, [(os.path.join(work, 'Spell.out'), 'Spell.dbc'), (os.path.join(work, 'Item.out'), 'Item.dbc'),
                        (os.path.join(work, 'SkillLineAbility.out'), 'SkillLineAbility.dbc')])
        print('Wrote %s' % args.out)


if __name__ == '__main__':
    main()
