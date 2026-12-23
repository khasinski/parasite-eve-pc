/* RE2's guns and ammo on Parasite Eve's gear (pe_re_gear.h). RE2 gives each weapon its own ammunition;
 * each kind of PE gun Aya carries takes the RE2 ammo closest to it. PE has no Magnum: its rifles stand
 * in for RE2's Magnum. Rocket launchers keep PE's Rockets pool, Maeda's gun his own bullets. */
#include "pe_re_gear.h"
#include "re_play_api.h"
#include "pe1/item_ids.h"

static const PeAmmoType k_re2_types[] = {
    {"re2.handgun", "Handgun Bullets", PE_AMMO_POOL_BULLETS, PE_AMMO_KIND_HANDGUN},
    {"re2.shotgun", "Shotgun Shells", PE_AMMO_POOL_BULLETS, PE_AMMO_KIND_SHOTGUN},
    {"re2.smg", "Sub-machine Gun Ammo", PE_AMMO_POOL_BULLETS, PE_AMMO_KIND_MACHINE_GUN},
    {"re2.magnum", "Magnum Rounds", PE_AMMO_POOL_BULLETS, PE_AMMO_KIND_RIFLE},
    {"re2.grenade", "Grenade Rounds", PE_AMMO_POOL_BULLETS, PE_AMMO_KIND_GRENADE},
    {"re2.rocket", "Rockets", PE_AMMO_POOL_ROCKETS, PE_AMMO_KIND_ROCKET},
    {"re2.bolts", "Bowgun Bolts", PE_AMMO_POOL_BULLETS, 0},
    {"re2.spark", "Sparkshot Charges", PE_AMMO_POOL_BULLETS, 0},
    /* Appended (never reorder: the saved split follows this order). Fuel waits for the Flamethrower;
     * flame and acid rounds load in the launcher (pe_re_weapon_next_round). */
    {"re2.fuel", "Fuel", PE_AMMO_POOL_BULLETS, 0},
    {"re2.flame", "Flame Rounds", PE_AMMO_POOL_BULLETS, 0},
    {"re2.acid", "Acid Rounds", PE_AMMO_POOL_BULLETS, 0},
};
static const PeAmmoScheme k_ammo = {"re2", "Resident Evil 2", sizeof k_re2_types / sizeof *k_re2_types, k_re2_types};

static const ReAmmoPickup k_pickups[] = {
    {0x14, "re2.handgun"}, {0x15, "re2.shotgun"}, {0x16, "re2.magnum"},
    {0x18, "re2.grenade"}, {0x19, "re2.flame"}, {0x1A, "re2.acid"},
    {0x1B, "re2.smg"}, {0x1C, "re2.spark"}, {0x1D, "re2.bolts"},
};

/* Rounds a weapon can load (RE2's launcher): the source ammo item, its ammo type and the native PE
 * weapon effect the loaded rounds add (0 none, 9 Heat Bullets, 12 Acid Bullets). The loaded kind is
 * the owned weapon's saved ammo_item. */
static const ReRound k_re2_launcher_rounds[] = {
    {0x18, "re2.grenade", 0}, {0x19, "re2.flame", 9}, {0x1A, "re2.acid", 12},
};

/* RE2's custom guns over the plain ones (doc 11.4): the plain gun's PE gun, 25-30% more Attack (the
 * balance sim's figures, tools/re2_design_check.py CUSTOM_DAMAGE) and RE2's extra rounds (Item_data_tbl's
 * magazines: handgun 15 to 18, Magnum 6 to 8, shotgun 5 to 7). RE-Play's own numbers until a disc run. */
#define CUSTOM_HANDGUN 125, 3
#define CUSTOM_MAGNUM 130, 2
#define CUSTOM_SHOTGUN 125, 2

static const ReWeapon k_weapons[] = {
    {0x05, 0x16, ITEM_SAR, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0},
    {0x07, 0x15, ITEM_M870, NULL, PE_RE_WEAPON_CLOSE_SHOTGUN, NULL, 0},
    /* Leon's handgun (Handgun Parts fit it) and Claire's, each on the PE handgun closest in magazine
     * (Beretta M9 15, P228 13): they wait in the first item box, Aya's own handgun stays in hand. */
    {0x02, 0x14, ITEM_M9, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0},
    {0x03, 0x14, ITEM_P228, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0},
    {0x04, 0x14, ITEM_M9, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0, CUSTOM_HANDGUN},
    {0x06, 0x16, ITEM_SAR, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0, CUSTOM_MAGNUM},
    {0x08, 0x15, ITEM_M870, NULL, PE_RE_WEAPON_CLOSE_SHOTGUN, NULL, 0, CUSTOM_SHOTGUN},
    {0x09, 0x18, ITEM_M203_5, NULL, PE_RE_WEAPON_GRENADE_SPLASH, k_re2_launcher_rounds,
     sizeof k_re2_launcher_rounds / sizeof *k_re2_launcher_rounds},
    {0x0C, 0x1D, ITEM_MP5K, "re2.bolts", PE_RE_WEAPON_DEFAULT, NULL, 0},
    {0x0E, 0x1C, ITEM_MP5A5, "re2.spark", PE_RE_WEAPON_SPARK_BEAM, NULL, 0},
    {0x0F, 0x1B, ITEM_MP5K, NULL, PE_RE_WEAPON_DEFAULT, NULL, 0},
    /* the arrange box's: the Rocket Launcher on PE's, with its Rockets, and the Gatling Gun on PE's
     * strongest machine gun. Neither has rounds to pick up in RE2. */
    {0x11, 0, ITEM_AT4, "re2.rocket", PE_RE_WEAPON_DEFAULT, NULL, 0},
    {0x12, 0, ITEM_P90, "re2.smg", PE_RE_WEAPON_DEFAULT, NULL, 0},
};

const PeRePe1Gear pe_re_pe1_gear_re2 = {
    .ammo = &k_ammo,
    .pickups = k_pickups, .npickups = sizeof k_pickups / sizeof *k_pickups,
    .weapons = k_weapons, .nweapons = sizeof k_weapons / sizeof *k_weapons,
};
