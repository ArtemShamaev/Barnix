/* BS: Cities for Barnix: data tables, constants and game state. Included by bscities.c.
 * The balance numbers (costs, upkeep, radii, capacities, unlock populations, milestones) come from Defs.gd of the
 * Godot game. */
#define N 120
#define PI_F 3.14159265f
#define DAYS_PER_MONTH 30
#define ZONE_DEPTH 3
#define MAXB 3600
#define HS 0.25f                 /* world height of one terrain unit */

static const int DX[4] = {0, 1, 0, -1}, DZ[4] = {-1, 0, 1, 0};   /* N E S W */

/* ---------------------------------------------------------------- zones */
enum { Z_NONE, Z_RL, Z_RH, Z_CL, Z_CH, Z_IND, Z_OFF, Z_AGR, Z_COUNT };
typedef struct { const char *name, *shortn; char kind; unsigned int color; int cap, power, water, unlock; } ZoneDef;
static const ZoneDef zdef[Z_COUNT] = {
    {"", "", 0, 0, 0, 0, 0, 0},
    {"Жилая зона (низкая плотность)", "Жилая", 'r', 0x5fd35f, 4, 1, 1, 0},
    {"Жилая зона (высокая плотность)", "Жилая+", 'r', 0x1f9a3a, 14, 2, 2, 400},
    {"Торговля (низкая плотность)", "Торговля", 'c', 0x4fa3ff, 5, 2, 1, 0},
    {"Торговля (высокая плотность)", "Торговля+", 'c', 0x2058d0, 13, 3, 2, 400},
    {"Промышленная зона", "Промзона", 'i', 0xf2c230, 8, 3, 2, 0},
    {"Офисная зона", "Офисы", 'o', 0xa86cff, 12, 2, 1, 1000},
    {"Сельхозугодья", "Ферма", 'i', 0x9ccc65, 2, 1, 1, 120},
};
static const signed char nlots[Z_COUNT] = {0, 2, 3, 2, 3, 4, 3, 4};
static const signed char lots[Z_COUNT][4][2] = {
    {{0, 0}}, {{1, 2}, {1, 1}}, {{2, 2}, {1, 2}, {1, 1}}, {{1, 2}, {1, 1}}, {{2, 2}, {1, 2}, {1, 1}},
    {{2, 3}, {2, 2}, {1, 2}, {1, 1}}, {{2, 2}, {1, 2}, {1, 1}}, {{2, 3}, {3, 3}, {2, 2}, {1, 2}},
};

/* ---------------------------------------------------------------- roads */
typedef struct { const char *name, *desc; int cost, unlock; float upkeep, speed, cap; } RoadDef;
static const RoadDef rdef[4] = {
    {"", "", 0, 0, 0, 0, 0},
    {"Улица", "Двухполосная улица. Вдоль неё можно зонировать.", 12, 0, 3.0f, 1.0f, 16.0f},
    {"Проспект", "Широкий проспект: быстрее и вместительнее.", 30, 120, 6.0f, 1.5f, 30.0f},
    {"Шоссе", "Скоростное шоссе. Вдоль него нельзя строить.", 45, 400, 9.0f, 2.4f, 45.0f},
};
#define BRIDGE_COST 60

/* ---------------------------------------------------------------- services */
enum { S_NONE, S_WIND, S_COAL, S_SOLAR, S_NUKE, S_TOWER, S_PUMP, S_WTREAT, S_FIRE, S_POLICE, S_CLINIC, S_HOSP, S_LANDFILL, S_RECYCLE,
       S_LIB, S_SCHOOL, S_COLLEGE, S_UNIV, S_PARK, S_PLAY, S_SPORTS, S_BIGPARK, S_PLAZA, S_HALL, S_STADIUM, S_TVTOWER, S_CATHEDRAL, S_MUSEUM, S_COUNT };
enum { CV_FIRE, CV_POLICE, CV_HEALTH, CV_GARBAGE, CV_EDU, CV_PARK, NCV };
typedef struct {
    const char *name, *desc;
    unsigned char w, d;
    int cost, upkeep, power, water, unlock, tourism;
    signed char cover;
    unsigned char radius, prad, needwater, unique;
    float pollution;
    unsigned int color;
} SDef;
static const SDef sdef[S_COUNT] = {
    {"", "", 1, 1, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0},
    {"Ветрогенератор", "Чистая энергия, 40 МВт.", 1, 1, 3000, 150, 40, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0xe0e8f0},
    {"Угольная станция", "400 МВт, но сильно загрязняет.", 2, 2, 16000, 1200, 400, 0, 0, 0, -1, 0, 10, 0, 0, 1.0f, 0x555555},
    {"Солнечная станция", "220 МВт без загрязнения.", 2, 2, 22000, 700, 220, 0, 1000, 0, -1, 0, 0, 0, 0, 0, 0x3050a0},
    {"Атомная станция", "1600 МВт чистой энергии.", 3, 3, 120000, 4500, 1600, 0, 6000, 0, -1, 0, 0, 0, 0, 0, 0xb0b0b0},
    {"Водонапорная башня", "Небольшой запас воды: 60 тыс. м³.", 1, 1, 2500, 140, 0, 60, 0, 0, -1, 0, 0, 0, 0, 0, 0x6090c0},
    {"Насосная станция", "320 тыс. м³. Ставится у берега.", 1, 2, 5000, 320, 0, 320, 0, 0, -1, 0, 0, 1, 0, 0, 0x2060c0},
    {"Водоочистка", "900 тыс. м³ чистой воды. У берега.", 2, 2, 24000, 1300, 0, 900, 1000, 0, -1, 0, 0, 1, 0, 0, 0x4080d0},
    {"Пожарная часть", "Тушит пожары, отправляет машины.", 2, 2, 7000, 600, 0, 0, 120, 0, CV_FIRE, 16, 0, 0, 0, 0, 0xd04030},
    {"Полиция", "Снижает преступность.", 2, 2, 7000, 600, 0, 0, 120, 0, CV_POLICE, 16, 0, 0, 0, 0, 0x3040a0},
    {"Поликлиника", "Медицинская помощь рядом.", 1, 2, 6000, 650, 0, 0, 120, 0, CV_HEALTH, 13, 0, 0, 0, 0, 0xe8e8e8},
    {"Больница", "Большой радиус покрытия.", 2, 2, 18000, 1500, 0, 0, 1000, 0, CV_HEALTH, 26, 0, 0, 0, 0, 0xf4f4f4},
    {"Полигон отходов", "Дешёвый вывоз мусора. Немного дымит.", 2, 2, 5000, 450, 0, 0, 120, 0, CV_GARBAGE, 30, 0, 0, 0, 0, 0x7a6a48},
    {"Центр переработки", "Вывоз мусора без загрязнения.", 2, 2, 14000, 700, 0, 0, 400, 0, CV_GARBAGE, 26, 0, 0, 0, 0, 0x4a8a5a},
    {"Библиотека", "Небольшой радиус образования.", 1, 1, 4000, 250, 0, 0, 120, 0, CV_EDU, 9, 0, 0, 0, 0, 0xb08a60},
    {"Школа", "Образование позволяет зданиям расти.", 2, 2, 9000, 800, 0, 0, 400, 0, CV_EDU, 15, 0, 0, 0, 0, 0xd0a040},
    {"Колледж", "Среднее профессиональное образование.", 3, 2, 18000, 1300, 0, 0, 1000, 0, CV_EDU, 24, 0, 0, 0, 0, 0xc08030},
    {"Университет", "Высшее образование для района.", 3, 3, 30000, 2200, 0, 0, 2500, 0, CV_EDU, 34, 0, 0, 0, 0, 0xa06030},
    {"Сквер", "Повышает стоимость земли.", 1, 1, 1200, 60, 0, 0, 0, 0, CV_PARK, 6, 0, 0, 0, 0, 0x40a050},
    {"Детская площадка", "Радость для семей с детьми.", 1, 1, 800, 40, 0, 0, 0, 0, CV_PARK, 5, 0, 0, 0, 0, 0x60b050},
    {"Спортплощадка", "Футбол и баскетбол во дворе.", 2, 1, 2500, 110, 0, 0, 120, 0, CV_PARK, 8, 0, 0, 0, 0, 0x50a060},
    {"Городской парк", "Большой парк с прудом.", 2, 2, 6000, 250, 0, 0, 400, 0, CV_PARK, 12, 0, 0, 0, 0, 0x2f9a45},
    {"Площадь с фонтаном", "Привлекает туристов и бизнес.", 2, 2, 9000, 350, 0, 0, 2500, 300, CV_PARK, 14, 0, 0, 0, 0, 0xc8c0a8},
    {"Ратуша", "Сердце города: +5% ко всем налогам.", 3, 3, 8000, 300, 0, 0, 0, 0, CV_PARK, 12, 0, 0, 1, 0, 0xd0b878},
    {"Стадион", "Матчи собирают весь город.", 3, 3, 45000, 1500, 0, 0, 2500, 2200, CV_PARK, 20, 0, 0, 1, 0, 0x4aa8a0},
    {"Телебашня", "Видна издалека. Растит цену земли.", 1, 1, 25000, 600, 0, 0, 1000, 500, CV_PARK, 18, 0, 0, 1, 0, 0xc8c8d0},
    {"Собор", "Белокаменный собор. Туристы и счастье.", 2, 2, 30000, 400, 0, 0, 1000, 900, CV_PARK, 16, 0, 0, 1, 0, 0xf0ece0},
    {"Музей", "Образование и культура.", 2, 2, 28000, 700, 0, 0, 2500, 1100, CV_EDU, 22, 0, 0, 1, 0, 0xd8c8b0},
};
static const unsigned char s_pollution_rad[S_COUNT] = {0};

/* ---------------------------------------------------------------- tools and menus */
enum { TL_NONE, TL_ROAD1, TL_ROAD2, TL_ROAD3,
       TL_ZONE0, TL_ZONE_LAST = TL_ZONE0 + Z_COUNT - 1,         /* TL_ZONE0 + zone id */
       TL_SVC0, TL_SVC_LAST = TL_SVC0 + S_COUNT - 1,            /* TL_SVC0 + service id */
       TL_RAISE, TL_LOWER, TL_LEVEL, TL_SMOOTH, TL_TREE, TL_BULL,
       TL_DFIRE, TL_DMETEOR, TL_DQUAKE, TL_DTORNADO, TL_COUNT };
enum { CAT_ROAD, CAT_ZONE, CAT_POWER, CAT_WATER, CAT_SAFETY, CAT_HEALTH, CAT_EDU, CAT_PARK, CAT_LAND, CAT_TERRAIN, CAT_DISASTER, CAT_BULL, CAT_LAYERS, CAT_BUDGET, CAT_POLICY, CAT_COUNT };
static const char *cat_names[CAT_COUNT] = {"Дороги", "Зоны", "Энергия", "Вода", "Охрана", "Здоровье", "Учёба", "Парки", "Особые", "Ландшафт", "Беды", "Снос", "Слои", "Бюджет", "Законы"};
static const struct { int n; int tools[8]; } cats[CAT_COUNT] = {
    {3, {TL_ROAD1, TL_ROAD2, TL_ROAD3}},
    {7, {TL_ZONE0 + Z_RL, TL_ZONE0 + Z_RH, TL_ZONE0 + Z_CL, TL_ZONE0 + Z_CH, TL_ZONE0 + Z_IND, TL_ZONE0 + Z_OFF, TL_ZONE0 + Z_AGR}},
    {4, {TL_SVC0 + S_WIND, TL_SVC0 + S_COAL, TL_SVC0 + S_SOLAR, TL_SVC0 + S_NUKE}},
    {3, {TL_SVC0 + S_TOWER, TL_SVC0 + S_PUMP, TL_SVC0 + S_WTREAT}},
    {2, {TL_SVC0 + S_FIRE, TL_SVC0 + S_POLICE}},
    {4, {TL_SVC0 + S_CLINIC, TL_SVC0 + S_HOSP, TL_SVC0 + S_LANDFILL, TL_SVC0 + S_RECYCLE}},
    {4, {TL_SVC0 + S_LIB, TL_SVC0 + S_SCHOOL, TL_SVC0 + S_COLLEGE, TL_SVC0 + S_UNIV}},
    {5, {TL_SVC0 + S_PARK, TL_SVC0 + S_PLAY, TL_SVC0 + S_SPORTS, TL_SVC0 + S_BIGPARK, TL_SVC0 + S_PLAZA}},
    {5, {TL_SVC0 + S_HALL, TL_SVC0 + S_STADIUM, TL_SVC0 + S_TVTOWER, TL_SVC0 + S_CATHEDRAL, TL_SVC0 + S_MUSEUM}},
    {5, {TL_RAISE, TL_LOWER, TL_LEVEL, TL_SMOOTH, TL_TREE}},
    {4, {TL_DFIRE, TL_DMETEOR, TL_DQUAKE, TL_DTORNADO}},
    {1, {TL_BULL}}, {0, {0}}, {0, {0}}, {0, {0}},
};
static const char *tool_extra_name[] = {"Поднять", "Опустить", "Выровнять", "Сгладить", "Дерево", "Бульдозер", "Пожар", "Метеорит", "Землетрясение", "Торнадо"};
static const char *tool_extra_desc[] = {
    "Поднимает землю кистью. ЛКМ, можно тянуть. [ ] - размер кисти.", "Опускает землю; ниже уровня воды получается водоём.",
    "Выравнивает землю до высоты первой клетки.", "Сглаживает неровности.", "Посадить дерево (₽15).", "Сносит здание, дорогу, зону или дерево.",
    "Поджечь здание: проверить пожарных.", "Метеорит: кратер, пожары, разрушения.", "Землетрясение: рушит здания по всему городу.", "Торнадо: проходит по городу, сметая здания."};
static const int tool_extra_cost[] = {10, 10, 10, 6, 15, 0, 0, 0, 0, 0};

/* ---------------------------------------------------------------- milestones, policies, layers */
static const struct { int pop; const char *name; int reward; } mile[7] = {
    {0, "Пустошь", 0}, {120, "Деревушка", 10000}, {400, "Посёлок", 15000}, {1000, "Городок", 25000},
    {2500, "Город", 40000}, {6000, "Крупный город", 70000}, {12000, "Мегаполис", 120000}};
enum { P_SMOKE, P_RECYCLE, P_GREEN_EN, P_GREENING, P_TRUCK, P_HIGHRISE, P_WATCH, P_FILTERS, P_EDU, P_COUNT };
static const struct { const char *name, *desc; float cost; } pdef[P_COUNT] = {
    {"Запрет курения", "+5 к счастью жителей, торговля теряет 5% дохода.", 0},
    {"Переработка мусора", "Мусора вдвое меньше, загрязнение −10%.", 2},
    {"Энергосбережение", "Потребление электричества и воды −20%.", 2},
    {"Озеленение", "Стоимость земли +6, загрязнение −20%.", 3},
    {"Запрет грузовиков", "Шум −30%, доход промышленности −10%.", 0},
    {"Ограничение этажности", "Плотная застройка не выше 2 уровня, +3 к счастью.", 0},
    {"Народная дружина", "Преступность исчезает даже без полиции.", 1},
    {"Промышленные фильтры", "Загрязнение от промышленности −40%, доход −8%.", 1},
    {"Школьные программы", "Образование +15%: здания быстрее растут.", 3},
};
enum { OV_NONE, OV_POWER, OV_WATER, OV_POLL, OV_NOISE, OV_VALUE, OV_FIRE, OV_POLICE, OV_HEALTH, OV_GARB, OV_EDU, OV_PARK, OV_TRAFFIC, OV_HAPPY, OV_COUNT };
static const char *ov_names[OV_COUNT] = {"Без слоя", "Электричество", "Вода", "Загрязнение", "Шум", "Стоимость земли", "Пожарные", "Полиция", "Здоровье", "Мусор", "Образование", "Парки", "Трафик", "Счастье"};

/* ---------------------------------------------------------------- state */
typedef struct {
    short x, z, ax, az, build_days, nopw, nowt, abd, unhappy;
    unsigned char sx, sz, zone, svc, level, dir, alive, fire, abandoned, collapsed, powered, watered, hasroad, fdisp;
    unsigned short prob;
    int occ, cap;
    float happy, garbage;
    unsigned int seed;
} Bld;
enum { PR_POWER = 1, PR_WATER = 2, PR_ROAD = 4, PR_FIRE = 8, PR_GARB = 16, PR_CRIME = 32, PR_SICK = 64, PR_TRAFFIC = 128, PR_ABAND = 256 };

static signed char H[N + 1][N + 1];
static unsigned char road[N][N], zone[N][N], tree[N][N], watr[N][N], road_dist[N][N], pwr[N][N], wtr[N][N];
static short bid[N][N], rcomp[N][N];
static unsigned char cov[NCV][N][N], pollu[N][N], noise_[N][N], lval[N][N], traf[N][N], watnear[N][N];
static Bld bl[MAXB];
static int nbl;

/* friendly economy: a big start budget, generous taxes, cheap upkeep, quick growth */
#define START_MONEY 250000
#define INCOME_MULT 1.7f
#define UPKEEP_MULT 0.5f
static double money = START_MONEY;
static int day, milestone, population, jobs, working_pop, employed, sandbox;
static float unemployment, avg_happy = 60, edu_level;
static float demand[3] = {50, 50, 50};            /* r c i */
static float taxes[4] = {9, 9, 9, 9};             /* r c i o */
static unsigned char policy[P_COUNT];
static float power_supply, power_demand, water_supply, water_demand;
static float inc_month, exp_month, last_inc, last_exp;
static float inc_parts[4], exp_roads, exp_svc, exp_pol, exp_loans;
static int loan_pay, loan_left;                    /* one loan at a time */
static double loan_amount;
static int outside_x, outside_z, outside_comp = -1;
static int cands_dirty = 1, roads_dirty = 1, cov_dirty = 1;
static int hist_pop[60], hist_money[60], hist_n;
static unsigned int rng_state = 12345;
static int view_w, view_h, ui = 1;
static float cam_x = N / 2, cam_z = N / 2, cam_yaw = 0.7f, cam_dist = 36, tod = 0.3f, clock_t_, shake;
static float day_t;
