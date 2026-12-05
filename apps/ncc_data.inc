/* NoCubeCraft for Barnix: materials, items, tools and recipes (a subset of NoCubeCraft's own). Included by nocubecraft.c. */
enum { M_AIR, M_GRASS, M_DIRT, M_STONE, M_SAND, M_COAL, M_IRON, M_PLANKS, M_WOOD, M_LEAVES, M_SNOW, M_BRICKS, M_DIAMOND, M_SANDSTONE,
       M_GRAVEL, M_CLAY, M_ICE, M_CACTUS, M_BEDROCK, M_COBBLE, M_WATER, M_CTABLE, M_FURNACE, NMAT };
enum { IT_STICK = 32, IT_COAL, IT_INGOT, IT_DIAMOND, IT_TOOL0 /* 36..51: tier * 4 + kind */, NITEM = 52 };
enum { TX_GRASS, TX_DIRT, TX_STONE, TX_SAND, TX_PLANKS, TX_BARK, TX_LEAVES, TX_SNOW, TX_BRICKS, TX_SANDSTONE, TX_GRAVEL, TX_CLAY, TX_ICE,
       TX_CACTUS, TX_COAL, TX_IRON, TX_DIAMOND, TX_BEDROCK, TX_COBBLE, TX_WATER, TX_WOODTOP, TX_CTOP, TX_CSIDE, TX_FURNACE, NTEX };
enum { SP_STICK, SP_COAL, SP_INGOT, SP_DIAMOND, SP_TOOL0, NSPRITE = 20 };
#define TEXELS 32

/* top, side, bottom texture */
static const unsigned char mat_tex[NMAT][3] = {
    {0, 0, 0}, {TX_GRASS, TX_DIRT, TX_DIRT}, {TX_DIRT, TX_DIRT, TX_DIRT}, {TX_STONE, TX_STONE, TX_STONE}, {TX_SAND, TX_SAND, TX_SAND},
    {TX_COAL, TX_COAL, TX_COAL}, {TX_IRON, TX_IRON, TX_IRON}, {TX_PLANKS, TX_PLANKS, TX_PLANKS}, {TX_WOODTOP, TX_BARK, TX_WOODTOP},
    {TX_LEAVES, TX_LEAVES, TX_LEAVES}, {TX_SNOW, TX_SNOW, TX_SNOW}, {TX_BRICKS, TX_BRICKS, TX_BRICKS}, {TX_DIAMOND, TX_DIAMOND, TX_DIAMOND},
    {TX_SANDSTONE, TX_SANDSTONE, TX_SANDSTONE}, {TX_GRAVEL, TX_GRAVEL, TX_GRAVEL}, {TX_CLAY, TX_CLAY, TX_CLAY}, {TX_ICE, TX_ICE, TX_ICE},
    {TX_CACTUS, TX_CACTUS, TX_CACTUS}, {TX_BEDROCK, TX_BEDROCK, TX_BEDROCK}, {TX_COBBLE, TX_COBBLE, TX_COBBLE}, {TX_WATER, TX_WATER, TX_WATER},
    {TX_CTOP, TX_CSIDE, TX_PLANKS}, {TX_COBBLE, TX_FURNACE, TX_COBBLE}};
/* average colour of a material from far away (0..255) */
static const unsigned char mat_rgb[NMAT][3] = {
    {0, 0, 0}, {104, 140, 56}, {110, 88, 62}, {112, 110, 106}, {206, 188, 134}, {80, 80, 82}, {132, 112, 100}, {132, 100, 62}, {96, 76, 50},
    {60, 110, 34}, {236, 244, 252}, {150, 90, 78}, {100, 190, 190}, {200, 170, 108}, {130, 124, 112}, {164, 120, 96}, {150, 200, 230},
    {60, 110, 40}, {46, 46, 48}, {100, 102, 108}, {46, 100, 176}, {132, 100, 62}, {100, 102, 108}};
static const char *const mat_name[NMAT] = {"Воздух", "Трава", "Земля", "Камень", "Песок", "Угольная руда", "Железная руда", "Доски", "Бревно", "Листва",
    "Снег", "Каменный кирпич", "Алмазная руда", "Песчаник", "Гравий", "Глина", "Лёд", "Кактус", "Коренная порода", "Булыжник", "Вода", "Верстак", "Печь"};
static const char *const item_name_tab[NITEM - 32] = {"Палка", "Уголь", "Железный слиток", "Алмаз",
    "Деревянная кирка", "Деревянный топор", "Деревянная лопата", "Деревянный меч", "Каменная кирка", "Каменный топор", "Каменная лопата", "Каменный меч",
    "Железная кирка", "Железный топор", "Железная лопата", "Железный меч", "Алмазная кирка", "Алмазный топор", "Алмазная лопата", "Алмазный меч"};
/* seconds to dig one 25 cm cell by hand (NoCubeCraft's table) */
static const float dig_sec[NMAT] = {0, 0.012f, 0.012f, 0.12f, 0.012f, 0.12f, 0.12f, 0.04f, 0.04f, 0.004f, 0.012f, 0.12f, 0.2f, 0.06f, 0.012f, 0.012f, 0.06f, 0.02f, 1, 0.12f, 0, 0.04f, 0.12f};
enum { K_PICK, K_AXE, K_SHOVEL, K_SWORD };
static int mat_tool(int m)
{
    switch (m) {
    case M_STONE: case M_BRICKS: case M_COAL: case M_IRON: case M_DIAMOND: case M_SANDSTONE: case M_ICE: case M_COBBLE: case M_BEDROCK: case M_FURNACE: return K_PICK;
    case M_WOOD: case M_PLANKS: case M_LEAVES: case M_CACTUS: case M_CTABLE: return K_AXE;
    default: return K_SHOVEL;
    }
}
static const float tool_speed[4] = {2, 3, 5, 7};
static const int tool_durability[4] = {1500, 4000, 15000, 50000};
static int is_tool(int id) { return id >= IT_TOOL0 && id < IT_TOOL0 + 16; }
static int tool_kind(int id) { return (id - IT_TOOL0) % 4; }
static int tool_tier(int id) { return (id - IT_TOOL0) / 4; }
static int tool_max(int id) { return is_tool(id) ? tool_durability[tool_tier(id)] : 0; }
static int max_stack(int id) { return is_tool(id) ? 1 : 999; }
static const char *id_name(int id) { return id < NMAT ? mat_name[id] : id >= 32 && id < NITEM ? item_name_tab[id - 32] : "?"; }
/* what a dug cell gives, given the pickaxe tier in hand (-1 none); 0 means nothing */
static int mined_item(int m, int pick)
{
    switch (m) {
    case M_GRASS: case M_DIRT: return M_DIRT;
    case M_STONE: case M_COBBLE: return M_COBBLE;
    case M_COAL: return IT_COAL;
    case M_IRON: return pick >= 1 ? M_IRON : 0;
    case M_DIAMOND: return pick >= 2 ? IT_DIAMOND : 0;
    case M_BEDROCK: case M_WATER: case M_AIR: case M_LEAVES: return 0;
    default: return m;
    }
}

static int smelt_of(int id) { return id == M_IRON ? IT_INGOT : id == M_COBBLE ? M_STONE : 0; }
static float fuel_of(int id) { return id == IT_COAL ? 8 : id == M_WOOD || id == M_PLANKS || id == M_CTABLE ? 1.5f : id == IT_STICK ? 0.5f : 0; }   /* items smelted per fuel item */

/* recipes: width, height, pattern (row-major, stride 3), result, count */
typedef struct { unsigned char w, h, pat[9], out, n; } Recipe;
#define ST IT_STICK
#define TS(m, first) \
    {3, 3, {m, m, m, 0, ST, 0, 0, ST, 0}, first, 1}, {2, 3, {m, m, 0, m, ST, 0, 0, ST, 0}, first + 1, 1}, \
    {2, 3, {m, m, 0, ST, m, 0, ST, 0, 0}, first + 1, 1}, {1, 3, {m, 0, 0, ST, 0, 0, ST, 0, 0}, first + 2, 1}, {1, 3, {m, 0, 0, m, 0, 0, ST, 0, 0}, first + 3, 1}
static const Recipe recipes[] = {
    {1, 1, {M_WOOD}, M_PLANKS, 4}, {1, 2, {M_PLANKS, 0, 0, M_PLANKS}, IT_STICK, 4}, {2, 2, {M_PLANKS, M_PLANKS, 0, M_PLANKS, M_PLANKS}, M_CTABLE, 1},
    {3, 3, {M_COBBLE, M_COBBLE, M_COBBLE, M_COBBLE, 0, M_COBBLE, M_COBBLE, M_COBBLE, M_COBBLE}, M_FURNACE, 1},
    {2, 2, {M_STONE, M_STONE, 0, M_STONE, M_STONE}, M_BRICKS, 4}, {2, 2, {M_SAND, M_SAND, 0, M_SAND, M_SAND}, M_SANDSTONE, 4},
    {1, 1, {M_STONE}, M_COBBLE, 1},
    TS(M_PLANKS, IT_TOOL0), TS(M_COBBLE, IT_TOOL0 + 4), TS(IT_INGOT, IT_TOOL0 + 8), TS(IT_DIAMOND, IT_TOOL0 + 12),
};
#define NRECIPES ((int)(sizeof(recipes) / sizeof(recipes[0])))
