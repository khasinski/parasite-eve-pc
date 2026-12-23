# Mod host and mods, built only with -DPE_MODS=ON. See mods/README.md.
# Each mod is a folder here holding .c files and defining `const PeMod pe_mod_<folder>`.
# pe_hello is the example mod; add it to the list to build it. Language packs
# are available in standard builds, but the original text remains the default and no pack ships.
# pe_fonts adds F1 > Font (Original, or a picture from mods/fonts/); Original is the default.
set(pe_default_mods pe_qol pe_rebalance pe_better_ai pe_mutation pe_economy pe_rewards pe_catalog pe_shops pe_collection pe_wardrobe pe_styles pe_stacks pe_warp pe_quicksave pe_cheats pe_ammo_types pe_phone pe_randomizer
    pe_src_re1 pe_src_re2 pe_src_re3 pe_src_dc1 pe_src_ff8 pe_import)   # F1 > Import: source games first, then the page
if(NOT PE_PS5_GAME)
    list(PREPEND pe_default_mods pe_assets)
    list(REMOVE_ITEM pe_default_mods pe_import)
    list(APPEND pe_default_mods pe_src_ff7 pe_import pe_lang pe_fonts pe_enemy_import pe_re_play)   # pe_enemy_import: F1 > PE Enhancements > Debug > Fights; pe_re_play: play imported games (room runtime); desktop only
endif()
set(PE_MOD_LIST ${pe_default_mods} CACHE STRING "Mods built into the game (folder names)")

# RE-Play: playing imported games, and importing what only that needs (rooms, room logic, doors,
# items, audio, movies). OFF builds Model Import alone: costumes and enemies from the other games'
# discs, nothing that plays their rooms. ON keeps every current feature.
option(PE_RE_PLAY "Build RE-Play: play imported games and import their rooms, audio and movies" ON)
if(PE_RE_PLAY)
    add_compile_definitions(PE_RE_PLAY=1)
else()
    list(REMOVE_ITEM PE_MOD_LIST pe_re_play)
endif()

# Off: a release holds no translated files. Players add .pelang packs themselves (lang/ beside the
# game, or F1 > Language > Add a translation). ON compiles the languages submitted under
# localization/ into lang/ beside the game, for work on them.
option(PE_BUNDLE_LANGUAGE_PACKS "Compile the submitted language packs into lang/ beside the game" OFF)
if(PE_BUNDLE_LANGUAGE_PACKS AND NOT PE_PS5_GAME AND "pe_lang" IN_LIST PE_MOD_LIST)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    if(APPLE AND PE_MACOS_BUNDLE)
        set(pe_language_pack_dir "$<TARGET_BUNDLE_CONTENT_DIR:parasite-eve-pc>/Resources/lang")
    else()
        set(pe_language_pack_dir "$<TARGET_FILE_DIR:parasite-eve-pc>/lang")
    endif()
    add_custom_target(pe-language-packs
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/localization/check_translations.py"
            --out "${pe_language_pack_dir}"
        COMMENT "Validate and compile bundled language packs"
        VERBATIM)
    add_dependencies(parasite-eve-pc pe-language-packs)
endif()

# F1 > Font reads mods/fonts/ beside the game; copy the shipped pictures there.
if("pe_fonts" IN_LIST PE_MOD_LIST)
    if(APPLE AND PE_MACOS_BUNDLE)
        set(pe_font_dir "$<TARGET_BUNDLE_CONTENT_DIR:parasite-eve-pc>/Resources/mods/fonts")
    else()
        set(pe_font_dir "$<TARGET_FILE_DIR:parasite-eve-pc>/mods/fonts")
    endif()
    add_custom_target(pe-font-files
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/fonts" "${pe_font_dir}"
        COMMENT "Copy the font pictures beside the game"
        VERBATIM)
    add_dependencies(parasite-eve-pc pe-font-files)
endif()

# The importer core (design: Cross-Game Asset Import). Plain C, PC and PS5. Source games register
# their readers from their own mods (pe_src_<game>); nothing here names a game.
set(pe_import_core_sources
    import/core/pe_imp_disc.c       # PS1 disc images: .cue / .bin / .iso, ISO 9660
    import/core/pe_imp_disc_pool.c  # per-thread LRU pool of open disc handles for on-demand loads
    import/core/pe_imp_scan_mt.c    # host-free parallel-for runner for deterministic disc scanning
    import/core/pe_imp_rofs.c       # RE3 PC rofs*.dat archives, a game folder read like a disc
    import/core/pe_imp_ff8_img.c    # FF8 PS1 FF8DISC?.IMG monolithic archive virtual entries
    import/core/pe_imp_json.c       # a small bounded JSON reader and writer (no cJSON on PS5)
    import/core/pe_imp_sha256.c     # store keys
    import/core/pe_imp_model.c      # the Model type: check, store, load
    import/core/pe_imp_fit.c        # the fit layer: a Model made fit for one use (docs/IMPORT_MODELS.md)
    import/core/pe_imp_bake.c       # colour faces (FF7) baked into texture, for the fit layer and viewers
    import/core/pe_imp_rig.c        # guest rigs on a host's skeleton (joints to bones)
    import/core/pe_imp_recognise.c  # a person's joints found on any skeleton, and the rig made from them
    import/core/pe_imp_anim.c       # the Animation type: moves with per-frame events
    import/core/pe_imp_sound.c      # the Sound type: bounded PCM
    import/core/pe_imp_song.c       # the Song type: sequenced source music
    import/core/pe_imp_imageset.c   # the ImageSet type: still pictures (room backgrounds)
    import/core/pe_imp_spu.c        # shared PS1 sound decoder
    import/core/pe_imp_audit.c      # read-only quality checks for decoded clips (any game)
    import/core/pe_imp_seq.c        # PS1 sequences (SEQ + VAB) played as PCM
    import/core/pe_imp_xa.c         # CD-XA streamed audio: decoding and playback
    import/core/pe_imp_akao.c       # Square's AKAO sequences (FF7) played as PCM
    import/core/pe_imp_guess.c      # an enemy profile guessed from a model's moves; profile.json
    import/core/pe_imp_registry.c   # readers, file patterns, naming tables
    import/core/pe_imp_weapon.c     # weapon sources: what each game's weapons are, in one form
    import/core/pe_imp_store.c      # the extract-once store and the catalog
    import/core/pe_imp_packs.c)     # packs in the format the Wardrobe loads
# The importer's PE1 targets: Parasite Eve's own formats, outside the game-neutral core. PE2 adds
# import/targets/pe2 beside it. Their header (pe_imp_pe.h) is for PE1 code only; the portability
# check refuses it in the core.
set(pe_import_pe1_sources
    import/targets/pe1/pe_imp_pe_disc.c    # Aya's bundles and rooms from the player's PE disc images
    import/targets/pe1/pe_imp_pe_model.c   # PE models and animation rows: decode, encode, pose
    import/targets/pe1/pe_imp_pe_retarget.c)   # Aya's rows on another skeleton; the rows rooms install
include_directories(import/targets/pe1)
# pe_bytes.h: reading game data at any byte, for every reader, host and test (import/core/pe_bytes.h)
include_directories(import/core)

# The importer's RE-Play half (PE_RE_PLAY): what only playing an imported game needs. The core and
# the model readers never include these headers; pe-import-core can't see them.
set(pe_import_world_sources
    import/world/pe_imp_mdec.c      # MDEC frames (room backgrounds) to RGB
    import/world/pe_imp_rdt.c       # RE1-3 rooms: doors, trigger zones, items, camera zones
    import/world/pe_imp_logic.c     # the RoomLogic type: what happens in a room, for the runtime
    import/world/pe_imp_door.c      # RE door transitions as DoorScene records
    import/world/pe_imp_items.c     # a game's item table (names, icons)
    import/world/pe_imp_movie.c     # PS1 STR movies, streamed from the disc
    import/world/pe_imp_pictures.c  # TIM pictures (files, maps) kept as stored, and a TIM decoder
    import/world/pe_imp_room.c      # Resident Evil PS1 cameras and foreground masks
    import/world/pe_imp_world_types.c)   # those types' store loaders (pe_imp_add_type)

# Tests link everything; the game links the world half only with PE_RE_PLAY.
set(pe_import_sources ${pe_import_core_sources} ${pe_import_world_sources} ${pe_import_pe1_sources})
# The costume packer and its fitting stages (pe1_skin_fit.h): everything that builds a costume links these.
set(pe_skin_packer_sources pe_wardrobe/pe_skin_quant.c pe_wardrobe/adapters/pe1/pe1_skin_packer.c
    pe_wardrobe/adapters/pe1/pe1_skin_place.c pe_wardrobe/adapters/pe1/pe1_skin_limbs.c
    pe_wardrobe/adapters/pe1/pe1_skin_joints.c pe_wardrobe/adapters/pe1/pe1_skin_width.c
    pe_wardrobe/adapters/pe1/pe1_anim_check.c)

set(pe_re_portability_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckRePortability.cmake")
add_custom_target(pe-re-portability
    COMMAND "${CMAKE_COMMAND}" -P "${pe_re_portability_check}"
    COMMENT "Check that the shared RE code has no PE1 dependencies"
    VERBATIM)
if(BUILD_TESTING)
    add_test(NAME mod-re-portability COMMAND "${CMAKE_COMMAND}" -P "${pe_re_portability_check}")
    add_test(NAME mod-re-portability-guard
        COMMAND "${CMAKE_COMMAND}" "-Dguard=${pe_re_portability_check}"
            -P "${PROJECT_SOURCE_DIR}/tests/pe_re_portability_guard_test.cmake")
    # Game data is read only in ways safe at any address (import/core/pe_bytes.h).
    set(pe_raw_reads_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckRawReads.cmake")
    add_test(NAME mod-re-raw-reads COMMAND "${CMAKE_COMMAND}" -P "${pe_raw_reads_check}")
    add_test(NAME mod-re-raw-reads-guard
        COMMAND "${CMAKE_COMMAND}" "-Dguard=${pe_raw_reads_check}"
            -P "${PROJECT_SOURCE_DIR}/tests/pe_raw_reads_guard_test.cmake")
    # T0-22: shared RE-Play code asks a game's pack what it has, never which game it is by name.
    set(pe_game_names_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckGameNames.cmake")
    add_test(NAME mod-re-game-names COMMAND "${CMAKE_COMMAND}" -P "${pe_game_names_check}")
    add_test(NAME mod-re-game-names-guard
        COMMAND "${CMAKE_COMMAND}" "-Dguard=${pe_game_names_check}"
            -P "${PROJECT_SOURCE_DIR}/tests/pe_game_names_guard_test.cmake")
    # T0-12: every mod upload into the game's texture memory is claimed in its ledger (host/pe_vram_api.h).
    set(pe_vram_writes_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckVramWrites.cmake")
    add_test(NAME mod-vram-writes COMMAND "${CMAKE_COMMAND}" -P "${pe_vram_writes_check}")
    add_test(NAME mod-vram-writes-guard
        COMMAND "${CMAKE_COMMAND}" "-Dguard=${pe_vram_writes_check}"
            -P "${PROJECT_SOURCE_DIR}/tests/pe_vram_writes_guard_test.cmake")
    # T2-8: a ReHost member appended after bind_lifecycle is read only once RE_HOST_HAS says it is there.
    set(pe_re_host_tail_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckReHostTail.cmake")
    add_test(NAME mod-re-host-tail COMMAND "${CMAKE_COMMAND}" -P "${pe_re_host_tail_check}")
    add_test(NAME mod-re-host-tail-guard
        COMMAND "${CMAKE_COMMAND}" "-Dguard=${pe_re_host_tail_check}"
            -P "${PROJECT_SOURCE_DIR}/tests/pe_re_host_tail_guard_test.cmake")
    # Mistakes the compiler and made-up data let through (asset IDs, kept texture pointers, sound numbers)
    add_test(NAME mod-re-hazards COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckReHazards.cmake")
    add_test(NAME mod-re-hazards-guard
        COMMAND "${CMAKE_COMMAND}" "-Dcheck=${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckReHazards.cmake"
            "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/re-hazards-guard" -P "${PROJECT_SOURCE_DIR}/tests/pe_re_hazards_guard_test.cmake")
endif()

add_library(pe-import-core OBJECT ${pe_import_core_sources})
target_include_directories(pe-import-core PRIVATE import/core)
# pe_imp_mdec.c builds its tables once across threads with SDL's init-state helpers.
target_include_directories(pe-import-core PRIVATE "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
add_dependencies(pe-import-core pe-re-portability)
if(PE_RE_PLAY OR BUILD_TESTING)
    add_library(pe-import-world OBJECT ${pe_import_world_sources})
    target_include_directories(pe-import-world PRIVATE import/core import/world)
    target_include_directories(pe-import-world PRIVATE "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    add_dependencies(pe-import-world pe-re-portability)
endif()

set(pe_debug_sources
    host/pe_debug_control.c
    host/debug/pe_debug_field.c
    host/debug/pe_debug_save.c
    host/debug/pe_debug_battle.c
    host/debug/pe_debug_rng.c
    host/debug/pe_debug_setup.c
    host/debug/pe_debug_settings.c
    host/debug/pe_debug_trace.c
    host/debug/pe_debug_ui.c
    host/debug/pe_debug_snapshot.c
    host/debug/pe_debug_events.c
    host/pe_mod_state.c          # mods' live-state providers (registered always, read only by debug control)
)

set(pe_host_sources
    host/pe_trip_result.c
    host/pe_battle_space.c  # where an imported room's battle is fought (docs/RE_PLAY_BATTLES.md)
    host/pe_mod_core.c      # hooks, services, events, files, logs (any host)
    host/pe_mod_host.c      # PE1 backend: which mods run, saves around hooks
    host/pe_mod_menu.c      # Mods panel rows and pe_mods.ini
    host/pe_mod_panel_core.c # the F1 panel: host-neutral navigation and page model
    host/pe_mod_panel.c     # the F1 panel: SDL3/PsyZ renderer and modal input
    host/pe_combat_presets.c # combined presets; features retain their own settings
    host/pe_pages.c         # PE Enhancements page layout
    host/pe_game.c          # game access helpers
    host/pe_encounter.c     # random encounters in room bytecode
    host/pe_game_facts.c    # game facts as tables: effect names and groups, power tags
    host/pe_main_menu.c     # extra rows in Aya's main menu, screens from game widgets
    host/pe_equip_sync.c    # edited equipment reaches the next battle
    host/pe_save_query.c
    host/pe_save_core.c     # host-neutral PEMC mod save container (any host)
    host/pe_tex_mgr.c       # model textures in the renderer's extra banks (any host)
    host/pe_tex_host_pe1.c  # PE1's: the "texture_memory" service
    host/pe_vram_ledger.c   # who writes over the game's own texture memory (any host)
    host/pe_frame_cost.c    # what each frame costs, and churn (any host)
    host/pe_frame_cost_host.c  # its log, once a frame and a scene (any host with frame/scene hooks)
    host/pe_vram_host_pe1.c # PE1's: the "game_vram" service
    host/pe_hd_pack.c       # HD packs: find a game's HD replacement by kind and name (any host, docs/HD_PACKS.md)
    host/pe_hd_tiles.c      # an HD picture as GPU tiles over its native picture (any host)
    host/pe_hd_host.c       # where HD packs are found, reading their pictures, dump mode (SDL hosts)
    host/pe_save.c          # mods' per-save data: PE1 card-tail backend and legacy window
    host/pe_recovery_snapshot.c
    host/pe_legacy_guard.c
    host/pe_api_native.c
    host/pe_api_native_game.c
    host/pe_profile_transactions.c
    host/pe_inventory_api.c
    host/pe_shop_api.c
    host/pe_extension_store.c
    host/pe_chrysler_save.c
    host/pe_checkpoint_game.c
    host/pe_economy_policy.c
    host/pe_content_api.c
    host/pe_registry.c      # mods' definitions: collected at start, sealed, then read-only
    ${pe_import_pe1_sources}  # the PE1 output formats
    ${pe_debug_sources}    # opt-in transport and independently compiled command modules
    host/pe_present.c       # image presenter: pictures pasted into the finished frame
    host/pe_disc_assets.c   # read-only game data from the player's disc (rooms)
    host/pe_model_skin.c    # isolated Wardrobe asset reads
    host/pe_model.c         # decoded game models: geometry, textures, idle animation
    host/pe_model_view.c    # a model posed, turned and drawn into a picture
    host/pe_model_imp.c     # imported models (other games') as viewer models
    host/pe_preview_graphics.c # effective host graphics snapshot for 3D previews
    host/pe_preview_gpu.c   # optional SDL3 GPU high-res preview backend (activates with PsyZ hooks)
    host/pe_model_stage.c   # a model on show: turning, idle animation, box or full screen
    host/pe_viewer.c        # a menu screen's model viewer: stage, standard buttons, watchdog
    host/ui/pe_ui_raster.c  # drawing: boxes and text
    host/ui/pe_ui_gpu.c     # the overlay quad
    host/ui/pe_toast.c)     # one-line messages

if(PE_PS5_PLUGINS AND NOT PE_PS5_GPU_NATIVE)
    list(REMOVE_ITEM pe_host_sources host/ui/pe_ui_gpu.c)
    list(APPEND pe_host_sources host/ui/pe_ui_ps5_cpu.c)
endif()
set(PE_EXTRA_MODS "" CACHE STRING "Additional mods appended to the configured suite")
set(pe_enabled_mods ${PE_MOD_LIST} ${PE_EXTRA_MODS})
list(REMOVE_DUPLICATES pe_enabled_mods)
# The native battle module is compiled only for an explicit prototype build.
list(REMOVE_ITEM pe_enabled_mods pe_melee)
if(PE_MELEE_PROTOTYPE)
    list(APPEND pe_enabled_mods pe_melee)
endif()
if(BUILD_TESTING OR "pe_re_play" IN_LIST pe_enabled_mods)
    file(GLOB pe_re_play_core_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play/*.c")
    add_library(pe-re-play-core OBJECT ${pe_re_play_core_sources})
    target_include_directories(pe-re-play-core PRIVATE host import/core import/world)
    add_dependencies(pe-re-play-core pe-re-portability)
endif()
set(pe_mod_sources ${pe_host_sources})
set(pe_mod_decls "")
set(pe_mod_refs "")
foreach(mod IN LISTS pe_enabled_mods)
    if(mod STREQUAL "pe_re_play")
        list(APPEND pe_mod_sources
            pe_re_play/hosts/pe1/pe_re_play_mod.c
            pe_re_play/hosts/pe1/pe_re_story_files.c
            pe_re_play/hosts/pe1/re_host_pe1.c
            pe_re_play/hosts/pe1/pe_re_stage.c
            pe_re_play/hosts/pe1/pe_re_hd.c
            pe_re_play/hosts/pe1/pe_re_box.c
            pe_re_play/hosts/pe1/pe_re_ui_pe1.c
            pe_re_play/hosts/pe1/pe_re_ui_draw.c
            pe_re_play/hosts/pe1/pe_re_ammo.c
            pe_re_play/hosts/pe1/pe_re_weapons.c
            pe_re_play/hosts/pe1/pe_re_shop_pe1.c
            pe_re_play/hosts/pe1/pe_re_rewards_pe1.c
            pe_re_play/hosts/pe1/pe_re_gear.c
            pe_re_play/hosts/pe1/pe_re_gear_re2.c)
    elseif(mod STREQUAL "pe_enemy_import")
        file(GLOB mod_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_enemy_import/*.c)
        list(APPEND pe_mod_sources ${mod_files}
            pe_enemy_import/hosts/pe1/pe_enemy_import.c pe_enemy_import/hosts/pe1/pe_enemy_battle.c)
    elseif(mod STREQUAL "pe_import")
        file(GLOB mod_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_import/*.c)
        list(APPEND pe_mod_sources ${mod_files} pe_import/hosts/pe1/import_host_pe1.c)   # the menu, then its PE1 adapter
        if(PE_RE_PLAY)
            list(APPEND pe_mod_sources pe_import/rooms/pe_import_rooms.c)   # F1 > Import > Rooms
        endif()
    else()
        file(GLOB mod_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${mod}/*.c)
        list(APPEND pe_mod_sources ${mod_files})
        if(PE_RE_PLAY AND IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${mod}/world)   # a source game's RE-Play readers
            file(GLOB mod_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${mod}/world/*.c)
            list(APPEND pe_mod_sources ${mod_files})
        endif()
    endif()
    string(APPEND pe_mod_decls "extern const PeMod pe_mod_${mod};\n")
    string(APPEND pe_mod_refs "    &pe_mod_${mod},\n")
endforeach()
configure_file(pe_mod_list.c.in ${CMAKE_CURRENT_BINARY_DIR}/pe_mod_list.c @ONLY)

# Phone Calls: core lives in mods/pe_phone/*.c (game-agnostic), game adapter in
# mods/pe_phone/adapters/<PE_PHONE_GAME>/*.c, and built-in calls in mods/pe_phone/calls/<PE_PHONE_GAME>/*.txt.
if("pe_phone" IN_LIST PE_MOD_LIST)
    set(PE_PHONE_GAME "pe1" CACHE STRING "Game adapter and built-in call pack for pe_phone")
    file(GLOB pe_phone_adapter_files CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_phone/adapters/${PE_PHONE_GAME}/*.c)
    list(APPEND pe_mod_sources ${pe_phone_adapter_files})
    set(pe_calls_dir ${CMAKE_CURRENT_SOURCE_DIR}/pe_phone/calls/${PE_PHONE_GAME})
    file(GLOB pe_calls_files CONFIGURE_DEPENDS RELATIVE ${pe_calls_dir} ${pe_calls_dir}/*.txt)
    list(SORT pe_calls_files)
    set(pe_calls_arrays "")
    set(pe_calls_entries "")
    set(pe_calls_count 0)
    foreach(pe_calls_name ${pe_calls_files})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${pe_calls_dir}/${pe_calls_name})
        file(READ ${pe_calls_dir}/${pe_calls_name} pe_calls_hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," pe_calls_bytes "${pe_calls_hex}")
        string(APPEND pe_calls_arrays "static const unsigned char k_file${pe_calls_count}[] = {${pe_calls_bytes} 0};\n")
        string(APPEND pe_calls_entries "    {\"${pe_calls_name}\", (const char *)k_file${pe_calls_count}, sizeof k_file${pe_calls_count} - 1},\n")
        math(EXPR pe_calls_count "${pe_calls_count} + 1")
    endforeach()
    file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/pe_calls_builtin.c CONTENT
        "/* Generated from mods/pe_phone/calls/@PE_PHONE_GAME@/: edit those files, not this one. */\n#include \"@CMAKE_CURRENT_SOURCE_DIR@/pe_phone/pe_phone_core.h\"\n\n@pe_calls_arrays@\nconst PePhoneText g_pe_calls_builtin[] = {\n@pe_calls_entries@};\nconst int g_pe_calls_builtin_count = @pe_calls_count@;\n"
        @ONLY)
    list(APPEND pe_mod_sources ${CMAKE_CURRENT_BINARY_DIR}/pe_calls_builtin.c)
endif()

# Wardrobe: portable core in mods/pe_wardrobe/*.c (zero pe1/ includes); game adapter in
# mods/pe_wardrobe/adapters/<PE_WARDROBE_GAME>/*.c.
if("pe_wardrobe" IN_LIST PE_MOD_LIST)
    set(PE_WARDROBE_GAME "pe1" CACHE STRING "Game adapter for pe_wardrobe")
    file(GLOB pe_wardrobe_adapter_files CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_wardrobe/adapters/${PE_WARDROBE_GAME}/*.c)
    list(APPEND pe_mod_sources ${pe_wardrobe_adapter_files})
endif()

# Language packs & Fonts: game-agnostic cores live in mods/pe_lang/*.c and mods/pe_fonts/*.c;
# per-game adapters live in adapters/<PE_LANG_GAME>/ and adapters/<PE_FONTS_GAME>/.
if("pe_lang" IN_LIST PE_MOD_LIST)
    set(PE_LANG_GAME "pe1" CACHE STRING "Game adapter for pe_lang")
    file(GLOB pe_lang_adapter_files CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_lang/adapters/${PE_LANG_GAME}/*.c)
    list(APPEND pe_mod_sources ${pe_lang_adapter_files})
endif()
if("pe_fonts" IN_LIST PE_MOD_LIST)
    set(PE_FONTS_GAME "pe1" CACHE STRING "Game adapter for pe_fonts")
    file(GLOB pe_fonts_adapter_files CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_fonts/adapters/${PE_FONTS_GAME}/*.c)
    list(APPEND pe_mod_sources ${pe_fonts_adapter_files})
endif()

add_library(pe-mods OBJECT ${pe_mod_sources} ${CMAKE_CURRENT_BINARY_DIR}/pe_mod_list.c)

# The game and the full-runtime test executables need the same mod objects.
set(pe_mod_runtime_objects $<TARGET_OBJECTS:pe-mods> $<TARGET_OBJECTS:pe-import-core>)
if(PE_RE_PLAY)
    list(APPEND pe_mod_runtime_objects $<TARGET_OBJECTS:pe-import-world>)
endif()
if("pe_re_play" IN_LIST pe_enabled_mods)
    list(APPEND pe_mod_runtime_objects $<TARGET_OBJECTS:pe-re-play-core>)
endif()
set(pe_mod_runtime_objects "${pe_mod_runtime_objects}" PARENT_SCOPE)
add_dependencies(pe-mods pe-re-portability)
target_include_directories(pe-mods PRIVATE ${PROJECT_SOURCE_DIR}/include host import/core pe_import
    "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
if(PE_RE_PLAY)
    target_include_directories(pe-mods PRIVATE import/world)
endif()
target_compile_definitions(pe-mods PRIVATE __psyz PE_COMBAT_PRESETS=1)
if(PE_MELEE_PROTOTYPE)
    target_compile_definitions(pe-mods PRIVATE PE_MELEE_PROTOTYPE=1)
endif()
target_link_libraries(pe-mods PRIVATE psyz)
if(TARGET pe_download_json AND TARGET pe_download_zip)
    target_link_libraries(pe-mods PRIVATE pe_download_json pe_download_zip)
    if("pe_lang" IN_LIST PE_MOD_LIST)
        # Zipped .pelang files (pe_lang/pe_lang_bundle.c).
        target_compile_definitions(pe-mods PRIVATE PE_LANG_ZIP=1)
    endif()
endif()

if(BUILD_TESTING AND "pe_qol" IN_LIST PE_MOD_LIST)
    add_executable(pe-mod-frequency
        ${PROJECT_SOURCE_DIR}/tests/pe_mod_frequency_test.c
        pe_qol/pe_battle_frequency.c
        host/pe_encounter.c
        pe_qol/pe_move.c)
    target_include_directories(pe-mod-frequency PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_qol
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(pe-mod-frequency PRIVATE __psyz PE_MODS=1 PE_NATIVE_STATE_CPU_COMPONENTS=1)
    target_link_libraries(pe-mod-frequency PRIVATE psyz)
    add_test(NAME pe-mod-frequency COMMAND pe-mod-frequency)
endif()
if(BUILD_TESTING AND "pe_qol" IN_LIST PE_MOD_LIST)
    # Hold to skip dialogue (issue 246) and the Auto Medicine order (issue 238).
    add_executable(pe-mod-qol-skip-medicine
        ${PROJECT_SOURCE_DIR}/tests/pe_mod_qol_skip_medicine_test.c
        pe_qol/pe_dialogue_skip.c
        pe_qol/pe_auto_medicine.c)
    target_include_directories(pe-mod-qol-skip-medicine PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_qol
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(pe-mod-qol-skip-medicine PRIVATE __psyz PE_MODS=1)
    target_link_libraries(pe-mod-qol-skip-medicine PRIVATE psyz)
    add_test(NAME pe-mod-qol-skip-medicine COMMAND pe-mod-qol-skip-medicine)
endif()

# Font pictures: the reader, the page writes, and the shipped mods/fonts/ pictures.
if(BUILD_TESTING AND "pe_fonts" IN_LIST PE_MOD_LIST)
    add_executable(test-mod-fonts ${PROJECT_SOURCE_DIR}/tests/pe_mod_fonts_test.c pe_fonts/pe_fonts_sheet.c)
    target_include_directories(test-mod-fonts PRIVATE pe_fonts)
    target_compile_options(test-mod-fonts PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    target_link_libraries(test-mod-fonts PRIVATE SDL3::SDL3)
    add_test(NAME mod-fonts COMMAND test-mod-fonts "${PROJECT_SOURCE_DIR}/mods/fonts")
endif()

if(BUILD_TESTING)
    add_executable(test-mod-settings ${PROJECT_SOURCE_DIR}/tests/original_input_rules.c)
    target_include_directories(test-mod-settings PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-mod-settings PRIVATE PE_MOD_SETTINGS_TEST=1 __psyz)
    target_link_libraries(test-mod-settings PRIVATE psyz)
    add_test(NAME mod-settings-save-safety COMMAND test-mod-settings "${CMAKE_CURRENT_BINARY_DIR}/settings-evidence")

    add_executable(test-mod-crash-tail ${PROJECT_SOURCE_DIR}/tests/pe_mod_crash_tail_test.c host/pe_mod_core.c host/pe_mod_host.c host/pe_save.c host/pe_save_query.c host/pe_registry.c
        host/pe_legacy_guard.c host/pe_api_native.c host/pe_game_facts.c host/pe_content_api.c host/pe_economy_policy.c
        host/pe_recovery_snapshot.c host/pe_extension_store.c host/pe_inventory_api.c host/pe_shop_api.c host/pe_profile_transactions.c)
    target_include_directories(test-mod-crash-tail PRIVATE ${PROJECT_SOURCE_DIR}/include host
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-crash-tail PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-crash-tail PRIVATE psyz)
    add_test(NAME mod-crash-save-tail COMMAND test-mod-crash-tail)

    add_executable(test-mod-econ-store ${PROJECT_SOURCE_DIR}/tests/pe_mod_econ_store_test.c pe_economy/pe_econ_store.c pe_economy/pe_econ_config.c pe_economy/pe_econ_engine.c
        host/pe_mod_core.c host/pe_mod_host.c host/pe_save.c host/pe_save_query.c host/pe_registry.c
        host/pe_legacy_guard.c host/pe_api_native.c host/pe_game_facts.c host/pe_content_api.c host/pe_economy_policy.c
        host/pe_recovery_snapshot.c host/pe_extension_store.c host/pe_inventory_api.c host/pe_shop_api.c host/pe_profile_transactions.c)
    target_include_directories(test-mod-econ-store PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_economy
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-econ-store PRIVATE __psyz PE_MODS=1 PE_ECON_STORE_TEST=1)
    target_compile_options(test-mod-econ-store PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    target_link_libraries(test-mod-econ-store PRIVATE psyz)
    add_test(NAME mod-econ-store COMMAND test-mod-econ-store)

    add_executable(test-mod-alone-save ${PROJECT_SOURCE_DIR}/tests/pe_mod_alone_save_test.c host/pe_mod_core.c host/pe_mod_host.c host/pe_save.c host/pe_save_query.c host/pe_registry.c
        host/pe_legacy_guard.c host/pe_api_native.c host/pe_game_facts.c host/pe_content_api.c host/pe_economy_policy.c
        host/pe_recovery_snapshot.c host/pe_extension_store.c host/pe_inventory_api.c host/pe_shop_api.c host/pe_profile_transactions.c)
    target_include_directories(test-mod-alone-save PRIVATE ${PROJECT_SOURCE_DIR}/include host
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-alone-save PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-alone-save PRIVATE psyz)
    add_test(NAME mod-alone-save COMMAND test-mod-alone-save)
endif()

if(BUILD_TESTING AND "pe_qol" IN_LIST PE_MOD_LIST)
    add_executable(test-mod-inventory ${PROJECT_SOURCE_DIR}/tests/pe_mod_inventory_test.c
        pe_qol/pe_key_items.c pe_qol/pe_bag_sort.c pe_stacks/pe_stacks.c host/pe_save.c
        ${PROJECT_SOURCE_DIR}/src/main/item/armor_capacity.c
        ${PROJECT_SOURCE_DIR}/src/main/item/swap.c)
    add_executable(test-mod-inventory-menu ${PROJECT_SOURCE_DIR}/tests/pe_mod_inventory_menu_test.c
        pe_qol/pe_inventory_menu.c)
    add_executable(test-mod-field-weapon ${PROJECT_SOURCE_DIR}/tests/pe_mod_field_weapon_test.c)
    foreach(target test-mod-inventory test-mod-inventory-menu test-mod-field-weapon)
        target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_qol)
        target_compile_definitions(${target} PRIVATE __psyz PE_MODS=1 PE_INTERFACE_TEXT_FALLBACK=1)
        target_link_libraries(${target} PRIVATE psyz)
        if(MSVC)
            target_compile_options(${target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target} PRIVATE -UNDEBUG)
        endif()
    endforeach()
    add_test(NAME mod-inventory COMMAND test-mod-inventory)
    add_test(NAME mod-inventory-menu COMMAND test-mod-inventory-menu)
    add_test(NAME mod-field-weapon COMMAND test-mod-field-weapon)
endif()

if(BUILD_TESTING)
    add_executable(test-mod-save ${PROJECT_SOURCE_DIR}/tests/pe_mod_save_test.c host/pe_save.c)
    target_include_directories(test-mod-save PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-mod-save PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-save PRIVATE psyz)
    add_test(NAME mod-save-records COMMAND test-mod-save)
    add_executable(test-mod-save-core ${PROJECT_SOURCE_DIR}/tests/pe_save_core_test.c host/pe_save_core.c)
    set_property(TARGET test-mod-save-core PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/host)
    target_compile_options(test-mod-save-core PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    add_test(NAME mod-save-core COMMAND test-mod-save-core)
    add_executable(test-tex-mgr ${PROJECT_SOURCE_DIR}/tests/pe_tex_mgr_test.c host/pe_tex_mgr.c)
    set_property(TARGET test-tex-mgr PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/host)
    add_executable(test-tex-host ${PROJECT_SOURCE_DIR}/tests/pe_tex_host_test.c host/pe_tex_host_pe1.c host/pe_tex_mgr.c)
    set_property(TARGET test-tex-host PROPERTY INCLUDE_DIRECTORIES $<TARGET_PROPERTY:pe-mods,INCLUDE_DIRECTORIES>)
    target_compile_definitions(test-tex-host PRIVATE __psyz PE_MODS=1)
    foreach(target test-tex-mgr test-tex-host)
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    endforeach()
    add_test(NAME mod-tex-mgr COMMAND test-tex-mgr)
    add_test(NAME mod-tex-host COMMAND test-tex-host)
    # What each frame costs: the meter's rules, churn told once a scene, each scene's worst frame in the log.
    add_executable(test-frame-cost ${PROJECT_SOURCE_DIR}/tests/pe_frame_cost_test.c host/pe_frame_cost.c host/pe_frame_cost_host.c)
    set_property(TARGET test-frame-cost PROPERTY INCLUDE_DIRECTORIES $<TARGET_PROPERTY:pe-mods,INCLUDE_DIRECTORIES>)
    target_compile_definitions(test-frame-cost PRIVATE __psyz PE_MODS=1)
    target_compile_options(test-frame-cost PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    add_test(NAME mod-frame-cost COMMAND test-frame-cost)
    # HD packs (docs/HD_PACKS.md): manifests, layouts, priority, fallback to the original, safe paths;
    # and an HD picture cut into GPU tiles over its native picture.
    add_executable(test-hd-pack ${PROJECT_SOURCE_DIR}/tests/pe_hd_pack_test.c host/pe_hd_pack.c import/core/pe_imp_json.c)
    set_property(TARGET test-hd-pack PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/host ${CMAKE_CURRENT_SOURCE_DIR}/import/core)
    add_executable(test-hd-tiles ${PROJECT_SOURCE_DIR}/tests/pe_hd_tiles_test.c host/pe_hd_tiles.c)
    set_property(TARGET test-hd-tiles PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/host)
    foreach(target test-hd-pack test-hd-tiles)
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    endforeach()
    add_test(NAME mod-hd-pack COMMAND test-hd-pack)
    add_test(NAME mod-hd-tiles COMMAND test-hd-tiles)
    # The game texture memory ledger: claims, the game's images, clashes told once, each battle's map.
    add_executable(test-vram-ledger ${PROJECT_SOURCE_DIR}/tests/pe_vram_ledger_test.c host/pe_vram_ledger.c)
    set_property(TARGET test-vram-ledger PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/host)
    add_executable(test-vram-host ${PROJECT_SOURCE_DIR}/tests/pe_vram_host_test.c host/pe_vram_host_pe1.c host/pe_vram_ledger.c)
    set_property(TARGET test-vram-host PROPERTY INCLUDE_DIRECTORIES $<TARGET_PROPERTY:pe-mods,INCLUDE_DIRECTORIES>)
    target_compile_definitions(test-vram-host PRIVATE __psyz PE_MODS=1)
    foreach(target test-vram-ledger test-vram-host)
        target_compile_options(${target} PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    endforeach()
    add_test(NAME mod-vram-ledger COMMAND test-vram-ledger)
    add_test(NAME mod-vram-host COMMAND test-vram-host)
    # The shared depth rule: a room's foreground masks and PE1's own models sort the same way at every room scale.
    add_executable(test-re-depth ${PROJECT_SOURCE_DIR}/tests/pe_re_depth_test.c)
    set_property(TARGET test-re-depth PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play)
    target_compile_options(test-re-depth PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)
    add_test(NAME mod-re-depth COMMAND test-re-depth)
    add_executable(test-portable-checkpoint ${PROJECT_SOURCE_DIR}/tests/pe_checkpoint_portable_test.c
        host/pe_save.c host/pe_extension_store.c)
    target_include_directories(test-portable-checkpoint PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-portable-checkpoint PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-portable-checkpoint PRIVATE psyz)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/portable-checkpoint-evidence")
    add_test(NAME mod-portable-checkpoint COMMAND test-portable-checkpoint
        "${CMAKE_CURRENT_BINARY_DIR}/portable-checkpoint-evidence")
endif()

if(BUILD_TESTING AND "pe_rebalance" IN_LIST PE_MOD_LIST)
    add_executable(test-mod-rebalance ${PROJECT_SOURCE_DIR}/tests/pe_mod_rebalance_test.c
        pe_rebalance/pe_mod_effects.c ${PROJECT_SOURCE_DIR}/src/main/battle/enemy_movement.c)
    target_include_directories(test-mod-rebalance PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-mod-rebalance PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-rebalance PRIVATE psyz)
    if(MINGW)
        # COFF unwind tables retain unused entry points from the whole original module.
        # This fixture tests damage only; the game keeps its normal unwind metadata.
        target_compile_options(test-mod-rebalance PRIVATE -fno-asynchronous-unwind-tables)
    endif()
    add_test(NAME mod-rebalance-vanilla COMMAND test-mod-rebalance --vanilla)
    add_test(NAME mod-rebalance-saved-vanilla COMMAND test-mod-rebalance --saved-vanilla)
    add_test(NAME mod-rebalance-scoped COMMAND test-mod-rebalance --scoped)
    add_test(NAME mod-rebalance-poison COMMAND test-mod-rebalance --poison)
    add_test(NAME mod-rebalance-club COMMAND test-mod-rebalance --club)
endif()
if(BUILD_TESTING)
    add_test(NAME mod-preserve-save-tail COMMAND test-mod-save --opaque)
    add_test(NAME mod-save-registration-bounds COMMAND test-mod-save --overflow)
endif()

if(BUILD_TESTING AND "pe_rebalance" IN_LIST PE_MOD_LIST)
    add_executable(test-mod-atb ${PROJECT_SOURCE_DIR}/tests/pe_mod_atb_test.c
        pe_rebalance/pe_atb_items.c pe_rebalance/pe_pe_balance.c host/pe_game_facts.c)
    add_executable(test-mod-combine ${PROJECT_SOURCE_DIR}/tests/pe_mod_combine_colour_test.c
        pe_rebalance/pe_combine.c pe_rebalance/pe_panacea.c)
    add_executable(test-mod-pe ${PROJECT_SOURCE_DIR}/tests/pe_mod_pe_test.c pe_rebalance/pe_pe_balance.c)
    add_executable(test-mod-charms ${PROJECT_SOURCE_DIR}/tests/pe_mod_charms_test.c pe_qol/pe_charms.c)
    foreach(target test-mod-atb test-mod-combine test-mod-pe test-mod-charms)
        target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_rebalance pe_qol)
        target_compile_definitions(${target} PRIVATE __psyz PE_MODS=1 PE_INTERFACE_TEXT_FALLBACK=1)
        target_link_libraries(${target} PRIVATE psyz)
    endforeach()
    add_test(NAME mod-atb COMMAND test-mod-atb)
    add_test(NAME mod-combine COMMAND test-mod-combine)
    add_test(NAME mod-panacea-off COMMAND test-mod-combine --panacea-off)
    add_test(NAME mod-pe-vanilla COMMAND test-mod-pe --vanilla)
    add_test(NAME mod-pe-saved-vanilla COMMAND test-mod-pe --saved-vanilla)
    add_test(NAME mod-pe-cost COMMAND test-mod-pe --cost)
    add_test(NAME mod-pe-actor COMMAND test-mod-pe --actor)
    add_test(NAME mod-charms COMMAND test-mod-charms)
endif()

if(BUILD_TESTING AND "pe_randomizer" IN_LIST PE_MOD_LIST)
    # Every room through the real loader; the step listing feeds mods/pe_randomizer/tools.
    add_executable(test-mod-randomizer-rooms ${PROJECT_SOURCE_DIR}/tests/pe_mod_randomizer_rooms_test.c
        $<TARGET_OBJECTS:parasite-eve-test-disc>
        $<TARGET_OBJECTS:parasite-eve-original-akao>
        $<TARGET_OBJECTS:parasite-eve-original-camera>
        ${PE_COMMON_GAME_OBJECTS}
        ${pe_mod_runtime_objects}
        $<TARGET_OBJECTS:parasite-eve-original-actor-animation>
        $<TARGET_OBJECTS:parasite-eve-original-entity-textures>
        $<TARGET_OBJECTS:parasite-eve-original-pad>
        $<TARGET_OBJECTS:parasite-eve-original-shadow>)
    target_include_directories(test-mod-randomizer-rooms PRIVATE ${PROJECT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-randomizer-rooms PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-randomizer-rooms PRIVATE psyz)
    if(TARGET pe_download_json AND TARGET pe_download_zip)   # the wardrobe's pack reader, started with the mods
        target_link_libraries(test-mod-randomizer-rooms PRIVATE pe_download_json pe_download_zip)
    endif()
    # Second file: the randomizer's spot table against the walk (sites, and the GiveItems it leaves alone).
    # Third: actor models, VRAM words and TIM rectangles (battle rando model swap).
    add_test(NAME mod-randomizer-rooms COMMAND test-mod-randomizer-rooms
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-rooms.txt" "${CMAKE_CURRENT_BINARY_DIR}/randomizer-spots.txt"
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-models.txt")
    set_tests_properties(mod-randomizer-rooms PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer spots:")

    # The New York map (door target M0000): destinations, their enable bits and the room each pick loads.
    add_executable(test-mod-randomizer-exits ${PROJECT_SOURCE_DIR}/tests/pe_mod_randomizer_exits_test.c
        $<TARGET_OBJECTS:parasite-eve-test-disc>
        $<TARGET_OBJECTS:parasite-eve-original-akao>
        $<TARGET_OBJECTS:parasite-eve-original-camera>
        ${PE_COMMON_GAME_OBJECTS}
        ${pe_mod_runtime_objects}
        $<TARGET_OBJECTS:parasite-eve-original-actor-animation>
        $<TARGET_OBJECTS:parasite-eve-original-entity-textures>
        $<TARGET_OBJECTS:parasite-eve-original-pad>
        $<TARGET_OBJECTS:parasite-eve-original-shadow>)
    target_include_directories(test-mod-randomizer-exits PRIVATE ${PROJECT_SOURCE_DIR}/include
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-randomizer-exits PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-randomizer-exits PRIVATE psyz)
    if(TARGET pe_download_json AND TARGET pe_download_zip)   # the wardrobe's pack reader, started with the mods
        target_link_libraries(test-mod-randomizer-exits PRIVATE pe_download_json pe_download_zip)
    endif()
    add_test(NAME mod-randomizer-exits COMMAND test-mod-randomizer-exits
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-exits.txt")
    # Only the summary line counts as a pass: a run cut short with exit code 0 must fail.
    set_tests_properties(mod-randomizer-exits PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer exits:")

    # Battle rando models: enemy models, textures and rows swapped across rooms, through the real loader and spawn.
    add_executable(test-mod-randomizer-models ${PROJECT_SOURCE_DIR}/tests/pe_mod_randomizer_models_test.c
        $<TARGET_OBJECTS:parasite-eve-test-disc>
        $<TARGET_OBJECTS:parasite-eve-original-akao>
        $<TARGET_OBJECTS:parasite-eve-original-camera>
        ${PE_COMMON_GAME_OBJECTS}
        ${pe_mod_runtime_objects}
        $<TARGET_OBJECTS:parasite-eve-original-actor-animation>
        $<TARGET_OBJECTS:parasite-eve-original-entity-textures>
        $<TARGET_OBJECTS:parasite-eve-original-pad>
        $<TARGET_OBJECTS:parasite-eve-original-shadow>)
    target_include_directories(test-mod-randomizer-models PRIVATE ${PROJECT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer ${CMAKE_CURRENT_SOURCE_DIR}/host "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-randomizer-models PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-randomizer-models PRIVATE psyz)
    if(TARGET pe_download_json AND TARGET pe_download_zip)   # the wardrobe's pack reader, started with the mods
        target_link_libraries(test-mod-randomizer-models PRIVATE pe_download_json pe_download_zip)
    endif()
    add_test(NAME mod-randomizer-models COMMAND test-mod-randomizer-models
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-models-swap.txt")
    set_tests_properties(mod-randomizer-models PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer models:")
    # Room scripts run headless at given story values: which actors a room places, what its start writes.
    add_executable(test-mod-randomizer-run ${PROJECT_SOURCE_DIR}/tests/pe_mod_randomizer_run_test.c
        ${PROJECT_SOURCE_DIR}/tests/pe_stall_stack.c
        $<TARGET_OBJECTS:parasite-eve-test-disc>
        $<TARGET_OBJECTS:parasite-eve-original-akao>
        $<TARGET_OBJECTS:parasite-eve-original-camera>
        ${PE_COMMON_GAME_OBJECTS}
        ${pe_mod_runtime_objects}
        $<TARGET_OBJECTS:parasite-eve-original-actor-animation>
        $<TARGET_OBJECTS:parasite-eve-original-entity-textures>
        $<TARGET_OBJECTS:parasite-eve-original-pad>
        $<TARGET_OBJECTS:parasite-eve-original-shadow>)
    target_include_directories(test-mod-randomizer-run PRIVATE ${PROJECT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-mod-randomizer-run PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-mod-randomizer-run PRIVATE psyz)
    if(TARGET pe_download_json AND TARGET pe_download_zip)   # the wardrobe's pack reader, started with the mods
        target_link_libraries(test-mod-randomizer-run PRIVATE pe_download_json pe_download_zip)
    endif()
    # Without a runs file: every room once at V0x4a = 0. mods/pe_randomizer/tools/runlist.py writes a
    # fuller runs file from the story walk; run the test binary on it by hand (into randomizer-run.txt,
    # which this test's own output doesn't overwrite).
    add_test(NAME mod-randomizer-run COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-run-rooms.txt")
    set_tests_properties(mod-randomizer-run PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # The spots with a seed's layout patched in (tools/giveruns.py wrote the runs): each give hands out the
    # layout's item, and a spot's copy in another room gives nothing once its flag is set.
    add_test(NAME mod-randomizer-gives COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-gives.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/gives-runs.txt")
    set_tests_properties(mod-randomizer-gives PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # The same on Disc 2's image (PE_TEST_DISC2; skipped without it): after the disc change the rooms load
    # from disc 2, and every give still hands out the layout's item.
    add_test(NAME mod-randomizer-gives-disc2 COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-gives-disc2.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/gives-runs.txt")
    set_tests_properties(mod-randomizer-gives-disc2 PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy;PE_RUN_DISC2=1" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Story gates with the real mod (its host starts headless, files in randomizer-gate.txt.mods): a moved
    # key's lock answers "not held" until the story bit of the key's vanilla spot is set.
    add_test(NAME mod-randomizer-gate COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-gate.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/gate-runs.txt")
    set_tests_properties(mod-randomizer-gate PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # The enemy option end to end (tools/foegame-runs.txt): with F1 Randomize enemies on, the mod's own New Game puts
    # in seed 123456's foe plan; each room it moves has exactly those swaps, and its fight runs them and is won.
    add_test(NAME mod-randomizer-foegame COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-foegame.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foegame-runs.txt")
    set_tests_properties(mod-randomizer-foegame PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # The same lines in the game's own frame loop (PE_RUN_REAL): models load, the battle starts through op 85,
    # the foes' AI, hits and deaths are the game's, and Aya shoots until the battle is over. Fails a line whose
    # battle doesn't start or end, or where a foe leaves the room's floor; tools/realfights-known.txt lists the
    # lines known to end another way. About five minutes.
    add_test(NAME mod-randomizer-realfights COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-realfights.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foegame-runs.txt")
    set_tests_properties(mod-randomizer-realfights PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy;PE_RUN_REAL=1;PE_RUN_REAL_KNOWN=${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/realfights-known.txt"
        PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Story windows for the fill (tools/windowruns.py wrote the runs from the story walk): every table give
    # in every walk state of its room, every walked lock with and without its key. Data, no checks;
    # `windowruns.py table` turns the output into windows.txt.
    add_test(NAME mod-randomizer-windows COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-windows.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/windows-runs.txt")
    set_tests_properties(mod-randomizer-windows PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Chest revisits for Hard (tools/revisitruns.py wrote the runs): each chest of a key's day or earlier,
    # loaded at each story value where the key's lock asks, by its usual door. Data, no checks;
    # `revisitruns.py table` turns the output into revisit.txt.
    add_test(NAME mod-randomizer-revisit COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-revisit.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/revisit-runs.txt")
    set_tests_properties(mod-randomizer-revisit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Hard's moved doors with the real mod (files in randomizer-doors.txt.mods): each fires to its new room,
    # the new room places Aya on its floor and its doors fire; on Day 1 the doors stay vanilla.
    add_test(NAME mod-randomizer-doors COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-doors.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/door-runs.txt")
    set_tests_properties(mod-randomizer-doors PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Hard's key walks (tools/hardwalk.sh wrote the runs, hardwalk-runs.txt in build-mods/mods): every door the
    # walks to Hard's key chests went through, at the key's lock-time values, still fires to the same room.
    add_test(NAME mod-randomizer-hardwalk COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-hardwalk.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/hardwalk-runs.txt")
    set_tests_properties(mod-randomizer-hardwalk PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # Moved keys in chests on a full bag: cancelling leaves the key in the chest, the swap menu puts it in the bag.
    add_test(NAME mod-randomizer-bag COMMAND test-mod-randomizer-run
        "${CMAKE_CURRENT_BINARY_DIR}/randomizer-bag.txt" "${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/bag-runs.txt")
    set_tests_properties(mod-randomizer-bag PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
        ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Randomizer runs:")
    # The shipped generator (key moves on; tests/run_pe_randomizer_test.ps1 builds the same), for its --layouts.
    add_executable(test-mod-randomizer-keys ${PROJECT_SOURCE_DIR}/tests/pe_mod_randomizer_test.c
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_gen.c)
    target_include_directories(test-mod-randomizer-keys PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer)
    target_compile_definitions(test-mod-randomizer-keys PRIVATE PE_RAND_MOVE_KEYS=1)
    # Hard layouts of seeds 1..300 walked by tools/keysolve.py --hard (tools/keysolve_ctest.py). Needs the
    # story walk's outputs in build-mods/mods (tools/storyruns.sh, fixpoint.sh), else skipped.
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME mod-randomizer-keysolve COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/keysolve_ctest.py $<TARGET_FILE:test-mod-randomizer-keys> 300
            story-graph.txt randomizer-exits.txt ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_spots.h
            --runs rwin/base-fix.txt --zones @rwin/zones.list --hard ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_randomizer.c)
        set_tests_properties(mod-randomizer-keysolve PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900 LABELS "story-walk"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Enemy census (tools/enemyscan.py) from the rooms listing into enemies.txt, checked against the
        # bestiary's creature keys. Reads the disc (PE_TEST_DISC) for starting actors only; no game window.
        add_test(NAME mod-randomizer-enemies COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/enemyscan.py randomizer-rooms.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_collection/pe_collection_data.h --out enemies.txt --check)
        set_tests_properties(mod-randomizer-enemies PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
            DEPENDS mod-randomizer-rooms WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Enemy AI scan (tools/enemyai.py): what each census actor's script needs from its room (PM slots,
        # entity numbers, spawner events and vars) and the conflicts per pair, into enemy-ai.txt. Reads the
        # disc for the rooms' PM slot records; no game window.
        add_test(NAME mod-randomizer-enemyai COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/enemyai.py randomizer-rooms.txt enemies.txt
            --source ${PROJECT_SOURCE_DIR}/src/main/scene/room_load.c --out enemy-ai.txt --check)
        set_tests_properties(mod-randomizer-enemyai PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS "game-assets"
            DEPENDS mod-randomizer-enemies PASS_REGULAR_EXPRESSION "Enemy AI: 0 problems"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Battle randomizer stats: fights run headless with the real mod and the enemy ops on; each room's own
        # setup matches pe_rand_enemies.h, and a forced actor takes another's stat block, the rest unchanged.
        add_test(NAME mod-randomizer-battlestats COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/battlestats.py randomizer-battlestats.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_enemies.h
            --run $<TARGET_FILE:test-mod-randomizer-run> ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/battlestats-runs.txt)
        set_tests_properties(mod-randomizer-battlestats PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
            ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Battle stats: .* 0 problems"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Battle randomizer AI: a forced actor runs another room's script (with its model and numbers) in a fight
        # run headless with the real mod; the run test checks the script was given and run and the fight won.
        add_test(NAME mod-randomizer-battleai COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/battlestats.py randomizer-battleai.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_enemies.h
            --run $<TARGET_FILE:test-mod-randomizer-run> ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/battleai-runs.txt)
        set_tests_properties(mod-randomizer-battleai PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
            ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Battle stats: .* 0 problems"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Battle randomizer seed plans (seeds 1-3, the real generator's): each room whose own fight is won headless
        # runs it with every moved slot's foe (script and model) and must win it (tools/foeruns.py: foefights*.txt).
        add_test(NAME mod-randomizer-foefights COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foeruns.py $<TARGET_FILE:test-mod-randomizer-keys>
            $<TARGET_FILE:test-mod-randomizer-run> 1,2,3 enemies.txt randomizer-rooms.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_enemies.h
            --known ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foefights-known.txt)
        set_tests_properties(mod-randomizer-foefights PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600 LABELS "game-assets"
            ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Foe fights: .* 0 problems"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        # Every swap any seed can plan (tools/foeruns.py --pairs: each slot with each foe pe_rand_foes.h allows it),
        # fought the same way in the rooms whose own fight is won headless. A few minutes; rerun after a change to
        # the foe table, the AI swap or the generator's rules. foepairs-fails.txt lists the failing lines.
        add_test(NAME mod-randomizer-foepairs COMMAND ${Python3_EXECUTABLE} -I
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foeruns.py $<TARGET_FILE:test-mod-randomizer-keys>
            $<TARGET_FILE:test-mod-randomizer-run> 0 enemies.txt randomizer-rooms.txt
            ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_enemies.h --out foepairs
            --pairs ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/pe_rand_foes.h
            --known ${CMAKE_CURRENT_SOURCE_DIR}/pe_randomizer/tools/foepairs-known.txt)
        set_tests_properties(mod-randomizer-foepairs PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600 LABELS "game-assets"
            ENVIRONMENT "PSYZ_HEADLESS=1;SDL_AUDIODRIVER=dummy" PASS_REGULAR_EXPRESSION "Foe fights: .* 0 problems"
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    endif()
endif()

# Feature regressions must run under CTest on every supported platform, rather
# than only through the standalone PowerShell helpers.
function(pe_feature_test name)
    add_executable(test-mod-${name} ${ARGN})
    target_include_directories(test-mod-${name} PRIVATE ${PROJECT_SOURCE_DIR}/include host pe_economy pe_catalog pe_shops pe_collection pe_wardrobe pe_phone)
    # These isolated fixtures have no service host; full interface checks stay in pe-native-debug.
    target_compile_definitions(test-mod-${name} PRIVATE __psyz PE_MODS=1 PE_INTERFACE_TEXT_FALLBACK=1)
    target_link_libraries(test-mod-${name} PRIVATE psyz)
    if(MSVC)
        target_compile_options(test-mod-${name} PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-${name} PRIVATE -UNDEBUG)
    endif()
    if(MINGW)
        # Isolated fixtures include whole modules; discard unused entry points.
        target_compile_options(test-mod-${name} PRIVATE -fno-asynchronous-unwind-tables)
    endif()
    add_test(NAME mod-${name} COMMAND test-mod-${name})
endfunction()
if(BUILD_TESTING)
    add_executable(test-skin-write ${PROJECT_SOURCE_DIR}/tests/skin_write.c
        ${PROJECT_SOURCE_DIR}/tests/skin_write_header.c)
    if(MSVC)
        target_compile_options(test-skin-write PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-skin-write PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-skin-write COMMAND ${Python3_EXECUTABLE} -I
        ${PROJECT_SOURCE_DIR}/tests/skin_write.py $<TARGET_FILE:test-skin-write>)
    # Importer core and the RE2 reader on made-up data; PE_TEST_RE2_DISC adds the real disc.
    pe_feature_test(import ${PROJECT_SOURCE_DIR}/tests/pe_mod_import_test.c ${pe_import_sources}
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/world/pe_src_re2_sound.c pe_src_re2/world/pe_src_re2_music.c)
    target_include_directories(test-mod-import PRIVATE import/core import/world pe_src_re2)
    if(NOT PE_PS5_GAME)
        pe_feature_test(assets ${PROJECT_SOURCE_DIR}/tests/pe_mod_assets_test.c
            pe_assets/pe_assets.c ${pe_import_sources})
        target_include_directories(test-mod-assets PRIVATE import/core)
    endif()
    # The RE3 reader on a made-up person; PE_TEST_RE3_DISC adds every player file on the disc.
    pe_feature_test(re3 ${PROJECT_SOURCE_DIR}/tests/pe_mod_re3_test.c ${pe_import_sources}
        pe_src_re3/pe_src_re3_pld.c pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-re3 PRIVATE import/core pe_src_re3)
    # RE3's enemies: the PC folder (rofs archives), EMD models with their moves, enemy sound banks,
    # on made-up data; PE_TEST_RE3_PC (the RE3 PC folder) adds Nemesis (EM34, E_34) read for real.
    pe_feature_test(re3-enemy ${PROJECT_SOURCE_DIR}/tests/pe_mod_re3_enemy_test.c ${pe_import_sources}
        pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_tones.c pe_src_re3/pe_src_re3_enemies.c pe_src_re3/pe_src_re3_pld.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-re3-enemy PRIVATE import/core pe_src_re3)
    set_tests_properties(mod-re3-enemy PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    # The RE1 reader on a made-up person; PE_TEST_RE1_DISC adds the four people on the disc.
    pe_feature_test(re1 ${PROJECT_SOURCE_DIR}/tests/pe_mod_re1_test.c ${pe_import_sources}
        pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c)
    target_include_directories(test-mod-re1 PRIVATE import/core pe_src_re1)
    # The Dino Crisis reader on a made-up archive; PE_TEST_DC1_DISC adds Regina's four outfits.
    pe_feature_test(dc1 ${PROJECT_SOURCE_DIR}/tests/pe_mod_dc1_test.c ${pe_import_sources}
        pe_src_dc1/pe_src_dc1_archive.c pe_src_dc1/pe_src_dc1_core.c pe_src_dc1/world/pe_src_dc1_sound.c)
    target_include_directories(test-mod-dc1 PRIVATE import/core pe_src_dc1)
    # The FF8 battle character reader on a made-up .DAT; PE_TEST_FF8_DISC adds all 17 party models,
    # and with PE_TEST_DISC builds them as PE1 Wardrobe costumes.
    pe_feature_test(ff8 ${PROJECT_SOURCE_DIR}/tests/pe_mod_ff8_test.c ${pe_import_sources}
        pe_src_ff8/pe_src_ff8_model.c pe_src_ff8/pe_src_ff8_weapon.c pe_wardrobe/adapters/pe1/pe1_fit_check.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-ff8 PRIVATE import/core pe_src_ff8 pe_wardrobe)
    target_compile_definitions(test-mod-ff8 PRIVATE PE_FF8_SKIN_BUILD=1 "PE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
    set_tests_properties(mod-ff8 PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 600)
    # Music playback on made-up songs; PE_TEST_RE2_DISC adds RE2's MAIN00 (PE_TEST_SEQ_WAV writes it out).
    pe_feature_test(seq ${PROJECT_SOURCE_DIR}/tests/pe_mod_seq_test.c ${pe_import_sources}
        pe_src_re2/world/pe_src_re2_music.c pe_src_re1/world/pe_src_re1_music.c pe_src_re3/world/pe_src_re3_music.c)
    target_include_directories(test-mod-seq PRIVATE import/core pe_src_re2 pe_src_re1 pe_src_re3)
    # Streamed (CD-XA) audio on made-up sectors; PE_TEST_DC1_DISC adds Dino Crisis's music.
    pe_feature_test(xa ${PROJECT_SOURCE_DIR}/tests/pe_mod_xa_test.c ${pe_import_sources}
        pe_src_dc1/world/pe_src_dc1_music.c)
    target_include_directories(test-mod-xa PRIVATE import/core pe_src_dc1)
    # AKAO (FF7) playback on made-up songs; PE_TEST_FF7_DISC adds FF7 CD1's music.
    pe_feature_test(akao ${PROJECT_SOURCE_DIR}/tests/pe_mod_akao_test.c ${pe_import_sources}
        pe_src_ff7/pe_src_ff7.c pe_src_ff7/world/pe_src_ff7_world.c pe_src_ff7/world/pe_src_ff7_instruments.c pe_src_ff7/world/pe_src_ff7_music.c pe_src_ff7/pe_src_ff7_model.c pe_src_ff7/pe_src_ff7_lzs.c
        pe_src_ff7/pe_src_ff7_weapon.c)
    target_include_directories(test-mod-akao PRIVATE import/core pe_src_ff7)
    # FF7's people (battle and field models), their weapons and colour faces on made-up models;
    # PE_TEST_FF7_DISC reads Cloud's from disc 1, and with PE_TEST_DISC builds them as costumes.
    pe_feature_test(ff7-model ${PROJECT_SOURCE_DIR}/tests/pe_mod_ff7_model_test.c ${pe_import_sources}
        pe_src_ff7/pe_src_ff7_model.c pe_src_ff7/pe_src_ff7_lzs.c pe_src_ff7/pe_src_ff7_weapon.c pe_src_ff7/world/pe_src_ff7_music.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-ff7-model PRIVATE import/core pe_src_ff7)
    target_compile_definitions(test-mod-ff7-model PRIVATE PE_FF7_SKIN_BUILD=1 "PE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
    set_tests_properties(mod-ff7-model PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 600)
    # MDEC frames and room backgrounds; PE_TEST_RE1/2/3_DISC decode every room view on those discs
    # (PE_TEST_ROOMS_DIR writes them out).
    pe_feature_test(mdec ${PROJECT_SOURCE_DIR}/tests/pe_mod_mdec_test.c ${pe_import_sources}
        pe_src_re1/world/pe_src_re1_rooms.c pe_src_re2/world/pe_src_re2_rooms.c pe_src_re3/world/pe_src_re3_rooms.c
        ${PROJECT_SOURCE_DIR}/src/overlays/mdec_diag/vlc_build.c)
    target_include_directories(test-mod-mdec PRIVATE import/core pe_src_re1 pe_src_re2 pe_src_re3)
    # RE2/RE3 room logic on a made-up room; PE_TEST_RE2_DISC / PE_TEST_RE3_DISC read every room's scripts.
    pe_feature_test(rdt ${PROJECT_SOURCE_DIR}/tests/pe_mod_rdt_test.c ${pe_import_sources}
        pe_src_re2/world/pe_src_re2_logic.c pe_src_re1/world/pe_src_re1_door.c pe_src_re2/world/pe_src_re2_door.c pe_src_re3/world/pe_src_re3_door.c
        pe_src_re1/world/pe_src_re1_items.c pe_src_re2/world/pe_src_re2_items.c pe_src_re3/world/pe_src_re3_items.c pe_src_re3/world/pe_src_re3_logic.c pe_src_re3/world/pe_src_re3_music.c
        pe_src_re1/world/pe_src_re1_movies.c pe_src_re2/world/pe_src_re2_movies.c pe_src_re3/world/pe_src_re3_movies.c
        pe_src_re1/world/pe_src_re1_files.c pe_src_re2/world/pe_src_re2_files.c pe_src_re3/world/pe_src_re3_files.c
        pe_src_re2/world/pe_src_re2_objects.c pe_src_re2/pe_src_re2_pld.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c pe_src_re1/world/pe_src_re1_objects.c
        pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c pe_src_re2/pe_src_re2_emd.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_logic.c pe_src_re3/pe_src_re3_emd.c pe_src_re3/pe_src_re3_pld.c
        ${PROJECT_SOURCE_DIR}/src/overlays/mdec_diag/vlc_build.c)
    target_include_directories(test-mod-rdt PRIVATE host import/core pe_src_re1 pe_src_re2 pe_src_re3)
    # The fit layer on made-up models (no disc): people, refusals with reasons, what each use drops.
    pe_feature_test(fit ${PROJECT_SOURCE_DIR}/tests/pe_mod_fit_test.c ${pe_import_core_sources})
    target_include_directories(test-mod-fit PRIVATE import/core)
    # The Wardrobe's weapons on view: imported models as viewer models (made-up), and with
    # PE_TEST_DISC / PE_TEST_RE1/2/3_DISC / PE_TEST_FF8_DISC Aya's held gun and those games' weapons, listed by name and
    # drawn as the screen draws them (PE_TEST_WEAPONS_ALL: every one).
    pe_feature_test(weapon-view ${PROJECT_SOURCE_DIR}/tests/pe_mod_weapon_view_test.c ${pe_import_core_sources}
        host/pe_model.c host/pe_model_view.c host/pe_model_imp.c pe_wardrobe/pe_weapon_list.c pe_wardrobe/adapters/pe1/pe1_weapons.c
        pe_src_ff8/pe_src_ff8_model.c pe_src_ff8/pe_src_ff8_weapon.c
        pe_src_ff7/pe_src_ff7_model.c pe_src_ff7/pe_src_ff7_lzs.c pe_src_ff7/pe_src_ff7_weapon.c
        pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c
        pe_src_re3/pe_src_re3_pld.c pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-weapon-view PRIVATE import/core pe_src_re1 pe_src_re2 pe_src_re3 pe_src_ff7 pe_src_ff8 pe_wardrobe)
    set_tests_properties(mod-weapon-view PROPERTIES TIMEOUT 600 ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    # How Aya holds them (made-up, and a made-up FF7 weapon); with PE_TEST_FF8_DISC that game's looks, and
    # with PE_TEST_DISC too a picture of each in her hand beside her own weapons (weapon-hold.ppm). The
    # test includes host/pe_model*.c.
    pe_feature_test(weapon-hold ${PROJECT_SOURCE_DIR}/tests/pe_mod_weapon_hold_test.c ${pe_import_core_sources}
        host/pe_model_imp.c pe_wardrobe/adapters/pe1/pe1_weapon_fit.c pe_wardrobe/adapters/pe1/pe1_weapon_pack.c
        pe_wardrobe/adapters/pe1/pe1_bodies.c
        pe_src_ff7/pe_src_ff7_model.c pe_src_ff7/pe_src_ff7_lzs.c pe_src_ff7/pe_src_ff7_weapon.c
        pe_src_ff8/pe_src_ff8_model.c pe_src_ff8/pe_src_ff8_weapon.c)
    target_include_directories(test-mod-weapon-hold PRIVATE import/core pe_src_ff7 pe_src_ff8 pe_wardrobe)
    set_tests_properties(mod-weapon-hold PROPERTIES TIMEOUT 600 ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    # A look in her hand: when it goes on and comes off, with the game, imports and texture manager faked.
    pe_feature_test(weapon-worn ${PROJECT_SOURCE_DIR}/tests/pe_mod_weapon_worn_test.c pe_wardrobe/pe_weapon_look.c
        pe_wardrobe/adapters/pe1/pe1_weapon_worn.c pe_wardrobe/adapters/pe1/pe1_weapon_fit.c pe_wardrobe/adapters/pe1/pe1_weapon_pack.c
        pe_wardrobe/adapters/pe1/pe1_bodies.c)
    target_include_directories(test-mod-weapon-worn PRIVATE import/core pe_wardrobe)
    # The names of the parts of Aya's bodies, against the models on the disc.
    pe_feature_test(aya-bodies ${PROJECT_SOURCE_DIR}/tests/pe_mod_aya_bodies_test.c pe_wardrobe/adapters/pe1/pe1_bodies.c ${pe_import_sources})
    target_include_directories(test-mod-aya-bodies PRIVATE import/core import/targets/pe1 pe_wardrobe)
    # One game pack per game (pe_re_game_pack.h, T0-22) and every rule family its tables are in: a target
    # that links the session links these too.
    set(pe_re_game_pack_sources pe_re_play/pe_re_game_pack.c pe_re_play/pe_re_game_re2.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_battle.c pe_re_play/pe_re_battle_re2.c pe_re_play/pe_re_tuning.c
        pe_re_play/pe_re_feedback.c pe_re_play/pe_re_objects.c pe_re_play/pe_re_reaction.c pe_re_play/pe_re_question.c
        pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_tank.c
        pe_re_play/pe_re_item_rules_re2.c pe_re_play/pe_re_feedback_re2.c pe_re_play/pe_re_objects_re2.c
        pe_re_play/pe_re_reaction_re2.c pe_re_play/pe_re_question_re2.c pe_re_play/pe_re_computer_re2.c
        pe_re_play/pe_re_skip_re2.c pe_re_play/pe_re_reach_re2.c pe_re_play/pe_re_tank_re2.c
        pe_re_play/pe_re_tuning_re2.c pe_re_play/pe_re_rooms_re2.c pe_re_play/pe_re_music_re2.c
        pe_re_play/pe_re_movies_re2.c pe_re_play/pe_re_title_re2.c pe_re_play/pe_re_game_re1.c
        pe_re_play/pe_re_game_re3.c pe_re_play/pe_re_game_dc1.c pe_re_play/pe_re_enemies_re2.c
        pe_re_play/pe_re_drops.c pe_re_play/pe_re_drops_re2.c)
    pe_feature_test(re-battle ${PROJECT_SOURCE_DIR}/tests/pe_mod_re_battle_test.c
        pe_re_play/pe_re_battle.c pe_re_play/pe_re_battle_re2.c pe_re_play/pe_re_tuning.c pe_re_play/pe_re_melee.c pe_re_play/pe_re_shop.c
        pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c pe_re_play/pe_re_sce.c ${pe_re_game_pack_sources}
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-mod-re-battle PRIVATE host import/core pe_re_play)
    # Pursuit and joining against real collision: furniture, a locked door, floors, a full room (T1-5).
    pe_feature_test(re-crowd ${PROJECT_SOURCE_DIR}/tests/pe_re_crowd_test.c
        pe_re_play/pe_re_battle.c pe_re_play/pe_re_battle_re2.c pe_re_play/pe_re_tuning.c
        pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c pe_re_play/pe_re_sce.c ${pe_re_game_pack_sources}
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-mod-re-crowd PRIVATE host import/core pe_re_play)
    # RE2's effect pool and move routines (pe_re_esp.c, from ESP.C and ESP_R.C) against a made-up effect.
    pe_feature_test(re-esp ${PROJECT_SOURCE_DIR}/tests/pe_re_esp_test.c pe_re_play/pe_re_esp.c)
    target_include_directories(test-mod-re-esp PRIVATE pe_re_play)
    # The shared and guest layers linked with no host (docs/CROSS_GAME_HOSTING.md): no engine headers,
    # defines or libraries. With the mod framework's core and F1 rows, the headless RE host,
    # tests/pe_null_host.c and the test's backend are the whole host contract.
    file(GLOB pe_host_free_guests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_src_*/*.c)
    if(PE_RE_PLAY)
        file(GLOB pe_host_free_world CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_src_*/world/*.c)
        list(APPEND pe_host_free_guests ${pe_host_free_world})
    endif()
    file(GLOB pe_host_free_import CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_import/*.c)
    if(PE_RE_PLAY)
        list(APPEND pe_host_free_import ${CMAKE_CURRENT_SOURCE_DIR}/pe_import/rooms/pe_import_rooms.c)
    endif()
    add_executable(test-host-free-link ${PROJECT_SOURCE_DIR}/tests/pe_host_free_link_test.c
        ${PROJECT_SOURCE_DIR}/tests/pe_null_host.c ${PROJECT_SOURCE_DIR}/tests/pe_re_headless_host.c
        ${pe_import_core_sources} ${pe_import_world_sources} ${pe_host_free_guests}
        ${pe_host_free_import} ${pe_re_play_core_sources} host/pe_trip_result.c host/pe_mod_core.c host/pe_mod_menu.c host/pe_mod_panel_core.c host/pe_save_core.c host/pe_tex_mgr.c)
    target_compile_definitions(test-host-free-link PRIVATE PE_HEADLESS_REAL_MOD_CORE
        PE_HOST_FREE_DIR="${CMAKE_CURRENT_BINARY_DIR}/host-free-link")
    file(GLOB pe_host_free_guest_dirs LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/pe_src_*)
    # Only these: not the directory-wide PE1 target folder (import/targets/pe1).
    set_property(TARGET test-host-free-link PROPERTY INCLUDE_DIRECTORIES
        ${CMAKE_CURRENT_SOURCE_DIR}/host ${CMAKE_CURRENT_SOURCE_DIR}/import/core
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play ${CMAKE_CURRENT_SOURCE_DIR}/pe_import ${pe_host_free_guest_dirs})
    target_link_libraries(test-host-free-link PRIVATE SDL3::SDL3)
    add_test(NAME mod-host-free-link COMMAND test-host-free-link)
    # A standalone second ReHost adapter (mods/pe_re_play/hosts/stub/re_host_stub.c) proving the
    # ReHost boundary (docs/RE_HOST_ADAPTERS.md) with no PE1 headers, libraries or host mods.
    add_executable(test-re-host-stub ${PROJECT_SOURCE_DIR}/tests/pe_re_host_stub_test.c
        pe_re_play/hosts/stub/re_host_stub.c
        ${pe_import_core_sources} ${pe_import_world_sources} ${pe_re_play_core_sources} host/pe_trip_result.c host/pe_mod_core.c host/pe_mod_menu.c)
    target_compile_definitions(test-re-host-stub PRIVATE
        PE_RE_STUB_DIR="${CMAKE_CURRENT_BINARY_DIR}/re-host-stub")
    set_property(TARGET test-re-host-stub PROPERTY INCLUDE_DIRECTORIES
        ${CMAKE_CURRENT_SOURCE_DIR}/host ${CMAKE_CURRENT_SOURCE_DIR}/import/core
        ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play/hosts/stub)
    target_link_libraries(test-re-host-stub PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-host-stub COMMAND test-re-host-stub)
    # RE2's typewriter save screen drawn as one picture (pe_re_card.c), on a made-up background and font.
    add_executable(test-re-card ${PROJECT_SOURCE_DIR}/tests/pe_re_card_test.c pe_re_play/pe_re_card.c)
    set_property(TARGET test-re-card PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play)
    add_test(NAME mod-re-card COMMAND test-re-card)
    # RE2's option screen (pe_re_config.c, after CONFIG.C): its moves, held-key steps, kept settings and drawing.
    add_executable(test-re-config ${PROJECT_SOURCE_DIR}/tests/pe_re_config_test.c pe_re_play/pe_re_config.c)
    set_property(TARGET test-re-config PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play
        ${CMAKE_CURRENT_SOURCE_DIR}/host ${CMAKE_CURRENT_SOURCE_DIR}/import/core ${CMAKE_CURRENT_SOURCE_DIR}/import/world)
    add_test(NAME mod-re-config COMMAND test-re-config)
    # Portable item rules provider and transactional inventory facade (Phase A, host-free).
    add_executable(test-mod-re-inv ${PROJECT_SOURCE_DIR}/tests/pe_mod_re_inv_test.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-mod-re-inv PRIVATE host import/core import/world pe_re_play)
    target_link_libraries(test-mod-re-inv PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-inv COMMAND test-mod-re-inv)
    # The PE1 host's gear for every game: each part's upgrade rides the plain gun's PE gun, stronger.
    add_executable(test-re-gear-pe1 ${PROJECT_SOURCE_DIR}/tests/pe_re_gear_pe1_test.c
        pe_re_play/hosts/pe1/pe_re_gear.c pe_re_play/hosts/pe1/pe_re_gear_re2.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-re-gear-pe1 PRIVATE host import/core import/world pe_re_play
        pe_re_play/hosts/pe1 ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(test-re-gear-pe1 PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-gear-pe1 COMMAND test-re-gear-pe1)
    # RE-Play's save section against frozen images of every save version (tests/pe_re_save_fixtures.h,
    # tools/re_play_save_fixtures.py): decode, upgrade, save again, refusals, random damage. Host-free.
    add_executable(test-re-save ${PROJECT_SOURCE_DIR}/tests/pe_re_save_test.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-re-save PRIVATE host import/core import/world pe_re_play
        ${PROJECT_SOURCE_DIR}/tests)
    target_link_libraries(test-re-save PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-save COMMAND test-re-save)
    # Story packs: reading, mistakes, two packs at once, and the session telling a message in a pack's words.
    add_executable(test-re-story ${PROJECT_SOURCE_DIR}/tests/pe_re_story_test.c
        pe_re_play/pe_re_story.c pe_re_play/pe_re_story_list.c pe_re_play/hosts/pe1/pe_re_story_files.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-re-story PRIVATE host import/core import/world pe_re_play
        pe_re_play/hosts/pe1 ${PROJECT_SOURCE_DIR}/tests)
    target_link_libraries(test-re-story PRIVATE SDL3::SDL3)
    target_compile_definitions(test-re-story PRIVATE
        PE_RE_STORY_EXAMPLE="${PROJECT_SOURCE_DIR}/docs/re_story_example/barry_at_kendos/pack.txt" PE_RE_STORY_GUIDE="${PROJECT_SOURCE_DIR}/docs/RE_STORY_GUIDE.md")
    add_test(NAME mod-re-story COMMAND test-re-story)
    # The sound audit: clip checks, the decoder's stop at a loop end, effect tables, a made-up import (T0-4).
    add_executable(test-re-audio ${PROJECT_SOURCE_DIR}/tests/pe_re_audio_test.c pe_re_play/pe_re_audio.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-re-audio PRIVATE host import/core import/world pe_re_play)
    target_link_libraries(test-re-audio PRIVATE SDL3::SDL3 m)
    add_test(NAME mod-re-audio COMMAND test-re-audio)
    # The same audit over an imported store: pe-re-audio-audit <store> [game] (exit 0 clean, 1 findings).
    add_executable(pe-re-audio-audit ${PROJECT_SOURCE_DIR}/tools/re_play_audio_audit.c pe_re_play/pe_re_audio.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        pe_src_re2/world/pe_src_re2_sound.c pe_src_re2/world/pe_src_re2_logic.c pe_src_re2/world/pe_src_re2_door.c
        pe_src_re2/pe_src_re2_pld.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(pe-re-audio-audit PRIVATE host import/core import/world pe_re_play pe_src_re2)
    target_link_libraries(pe-re-audio-audit PRIVATE SDL3::SDL3 m)
    # Everything a story pack can name in an imported game: re-story-list <store> <game> (docs/RE_STORY_PACKS.md).
    add_executable(re-story-list ${PROJECT_SOURCE_DIR}/tools/re_story_list.c
        pe_re_play/pe_re_story.c pe_re_play/pe_re_story_list.c
        pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c
        pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c pe_re_play/pe_re_scd.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c pe_re_play/pe_re_esp.c
        pe_src_re1/world/pe_src_re1_logic.c pe_src_re1/world/pe_src_re1_items.c pe_src_re1/world/pe_src_re1_files.c pe_src_re1/pe_src_re1_emd.c
        pe_src_re2/world/pe_src_re2_logic.c pe_src_re2/world/pe_src_re2_items.c pe_src_re2/world/pe_src_re2_files.c pe_src_re2/world/pe_src_re2_sound.c pe_src_re2/pe_src_re2_pld.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/pe_src_re2_moves.c
        pe_src_re3/world/pe_src_re3_logic.c pe_src_re3/world/pe_src_re3_items.c pe_src_re3/world/pe_src_re3_files.c pe_src_re3/world/pe_src_re3_music.c pe_src_re3/pe_src_re3_pld.c pe_src_re3/pe_src_re3_emd.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(re-story-list PRIVATE host import/core import/world pe_re_play pe_src_re1 pe_src_re2 pe_src_re3)
    target_link_libraries(re-story-list PRIVATE SDL3::SDL3 m)
    # The pre-push check (tools/re_play_preflight.py) catches each problem it is for, on made-up cases.
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME mod-re-preflight COMMAND ${Python3_EXECUTABLE} -m unittest -v test_re_play_preflight
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tests)
        set_tests_properties(mod-re-preflight PROPERTIES ENVIRONMENT "CC=${CMAKE_C_COMPILER}")
        # The balance sims read RE2's presets from its game pack and model the inventory and drops design.
        add_test(NAME mod-re-balance-sim COMMAND ${Python3_EXECUTABLE} -m unittest -v test_re2_design_check
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tests)
        # Mapping another program's HD pictures onto the originals' names (tools/hd_pack_map.py).
        add_test(NAME mod-hd-pack-map COMMAND ${Python3_EXECUTABLE} -m unittest -v test_hd_pack_map
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tests)
        # The attack-clip audit's screening (tests/re_play_animation_audit.py): contact rows, touch blows, traces.
        add_test(NAME mod-enemy-animation-audit COMMAND ${Python3_EXECUTABLE} -m unittest -v test_re_play_animation_audit
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/tests)
    endif()
    # Portable menu controller, UI snapshot, and paginated text-dialogue fallback (Phase B, host-free).
    add_executable(test-mod-re-menu ${PROJECT_SOURCE_DIR}/tests/pe_mod_re_menu_test.c
        pe_re_play/pe_re_menu.c pe_re_play/pe_re_item_rules.c pe_re_play/pe_re_inv.c
        pe_re_play/pe_re_rules.c pe_re_play/pe_re_question.c pe_re_play/pe_re_computer.c pe_re_play/pe_re_skip.c pe_re_play/pe_re_reach.c pe_re_play/pe_re_walk_axes.c pe_re_play/pe_re_tank.c pe_re_play/pe_re_map.c pe_re_play/pe_re_docs.c pe_re_play/pe_re_save.c pe_re_play/pe_re_session.c ${pe_re_game_pack_sources}
        pe_re_play/pe_re_scd.c pe_re_play/pe_re_sce.c pe_re_play/pe_re_zone.c
        pe_re_play/pe_re_esp.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-mod-re-menu PRIVATE host import/core import/world pe_re_play)
    target_link_libraries(test-mod-re-menu PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-menu COMMAND test-mod-re-menu)
    # The same menus drawn into a picture, no window; PE_TEST_RE2_DISC adds the disc's own item icons.
    add_executable(test-mod-re-ui-draw ${PROJECT_SOURCE_DIR}/tests/pe_re_ui_draw_test.c
        pe_re_play/hosts/pe1/pe_re_ui_draw.c host/ui/pe_ui_raster.c
        $<TARGET_OBJECTS:pe-re-play-core>
        pe_src_re2/world/pe_src_re2_items.c pe_src_re2/world/pe_src_re2_files.c pe_src_re2/world/pe_src_re2_exe.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world>)
    target_include_directories(test-mod-re-ui-draw PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/main host import/core import/world pe_re_play pe_re_play/hosts/pe1 pe_src_re2)
    target_compile_definitions(test-mod-re-ui-draw PRIVATE PE_INTERFACE_TEXT_FALLBACK
        PE_RE_STORY_EXAMPLE="${PROJECT_SOURCE_DIR}/docs/re_story_example/barry_at_kendos/pack.txt")
    target_link_libraries(test-mod-re-ui-draw PRIVATE SDL3::SDL3)
    add_test(NAME mod-re-ui-draw COMMAND test-mod-re-ui-draw)
    # RE-Play's RE2 script tables against the decompilation's (pe_re2_decomp.h, generated by
    # tools/re2_decomp_tables.py; docs/RE2_SCRIPT_COMMANDS.md). No disc and no decompilation needed.
    add_executable(test-re2-decomp ${PROJECT_SOURCE_DIR}/tests/pe_re2_decomp_test.c)
    set_property(TARGET test-re2-decomp PROPERTY INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/pe_re_play)
    target_compile_definitions(test-re2-decomp PRIVATE PE_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
    add_test(NAME mod-re2-decomp COMMAND test-re2-decomp "${PROJECT_SOURCE_DIR}")
    # The play session (pe_re_play): zones, cameras and doors on a made-up room; with PE_TEST_RE2_DISC,
    # RE2's rooms walked door by door from the street.
    pe_feature_test(re-session ${PROJECT_SOURCE_DIR}/tests/pe_mod_re_session_test.c
        ${PROJECT_SOURCE_DIR}/tests/pe_re_headless_host.c
        pe_re_play/hosts/pe1/pe_re_play_mod.c pe_re_play/hosts/pe1/pe_re_story_files.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world> $<TARGET_OBJECTS:pe-re-play-core>
        pe_src_re2/world/pe_src_re2_logic.c pe_src_re2/world/pe_src_re2_rooms.c
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/world/pe_src_re2_items.c pe_src_re2/world/pe_src_re2_door.c)
    target_sources(test-mod-re-session PRIVATE pe_src_re2/world/pe_src_re2_files.c pe_src_re2/world/pe_src_re2_sound.c pe_src_re2/world/pe_src_re2_exe.c)
    target_sources(test-mod-re-session PRIVATE host/pe_trip_result.c pe_src_re2/pe_src_re2_enemies.c)   # the headless host's battle trip
    target_include_directories(test-mod-re-session PRIVATE host import/core pe_src_re2 pe_re_play pe_enemy_import)
    set_tests_properties(mod-re-session PROPERTIES TIMEOUT 600)
    # A scripted run through an RE-Play game with the real session (tests/pe_re_route_test.c; each
    # game's entry in tests/pe_re_route_<game>.c, RE2 first): doors, locks, pickups and item use as a
    # player meets them; reports how far it gets, what each room ran and drew, and the rooms to play first.
    pe_feature_test(re-route ${PROJECT_SOURCE_DIR}/tests/pe_re_route_test.c
        ${PROJECT_SOURCE_DIR}/tests/pe_re_route_re2.c ${PROJECT_SOURCE_DIR}/tests/pe_re_route_cover.c
        ${PROJECT_SOURCE_DIR}/tests/pe_re_route_heap.c ${PROJECT_SOURCE_DIR}/tests/pe_re_route_trace.c
        ${PROJECT_SOURCE_DIR}/tests/pe_re_headless_host.c
        pe_re_play/hosts/pe1/pe_re_play_mod.c pe_re_play/hosts/pe1/pe_re_story_files.c
        $<TARGET_OBJECTS:pe-import-core> $<TARGET_OBJECTS:pe-import-world> $<TARGET_OBJECTS:pe-re-play-core>
        pe_src_re2/world/pe_src_re2_logic.c pe_src_re2/world/pe_src_re2_rooms.c
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/world/pe_src_re2_items.c pe_src_re2/world/pe_src_re2_door.c)
    target_sources(test-mod-re-route PRIVATE host/pe_trip_result.c pe_src_re2/pe_src_re2_enemies.c)   # the headless host's battle trip
    target_sources(test-mod-re-route PRIVATE host/pe_frame_cost.c)   # each room's frames: the log written every frame fails
    target_sources(test-mod-re-route PRIVATE pe_src_re2/world/pe_src_re2_objects.c)   # room objects, for what each room draws
    target_sources(test-mod-re-route PRIVATE pe_src_re2/world/pe_src_re2_files.c)   # the common effect bank, for the effect audit
    target_include_directories(test-mod-re-route PRIVATE host import/core pe_src_re2 pe_re_play pe_enemy_import)
    set_tests_properties(mod-re-route PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)   # 77: no RE2 disc set
    # Model audit (not pass/fail): every Model on PE_TEST_RE1/2/3_DISC checked and measured into a CSV
    # (PE_AUDIT_OUT), to plan the model clean-up layer. Run by hand: build test-mod-model-audit, run it.
    pe_feature_test(model-audit ${PROJECT_SOURCE_DIR}/tests/pe_model_audit.c ${pe_import_sources}
        pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c pe_src_re1/world/pe_src_re1_objects.c
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/world/pe_src_re2_objects.c pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c
        pe_src_re3/pe_src_re3_pld.c pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-model-audit PRIVATE import/core pe_src_re1 pe_src_re2 pe_src_re3)
    # The skins builder against tools/re2-skin's output: needs PE_TEST_DISC and PE_TEST_RE2_DISC.
    pe_feature_test(skin-build ${PROJECT_SOURCE_DIR}/tests/pe_mod_skin_build_test.c ${pe_import_sources}
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-skin-build PRIVATE import/core pe_src_re2)
    target_compile_definitions(test-mod-skin-build PRIVATE "PE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
    set_tests_properties(mod-skin-build PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # Parasite Eve's own characters as skins against build_skin.py: needs PE_TEST_DISC and/or PE_TEST_JP_DISC.
    pe_feature_test(pe1-npc-skin ${PROJECT_SOURCE_DIR}/tests/pe_mod_pe1_npc_skin_test.c ${pe_import_sources}
        pe_wardrobe/adapters/pe1/pe1_npc_skin.c pe_wardrobe/adapters/pe1/pe1_aya_layout.c
        pe_wardrobe/adapters/pe1/pe1_disc_layout.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-pe1-npc-skin PRIVATE import/core pe_wardrobe)
    set_tests_properties(mod-pe1-npc-skin PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
    # The costume check (phase 1 of the general costume import): made-up models; with PE_TEST_DISC,
    # Aya against herself and Parasite Eve's own characters as costumes.
    pe_feature_test(fit-check ${PROJECT_SOURCE_DIR}/tests/pe_mod_fit_check_test.c ${pe_import_sources}
        pe_wardrobe/adapters/pe1/pe1_fit_check.c
        pe_wardrobe/adapters/pe1/pe1_npc_skin.c pe_wardrobe/adapters/pe1/pe1_aya_layout.c
        pe_wardrobe/adapters/pe1/pe1_disc_layout.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-fit-check PRIVATE import/core pe_wardrobe)
    set_tests_properties(mod-fit-check PROPERTIES TIMEOUT 1800)
    # Skeleton recognition: the canonical tree against the six games' hand rigs; with PE_TEST_DISC,
    # Aya against g_pe1_skeleton and Parasite Eve's own characters.
    file(GLOB pe_recognise_guests CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pe_src_*/*.c)
    pe_feature_test(recognise ${PROJECT_SOURCE_DIR}/tests/pe_mod_recognise_test.c ${pe_import_sources} ${pe_recognise_guests}
        pe_wardrobe/adapters/pe1/pe1_npc_skin.c pe_wardrobe/adapters/pe1/pe1_aya_layout.c
        pe_wardrobe/adapters/pe1/pe1_disc_layout.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    file(GLOB pe_recognise_guest_dirs LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/pe_src_*)
    target_include_directories(test-mod-recognise PRIVATE import/core pe_wardrobe ${pe_recognise_guest_dirs})
    set_tests_properties(mod-recognise PROPERTIES TIMEOUT 1800)
    # The costume's own proportions: Parasite Eve's characters as imported models, fitted rigid and
    # with their own bone lengths, both measured by the check. Needs PE_TEST_DISC.
    pe_feature_test(proportions ${PROJECT_SOURCE_DIR}/tests/pe_mod_proportions_test.c ${pe_import_sources}
        pe_wardrobe/adapters/pe1/pe1_fit_check.c
        pe_wardrobe/adapters/pe1/pe1_npc_skin.c pe_wardrobe/adapters/pe1/pe1_aya_layout.c
        pe_wardrobe/adapters/pe1/pe1_disc_layout.c
        ${pe_skin_packer_sources} pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-proportions PRIVATE import/core pe_wardrobe)
    target_compile_definitions(test-mod-proportions PRIVATE "PE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
    set_tests_properties(mod-proportions PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
    # The own-proportions costume build beside the first: its target, folder and name, and the option
    # reaching the game's packer. No discs.
    pe_feature_test(skin-variant ${PROJECT_SOURCE_DIR}/tests/pe_mod_skin_variant_test.c ${pe_import_sources}
        pe_wardrobe/pe_skin_target.c pe_wardrobe/pe_wardrobe_game.c)
    target_include_directories(test-mod-skin-variant PRIVATE import/core pe_wardrobe)
    target_compile_definitions(test-mod-skin-variant PRIVATE "PE_TEST_DIR=\"${CMAKE_CURRENT_BINARY_DIR}/skin-variant\"")
    if(TARGET pe_download_json AND TARGET pe_download_zip)
        # F1 > Import's scan and build, then the Wardrobe's pack reader loading the result.
        pe_feature_test(import-flow ${PROJECT_SOURCE_DIR}/tests/pe_mod_import_flow_test.c ${pe_import_sources}
            pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_sound.c pe_src_re1/world/pe_src_re1_music.c pe_src_re1/world/pe_src_re1_rooms.c pe_src_re1/world/pe_src_re1_logic.c pe_src_re1/world/pe_src_re1_door.c pe_src_re1/world/pe_src_re1_items.c pe_src_re1/world/pe_src_re1_movies.c pe_src_re1/world/pe_src_re1_files.c pe_src_re1/world/pe_src_re1_objects.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c pe_src_re1/pe_src_re1.c pe_src_re1/world/pe_src_re1_world.c pe_src_re2/pe_src_re2_pld.c pe_src_re2/world/pe_src_re2_sound.c pe_src_re2/world/pe_src_re2_music.c pe_src_re2/world/pe_src_re2_rooms.c pe_src_re2/world/pe_src_re2_logic.c pe_src_re2/world/pe_src_re2_door.c pe_src_re2/world/pe_src_re2_items.c pe_src_re2/world/pe_src_re2_movies.c pe_src_re2/world/pe_src_re2_files.c pe_src_re2/world/pe_src_re2_objects.c pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/pe_src_re2.c pe_src_re2/world/pe_src_re2_world.c pe_src_re2/world/pe_src_re2_exe.c pe_src_re2/pe_src_re2_enemies.c
            pe_src_re3/pe_src_re3_pld.c pe_src_re3/world/pe_src_re3_sound.c pe_src_re3/world/pe_src_re3_music.c pe_src_re3/world/pe_src_re3_rooms.c pe_src_re3/world/pe_src_re3_logic.c pe_src_re3/world/pe_src_re3_door.c pe_src_re3/world/pe_src_re3_items.c pe_src_re3/world/pe_src_re3_movies.c pe_src_re3/world/pe_src_re3_files.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c pe_src_re3/pe_src_re3.c pe_src_re3/world/pe_src_re3_world.c
            pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_tones.c pe_src_re3/pe_src_re3_enemies.c
            pe_src_dc1/pe_src_dc1_archive.c pe_src_dc1/pe_src_dc1_core.c pe_src_dc1/world/pe_src_dc1_sound.c pe_src_dc1/world/pe_src_dc1_music.c pe_src_dc1/pe_src_dc1.c pe_src_dc1/world/pe_src_dc1_world.c
            ${pe_skin_packer_sources} pe_wardrobe/pe_skin_target.c pe_wardrobe/pe_wardrobe_game.c
            pe_wardrobe/pe_packs.c pe_import/pe_import_job.c
            pe_enemy_import/pe_enemy_pack.c pe_enemy_import/pe_enemy_build.c pe_enemy_import/pe_enemy_target.c)
        target_include_directories(test-mod-import-flow PRIVATE import/core pe_src_re1 pe_src_re2 pe_src_re3 pe_src_dc1 pe_import pe_enemy_import)
        target_compile_definitions(test-mod-import-flow PRIVATE "PE_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
        target_link_libraries(test-mod-import-flow PRIVATE pe_download_json pe_download_zip)
        set_tests_properties(mod-import-flow PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800
            ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    endif()
endif()
if(BUILD_TESTING AND "pe_economy" IN_LIST PE_MOD_LIST)
    pe_feature_test(loot ${PROJECT_SOURCE_DIR}/tests/pe_mod_loot_test.c pe_economy/pe_econ_store.c pe_economy/pe_econ_config.c pe_economy/pe_econ_engine.c)
    pe_feature_test(loot-parity ${PROJECT_SOURCE_DIR}/tests/pe_mod_loot_parity_test.c pe_economy/pe_econ_store.c pe_economy/pe_econ_config.c pe_economy/pe_econ_engine.c)
    pe_feature_test(econ-config ${PROJECT_SOURCE_DIR}/tests/pe_mod_econ_config_test.c pe_economy/pe_econ_config.c)
    pe_feature_test(econ-engine ${PROJECT_SOURCE_DIR}/tests/pe_mod_econ_engine_test.c pe_economy/pe_econ_engine.c pe_economy/pe_econ_config.c)
    pe_feature_test(wayne-handin ${PROJECT_SOURCE_DIR}/tests/pe_mod_wayne_handin_test.c pe_economy/pe_econ_store.c pe_economy/pe_econ_config.c pe_economy/pe_econ_engine.c)
    pe_feature_test(junk-counter ${PROJECT_SOURCE_DIR}/tests/pe_mod_junk_counter_test.c pe_economy/pe_junk_counter.c)
    pe_feature_test(armor-effect-display ${PROJECT_SOURCE_DIR}/tests/pe_mod_armor_effect_display_test.c pe_catalog/pe_armor_effect_display.c)
    pe_feature_test(catalog-rules ${PROJECT_SOURCE_DIR}/tests/pe_mod_catalog_rules_test.c pe_catalog/pe_catalog.c pe_catalog/pe_dismantle.c host/pe_legacy_guard.c host/pe_game_facts.c)
    pe_feature_test(catalog-menu ${PROJECT_SOURCE_DIR}/tests/pe_mod_catalog_menu_test.c)
    pe_feature_test(catalog-wallet ${PROJECT_SOURCE_DIR}/tests/pe_mod_catalog_wallet_test.c pe_catalog/pe_catalog_wallet.c)
    pe_feature_test(requisition ${PROJECT_SOURCE_DIR}/tests/pe_mod_requisition_test.c pe_shops/pe_requisition.c host/pe_save.c pe_shops/pe_requisition_menu.c)
    pe_feature_test(smoke ${PROJECT_SOURCE_DIR}/tests/pe_mod_smoke_test.c pe_economy/pe_smoke.c)
    pe_feature_test(workshop ${PROJECT_SOURCE_DIR}/tests/pe_mod_workshop_test.c pe_shops/pe_workshop_model.c)
    pe_feature_test(ex-reward-scope ${PROJECT_SOURCE_DIR}/tests/pe_ex_reward_scope_test.c)
    pe_feature_test(carryover ${PROJECT_SOURCE_DIR}/tests/pe_mod_carryover_test.c pe_shops/pe_ex_carryover.c)
endif()
if(BUILD_TESTING)
    pe_feature_test(registry ${PROJECT_SOURCE_DIR}/tests/pe_mod_registry_test.c host/pe_registry.c)
    pe_feature_test(chrysler-save ${PROJECT_SOURCE_DIR}/tests/pe_chrysler_save_test.c)
    pe_feature_test(debug-control ${PROJECT_SOURCE_DIR}/tests/pe_mod_debug_control_test.c ${pe_debug_sources})   # host: any mod list
    pe_feature_test(combat-presets ${PROJECT_SOURCE_DIR}/tests/pe_combat_presets_test.c host/pe_combat_presets.c)
    target_compile_definitions(test-mod-combat-presets PRIVATE PE_COMBAT_PRESETS=1)
    pe_feature_test(encounter ${PROJECT_SOURCE_DIR}/tests/pe_encounter_test.c host/pe_encounter.c)   # random-encounter spots
    pe_feature_test(battle-space ${PROJECT_SOURCE_DIR}/tests/pe_battle_space_test.c host/pe_battle_space.c)   # T1, T2
endif()
if(BUILD_TESTING AND "pe_enemy_import" IN_LIST PE_MOD_LIST)
    # Imported enemy packs: loading, refusals, posing; with PE_TEST_ENEMY_PACK also a real pack.
    pe_feature_test(enemy-pack ${PROJECT_SOURCE_DIR}/tests/pe_enemy_pack_test.c pe_enemy_import/pe_enemy_pack.c)
    target_include_directories(test-mod-enemy-pack PRIVATE pe_enemy_import)
    target_link_libraries(test-mod-enemy-pack PRIVATE pe_download_json)
    set_tests_properties(mod-enemy-pack PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    # The shared enemy jump: the lickers' leap keeps its path, G4's jump and both its bites as RE2's.
    pe_feature_test(enemy-jump ${PROJECT_SOURCE_DIR}/tests/pe_enemy_jump_test.c pe_enemy_import/pe_enemy_jump.c
        pe_enemy_import/pe_enemy_jump_re2.c)
    target_include_directories(test-mod-enemy-jump PRIVATE pe_enemy_import)
    # The enemies builder: a made-up model and moves -> a pack that loads back (events, sounds, hit
    # frames); PE_TEST_RE3_PC adds Nemesis built from the RE3 PC folder through the importer's store.
    pe_feature_test(enemy-build ${PROJECT_SOURCE_DIR}/tests/pe_enemy_build_test.c pe_enemy_import/pe_enemy_build.c
        pe_enemy_import/pe_enemy_pack.c ${pe_import_sources}
        pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_tones.c pe_src_re3/pe_src_re3_enemies.c pe_src_re3/pe_src_re3_pld.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-enemy-build PRIVATE pe_enemy_import import/core pe_src_re3)
    target_link_libraries(test-mod-enemy-build PRIVATE pe_download_json)
    set_tests_properties(mod-enemy-build PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 300)
    # The profile guesser: idle, walk, hurt, die and attacks picked from a model's own moves; the
    # shared blow rules, and RE2's named blows kept in step with the importer's named clips.
    # The readers' room helpers too (import/world): a normal build drops the calls into them with
    # --gc-sections, a sanitizer build keeps them (T0-13).
    pe_feature_test(enemy-guess ${PROJECT_SOURCE_DIR}/tests/pe_enemy_guess_test.c pe_src_re2/pe_src_re2_enemies.c
        pe_enemy_import/pe_enemy_blow.c pe_enemy_import/pe_enemy_blows_re2.c
        pe_enemy_import/pe_enemy_jump.c pe_enemy_import/pe_enemy_jump_re2.c pe_enemy_import/pe_enemy_build.c pe_enemy_import/pe_enemy_pack.c ${pe_import_core_sources}
        import/world/pe_imp_rdt.c import/world/pe_imp_room.c
        pe_src_re1/pe_src_re1_emd.c pe_src_re1/world/pe_src_re1_anims.c pe_src_re1/pe_src_re1_moves.c pe_src_re1/world/pe_src_re1_objects.c
        pe_src_re2/pe_src_re2_pld.c pe_src_re2/pe_src_re2_emd.c pe_src_re2/world/pe_src_re2_objects.c pe_src_re2/world/pe_src_re2_rbj.c pe_src_re2/pe_src_re2_moves.c
        pe_src_re3/pe_src_re3_emd.c pe_src_re3/world/pe_src_re3_tones.c pe_src_re3/pe_src_re3_enemies.c pe_src_re3/pe_src_re3_pld.c pe_src_re3/world/pe_src_re3_objects.c pe_src_re3/pe_src_re3_md2.c)
    target_include_directories(test-mod-enemy-guess PRIVATE pe_enemy_import import/core pe_src_re1 pe_src_re2 pe_src_re3)
    target_link_libraries(test-mod-enemy-guess PRIVATE pe_download_json)
    set_tests_properties(mod-enemy-guess PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 300)
endif()
if(BUILD_TESTING AND "pe_phone" IN_LIST PE_MOD_LIST)
    # The pure core and the game's own pack; the game side is covered by pe-native-debug's
    # scenarios/phone_calls.py.
    pe_feature_test(phone-cancel ${PROJECT_SOURCE_DIR}/tests/pe_mod_phone_cancel_test.c)
    pe_feature_test(phone-rewards ${PROJECT_SOURCE_DIR}/tests/pe_mod_phone_rewards_test.c pe_phone/pe_phone_kept.c)
    pe_feature_test(phone ${PROJECT_SOURCE_DIR}/tests/pe_mod_phone_test.c pe_phone/pe_phone_text.c
        pe_phone/adapters/pe1/pe1_text.c
        pe_phone/pe_phone_record.c pe_phone/pe_phone_pick.c pe_phone/pe_phone_file.c
        pe_phone/pe_phone_settings.c pe_phone/pe_phone_resolve.c pe_phone/pe_phone_update.c pe_phone/pe_phone_upgrade.c
        pe_phone/pe_phone_kept.c pe_phone/pe_phone_report.c pe_phone/pe_phone_lang.c)
    # the v1 pe1.txt (kept as a test file) and the pe1 pack it became: they must play the same calls
    target_compile_definitions(test-mod-phone PRIVATE PE_PHONE_CALLS_FILE="${PROJECT_SOURCE_DIR}/tests/data/pe_phone_pe1_v1.txt"
        PE_PHONE_PACK_DIR="${CMAKE_CURRENT_SOURCE_DIR}/pe_phone/calls/pe1")
endif()
if(BUILD_TESTING)
    pe_feature_test(title-choice ${PROJECT_SOURCE_DIR}/tests/pe_mod_title_choice_test.c host/pe_mod_panel_core.c)
endif()
if(BUILD_TESTING AND "pe_challenges" IN_LIST pe_enabled_mods)   # opt-in: usually via PE_EXTRA_MODS
    pe_feature_test(challenge-start ${PROJECT_SOURCE_DIR}/tests/pe_mod_challenge_start_test.c)
endif()
if(BUILD_TESTING AND "pe_styles" IN_LIST PE_MOD_LIST)
    pe_feature_test(combat-styles ${PROJECT_SOURCE_DIR}/tests/pe_mod_combat_styles_test.c
        pe_styles/pe_style_catalog.c pe_styles/pe_style_engine.c
        pe_styles/pe_style_quickstep.c pe_styles/pe_style_channeler.c
        pe_styles/pe_style_striker.c pe_styles/pe_style_bulwark.c)
endif()
if(BUILD_TESTING AND "pe_wardrobe" IN_LIST PE_MOD_LIST)
    pe_feature_test(skin-bounds ${PROJECT_SOURCE_DIR}/tests/pe_mod_skin_bounds_test.c)
    pe_feature_test(skin-texture ${PROJECT_SOURCE_DIR}/tests/pe_mod_skin_texture_test.c)
    pe_feature_test(wardrobe-menu ${PROJECT_SOURCE_DIR}/tests/pe_mod_wardrobe_menu_test.c)
    # Match the standalone fixture: eliminate unused native inline helpers.
    target_compile_options(test-mod-wardrobe-menu PRIVATE $<IF:$<BOOL:${MSVC}>,/O1,-O1>)
    pe_feature_test(packs ${PROJECT_SOURCE_DIR}/tests/pe_mod_packs_test.c pe_wardrobe/pe_packs.c pe_wardrobe/pe_wardrobe_game.c)
    target_link_libraries(test-mod-packs PRIVATE pe_download_json pe_download_zip)
    set_tests_properties(mod-packs PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    pe_feature_test(wardrobe-port ${PROJECT_SOURCE_DIR}/tests/pe_mod_wardrobe_port_test.c
        pe_wardrobe/pe_wardrobe_game.c pe_wardrobe/pe_wardrobe_profile.c pe_wardrobe/pe_packs.c pe_wardrobe/pe_skin_quant.c)
    target_include_directories(test-mod-wardrobe-port PRIVATE import/core)
    target_link_libraries(test-mod-wardrobe-port PRIVATE pe_download_json pe_download_zip)
    set_tests_properties(mod-wardrobe-port PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
endif()
if(BUILD_TESTING AND "pe_collection" IN_LIST PE_MOD_LIST AND "pe_wardrobe" IN_LIST PE_MOD_LIST)
    pe_feature_test(collection ${PROJECT_SOURCE_DIR}/tests/pe_mod_collection_test.c pe_collection/pe_collection.c pe_collection/pe_profile.c pe_collection/pe_bestiary.c pe_collection/pe_pack_pe1.c
        pe_wardrobe/pe_wardrobe_game.c pe_wardrobe/pe_wardrobe_mod.c pe_wardrobe/pe_wardrobe_profile.c pe_wardrobe/pe_wardrobe.c pe_wardrobe/pe_weapon_look.c
        pe_wardrobe/adapters/pe1/pe1_wardrobe_adapter.c pe_wardrobe/adapters/pe1/pe1_costumes.c
        pe_wardrobe/pe_skin_target.c ${pe_skin_packer_sources} host/pe_preview_graphics.c ${pe_import_sources})   # the Wardrobe registers the skins target
    target_include_directories(test-mod-collection PRIVATE import/core)
    set_tests_properties(mod-collection PROPERTIES ENVIRONMENT "PE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
endif()
if(BUILD_TESTING AND "pe_collection" IN_LIST PE_MOD_LIST)
    pe_feature_test(model ${PROJECT_SOURCE_DIR}/tests/pe_mod_model_test.c host/pe_model.c host/pe_model_skin.c host/pe_model_view.c)
    set_tests_properties(mod-model PROPERTIES ENVIRONMENT "PE_MODEL_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}")
    pe_feature_test(present ${PROJECT_SOURCE_DIR}/tests/pe_mod_present_test.c host/pe_present.c)
    pe_feature_test(pe1-skins ${PROJECT_SOURCE_DIR}/tests/pe_mod_pe1_skins_test.c pe_wardrobe/adapters/pe1/pe1_disc_builder.c
        pe_wardrobe/adapters/pe1/pe1_npc_skin.c pe_wardrobe/adapters/pe1/pe1_aya_layout.c
        pe_wardrobe/adapters/pe1/pe1_disc_layout.c ${pe_import_sources})
    target_include_directories(test-mod-pe1-skins PRIVATE import/core import/targets/pe1 pe_wardrobe)
    pe_feature_test(stage ${PROJECT_SOURCE_DIR}/tests/pe_mod_stage_test.c host/pe_model_stage.c host/pe_preview_graphics.c)
    pe_feature_test(preview-graphics ${PROJECT_SOURCE_DIR}/tests/pe_mod_preview_graphics_test.c host/pe_model_stage.c host/pe_preview_graphics.c)
endif()

# The language pack reader is plain data code, so its test runs whichever mods are built.
if(BUILD_TESTING)
    add_executable(test-mod-lang-pack ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_test.c pe_lang/pe_lang_pack.c)
    target_include_directories(test-mod-lang-pack PRIVATE pe_lang)
    if(MSVC)
        target_compile_options(test-mod-lang-pack PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-lang-pack PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-lang-pack COMMAND test-mod-lang-pack)
    add_executable(test-mod-lang-bundle ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_bundle_test.c
        pe_lang/pe_lang_bundle.c pe_lang/pe_lang_pack.c pe_lang/pe_lang_pictures.c)
    target_include_directories(test-mod-lang-bundle PRIVATE pe_lang)
    if(TARGET pe_download_zip)
        target_link_libraries(test-mod-lang-bundle PRIVATE pe_download_zip)
        target_compile_definitions(test-mod-lang-bundle PRIVATE PE_LANG_ZIP=1)
    endif()
    if(MSVC)
        target_compile_options(test-mod-lang-bundle PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-lang-bundle PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-lang-bundle COMMAND test-mod-lang-bundle)
    add_executable(test-mod-lang-names ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_names_test.c
        pe_lang/pe_lang_names.c pe_lang/pe_lang_pack.c pe_lang/pe_lang_pictures.c)
    target_include_directories(test-mod-lang-names PRIVATE pe_lang)
    add_test(NAME mod-lang-names COMMAND test-mod-lang-names)
    add_executable(test-mod-lang-font ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_font_test.c pe_lang/pe_lang_font.c pe_lang/pe_lang_cjk.c
        pe_lang/pe_lang_pack.c)
    target_include_directories(test-mod-lang-font PRIVATE pe_lang ${PROJECT_SOURCE_DIR}/tests)
    if(MSVC)
        target_compile_options(test-mod-lang-font PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-lang-font PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-lang-font COMMAND test-mod-lang-font)
    # More letters than the 163 one-byte codes: pelang.py builds the pack, the game's reader and
    # letter cache take it
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME mod-lang-many-letters COMMAND "${Python3_EXECUTABLE}" -I
            "${PROJECT_SOURCE_DIR}/localization/tests/many_letters_pack.py" --check-with $<TARGET_FILE:test-mod-lang-font>)
    endif()
    add_executable(test-mod-lang-selection ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_selection_test.c
        pe_lang/pe_lang_selection.c)
    target_include_directories(test-mod-lang-selection PRIVATE pe_lang)
    target_link_libraries(test-mod-lang-selection PRIVATE SDL3::SDL3)
    if(MSVC)
        target_compile_options(test-mod-lang-selection PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-lang-selection PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-lang-selection COMMAND test-mod-lang-selection)

    add_executable(test-mod-lang-port ${PROJECT_SOURCE_DIR}/tests/pe_mod_lang_port_test.c
        pe_lang/pe_lang_game.c pe_lang/pe_lang_pack.c pe_lang/pe_lang_text.c pe_lang/pe_lang_font.c
        pe_fonts/pe_fonts_game.c)
    target_include_directories(test-mod-lang-port PRIVATE pe_lang pe_fonts)
    if(MSVC)
        target_compile_options(test-mod-lang-port PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-mod-lang-port PRIVATE -UNDEBUG)
    endif()
    add_test(NAME mod-lang-port COMMAND test-mod-lang-port)
endif()

# Rust save-editor interoperability uses the actual C serializer, including the
# compatibility window. Keep assertions active in release builds of this oracle.
if(BUILD_TESTING)
    add_executable(test-editor-mod-save ${PROJECT_SOURCE_DIR}/tests/pe_editor_mod_fixture.c host/pe_save.c)
    target_include_directories(test-editor-mod-save PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-editor-mod-save PRIVATE __psyz PE_MODS=1)
    target_link_libraries(test-editor-mod-save PRIVATE psyz)
    if(MSVC)
        target_compile_options(test-editor-mod-save PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-editor-mod-save PRIVATE -UNDEBUG)
    endif()
endif()

if(BUILD_TESTING)
    add_executable(test-ps5-checkpoint-session ${PROJECT_SOURCE_DIR}/tests/pe_ps5_checkpoint_session_test.c
        ${PROJECT_SOURCE_DIR}/platform/ps5/native-gpu/state/pe_state.c)
    target_include_directories(test-ps5-checkpoint-session PRIVATE ${PROJECT_SOURCE_DIR}/tests/ps5_state_stubs ${PROJECT_SOURCE_DIR}/include host
        ${PROJECT_SOURCE_DIR}/platform/ps5/native-gpu/state ${PSYZ_DIR}/psyz/include
        "$<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(test-ps5-checkpoint-session PRIVATE __psyz)
    add_test(NAME mod-ps5-checkpoint-session COMMAND test-ps5-checkpoint-session)
endif()
if(BUILD_TESTING AND WIN32)
    add_executable(test-preservation-regressions ${PROJECT_SOURCE_DIR}/tests/pe_preservation_regressions.c
        host/pe_registry.c host/pe_legacy_guard.c host/pe_api_native.c host/pe_game_facts.c
        host/pe_content_api.c host/pe_economy_policy.c host/pe_recovery_snapshot.c
        host/pe_extension_store.c host/pe_inventory_api.c host/pe_shop_api.c
        host/pe_profile_transactions.c host/pe_save.c host/pe_save_query.c)
    target_include_directories(test-preservation-regressions PRIVATE ${PROJECT_SOURCE_DIR}/include host)
    target_compile_definitions(test-preservation-regressions PRIVATE __psyz PE_MODS=1)
    foreach(scenario unknown-preservation definition-revision receipt-provider-off save-load
        cancelled-save missing-companion save-io-failure retention identity-refusal receipt-replay)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/preservation-${scenario}")
        add_test(NAME mod-preservation-${scenario} COMMAND test-preservation-regressions
            ${scenario} "${CMAKE_CURRENT_BINARY_DIR}/preservation-${scenario}")
    endforeach()
endif()

if(BUILD_TESTING)
    find_program(PE_COMPAT_NODE node)
    if(PE_COMPAT_NODE)
        add_test(NAME mod-ps5-compatibility-export COMMAND ${PE_COMPAT_NODE}
            ${PROJECT_SOURCE_DIR}/tests/pe_compatibility_export_test.cjs ${CMAKE_CURRENT_BINARY_DIR})
    endif()
endif()

# Tests read the RE-Play import types whatever PE_RE_PLAY says (they link pe_import_sources).
get_property(pe_dir_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(t IN LISTS pe_dir_targets)
    if(t MATCHES "^test-")
        target_include_directories(${t} PRIVATE import/world)
    endif()
endforeach()
