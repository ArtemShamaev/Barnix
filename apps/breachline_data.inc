/* Breachline for Barnix: weapon table, looks of the gun models, modes.
 * Numbers come from Breachline (game/scripts/bl_data.gd). */
enum { SLOT_PRIMARY, SLOT_SECONDARY, SLOT_MELEE, SLOT_GRENADE, SLOT_COUNT };
enum { TEAM_T, TEAM_CT };
enum { GUN_RIFLE, GUN_SMG, GUN_PISTOL, GUN_SNIPER, GUN_SHOTGUN, GUN_LMG, GUN_ROCKET, GUN_KNIFE, GUN_NADE };

typedef struct {
    const char *id, *name;
    int slot, team;          /* team: -1 any, TEAM_T, TEAM_CT */
    int dmg, pellets;
    float rate;              /* seconds between shots */
    int mag, reserve;
    float reload, spread, move_spread, recoil, speed;
    int price, reward, automatic;
    float armor_pen, range;  /* range: damage kept at 50 m */
    int scope;               /* 0 none, 1 = DMR (x2), 2 = sniper (x4) */
    int kind;                /* GUN_* look */
    float body, barrel, stock, tall;   /* model sizes in metres */
    unsigned int color, accent;
    int sound;
} Weapon;

enum { W_KNIFE, W_P9, W_HC50, W_VIPER, W_MPX, W_WASP, W_KR47, W_M5, W_SG12, W_HMG, W_ROCKET, W_DMR, W_LB338,
       W_HE, W_SMOKE, W_FLASH, W_MOLLY, W_COUNT };
enum { SND_PISTOL, SND_RIFLE, SND_SMG, SND_HEAVY, SND_SNIPER, SND_SHOTGUN, SND_ROCKET, SND_BOOM, SND_HIT, SND_RELOAD,
       SND_KNIFE, SND_BEEP, SND_STEP, SND_COUNT };

static const Weapon weapons[W_COUNT] = {
    /* id name slot team dmg pel rate mag res reload spread mspread recoil speed price reward auto pen range scope kind body barrel stock tall color accent snd */
    {"knife", "Knife", SLOT_MELEE, -1, 55, 1, 0.5f, 0, 0, 0, 0, 0, 0, 1.0f, 0, 1500, 0, 1.0f, 1.0f, 0, GUN_KNIFE, 0.10f, 0.22f, 0, 0.03f, 0xc8ccd2, 0x30302c, SND_KNIFE},
    {"p9", "P9 Sidearm", SLOT_SECONDARY, -1, 27, 1, 0.15f, 15, 90, 2.0f, 0.010f, 0.035f, 0.016f, 0.96f, 200, 300, 0, 0.5f, 0.9f, 0, GUN_PISTOL, 0.20f, 0.0f, 0, 0.08f, 0x3a3e44, 0x22252a, SND_PISTOL},
    {"hc50", "HC-50 Magnum", SLOT_SECONDARY, -1, 58, 1, 0.34f, 7, 35, 2.2f, 0.006f, 0.07f, 0.055f, 0.92f, 700, 300, 0, 0.8f, 0.88f, 0, GUN_PISTOL, 0.26f, 0.0f, 0, 0.09f, 0x8a8e94, 0x2a2c30, SND_HEAVY},
    {"viper", "Viper Auto", SLOT_SECONDARY, -1, 21, 1, 0.075f, 18, 72, 2.1f, 0.014f, 0.03f, 0.013f, 0.95f, 500, 300, 1, 0.55f, 0.85f, 0, GUN_PISTOL, 0.25f, 0.0f, 0, 0.09f, 0x2e3238, 0x4a8a5a, SND_SMG},
    {"mpx", "MPX-5", SLOT_PRIMARY, -1, 24, 1, 0.075f, 30, 120, 2.4f, 0.016f, 0.014f, 0.010f, 0.97f, 1250, 600, 1, 0.6f, 0.82f, 0, GUN_SMG, 0.34f, 0.20f, 0.14f, 0.11f, 0x2a2d32, 0x55585e, SND_SMG},
    {"wasp", "Wasp PDW", SLOT_PRIMARY, -1, 22, 1, 0.066f, 50, 100, 3.1f, 0.015f, 0.016f, 0.009f, 0.96f, 2350, 300, 1, 0.62f, 0.84f, 0, GUN_SMG, 0.30f, 0.18f, 0.10f, 0.12f, 0x33363c, 0xc8a02a, SND_SMG},
    {"kr47", "KR-47", SLOT_PRIMARY, TEAM_T, 36, 1, 0.10f, 30, 90, 2.5f, 0.0035f, 0.09f, 0.021f, 0.86f, 2700, 300, 1, 0.78f, 0.98f, 0, GUN_RIFLE, 0.46f, 0.30f, 0.22f, 0.12f, 0x4a3a26, 0x1c1c1e, SND_RIFLE},
    {"m5", "M5 Carbine", SLOT_PRIMARY, TEAM_CT, 32, 1, 0.09f, 30, 90, 3.0f, 0.003f, 0.085f, 0.016f, 0.88f, 3100, 300, 1, 0.7f, 0.97f, 0, GUN_RIFLE, 0.44f, 0.28f, 0.20f, 0.12f, 0x2c3440, 0x8a9098, SND_RIFLE},
    {"sg12", "Breaker 12", SLOT_PRIMARY, -1, 19, 9, 0.88f, 7, 28, 3.0f, 0.055f, 0.02f, 0.07f, 0.90f, 1100, 900, 0, 0.5f, 0.78f, 0, GUN_SHOTGUN, 0.40f, 0.34f, 0.20f, 0.12f, 0x5a4630, 0x222222, SND_SHOTGUN},
    {"hmg", "HMG-90", SLOT_PRIMARY, -1, 32, 1, 0.085f, 100, 200, 5.4f, 0.012f, 0.12f, 0.015f, 0.78f, 5200, 300, 1, 0.75f, 0.97f, 0, GUN_LMG, 0.50f, 0.36f, 0.24f, 0.16f, 0x3e4228, 0x1a1a1a, SND_RIFLE},
    {"rocket", "RL-7 Rocket Launcher", SLOT_PRIMARY, -1, 140, 1, 1.2f, 1, 4, 3.2f, 0.004f, 0.05f, 0.09f, 0.80f, 4200, 300, 0, 0.6f, 1.0f, 0, GUN_ROCKET, 0.70f, 0.30f, 0.10f, 0.16f, 0x4a5a30, 0x222222, SND_ROCKET},
    {"dmr", "Marksman DMR", SLOT_PRIMARY, -1, 64, 1, 0.26f, 20, 60, 3.0f, 0.0012f, 0.10f, 0.04f, 0.82f, 3900, 300, 0, 0.85f, 0.99f, 1, GUN_SNIPER, 0.50f, 0.36f, 0.24f, 0.12f, 0x3a3e30, 0x181818, SND_SNIPER},
    {"lb338", "Longbow .338", SLOT_PRIMARY, -1, 115, 1, 1.45f, 5, 30, 3.6f, 0.0004f, 0.12f, 0.08f, 0.78f, 4750, 100, 0, 0.97f, 0.99f, 2, GUN_SNIPER, 0.56f, 0.46f, 0.26f, 0.12f, 0x2a3a2a, 0x141414, SND_SNIPER},
    {"he", "HE Grenade", SLOT_GRENADE, -1, 98, 1, 0.6f, 0, 0, 0, 0, 0, 0, 1.0f, 300, 0, 0, 1, 1, 0, GUN_NADE, 0.08f, 0, 0, 0.12f, 0x4a5a3a, 0x222222, SND_BEEP},
    {"smoke", "Smoke Grenade", SLOT_GRENADE, -1, 0, 1, 0.6f, 0, 0, 0, 0, 0, 0, 1.0f, 300, 0, 0, 1, 1, 0, GUN_NADE, 0.08f, 0, 0, 0.12f, 0x8a8e94, 0x222222, SND_BEEP},
    {"flash", "Flashbang", SLOT_GRENADE, -1, 0, 1, 0.6f, 0, 0, 0, 0, 0, 0, 1.0f, 200, 0, 0, 1, 1, 0, GUN_NADE, 0.08f, 0, 0, 0.12f, 0xd8d8dc, 0x222222, SND_BEEP},
    {"molly", "Incendiary", SLOT_GRENADE, -1, 8, 1, 0.6f, 0, 0, 0, 0, 0, 0, 1.0f, 500, 300, 0, 1, 1, 0, GUN_NADE, 0.08f, 0, 0, 0.12f, 0xb85a1a, 0x222222, SND_BEEP},
};

/* Buy menu layout, as in Breachline. Negative = gear: -1 kevlar, -2 kevlar+helmet, -3 defuse kit. */
typedef struct { const char *title; int items[5]; } BuyGroup;
static const BuyGroup buy_groups[] = {
    {"Pistols", {W_P9, W_VIPER, W_HC50, -100, -100}},
    {"SMGs", {W_MPX, W_WASP, -100, -100, -100}},
    {"Heavy", {W_SG12, W_HMG, W_ROCKET, -100, -100}},
    {"Rifles", {W_KR47, W_M5, W_DMR, W_LB338, -100}},
    {"Gear", {-1, -2, -3, -100, -100}},
    {"Grenades", {W_HE, W_SMOKE, W_FLASH, W_MOLLY, -100}},
};
#define BUY_GROUPS 6
static const int ladder[] = {W_M5, W_KR47, W_HMG, W_WASP, W_SG12, W_DMR, W_LB338, W_HC50, W_VIPER, W_P9, W_KNIFE};
#define LADDER_STEPS ((int)(sizeof(ladder) / sizeof(ladder[0])))

enum { MODE_BOMB, MODE_ELIM, MODE_TDM, MODE_ARMS, MODE_COUNT };
static const char *const mode_names[MODE_COUNT] = {"Bomb Defusal", "Elimination", "Team Deathmatch", "Arms Race"};
static const char *const mode_blurbs[MODE_COUNT] = {
    "Attackers plant the bomb on A or B, defenders stop them. Buy phase every round.",
    "90-second rounds with no bomb. Last team standing wins the round.",
    "Respawn after 3 seconds. First team to 40 kills wins. Buy any time.",
    "Every kill upgrades your weapon. Win with a knife kill on the last step.",
};
static const char *const theme_names[] = {"desert", "industrial", "dusk", "snow", "night", "jungle"};
static const char *const bot_names[] = {"Vortex", "Kilo", "Saber", "Jinx", "Moth", "Rook", "Halberd", "Nova", "Ridge", "Specter",
    "Wren", "Cobalt", "Sable", "Tundra", "Lynx", "Grim", "Echo", "Dune"};
static const int bot_favs[] = {W_LB338, W_KR47, W_M5, W_MPX, W_DMR, W_HMG, W_M5, W_LB338, W_SG12, W_KR47, W_WASP, W_M5, W_HC50, W_ROCKET, W_KR47, W_VIPER, W_DMR, W_MPX};
