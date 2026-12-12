#!/usr/bin/env python3
"""
mod-guild-garden: client patch and world SQL.

The 3.3.5a client needs the garden's spells (watering, refilling) in Spell.dbc and its items (seeds,
the Guild Watering Can) in Item.dbc. A patch MPQ replaces whole files, so the patch starts from the
newest copy of each file the client already loads from your custom patches, keeping their changes.
Give every custom patch MPQ, oldest first; the newest copy of each file wins:

    python3 tools/build_patch.py --mpq patch-enUS-4.MPQ --mpq patch-enUS-5.MPQ --mpq patch-enUS-6.MPQ \
        --out patch-enUS-7.MPQ --sql

--out writes the patch (Spell.dbc and Item.dbc, with the garden's rows appended after
the file's own rows, which keep their order). Run on a patch that already holds the garden's rows, it replaces them
where they are. --sql rewrites data/sql/db-world/mod_guild_garden_world.sql from the same Spell.dbc.

Packing needs StormLib (libstorm). Point STORMLIB at it if it isn't next to this script.
"""

import argparse
import ctypes
import math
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

SEED_FIRST = 952100      # item entries
YOUNG_FIRST = 952100     # gameobject entries
MATURE_FIRST = 952200    # gameobject entries and their loot
GROWING_FIRST = 952300   # gameobject entries
ITEM_CAN = 952000
NPC_BOTANIST = 952000
GO_MOUND_DRY, GO_MOUND_WET, GO_SPROUT, GO_BARREL = 952000, 952001, 952002, 952003
SPELL_WATER_BED, SPELL_WATER_GARDEN, SPELL_REFILL, SPELL_PLANT = 952002, 952003, 952004, 952005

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
]

# Splash on a watered mound: instant spells cast at the mound, each borrowing a water spell's visual
# for its impact. GuildGarden.WaterSplashSpell picks one; try them with .garden splash <id>.
SPLASH_SPELLS = [
    (952006, 'Garden Splash', 4401),    # Sprinkling Purified Water
    (952007, 'Garden Splash', 9508),    # Give Water Bucket
    (952008, 'Garden Splash', 8642),    # Water Bolt
    (952009, 'Garden Splash', 7797),    # Gift of the Water Spirit
    (952010, 'Garden Splash', 9553),    # Blockade Explosion Bunny - Water
    (952011, 'Garden Splash', 14710),   # Toss Water
]

# Plot layout on GM Island: four beds of four plots in the bed area, then the pond and shaded beds
BED_AREA = ((16268.06, 16298.36, 14.99), (16285.24, 16317.02, 12.41))
POND = (16195.87, 16220.31, -1.28, 2.531)
SHADED = (16302.77, 16245.79, 24.86, 5.272)
BOTANIST = (16272.45, 16327.31, 13.61, 5.025)
PLOT_ORIENTATION = 6.217   # along the lodge wall: rows run this way, and every mound faces it
DECOR = [
    (186615, 16269.144, 16322.167, 14.022, PLOT_ORIENTATION),   # Water Buckets, by the Rain Barrel
    (180651, 16267.125, 16301.610, 14.825, PLOT_ORIENTATION),   # Shovel
    (161752, 16267.328, 16302.478, 14.726, PLOT_ORIENTATION),   # Tool Bucket
    (24538, 16271.544, 16328.334, 13.471, 4.890),  # Wooden Bench, behind the Botanist
    (180768, 16270.579, 16328.768, 13.394, PLOT_ORIENTATION),   # Lantern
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
    for bed in range(4):
        across = (bed - 1.5) * BED_SPACING           # away from the wall
        for p in range(4):
            along = (p - 1.5) * PLOT_SPACING         # along the wall
            x = cx + along * ca - across * sa
            y = cy + along * sa + across * ca
            t = (y - y1) / (y2 - y1)
            out.append((pid, bed + 1, x, y, z1 + (z2 - z1) * t, PLOT_ORIENTATION))
            pid += 1
    for bed, (x, y, z, o) in ((5, POND), (6, SHADED)):
        for p in range(2):
            out.append((pid, bed, x + (p - 0.5) * PLOT_SPACING, y, z, o))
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
    for sid, name, visual in SPLASH_SPELLS:
        r = bytearray(rows[0])
        spell.set(r, 0, sid)
        spell.set(r, 28, 1)             # instant
        spell.set(r, 31, 0)
        spell.set(r, 46, 13)            # any range
        spell.set(r, 86, 23)            # at a game object
        spell.set(r, 131, visual)
        spell.set(r, 136, spell.add_str(name))
        spell.set(r, 170, 0)
        rows.append(r)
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
    w("  `bed` tinyint unsigned NOT NULL COMMENT '1-4 normal, 5 pond, 6 shaded',")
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
        (GO_SPROUT, 10, 267, 'Seedling', 0.35, 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'),
        (GO_BARREL, 10, 7483, 'Rain Barrel', 1.0, 0, 0, 0, 0, 0, 0, 'go_guild_garden_barrel'),
    ]
    for n, h in enumerate(HERBS):
        objs.append((YOUNG_FIRST + n, 10, h[6], h[0], round(h[7] * YOUNG_SCALE, 3), 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'))
        objs.append((GROWING_FIRST + n, 10, h[6], h[0], round(h[7] * GROWING_SCALE, 3), 0, 0, 0, 0, 0, 0, 'go_guild_garden_plot'))
        # A herb node: the herb's own lock (skill and skill-ups), the garden's loot, used up when looted
        objs.append((MATURE_FIRST + n, 3, h[6], h[0], h[7], h[8], MATURE_FIRST + n, 0, 1, 1, 1, 'go_guild_garden_crop'))
    objs.sort()
    w(',\n'.join('(%d, %d, %d, %s, %s, %d, %d, %d, %d, %d, %d, %s)' % (o[0], o[1], o[2], q(o[3]), o[4], o[5], o[6], o[7], o[8], o[9], o[10], q(o[11])) for o in objs) + ';')
    w('')
    w('DELETE FROM `gameobject_loot_template` WHERE `Entry` BETWEEN 952200 AND 952299;')
    w('INSERT INTO `gameobject_loot_template` (`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, `GroupId`, `MinCount`, `MaxCount`, `Comment`) VALUES')
    w(',\n'.join('(%d, %d, 0, 100, 0, 1, 0, 2, 4, %s)' % (MATURE_FIRST + n, h[1], q('Guild garden: ' + h[0])) for n, h in enumerate(HERBS)) + ';')
    w('')

    # Items
    w('DELETE FROM `item_template` WHERE `entry` BETWEEN 952000 AND 952199;')
    w('INSERT INTO `item_template` (`entry`, `class`, `subclass`, `name`, `displayid`, `Quality`, `BuyCount`, `BuyPrice`, `SellPrice`, `ItemLevel`, `maxcount`, `stackable`, `bonding`, `spellid_1`, `spelltrigger_1`, `spellcharges_1`, `description`, `Material`) VALUES')
    items = ['(%d, 0, 8, %s, %d, 1, 1, 500, 0, 1, 1, 1, 1, %d, 0, %d, %s, 1)' % (ITEM_CAN, q('Guild Watering Can'), CAN_DISPLAY, SPELL_WATER_GARDEN, CAN_CHARGES,
             q('Waters your guild garden. Refill it at the rain barrel beside the garden.'))]
    for n, h in enumerate(HERBS):
        price = 100 if h[0] in STARTER_SEEDS else 0
        items.append('(%d, 7, 11, %s, %d, %d, 1, %d, %d, 5, 0, 20, 0, 0, 0, 0, %s, 2)' % (SEED_FIRST + n, q(h[0] + ' Seed'), SEED_DISPLAY, SEED_QUALITY[h[3]], price, 5, q('Plant it in a guild garden plot.')))
    w(',\n'.join(items) + ';')
    w('DELETE FROM `item_dbc` WHERE `ID` BETWEEN 952000 AND 952199;')
    w('INSERT INTO `item_dbc` (`ID`, `ClassID`, `SubclassID`, `Sound_Override_Subclassid`, `Material`, `DisplayInfoID`, `InventoryType`, `SheatheType`) VALUES')
    w(',\n'.join(['(%d, 0, 8, -1, 1, %d, 0, 0)' % (ITEM_CAN, CAN_DISPLAY)] + ['(%d, 7, 11, -1, 2, %d, 0, 0)' % (SEED_FIRST + n, SEED_DISPLAY) for n, h in enumerate(HERBS)]) + ';')
    w('')

    # Botanist
    w('DELETE FROM `creature_template` WHERE `entry` = %d;' % NPC_BOTANIST)
    w('INSERT INTO `creature_template` (`entry`, `name`, `subname`, `minlevel`, `maxlevel`, `faction`, `npcflag`, `unit_class`, `unit_flags`, `type`, `flags_extra`) VALUES')
    w("(%d, 'Fern Greenbough', 'Guild Botanist', 80, 80, 35, 128, 1, 768, 7, 2);" % NPC_BOTANIST)
    w('DELETE FROM `creature_template_model` WHERE `CreatureID` = %d;' % NPC_BOTANIST)
    w('INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`)')
    w('SELECT %d, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, 0 FROM `creature_template_model` WHERE `CreatureID` = 28704;' % NPC_BOTANIST)
    w('DELETE FROM `npc_vendor` WHERE `entry` = %d;' % NPC_BOTANIST)
    w('INSERT INTO `npc_vendor` (`entry`, `slot`, `item`, `maxcount`, `incrtime`, `ExtendedCost`) VALUES')
    vend = [(ITEM_CAN, 0)] + [(SEED_FIRST + n, 0) for n, h in enumerate(HERBS) if h[0] in STARTER_SEEDS]
    w(',\n'.join('(%d, %d, %d, 0, 0, 0)' % (NPC_BOTANIST, i, v[0]) for i, v in enumerate(vend)) + ';')
    w('')

    # Gossip texts
    w('DELETE FROM `npc_text` WHERE `ID` IN (952000, 952001);')
    w('INSERT INTO `npc_text` (`ID`, `text0_0`, `Probability0`) VALUES')
    w("(952000, 'Dark, well-turned soil, ready for whatever the guild cares to grow.', 1),")
    w("(952001, 'Rainwater for the guild garden. Fill your watering can here.', 1);")
    w('')

    # Spells
    w('DELETE FROM `spell_dbc` WHERE `ID` BETWEEN 952000 AND 952099;')
    w('DELETE FROM `skilllineability_dbc` WHERE `ID` BETWEEN 952000 AND 952099;')
    w('INSERT INTO `spell_dbc` VALUES')
    w(',\n'.join(spell_sql(spell, rows)) + ';')
    w('DELETE FROM `spell_script_names` WHERE `spell_id` BETWEEN 952000 AND 952099;')
    w('INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES')
    w("(%d, 'spell_guild_garden_water'),\n(%d, 'spell_guild_garden_water'),\n(%d, 'spell_guild_garden_refill'),\n(%d, 'spell_guild_garden_plant');" % (SPELL_WATER_BED, SPELL_WATER_GARDEN, SPELL_REFILL, SPELL_PLANT))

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
    for name in ('Spell.dbc', 'Item.dbc'):
        extract_newest(args.mpq, name, os.path.join(work, name))

    spell = Dbc(os.path.join(work, 'Spell.dbc'))
    item = Dbc(os.path.join(work, 'Item.dbc'))
    srows = spell_rows(spell)

    if args.sql:
        write_sql(spell, srows, os.path.join(HERE, '..', 'data', 'sql', 'db-world', 'mod_guild_garden_world.sql'))

    if args.out:
        # Earlier garden rows outside today's set (an old test build) are dropped
        keep = {r[0] for r in SPELLS} | {r[0] for r in SPLASH_SPELLS}
        spell.recs = [r for r in spell.recs if not (952000 <= spell.u(r, 0) <= 952099) or spell.u(r, 0) in keep]
        for r in srows:
            put(spell, r)
        for r in item_rows(item):
            put(item, r)
        spell.save(os.path.join(work, 'Spell.out'))
        item.save(os.path.join(work, 'Item.out'))
        pack(args.out, [(os.path.join(work, 'Spell.out'), 'Spell.dbc'), (os.path.join(work, 'Item.out'), 'Item.dbc')])
        print('Wrote %s' % args.out)


if __name__ == '__main__':
    main()
