# The standalone RE2 port's own script code as a reference for RE-Play's (tools/re2_trace_diff.py builds
# this). RE2_PORT is a checkout of the port with its submodules; nothing in it is changed or copied.
# BIO2_DISC 1 is Leon's program, 2 Claire's.
cmake_minimum_required(VERSION 3.21)
project(re2-trace-oracle C)
set(RE2_PORT "" CACHE PATH "The standalone RE2 port")
set(BIO2_DISC "1" CACHE STRING "1 Leon's program, 2 Claire's")
add_subdirectory(${RE2_PORT} port EXCLUDE_FROM_ALL)
get_directory_property(objects DIRECTORY ${RE2_PORT} DEFINITION BIO2_GAME_OBJECTS)
get_directory_property(defines DIRECTORY ${RE2_PORT} DEFINITION BIO2_GAME_DEFINES)
get_directory_property(includes DIRECTORY ${RE2_PORT} DEFINITION BIO2_GAME_INCLUDES)
file(GLOB port_sources ${RE2_PORT}/pc/src/*.c)
list(FILTER port_sources EXCLUDE REGEX "/main\\.c$")
add_executable(re2-trace-oracle oracle.c ${port_sources} ${objects})
target_compile_definitions(re2-trace-oracle PRIVATE _GNU_SOURCE ${defines} BIO2_VERSION="trace")
target_compile_options(re2-trace-oracle PRIVATE -fno-strict-aliasing -fwrapv -Wno-error=incompatible-pointer-types
    -Wno-nonportable-include-path)
set_source_files_properties(oracle.c PROPERTIES COMPILE_OPTIONS
    "-include;${RE2_PORT}/pc/include/psyq/psx_game.h;-w")
target_include_directories(re2-trace-oracle PRIVATE ${RE2_PORT}/pc/src ${RE2_PORT}/pc/include ${RE2_PORT}/Bio2/prog
    ${includes})
target_link_libraries(re2-trace-oracle PRIVATE psyz)
# What the scripts call that loads, draws or sounds: oracle.c answers instead
foreach(f catan Emd_load PartsWork_set PartsWork_link Em_bin_load Mirror_model_cp Sa_dat_set Weapon_cls Pl_weapon_ch
        Snd_bgm_ctr Snd_bgm_tbl_set Snd_se_stad Xa_play Esp_call Esp_call2 Esp_call3D Esp_call3D2 Esp_kill Esp_kill2
        Esp_kill_all Esp_ctrl Om_init Oma_set_ofs Fade_set Fade_adjust Init_movie_work Cd_read Replace_rdt line_trans
        line_mode_set line_scr_end Sort_item Set_item Kage_work_color_set Pad_vib_set0 Pad_vib_set1 Pad_vib_fade_set)
    target_link_options(re2-trace-oracle PRIVATE "LINKER:--wrap=${f}")
endforeach()
