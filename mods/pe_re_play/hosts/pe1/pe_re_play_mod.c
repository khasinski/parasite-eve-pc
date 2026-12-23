#include "../../pe_re_play_runtime.h"
#include "../../pe_re_session.h"
#include "pe_re_story_files.h"

#include "pe_mod_api.h"
#include "pe_mod_menu.h"

#define PAGE "Play imported games"
#define PACKS "Your story packs"

static void open_title(void)
{
    pe_mod_panel_close();
    pe_re_play_controls()->open_title();
}

static int init(void)
{
    char store[1100];
    if (pe_mod_path(store, sizeof store, "import/store") || pe_re_play_init(store)) return 1;
    const PeRePlayControls *controls = pe_re_play_controls();
    pe_re_story_files_load();
    pe_menu_begin(PAGE);
    pe_menu_top_page(PAGE, "Walk the rooms of a game you imported, as Aya.", 63);
    pe_menu_register_dynamic_choice(0, "Game", "A game imported from your own disc (F1 > Import).", controls->pick,
                                    PE_RE_GAMES, controls->game_count, controls->game_name);
    pe_menu_register_int(0, "Scenario", "RE2: 0 Leon, 1 Claire.", controls->player, 0, 1, 1);
    pe_menu_register_dynamic_choice(0, "Combat preset",
                                    "Classic RE2 (vanilla life/EXP), Parasite Eve RPG (Lv 1-34 + Liberate + Headshots), or Survival Hard.",
                                    controls->tuning_preset, 8, controls->tuning_preset_count, controls->tuning_preset_name);
    pe_menu_register_toggle(0, "Foreground", "Let the room's foreground cover Aya.", controls->masks, NULL);
    pe_menu_register_toggle(0, "RE2's knife", "Show RE2's knife in Aya's hand when a script gives it to her. Off keeps her own weapon there.",
                            controls->melee_look, NULL);
    pe_menu_register_toggle(0, "Skip doors", "Go straight to the next room, without the door opening scene and its sounds.",
                            controls->door_skip, NULL);
    pe_menu_register_toggle(0, "Tank controls", "Walk as in the imported game: up walks the way Aya faces, down steps back, left and right turn her. Off walks by the screen.",
                            controls->tank, NULL);
    pe_menu_register_toggle(0, "Items left", "Say when the room still has an item to pick up, and show rooms with items left in orange on the map.",
                            controls->items_left, NULL);
    pe_menu_register_toggle(0, "Story packs", "Use the packs in the re_story folder: other people, messages and voices in an imported game. Off plays it as it was.",
                            controls->story, NULL);
    static const char *const k_off_on[] = {"Off", "On"};
    pe_menu_page(PACKS, "Choose which story packs to use, check them for mistakes, and list what a pack can change.", 5);
    pe_menu_register_info(PACKS, "Found", "What is in the re_story folder.", pe_re_story_files_text);
    pe_menu_register_dynamic_choice(PACKS, "Pack", "The pack the rows below are about. When two change the same thing, the later one here wins.",
                                    pe_re_story_files_chosen(), 256, pe_re_story_files_count, pe_re_story_files_name);
    pe_menu_register_live_choice(PACKS, "Use this pack", "Off leaves this one out and keeps the others. New looks show at once, new words from the next line.",
                                 k_off_on, 2, pe_re_story_files_used, pe_re_story_files_use);
    pe_menu_register_info(PACKS, "About it", "How much this pack changes, its mistakes, and who made it.", pe_re_story_files_about);
    pe_menu_register_info(PACKS, "First mistake", "The file and line. A mistake leaves the original there; the rest of the pack still works.", pe_re_story_files_mistake);
    pe_menu_register_action(PACKS, "Check the packs", "Reads them again and tries every change against your imported games. All mistakes are listed in re_story/check.txt.",
                            pe_re_story_files_check);
    pe_menu_register_action(PACKS, "Read story packs again", "After changing a pack's files. New looks show at once, new words from the next line.", pe_re_story_files_load);
    pe_menu_register_action(PACKS, "Write the lists of names", "Everything a pack can change, room by room, and every look it can use: names_re2.txt and the others, in re_story.",
                            pe_re_story_files_names);
    pe_menu_register_action(PACKS, "Open the packs folder", "Opens re_story. A pack is a folder inside it.", pe_re_story_files_open);
    pe_menu_register_toggle(0, "Keys on the map", "Once a locked door has told you which key it needs, name that key beside the door on the map.",
                            controls->map_keys, NULL);
    pe_menu_register_toggle(0, "Ask before taking", "Ask \"Take the Green Herb?\" before an item is picked up. Off takes it at once.",
                            controls->confirm_pickups, NULL);
    pe_menu_register_toggle(0, "Button prompts", "Show what Cross does where you stand: a door, an item, something to look at.",
                            controls->prompts, NULL);
    pe_menu_register_int(0, "Aya's size", "Percent of an RE person's height (100: as tall as Leon).", controls->size, 50, 200, 5);
    pe_menu_register_action(0, "Title menu", "Choose a new scenario or continue the current save.", open_title);
    pe_menu_register_action(0, "Start", "Starts in the game's first room. Walk with the pad; Cross in a doorway goes through.", controls->start);
    pe_menu_register_action(0, "Continue", "Back where you left this save's imported game.", controls->resume);
    pe_menu_register_action(0, "Stop", "Back to the Parasite Eve room and camera; Continue picks it up again.", controls->stop);
    pe_menu_register_action(0, "Write a bug report", "Saves a folder with a screenshot, where you are and what the room's scripts are doing, for the developers.", controls->bug_report);
    pe_menu_register_action("Testing", "Load the next rounds",
                            "The launcher in hand loads its next kind of rounds that has any (explosive, flame, acid).",
                            controls->next_round);
    pe_menu_register_toggle("Testing", "Placement markers", "Mark enemy positions using the room camera.", controls->placement_markers, NULL);
    pe_menu_register_toggle("Testing", "Placement meshes", "Draw imported enemy meshes at their placements.", controls->placement_meshes, NULL);
    pe_menu_register_toggle("Testing", "Placement idle animation", "Animate supported placement meshes in place.", controls->placement_idle, NULL);
    pe_menu_register_action("Testing", "Go to the next door", "Puts Aya in the room's doorways, one after another.", controls->to_door);
    pe_menu_register_action("Testing", "Go to the next pickup", "Puts Aya on the room's items, one after another.", controls->to_pickup);
    pe_menu_register_action("Testing", "Go to the next ramp", "Puts Aya at the foot of the room's slopes and stairs, one after another.", controls->to_ramp);
    pe_menu_register_action("Testing", "Go to a climbable ledge", "Puts Aya in front of a one-level ledge in this room.", controls->to_ledge);
    pe_menu_register_action("Testing", "Go to the next message", "Puts Aya where the room's messages are read, one after another.", controls->to_message);
    pe_menu_register_action("Testing", "Go to the next place to use an item", "Puts Aya facing where the room takes an item (a jewel in a statue), one after another.", controls->to_item_spot);
    pe_menu_register_action("Testing", "Give the item used there", "Puts the item that place takes in the pocket.", controls->give_use_here);
    pe_menu_register_action("Testing", "Go to the next typewriter", "Puts Aya at the room's typewriter: press Cross.", controls->to_typewriter);
    pe_menu_register_action("Testing", "Give an Ink Ribbon", "One Ink Ribbon into the pocket, for a typewriter.", controls->give_ribbon);
    pe_menu_register_action("Testing", "Go to the next item box", "Puts Aya at the room's item box: press Cross.", controls->to_item_box);
    pe_menu_register_action("Testing", "Go to the next event zone", "Puts Aya where the room's events start (examined: press Cross), one after another.", controls->to_event);
    pe_menu_register_int("Testing", "Stage", "The room to jump to: its stage.", controls->jump_stage, 1, 7, 1);
    pe_menu_register_int("Testing", "Room", "The room to jump to: its number in the stage (1-05 is 5).", controls->jump_room, 0, 63, 1);
    pe_menu_register_action("Testing", "Go to that room", "Jumps there, keeping what's been picked up: camera 0, or a doorway where camera 0 shows no floor.", controls->to_room);
    pe_menu_register_int("Testing", "Door", "A door of this room by its number (0 first), for Go to that door.", controls->door_pick, 0, 31, 1);
    pe_menu_register_action("Testing", "Go to that door", "Puts Aya in that doorway (or the next one the scripts set up).", controls->to_that_door);
    pe_menu_register_action(0, "Refresh the list", "Looks for games imported since the game started.", controls->refresh);
    pe_menu_register_info("Testing", "Scene control", "Who controls Aya while a room script plays.", controls->text_scene);
    pe_menu_register_info(0, "Status", "Where you are, or the last thing said.", controls->text_status);
    pe_menu_register_info(0, "Pocket", "What you've picked up in this game.", controls->text_pocket);
    pe_menu_register_info(0, "Scripts", "What this room's own scripts ran when you came in.", controls->text_scripts);
    pe_menu_register_info(0, "Enemies", "Live enemy placements reported to the encounter mod.", controls->text_enemies);
    pe_menu_register_int("Testing", "Enemy slot", "Choose a slot for movement details. -1 shows the room summary.",
                         controls->enemy_debug_slot, -1, 15, 1);
    pe_menu_register_info("Testing", "Enemy movement", "Enemy position, script routine and movement status in this room.", controls->text_enemy_movement);
    return 0;
}

const PeMod pe_mod_pe_re_play = {"pe_re_play", PAGE, "0.1", NULL, init, pe_re_play_shutdown};
