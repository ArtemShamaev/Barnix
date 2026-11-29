/* Barnocraft 3D for Barnix: block and item tables, recipes (from Barnocraft-asm: blocks.inc, items.inc). */
enum { AIR, GRASS, DIRT, STONE, WOOD, GLASS, LEAVES, BEDROCK, COAL_ORE, IRON_ORE, SAND, PLANKS, COBBLE, BRICKS, GRAVEL, SNOW, WATER,
       TORCH, CTABLE, FURNACE, FURNACE_ON, WOOL0, BED0 = 26, FLOWER0 = 31, NBLOCK = 35 };
enum { STICK = 64, COALI, INGOT, DYE0, TOOL0 = 71, RAWMEAT = 83, COOKMEAT, RAWMUTTON, COOKMUTTON, NITEM = 87 };

static const unsigned char block_tiles[NBLOCK][3] = {
    {0, 0, 0}, {0, 1, 2}, {2, 2, 2}, {3, 3, 3}, {5, 4, 5}, {6, 6, 6}, {7, 7, 7}, {8, 8, 8}, {9, 9, 9}, {10, 10, 10},
    {11, 11, 11}, {12, 12, 12}, {13, 13, 13}, {14, 14, 14}, {15, 15, 15}, {16, 16, 16}, {17, 17, 17}, {25, 24, 24}, {26, 27, 12},
    {28, 28, 28}, {28, 28, 28}, {31, 31, 31}, {32, 32, 32}, {33, 33, 33}, {34, 34, 34}, {35, 35, 35},
    {36, 31, 12}, {37, 32, 12}, {38, 33, 12}, {39, 34, 12}, {40, 35, 12}, {41, 41, 41}, {42, 42, 42}, {43, 43, 43}, {44, 44, 44}};
static const char *const block_names[NBLOCK] = {"Air", "Grass", "Dirt", "Stone", "Log", "Glass", "Leaves", "Bedrock", "Coal Ore", "Iron Ore",
    "Sand", "Planks", "Cobblestone", "Bricks", "Gravel", "Snow", "Water", "Torch", "Crafting Table", "Furnace", "Furnace",
    "White Wool", "Red Wool", "Yellow Wool", "Blue Wool", "Pink Wool", "White Bed", "Red Bed", "Yellow Bed", "Blue Bed", "Pink Bed",
    "Red Flower", "Yellow Flower", "Blue Flower", "Pink Flower"};
static const char *const item_names[] = {"Stick", "Coal", "Iron Ingot", "Red Dye", "Yellow Dye", "Blue Dye", "Pink Dye",
    "Wooden Pickaxe", "Wooden Axe", "Wooden Shovel", "Wooden Sword", "Stone Pickaxe", "Stone Axe", "Stone Shovel", "Stone Sword",
    "Iron Pickaxe", "Iron Axe", "Iron Shovel", "Iron Sword", "Raw Pork", "Cooked Pork", "Raw Mutton", "Cooked Mutton"};
/* mining: hardness in tenths of a second by hand, tool class (1 pickaxe, 2 axe, 3 shovel), pickaxe tier + 1 needed for a drop */
static const unsigned char blk_hard[NBLOCK] = {0, 6, 5, 40, 20, 3, 2, 255, 40, 50, 5, 12, 40, 40, 6, 2, 0, 0, 15, 35, 35, 8, 8, 8, 8, 8, 4, 4, 4, 4, 4, 0, 0, 0, 0};
static const unsigned char blk_class[NBLOCK] = {0, 3, 3, 1, 2, 0, 0, 0, 1, 1, 3, 2, 1, 1, 3, 3, 0, 0, 2, 1, 1};
static const unsigned char blk_req[NBLOCK] = {0, 0, 0, 1, 0, 0, 0, 0, 1, 2, 0, 0, 1, 1};
static const unsigned char tier_speed[3] = {2, 4, 6};
static const unsigned short tier_dur[3] = {60, 132, 250};
static const unsigned char tool_dmg[12] = {3, 4, 2, 5, 4, 5, 3, 6, 5, 6, 4, 8};   /* damage to mobs, per tool */

static int block_drop(int b)
{
    switch (b) {
    case GRASS: return DIRT; case STONE: return COBBLE; case COAL_ORE: return COALI; case FURNACE_ON: return FURNACE;
    case GLASS: case LEAVES: case WATER: case AIR: case BEDROCK: return 0;
    default: return b;
    }
}
static int is_solid(int b) { return b != AIR && b != WATER && b != TORCH && !(b >= FLOWER0 && b < FLOWER0 + 4); }
static int is_clear(int b) { return b == AIR || b == GLASS || b == LEAVES || b == WATER || b == TORCH || (b >= FLOWER0 && b < FLOWER0 + 4) || (b >= BED0 && b < BED0 + 5); }
static int is_cutout(int b) { return b == GLASS || b == LEAVES || b == TORCH || (b >= FLOWER0 && b < FLOWER0 + 4); }
static int tool_class_of(int id) { return id >= TOOL0 && id < TOOL0 + 12 ? 1 + (id - TOOL0) % 4 : 0; }   /* 1 pick, 2 axe, 3 shovel, 4 sword */
static int tool_tier_of(int id) { return (id - TOOL0) / 4; }
static int item_tile(int id) { return id < 64 ? block_tiles[id < NBLOCK ? id : 0][1] : id; }
static const char *id_name(int id) { return id < 64 ? (id < NBLOCK ? block_names[id] : "?") : id - 64 < (int)(sizeof(item_names) / sizeof(item_names[0])) ? item_names[id - 64] : "?"; }
static int max_stack(int id) { return id >= TOOL0 && id < TOOL0 + 12 ? 1 : 64; }

/* recipes: width, height, 3x3 pattern (row-major), result, count */
typedef struct { unsigned char w, h, pat[9], out, n; } Recipe;
#define TS(m, first) \
    {3, 3, {m, m, m, 0, STICK, 0, 0, STICK, 0}, first, 1}, {2, 3, {m, m, 0, m, STICK, 0, 0, STICK, 0}, first + 1, 1}, \
    {2, 3, {m, m, 0, STICK, m, 0, STICK, 0, 0}, first + 1, 1}, {1, 3, {m, 0, 0, STICK, 0, 0, STICK, 0, 0}, first + 2, 1}, {1, 3, {m, 0, 0, m, 0, 0, STICK, 0, 0}, first + 3, 1}
#define BEDR(c) {3, 2, {WOOL0 + c, WOOL0 + c, WOOL0 + c, PLANKS, PLANKS, PLANKS, 0, 0, 0}, BED0 + c, 1}
#define DYER(c) {1, 1, {FLOWER0 + c, 0, 0, 0, 0, 0, 0, 0, 0}, DYE0 + c, 2}, {2, 1, {DYE0 + c, WOOL0, 0, 0, 0, 0, 0, 0, 0}, WOOL0 + c + 1, 1}, \
                {2, 1, {WOOL0, DYE0 + c, 0, 0, 0, 0, 0, 0, 0}, WOOL0 + c + 1, 1}
static const Recipe recipes[] = {
    {1, 1, {WOOD, 0, 0, 0, 0, 0, 0, 0, 0}, PLANKS, 4}, {1, 2, {PLANKS, 0, 0, PLANKS, 0, 0, 0, 0, 0}, STICK, 4},
    {2, 2, {PLANKS, PLANKS, 0, PLANKS, PLANKS, 0, 0, 0, 0}, CTABLE, 1}, {1, 2, {COALI, 0, 0, STICK, 0, 0, 0, 0, 0}, TORCH, 4},
    {3, 3, {COBBLE, COBBLE, COBBLE, COBBLE, 0, COBBLE, COBBLE, COBBLE, COBBLE}, FURNACE, 1},
    TS(PLANKS, TOOL0), TS(COBBLE, TOOL0 + 4), TS(INGOT, TOOL0 + 8),
    BEDR(0), BEDR(1), BEDR(2), BEDR(3), BEDR(4), DYER(0), DYER(1), DYER(2), DYER(3),
};
#define NRECIPES ((int)(sizeof(recipes) / sizeof(recipes[0])))
/* fuel burn seconds and smelting results */
static int fuel_time(int id) { return id == COALI || id == COAL_ORE ? 80 : id == WOOD || id == PLANKS || id == CTABLE ? 15 : id == STICK ? 5 : 0; }
static int smelt_result(int id) { return id == IRON_ORE ? INGOT : id == COBBLE ? STONE : id == SAND ? GLASS : id == RAWMEAT ? COOKMEAT : id == RAWMUTTON ? COOKMUTTON : 0; }
