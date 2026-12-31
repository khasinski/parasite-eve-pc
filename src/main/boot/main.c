#ifdef PE_PS5_GPU_NATIVE
#include "pe1/particle_augment.h"
#include "pe1/dialogue_alpha.h"
#include "pe1/planar_shadow.h"
#endif
#ifdef PE_MODS
#include "../../../mods/host/pe_mod_host.h"
#include "../../../mods/host/pe_preview_graphics.h"
#include "../../../mods/host/pe_hd_pictures.h"
#include "../../../mods/host/pe_speed.h"
#endif
#if defined(PE_PS5_GPU_NATIVE) && defined(PE_MODS)
#include "../../../mods/host/pe_mod_menu.h"
static int host_open_assists;
#endif
#include "common.h"
#include "pe1/host_file_io.h"
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#ifdef __ANDROID__
#include <unistd.h>
#include <jni.h>
#endif
#ifdef __ANDROID__
/* Android touch is a normal SDL gamepad: bindings and field analog thresholds
 * are shared with hardware controllers. Java only publishes atomic input. */
static SDL_AtomicInt android_touch_buttons, android_touch_x, android_touch_y;
static SDL_AtomicInt android_touch_triggers, android_touch_ready, android_physical_pads;
static SDL_Joystick *android_touch_joystick;
static SDL_JoystickID android_touch_id;

JNIEXPORT void JNICALL Java_com_khasinski_parasiteeve_GameActivity_nativeTouchState(
        JNIEnv *env, jclass type, jint buttons, jint x, jint y, jint triggers) {
    (void)env; (void)type;
    SDL_SetAtomicInt(&android_touch_buttons, buttons & 0x7FFF);
    SDL_SetAtomicInt(&android_touch_x, SDL_clamp(x, -32768, 32767));
    SDL_SetAtomicInt(&android_touch_y, SDL_clamp(y, -32768, 32767));
    SDL_SetAtomicInt(&android_touch_triggers, triggers & 3);
}
JNIEXPORT jint JNICALL Java_com_khasinski_parasiteeve_GameActivity_nativeTouchStatus(
        JNIEnv *env, jclass type) {
    (void)env; (void)type;
    return !SDL_GetAtomicInt(&android_touch_ready) ? 0 : SDL_GetAtomicInt(&android_physical_pads) ? 2 : 1;
}
static void SDLCALL Host_AndroidTouchUpdate(void *unused) {
    (void)unused;
    if (!android_touch_joystick) return;
    const int active = !SDL_GetAtomicInt(&android_physical_pads);
    const unsigned buttons = active ? (unsigned)SDL_GetAtomicInt(&android_touch_buttons) : 0;
    for (unsigned i = 0; i < 15; ++i)
        SDL_SetJoystickVirtualButton(android_touch_joystick, (int)i, (buttons & (1u << i)) != 0);
    SDL_SetJoystickVirtualAxis(android_touch_joystick, 0, active ? SDL_GetAtomicInt(&android_touch_x) : 0);
    SDL_SetJoystickVirtualAxis(android_touch_joystick, 1, active ? SDL_GetAtomicInt(&android_touch_y) : 0);
    const unsigned triggers = active ? (unsigned)SDL_GetAtomicInt(&android_touch_triggers) : 0;
    SDL_SetJoystickVirtualAxis(android_touch_joystick, 4, (triggers & 1) ? 32767 : -32768);
    SDL_SetJoystickVirtualAxis(android_touch_joystick, 5, (triggers & 2) ? 32767 : -32768);
}
static void Host_AndroidTouchCensus(void) {
    int count = 0, physical = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) physical += ids[i] != android_touch_id;
    SDL_free(ids);
    SDL_SetAtomicInt(&android_physical_pads, physical);
}
static bool SDLCALL Host_AndroidTouchWatch(void *unused, SDL_Event *event) {
    (void)unused;
    if ((event->type == SDL_EVENT_GAMEPAD_ADDED || event->type == SDL_EVENT_GAMEPAD_REMOVED) &&
            event->gdevice.which != android_touch_id) {
        Host_AndroidTouchCensus();
        SDL_SetAtomicInt(&android_touch_buttons, 0);
        SDL_SetAtomicInt(&android_touch_x, 0); SDL_SetAtomicInt(&android_touch_y, 0);
        SDL_SetAtomicInt(&android_touch_triggers, 0);
    }
    return true;
}
static void SDLCALL Host_AndroidTouchCleanup(void *unused) {
    (void)unused;
    SDL_SetAtomicInt(&android_touch_ready, 0);
    android_touch_joystick = NULL;
}
static bool Host_AndroidTouchInit(void) {
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return false;
    SDL_VirtualJoystickDesc description;
    SDL_INIT_INTERFACE(&description);
    description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    description.vendor_id = 0xFFFF; description.product_id = 0x5045;
    description.naxes = 6; description.nbuttons = 15;
    description.button_mask = 0x7FFF; description.axis_mask = 0x3F;
    description.name = "Parasite Eve Touch";
    description.Update = Host_AndroidTouchUpdate;
    description.Cleanup = Host_AndroidTouchCleanup;
    android_touch_id = SDL_AttachVirtualJoystick(&description);
    if (!android_touch_id) return false;
    android_touch_joystick = SDL_OpenJoystick(android_touch_id);
    if (!android_touch_joystick) { SDL_DetachVirtualJoystick(android_touch_id); return false; }
    Host_AndroidTouchUpdate(NULL); /* Triggers start at their released extrema. */
    Host_AndroidTouchCensus();
    SDL_AddEventWatch(Host_AndroidTouchWatch, NULL);
    SDL_SetAtomicInt(&android_touch_ready, 1);
    return true;
}
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>   /* _NSGetExecutablePath: the setup wizard's relaunch */
#endif
#ifdef _WIN32
#include <direct.h>
#elif !defined(PE_PS5)
#include <unistd.h>
#endif
#if defined(PE_MODS) && !defined(PE_PS5_GPU_NATIVE)
void pe_mod_panel_set_open_binding(int key, int button);
int pe_mod_panel_open(void);
#endif
static int host_setup_pending, host_setup_mode, host_open_mods, host_relaunch_setup;
static char host_executable[4096];
#if PE_NATIVE_STATE_CPU_COMPONENTS
static void Host_StateUiRegister(void);
static bool Host_StateChord(const SDL_Event *event);
#endif
#include <psyz/audio.h>
#include <psyz/gpu.h>
#include <psyz/overlay_sdl3.h>
#include <psyz/system.h>
#include <psyz/video.h>
#include "pe1/boot.h"
#include "pe1/card_import.h"
#include "pe1/card_history.h"
#include "pe1/card_transfer.h"
#include "pe1/battle_runtime.h"
#include "pe1/boot_disc_check.h"
#include "pe1/boot_display.h"
#include "pe1/boot_services.h"
#include "pe1/asset_table.h"
#include "pe1/aya.h"
#include "pe1/crash_report.h"
#include "pe1/game_state_types.h"
#include "pe1/field_bg_load.h"
#include "pe1/game_state.h"
#include "pe1/game_timers.h"
#include "pe1/geom_state.h"
#include "pe1/pad_state.h"
#include "pe1/mouse_input.h"
#include "pe1/psyq_gpu.h"
#include "pe1/memcard.h"
#include "pe1/save.h"
#include "pe1/save_tail_state.h"
#include "pe1/scene_dispatch.h"
#include "pe_hooks.h"
#ifdef PE_PS5_GPU_NATIVE
#include "pe1/model_fill_lighting.h"
#endif

#ifdef PE_PS5
/* Local staged PsyZ status; no upstream public ABI change. */
extern int Psyz_PS5PlatformReady(void);
extern const char *Psyz_PS5PlatformInitError(void);
#endif

/* Desktop preferences belong to the original boot module. The modal loop
 * never ticks the game, PS1 timers, scripts, or audio. */

static struct {
    unsigned scale;
    unsigned volume;
    int aspect;
    int dither;
    int geometry_correction;
    int frame_interpolation;
    int antialiasing;
    int model_filtering;
    int widescreen;
    int dynamic_lighting;
    int effect_geometry_correction;
    int vsync; /* HOST_VSYNC_*: 0 Auto keeps psyz's refresh-rate detection */
#ifdef PE_PS5_GPU_NATIVE
    int fsr1,fsr1_sharpness,model_fill_lighting,movie_blur,movie_presentation,battle_debris_3d,gameplay_fill,movie_cleanup,sprite_filtering;
    int show_fps;
    int menu_style,menu_text_size,menu_pointer,hd_models,particle_lighting,dialogue_text,triangle_menu_font,player_shadow;
    char hd_model_directory[4096];
#endif
    int hd_backgrounds;
#ifdef PE_PS5
    char hd_title_directory[4096];
    int hd_field_materials;
    char hd_field_directory[4096];
#endif
    int fullscreen;
    /* 2..PSYZ_SPEED_MAX, used while the speed binding is held (or toggled on) */
    unsigned speed_factor;
    /* 1: the speed binding switches the speed-up on and off instead of holding it */
    int speed_toggle;
    int skip_intro; /* start at the title: no publisher logo, no opening movie */
    int pause_unfocused; /* 1: pause the game and its sound while another window has the focus */
    unsigned analog_run_threshold;
    /* 16 pad buttons, then speed hold and screenshot capture (unbound by default) */
    int keys[21];
    int buttons[21];
    int screenshot_auto_upload;
    char screenshot_upload_url[4096];
    char discs[2][4096];
    char user_file[4096];
    int enabled;
} host_options;
#ifdef PE_PS5_GPU_NATIVE
#include "native_experience.h"
#endif

/* The renderer's HD tiles follow the HD setting; a mod's own HD pictures go back to it when they end. */
static void Host_HdAtlases(int on) {
    Psyz_GpuSetSpriteAtlasesEnabled(on);
#ifdef PE_MODS
    pe_hd_pictures_game_setting(on);
#endif
}

#ifdef PE_PS5
#ifndef PE_PS5_DATA_ROOT
#define PE_PS5_DATA_ROOT "/data/parasite-eve"
#endif
static char host_data_root[4096];

/* PS5 application launches cannot depend on changing the process cwd. */
static int Host_DataPath(char *out, size_t capacity, const char *path) {
    int n = snprintf(out, capacity, "%s%s%s", path[0] == '/' ? "" : host_data_root,
                     path[0] == '/' ? "" : "/", path);
    if (n < 0 || (size_t)n >= capacity) {
        if (capacity) out[0] = '\0';
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PS5 path too long: %.200s", path);
        return 0;
    }
    return 1;
}

static int Host_InitPaths(void) {
    SDL_Environment *env = SDL_GetEnvironment();
    const char *root = SDL_GetEnvironmentVariable(env, "PE_DATA_HOME");
    if (!root || !*root) root = PE_PS5_DATA_ROOT;
    if (root[0] != '/' || strlen(root) >= sizeof(host_data_root)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PS5 data root must be an absolute path: %.200s", root);
        return 0;
    }
    strcpy(host_data_root, root);
    size_t length = strlen(host_data_root);
    while (length > 1 && host_data_root[length - 1] == '/') host_data_root[--length] = '\0';
    const char *config = SDL_GetEnvironmentVariable(env, "PE_CONFIG_HOME");
    char directory[4096];
    if (!config || !*config) config = host_data_root;
    if (!Host_DataPath(directory, sizeof(directory), config)) return 0;
    int n = snprintf(host_options.user_file, sizeof(host_options.user_file),
                     "%s/parasite-eve.toml", directory);
    if (n < 0 || (size_t)n >= sizeof(host_options.user_file)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PS5 preferences path too long");
        return 0;
    }
    SDL_Log("PS5 paths data=%s preferences=%s", host_data_root, host_options.user_file);
    return 1;
}

static int Host_OpenDisc(PeDisc *disc, const char *path) {
    char absolute[8192];
    if (!Host_DataPath(absolute, sizeof(absolute), path)) return 0;
    SDL_Log("PS5 disc open path=%s", absolute);
    int ok = pe_disc_open(disc, absolute);
    if (!ok) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PS5 disc open failed: %s", absolute);
    return ok;
}
#else
static int host_portable_active;

/* Folder that holds portable data and relative discs: the executable's directory,
 * or the folder beside a macOS .app bundle. Trailing separators are stripped
 * except for filesystem roots ("/" or "C:\"). */
static int Host_PortableRoot(char *out, size_t capacity) {
    const char *base = SDL_GetBasePath();
    if (!base || !*base || !capacity) return 0;
    int n = snprintf(out, capacity, "%s", base);
    if (n < 0 || (size_t)n >= capacity) {
        out[0] = '\0';
        return 0;
    }
#ifdef __APPLE__
    char *bundle = strstr(out, ".app/Contents/");
    if (bundle) {
        while (bundle > out && bundle[-1] != '/') --bundle;
        *bundle = '\0';
    }
#endif
    size_t len = strlen(out);
    while (len > 1 && (out[len - 1] == '/' || out[len - 1] == '\\')) {
#ifdef _WIN32
        if (len == 3 && out[1] == ':') break;
#endif
        out[--len] = '\0';
    }
    return len > 0;
}

static int Host_IsAbsolutePath(const char *path) {
    if (!path || !*path) return 0;
#ifdef _WIN32
    if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':') return 1;
    if ((path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/')) return 1;
#else
    if (path[0] == '/') return 1;
#endif
    return 0;
}

static int Host_IsSeparator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static int Host_CharsEqualPath(char a, char b) {
#ifdef _WIN32
    if (a == '\\') a = '/';
    if (b == '\\') b = '/';
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
#endif
    return a == b;
}

/* Resolve a disc path against the portable root when relative and present there,
 * falling back to the original path so cwd-relative CLI invocations still work. */
static int Host_ResolveDiscPathFrom(char *out, size_t capacity, const char *root, const char *path) {
    if (!out || !capacity || !path || !*path) return 0;
    if (!Host_IsAbsolutePath(path) && root && *root) {
        size_t rlen = strlen(root);
        while (rlen > 1 && Host_IsSeparator(root[rlen - 1])) {
#ifdef _WIN32
            if (rlen == 3 && root[1] == ':') break;
#endif
            --rlen;
        }
        int need_sep = rlen > 0 && !Host_IsSeparator(root[rlen - 1]);
        int n = snprintf(out, capacity, "%.*s%s%s", (int)rlen, root, need_sep ? "/" : "", path);
        if (n < 0 || (size_t)n >= capacity) {
            out[0] = '\0';
            return 0;
        }
        SDL_PathInfo info;
        if (SDL_GetPathInfo(out, &info) && info.type == SDL_PATHTYPE_FILE) return 1;
    }
    int n = snprintf(out, capacity, "%s", path);
    if (n < 0 || (size_t)n >= capacity) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

static int Host_ResolveDiscPath(char *out, size_t capacity, const char *path) {
    char root[4096];
    const char *base = Host_PortableRoot(root, sizeof(root)) ? root : NULL;
    return Host_ResolveDiscPathFrom(out, capacity, base, path);
}

/* Format a disc path for saving: store as relative when portable mode is active
 * and the image resides strictly inside root (respecting separator boundaries). */
static void Host_FormatDiscPath(char *out, size_t capacity, const char *root, int portable, const char *path) {
    if (!out || !capacity) return;
    if (!path || !*path) {
        out[0] = '\0';
        return;
    }
    if (portable && root && *root && Host_IsAbsolutePath(path)) {
        size_t rlen = strlen(root);
        while (rlen > 1 && Host_IsSeparator(root[rlen - 1])) {
#ifdef _WIN32
            if (rlen == 3 && root[1] == ':') break;
#endif
            --rlen;
        }
        if (rlen > 0) {
            int match = 1;
            for (size_t i = 0; i < rlen; ++i) {
                if (!path[i] || !Host_CharsEqualPath(root[i], path[i])) {
                    match = 0;
                    break;
                }
            }
            if (match) {
                size_t offset = rlen;
                int root_has_sep = Host_IsSeparator(root[rlen - 1]);
                if (root_has_sep || Host_IsSeparator(path[offset])) {
                    while (Host_IsSeparator(path[offset])) ++offset;
                    if (path[offset]) {
                        snprintf(out, capacity, "%s", path + offset);
                        return;
                    }
                }
            }
        }
    }
    snprintf(out, capacity, "%s", path);
}

static void Host_FormatDiscForSave(char *out, size_t capacity, const char *path) {
    char root[4096];
    const char *base = Host_PortableRoot(root, sizeof(root)) ? root : NULL;
    Host_FormatDiscPath(out, capacity, base, host_portable_active, path);
}

static int Host_OpenDisc(PeDisc *disc, const char *path) {
    char resolved[8192];
    if (!Host_ResolveDiscPath(resolved, sizeof(resolved), path)) return 0;
    return pe_disc_open(disc, resolved);
}
#endif

static int Host_SaveOptions(void);
#ifdef PE_PS5_GPU_NATIVE
static void Host_NativeApplicationShutdown(void);
#endif

#define HOST_BINDING_COUNT 21
#define HOST_SPEED_BINDING 16
#define HOST_SCREENSHOT_BINDING 17
#define HOST_SETTINGS_BINDING 18
#define HOST_SETTINGS2_BINDING 19
#define HOST_MODS_BINDING 20
#define HOST_GAME_BINDING_COUNT 16
#define HOST_ANALOG_RUN_ROW (HOST_BINDING_COUNT + 1)
#define HOST_SPEED_MODE_ROW (HOST_BINDING_COUNT + 2)
#define HOST_UNBOUND_KEY SDL_SCANCODE_UNKNOWN
#define HOST_UNBOUND_BUTTON -1

static const char *const host_button_names[HOST_BINDING_COUNT] = {
    "L2", "R2", "L1", "R1",
    "Triangle", "Circle", "Cross", "Square",
    "Select", "L3", "R3", "Start",
    "Up", "Right", "Down", "Left",
    "Speed", "Screenshot", "Settings", "Settings2", "Mods"
};
static const char *Host_BindingLabel(unsigned index) {
    return index == HOST_SETTINGS_BINDING ? "Settings menu"
         : index == HOST_SETTINGS2_BINDING ? "Settings menu, held with"
         : index == HOST_MODS_BINDING ? "Mods menu" : host_button_names[index];
}

static int Host_IsOptionalBinding(unsigned index) {
    return index >= HOST_GAME_BINDING_COUNT && index < HOST_BINDING_COUNT;
}

/* The player's own speed: speed_factor while the speed binding is held; every start is 1x. */
static unsigned host_player_speed = 1;
/* The speed the game was last set to: the player's or a mod's request, whichever is higher. */
static unsigned host_speed = 1;

static void Host_SetSpeed(unsigned speed) {
    host_player_speed = speed;
#ifdef PE_MODS
    if (pe_speed_wanted() > speed) speed = pe_speed_wanted();
#endif
    if (speed != host_speed || speed != Psyz_VideoGetSpeed()) {
        host_speed = speed;
        Psyz_VideoSetSpeed(speed);
    }
}

static int host_speed_key_held;
static struct { SDL_JoystickID id; int held; } host_speed_pads[16];
/* Toggle mode: the binding was down at the last event, and whether the speed-up is on. */
static int host_speed_was_held, host_speed_toggled;

static void Host_ResetSpeedHold(void) {
    host_speed_key_held = 0;
    host_speed_was_held = host_speed_toggled = 0;
    memset(host_speed_pads, 0, sizeof(host_speed_pads));
#ifdef PE_MODS
    pe_speed_clear();
#endif
    Host_SetSpeed(1);
}

#ifdef PE_MODS
/* A mod's speed request began, changed or ended (pe_speed.h). */
static void Host_ModSpeedChanged(void) {
    /* The Mods panel set the speed back to 1x and took the key's release with it. */
    if (Psyz_VideoGetSpeed() != host_speed) Host_ResetSpeedHold();
    else Host_SetSpeed(host_player_speed);
}
#endif

typedef enum HostSettingsPage {
#ifdef PE_PS5_GPU_NATIVE
    HOST_PAGE_GRAPHICS=0, HOST_PAGE_MODS=1, HOST_PAGE_CHEATS=2, HOST_PAGE_STATES=3,
    HOST_PAGE_AUDIO=4, HOST_PAGE_CONTROLS=5, HOST_PAGE_IMAGES=6
#else
    HOST_PAGE_GRAPHICS = 0,
    HOST_PAGE_CONTROLS = 1,
    HOST_PAGE_AUDIO = 2,
    HOST_PAGE_IMAGES = 3,
    HOST_PAGE_MODS = 4
#endif
} HostSettingsPage;

typedef enum HostBindDevice {
    HOST_BIND_KEYBOARD = 0,
    HOST_BIND_CONTROLLER = 1,
#ifdef __ANDROID__
    HOST_BIND_DEFAULT = HOST_BIND_CONTROLLER
#else
    HOST_BIND_DEFAULT = HOST_BIND_KEYBOARD
#endif
} HostBindDevice;

#ifndef PE_VERSION
#define PE_VERSION "development"
#endif
#ifndef PE_BUILD_ID
#define PE_BUILD_ID "development"
#endif
/* JSON and PNG/ZIP helpers are built in every configuration (CMake pe_download_deps). */
#include <cJSON.h>
#include <miniz.h>
#if PE_DESKTOP_MOD_DOWNLOADS
/* Versioned desktop background packs. Only a fully verified staging directory
 * can replace the active pointer; failed/cancelled downloads keep the old pack. */
/* curl imports WinSock and WinAPI; keep their historical typedefs separate
 * from the original PS1 types used throughout this translation unit. */
#ifdef _WIN32
#define RECT HostWinRect
#define byte HostWinByte
#define u_long HostWinULong
#ifdef __MINGW32__
/* MinGW deliberately undefines u_long in _bsd_types.h. Supply its socket
 * aliases here so it cannot replace the game's pointer-width word. */
#ifndef _BSDTYPES_DEFINED
#define _BSDTYPES_DEFINED
typedef unsigned long HostWinULong;
typedef unsigned long long u_int64;
#endif
#endif
#endif
#include <curl/curl.h>
#ifdef _WIN32
#undef RECT
#undef byte
#undef u_long
#undef DrawText
/* WinSock's IPv4 member alias also collides with the PS1 kernel's TCB. */
#undef s_addr
#endif
static struct {
    SDL_Thread *thread;
    SDL_AtomicInt busy,done,progress,cancel;
    char root[4096],active[4096],version[32],archive_sha[65],message[180],result_message[180],result_path[4096],result_version[32],result_sha[65];
    int enabled,development,verify_only,success,result_activate;
} host_hd;

typedef struct {uint32_t h[8];uint64_t bytes;unsigned used;unsigned char block[64];} HdSha;
static uint32_t HdRor(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}
static void HdShaBlock(HdSha *s,const unsigned char *b){
    static const uint32_t k[64]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64];for(unsigned i=0;i<16;++i)w[i]=(uint32_t)b[i*4]<<24|(uint32_t)b[i*4+1]<<16|(uint32_t)b[i*4+2]<<8|b[i*4+3];
    for(unsigned i=16;i<64;++i){uint32_t x=w[i-15],y=w[i-2];w[i]=w[i-16]+(HdRor(x,7)^HdRor(x,18)^(x>>3))+w[i-7]+(HdRor(y,17)^HdRor(y,19)^(y>>10));}
    uint32_t a=s->h[0],c=s->h[2],b0=s->h[1],d=s->h[3],e=s->h[4],f=s->h[5],g=s->h[6],h=s->h[7];
    for(unsigned i=0;i<64;++i){uint32_t t=h+(HdRor(e,6)^HdRor(e,11)^HdRor(e,25))+((e&f)^(~e&g))+k[i]+w[i];uint32_t u=(HdRor(a,2)^HdRor(a,13)^HdRor(a,22))+((a&b0)^(a&c)^(b0&c));h=g;g=f;f=e;e=d+t;d=c;c=b0;b0=a;a=t+u;}
    s->h[0]+=a;s->h[1]+=b0;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=h;
}
static void HdShaInit(HdSha *s){*s=(HdSha){{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19},0,0,{0}};}
static void HdShaAdd(HdSha *s,const void *ptr,size_t n){const unsigned char *p=ptr;s->bytes+=n;while(n){size_t k=64-s->used;if(k>n)k=n;memcpy(s->block+s->used,p,k);s->used+=(unsigned)k;p+=k;n-=k;if(s->used==64){HdShaBlock(s,s->block);s->used=0;}}}
static void HdShaEnd(HdSha *s,char out[65]){uint64_t bits=s->bytes*8;unsigned char pad[128]={0x80};size_t n=s->used<56?56-s->used:120-s->used;HdShaAdd(s,pad,n);for(unsigned i=0;i<8;++i)pad[i]=(unsigned char)(bits>>(56-i*8));HdShaAdd(s,pad,8);for(unsigned i=0;i<8;++i)snprintf(out+i*8,9,"%08x",s->h[i]);}
static int HdHashFile(const char *path,char out[65]){SDL_IOStream *f=SDL_IOFromFile(path,"rb");if(!f)return 0;unsigned char block[65536];HdSha s;HdShaInit(&s);size_t n;while((n=SDL_ReadIO(f,block,sizeof(block)))){if(SDL_GetAtomicInt(&host_hd.cancel)){SDL_CloseIO(f);return 0;}HdShaAdd(&s,block,n);}int ok=SDL_GetIOStatus(f)==SDL_IO_STATUS_EOF;SDL_CloseIO(f);HdShaEnd(&s,out);return ok;}
static int HdPath(char *out,size_t n,const char *a,const char *b){int k=snprintf(out,n,"%s/%s",a,b);if(k<0||(size_t)k>=n){if(n)out[0]=0;return 0;}return 1;}
static int HdHex(const char *s){if(!s||strlen(s)!=64)return 0;for(unsigned i=0;i<64;++i)if(!strchr("0123456789abcdef",s[i]))return 0;return 1;}
static int HdName(const char *s){
    if(!s)return 0;if(!strcmp(s,"manifest.json")||!strcmp(s,"title.webp")||!strcmp(s,"title.png"))return 1;
    size_t n=strlen(s);if(n<20||n>26)return 0;for(unsigned i=0;i<16;++i)if(!strchr("0123456789abcdef",s[i]))return 0;
    return !strcmp(s+16,".webp")||!strcmp(s+16,".png")||!strcmp(s+16,".ref.png")||!strcmp(s+16,"-wide.bin")||!strcmp(s+16,"-under.bin")||!strcmp(s+16,"-matte.bin");
}
static const char *HdString(const cJSON *j,const char *key){const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);return cJSON_IsString(v)?v->valuestring:NULL;}
static cJSON *HdJsonFile(const char *path,size_t limit){size_t n=0;char *data=SDL_LoadFile(path,&n);if(!data)return NULL;cJSON *j=n<=limit?cJSON_ParseWithLength(data,n):NULL;SDL_free(data);return j;}
/* active.json belongs to this mods/upscale directory, including after relocation. */
static int HdInstalledLeaf(const char *leaf,const char *version,const char *sha){
    char prefix[96];
    if(!leaf||!version||!*version||strlen(version)>=sizeof(host_hd.version)||!HdHex(sha))return 0;
    for(const char *p=version;*p;++p)if(!strchr("0123456789.",*p))return 0;
    int n=snprintf(prefix,sizeof(prefix),"v%s-%.16s-",version,sha);
    if(n<0||(size_t)n>=sizeof(prefix)||strncmp(leaf,prefix,(size_t)n)||!leaf[n])return 0;
    for(const char *p=leaf;*p;++p)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||strchr("._-",*p)))return 0;
    return 1;
}
static int HdResolvePointer(char *out,size_t size,const char *stored,const char *version,const char *sha){
    char normalized[4096],root[4096],manifest_path[4096];
    if(!stored||strlen(stored)>=sizeof(normalized))return 0;
    SDL_strlcpy(normalized,stored,sizeof(normalized));SDL_strlcpy(root,host_hd.root,sizeof(root));
    for(char *p=normalized;*p;++p)if(*p=='\\')*p='/';
    for(char *p=root;*p;++p)if(*p=='\\')*p='/';
    char *slash=strrchr(normalized,'/');const char *leaf=slash?slash+1:normalized;
    if(slash){
        *slash=0;size_t n=strlen(normalized);
        int absolute=normalized[0]=='/'||(n>2&&normalized[1]==':'&&normalized[2]=='/');
        if(strcmp(normalized,root)&&!(absolute&&n>=13&&!strcmp(normalized+n-13,"/mods/upscale")))return 0;
    }
    if(!HdInstalledLeaf(leaf,version,sha)||!HdPath(out,size,host_hd.root,leaf)||!HdPath(manifest_path,sizeof(manifest_path),out,"manifest.json"))return 0;
    cJSON *manifest=HdJsonFile(manifest_path,8*1024*1024);const char *installed=HdString(manifest,"version");
    int ok=installed&&!strcmp(installed,version);cJSON_Delete(manifest);return ok;
}
static int HdSavePointer(const char *directory,const char *version,const char *sha){
    size_t root_length=strlen(host_hd.root);
    if(strncmp(directory,host_hd.root,root_length)||directory[root_length]!='/'||!HdInstalledLeaf(directory+root_length+1,version,sha))return 0;
    cJSON *j=cJSON_CreateObject();if(!j)return 0;cJSON_AddStringToObject(j,"directory",directory+root_length+1);cJSON_AddStringToObject(j,"version",version);cJSON_AddStringToObject(j,"sha256",sha);char *text=cJSON_PrintUnformatted(j);cJSON_Delete(j);if(!text)return 0;
    char path[4096]={0},tmp[4096]={0},name[96];
    snprintf(name,sizeof(name),"active.new-%016llx-%08x.json",(unsigned long long)SDL_GetPerformanceCounter(),(unsigned)SDL_rand(0x7fffffff));
    int ok=HdPath(path,sizeof(path),host_hd.root,"active.json")&&HdPath(tmp,sizeof(tmp),host_hd.root,name)&&SDL_SaveFile(tmp,text,strlen(text))&&SDL_RenamePath(tmp,path);
    if(!ok&&*tmp)SDL_RemovePath(tmp);cJSON_free(text);return ok;
}
static int HdAllow(cJSON *files,const char *name,const char *sha){if(!HdName(name)||!HdHex(sha)||!strcmp(name,"manifest.json"))return 0;const cJSON *old=cJSON_GetObjectItemCaseSensitive(files,name);if(old)return cJSON_IsString(old)&&!strcmp(old->valuestring,sha);return cJSON_AddStringToObject(files,name,sha)!=NULL;}
static cJSON *HdFiles(const cJSON *manifest){
    cJSON *files=cJSON_CreateObject();const cJSON *atlases=cJSON_GetObjectItemCaseSensitive(manifest,"atlases"),*extras=cJSON_GetObjectItemCaseSensitive(manifest,"extras"),*r;
    if(!files||!cJSON_IsArray(atlases)||cJSON_GetArraySize(atlases)<1||cJSON_GetArraySize(atlases)>8192)goto fail;
    cJSON_ArrayForEach(r,atlases)if(!HdAllow(files,HdString(r,"file"),HdString(r,"atlas_sha256"))||!HdAllow(files,HdString(r,"reference_file"),HdString(r,"reference_sha256")))goto fail;
    if(extras&&!cJSON_IsArray(extras))goto fail;cJSON_ArrayForEach(r,extras)if(!HdAllow(files,HdString(r,"file"),HdString(r,"sha256")))goto fail;
    if(cJSON_GetArraySize(files)>16384)goto fail;return files;
fail:cJSON_Delete(files);return NULL;
}
static int HdVerify(const char *directory){
    char path[4096],actual[65];if(!HdPath(path,sizeof(path),directory,"manifest.json"))return 0;cJSON *manifest=HdJsonFile(path,8*1024*1024);if(!manifest)return 0;cJSON *files=HdFiles(manifest);cJSON_Delete(manifest);if(!files)return 0;const cJSON *r;int ok=1,n=0,total=cJSON_GetArraySize(files);
    cJSON_ArrayForEach(r,files){if(SDL_GetAtomicInt(&host_hd.cancel)||!HdPath(path,sizeof(path),directory,r->string)||!HdHashFile(path,actual)||strcmp(actual,r->valuestring)){ok=0;break;}SDL_SetAtomicInt(&host_hd.progress,97+(++n*2/total));}
    cJSON_Delete(files);return ok;
}
static size_t HdZipRead(void *opaque,mz_uint64 at,void *buffer,size_t n){SDL_IOStream *f=opaque;return SDL_SeekIO(f,(Sint64)at,SDL_IO_SEEK_SET)<0?0:SDL_ReadIO(f,buffer,n);}
static SDL_EnumerationResult HdRemoveEntry(void *unused,const char *directory,const char *name){(void)unused;char p[4096];if(HdPath(p,sizeof(p),directory,name))SDL_RemovePath(p);return SDL_ENUM_CONTINUE;}
static void HdClean(const char *directory){if(!*directory)return;SDL_EnumerateDirectory(directory,HdRemoveEntry,NULL);SDL_RemovePath(directory);}
static int HdUnpack(const char *archive,const char *directory,const char *version){
    SDL_IOStream *io=SDL_IOFromFile(archive,"rb");if(!io)return 0;Sint64 size=SDL_GetIOSize(io);mz_zip_archive zip={0};zip.m_pRead=HdZipRead;zip.m_pIO_opaque=io;int started=0,ok=0;void *bytes=NULL;cJSON *manifest=NULL,*files=NULL,*seen=NULL;
    if(size<0||!mz_zip_reader_init(&zip,(mz_uint64)size,0))goto end;started=1;
    int count=(int)mz_zip_reader_get_num_files(&zip),index=mz_zip_reader_locate_file(&zip,"manifest.json",NULL,MZ_ZIP_FLAG_CASE_SENSITIVE);mz_zip_archive_file_stat stat;
    if(count<2||count>16385||index<0||!mz_zip_reader_file_stat(&zip,(mz_uint)index,&stat)||stat.m_uncomp_size>8*1024*1024)goto end;
    size_t length=0;bytes=mz_zip_reader_extract_to_heap(&zip,(mz_uint)index,&length,0);if(!bytes)goto end;manifest=cJSON_ParseWithLength(bytes,length);mz_free(bytes);bytes=NULL;
    if(!manifest||!HdString(manifest,"version")||strcmp(HdString(manifest,"version"),version)||!(files=HdFiles(manifest))||count!=cJSON_GetArraySize(files)+1)goto end;
    seen=cJSON_CreateObject();if(!seen)goto end;mz_uint64 total=0;
    for(int i=0;i<count;++i){
        if(SDL_GetAtomicInt(&host_hd.cancel)||!mz_zip_reader_file_stat(&zip,(mz_uint)i,&stat)||!HdName(stat.m_filename)||mz_zip_reader_is_file_a_directory(&zip,(mz_uint)i)||mz_zip_reader_is_file_encrypted(&zip,(mz_uint)i)||!mz_zip_reader_is_file_supported(&zip,(mz_uint)i)||((stat.m_external_attr>>16)&0170000)==0120000||stat.m_uncomp_size>64*1024*1024||cJSON_GetObjectItemCaseSensitive(seen,stat.m_filename))goto end;
        if(strcmp(stat.m_filename,"manifest.json")&&!cJSON_GetObjectItemCaseSensitive(files,stat.m_filename))goto end;
        total+=stat.m_uncomp_size;if(total>UINT64_C(2147483648))goto end;
        if(!cJSON_AddBoolToObject(seen,stat.m_filename,1))goto end;
        bytes=mz_zip_reader_extract_to_heap(&zip,(mz_uint)i,&length,0);char path[4096];
        if(!bytes||!HdPath(path,sizeof(path),directory,stat.m_filename)||!SDL_SaveFile(path,bytes,length))goto end;
        mz_free(bytes);bytes=NULL;SDL_SetAtomicInt(&host_hd.progress,96+(i*2/count));
    }
    ok=HdVerify(directory);
end:if(bytes)mz_free(bytes);cJSON_Delete(seen);cJSON_Delete(files);cJSON_Delete(manifest);if(started)mz_zip_reader_end(&zip);SDL_CloseIO(io);return ok;
}
typedef struct {SDL_IOStream *file;char data[16385];size_t used;uint64_t expected,written;HdSha sha;} HdTransfer;
static size_t HdWrite(char *p,size_t a,size_t b,void *opaque){HdTransfer *t=opaque;if(a&&b>SIZE_MAX/a)return 0;size_t n=a*b;if(SDL_GetAtomicInt(&host_hd.cancel))return 0;
    if(t->file){if(t->written>t->expected||n>t->expected-t->written)return 0;size_t k=SDL_WriteIO(t->file,p,n);HdShaAdd(&t->sha,p,k);t->written+=k;return k;}
    if(n>sizeof(t->data)-1-t->used)return 0;memcpy(t->data+t->used,p,n);t->used+=n;t->data[t->used]=0;return n;
}
static int HdProgress(void *opaque,curl_off_t total,curl_off_t now,curl_off_t upload_total,curl_off_t uploaded){(void)total;(void)upload_total;(void)uploaded;HdTransfer *t=opaque;if(t->file&&t->expected)SDL_SetAtomicInt(&host_hd.progress,(int)((uint64_t)now*95/t->expected));return SDL_GetAtomicInt(&host_hd.cancel);}
static int HdRequest(const char *url,HdTransfer *transfer,const char *download_id){
    CURL *curl=curl_easy_init();if(!curl)return 0;char ua[160],version[100],platform[100],id[128],build[100];snprintf(ua,sizeof(ua),"ParasiteEve/%s (%s; WebP; build %s)",PE_VERSION,SDL_GetPlatform(),PE_BUILD_ID);snprintf(version,sizeof(version),"X-PE-Version: %s",PE_VERSION);snprintf(platform,sizeof(platform),"X-PE-Platform: %s",SDL_GetPlatform());snprintf(id,sizeof(id),"X-PE-Download-ID: %s",download_id);
    snprintf(build,sizeof(build),"X-PE-Build: %s",PE_BUILD_ID);
    struct curl_slist *headers=NULL;headers=curl_slist_append(headers,version);headers=curl_slist_append(headers,platform);headers=curl_slist_append(headers,id);headers=curl_slist_append(headers,build);headers=curl_slist_append(headers,"X-PE-HD-Features: underlay-v1,static-matte-v1,selective-matte-v1,widescreen-layers-v2,widescreen-phases-v3");
    curl_easy_setopt(curl,CURLOPT_URL,url);curl_easy_setopt(curl,CURLOPT_USERAGENT,ua);curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https,http");
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,10L);curl_easy_setopt(curl,CURLOPT_TIMEOUT,7200L);curl_easy_setopt(curl,CURLOPT_LOW_SPEED_LIMIT,1024L);curl_easy_setopt(curl,CURLOPT_LOW_SPEED_TIME,60L);curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,HdWrite);curl_easy_setopt(curl,CURLOPT_WRITEDATA,transfer);curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,HdProgress);curl_easy_setopt(curl,CURLOPT_XFERINFODATA,transfer);curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(curl,CURLOPT_FAILONERROR,1L);
    CURLcode result=curl_easy_perform(curl);long status=0;curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);curl_slist_free_all(headers);curl_easy_cleanup(curl);
    if(result!=CURLE_OK||status!=200)fprintf(stderr,"Background request failed: %s (curl %d, HTTP %ld)\n",curl_easy_strerror(result),(int)result,status);
    return result==CURLE_OK&&status==200;
}
static int HdWorker(void *unused){
    (void)unused;char archive[4096]={0},staging[4096]={0},final[4096],actual[65],url[512],id[80];cJSON *catalog=NULL;host_hd.success=0;host_hd.result_activate=0;
    SDL_strlcpy(host_hd.result_message,"Download failed. Your previous pack is unchanged.",sizeof(host_hd.result_message));
    if(host_hd.verify_only){host_hd.success=HdVerify(host_hd.active);SDL_strlcpy(host_hd.result_message,host_hd.success?"Installed pack verified.":"Verification failed. Download a fresh copy.",sizeof(host_hd.result_message));goto end;}
    const char *base=SDL_getenv("PE_HD_SERVER");if(!base||!*base)base="https://pe.polanka.ovh";
    unsigned local_port=0;char trailing;int local=sscanf(base,"http://127.0.0.1:%u%c",&local_port,&trailing)==1&&local_port>0&&local_port<=65535;
#if defined(__ANDROID__) && !defined(NDEBUG)
    if(!local)local=sscanf(base,"https://127.0.0.1:%u%c",&local_port,&trailing)==1&&local_port>0&&local_port<=65535;
#endif
    if(strcmp(base,"https://pe.polanka.ovh")&&!local){SDL_strlcpy(host_hd.result_message,"Invalid mod server override.",sizeof(host_hd.result_message));goto end;}
    snprintf(id,sizeof(id),"pe-%016llx-%08x",(unsigned long long)SDL_GetPerformanceCounter(),(unsigned)SDL_rand(0x7fffffff));
    snprintf(url,sizeof(url),"%s/api/mods/upscale/latest",base);HdTransfer transfer={0};
    if(!HdRequest(url,&transfer,id)||!(catalog=cJSON_ParseWithLength(transfer.data,transfer.used))){SDL_strlcpy(host_hd.result_message,"Could not fetch the mod catalog. Previous pack kept.",sizeof(host_hd.result_message));goto end;}
    const char *format=HdString(catalog,"format");if(!format||strcmp(format,"webp-reference-png")){SDL_strlcpy(host_hd.result_message,"This pack needs a newer game build.",sizeof(host_hd.result_message));goto end;}
    const cJSON *features=cJSON_GetObjectItemCaseSensitive(catalog,"required_features");
    if(features&&!cJSON_IsArray(features)){SDL_strlcpy(host_hd.result_message,"Invalid background pack requirements. Previous pack kept.",sizeof(host_hd.result_message));goto end;}
    const cJSON *feature=NULL;cJSON_ArrayForEach(feature,features){
        if(!cJSON_IsString(feature)||(strcmp(feature->valuestring,"underlay-v1")&&strcmp(feature->valuestring,"static-matte-v1")&&strcmp(feature->valuestring,"selective-matte-v1")&&strcmp(feature->valuestring,"widescreen-layers-v2")&&strcmp(feature->valuestring,"widescreen-phases-v3"))){
            SDL_strlcpy(host_hd.result_message,"This pack needs a newer game build. Previous pack kept.",sizeof(host_hd.result_message));goto end;
        }
    }
    const char *version=HdString(catalog,"version"),*sha=HdString(catalog,"sha256"),*remote=HdString(catalog,"url");const cJSON *size=cJSON_GetObjectItemCaseSensitive(catalog,"size");
    if(!version||strlen(version)>20||!strchr(version,'.')||!HdHex(sha)||!remote||!cJSON_IsNumber(size)||size->valuedouble<1||size->valuedouble>2147483648.0)goto end;
    for(const char *p=version;*p;++p)if(!isdigit((unsigned char)*p)&&*p!='.')goto end;
    snprintf(url,sizeof(url),"%s/upscale-v%s.zip",base,version);if(strcmp(remote,url))goto end;
    if(!host_hd.development&&*host_hd.active&&!strcmp(version,host_hd.version)&&!strcmp(sha,host_hd.archive_sha)&&HdVerify(host_hd.active)) {
        host_hd.success=1;SDL_strlcpy(host_hd.result_message,"Background pack is up to date and verified.",sizeof(host_hd.result_message));goto end;
    }
    char name[100],stage_name[100],archive_name[100];
    snprintf(stage_name,sizeof(stage_name),"install-%s.partial",id);snprintf(archive_name,sizeof(archive_name),"download-%s.partial.zip",id);
    snprintf(name,sizeof(name),"v%s-%.16s-%s",version,sha,id);
    if(!HdPath(final,sizeof(final),host_hd.root,name)||!HdPath(staging,sizeof(staging),host_hd.root,stage_name)||!HdPath(archive,sizeof(archive),host_hd.root,archive_name))goto end;
    HdClean(staging);if(!SDL_CreateDirectory(staging))goto end;
    memset(&transfer,0,sizeof(transfer));transfer.expected=(uint64_t)size->valuedouble;HdShaInit(&transfer.sha);transfer.file=SDL_IOFromFile(archive,"wb");if(!transfer.file)goto end;
    int fetched=HdRequest(url,&transfer,id);int closed=SDL_CloseIO(transfer.file);transfer.file=NULL;HdShaEnd(&transfer.sha,actual);
    if(!fetched||!closed||transfer.written!=transfer.expected){SDL_strlcpy(host_hd.result_message,"Download interrupted. Previous pack kept.",sizeof(host_hd.result_message));goto end;}
    if(strcmp(actual,sha)){SDL_strlcpy(host_hd.result_message,"Download checksum mismatch. Previous pack kept.",sizeof(host_hd.result_message));goto end;}
    SDL_SetAtomicInt(&host_hd.progress,96);
    if(!HdUnpack(archive,staging,version)){SDL_strlcpy(host_hd.result_message,"Pack validation failed. Previous pack kept.",sizeof(host_hd.result_message));goto end;}
    if(!SDL_CompareAndSwapAtomicInt(&host_hd.cancel,0,2)||!SDL_RenamePath(staging,final))goto end;
    staging[0]=0;if(!HdSavePointer(final,version,sha)){HdClean(final);goto end;}
    SDL_strlcpy(host_hd.result_path,final,sizeof(host_hd.result_path));SDL_strlcpy(host_hd.result_version,version,sizeof(host_hd.result_version));SDL_strlcpy(host_hd.result_sha,sha,sizeof(host_hd.result_sha));host_hd.success=1;host_hd.result_activate=1;
    SDL_strlcpy(host_hd.result_message,host_hd.development?"Installed. Local preview overrides this pack.":"Installed. Choose 2x or higher in Graphics.",sizeof(host_hd.result_message));
end:cJSON_Delete(catalog);if(*archive)SDL_RemovePath(archive);HdClean(staging);if(SDL_GetAtomicInt(&host_hd.cancel)==1){host_hd.success=0;SDL_strlcpy(host_hd.result_message,"Cancelled. Your previous pack is unchanged.",sizeof(host_hd.result_message));}if(host_hd.success)SDL_SetAtomicInt(&host_hd.progress,100);SDL_SetAtomicInt(&host_hd.done,1);return 0;
}
static const char *Host_HdStatus(void){return *host_hd.message?host_hd.message:"Download optional HD backgrounds from pe.polanka.ovh.";}
static int Host_HdBusy(void){return SDL_GetAtomicInt(&host_hd.busy);}
static int Host_HdPercent(void){return SDL_GetAtomicInt(&host_hd.progress);}
static const char *Host_HdValue(int row){if(row==0)return host_hd.development?(host_hd.enabled?"Local preview":"Off"):(host_hd.enabled?"On":"Off");if(row==1)return Host_HdBusy()?"Cancel download":"Download / update";return *host_hd.active?"Verify files":"Not installed";}
void Render_RefreshHdBackgrounds(void);
void MenuCard_RefreshHdBackground(void);
static void Host_HdApply(void) {
    if (!host_hd.development && *host_hd.active)
        SDL_setenv_unsafe("PE_HD_BACKGROUNDS",host_hd.active,1);
    Host_HdAtlases(host_hd.enabled);
    Render_RefreshHdBackgrounds();
    MenuCard_RefreshHdBackground();
}
static void Host_HdPoll(void){if(!host_hd.thread||!SDL_GetAtomicInt(&host_hd.done))return;SDL_WaitThread(host_hd.thread,NULL);host_hd.thread=NULL;SDL_SetAtomicInt(&host_hd.busy,0);SDL_strlcpy(host_hd.message,host_hd.result_message,sizeof(host_hd.message));if(host_hd.success&&host_hd.result_activate){SDL_strlcpy(host_hd.active,host_hd.result_path,sizeof(host_hd.active));SDL_strlcpy(host_hd.version,host_hd.result_version,sizeof(host_hd.version));SDL_strlcpy(host_hd.archive_sha,host_hd.result_sha,sizeof(host_hd.archive_sha));host_hd.enabled=1;host_options.hd_backgrounds=1;Host_HdApply();if(host_options.enabled)Host_SaveOptions();}}
static void Host_HdAction(int row){
    Host_HdPoll();if(Host_HdBusy()){if(row==1)SDL_CompareAndSwapAtomicInt(&host_hd.cancel,0,1);return;}
    if(row==0){if(!*host_hd.active){SDL_strlcpy(host_hd.message,"Download the background pack first.",sizeof(host_hd.message));return;}host_hd.enabled=!host_hd.enabled;host_options.hd_backgrounds=host_hd.enabled;Host_HdApply();SDL_strlcpy(host_hd.message,host_options.scale<2?"Choose 2x or higher in Graphics for HD.":"Background setting applied.",sizeof(host_hd.message));return;}
    if(row==2&&host_hd.development){SDL_strlcpy(host_hd.message,"Local preview: integrity checks are disabled.",sizeof(host_hd.message));return;}
    if(row==2&&!*host_hd.active){SDL_strlcpy(host_hd.message,"No installed background pack to verify.",sizeof(host_hd.message));return;}
    host_hd.verify_only=row==2;host_hd.success=0;SDL_SetAtomicInt(&host_hd.cancel,0);SDL_SetAtomicInt(&host_hd.done,0);SDL_SetAtomicInt(&host_hd.progress,0);SDL_SetAtomicInt(&host_hd.busy,1);SDL_strlcpy(host_hd.message,row==2?"Verifying installed files...":"Checking latest background pack...",sizeof(host_hd.message));host_hd.thread=SDL_CreateThread(HdWorker,"HD backgrounds",NULL);if(!host_hd.thread){SDL_SetAtomicInt(&host_hd.busy,0);SDL_strlcpy(host_hd.message,"Could not start download.",sizeof(host_hd.message));}
}
static void Host_HdInit(void){
    const char *slash=strrchr(host_options.user_file,'/');const char *back=strrchr(host_options.user_file,'\\');if(back&&(!slash||back>slash))slash=back;if(!slash)return;
    int n=snprintf(host_hd.root,sizeof(host_hd.root),"%.*s/mods/upscale",(int)(slash-host_options.user_file),host_options.user_file);if(n<0||(size_t)n>=sizeof(host_hd.root)||!SDL_CreateDirectory(host_hd.root))return;
    char path[4096];
    if(HdPath(path,sizeof(path),host_hd.root,"active.json")){
        cJSON *j=HdJsonFile(path,16384);
        const char *directory=HdString(j,"directory"),*version=HdString(j,"version"),*sha=HdString(j,"sha256");
        if(HdResolvePointer(host_hd.active,sizeof(host_hd.active),directory,version,sha)){
            SDL_strlcpy(host_hd.version,version,sizeof(host_hd.version));SDL_strlcpy(host_hd.archive_sha,sha,sizeof(host_hd.archive_sha));host_hd.enabled=host_options.hd_backgrounds;
            if(strchr(directory,'/')||strchr(directory,'\\'))HdSavePointer(host_hd.active,version,sha);
        }else host_hd.active[0]=0;
        cJSON_Delete(j);
    }
    const char *dev=SDL_getenv("PE_HD_BACKGROUNDS");if(dev&&*dev){host_hd.development=1;host_hd.enabled=1;SDL_strlcpy(host_hd.active,dev,sizeof(host_hd.active));}
    else if(*host_hd.active)SDL_setenv_unsafe("PE_HD_BACKGROUNDS",host_hd.active,1);
    Host_HdAtlases(host_hd.enabled);curl_global_init(CURL_GLOBAL_DEFAULT);
}
static void Host_HdStop(void){if(host_hd.thread){SDL_CompareAndSwapAtomicInt(&host_hd.cancel,0,1);SDL_WaitThread(host_hd.thread,NULL);host_hd.thread=NULL;}curl_global_cleanup();}

static int Host_HdCli(int verify) {
    const char *override=SDL_getenv("PE_CONFIG_HOME");char *pref=NULL;
    if(!override||!*override){pref=SDL_GetPrefPath("","Parasite Eve");override=pref;}
    if(!override||snprintf(host_options.user_file,sizeof(host_options.user_file),"%s/parasite-eve.toml",override)>=(int)sizeof(host_options.user_file)){SDL_free(pref);return 1;}
    SDL_CreateDirectory(override);SDL_free(pref);Host_HdInit();Host_HdAction(verify?2:1);
    int cancel_at=0;const char *cancel_env=SDL_getenv("PE_HD_TEST_CANCEL_AT");const char *test_server=SDL_getenv("PE_HD_SERVER");
    if(cancel_env&&test_server&&!strncmp(test_server,"http://127.0.0.1:",17))cancel_at=atoi(cancel_env);
    int last=-1;while(Host_HdBusy()){int n=Host_HdPercent();if(cancel_at>0&&cancel_at<96&&n>=cancel_at){SDL_CompareAndSwapAtomicInt(&host_hd.cancel,0,1);cancel_at=0;}if(n!=last){printf("Background pack: %d%%\n",n);fflush(stdout);last=n;}SDL_Delay(25);Host_HdPoll();}
    puts(Host_HdStatus());int result=host_hd.success?0:1;Host_HdStop();return result;
}

#else
/* PS5 CPU: local title presentation only; field atlases remain unavailable. */
static struct { int development, enabled; char active[4096], version[32]; } host_hd;
#ifdef PE_PS5
void MenuCard_RefreshHdBackground(void);
/* Private PS5 CPU API: never grants GPU atlas or geometry-scale capability. */
int Psyz_CpuFieldMaterialAvailable(void);
int Psyz_CpuGeometryAvailable(void);
int Psyz_CpuGeometryConfigure(unsigned scale);
unsigned Psyz_CpuGeometryRequested(void);
unsigned Psyz_CpuGeometryEffective(void);
int Psyz_CpuFieldMaterialConfigure(int enabled,const char *directory);
void Render_RefreshHdBackgrounds(void);
static int Host_LocalTitlePath(const char *path) {
    /* Trusted explicit local paths, never URLs or traversal aliases. */
    if (!path || path[0]!='/' || strlen(path)>=sizeof(host_hd.active) ||
        strstr(path,"/../") || strstr(path,"/./") || strchr(path,'\\')) return 0;
    size_t n=strlen(path);
    return !(n>=3 && !strcmp(path+n-3,"/..")) && !(n>=2 && !strcmp(path+n-2,"/."));
}
#ifdef PE_PS5_GPU_NATIVE
/* Downloads are a desktop capability. Native PS5 consumes the same unpacked
 * atlas files from a configured local directory; it never needs active.json. */
static const char *Host_GpuHdDirectory(void) {
    if (*host_options.hd_field_directory) return host_options.hd_field_directory;
    if (*host_options.hd_title_directory) return host_options.hd_title_directory;
    return SDL_getenv("PE_HD_BACKGROUNDS");
}
static int Host_GpuHdPackPresent(const char *directory) {
    char filename[4096]; unsigned char marker=0;
    if (!Host_LocalTitlePath(directory)) return 0;
    int n=snprintf(filename,sizeof(filename),"%s/manifest.json",directory);
    if(n<0 || (size_t)n>=sizeof(filename)) return 0;
    SDL_IOStream *file=SDL_IOFromFile(filename,"rb");
    if(!file) return 0;
    int present=SDL_ReadIO(file,&marker,1)==1 && marker=='{';
    SDL_CloseIO(file);
    return present; /* Presence only; individual atlases remain renderer-validated. */
}
static const char *Host_HdStatus(void) {
    if (!Host_GpuHdPackPresent(Host_GpuHdDirectory()))
        return "Local HD pack not found. Set hd_field_directory to the unpacked pack; downloads are desktop only.";
    return host_hd.enabled ? "Local GPU HD requested. Use 2x or higher; actual atlas loads are logged."
                           : "Local pack found; HD is off. Toggle GPU HD backgrounds. No download is needed.";
}
static int Host_HdBusy(void) { return 0; }
static int Host_HdPercent(void) { return 0; }
static const char *Host_HdValue(int row) {
    if(row==0) return host_hd.enabled ? "Requested" : "Off";
    if(row==1) return Host_GpuHdPackPresent(Host_GpuHdDirectory()) ? "Found / reload" : "Not found / reload";
    return "Desktop only / local copy";
}
static void Host_HdApply(void) {
    const char *directory=Host_GpuHdDirectory();
    int present=Host_GpuHdPackPresent(directory);
    host_hd.enabled=host_options.hd_backgrounds && present;
    if(present) SDL_strlcpy(host_hd.active,directory,sizeof(host_hd.active));
    else host_hd.active[0]=0;
    /* Publish before refresh: mesh_entry and menu-card both read this SDL env. */
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"PE_HD_BACKGROUNDS",host_hd.active,true);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"PE_PS5_HD_TITLE",host_hd.enabled?"1":"0",true);
    Host_HdAtlases(host_hd.enabled);
    if (Psyz_PS5PlatformReady()) DrawSync(0);
    Render_RefreshHdBackgrounds();
    Psyz_VideoSetRgb24Backdrop(NULL,NULL,0,0,0,0);
    if(host_hd.enabled) MenuCard_RefreshHdBackground();
    SDL_Log("[PS5 GPU HD] directory=%s manifest_present=%d requested=%d atlas_enabled=%d download_capability=0 rendered=unobserved",
        present?host_hd.active:"",present,host_options.hd_backgrounds,host_hd.enabled);
}
#else
static const char *Host_HdStatus(void) {
 #ifdef PE_PS5_GPU_NATIVE
    return host_hd.enabled ? "Native GPU atlases requested from the local pack; console validation pending."
                           : "Original GPU rendering; local HD background pack is optional.";
 #endif
    if (!Psyz_CpuFieldMaterialAvailable()) return "CPU field HD unavailable on this renderer. Title HD is separate.";
    if (!host_options.hd_field_materials) return "CPU field HD off. Geometry scale and widescreen are separate.";
    if (!Host_LocalTitlePath(host_options.hd_field_directory)) return "CPU field HD needs a local hd_field_directory. Original pixels retained.";
    return "Ordered field HD requested at 1x or scaled geometry. Admitted tiles use 2x material samples; see coverage logs.";
}
static int Host_HdBusy(void) { return 0; }
static int Host_HdPercent(void) { return 0; }
static const char *Host_HdValue(int row) {
#ifdef PE_PS5_GPU_NATIVE
    if (row==0) return host_hd.enabled ? "GPU atlases requested" : "Original";
 #else
    if (row==0) return host_hd.enabled ? "Title HD only" : "Original";
 #endif
    if (row==1) return !Psyz_CpuFieldMaterialAvailable() ? "Unavailable" :
        !host_options.hd_field_materials ? "Off" :
        Host_LocalTitlePath(host_options.hd_field_directory) ? "Requested (experimental)" : "Needs pack directory";
    return *host_options.hd_field_directory ? "Local / no download" : "Set hd_field_directory";
}
static void Host_HdApply(void) {
    const char *directory=*host_options.hd_title_directory ? host_options.hd_title_directory
        : SDL_getenv("PE_HD_BACKGROUNDS");
    host_hd.enabled=host_options.hd_backgrounds && Host_LocalTitlePath(directory);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"PE_PS5_HD_TITLE",host_hd.enabled?"1":"0",true);
#ifdef PE_PS5_GPU_NATIVE
    Host_HdAtlases(host_hd.enabled);
 #else
    Host_HdAtlases(0); /* CPU path has no GPU atlas. */
 #endif
#ifdef PE_PS5_GPU_NATIVE
    if (Psyz_PS5PlatformReady()) DrawSync(0);
 #else
    if(Psyz_CpuFieldMaterialAvailable())DrawSync(0);
 #endif
    Psyz_CpuFieldMaterialConfigure(host_options.hd_field_materials,
        Host_LocalTitlePath(host_options.hd_field_directory)?host_options.hd_field_directory:"");
    Render_RefreshHdBackgrounds();
    Psyz_VideoSetRgb24Backdrop(NULL,NULL,0,0,0,0);
    if (host_hd.enabled) {
        SDL_strlcpy(host_hd.active,directory,sizeof(host_hd.active));
        SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"PE_HD_BACKGROUNDS",host_hd.active,true);
        MenuCard_RefreshHdBackground();
    } else host_hd.active[0]=0;
}
#endif
static void Host_HdPoll(void) {}
static void Host_HdAction(int row) {
    #ifdef PE_PS5_GPU_NATIVE
    if(row==0) host_options.hd_backgrounds=!host_options.hd_backgrounds;
    else if(row!=1) return; /* Reload local pack; no unsupported download action. */
#else
    if (row==0) host_options.hd_backgrounds=!host_options.hd_backgrounds;
    else if (row==1) {
        if (!host_options.hd_field_materials && !Psyz_CpuFieldMaterialAvailable()) return;
        host_options.hd_field_materials=!host_options.hd_field_materials;
    } else return;
#endif
    Host_HdApply();
    SDL_Log("[V2 DIRECT DISPLAY toggle] title_HD=%d field_HD=%d",host_options.hd_backgrounds,host_options.hd_field_materials);
    if (host_options.enabled) Host_SaveOptions();
}
static void Host_HdInit(void) { Host_HdApply(); }
static void Host_HdStop(void) {
    Psyz_CpuFieldMaterialConfigure(0,"");
    Psyz_VideoSetRgb24Backdrop(NULL,NULL,0,0,0,0);
}
static int Host_HdCli(int verify) { (void)verify; puts(Host_HdStatus()); return EXIT_FAILURE; }
#else
static const char *Host_HdStatus(void) { return "HD backgrounds are unavailable on this platform."; }
static int Host_HdBusy(void) { return 0; }
static int Host_HdPercent(void) { return 0; }
static const char *Host_HdValue(int row) { (void)row; return "Unavailable"; }
static void Host_HdApply(void) { host_hd.enabled=0; Host_HdAtlases(0); }
static void Host_HdPoll(void) {}
static void Host_HdAction(int row) { (void)row; }
static void Host_HdInit(void) { Host_HdApply(); }
static void Host_HdStop(void) {}
static int Host_HdCli(int verify) { (void)verify; puts(Host_HdStatus()); return EXIT_FAILURE; }
#endif /* PE_PS5 local title */
#endif
#ifdef PE_PS5_GPU_NATIVE
#include "installer/pe_install_view.h"
#endif
#ifdef PE_PS5_GPU_NATIVE
struct HostOverlayState;
static void Host_RegistryGoTo(struct HostOverlayState*,int,const char*);
static int Host_RegistryRouteScope(const char*,int*);
static int Host_RegistryBack(struct HostOverlayState *state);
static const char *Host_RegistryTitle(int page);
static int Host_ModernRowCount(int page);
static const char *Host_ModernRowLabel(int page,int row);
static const char *Host_ModernRowHelp(int page,int row);
static void Host_ModernRowValue(int page,int row,char *out,unsigned size);
static int Host_ModernRowKind(int page,int row); /*0info,1action,2choice*/
static int Host_ModernAction(int page,int row,int direction,int activate);
static void Host_OpenSettingsTab(int page);
static int Host_NativePickMissingDisc(unsigned identity);
static void Host_CharacterPackAction(int choose);
static int host_requested_settings_page=-1,host_last_settings_page;
static int host_registry_open_pending,host_registry_open_scope;
static char host_registry_open_path[96];
static int host_saved_rows[7],host_saved_scrolls[7];
static const char *host_pending_mod_page;
#endif
static const char *Host_ExportCardText(void);    /* Settings > Discs > Export card */
#include "settings_overlay.h"
#ifdef PE_PS5_GPU_NATIVE
static void Host_RegistryClose(void){s_overlayState.open=0;}
#endif

static char *Host_Trim(char *s) {
    while (isspace((unsigned char)*s)) {
        ++s;
    }
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        --end;
    }
    *end = '\0';
    return s;
}

/* Preferences use TOML tables, integers, booleans and single-line strings.
 * Unknown keys remain harmless; malformed supported values are diagnosed. */
static int Host_String(char *text, char *out, size_t size) {
    char quote = *text++;
    if (quote != '"' && quote != '\'') {
        return 0;
    }

    size_t n = 0;
    while (*text && *text != quote) {
        unsigned char c = (unsigned char)*text++;
        if (c < 32) {
            return 0;
        }
        if (quote == '"' && c == '\\') {
            c = (unsigned char)*text++;
            if (c == 'n') {
                c = '\n';
            } else if (c == 'r') {
                c = '\r';
            } else if (c == 't') {
                c = '\t';
            } else if (c != '"' && c != '\\') {
                return 0;
            }
        }
        if (n + 1 >= size) {
            return 0;
        }
        out[n++] = (char)c;
    }
    if (*text++ != quote) {
        return 0;
    }
    while (isspace((unsigned char)*text)) {
        ++text;
    }
    if (*text && *text != '#') {
        return 0;
    }
    out[n] = '\0';
    return 1;
}

static int Host_ParseOptionValue(const char *section, const char *key, char *value) {
#ifdef PE_PS5_GPU_NATIVE
    if(!strcmp(section,"mods")&&!strcmp(key,"hd_model_directory")){char decoded[4096];if(!Host_String(value,decoded,sizeof decoded)||(*decoded&&!Host_LocalTitlePath(decoded)))return 0;SDL_strlcpy(host_options.hd_model_directory,decoded,sizeof host_options.hd_model_directory);return 1;}
#endif
#ifdef PE_PS5
    if (!strcmp(section,"mods") && !strcmp(key,"hd_field_directory")) {
        char decoded[4096];
        if (!Host_String(value,decoded,sizeof(decoded)) || (*decoded && !Host_LocalTitlePath(decoded))) return 0;
        SDL_strlcpy(host_options.hd_field_directory,decoded,sizeof(host_options.hd_field_directory));return 1;
    }
    if (!strcmp(section,"mods") && !strcmp(key,"hd_title_directory")) {
        char decoded[4096];
        if (!Host_String(value,decoded,sizeof(decoded)) ||
            (*decoded && !Host_LocalTitlePath(decoded))) return 0;
        SDL_strlcpy(host_options.hd_title_directory,decoded,sizeof(host_options.hd_title_directory));
        return 1;
    }
#endif
    if (!strcmp(section, "discs")) {
        int slot = !strcmp(key, "disc1") ? 0 : !strcmp(key, "disc2") ? 1 : -1;
        if (slot >= 0) {
            char decoded[4096];
            if (!Host_String(value, decoded, sizeof(decoded))) {
                return 0;
            }
            memcpy(host_options.discs[slot], decoded, strlen(decoded) + 1);
        }
        return 1;
    }
    if (!strcmp(section, "screenshots") && !strcmp(key, "upload_url")) {
        char decoded[4096];
        if (!Host_String(value, decoded, sizeof(decoded))) {
            return 0;
        }
        memcpy(host_options.screenshot_upload_url, decoded, strlen(decoded) + 1);
        return 1;
    }

    int v = 0;
    if (!strncmp(value, "true", 4) &&
        (!value[4] || isspace((unsigned char)value[4]) || value[4] == '#')) {
        v = 1;
    } else if (!strncmp(value, "false", 5) &&
               (!value[5] || isspace((unsigned char)value[5]) || value[5] == '#')) {
        v = 0;
    } else {
        char *end = NULL;
        errno = 0;
        long parsed = strtol(value, &end, 10);
        end = Host_Trim(end);
        if (errno || end == value || (*end && *end != '#') || parsed < -1 || parsed > INT_MAX) {
            return 0;
        }
        v = (int)parsed;
    }
    /* -1 only marks an unbound controller optional binding (Speed onwards). */
    if (v < 0) {
        int optional = 0;
        for (unsigned i = HOST_GAME_BINDING_COUNT; i < HOST_BINDING_COUNT; ++i)
            if (!strcmp(key, host_button_names[i])) optional = 1;
        if (strcmp(section, "controller") || !optional) return 0;
    }

    #ifdef PE_PS5_GPU_NATIVE
    {int handled=Host_VisualParse(section,key,v);if(handled>=0)return handled;}
    #endif
    if (!strcmp(section, "controls")) {
        if (!strcmp(key, "field_run_threshold")) {
            if (v > 100) return 0;
            host_options.analog_run_threshold = (unsigned)v;
        }
    } else if (!strcmp(section, "graphics")) {
        if (!strcmp(key, "internal_resolution")) {
            if (v < 1 || v > 8
#if defined(PE_PS5) && !defined(PE_PS5_GPU_NATIVE)
                || !(v==1 || v==2 || v==4 || v==6 || v==8)
#endif
            ) {
                return 0;
            }
            if (v > 1 && (v & 1)) {
                ++v;
            }
            host_options.scale = (unsigned)v;
        } else if (!strcmp(key, "fullscreen")) {
            if (v > 1) {
                return 0;
            }
            host_options.fullscreen = v;
        } else if (!strcmp(key, "square_pixels")) {
            if (v > 1) {
                return 0;
            }
            host_options.aspect = v;
        } else if (!strcmp(key, "disable_dithering")) {
            if (v > 1) {
                return 0;
            }
            host_options.dither = v;
        } else if (!strcmp(key, "antialiasing")) {
            if (v > 1) return 0;
            host_options.antialiasing = v;
        } else if (!strcmp(key, "model_filtering")) {
            if (v > 1) return 0;
            host_options.model_filtering = v;
        } else if (!strcmp(key, "widescreen")) {
            if (v > 1) return 0;
            host_options.widescreen = v;
#ifdef PE_PS5_GPU_NATIVE
        } else if (!strcmp(key, "gameplay_fill")) {
            if(v>1)return 0;host_options.gameplay_fill=v;
        } else if (!strcmp(key, "battle_debris_3d")) {
            if(v>2)return 0;host_options.battle_debris_3d=v; /* Legacy booltrue maps to Hybrid1. */
        } else if (!strcmp(key, "movie_presentation")) {
            if(v>2)return 0;host_options.movie_presentation=v==2?1:v;
            if(v==2)SDL_Log("[Movie preference migration] saved_mode=2 next_mode=1 reason=Off-is-original-aspect-plus-blur other_settings=preserved");
        } else if (!strcmp(key, "sprite_filtering")) {
            if(v>1)return 0;host_options.sprite_filtering=v;
        } else if (!strcmp(key, "movie_cleanup")) {
            if(v>3)return 0;host_options.movie_cleanup=v;
        } else if (!strcmp(key, "movie_blur")) {
            if(v>1)return 0;host_options.movie_blur=v;
        } else if (!strcmp(key, "fsr1")) {
            if(v>1)return 0;host_options.fsr1=v;
        } else if (!strcmp(key, "fsr1_sharpness")) {
            if(v>2)return 0;host_options.fsr1_sharpness=v;
        } else if (!strcmp(key, "triangle_menu_font")) {
            if(v>1)return 0;host_options.triangle_menu_font=v;
        } else if (!strcmp(key, "dialogue_text")) {
            if(v>1)return 0;host_options.dialogue_text=v;
        } else if (!strcmp(key, "particle_lighting")) {
            if(v>1)return 0;host_options.particle_lighting=v;
        } else if (!strcmp(key, "player_shadow")) {
            if(v>1)return 0;host_options.player_shadow=v;
        } else if (!strcmp(key, "model_fill_lighting")) {
            if(v>2)return 0;host_options.model_fill_lighting=v;
#endif
        } else if (!strcmp(key, "frame_interpolation")) {
            if(v>1)return 0;host_options.frame_interpolation=v;
        } else if (!strcmp(key, "vsync")) {
            if (v > HOST_VSYNC_OFF) return 0;
            host_options.vsync = v;
        } else if (!strcmp(key, "geometry_correction")) {
            if (v > 1) {
                return 0;
            }
            host_options.geometry_correction = v;
        } else if (!strcmp(key, "dynamic_lighting")) {
            if (v > 1) {
                return 0;
            }
            host_options.dynamic_lighting = v;
        } else if (!strcmp(key, "effect_geometry_correction")) {
            if (v > 1) {
                return 0;
            }
            host_options.effect_geometry_correction = v;
        }
#ifdef PE_PS5
    } else if (!strcmp(section,"mods") && !strcmp(key,"hd_field_materials")) {
        if(v<0||v>1)return 0;host_options.hd_field_materials=v;
#endif
    } else if (!strcmp(section,"mods") && !strcmp(key,"hd_backgrounds")) {
        if(v<0||v>1)return 0;host_options.hd_backgrounds=v;
#ifdef PE_PS5_GPU_NATIVE
    } else if(!strcmp(section,"mods")&&!strcmp(key,"hd_models")){if(v<0||v>1)return 0;host_options.hd_models=v;
    } else if(!strcmp(section,"interface")){
        if(!strcmp(key,"show_fps")){if(v<0||v>1)return 0;host_options.show_fps=v;}
        else if(!strcmp(key,"menu_style")){if(v<0||v>1)return 0;host_options.menu_style=v;}
        else if(!strcmp(key,"menu_text_size")){if(v<0||v>1)return 0;host_options.menu_text_size=v;}
        else if(!strcmp(key,"menu_pointer")){if(v<0||v>2)return 0;host_options.menu_pointer=v;}
#endif
    } else if (!strcmp(section, "screenshots") && !strcmp(key, "auto_upload")) {
        if (v < 0 || v > 1) return 0;
        host_options.screenshot_auto_upload = v;
    } else if (!strcmp(section, "audio") && !strcmp(key, "volume")) {
        if (v > 100) {
            return 0;
        }
        host_options.volume = (unsigned)v;
    } else if (!strcmp(section, "game") && !strcmp(key, "speed")) {
        if (v < 2 || v > PSYZ_SPEED_MAX) {
            return 0;
        }
        host_options.speed_factor = (unsigned)v;
    } else if (!strcmp(section, "game") && !strcmp(key, "speed_toggle")) {
        if (v > 1) {
            return 0;
        }
        host_options.speed_toggle = v;
    } else if (!strcmp(section, "game") && !strcmp(key, "skip_intro")) {
        if (v > 1) {
            return 0;
        }
        host_options.skip_intro = v;
    } else if (!strcmp(section, "game") && !strcmp(key, "pause_unfocused")) {
        if (v > 1) {
            return 0;
        }
        host_options.pause_unfocused = v;
    } else if (!strcmp(section, "keyboard") || !strcmp(section, "controller")) {
        for (unsigned i = 0; i < HOST_BINDING_COUNT; ++i) {
            if (!strcmp(key, host_button_names[i])) {
                int optional = Host_IsOptionalBinding(i);
                if (!strcmp(section, "keyboard")) {
                    if (!(optional && v == HOST_UNBOUND_KEY) &&
                        (v <= SDL_SCANCODE_UNKNOWN || v >= SDL_SCANCODE_COUNT || v == SDL_SCANCODE_ESCAPE)) {
                        return 0;
                    }
                    host_options.keys[i] = v;
                } else {
                    if (!(optional && v == HOST_UNBOUND_BUTTON) && (v < 0 || v > SDL_GAMEPAD_BUTTON_COUNT + 1)) {
                        return 0;
                    }
                    host_options.buttons[i] = v;
                }
            }
        }
    }
    return 1;
}

/* Preferences and mods use the same UTF-8 filesystem boundary. */
static FILE *Host_OptionsFile(const char *path, const char *mode) {
    return pe_file_open(path, mode);
}

static void Host_LoadOptions(const char *path) {
    FILE *file = Host_OptionsFile(path, "r");
#ifdef PE_PS5
    int error = file ? 0 : errno;
    SDL_Log("PS5 preferences open path=%s success=%d errno=%d", path, file != NULL, error);
    errno = error;
#endif
    if (!file) {
        return;
    }

    char line[9000];
    char section[64] = "";
    unsigned number = 0;
    while (fgets(line, sizeof(line), file)) {
        ++number;
        char *s = Host_Trim(line);
        if (!*s || *s == '#') {
            continue;
        }
        if (*s == '[') {
            char *end = strchr(s, ']');
            if (!end || (size_t)(end - s - 1) >= sizeof(section)) {
                fprintf(stderr, "%s:%u: invalid preference\n", path, number);
                continue;
            }
            *end = '\0';
            snprintf(section, sizeof(section), "%s", Host_Trim(s + 1));
            continue;
        }

        char *end = strchr(s, '=');
        if (!end) {
            fprintf(stderr, "%s:%u: invalid preference\n", path, number);
            continue;
        }
        *end = '\0';
        char *key = Host_Trim(s);
        char *value = Host_Trim(end + 1);
        if (!Host_ParseOptionValue(section, key, value)) {
            fprintf(stderr, "%s:%u: invalid preference\n", path, number);
        }
    }
    fclose(file);
}

static void Host_WriteString(FILE *file, const char *value) {
    fputc('"', file);
    for (const unsigned char *s = (const unsigned char *)value; *s; ++s) {
        if (*s == '\\' || *s == '"') {
            fputc('\\', file);
        }
        if (*s == '\n') {
            fputs("\\n", file);
        } else if (*s == '\r') {
            fputs("\\r", file);
        } else if (*s == '\t') {
            fputs("\\t", file);
        } else {
            fputc(*s, file);
        }
    }
    fputc('"', file);
}

static int Host_SaveOptions(void) {
#ifdef PE_PS5_GPU_NATIVE
    /* Preserve requested preference even when memory admission falls back. */
#endif
    if (!host_options.enabled || !*host_options.user_file) {
        return 0;
    }

    char temporary[4120];
    snprintf(temporary, sizeof(temporary), "%s.tmp", host_options.user_file);
    FILE *file = Host_OptionsFile(temporary, "w");
    if (!file) {
        return 0;
    }

    #ifdef PE_PS5_GPU_NATIVE
    Host_VisualWrite(file);
    #endif
    fprintf(
        file,
        "# Parasite Eve desktop preferences\n"
        "[graphics]\n"
        "internal_resolution = %u\n"
        "fullscreen = %s\n"
        "square_pixels = %s\n"
        "disable_dithering = %s\n"
        "geometry_correction = %s\n"
        "frame_interpolation = %s\n"
        "antialiasing = %s\n"
        "model_filtering = %s\n"
        "widescreen = %s\n"
        "dynamic_lighting = %s\n"
        "effect_geometry_correction = %s\n"
        "vsync = %d\n"
#ifdef PE_PS5_GPU_NATIVE
        "sprite_filtering = %s\nmovie_cleanup = %u\ngameplay_fill = %s\nfsr1 = %s\nfsr1_sharpness = %u\nmodel_fill_lighting = %u\nparticle_lighting = %s\ndialogue_text = %s\ntriangle_menu_font = %s\nmovie_blur = %s\nmovie_presentation = %u\nbattle_debris_3d = %u\nplayer_shadow = %u\n"
#endif
        "\n"
        "[audio]\n"
        "volume = %u\n\n"
        "[game]\n"
        "speed = %u\n"
        "speed_toggle = %s\n"
        "skip_intro = %s\n"
        "pause_unfocused = %s\n\n"
        "[controls]\n"
        "field_run_threshold = %u\n\n"
        "[discs]\n"
        "disc1 = ",
        host_options.scale,
        host_options.fullscreen ? "true" : "false",
        host_options.aspect ? "true" : "false",
        host_options.dither ? "true" : "false",
        host_options.geometry_correction ? "true" : "false",
        host_options.frame_interpolation ? "true" : "false",
        host_options.antialiasing ? "true" : "false",
        host_options.model_filtering ? "true" : "false",
        host_options.widescreen ? "true" : "false",
        host_options.dynamic_lighting ? "true" : "false",
        host_options.effect_geometry_correction ? "true" : "false",
        host_options.vsync,
#ifdef PE_PS5_GPU_NATIVE
        host_options.sprite_filtering?"true":"false",(unsigned)host_options.movie_cleanup,host_options.gameplay_fill ? "true" : "false",host_options.fsr1 ? "true" : "false",(unsigned)host_options.fsr1_sharpness,(unsigned)host_options.model_fill_lighting,host_options.particle_lighting?"true":"false",host_options.dialogue_text?"true":"false",host_options.triangle_menu_font?"true":"false",host_options.movie_presentation==1?"true":"false",(unsigned)host_options.movie_presentation,(unsigned)host_options.battle_debris_3d,(unsigned)host_options.player_shadow,
#endif
        host_options.volume,
        host_options.speed_factor,
        host_options.speed_toggle ? "true" : "false",
        host_options.skip_intro ? "true" : "false",
        host_options.pause_unfocused ? "true" : "false",
        host_options.analog_run_threshold
    );
    Host_WriteString(file, host_options.discs[0]);
    fputs("\ndisc2 = ", file);
    Host_WriteString(file, host_options.discs[1]);

    fprintf(file,"\n\n[mods]\nhd_backgrounds = %s\n",host_options.hd_backgrounds?"true":"false");
#ifdef PE_PS5
    fprintf(file,"hd_field_materials = %s\n",host_options.hd_field_materials?"true":"false");
    fputs("hd_field_directory = ",file);Host_WriteString(file,host_options.hd_field_directory);fputc('\n',file);
    fputs("hd_title_directory = ",file);
    Host_WriteString(file,host_options.hd_title_directory);
    fputc('\n',file);
#endif
#ifdef PE_PS5_GPU_NATIVE
    fprintf(file,"hd_models = %s\nhd_model_directory = ",host_options.hd_models?"true":"false");Host_WriteString(file,host_options.hd_model_directory);
    fprintf(file,"\n\n[interface]\nshow_fps = %d\nmenu_style = %d\nmenu_text_size = %d\nmenu_pointer = %d\n",host_options.show_fps,host_options.menu_style,host_options.menu_text_size,host_options.menu_pointer);
#endif
    fprintf(file, "\n[screenshots]\nauto_upload = %s\nupload_url = ",
            host_options.screenshot_auto_upload ? "true" : "false");
    Host_WriteString(file, host_options.screenshot_upload_url);
    fputs("\n\n[keyboard]\n", file);
    for (unsigned i = 0; i < HOST_BINDING_COUNT; ++i) {
        fprintf(file, "%s = %d\n", host_button_names[i], host_options.keys[i]);
    }
    fputs("\n[controller]\n", file);
    for (unsigned i = 0; i < HOST_BINDING_COUNT; ++i) {
        fprintf(file, "%s = %d\n", host_button_names[i], host_options.buttons[i]);
    }

    int failed = ferror(file);
    if (fclose(file)) {
        failed = 1;
    }
    if (failed || !SDL_RenamePath(temporary, host_options.user_file)) {
        SDL_RemovePath(temporary);
        return 0;
    }
    return 1;
}

/* Bundled desktop launches have no useful writable working directory.
 * Keep PS1 card files alongside the per-user preferences, without changing
 * relative image paths or the working directory used by headless replays. */
static void Host_CardDiagnostic(const char *operation, const char *path) {
#ifdef PE_PS5
    static unsigned count;
    int error = errno;
    if (count++ < 32)
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "PS5 card failure operation=%s path=%.700s errno=%d SDL=%.400s",
                     operation, path, error, SDL_GetError());
    errno = error;
#else
    (void)operation; (void)path;
#endif
}
/* Format the mapped memory-cards root directory (".../memory-cards", without a
 * trailing separator) from host_options.user_file, applying Windows' extended-length
 * prefix when needed. Single source of truth for Host_CardPath, Host_InstallCardPaths,
 * and Host_ImportStore (no magic suffix stripping). */
static int Host_FormatCardRoot(char *dst, int capacity) {
    const char *slash = strrchr(host_options.user_file, '/');
    const char *backslash = strrchr(host_options.user_file, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (!slash) {
        Host_CardDiagnostic("preferences-no-parent", host_options.user_file);
        return 0;
    }
    if (capacity <= 0) {
        Host_CardDiagnostic("invalid-capacity", "memory-cards");
        return 0;
    }
    int n = snprintf(
        dst,
        (size_t)capacity,
        "%.*s/memory-cards",
        (int)(slash - host_options.user_file),
        host_options.user_file
    );
    if (n < 0 || n >= capacity) {
        Host_CardDiagnostic("directory-format-truncated", "memory-cards");
        dst[0] = '\0';
        return 0;
    }
#ifdef _WIN32
    /* Leave short portable paths unchanged; apply \\?\ when card paths may exceed 200 chars. */
    if (n + 5 >= 200 && dst[1] == ':' && (dst[2] == '/' || dst[2] == '\\')) {
        if (n + 4 >= capacity) { dst[0] = '\0'; return 0; }
        memmove(dst + 4, dst, n + 1); memcpy(dst, "\\\\?\\", 4); n += 4;
    } else if (n + 5 >= 200 && dst[0] == '\\' && dst[1] == '\\' && strncmp(dst, "\\\\?\\", 4)) {
        if (n + 6 >= capacity) { dst[0] = '\0'; return 0; }
        memmove(dst + 8, dst + 2, n - 1); memcpy(dst, "\\\\?\\UNC\\", 8); n += 6;
    }
    if (!strncmp(dst, "\\\\?\\", 4)) {
        for (char *p = dst; *p; ++p) if (*p == '/') *p = '\\';
    }
#endif
    return 1;
}

static int Host_CardPath(char *dst, const char *src, int capacity) {
    if (strlen(src) < 5 || src[0] != 'b' || src[1] != 'u' || src[4] != ':' ||
        src[2] < '0' || src[2] > '1' || src[3] < '0' || src[3] > '3') {
        Host_CardDiagnostic("invalid-device", src);
        return -1;
    }
    if (!Host_FormatCardRoot(dst, capacity)) {
        return !strrchr(host_options.user_file, '/') && !strrchr(host_options.user_file, '\\') ? -1 : 0;
    }
    char separator = '/';
#ifdef _WIN32
    if (!strncmp(dst, "\\\\?\\", 4)) separator = '\\';
#endif
    size_t root_len = strlen(dst);
    int added_card = snprintf(dst + root_len, (size_t)capacity - root_len, "%c%.4s", separator, src);
    if (added_card < 0 || (size_t)added_card >= (size_t)capacity - root_len) {
        Host_CardDiagnostic("directory-format-truncated", src);
        dst[0] = '\0';
        return 0;
    }
    int n = (int)(root_len + (size_t)added_card);
#ifdef _WIN32
    if (!strncmp(dst, "\\\\?\\", 4)) {
        /* SDL's recursive mkdir treats a leading UNC separator as an empty
         * parent. Create ancestors individually, preserving the volume root. */
        char *parent = dst + 4;
        if (!strncmp(parent, "UNC\\", 4)) {
            parent = strchr(parent + 4, '\\');
            if (parent) parent = strchr(parent + 1, '\\');
            if (parent) ++parent;
        } else if (strlen(parent) >= 3 && parent[1] == ':') parent += 3;
        for (char *p = parent; p && *p; ++p) if (*p == '\\') {
            *p = '\0';
            int created = SDL_CreateDirectory(dst);
            *p = '\\';
            if (!created) { dst[0] = '\0'; return 0; }
        }
    }
#endif
    if (!SDL_CreateDirectory(dst)) { Host_CardDiagnostic("SDL_CreateDirectory", dst); dst[0] = '\0'; return 0; }

    const char *name = src + 5;
    if (*name == '*') {
        name = "";
    }
    int added = snprintf(dst + n, (size_t)(capacity - n), "%c%s", separator, name);
    if (added < 0 || added >= capacity - n) {
        Host_CardDiagnostic("filename-format-truncated", src);
        dst[0] = '\0';
    }
    return 0;
}

/* Import each legacy save once, retaining every legacy file and never replacing a
 * card already in the user folder. The marker lists the legacy files earlier passes
 * considered ("bu00/<name>" lines), so saves copied beside the game after the first
 * launch are still imported while a slot deleted after its import stays deleted.
 * A 0.7 marker is empty: files that arrived before it was written count as listed. */
#define HOST_CARD_MARKER_HEADER "# Legacy saves already considered for import\n"

typedef struct HostCardImport {
    int ok;
    unsigned count, kept, rejected;
    char *created[128];
    const char *listed;     /* the marker's list, "\n"-delimited; NULL when none */
    const char *entry_prefix; /* "" for legacy roots, "b/" for 0.17 stray memory-cards/b */
    SDL_Time before;        /* an empty 0.7 marker's write time, else 0 */
    char *added;            /* entries considered by this pass, "\n"-delimited */
    size_t added_length;
} HostCardImport;

static int Host_CardImportListed(const HostCardImport *import, const char *entry) {
    return (import->listed && strstr(import->listed, entry)) || (import->added && strstr(import->added, entry));
}

/* Record `entry` ("\nbu00/<name>\n") as considered by this pass. */
static int Host_CardImportRecord(HostCardImport *import, const char *entry) {
    size_t length = strlen(entry + 1);
    char *grown = SDL_realloc(import->added, import->added_length + length + 2);
    if (!grown) return 0;
    if (!import->added_length) grown[import->added_length++] = '\n';
    memcpy(grown + import->added_length, entry + 1, length + 1);
    import->added = grown;
    import->added_length += length;
    return 1;
}

static int Host_IsCardImage(const char *name) {
    const char *dot = strrchr(name, '.');
    static const char *const images[] = {".srm", ".mcr", ".mcd", ".gme", ".mcs", ".mc", ".psv", ".vmp"};
    for (unsigned i = 0; dot && i < sizeof(images) / sizeof(images[0]); ++i)
        if (!SDL_strcasecmp(dot, images[i])) return 1;
    return 0;
}

/* A save written with mod extension data names a companion file, "<card>/.pe-ext/<save>.<generation>.pex"
 * (mods/host/pe_extension_store.c); without it the game refuses the save as unreadable (#379). Saves
 * imported from a legacy folder before 0.17.3 came without theirs, so every start copies companions
 * missing from the card folder out of the legacy folders. Only those of a save on the card, never over
 * an existing file; the save names the generation it needs, so an unrelated one is never read. */
typedef struct HostCompanionCopy {
    const char *card_dir, *target_dir;
    unsigned copied;
    int ok;
} HostCompanionCopy;

static SDL_EnumerationResult SDLCALL Host_ImportCompanion(void *userdata, const char *dirname, const char *name) {
    HostCompanionCopy *copy = userdata;
    char save[8192], source[8192], target[8192], temporary[8256];
    size_t length = strlen(name);
    SDL_PathInfo info;
    if (length < 26 || name[20] != '.' || SDL_strcasecmp(name + length - 4, ".pex") ||
        (strncmp(name, "BASLUS-00662", 12) && strncmp(name, "BISLPS-01230", 12)))
        return SDL_ENUM_CONTINUE;
    snprintf(save, sizeof(save), "%s%.20s", copy->card_dir, name);
    if (!SDL_GetPathInfo(save, &info) || info.type != SDL_PATHTYPE_FILE) return SDL_ENUM_CONTINUE;
    snprintf(source, sizeof(source), "%s%s", dirname, name);
    if (snprintf(target, sizeof(target), "%s%s", copy->target_dir, name) >= (int)sizeof(target) ||
        SDL_GetPathInfo(target, &info))
        return SDL_ENUM_CONTINUE;
    if (!SDL_CreateDirectory(copy->target_dir)) {
        Host_CardDiagnostic("import-companion-directory", copy->target_dir);
        copy->ok = 0;
        return SDL_ENUM_FAILURE;
    }
    snprintf(temporary, sizeof(temporary), "%s.pe-save-import-%llu.tmp", target,
             (unsigned long long)SDL_GetTicksNS());
    if (!SDL_CopyFile(source, temporary) || !SDL_RenamePath(temporary, target)) {
        Host_CardDiagnostic("import-companion", source);
        SDL_RemovePath(temporary);
        copy->ok = 0;
    } else {
        ++copy->copied;
    }
    return SDL_ENUM_CONTINUE;
}

/* legacy_card and card_dir end with a separator. */
static unsigned Host_ImportCompanions(const char *legacy_card, const char *card_dir) {
    char source_dir[8192], target_dir[4224];
    SDL_PathInfo info;
    size_t n = strlen(card_dir);
    char separator = n ? card_dir[n - 1] : '/';
    snprintf(source_dir, sizeof(source_dir), "%s.pe-ext", legacy_card);
    if (!SDL_GetPathInfo(source_dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return 0;
    if (snprintf(target_dir, sizeof(target_dir), "%s.pe-ext%c", card_dir, separator) >= (int)sizeof(target_dir))
        return 0;
    HostCompanionCopy copy = {card_dir, target_dir, 0, 1};
    if (!SDL_EnumerateDirectory(source_dir, Host_ImportCompanion, &copy) || !copy.ok)
        fprintf(stderr, "Memory cards: some mod data in %s could not be copied to %s.\n", source_dir, target_dir);
    return copy.copied;
}

static SDL_EnumerationResult SDLCALL Host_ImportCard(void *userdata, const char *dirname, const char *name) {
    HostCardImport *import = userdata;
    char source[8192], target[4096], device[64], temporary[4160], entry[64];
    snprintf(source, sizeof(source), "%s%s", dirname, name);
    if (strlen(name) != 20 || (strncmp(name, "BASLUS-00662", 12) && strncmp(name, "BISLPS-01230", 12))) {
        if (Host_IsCardImage(name)) {
            ++import->rejected;
            fprintf(stderr, "Memory cards: %s is a memory card image, not a PsyZ save; "
                            "open it in the save editor to import its saves.\n", source);
        }
        return SDL_ENUM_CONTINUE;
    }
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(source, &info) || info.type != SDL_PATHTYPE_FILE || info.size != 8192) {
        ++import->rejected;
        fprintf(stderr, "Memory cards: %s is not an 8192-byte PsyZ save; not imported.\n", source);
        return SDL_ENUM_CONTINUE;
    }
    /* Port is encoded by the legacy directory supplied to EnumerateDirectory. */
    size_t length = strlen(dirname);
    unsigned port = length >= 4 && dirname[length - 3] == '1';
    snprintf(entry, sizeof(entry), "\n%sbu%u0/%s\n",
             import->entry_prefix ? import->entry_prefix : "", port, name);
    if (Host_CardImportListed(import, entry)) return SDL_ENUM_CONTINUE;
    if (!Host_CardImportRecord(import, entry)) { import->ok = 0; return SDL_ENUM_CONTINUE; }
    SDL_Time arrived = info.create_time > info.modify_time ? info.create_time : info.modify_time;
    if (import->before && arrived <= import->before) return SDL_ENUM_CONTINUE;
    snprintf(device, sizeof(device), "bu%u0:%s", port, name);
    Host_CardPath(target, device, sizeof(target));
    if (!*target) { Host_CardDiagnostic("import-card-callback", device); import->ok = 0; return SDL_ENUM_CONTINUE; }
    if (SDL_GetPathInfo(target, &info)) {
        ++import->kept;
        fprintf(stderr, "Memory cards: kept %s; the save of the same name in %s was not imported.\n", target, dirname);
        return SDL_ENUM_CONTINUE;
    }
    if (import->count >= 128) { Host_CardDiagnostic("import-count-limit", source); import->ok = 0; return SDL_ENUM_CONTINUE; }
    size_t bytes = 0;
    void *data = SDL_LoadFile(source, &bytes);
    if (!data || bytes != 8192) { Host_CardDiagnostic("import-load-or-size", source); SDL_free(data); import->ok = 0; return SDL_ENUM_CONTINUE; }
    const char *last = strrchr(target, '/');
    const char *backslash = strrchr(target, '\\');
    if (backslash && (!last || backslash > last)) last = backslash;
    snprintf(temporary, sizeof(temporary), "%.*s.pe-save-import-%llu.tmp",
             last ? (int)(last - target + 1) : 0, target, (unsigned long long)SDL_GetTicksNS());
    SDL_IOStream *io = SDL_IOFromFile(temporary, "wbx");
    if (!io) { Host_CardDiagnostic("import-exclusive-open", temporary); SDL_free(data); import->ok = 0; return SDL_ENUM_CONTINUE; }
    int written = SDL_WriteIO(io, data, bytes) == bytes && SDL_FlushIO(io);
    if (!written) Host_CardDiagnostic("import-write-or-flush", temporary);
    if (!SDL_CloseIO(io)) { Host_CardDiagnostic("import-close", temporary); written = 0; }
    SDL_free(data);
    if (!written || !SDL_RenamePath(temporary, target)) {
        if (written) Host_CardDiagnostic("import-rename", target);
        SDL_RemovePath(temporary);
        import->ok = 0;
    } else {
        char *created = SDL_strdup(target);
        if (!created) { Host_CardDiagnostic("import-track-allocation", target); SDL_RemovePath(target); import->ok = 0; }
        else import->created[import->count++] = created;

    }
    return SDL_ENUM_CONTINUE;
}

static int Host_InstallCardPaths(const char *base) {
    char marker[4096], card[4096], root_dir[4096], stray_b[4096];
    if (!Host_FormatCardRoot(root_dir, sizeof(root_dir)) ||
        Host_CardPath(card, "bu00:*", sizeof(card)) || !*card) {
        Host_CardDiagnostic("install-card-callback", "bu00:*");
        return 0;
    }
    char sep = '/';
#ifdef _WIN32
    if (!strncmp(root_dir, "\\\\?\\", 4)) sep = '\\';
#endif
    snprintf(marker, sizeof(marker), "%s%c.legacy-imported", root_dir, sep);
    snprintf(stray_b, sizeof(stray_b), "%s%cb%c", root_dir, sep, sep);
    HostCardImport import = {.ok = 1};
    SDL_PathInfo info;
    size_t bytes = 0;
    char *list = NULL;
    if (SDL_GetPathInfo(marker, &info)) {
        if (!(list = SDL_LoadFile(marker, &bytes))) return 0;
        if (!bytes) import.before = info.modify_time;
    }
    /* "\n" + list + "\n" lets every entry be found as "\n<entry>\n". */
    char *listed = SDL_malloc(bytes + 3);
    if (!listed) { SDL_free(list); return 0; }
    listed[0] = '\n';
    memcpy(listed + 1, list ? list : "", bytes);
    listed[bytes + 1] = '\n';
    listed[bytes + 2] = '\0';
    import.listed = listed;

#ifdef PE_PS5
    char *cwd = SDL_malloc(strlen(host_data_root) + 2);
    if (!cwd) { Host_CardDiagnostic("import-root-allocation", host_data_root); SDL_free(listed); SDL_free(list); return 0; }
    snprintf(cwd, strlen(host_data_root) + 2, "%s/", host_data_root);
    if (base && base[0] != '/') base = NULL;
#else
    char *cwd = SDL_GetCurrentDirectory();
#endif
    /* Also recover saves stranded in memory-cards/b/bu00..bu10 by desktop 0.17 / 0.17.1
     * imports (issue #350), once and without overwriting existing saves. */
    const char *roots[] = {cwd, base, stray_b};
    for (unsigned root = 0; root < sizeof(roots) / sizeof(roots[0]); ++root) if (roots[root]) {
        import.entry_prefix = (roots[root] == stray_b) ? "b/" : "";
        for (unsigned port = 0; port < 2; ++port) {
            char source[8192];
            snprintf(source, sizeof(source), "%sbu%u0", roots[root], port);
            if (SDL_GetPathInfo(source, &info) && info.type == SDL_PATHTYPE_DIRECTORY &&
                !SDL_EnumerateDirectory(source, Host_ImportCard, &import)) { Host_CardDiagnostic("import-enumerate", source); import.ok = 0; }
        }
    }
    /* After the saves: a companion is only copied next to a save that is on the card. */
    for (unsigned root = 0; root < sizeof(roots) / sizeof(roots[0]); ++root) if (roots[root]) {
        for (unsigned port = 0; port < 2; ++port) {
            char legacy[8192], device[8], card_dir[4096];
            SDL_PathInfo legacy_info;
            snprintf(legacy, sizeof(legacy), "%sbu%u0%c", roots[root], port, sep);
            snprintf(device, sizeof(device), "bu%u0:*", port);
            if (!SDL_GetPathInfo(legacy, &legacy_info) || legacy_info.type != SDL_PATHTYPE_DIRECTORY ||
                Host_CardPath(card_dir, device, sizeof(card_dir)) || !*card_dir) continue;
            unsigned copied = Host_ImportCompanions(legacy, card_dir);
            if (copied) fprintf(stderr, "Memory cards: restored mod data for %u imported save(s) from %s.\n", copied, legacy);
        }
    }
    SDL_free(cwd);
    /* Rewrite the marker when this pass considered anything, and always replace an
     * empty 0.7 marker or a missing one, so the list format takes over. */
    if (import.ok && (!list || !bytes || import.added_length)) {
        size_t header = strlen(HOST_CARD_MARKER_HEADER);
        int has_header = bytes >= header && !memcmp(list, HOST_CARD_MARKER_HEADER, header);
        size_t extra = import.added_length ? import.added_length - 1 : 0;
        size_t total = (has_header ? 0 : header) + bytes + extra;
        char *text = SDL_malloc(total + 1);
        if (!text) import.ok = 0;
        else {
            size_t at = 0;
            if (!has_header) { memcpy(text, HOST_CARD_MARKER_HEADER, header); at = header; }
            if (bytes) { memcpy(text + at, list, bytes); at += bytes; }
            if (extra) { memcpy(text + at, import.added + 1, extra); at += extra; }
            /* Replace the list whole: a torn write would bring deleted slots back. */
            char temporary[4160];
            snprintf(temporary, sizeof(temporary), "%s.tmp", marker);
            if (!SDL_SaveFile(temporary, text, at) || !SDL_RenamePath(temporary, marker)) {
                SDL_RemovePath(temporary);
                import.ok = 0;
            }
            SDL_free(text);
        }
    }
    for (unsigned i = 0; i < import.count; ++i) {
        if (!import.ok) SDL_RemovePath(import.created[i]);
        SDL_free(import.created[i]);
    }
    SDL_free(import.added);
    SDL_free(listed);
    SDL_free(list);
    if (!import.ok) return 0;
    if (import.count || import.kept)
        fprintf(stderr, "Memory cards: imported %u old save(s); kept %u current save(s) over older copies.\n",
                import.count, import.kept);
    fprintf(stderr, "Memory cards: %s (bu00 is card 1, bu10 card 2)\n", root_dir);
    Psyz_AdjustPathCB(Host_CardPath);
    return 1;
}

static void Host_InitOptions(int enabled) {
    host_options.enabled = enabled;
    host_options.scale = 1;
    host_options.geometry_correction = 1;
    host_options.antialiasing = 0;
    host_options.model_filtering = 0;
    host_options.dynamic_lighting = 0;
    host_options.effect_geometry_correction = 0;
    host_options.vsync = HOST_VSYNC_AUTO;
#ifdef PE_PS5_GPU_NATIVE
    host_options.frame_interpolation = 1; /* Owner requested display-only 60 Hz; saved explicit choice loads afterward. */
    host_options.widescreen = 1; /* Genuine wide default only when no saved choice. */
#else
    host_options.frame_interpolation = 0;
    host_options.widescreen = 0;
#endif
#ifdef PE_PS5_GPU_NATIVE
    host_options.show_fps=1; /* Temporary owner-requested display counter. */
    host_options.player_shadow=0; /* Optional experimental shadow remains Original, even in fresh Modern. */
    host_options.triangle_menu_font=0;host_options.dialogue_text=0;host_options.particle_lighting=0;host_options.menu_style=1;host_options.menu_text_size=1;host_options.menu_pointer=2;host_options.hd_models=0;SDL_strlcpy(host_options.hd_model_directory,"/mnt/usb0/parasite-eve-data/mods/characters/duck-models",sizeof host_options.hd_model_directory);
    host_options.sprite_filtering=0;host_options.movie_cleanup=0;host_options.gameplay_fill=1;host_options.fsr1=0;host_options.fsr1_sharpness=1;host_options.model_fill_lighting=0;host_options.battle_debris_3d=0;host_options.movie_blur=1;host_options.movie_presentation=0; /* New setting absent: Stretch16:9; legacy blur flag cannot override it. */
#endif
#ifdef PE_PS5
    host_options.hd_backgrounds = 0; /* Original until explicitly selected. */
    host_options.hd_title_directory[0]=0;
    host_options.hd_field_materials=0;
    host_options.hd_field_directory[0]=0;
#else
    host_options.hd_backgrounds = 1;
#endif
    host_options.volume = 100;
    host_options.speed_factor = 2;
    host_options.speed_toggle = 0;
    host_options.skip_intro = 0;
    host_options.pause_unfocused = 1;
    host_options.analog_run_threshold = 85;
    host_options.screenshot_auto_upload = 1;
    host_options.screenshot_upload_url[0] = '\0';
    Boot_InitHostBindings();
#ifdef PE_PS5
    /* Public ScePad mapping exposes touchpad; there is no physical Back. */
    Psyz_SetGamepadBinding_SDL3(8, SDL_GAMEPAD_BUTTON_TOUCHPAD);
#endif
    for (unsigned i = 0; i < 16; ++i) {
        host_options.keys[i] = Psyz_GetKeyboardBinding_SDL3(i);
        host_options.buttons[i] = Psyz_GetGamepadBinding_SDL3(i);
    }
    host_options.keys[HOST_SPEED_BINDING] = HOST_UNBOUND_KEY;
    host_options.buttons[HOST_SPEED_BINDING] = HOST_UNBOUND_BUTTON;
    host_options.keys[HOST_SCREENSHOT_BINDING] = HOST_UNBOUND_KEY;
    host_options.buttons[HOST_SCREENSHOT_BINDING] = HOST_UNBOUND_BUTTON;
    /* Settings, its held second button and Mods start unbound, like Speed and Screenshot: players
     * pick pad combos in Escape > Controls. Esc and F1 stay on the keyboard. */
    for (unsigned i = HOST_SETTINGS_BINDING; i <= HOST_MODS_BINDING; ++i) {
        host_options.keys[i] = HOST_UNBOUND_KEY;
        host_options.buttons[i] = HOST_UNBOUND_BUTTON;
    }
#ifdef __ANDROID__
    /* Reach Settings without touching the display when a controller is attached.
     * Use the existing remappable chord; saved bindings still load afterward. */
    host_options.buttons[HOST_SETTINGS_BINDING] = SDL_GAMEPAD_BUTTON_LEFT_STICK;
    host_options.buttons[HOST_SETTINGS2_BINDING] = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
#endif
    #ifdef PE_PS5_GPU_NATIVE
    /* Fresh Modern baseline. Saved individual choices load afterward. */
    host_options.scale=8;host_options.antialiasing=1;host_options.dynamic_lighting=1;host_options.effect_geometry_correction=1;host_options.movie_cleanup=2;host_options.fsr1=1;host_options.fsr1_sharpness=0;host_options.model_fill_lighting=2;host_options.model_filtering=1;host_options.hd_backgrounds=1;host_options.hd_models=1;
    host_options.dialogue_text=1;host_options.triangle_menu_font=1;host_options.battle_debris_3d=0;host_options.particle_lighting=1;
    host_options.dither=1;host_options.movie_presentation=1;
    #endif
    if (!enabled) {
#ifdef PE_PS5_GPU_NATIVE
        Host_VisualLoaded();
#endif
        return;
    }

#ifdef PE_PS5
    char path[4096];
    if (Host_DataPath(path, sizeof(path), "parasite-eve.toml") &&
        strcmp(path, host_options.user_file)) Host_LoadOptions(path);
    Host_LoadOptions(host_options.user_file);
#else
    const char *base = SDL_GetBasePath();
    char path[4096];
    if (base) {
        snprintf(path, sizeof(path), "%sparasite-eve.toml", base);
        Host_LoadOptions(path);
#ifdef __APPLE__
        /* SDL returns Contents/Resources for a bundled macOS executable. */
        if (strstr(base, ".app/Contents/Resources/")) {
            snprintf(path, sizeof(path), "%s../../../parasite-eve.toml", base);
            Host_LoadOptions(path);
        }
#endif
    }

    /* Development/portable launches may keep the file in the working directory. */
    if (!base || strcmp(base, "./")) {
        Host_LoadOptions("parasite-eve.toml");
    }

    const char *override = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PE_CONFIG_HOME");
    if (override && *override) {
        SDL_CreateDirectory(override);
        snprintf(host_options.user_file, sizeof(host_options.user_file), "%s/parasite-eve.toml", override);
    } else {
#if defined(__linux__) && !defined(__ANDROID__)
        const char *root = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "XDG_CONFIG_HOME");
        if (root && *root) {
            snprintf(path, sizeof(path), "%s/parasite-eve", root);
        } else {
            root = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "HOME");
            if (root) {
                snprintf(path, sizeof(path), "%s/.config/parasite-eve", root);
            }
        }
        if (root) {
            SDL_CreateDirectory(path);
            snprintf(host_options.user_file, sizeof(host_options.user_file), "%s/parasite-eve.toml", path);
        }
#else
        char *pref = SDL_GetPrefPath("", "Parasite Eve");
        if (pref) {
            snprintf(host_options.user_file, sizeof(host_options.user_file), "%sparasite-eve.toml", pref);
            SDL_free(pref);
        }
#endif
    }

    if (*host_options.user_file) {
        Host_LoadOptions(host_options.user_file);
    }
    if (*host_options.user_file && !Host_InstallCardPaths(base)) {
        fprintf(stderr, "Cannot prepare user memory cards; legacy cards remain in use.\n");
    }
#endif
#ifdef PE_PS5_GPU_NATIVE
    Host_VisualLoaded();
#endif
}

/* Selection ownership is host_options; the renderer may still bound a genuine
 * wide view to available room artwork. Report these as different states. */
static void Host_TraceAspectSelection(const char *phase, int force) {
#if defined(PE_PS5_GPU_NATIVE)
    static int last_aspect=-1, last_wide=-1;
    int requested=host_options.widescreen ? PSYZ_ASPECT_DISPLAY : host_options.aspect;
    int effective_aspect=Psyz_VideoGetAspectMode();
    int effective_wide=Psyz_VideoGetWidescreen();
    if (force || requested!=last_aspect || host_options.widescreen!=last_wide ||
        requested!=effective_aspect || !!host_options.widescreen!=!!effective_wide) {
        SDL_Log("[GPU aspect selection] phase=%s requested_aspect=%d requested_wide=%d committed=%d runtime_aspect=%d runtime_wide=%d viewport=next_prepared_present",
            phase,requested,host_options.widescreen,
            requested==effective_aspect && !!host_options.widescreen==!!effective_wide,
            effective_aspect,effective_wide);
        Psyz_GpuTraceAspectOnce(phase);
        last_aspect=requested;last_wide=host_options.widescreen;
    }
#else
    (void)phase; (void)force;
#endif
}

/* Auto is psyz's own choice (driver VSync on ~60 Hz displays, its frame
 * limiter otherwise) and is never requested, so the default leaves the
 * renderer exactly as it starts. Headless and offscreen runs select
 * limitless pacing themselves; a saved preference never overrides that. */
static void Host_ApplyVsync(SDL_Window *window) {
#if defined(PE_PS5)
    (void)window;
#else
    static const PsyzVsyncMode modes[] = {PSYZ_VSYNC_AUTO, PSYZ_VSYNC_ON, PSYZ_VSYNC_OFF};
    static int applied = HOST_VSYNC_AUTO;
    int wanted = ClampIndex(host_options.vsync, COUNT_OF(modes));
    if (!window || wanted == applied || Psyz_VideoGetVsyncMode() == PSYZ_VSYNC_LIMITLESS) {
        return;
    }
    if (Psyz_VideoSetVsyncMode(modes[wanted]) == 0) {
        applied = wanted;
    }
#endif
}

#ifdef PE_MODS
/* The model previews (Bestiary, Wardrobe) follow the renderer's picture detail. */
static void Host_UpdatePreviewGraphics(SDL_Window *window) {
    PePreviewGraphicsState pg;
    memset(&pg, 0, sizeof pg);
    pg.requested_scale = (uint32_t)(host_options.scale > 0 ? host_options.scale : 1);
    pg.effective_scale = window ? (uint32_t)Psyz_VideoGetInternalResolution() : pg.requested_scale;
    if (host_options.model_filtering) pg.model_flags |= PE_PREVIEW_GFX_FILTERING;
    if (host_options.antialiasing) pg.model_flags |= PE_PREVIEW_GFX_ANTIALIASING;
    if (host_options.geometry_correction) pg.model_flags |= PE_PREVIEW_GFX_GEOM_CORRECT;
    if (host_options.dynamic_lighting) pg.model_flags |= PE_PREVIEW_GFX_DYNAMIC_LIGHT;
#ifdef PE_PS5_GPU_NATIVE
    if (host_options.hd_models) pg.model_flags |= PE_PREVIEW_GFX_HD_TEXTURES;
#endif
    if (host_options.scale <= 1 && !host_options.model_filtering &&
        !host_options.antialiasing && !host_options.geometry_correction &&
        !host_options.dynamic_lighting) {
        pg.model_flags |= PE_PREVIEW_GFX_CLASSIC;
    }
    pg.supported_features = PE_PREVIEW_CAP_CPU_FALLBACK | PE_PREVIEW_CAP_CUTOUT_FILTER;
    pe_preview_graphics_update(&pg);
}
#endif

static void Host_ApplyOptions(SDL_Window *window) {
#ifdef PE_PS5_GPU_NATIVE
    Psyz_VideoSetShutdownCallback(Host_NativeApplicationShutdown);
    Host_VisualSafety();
#endif
#ifdef PE_PS5_GPU_NATIVE
    /* Native PS5 output owns the entire television; not a gameplay aspect toggle. */
    host_options.fullscreen = 1;
#endif
#if defined(PE_PS5) && !defined(PE_PS5_GPU_NATIVE)
    if(Psyz_CpuGeometryConfigure(host_options.scale)<0)host_options.scale=1;
    host_options.geometry_correction = 0;
    host_options.antialiasing = 0;
    host_options.model_filtering = 0;
    host_options.fullscreen = 0;
#endif
    g_FieldAnalogRunThreshold = host_options.analog_run_threshold;
#if defined(PE_MODS) && !defined(PE_PS5_GPU_NATIVE)
    pe_mod_panel_set_open_binding(host_options.keys[HOST_MODS_BINDING], host_options.buttons[HOST_MODS_BINDING]);
#endif
#if defined(PE_PS5) && !defined(PE_PS5_GPU_NATIVE)
    Psyz_VideoSetInternalResolution(1); /* GPU-only resolution stays native. */
#else
    Psyz_VideoSetInternalResolution(host_options.scale);
#endif
    Psyz_VideoSetAspectMode(host_options.widescreen ? PSYZ_ASPECT_DISPLAY : (PsyzAspectMode)host_options.aspect);
    Psyz_VideoSetDitheringMode((PsyzDitherMode)host_options.dither);
    Psyz_GpuSetFrameInterpolation(host_options.frame_interpolation);
    Psyz_VideoSetGeometryCorrection(host_options.geometry_correction != 0);
    Psyz_VideoSetAntialiasing(host_options.antialiasing != 0);
    Psyz_VideoSetModelFiltering(host_options.model_filtering != 0);
    Psyz_VideoSetDynamicLighting(host_options.dynamic_lighting != 0);
    Psyz_VideoSetEffectGeometryCorrection(host_options.effect_geometry_correction != 0);
    /* An allocation failure keeps the last working renderer configuration.
     * Before window creation the getters do not yet reflect pending options. */
    if (window) {
#ifndef PE_PS5_GPU_NATIVE
        host_options.scale = Psyz_VideoGetInternalResolution();
        host_options.antialiasing = Psyz_VideoGetAntialiasing();
        host_options.geometry_correction = Psyz_VideoGetGeometryCorrection();
        host_options.model_filtering = Psyz_VideoGetModelFiltering();
#endif
        host_options.dynamic_lighting = Psyz_VideoGetDynamicLighting();
        host_options.effect_geometry_correction = Psyz_VideoGetEffectGeometryCorrection();
    }
#ifdef PE_MODS
    Host_UpdatePreviewGraphics(window);
#endif
    Psyz_VideoSetWidescreen(host_options.widescreen != 0);
    Host_ApplyVsync(window);
#ifdef PE_PS5_GPU_NATIVE
    static int appliedBackgrounds=-1;
    if(appliedBackgrounds!=host_options.hd_backgrounds){Host_HdApply();appliedBackgrounds=host_options.hd_backgrounds;}
    if(Psyz_GpuSetHdModels(host_options.hd_models,host_options.hd_model_directory)<0){host_options.hd_models=0;Psyz_GpuSetHdModels(0,NULL);SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"HD player texture root rejected; original models retained");}
    Psyz_VideoSetFsr1(host_options.fsr1,host_options.fsr1_sharpness);
    Psyz_VideoSetSpriteFiltering(host_options.sprite_filtering);
    if(window)host_options.sprite_filtering=Psyz_VideoGetSpriteFiltering();
    Psyz_VideoSetMovieCleanup(host_options.movie_cleanup);
    Psyz_VideoSetGameplayFill(host_options.gameplay_fill);
    Psyz_VideoSetMoviePresentation(host_options.movie_presentation);
    Psyz_VideoSetMovieBlur(host_options.movie_presentation==1);
    FieldFx_SetParticleAugment(host_options.battle_debris_3d);
    FieldFx_SetParticleLighting(host_options.particle_lighting);
    PeDialogue_SetEnabled(host_options.dialogue_text);
    PeMenuFont_SetEnabled(host_options.triangle_menu_font);
    static int lastTriangleFont=-1;if(lastTriangleFont!=host_options.triangle_menu_font){SDL_Log("[Triangle menu font] requested=%d configured=%d prepared=%d policy=canonical-font-alpha/original-vertex-tint; original-FT4-CLUT-preserved; pixels=unobserved",host_options.triangle_menu_font,PeMenuFont_GetEnabled(),PeMenuFont_GetEffective());lastTriangleFont=host_options.triangle_menu_font;}
    static int lastDialogue=-1;if(lastDialogue!=host_options.dialogue_text){SDL_Log("[Dialogue font] requested=%d configured=%d prepared=%d scope=supported Latin dialogue; pixels=unobserved",host_options.dialogue_text,PeDialogue_GetEnabled(),PeDialogue_GetEffective());lastDialogue=host_options.dialogue_text;}
    static int lastParticleLights=-1;if(lastParticleLights!=host_options.particle_lighting){SDL_Log("[Particle lights] requested=%d configured=%d extra_geometry=%d eligible=%d scope=source-known sparks/flame on actors; pixels=unobserved",host_options.particle_lighting,FieldFx_GetParticleLighting(),FieldFx_GetParticleAugment(),FieldFx_GetParticleLighting()&&FieldFx_GetParticleAugment()!=0);lastParticleLights=host_options.particle_lighting;}
    PeShadow_SetStyle(host_options.player_shadow);host_options.player_shadow=PeShadow_GetStyle();
    static int lastShadowStyle=-1;if(lastShadowStyle!=host_options.player_shadow){SDL_Log("[Player shadow] configured=%d 0Original-1ProjectedMesh scope=player/known-horizontal-floor fixed-light fallback=original pixels=unobserved",host_options.player_shadow);lastShadowStyle=host_options.player_shadow;}
    Render_SetModelFillLighting(host_options.model_fill_lighting);
    static int lastModelFill=-1;
    if(lastModelFill!=host_options.model_fill_lighting){
        SDL_Log("[Model fill] requested=%d scope=lit models/props; colour only; original GTE lighting retained; rendered=unobserved",host_options.model_fill_lighting);
        lastModelFill=host_options.model_fill_lighting;
    }
#endif
    Host_TraceAspectSelection("apply", 0);
    Psyz_AudioSetOutputVolume(host_options.volume);
    for (unsigned i = 0; i < 16; ++i) {
        Psyz_SetKeyboardBinding_SDL3(i, (SDL_Scancode)host_options.keys[i]);
        Psyz_SetGamepadBinding_SDL3(i, host_options.buttons[i]);
    }
    if (window) {
        Psyz_SetFullscreen_SDL3(host_options.fullscreen != 0);
    }
}

typedef struct {
    SDL_AtomicInt done;
    char *paths[2];
    int failed;
} HostDiscDialog;

static void SDLCALL Host_DiscChosen(void *userdata, const char *const *files, int filter) {
    HostDiscDialog *dialog = userdata;
    (void)filter;
    if (!files) {
        dialog->failed = 1;
    } else {
        for (unsigned i = 0; files[i]; ++i) {
            if (i >= 2) {
                dialog->failed = 1;
                break;
            }
            if (strlen(files[i]) >= sizeof(host_options.discs[i])) {
                dialog->failed = 1;
                break;
            }
            dialog->paths[i] = SDL_strdup(files[i]);
            if (!dialog->paths[i]) {
                dialog->failed = 1;
            }
        }
    }
    SDL_SetAtomicInt(&dialog->done, 1);
}

static int Host_ChooseDiscs(const char **paths) {
#ifdef PE_PS5
    (void)paths;
    fprintf(stderr, "Configure disc paths in parasite-eve.toml or pass --disc/--disc2.\n");
    return -1;
#endif
    static const SDL_DialogFileFilter filters[] = {
        {"Parasite Eve - select both Disc 1 and Disc 2 CUE or CHD images", "cue;bin;chd"}
    };
    HostDiscDialog dialog = {0};
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        return -1;
    }
    SDL_ShowOpenFileDialog(Host_DiscChosen, &dialog, NULL, filters, 1, NULL, true);
    while (!SDL_GetAtomicInt(&dialog.done)) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }

    int result = dialog.failed ? -1 : dialog.paths[0] ? 1 : 0;
    if (result == 1) {
        for (unsigned i = 0; i < 2; ++i) {
#ifdef PE_PS5
            snprintf(
                host_options.discs[i],
                sizeof(host_options.discs[i]),
                "%s",
                dialog.paths[i] ? dialog.paths[i] : ""
            );
#else
            Host_FormatDiscForSave(
                host_options.discs[i],
                sizeof(host_options.discs[i]),
                dialog.paths[i] ? dialog.paths[i] : ""
            );
#endif
            paths[i] = *host_options.discs[i] ? host_options.discs[i] : NULL;
        }
    }
    for (unsigned i = 0; i < 2; ++i) {
        SDL_free(dialog.paths[i]);
    }
    return result;
}

/* Main owns the two streams; adding an absent volume never replaces one that
 * the original asynchronous archive reader might still be using. */
static PeDisc *host_images;
#ifdef PE_PS5_GPU_NATIVE
static int host_shutdown_complete;
static void Host_NativeApplicationShutdown(void){
    if(host_shutdown_complete)return;host_shutdown_complete=1;
    SDL_Log("[Native quit] stage=game-cleanup-begin");
    pe_mod_panel_set_native_close(NULL);s_overlayState.open=0;
    Host_HdStop();
    if(g_BootDisplayPlaybackActive)BootDisplay_WaitForCdAndRestoreCallbacks();
#ifdef PE_MODS
    pe_mods_shutdown_now();
#endif
    Psyz_AudioDestroy();CdRom_BindImage(NULL,NULL);
    g_CdImageVolumes[0]=g_CdImageVolumes[1]=NULL;g_CdImageRequest=NULL;
    g_BootMovieSkipConfirm=NULL;g_BootSceneStarted=NULL;
    if(host_images){pe_disc_close(&host_images[0]);pe_disc_close(&host_images[1]);host_images=NULL;}
    free(g_BootHostHealthEvents);g_BootHostHealthEvents=NULL;g_BootHostHealthEventCount=g_BootHostHealthApplied=0;
    free(g_BootHostPadEvents);g_BootHostPadEvents=NULL;g_BootHostPadEventCount=0;
    SDL_Log("[Native quit] stage=game-cleanup-end");
}
#endif

static int Host_SelectImage(unsigned identity, char *path, size_t size) {
#ifdef __ANDROID__
    /* A CUE needs access to its sibling BIN, not an isolated content:// URI.
     * Reuse the app's private folder importer while the existing caller keeps
     * the original game clock and audio paused. Return a normal local path. */
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject activity = SDL_GetAndroidActivity();
    if (!env || !activity) return -1;
    jclass type = (*env)->GetObjectClass(env, activity);
    jmethodID request = type ? (*env)->GetMethodID(env, type, "requestDiscImage", "(I)V") : NULL;
    jmethodID poll = request ? (*env)->GetMethodID(env, type, "pollDiscImage", "()[B") : NULL;
    int result = -1;
    if (!poll || (*env)->ExceptionCheck(env)) goto android_done;
    (*env)->CallVoidMethod(env, activity, request, (jint)identity);
    while (!(*env)->ExceptionCheck(env)) {
        jbyteArray selected = (*env)->CallObjectMethod(env, activity, poll);
        if ((*env)->ExceptionCheck(env)) break;
        if (selected) {
            jsize length = (*env)->GetArrayLength(env, selected);
            if (length == 0) result = 0;
            else if ((size_t)length < size) {
                (*env)->GetByteArrayRegion(env, selected, 0, length, (jbyte *)path);
                if (!(*env)->ExceptionCheck(env)) { path[length] = 0; result = 1; }
            }
            (*env)->DeleteLocalRef(env, selected);
            break;
        }
        /* Keep an initialized Android window's pause/resume handshake alive;
         * a diagnostic request can also precede SDL events initialization. */
        if (SDL_WasInit(SDL_INIT_EVENTS)) SDL_PumpEvents();
        SDL_Delay(10);
    }
android_done:
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (type) (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, activity);
    return result;
#else
#ifdef PE_PS5
    (void)identity; (void)path; (void)size;
    fprintf(stderr, "Disc image missing; configure both disc paths before startup.\n");
    return -1;
#endif
    static const SDL_DialogFileFilter filters[] = {
        {"Parasite Eve USA CUE/BIN or CHD image", "cue;bin;chd"}
    };
    HostDiscDialog dialog = {0};
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        return -1;
    }
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) {
        return -1;
    }

    char title[100];
    snprintf(title, sizeof(title), "Parasite Eve - select Disc %u", identity);
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, (void *)filters);
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 1);
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title);
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, Psyz_GetWindow_SDL3());
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, Host_DiscChosen, &dialog, props);
    while (!SDL_GetAtomicInt(&dialog.done)) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    SDL_DestroyProperties(props);

    int result = dialog.failed ? -1 : dialog.paths[0] ? 1 : 0;
    if (result == 1) {
        if (strlen(dialog.paths[0]) >= size) {
            result = -1;
        } else {
            snprintf(path, size, "%s", dialog.paths[0]);
        }
    }
    SDL_free(dialog.paths[0]);
    SDL_free(dialog.paths[1]);
    return result;
#endif
}

static int Host_InstallImage(unsigned identity, const char *path) {
    if (identity < 1 || identity > 2 || !host_images || g_CdImageVolumes[identity - 1]) {
        return 0;
    }
    unsigned slot = host_images[0].stream ? 1 : 0;
    if (host_images[slot].stream) {
        return 0;
    }

    PeDisc *image = &host_images[slot];
    unsigned found = 0;
    if (!Host_OpenDisc(image, path)) {
        return 0;
    }

    /* Inspection deliberately leaves the bound image and original tables alone. */
    unsigned region = 0, other_region = 0, other_identity = 0;
    PeDisc *other = g_CdImageVolumes[2 - identity];
    if (Asset_ValidatePeImageRegion(image, &found, &region) || found != identity ||
        /* Disc 1 and Disc 2 must come from the same release (USA or Japanese). */
        (other && (Asset_ValidatePeImageRegion(other, &other_identity, &other_region) ||
                   other_region != region))) {
        pe_disc_close(image);
        return 0;
    }

    g_CdImageVolumes[identity - 1] = image;
#ifdef PE_PS5
    snprintf(host_options.discs[identity - 1], sizeof(host_options.discs[identity - 1]), "%s", path);
#else
    Host_FormatDiscForSave(host_options.discs[identity - 1], sizeof(host_options.discs[identity - 1]), path);
#endif
    Host_SaveOptions();
    return 1;
}

static int Host_AddImage(unsigned identity, int required) {
    if (identity < 1 || identity > 2 || !host_images) {
        return 0;
    }
    if (g_CdImageVolumes[identity - 1]) {
        return 1;
    }
#ifdef PE_PS5
    (void)required;
    fprintf(stderr, "Disc %u is unavailable; configure both disc images before console startup.\n", identity);
    return 0;
#endif

    Psyz_PauseHostClock_SDL3(true);
    int paused = Psyz_AudioIsPaused();
    Psyz_AudioPause();
    int result = 0;

    char title[80];
    char message[300];
    char path[4096];
    snprintf(title, sizeof(title), "Parasite Eve - Disc %u required", identity);
    snprintf(
        message,
        sizeof(message),
        "Select the Parasite Eve Disc %u CUE or BIN image (USA or Japanese, the same release as the other disc). The current image will remain mounted.",
        identity
    );
    if (required) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, message, Psyz_GetWindow_SDL3());
    }

    for (;;) {
        int selected = Host_SelectImage(identity, path, sizeof(path));
        if (selected > 0 && Host_InstallImage(identity, path)) {
            result = 1;
            break;
        }
        if (selected > 0) {
            snprintf(
                message,
                sizeof(message),
                "This is not a valid Parasite Eve Disc %u image, or it is from the other release (USA or Japanese) than the other disc. Please select Disc %u.",
                identity,
                identity
            );
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, message, Psyz_GetWindow_SDL3());
            continue;
        }
        if (!required) {
            break;
        }
        snprintf(
            message,
            sizeof(message),
            "Parasite Eve Disc %u is needed to continue. Choose its image, or quit the game. Unsaved progress is lost if you quit.",
            identity
        );
        SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose image"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit game"}
        };
        SDL_MessageBoxData box = {
            .flags = SDL_MESSAGEBOX_WARNING,
            .window = Psyz_GetWindow_SDL3(),
            .title = title,
            .message = message,
            .numbuttons = 2,
            .buttons = buttons
        };
        int choice = 0;
        if (!SDL_ShowMessageBox(&box, &choice) || choice != 1) {
            break;
        }
    }

    SDL_ResetKeyboard();
    Psyz_PauseHostClock_SDL3(false);
    if (!paused) {
        Psyz_AudioUnpause();
    }
    return result;
}

static int Host_RequestImage(unsigned identity) {
    return Host_AddImage(identity, 1);
}

/* Presents s_overlaySurface centred at layout, uploading it first when it was just painted. */
static void Host_PresentOverlaySurface(SDL_Renderer *renderer, SDL_Window *window, OverlayLayout layout,
                                       int painted, SDL_Texture **texture, int *texW, int *texH) {
    if (painted) {
        if (*texture == NULL || *texW != layout.w || *texH != layout.h) {
            if (*texture != NULL) {
                SDL_DestroyTexture(*texture);
            }
            *texture = SDL_CreateTexture(
                renderer,
                SDL_PIXELFORMAT_RGBA32,
                SDL_TEXTUREACCESS_STREAMING,
                layout.w,
                layout.h
            );
            *texW = layout.w;
            *texH = layout.h;
            if (*texture != NULL) {
                SDL_SetTextureBlendMode(*texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
            }
        }
        if (*texture != NULL) {
            SDL_UpdateTexture(*texture, NULL, s_overlaySurface.pixels, layout.w * 4);
        }
    }
    SDL_SetRenderDrawColor(renderer, 12, 14, 18, 255);
    SDL_RenderClear(renderer);
    if (*texture != NULL) {
        SDL_FRect dst = {
            (float)layout.x, (float)layout.y, (float)layout.w, (float)layout.h
        };
        SDL_RenderTexture(renderer, *texture, NULL, &dst);
    }
    SDL_RenderPresent(renderer);
#ifdef PE_PS5
    SDL_UpdateWindowSurface(window);
#else
    (void)window;
#endif
}

static void Host_OverlayRenderFallback(
    SDL_Renderer *renderer,
    SDL_Window *window,
    HostOverlayState *state,
    SDL_Texture **texture,
    int *texW,
    int *texH
) {
    int w = 0, h = 0, painted = 0;
    OverlayLayout layout;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0) {
        w = 640;
    }
    if (h <= 0) {
        h = 600;
    }
    OverlayComputeStateLayout(state, w, h, &layout);
    s_overlayLayout = layout;
    if (OverlayFontReady() && OverlaySurfaceResize(&s_overlaySurface, layout.w, layout.h)) {
#if HOST_CARD_IMPORT_UI
        if (state->import) OverlayPaintImport(&s_overlaySurface, state, &layout); else
#endif
        if (state->prompt) {
            OverlayPaintPrompt(&s_overlaySurface, state, &layout);
        } else if (state->screenshot) {
            OverlayPaintScreenshot(&s_overlaySurface, state, &layout);
        } else {
            OverlayPaint(&s_overlaySurface, state, &layout);
        }
        painted = 1;
    }
    Host_PresentOverlaySurface(renderer, window, layout, painted, texture, texW, texH);
}

static void Host_SwitchSettingsPage(HostOverlayState *state, int nextPage) {
    int normalized = (nextPage % OVERLAY_PAGE_COUNT + OVERLAY_PAGE_COUNT) % OVERLAY_PAGE_COUNT;
    if (state->page != normalized) {
#ifdef PE_PS5_GPU_NATIVE
        state->page_rows[state->page]=state->row;state->page_scrolls[state->page]=state->scroll;
        state->page=normalized;state->row=state->page_rows[normalized];state->scroll=state->page_scrolls[normalized];
        if(state->row>=Host_SettingsTotalRowCount(normalized))state->row=0;
        Host_EnsureControlsRowVisible(state);
#else
        state->page = normalized;state->row = 0;state->scroll = 0;state->bind_device=HOST_BIND_DEFAULT;
#endif
        state->capturing_binding = 0;
        state->status = NULL;
        state->dirty = 1;
    }
}

#ifdef PE_PS5_GPU_NATIVE
static int Host_SettingsBack(HostOverlayState *state){if(Host_RegistryBack(state))return 1;if(state->page==OVERLAY_PAGE_AUDIO){Host_SwitchSettingsPage(state,OVERLAY_PAGE_GRAPHICS);return 1;}return 0;}
#endif

#if HOST_CARD_IMPORT_UI
/* ---- Import saves (save import design, step 4): opening, the file picker, input ---- */
int Menu_IsMemCardDialogOpen(void);
int MemCard_IsOperationPending(void);
int MemCard_IsPortTransferState(int port);
extern const char *g_MemCardFilenameFormatPtr;

static char host_import_drop[4096];     /* a file dropped while the overlay was closed */
static struct { SDL_AtomicInt done; char *path; int open; } s_importPick;

/* The game reads and writes the cards only from its own Save and Load screens; an import waits
 * until neither is open and no transfer is under way. */
static int Host_CardsBusy(void) {
    return Menu_IsMemCardDialogOpen() || MemCard_IsOperationPending() ||
           MemCard_IsPortTransferState(0) || MemCard_IsPortTransferState(1);
}

static void SDLCALL Host_ImportChosen(void *userdata, const char *const *files, int filter) {
    (void)userdata; (void)filter;
    if (files && files[0]) s_importPick.path = SDL_strdup(files[0]);
    SDL_SetAtomicInt(&s_importPick.done, 1);
}

static void Host_ImportPick(SDL_Window *parent) {
    static const SDL_DialogFileFilter filters[] = {
        {"Memory cards and saves", "mcd;mcr;srm;gme;mcs;psx;mc;ps;bin;mem;vmc;sav"},
        {"All files", "*"},
    };
    if (s_importPick.open) return;
    s_importPick.open = 1;
    s_import.picking = 1;
    SDL_SetAtomicInt(&s_importPick.done, 0);
    SDL_ShowOpenFileDialog(Host_ImportChosen, NULL, parent, filters, 2, NULL, false);
}

/* ---- Export card and the import folder (save import design, step 6) ---- */
static struct { SDL_AtomicInt done; char *path; int open, card; char status[192]; } s_exportPick;
static char host_import_inbox[CARD_INBOX_NAME];     /* the import folder file the panel is on */

static const char *Host_ExportCardText(void) { return s_exportPick.card ? "Card 2" : "Card 1"; }

static void SDLCALL Host_ExportChosen(void *userdata, const char *const *files, int filter) {
    (void)userdata; (void)filter;
    if (files && files[0]) s_exportPick.path = SDL_strdup(files[0]);
    SDL_SetAtomicInt(&s_exportPick.done, 1);
}

static void Host_ExportPick(HostOverlayState *state, SDL_Window *parent) {
    static const SDL_DialogFileFilter filters[] = {{"Memory card", "mcd"}};
    char name[64];
    if (s_exportPick.open) return;
    if (Host_CardsBusy()) {
        state->status = "The game is using the memory cards. Close its Save or Load screen, then export.";
        state->dirty = 1;
        return;
    }
    snprintf(name, sizeof(name), "Parasite_Eve_Card%d.mcd", s_exportPick.card + 1);
    s_exportPick.open = 1;
    SDL_SetAtomicInt(&s_exportPick.done, 0);
    state->status = "Choose where to save the card in the window that opened.";
    state->dirty = 1;
    SDL_ShowSaveFileDialog(Host_ExportChosen, NULL, parent, filters, 1, name);
}

static int Host_ImportStore(CardStore *store, const CardProfile **profile);

static void Host_ExportPoll(HostOverlayState *state) {
    if (!s_exportPick.open || !SDL_GetAtomicInt(&s_exportPick.done)) return;
    char *path = s_exportPick.path;
    s_exportPick.path = NULL;
    s_exportPick.open = 0;
    state->status = NULL;
    if (path) {
        CardStore store;
        const CardProfile *profile;
        uint8_t *image = SDL_malloc(CARD_IMAGE_SIZE);
        int count = image && Host_ImportStore(&store, &profile) ? CardTransfer_ExportImage(&store, s_exportPick.card, image) : -1;
        const char *base = path;
        for (const char *p = path; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
        if (count < 0)
            snprintf(s_exportPick.status, sizeof(s_exportPick.status), "Card %d couldn't be read; nothing was written.", s_exportPick.card + 1);
        else if (!SDL_SaveFile(path, image, CARD_IMAGE_SIZE))
            snprintf(s_exportPick.status, sizeof(s_exportPick.status), "%s couldn't be written.", base);
        else
            snprintf(s_exportPick.status, sizeof(s_exportPick.status), "Card %d exported: %d save%s in %s. Each keeps its slot letter.",
                     s_exportPick.card + 1, count, count == 1 ? "" : "s", base);
        state->status = s_exportPick.status;
        SDL_free(image);
        SDL_free(path);
    }
    state->dirty = 1;
}

static void Host_Settings(SDL_Window *game);

#if !defined(__ANDROID__)
/* The import folder (memory-cards/import/): at the title screen, a file waiting there opens the
 * import screen, one file at a time, each at most once a launch. The import moves it to
 * import/imported/; Cancel leaves it for next time. Not on Android, whose app folders players
 * can't reach. */
static void Host_CardTitleScreen(void) {
    static Uint64 next_check;
    static char offered[CARD_INBOX_MAX][CARD_INBOX_NAME];
    static int offered_count;
    static char names[CARD_INBOX_MAX][CARD_INBOX_NAME];
    CardStore store;
    const CardProfile *profile;
    Uint64 now = SDL_GetTicks();
    if (now < next_check || s_overlayState.open || Host_CardsBusy()) return;
    next_check = now + 2000;
    if (!Host_ImportStore(&store, &profile)) return;
    int count = CardTransfer_InboxList(&store, names, CARD_INBOX_MAX);
    for (int i = 0; i < count; ++i) {
        int seen = 0;
        for (int j = 0; j < offered_count; ++j) seen |= !strcmp(offered[j], names[i]);
        if (seen) continue;
        if (offered_count < CARD_INBOX_MAX) SDL_strlcpy(offered[offered_count++], names[i], CARD_INBOX_NAME);
        char dir[4224];
        if (!CardTransfer_InboxDir(&store, dir, sizeof(dir))) return;
        snprintf(host_import_drop, sizeof(host_import_drop), "%s%s", dir, names[i]);
        Host_Settings(Psyz_GetWindow_SDL3());
        return;
    }
}
#endif

static int Host_ImportStore(CardStore *store, const CardProfile **profile) {
    char root[4096];
    if (!Host_FormatCardRoot(root, sizeof(root))) return 0;
    const char *format = g_MemCardFilenameFormatPtr;
    *profile = format && strlen(format) > 18 && !strncmp(format + 6, g_CardProfileJapan.prefix, 12)
                   ? &g_CardProfileJapan : &g_CardProfileUsa;
    return CardStore_Init(store, root);
}

/* Opens the panel on a file, with the picker when path is NULL, or on Save history. return_to is
 * the Discs row to go back to, or -1 to close the overlay. */
static void Host_ImportBegin(HostOverlayState *state, const char *path, int return_to, int history, SDL_Window *parent) {
    CardStore store;
    const CardProfile *profile;
    CardSession_Free(&s_import.session);
    if (!Host_ImportStore(&store, &profile)) {
        state->status = "The memory card folder couldn't be opened.";
        state->dirty = 1;
        return;
    }
    CardSession_Init(&s_import.session, &store, profile);
    const char *inbox = NULL;
    host_import_inbox[0] = '\0';
    if (!history && CardTransfer_InInbox(&store, path, &inbox)) SDL_strlcpy(host_import_inbox, inbox, sizeof(host_import_inbox));
    s_import.return_to = return_to;
    s_import.busy = Host_CardsBusy();
    state->import = 1;
    state->scroll = 0;
    state->status = NULL;
    if (history) {
        CardSession_OpenHistory(&s_import.session);
        state->row = 0;
        state->dirty = 1;
        return;
    }
    if (path && *path) CardSession_Open(&s_import.session, path);
    else Host_ImportPick(parent);
    /* Drop and confirm: Enter imports straight away. */
    state->row = ImportRowOfAction(s_import.session.phase == CARD_SESSION_CHOOSE ? IMPORT_ACT_IMPORT : IMPORT_ACT_ANOTHER);
    state->dirty = 1;
}

static void Host_ImportEnd(HostOverlayState *state) {
    if (s_import.picking) return;
    CardSession_Free(&s_import.session);
    state->import = 0;
    state->scroll = 0;
    state->status = NULL;
    if (s_import.return_to >= 0) {
        state->page = HOST_PAGE_IMAGES;
        state->row = s_import.return_to;
    } else {
        state->open = 0;
    }
    state->dirty = 1;
}

/* Each pass of the overlay loop: the picker's answer, and whether the game holds the cards. */
static void Host_ImportPoll(HostOverlayState *state) {
    if (s_importPick.open && SDL_GetAtomicInt(&s_importPick.done)) {
        char *path = s_importPick.path;
        s_importPick.path = NULL;
        s_importPick.open = 0;
        s_import.picking = 0;
        if (state->import && path) {
            host_import_inbox[0] = '\0';
            CardSession_Open(&s_import.session, path);
            state->scroll = 0;
            state->row = ImportRowOfAction(s_import.session.phase == CARD_SESSION_CHOOSE ? IMPORT_ACT_IMPORT : IMPORT_ACT_ANOTHER);
        } else if (state->import && s_import.session.phase == CARD_SESSION_EMPTY && !s_import.session.file[0]) {
            Host_ImportEnd(state);      /* the picker was cancelled before any file */
        }
        SDL_free(path);
        state->dirty = 1;
    }
    if (state->import) {
        int busy = Host_CardsBusy();
        if (busy != s_import.busy) { s_import.busy = busy; state->dirty = 1; }
    }
}

static void Host_ImportActivate(HostOverlayState *state, SDL_Window *parent) {
    CardSession *session = &s_import.session;
    if (session->phase == CARD_SESSION_HISTORY && state->row < session->rows) {
        s_import.busy = Host_CardsBusy();
        if (!s_import.busy && CardSession_HistoryActivate(session, state->row)) state->row = 0;
        if (state->row >= ImportRowCount()) state->row = ImportRowCount() - 1;
        state->scroll = 0;
        ImportScrollTo(state);
        state->dirty = 1;
        return;
    }
    if (state->row < session->rows) {
        CardSession_Toggle(session, state->row);
        state->dirty = 1;
        return;
    }
    switch (ImportActionAt(state->row)) {
    case IMPORT_ACT_DEST: CardSession_CycleDest(session, 1); break;
    case IMPORT_ACT_IMPORT:
        s_import.busy = Host_CardsBusy();
        if (s_import.busy || !session->plan.imports) break;
        if (CardSession_Import(session) == CARD_IMPORT_DONE && host_import_inbox[0]) {
            /* From the import folder: done with it, so it isn't offered again. */
            CardTransfer_InboxDone(&session->store, host_import_inbox);
            host_import_inbox[0] = '\0';
        }
        state->scroll = 0;
        state->row = ImportRowOfAction(IMPORT_ACT_DONE);
        break;
    case IMPORT_ACT_UNDO:
        CardSession_Undo(session);
        state->row = ImportRowOfAction(IMPORT_ACT_DONE);
        break;
    case IMPORT_ACT_ANOTHER: Host_ImportPick(parent); break;
    case IMPORT_ACT_CANCEL:
    case IMPORT_ACT_DONE: Host_ImportEnd(state); return;
    default: break;
    }
    state->dirty = 1;
}

static void Host_ImportMove(HostOverlayState *state, int step) {
    int count = ImportRowCount();
    if (!count) return;
    int row = state->row + step;
    if (row < 0) row = 0;
    if (row >= count) row = count - 1;
    if (row != state->row) {
        state->row = row;
        ImportScrollTo(state);
        if (s_import.session.phase == CARD_SESSION_HISTORY) s_import.session.message[0] = '\0';  /* back to the row's hint */
        state->dirty = 1;
    }
}

static void Host_ImportSide(HostOverlayState *state, int step) {
    if (ImportActionAt(state->row) == IMPORT_ACT_DEST) { CardSession_CycleDest(&s_import.session, step); state->dirty = 1; }
}

static int Host_ImportRowAt(SDL_Window *window, const HostOverlayState *state, float windowX, float windowY) {
    float density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
    if (density <= 0.0f) density = 1.0f;
    float scale = s_overlayLayout.scale > 0.0f ? s_overlayLayout.scale : 1.0f;
    return ImportRowAtDesign(state, (windowX * density - (float)s_overlayLayout.x) / scale,
                             (windowY * density - (float)s_overlayLayout.y) / scale);
}

static void Host_ProcessImportEvent(HostOverlayState *state, const SDL_Event *event, SDL_Window *window) {
    if (s_import.picking) return;       /* the system picker has the player's attention */
    int choosing = s_import.session.phase == CARD_SESSION_CHOOSE;
    if (event->type == SDL_EVENT_KEY_DOWN) {
        switch (event->key.scancode) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: Host_ImportMove(state, -1); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: Host_ImportMove(state, 1); break;
        case SDL_SCANCODE_PAGEUP: Host_ImportMove(state, -IMPORT_LIST_ROWS); break;
        case SDL_SCANCODE_PAGEDOWN: Host_ImportMove(state, IMPORT_LIST_ROWS); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: Host_ImportSide(state, -1); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: Host_ImportSide(state, 1); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
            if (!event->key.repeat) Host_ImportActivate(state, window);
            break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE:
            if (!event->key.repeat) Host_ImportEnd(state);
            break;
        default: break;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (event->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: Host_ImportMove(state, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: Host_ImportMove(state, 1); break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: Host_ImportMove(state, -IMPORT_LIST_ROWS); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: Host_ImportMove(state, IMPORT_LIST_ROWS); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: Host_ImportSide(state, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: Host_ImportSide(state, 1); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: Host_ImportActivate(state, window); break;
        case SDL_GAMEPAD_BUTTON_START:
            if (choosing) { state->row = ImportRowOfAction(IMPORT_ACT_IMPORT); Host_ImportActivate(state, window); }
            break;
        case SDL_GAMEPAD_BUTTON_EAST: Host_ImportEnd(state); break;
        default: break;
        }
    } else if (event->type == SDL_EVENT_MOUSE_MOTION) {
        int row = Host_ImportRowAt(window, state, event->motion.x, event->motion.y);
        if (row >= 0 && row != state->row) { state->row = row; state->dirty = 1; }
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if (event->button.button == SDL_BUTTON_RIGHT) { Host_ImportEnd(state); return; }
        if (event->button.button != SDL_BUTTON_LEFT) return;
        int row = Host_ImportRowAt(window, state, event->button.x, event->button.y);
        if (row >= 0) { state->row = row; Host_ImportActivate(state, window); }
    } else if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        state->scroll += event->wheel.y > 0 ? -1 : event->wheel.y < 0 ? 1 : 0;
        int keep = state->row;
        state->row = s_import.session.rows;     /* clamp the scroll without chasing the cursor */
        ImportScrollTo(state);
        state->row = keep;
        state->dirty = 1;
    }
}
#endif

static void Host_ApplySettingsAction(
    HostOverlayState *state,
    int action,
    int activate_only,
    SDL_Window *game
) {
    int pureCount = Host_SettingsPureRowCount(state->page);
    if (state->row >= pureCount) {
        if (activate_only) {
            if (state->row == pureCount
#ifdef PE_PS5_GPU_NATIVE
                ||state->row==pureCount+1
#endif
            ) {
#ifdef PE_PS5_GPU_NATIVE
                if(state->row==pureCount+1&&Host_SettingsBack(state))return;
#endif
                state->open = 0;
            } else {
                state->quit = 1;
                state->open = 0;
            }
        }
        return;
    }

#ifdef PE_PS5_GPU_NATIVE
    if(state->page==HOST_PAGE_GRAPHICS&&state->row==1){if(activate_only)Host_SwitchSettingsPage(state,OVERLAY_PAGE_AUDIO);return;}
    if(state->page==HOST_PAGE_MODS||state->page==HOST_PAGE_CHEATS||state->page==HOST_PAGE_STATES||(state->page==HOST_PAGE_IMAGES&&state->row>=3)){
        state->status=NULL;
        if(Host_ModernAction(state->page,state->row,action,activate_only))state->open=0;
        state->dirty=1;return;
    }
#endif
    int declCount = 0;
    const OverlaySetting *settings = OverlayPageSettings(state->page, &declCount);
    if (settings != NULL && state->row >= 0 && state->row < declCount) {
        const OverlaySetting *setting = &settings[state->row];
#ifdef PE_PS5_GPU_NATIVE
        if((setting->set==SetFsrStatus||setting->set==SetDialogueStatus||setting->set==SetTriangleFontStatus))return;
#endif
        int index = setting->get(); /* User intent is relative to the currently displayed value. */
        if (state->page == OVERLAY_PAGE_AUDIO
#ifndef PE_PS5_GPU_NATIVE
            
#else
            &&0
#endif
        ) {
            index = ClampIndex(index + action, setting->count);
        } else {
            index = (index + action + setting->count) % setting->count;
        }
        #ifdef PE_PS5_GPU_NATIVE
        /* Restore other Modern choices, then apply only this explicitly edited field. */
        if(state->page==OVERLAY_PAGE_AUDIO&&setting->set!=SetShowFps&&!host_presentation)SetPresentation(1);
        #endif
        setting->set(index);
#ifdef PE_PS5
        SDL_Log("[V2 DIRECT DISPLAY toggle] %s requested=%s stored_index=%d",setting->label,setting->names[index],setting->get());
#endif
    } else if (state->page == HOST_PAGE_MODS) {
#ifdef PE_PS5_GPU_NATIVE
#ifdef PE_MODS
        if(state->row==4){
            if(activate_only){host_open_assists=1;state->open=0;}
            return;
        }
#endif
        if(state->row==5){
            host_options.battle_debris_3d=(host_options.battle_debris_3d+action+3)%3;
            FieldFx_SetParticleAugment(host_options.battle_debris_3d);
            SDL_Log("[3D falling debris] requested=%d scope=FallingSprite+BurstOrb-debris2-3-render-only 0Original1Hybrid2Geometry-only-original-on-failure",host_options.battle_debris_3d);
            state->status=NULL;state->dirty=1;return;
        }
        if(state->row==3){
            host_options.movie_presentation=host_options.movie_presentation==0?1:0;
            host_options.movie_blur=host_options.movie_presentation==1;
            Psyz_VideoSetMoviePresentation(host_options.movie_presentation);
            Psyz_VideoSetMovieBlur(host_options.movie_blur);
            SDL_Log("[Movie presentation] mode=%d 0Stretch16:9-1Aspect+blur-2Originalbars scope=RGB24",host_options.movie_presentation);
            state->status=NULL;state->dirty=1;return;
        }
#endif
#if defined(PE_MODS) && !defined(PE_PS5)
        if(state->row==3){
            if(activate_only){host_open_mods=1;state->open=0;}
            return;
        }
#endif
#ifdef PE_PS5
        if(activate_only || state->row<=1)Host_HdAction(state->row);
#else
        if(activate_only || state->row==0)Host_HdAction(state->row);
#endif
        state->status=Host_HdStatus();state->dirty=1;return;
    } else if (state->page == HOST_PAGE_IMAGES) {
#if HOST_CARD_IMPORT_UI
        if (!activate_only && state->row == 5) {
            s_exportPick.card = !s_exportPick.card;
            state->status = NULL;
            state->dirty = 1;
            return;
        }
#endif
        if (!activate_only) {
            return;
        }
#ifndef PE_PS5
        if (state->row == 2) {
#ifndef __ANDROID__
            host_relaunch_setup = 1;
#endif
            state->quit = 1;
            state->open = 0;
            return;
        }
#endif
#if HOST_CARD_IMPORT_UI
        if (state->row == 5) {
            Host_ExportPick(state, game);
            return;
        }
        if (state->row == 3 || state->row == 4) {
            Host_ImportBegin(state, NULL, state->row, state->row == 4, game);
            return;
        }
#endif
        if (g_CdImageVolumes[state->row]) {
            state->status = "This image is already available.";
        } else {
            state->status = Host_AddImage((unsigned)state->row + 1, 0)
                                ? "Image added and remembered."
                                : "No image added.";
        }
    } else if (state->page == HOST_PAGE_CONTROLS && state->row == HOST_ANALOG_RUN_ROW) {
        int threshold = (int)host_options.analog_run_threshold + action * 5;
        if (threshold < 0) threshold = 0;
        if (threshold > 100) threshold = 100;
        host_options.analog_run_threshold = (unsigned)threshold;
    } else if (state->page == HOST_PAGE_CONTROLS && state->row == HOST_SPEED_MODE_ROW) {
        host_options.speed_toggle = !host_options.speed_toggle;
        Host_ResetSpeedHold();
    } else if (state->row == 0) {
        state->bind_device = (state->bind_device == HOST_BIND_CONTROLLER)
                                 ? HOST_BIND_KEYBOARD
                                 : HOST_BIND_CONTROLLER;
    } else if (state->row == HOST_SPEED_BINDING + 1 && !activate_only) {
        int factor = (int)host_options.speed_factor + action;
        if (factor < 2 || factor > PSYZ_SPEED_MAX) {
            return;
        }
        host_options.speed_factor = (unsigned)factor;
    } else if (activate_only) {
        state->capturing_binding = 1;
        state->status = NULL;
    } else {
        return;
    }
    state->dirty = 1;
    Host_ApplyOptions(game);
}

/* Optional bindings (Speed and Screenshot) can be left unbound. */
static void Host_ClearSpeedBinding(HostOverlayState *state) {
    if (state->page != HOST_PAGE_CONTROLS || state->row < 1) {
        return;
    }
    unsigned idx = (unsigned)(state->row - 1);
    if (!Host_IsOptionalBinding(idx)) {
        return;
    }
    if (state->bind_device == HOST_BIND_KEYBOARD) {
        host_options.keys[idx] = HOST_UNBOUND_KEY;
    } else {
        host_options.buttons[idx] = HOST_UNBOUND_BUTTON;
    }
    state->status = NULL;
    state->dirty = 1;
}

/* The headless control console uses the same actions as the actual menu. */
static void Host_ControlHd(int enabled,const char *directory) {
    host_hd.development=0;
    SDL_strlcpy(host_hd.active,directory,sizeof(host_hd.active));
    host_hd.enabled=enabled;
    Host_HdApply();
}

static void Host_ControlGraphics(int geometry, int antialiasing, int filtering) {
    const int values[3] = {geometry, antialiasing, filtering};
    int (*const getters[3])(void) = {GetGeometryCorrection, GetAntialiasing, GetModelFiltering};
    HostOverlayState state = {.open=1, .page=HOST_PAGE_GRAPHICS};
    SDL_Window *window=Psyz_GetWindow_SDL3();
    /* Native Graphics has additional rows: find the actual option identity. */
    for (int i=0;i<3;++i) {
        for(int row=0;row<COUNT_OF(kGraphics);++row) {
            if(kGraphics[row].get!=getters[i])continue;
            state.row=row;
            if(kGraphics[row].get()!=values[i])Host_ApplySettingsAction(&state,1,0,window);
            break;
        }
    }
}

static void Host_ProcessSettingsPointer(
    HostOverlayState *state,
    float windowX,
    float windowY,
    int click,
    SDL_Window *game,
    SDL_Window *fallbackWindow
) {
    SDL_Window *targetWin = fallbackWindow ? fallbackWindow : game;
    float density = targetWin ? SDL_GetWindowPixelDensity(targetWin) : 1.0f;
    if (density <= 0.0f) {
        density = 1.0f;
    }
    float scale = s_overlayLayout.scale > 0.0f ? s_overlayLayout.scale : 1.0f;
    float x = (windowX * density - (float)s_overlayLayout.x) / scale;
    float y = (windowY * density - (float)s_overlayLayout.y) / scale;

    for (int p = 0; p < OVERLAY_PAGE_COUNT; p++) {
        OverlayRect tab = OverlayTabRect(p);
        if (x >= tab.x && x < tab.x + tab.w && y >= tab.y && y < tab.y + tab.h) {
            if (click) {
                Host_SwitchSettingsPage(state, p);
            }
            return;
        }
    }

    int totalRows = Host_SettingsTotalRowCount(state->page);
    int hitRow = -1;
    for (int r = 0; r < totalRows; r++) {
        OverlayRect rect = OverlayRowRect(state, r);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
            hitRow = r;
            break;
        }
    }
    if (hitRow >= 0 && state->row != hitRow) {
        state->row = hitRow;
        state->dirty = 1;
    }
    if (!click) {
        return;
    }
    int designH = OverlayDesignHeight(Host_SettingsVisibleRowCount(state->page));
    if (x < 0.0f || x >= (float)OVERLAY_PANEL_W || y < 0.0f || y >= (float)designH) {
        state->open = 0;
        return;
    }
    if (state->page == HOST_PAGE_CONTROLS && hitRow == HOST_SPEED_BINDING + 1 &&
        x < OverlayLabelX() + (float)OVERLAY_SPEED_STEP_W) {
        int action = x < OverlayLabelX() + (float)OVERLAY_SPEED_STEP_CENTRE ? -1 : 1;
        Host_ApplySettingsAction(state, action, 0, game);
        return;
    }
    if (hitRow >= 0) {
        int pureCount = Host_SettingsPureRowCount(state->page);
        int isStepper = hitRow < pureCount &&
                        !(state->page == HOST_PAGE_CONTROLS && hitRow >= 1 && hitRow != HOST_ANALOG_RUN_ROW &&
                          hitRow != HOST_SPEED_MODE_ROW) &&
                        state->page != HOST_PAGE_IMAGES &&
                        !(state->page==HOST_PAGE_MODS && hitRow>0
#ifdef PE_PS5_GPU_NATIVE
                          && hitRow!=3 && hitRow!=5
#endif
                          );
#ifdef PE_PS5_GPU_NATIVE
        if(hitRow<pureCount&&(state->page==HOST_PAGE_MODS||state->page==HOST_PAGE_CHEATS||state->page==HOST_PAGE_STATES||state->page==HOST_PAGE_IMAGES)){
            int kind=Host_ModernRowKind(state->page,hitRow);if(!kind)return;isStepper=kind==2;
        }
#endif
        int action = isStepper ? (x < OverlayValueCentre() ? -1 : 1) : 1;
        #ifdef PE_PS5_GPU_NATIVE
        if(state->page==HOST_PAGE_GRAPHICS&&hitRow==1)isStepper=0;
        #endif
        Host_ApplySettingsAction(state, action, !isStepper, game);
    }
}

static void Host_AnswerPrompt(HostOverlayState *state, int skip) {
    state->skip = skip;
    state->open = 0;
}

/* Row 0 Yes, 1 No; -1 inside the panel between rows, -2 outside it. */
static int Host_PromptRowAt(SDL_Window *game, float windowX, float windowY) {
    float density = game ? SDL_GetWindowPixelDensity(game) : 1.0f;
    if (density <= 0.0f) {
        density = 1.0f;
    }
    float scale = s_overlayLayout.scale > 0.0f ? s_overlayLayout.scale : 1.0f;
    float x = (windowX * density - (float)s_overlayLayout.x) / scale;
    float y = (windowY * density - (float)s_overlayLayout.y) / scale;

    if (x < 0.0f || x >= (float)PROMPT_PANEL_W || y < 0.0f ||
        y >= (float)OverlayPromptDesignHeight()) {
        return -2;
    }
    for (int r = 0; r < PROMPT_ROWS; r++) {
        OverlayRect rect = OverlayPromptRowRect(r);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
            return r;
        }
    }
    return -1;
}

/* Skip-movie question: Esc, Circle or a click outside keep watching. */
static void Host_ProcessPromptEvent(
    HostOverlayState *state,
    const SDL_Event *event,
    SDL_Window *game
) {
    if (event->type == SDL_EVENT_KEY_DOWN) {
        int repeat = event->key.repeat != 0;
        switch (event->key.scancode) {
        case SDL_SCANCODE_ESCAPE:
            if (!repeat) {
                Host_AnswerPrompt(state, 0);
            }
            break;
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_W:
        case SDL_SCANCODE_S:
            state->row ^= 1;
            state->dirty = 1;
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
            if (!repeat) {
                Host_AnswerPrompt(state, state->row == 0);
            }
            break;
        default:
            break;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (event->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            state->row ^= 1;
            state->dirty = 1;
            break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_START:
            Host_AnswerPrompt(state, state->row == 0);
            break;
        case SDL_GAMEPAD_BUTTON_EAST:
            Host_AnswerPrompt(state, 0);
            break;
        default:
            break;
        }
    } else if (event->type == SDL_EVENT_MOUSE_MOTION) {
        int row = Host_PromptRowAt(game, event->motion.x, event->motion.y);
        if (row >= 0 && row != state->row) {
            state->row = row;
            state->dirty = 1;
        }
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               event->button.button == SDL_BUTTON_LEFT) {
        int row = Host_PromptRowAt(game, event->button.x, event->button.y);
        if (row >= 0) {
            Host_AnswerPrompt(state, row == 0);
        } else if (row == -2) {
            Host_AnswerPrompt(state, 0);
        }
    }
}

static void Host_ScreenshotAppendText(HostOverlayState *state, const char *text) {
    if (!text) return;
    size_t len = strlen(state->note);
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p >= 32 && *p < 127 && len + 1 < sizeof(state->note)) {
            state->note[len++] = (char)*p;
            state->note[len] = '\0';
        }
    }
    state->status = NULL;
    state->dirty = 1;
}

static void Host_ScreenshotBackspace(HostOverlayState *state) {
    size_t len = strlen(state->note);
    if (len > 0) {
        state->note[len - 1] = '\0';
        state->status = NULL;
        state->dirty = 1;
    }
}

static void Host_ScreenshotOskActivate(HostOverlayState *state) {
    const char *key = kScreenshotOskKeys[state->osk_row][state->osk_col];
    if (!strcmp(key, "Done")) {
        state->osk_open = 0;
        state->dirty = 1;
    } else if (!strcmp(key, "Clear")) {
        state->note[0] = '\0';
        state->dirty = 1;
    } else if (!strcmp(key, "Bksp")) {
        Host_ScreenshotBackspace(state);
    } else if (!strcmp(key, "Space")) {
        Host_ScreenshotAppendText(state, " ");
    } else {
        Host_ScreenshotAppendText(state, key);
    }
}

static void Host_ApplyScreenshotRowAction(
    HostOverlayState *state,
    int action,
    int activate_only
) {
    int tagCount = COUNT_OF(kScreenshotTagNames);
    if (state->row == SCREENSHOT_ROW_TAG) {
        state->tag_index = (state->tag_index + action + tagCount) % tagCount;
        state->status = NULL;
        state->dirty = 1;
    } else if (state->row == SCREENSHOT_ROW_NOTE) {
        if (activate_only) {
            state->osk_open = !state->osk_open;
            state->status = NULL;
            state->dirty = 1;
        }
    } else if (state->row == SCREENSHOT_ROW_UPLOAD) {
        if (Host_ScreenshotUploadUrl() != NULL) {
            host_options.screenshot_auto_upload = !host_options.screenshot_auto_upload;
            state->status = NULL;
        } else {
            state->status = "Set [screenshots] upload_url in parasite-eve.toml or PE_SCREENSHOT_UPLOAD_URL.";
        }
        state->dirty = 1;
    } else if (state->row == SCREENSHOT_ROW_SAVE) {
        if (activate_only) {
            state->save_shot = 1;
            state->open = 0;
        }
    } else if (state->row == SCREENSHOT_ROW_CANCEL) {
        if (activate_only) {
            state->save_shot = 0;
            state->open = 0;
        }
    }
}

static void Host_ProcessScreenshotPointer(
    HostOverlayState *state,
    float windowX,
    float windowY,
    int click,
    SDL_Window *game,
    SDL_Window *fallbackWindow
) {
    SDL_Window *targetWin = fallbackWindow ? fallbackWindow : game;
    float density = targetWin ? SDL_GetWindowPixelDensity(targetWin) : 1.0f;
    if (density <= 0.0f) {
        density = 1.0f;
    }
    float scale = s_overlayLayout.scale > 0.0f ? s_overlayLayout.scale : 1.0f;
    float x = (windowX * density - (float)s_overlayLayout.x) / scale;
    float y = (windowY * density - (float)s_overlayLayout.y) / scale;
    int designH = OverlayScreenshotDesignHeight(state);

    if (state->osk_open) {
        for (int r = 0; r < SCREENSHOT_OSK_ROWS; r++) {
            for (int c = 0; c < SCREENSHOT_OSK_COLS; c++) {
                OverlayRect cell = OverlayScreenshotOskKeyRect(r, c);
                if (x >= cell.x && x < cell.x + cell.w && y >= cell.y && y < cell.y + cell.h) {
                    if (state->osk_row != r || state->osk_col != c) {
                        state->osk_row = r;
                        state->osk_col = c;
                        state->dirty = 1;
                    }
                    if (click) {
                        Host_ScreenshotOskActivate(state);
                    }
                    return;
                }
            }
        }
    }

    int hitRow = -1;
    for (int r = 0; r < SCREENSHOT_ROWS; r++) {
        OverlayRect rect = OverlayScreenshotRowRect(state, r);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
            hitRow = r;
            break;
        }
    }
    if (hitRow >= 0 && state->row != hitRow) {
        state->row = hitRow;
        if (hitRow != SCREENSHOT_ROW_NOTE && state->osk_open) {
            state->osk_open = 0;
        }
        state->dirty = 1;
    }
    if (!click) {
        return;
    }
    if (x < 0.0f || x >= (float)SCREENSHOT_PANEL_W || y < 0.0f || y >= (float)designH) {
        state->save_shot = 0;
        state->open = 0;
        return;
    }
    if (hitRow >= 0) {
        int isStepper = hitRow == SCREENSHOT_ROW_TAG || hitRow == SCREENSHOT_ROW_UPLOAD;
        int action = isStepper ? (x < OverlayValueCentre() ? -1 : 1) : 1;
        Host_ApplyScreenshotRowAction(state, action, !isStepper);
    }
}

static void Host_ProcessScreenshotEvent(
    HostOverlayState *state,
    const SDL_Event *event,
    SDL_Window *game,
    SDL_Window *fallbackWindow
) {
    if (event->type == SDL_EVENT_TEXT_INPUT) {
        Host_ScreenshotAppendText(state, event->text.text);
        return;
    }
    if (event->type == SDL_EVENT_KEY_DOWN) {
        int repeat = event->key.repeat != 0;
        switch (event->key.scancode) {
        case SDL_SCANCODE_ESCAPE:
            if (!repeat) {
                if (state->osk_open) {
                    state->osk_open = 0;
                    state->dirty = 1;
                } else {
                    state->save_shot = 0;
                    state->open = 0;
                }
            }
            break;
        case SDL_SCANCODE_BACKSPACE:
        case SDL_SCANCODE_DELETE:
            Host_ScreenshotBackspace(state);
            break;
        case SDL_SCANCODE_UP:
            if (state->osk_open) {
                state->osk_row = (state->osk_row + SCREENSHOT_OSK_ROWS - 1) % SCREENSHOT_OSK_ROWS;
            } else {
                state->row = (state->row + SCREENSHOT_ROWS - 1) % SCREENSHOT_ROWS;
            }
            state->dirty = 1;
            break;
        case SDL_SCANCODE_DOWN:
            if (state->osk_open) {
                state->osk_row = (state->osk_row + 1) % SCREENSHOT_OSK_ROWS;
            } else {
                state->row = (state->row + 1) % SCREENSHOT_ROWS;
            }
            state->dirty = 1;
            break;
        case SDL_SCANCODE_LEFT:
            if (state->osk_open) {
                state->osk_col = (state->osk_col + SCREENSHOT_OSK_COLS - 1) % SCREENSHOT_OSK_COLS;
                state->dirty = 1;
            } else if (!repeat && state->row != SCREENSHOT_ROW_NOTE) {
                Host_ApplyScreenshotRowAction(state, -1, 0);
            }
            break;
        case SDL_SCANCODE_RIGHT:
            if (state->osk_open) {
                state->osk_col = (state->osk_col + 1) % SCREENSHOT_OSK_COLS;
                state->dirty = 1;
            } else if (!repeat && state->row != SCREENSHOT_ROW_NOTE) {
                Host_ApplyScreenshotRowAction(state, 1, 0);
            }
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            if (!repeat) {
                if (state->osk_open) {
                    Host_ScreenshotOskActivate(state);
                } else {
                    Host_ApplyScreenshotRowAction(state, 1, 1);
                }
            }
            break;
        default:
            break;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        if (state->osk_open) {
            switch (event->gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP:
                state->osk_row = (state->osk_row + SCREENSHOT_OSK_ROWS - 1) % SCREENSHOT_OSK_ROWS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                state->osk_row = (state->osk_row + 1) % SCREENSHOT_OSK_ROWS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                state->osk_col = (state->osk_col + SCREENSHOT_OSK_COLS - 1) % SCREENSHOT_OSK_COLS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                state->osk_col = (state->osk_col + 1) % SCREENSHOT_OSK_COLS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_SOUTH:
                Host_ScreenshotOskActivate(state);
                break;
            case SDL_GAMEPAD_BUTTON_WEST:
                Host_ScreenshotBackspace(state);
                break;
            case SDL_GAMEPAD_BUTTON_NORTH:
                Host_ScreenshotAppendText(state, " ");
                break;
            case SDL_GAMEPAD_BUTTON_START:
                state->osk_open = 0;
                state->row = SCREENSHOT_ROW_SAVE;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_EAST:
                state->osk_open = 0;
                state->dirty = 1;
                break;
            default:
                break;
            }
        } else {
            switch (event->gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP:
                state->row = (state->row + SCREENSHOT_ROWS - 1) % SCREENSHOT_ROWS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                state->row = (state->row + 1) % SCREENSHOT_ROWS;
                state->dirty = 1;
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                Host_ApplyScreenshotRowAction(state, -1, 0);
                break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                Host_ApplyScreenshotRowAction(state, 1, 0);
                break;
            case SDL_GAMEPAD_BUTTON_SOUTH:
                Host_ApplyScreenshotRowAction(state, 1, 1);
                break;
            case SDL_GAMEPAD_BUTTON_WEST:
                Host_ScreenshotBackspace(state);
                break;
            case SDL_GAMEPAD_BUTTON_START:
                state->save_shot = 1;
                state->open = 0;
                break;
            case SDL_GAMEPAD_BUTTON_EAST:
                state->save_shot = 0;
                state->open = 0;
                break;
            default:
                break;
            }
        }
    } else if (event->type == SDL_EVENT_MOUSE_MOTION) {
        Host_ProcessScreenshotPointer(state, event->motion.x, event->motion.y, 0, game, fallbackWindow);
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               event->button.button == SDL_BUTTON_LEFT) {
        Host_ProcessScreenshotPointer(state, event->button.x, event->button.y, 1, game, fallbackWindow);
    }
}

static void Host_ProcessSettingsEvent(
    HostOverlayState *state,
    const SDL_Event *event,
    SDL_Window *game,
    SDL_Window *fallbackWindow
) {
    if (event->type == SDL_EVENT_QUIT) {
        state->quit = 1;
        state->open = 0;
        return;
    }
    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        if (fallbackWindow && event->window.windowID == SDL_GetWindowID(fallbackWindow)) {
            state->open = 0;
        } else {
            state->quit = 1;
            state->open = 0;
        }
        return;
    }
    if (state->prompt) {
        Host_ProcessPromptEvent(state, event, game);
        return;
    }
    if (state->screenshot) {
        Host_ProcessScreenshotEvent(state, event, game, fallbackWindow);
        return;
    }
#if HOST_CARD_IMPORT_UI
    if (event->type == SDL_EVENT_DROP_FILE && event->drop.data && !s_import.picking) {
        Host_ImportBegin(state, event->drop.data, state->import ? s_import.return_to : 3, 0, game);
        return;
    }
    if (state->import) {
        Host_ProcessImportEvent(state, event, fallbackWindow ? fallbackWindow : game);
        return;
    }
#endif

    if (state->capturing_binding) {
        if ((event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_ESCAPE) ||
            (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button == SDL_BUTTON_RIGHT)) {
            state->capturing_binding = 0;
            state->dirty = 1;
            return;
        }
        int binding = -1;
        if (state->bind_device == HOST_BIND_KEYBOARD &&
            event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
            binding = event->key.scancode;
        } else if (state->bind_device == HOST_BIND_CONTROLLER &&
                   event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            binding = event->gbutton.button;
        } else if (state->bind_device == HOST_BIND_CONTROLLER &&
                   event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                   event->gaxis.value > 16000) {
            if (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) {
                binding = SDL_GAMEPAD_BUTTON_COUNT;
            } else if (event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                binding = SDL_GAMEPAD_BUTTON_COUNT + 1;
            }
        }
        if (binding >= 0 &&
            (state->bind_device == HOST_BIND_CONTROLLER || binding > SDL_SCANCODE_UNKNOWN)) {
            int keyboard = state->bind_device == HOST_BIND_KEYBOARD;
            int *bindings = keyboard ? host_options.keys : host_options.buttons;
            int target = state->row - 1;
            int unbound = keyboard ? HOST_UNBOUND_KEY : HOST_UNBOUND_BUTTON;
            state->capturing_binding = 0;
            state->dirty = 1;
            /* Swap duplicates, keeping every original button reachable. An
             * unbound speed binding has nothing to give back in a swap. Only the Settings
             * combo (two buttons held together) may share game buttons, so it is checked
             * against the other host bindings alone, and the rest skip its two slots. */
            const int combo = target == HOST_SETTINGS_BINDING || target == HOST_SETTINGS2_BINDING;
            const int first = combo ? HOST_GAME_BINDING_COUNT : 0;
            const int last = HOST_BINDING_COUNT;
            for (int i = first; i < last; ++i) {
                if (!combo && (i == HOST_SETTINGS_BINDING || i == HOST_SETTINGS2_BINDING)) continue;
                if (i != target && bindings[i] == binding && bindings[target] == unbound) {
                    static char message[64];
                    snprintf(message, sizeof(message), "Already used by %s.", host_button_names[i]);
                    state->status = message;
                    return;
                }
            }
            for (int i = first; i < last; ++i) {
                if (!combo && (i == HOST_SETTINGS_BINDING || i == HOST_SETTINGS2_BINDING)) continue;
                if (i != target && bindings[i] == binding) {
                    bindings[i] = bindings[target];
                }
            }
            bindings[target] = binding;
            Host_ApplyOptions(game);
        }
        return;
    }

    int totalRows = Host_SettingsTotalRowCount(state->page);
    if (event->type == SDL_EVENT_KEY_DOWN) {
        int repeat = event->key.repeat != 0;
        switch (event->key.scancode) {
        case SDL_SCANCODE_ESCAPE:
            if (!repeat) {
#ifdef PE_PS5_GPU_NATIVE
                if(Host_SettingsBack(state))break;
#endif
                state->open = 0;
            }
            break;
        case SDL_SCANCODE_TAB:
        case SDL_SCANCODE_PAGEDOWN:
            if (!repeat) {
                Host_SwitchSettingsPage(state, state->page + 1);
            }
            break;
        case SDL_SCANCODE_PAGEUP:
            if (!repeat) {
                Host_SwitchSettingsPage(state, state->page - 1);
            }
            break;
        case SDL_SCANCODE_UP:
            state->row = (state->row + totalRows - 1) % totalRows;
            Host_EnsureControlsRowVisible(state);
            state->dirty = 1;
            break;
        case SDL_SCANCODE_DOWN:
            state->row = (state->row + 1) % totalRows;
            Host_EnsureControlsRowVisible(state);
            state->dirty = 1;
            break;
        case SDL_SCANCODE_LEFT:
            if (!repeat) {
                Host_ApplySettingsAction(state, -1, 0, game);
            }
            break;
        case SDL_SCANCODE_RIGHT:
            if (!repeat) {
                Host_ApplySettingsAction(state, 1, 0, game);
            }
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
            if (!repeat) {
                Host_ApplySettingsAction(state, 1, 1, game);
            }
            break;
        case SDL_SCANCODE_DELETE:
        case SDL_SCANCODE_BACKSPACE:
            Host_ClearSpeedBinding(state);
            break;
        default:
            break;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
               (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
        int vertical=event->gaxis.axis==SDL_GAMEPAD_AXIS_LEFTY;
        int *held=vertical?&state->stick_y:&state->stick_x;
        int value=event->gaxis.value;
        int next=value>16000?1:value < -16000?-1:(value>-8000&&value<8000?0:*held);
        if(next!=*held){*held=next;if(next){
            if(vertical){state->row=(state->row+totalRows+next)%totalRows;Host_EnsureControlsRowVisible(state);state->dirty=1;}
            else Host_ApplySettingsAction(state,next,0,game);
        }}
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        switch (event->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST:
#ifdef PE_PS5_GPU_NATIVE
            if(Host_SettingsBack(state))break;
#endif
        case SDL_GAMEPAD_BUTTON_START:
            state->open = 0;
            break;
        case SDL_GAMEPAD_BUTTON_WEST:
            Host_ClearSpeedBinding(state);
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            Host_SwitchSettingsPage(state, state->page - 1);
            break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            Host_SwitchSettingsPage(state, state->page + 1);
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            state->row = (state->row + totalRows - 1) % totalRows;
            Host_EnsureControlsRowVisible(state);
            state->dirty = 1;
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            state->row = (state->row + 1) % totalRows;
            Host_EnsureControlsRowVisible(state);
            state->dirty = 1;
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
            Host_ApplySettingsAction(state, -1, 0, game);
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            Host_ApplySettingsAction(state, 1, 0, game);
            break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            Host_ApplySettingsAction(state, 1, 1, game);
            break;
        default:
            break;
        }
    } else if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        if (Host_SettingsPureRowCount(state->page)>Host_SettingsVisibleSettingCount(state->page) && event->wheel.y != 0.0f) {
            int step = event->wheel.y > 0.0f ? -1 : 1;
            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                step = -step;
            }
            int nextScroll = state->scroll+step;
            if(state->page==OVERLAY_PAGE_CONTROLS)nextScroll=Host_ClampControlsScroll(nextScroll);
            else {
                int maximum=Host_SettingsPureRowCount(state->page)-Host_SettingsVisibleSettingCount(state->page);
                if(maximum<0)maximum=0;if(nextScroll<0)nextScroll=0;if(nextScroll>maximum)nextScroll=maximum;
            }
            if (nextScroll != state->scroll) {
                state->scroll = nextScroll;
#ifdef PE_PS5_GPU_NATIVE
                if(state->row<Host_SettingsPureRowCount(state->page)&&OverlayVisibleSlotForRow(state,state->row)<0)state->row=state->page==HOST_PAGE_CONTROLS?1+nextScroll:nextScroll;
#endif
                state->dirty = 1;
            }
        }
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button == SDL_BUTTON_RIGHT) {
        /* Right click: as Escape, back a level or close. */
#ifdef PE_PS5_GPU_NATIVE
        if (!Host_SettingsBack(state))
#endif
        state->open = 0;
    } else if (event->type == SDL_EVENT_MOUSE_MOTION) {
        Host_ProcessSettingsPointer(state, event->motion.x, event->motion.y, 0, game, fallbackWindow);
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               event->button.button == SDL_BUTTON_LEFT) {
        Host_ProcessSettingsPointer(state, event->button.x, event->button.y, 1, game, fallbackWindow);
    }
}

void CPE_StateUi_AfterModalClosed(void);
static void Host_Settings(SDL_Window *game) {
#ifdef PE_PS5_GPU_NATIVE
    Psyz_GpuResetInterpolation();
#endif
#ifdef PE_PS5_GPU_NATIVE
    /* Native SDL surface flags do not describe output ownership. */
    host_options.fullscreen = 1;
#else
    if (game) {
        host_options.fullscreen = (SDL_GetWindowFlags(game) & SDL_WINDOW_FULLSCREEN) != 0;
    }
#endif

    int useGpuOverlay = (game != NULL && s_overlayGpuDevice != NULL);
    SDL_Window *fallbackWindow = NULL;
    SDL_Renderer *fallbackRenderer = NULL;
    SDL_Texture *fallbackTexture = NULL;
    int fallbackTexW = 0, fallbackTexH = 0;

    if (!useGpuOverlay) {
#ifdef PE_PS5
        fallbackWindow = game;
        SDL_Surface *surface = game ? SDL_GetWindowSurface(game) : NULL;
        fallbackRenderer = surface ? SDL_CreateSoftwareRenderer(surface) : NULL;
        if (!fallbackRenderer) {
            fprintf(stderr, "Cannot open console settings: %s\n", SDL_GetError());
            return;
        }
#else
        fallbackWindow = SDL_CreateWindow(
            "Parasite Eve - Settings", 640, 600, SDL_WINDOW_HIGH_PIXEL_DENSITY
        );
        if (!fallbackWindow) {
            return;
        }
        fallbackRenderer = SDL_CreateRenderer(fallbackWindow, NULL);
        if (!fallbackRenderer) {
            SDL_DestroyWindow(fallbackWindow);
            return;
        }
#endif
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST);
    }

    Psyz_PauseHostClock_SDL3(true);
    int paused = Psyz_AudioIsPaused();
    Psyz_AudioPause();
    /* The panel draws at normal speed; the menu takes the hold's release. */
    Host_ResetSpeedHold();

    s_overlayState = (HostOverlayState){
        .open = 1,
#ifdef PE_PS5_GPU_NATIVE
        .page=host_requested_settings_page>=0?host_requested_settings_page:host_last_settings_page,
#else
        .page = HOST_PAGE_GRAPHICS,
#endif
        .row = 0,
        .bind_device = HOST_BIND_DEFAULT,
        .capturing_binding = 0,
        .quit = 0,
        .dirty = 1,
        .status = NULL
    };

#ifdef PE_PS5_GPU_NATIVE
    host_requested_settings_page=-1;
    memcpy(s_overlayState.page_rows,host_saved_rows,sizeof host_saved_rows);memcpy(s_overlayState.page_scrolls,host_saved_scrolls,sizeof host_saved_scrolls);
    s_overlayState.row=s_overlayState.page_rows[s_overlayState.page];s_overlayState.scroll=s_overlayState.page_scrolls[s_overlayState.page];
    s_overlayState.bind_device=HOST_BIND_CONTROLLER;Host_EnsureControlsRowVisible(&s_overlayState);
#endif
    #ifdef PE_PS5_GPU_NATIVE
    pe_mod_panel_set_native_close(Host_RegistryClose);
    if(host_registry_open_pending){host_registry_open_pending=0;Host_RegistryGoTo(&s_overlayState,host_registry_open_scope,host_registry_open_path);}
    #endif
#if HOST_CARD_IMPORT_UI
    if (host_import_drop[0]) {
        Host_ImportBegin(&s_overlayState, host_import_drop, -1, 0, game);
        host_import_drop[0] = '\0';
    }
#endif
    while (s_overlayState.open) {
#if HOST_CARD_IMPORT_UI
        Host_ImportPoll(&s_overlayState);
        Host_ExportPoll(&s_overlayState);
#endif
        int hd_was_busy=Host_HdBusy();Host_HdPoll();
        if(hd_was_busy || Host_HdBusy())s_overlayState.dirty=1;
        /* Each unified tab supplies its own selected-row context help. */
        if (useGpuOverlay) {
            Host_OverlayRefreshGPU(s_overlayGpuDevice, game, &s_overlayState);
            Psyz_VideoVSync(0);
        } else {
            Host_OverlayRenderFallback(
                fallbackRenderer,
                fallbackWindow,
                &s_overlayState,
                &fallbackTexture,
                &fallbackTexW,
                &fallbackTexH
            );
            SDL_Event event;
            if (SDL_WaitEventTimeout(&event, 20)) {
                Host_ProcessSettingsEvent(&s_overlayState, &event, game, fallbackWindow);
            }
        }
    }

#ifdef PE_PS5_GPU_NATIVE
    s_overlayState.page_rows[s_overlayState.page]=s_overlayState.row;s_overlayState.page_scrolls[s_overlayState.page]=s_overlayState.scroll;
    memcpy(host_saved_rows,s_overlayState.page_rows,sizeof host_saved_rows);memcpy(host_saved_scrolls,s_overlayState.page_scrolls,sizeof host_saved_scrolls);host_last_settings_page=s_overlayState.page;
#endif
    #ifdef PE_PS5_GPU_NATIVE
    pe_mod_panel_set_native_close(NULL);
    pe_menu_save_settings(); /* Includes dynamic choices normalized while painting. */
    #endif
    int quit = s_overlayState.quit;
    s_overlayState.open = 0;
    Host_TraceAspectSelection("menu_resume", 1);

    int saved = Host_SaveOptions();
#if !defined(PE_PS5) && !defined(__ANDROID__)
    /* Setup wizard row: a new copy starts at the storage step once this one has saved. */
    if (host_relaunch_setup && *host_executable) {
        const char *args[] = {host_executable, "--setup", NULL};
        SDL_Process *process = SDL_CreateProcess(args, false);
        if (process) SDL_DestroyProcess(process);
    }
#endif
    if (!saved) {
#ifdef PE_PS5
        fprintf(stderr, "Could not save preferences; changes apply for this session.\n");
#else
        SDL_ShowSimpleMessageBox(
            SDL_MESSAGEBOX_ERROR,
            "Parasite Eve",
            "Could not save preferences. Changes apply for this session.",
            fallbackWindow ? fallbackWindow : game
        );
#endif
    }
    if (fallbackTexture != NULL) {
        SDL_DestroyTexture(fallbackTexture);
    }
    if (fallbackRenderer != NULL) {
        SDL_DestroyRenderer(fallbackRenderer);
    }
    if (fallbackWindow != NULL) {
#ifndef PE_PS5
        SDL_DestroyWindow(fallbackWindow);
#endif
    }

    /* Avoid a held menu key leaking into the resumed original pad poll. */
    SDL_ResetKeyboard();
    Psyz_PauseHostClock_SDL3(false);
    if (!paused) {
        Psyz_AudioUnpause();
    }
#if defined(PE_PS5_GPU_NATIVE) && defined(PE_MODS)
    if(host_open_assists){
        host_open_assists=0;
        if(!quit)pe_mod_panel_open_page(host_pending_mod_page?host_pending_mod_page:"Playtest assists");host_pending_mod_page=NULL;
    }
#endif
#if defined(PE_MODS) && !defined(PE_PS5)
    if(host_open_mods&&!host_setup_mode){host_open_mods=0;if(!quit)pe_mod_panel_open();}
#endif
#if PE_NATIVE_STATE_CPU_COMPONENTS
    if(!quit)CPE_StateUi_AfterModalClosed();
#endif
    if (quit) {
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&event);
    }
}

/* g_BootMovieSkipConfirm: the movie, game clock and audio stay paused until
 * the question is answered. No keeps watching. */
#ifdef PE_PS5_GPU_NATIVE
static void Host_OpenSettingsTab(int page){
    if(s_install.active||s_overlayState.prompt||s_overlayState.capturing_binding)return;
    if(s_overlayState.open){Host_SwitchSettingsPage(&s_overlayState,page);return;}
    host_requested_settings_page=page;Host_Settings(Psyz_GetWindow_SDL3());
}
int CPE_HostOpenCheatsTab(void){Host_OpenSettingsTab(HOST_PAGE_CHEATS);return 1;}
int CPE_HostOpenRegistryPage(const char *page){
    int tab=HOST_PAGE_MODS;
    if(page&&strlen(page)>=sizeof host_registry_open_path)return 0;
    int scope=Host_RegistryRouteScope(page,&tab);
    if(s_overlayState.open){Host_SwitchSettingsPage(&s_overlayState,tab);Host_RegistryGoTo(&s_overlayState,scope,page?page:"");return 1;}
    host_registry_open_pending=1;host_registry_open_scope=scope;SDL_strlcpy(host_registry_open_path,page?page:"",sizeof host_registry_open_path);
    Host_OpenSettingsTab(tab);return 1;
}
#endif
static int Host_ConfirmMovieSkip(void) {
    SDL_Window *game = Psyz_GetWindow_SDL3();
    int paused = Psyz_AudioIsPaused();
    int skip = 0;
    int quit = 0;

    Psyz_PauseHostClock_SDL3(true);
    Psyz_AudioPause();
    Host_ResetSpeedHold();
    if (game != NULL && s_overlayGpuDevice != NULL) {
        s_overlayState = (HostOverlayState){
            .open = 1,
            .row = 1,
            .dirty = 1,
            .prompt = 1
        };
        while (s_overlayState.open) {
            Host_OverlayRefreshGPU(s_overlayGpuDevice, game, &s_overlayState);
            Psyz_VideoVSync(0);
        }
        skip = s_overlayState.skip;
        quit = s_overlayState.quit;
        s_overlayState = (HostOverlayState){0};
    } else {
#ifdef PE_PS5
        SDL_Surface *surface = game ? SDL_GetWindowSurface(game) : NULL;
        SDL_Renderer *renderer = surface ? SDL_CreateSoftwareRenderer(surface) : NULL;
        SDL_Texture *texture = NULL;
        int texW = 0, texH = 0;
        if (renderer) {
            s_overlayState = (HostOverlayState){.open = 1, .row = 1, .dirty = 1, .prompt = 1};
            while (s_overlayState.open) {
                Host_OverlayRenderFallback(renderer, game, &s_overlayState, &texture, &texW, &texH);
                SDL_Event event;
                if (SDL_WaitEventTimeout(&event, 20))
                    Host_ProcessSettingsEvent(&s_overlayState, &event, game, NULL);
            }
            skip = s_overlayState.skip;
            quit = s_overlayState.quit;
            s_overlayState = (HostOverlayState){0};
            SDL_DestroyTexture(texture);
            SDL_DestroyRenderer(renderer);
        }
#else
        SDL_MessageBoxButtonData buttons[] = {
            {0, 1, "Yes"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No"}
        };
        SDL_MessageBoxData box = {
            .flags = SDL_MESSAGEBOX_INFORMATION,
            .window = game,
            .title = "Parasite Eve - Skip cutscene",
            .message = "Do you want to skip the cutscene?",
            .numbuttons = 2,
            .buttons = buttons
        };
        int choice = 0;
        skip = SDL_ShowMessageBox(&box, &choice) && choice == 1;
#endif
    }

    /* Avoid the answering key leaking into the resumed original pad poll. */
    SDL_ResetKeyboard();
    Psyz_PauseHostClock_SDL3(false);
    if (!paused) {
        Psyz_AudioUnpause();
    }
    if (quit) {
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&event);
    }
    return skip;
}

static void Host_PauseForFocus(SDL_Window *game) {
    int paused = Psyz_AudioIsPaused();
    Psyz_PauseHostClock_SDL3(true);
    Psyz_AudioPause();

    SDL_Event pending;
    while (SDL_WaitEvent(&pending)) {
        if (pending.type == SDL_EVENT_WINDOW_FOCUS_GAINED &&
            pending.window.windowID == SDL_GetWindowID(game)) {
            break;
        }
        if (pending.type == SDL_EVENT_QUIT ||
            (pending.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
             pending.window.windowID == SDL_GetWindowID(game))) {
            SDL_PushEvent(&pending);
            break;
        }
    }

    SDL_ResetKeyboard();
    /* A release while unfocused is never seen: drop back to 1x. */
    Host_ResetSpeedHold();
    Psyz_PauseHostClock_SDL3(false);
    if (!paused) {
        Psyz_AudioUnpause();
    }
}

/* The game window lost the focus. True: the game waited here until the focus came back. */
static bool Host_FocusLost(SDL_Window *game) {
    if (host_options.pause_unfocused) {
        Host_PauseForFocus(game);
        return true;
    }
    /* The game plays on. Its keys, buttons and mouse are released and stay so until the focus
     * is back (Boot_HandlePadEvent); a speed-up being held ends too. */
    if (!host_options.speed_toggle) Host_ResetSpeedHold();
    return false;
}

/* The game runs at speed_factor while the bound key, button or trigger is held. */
static bool Host_SpeedHoldEvent(const SDL_Event *event) {
    int key = host_options.keys[HOST_SPEED_BINDING];
    int button = host_options.buttons[HOST_SPEED_BINDING];
    SDL_JoystickID device = 0;
    int held = 0, consumed = 0;
    /* The Mods panel can reset PsyZ's speed while consuming release events. */
    if (Psyz_VideoGetSpeed() != host_speed) Host_ResetSpeedHold();
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        if (key == HOST_UNBOUND_KEY || (int)event->key.scancode != key) return false;
        if (!event->key.repeat) host_speed_key_held = event->type == SDL_EVENT_KEY_DOWN;
        consumed = 1;
    } else if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        for (unsigned i = 0; i < 16; ++i)
            if (host_speed_pads[i].id == event->gdevice.which)
                host_speed_pads[i].id = host_speed_pads[i].held = 0;
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
               event->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (button < 0 || event->gbutton.button != button) return false;
        device = event->gbutton.which;
        held = event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        consumed = 1;
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        int axis = button == SDL_GAMEPAD_BUTTON_COUNT ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                 : button == SDL_GAMEPAD_BUTTON_COUNT + 1 ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : -1;
        if (axis < 0 || event->gaxis.axis != axis) return false;
        device = event->gaxis.which;
        int was_held = 0;
        for (unsigned i = 0; i < 16; ++i)
            if (host_speed_pads[i].id == device) was_held = host_speed_pads[i].held;
        held = event->gaxis.value > (was_held ? 8000 : 16000);
    } else return false;
    if (device) {
        unsigned slot;
        for (slot = 0; slot < 16; ++slot) if (host_speed_pads[slot].id == device) break;
        if (slot == 16 && held)
            for (slot = 0; slot < 16; ++slot) if (!host_speed_pads[slot].id) break;
        if (slot < 16) {
            host_speed_pads[slot].id = held ? device : 0;
            host_speed_pads[slot].held = held;
        }
    }
    int any = host_speed_key_held;
    for (unsigned i = 0; i < 16; ++i) any |= host_speed_pads[i].held;
    if (host_options.speed_toggle) {
        if (any && !host_speed_was_held) host_speed_toggled = !host_speed_toggled;
        host_speed_was_held = any;
        any = host_speed_toggled;
    }
    Host_SetSpeed(any ? host_options.speed_factor : 1);
    return consumed; /* axis and removal events still reach the pad backend */
}

/* The room number, decoded as mods/host/pe_game.c does (-1: the token is not
 * a room). Only reads values. */
static int Host_CrashRoom(void) {
    const unsigned token = (unsigned)g_SceneDispatchToken;
    int room = 0;
    for (int i = 2; i < 5 && room >= 0; ++i) {
        const char c = (char)g_Base32CharTable[(token >> ((5 - i) * 5 + 2)) & 0x1Fu];
        room = c >= '0' && c <= '9' ? room * 10 + (c - '0') : -1;
    }
    return room;
}

#if PE_DESKTOP_MOD_DOWNLOADS
static size_t Host_DiscardCurlWrite(char *ptr, size_t size, size_t nmemb, void *userdata) {
    (void)ptr;
    (void)userdata;
    return size * nmemb;
}

static int Host_UploadScreenshotFiles(
    const char *url,
    const char *png_path,
    const char *json_path,
    const char *summary_message
) {
    if (!url || !*url) return 0;
    CURL *curl = curl_easy_init();
    if (!curl) return 0;

    cJSON *payload = cJSON_CreateObject();
    if (!payload) {
        curl_easy_cleanup(curl);
        return 0;
    }
    cJSON_AddStringToObject(payload, "content", summary_message ? summary_message : "Parasite Eve screenshot");
    char *payload_text = cJSON_PrintUnformatted(payload);
    cJSON_Delete(payload);
    if (!payload_text) {
        curl_easy_cleanup(curl);
        return 0;
    }

    curl_mime *mime = curl_mime_init(curl);
    curl_mimepart *part = NULL;
    if (!mime) {
        cJSON_free(payload_text);
        curl_easy_cleanup(curl);
        return 0;
    }

    part = curl_mime_addpart(mime);
    curl_mime_name(part, "payload_json");
    curl_mime_data(part, payload_text, CURL_ZERO_TERMINATED);
    curl_mime_type(part, "application/json");

    part = curl_mime_addpart(mime);
    curl_mime_name(part, "files[0]");
    curl_mime_filedata(part, png_path);
    curl_mime_type(part, "image/png");

    part = curl_mime_addpart(mime);
    curl_mime_name(part, "files[1]");
    curl_mime_filedata(part, json_path);
    curl_mime_type(part, "application/json");

    char ua[160];
    snprintf(ua, sizeof(ua), "ParasiteEve/%s (%s; build %s)", PE_VERSION, SDL_GetPlatform(), PE_BUILD_ID);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, ua);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https,http");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Host_DiscardCurlWrite);

    CURLcode res = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_mime_free(mime);
    cJSON_free(payload_text);
    curl_easy_cleanup(curl);
    return res == CURLE_OK && status >= 200 && status < 300;
}
#else
/* Builds without the download services have no curl: webhook uploads report failure. */
static int Host_UploadScreenshotFiles(
    const char *url,
    const char *png_path,
    const char *json_path,
    const char *summary_message
) {
    (void)url; (void)png_path; (void)json_path; (void)summary_message;
    return 0;
}
#endif

static char host_last_screenshot_png[4096];
static char host_last_screenshot_json[4096];

typedef struct HostScreenshotUpload {
    char url[4096];
    char png_path[4096];
    char json_path[4096];
    char summary[512];
    SDL_Thread *thread;
} HostScreenshotUpload;
static HostScreenshotUpload host_screenshot_upload;

static int SDLCALL Host_ScreenshotUploadWorker(void *userdata) {
    HostScreenshotUpload *job = (HostScreenshotUpload *)userdata;
    if (Host_UploadScreenshotFiles(job->url, job->png_path, job->json_path, job->summary)) {
        fprintf(stderr, "Screenshot uploaded to %s\n", job->url);
    } else {
        fprintf(stderr, "Screenshot upload failed (%s); local files kept.\n", job->url);
    }
    return 0;
}

static void Host_ScreenshotUploadWait(void) {
    if (host_screenshot_upload.thread) {
        SDL_WaitThread(host_screenshot_upload.thread, NULL);
        host_screenshot_upload.thread = NULL;
    }
}

static int Host_SaveAndUploadScreenshot(
    const HostOverlayState *state,
    const unsigned char *rgb,
    int w,
    int h,
    const PeBackgroundInfo *bg,
    int room
) {
    if (!rgb || w <= 0 || h <= 0 || !bg) {
        return 0;
    }

    char dir[4096];
    const char *slash = strrchr(host_options.user_file, '/');
    const char *back = strrchr(host_options.user_file, '\\');
    if (back && (!slash || back > slash)) slash = back;
    if (slash) {
        snprintf(dir, sizeof(dir), "%.*s/screenshots", (int)(slash - host_options.user_file), host_options.user_file);
    } else {
        snprintf(dir, sizeof(dir), "screenshots");
    }
    SDL_CreateDirectory(dir);

    SDL_Time now = 0;
    SDL_DateTime dt = {0};
    char ts[32], iso[32];
    if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &dt, false)) {
        snprintf(ts, sizeof(ts), "%04d%02d%02d-%02d%02d%02d",
                 dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
        snprintf(iso, sizeof(iso), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                 dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    } else {
        unsigned long long ticks = (unsigned long long)SDL_GetTicks();
        snprintf(ts, sizeof(ts), "ticks-%llu", ticks);
        snprintf(iso, sizeof(iso), "ticks-%llu", ticks);
    }

    char base_name[160], png_name[180], png_path[4096], json_path[4096];
    if (room >= 0) {
        snprintf(base_name, sizeof(base_name), "screenshot-%s-room%03d-%016" PRIx64,
                 ts, room, bg->geometry_key);
    } else {
        snprintf(base_name, sizeof(base_name), "screenshot-%s-scene-%016" PRIx64,
                 ts, bg->geometry_key);
    }
    snprintf(png_name, sizeof(png_name), "%s.png", base_name);
    if (snprintf(png_path, sizeof(png_path), "%s/%s.png", dir, base_name) >= (int)sizeof(png_path) ||
        snprintf(json_path, sizeof(json_path), "%s/%s.json", dir, base_name) >= (int)sizeof(json_path)) {
        return 0;
    }

    size_t png_size = 0;
    void *png_bytes = tdefl_write_image_to_png_file_in_memory(rgb, w, h, 3, &png_size);
    if (!png_bytes || !png_size) {
        if (png_bytes) mz_free(png_bytes);
        return 0;
    }
    int saved_png = SDL_SaveFile(png_path, png_bytes, png_size);
    mz_free(png_bytes);
    if (!saved_png) {
        return 0;
    }

    int tagIdx = ClampIndex(state->tag_index, COUNT_OF(kScreenshotTagNames));
    const char *tagName = kScreenshotTagNames[tagIdx];
    const char *packVer = *host_hd.version ? host_hd.version : (host_hd.development ? "local-preview" : "none");
    char geom_hex[17], wide_hex[17], token_hex[16];
    snprintf(geom_hex, sizeof(geom_hex), "%016" PRIx64, bg->geometry_key);
    snprintf(wide_hex, sizeof(wide_hex), "%016" PRIx64, bg->widescreen_key);
    snprintf(token_hex, sizeof(token_hex), "0x%08X", (unsigned)g_SceneDispatchToken);

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return 0;
    }
    cJSON_AddStringToObject(root, "version", PE_VERSION);
    cJSON_AddStringToObject(root, "build_id", PE_BUILD_ID);
    cJSON_AddStringToObject(root, "timestamp_utc", iso);
    cJSON_AddStringToObject(root, "screenshot_file", png_name);
    cJSON_AddStringToObject(root, "issue_tag", tagName);
    cJSON_AddStringToObject(root, "note", state->note);

    cJSON *bg_obj = cJSON_CreateObject();
    if (bg_obj) {
        cJSON_AddStringToObject(bg_obj, "hd_geometry_key", geom_hex);
        cJSON_AddNumberToObject(bg_obj, "active_group", bg->active_group);
        cJSON_AddStringToObject(bg_obj, "widescreen_key", wide_hex);
        cJSON *entries = cJSON_CreateArray();
        if (entries) {
            for (unsigned i = 0; i < bg->active_entry_count; ++i) {
                char entry_hex[17];
                snprintf(entry_hex, sizeof(entry_hex), "%016" PRIx64, bg->active_entry_keys[i]);
                cJSON_AddItemToArray(entries, cJSON_CreateString(entry_hex));
            }
            cJSON_AddItemToObject(bg_obj, "active_entry_keys", entries);
        }
        cJSON_AddNumberToObject(bg_obj, "total_entries", bg->total_entry_count);
        cJSON_AddNumberToObject(bg_obj, "disp_x", bg->disp_x);
        cJSON_AddNumberToObject(bg_obj, "disp_y", bg->disp_y);
        cJSON_AddBoolToObject(bg_obj, "hd_enabled", bg->hd_enabled != 0);
        cJSON_AddStringToObject(bg_obj, "hd_pack_version", packVer);
        cJSON_AddItemToObject(root, "background", bg_obj);
    }

    cJSON *game_obj = cJSON_CreateObject();
    if (game_obj) {
        cJSON_AddNumberToObject(game_obj, "room", room);
        cJSON_AddStringToObject(game_obj, "scene_token", token_hex);
        cJSON_AddNumberToObject(game_obj, "story_day", g_GameState.current_story_day);
        cJSON_AddBoolToObject(game_obj, "in_battle", (g_GameStateFlags & 2) != 0);
        cJSON_AddNumberToObject(game_obj, "disc", (unsigned)g_PeImageMountFlags);
        cJSON_AddNumberToObject(game_obj, "vblank", (unsigned)g_BootHostVBlankCount);
        cJSON_AddItemToObject(root, "game", game_obj);
    }

    cJSON *gfx_obj = cJSON_CreateObject();
    if (gfx_obj) {
        cJSON_AddNumberToObject(gfx_obj, "internal_resolution", host_options.scale);
        cJSON_AddBoolToObject(gfx_obj, "widescreen", host_options.widescreen != 0);
        cJSON_AddBoolToObject(gfx_obj, "hd_backgrounds", host_options.hd_backgrounds != 0);
        cJSON_AddBoolToObject(gfx_obj, "geometry_correction", host_options.geometry_correction != 0);
        cJSON_AddBoolToObject(gfx_obj, "antialiasing", host_options.antialiasing != 0);
        cJSON_AddBoolToObject(gfx_obj, "model_filtering", host_options.model_filtering != 0);
        cJSON_AddBoolToObject(gfx_obj, "frame_interpolation", host_options.frame_interpolation != 0);
        cJSON_AddBoolToObject(gfx_obj, "dynamic_lighting", host_options.dynamic_lighting != 0);
        cJSON_AddBoolToObject(gfx_obj, "effect_geometry_correction", host_options.effect_geometry_correction != 0);
        cJSON_AddItemToObject(root, "graphics", gfx_obj);
    }

    char *json_text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json_text) {
        return 0;
    }
    int saved_json = SDL_SaveFile(json_path, json_text, strlen(json_text));
    cJSON_free(json_text);
    if (!saved_json) {
        return 0;
    }

    SDL_strlcpy(host_last_screenshot_png, png_path, sizeof(host_last_screenshot_png));
    SDL_strlcpy(host_last_screenshot_json, json_path, sizeof(host_last_screenshot_json));
    fprintf(stderr, "Screenshot saved: %s (metadata: %s)\n", png_path, json_path);

    const char *uploadUrl = Host_ScreenshotUploadUrl();
    if (uploadUrl && host_options.screenshot_auto_upload) {
        HostScreenshotUpload *job = &host_screenshot_upload;
        Host_ScreenshotUploadWait();
        snprintf(job->summary, sizeof(job->summary),
                 "**[%s]** %s\nRoom: `%d` | BG: `%s` (group `%u`, wide `%s`) | Pack: `%s`",
                 tagName, state->note[0] ? state->note : "(no note)",
                 room, geom_hex, bg->active_group, wide_hex, packVer);
        /* Copy the paths before handing them to the worker: the caller's
         * buffers are locals of this function. */
        snprintf(job->url, sizeof(job->url), "%s", uploadUrl);
        snprintf(job->png_path, sizeof(job->png_path), "%s", png_path);
        snprintf(job->json_path, sizeof(job->json_path), "%s", json_path);
        /* Upload off the main thread: a slow webhook must not freeze the
         * game for up to 30 s. Only one job runs at a time. */
        job->thread = SDL_CreateThread(Host_ScreenshotUploadWorker, "screenshot-upload", job);
        if (!job->thread) {
            fprintf(stderr, "Screenshot upload failed (%s): no thread; local files kept.\n", uploadUrl);
        }
    }
    return 1;
}

static void Host_FormatBackgroundSummary(char *out, size_t size, const PeBackgroundInfo *bg, int room) {
    if (room >= 0 && bg->geometry_key != 0) {
        snprintf(out, size, "Room %d   BG: %016" PRIx64 "   Group: %u",
                 room, bg->geometry_key, bg->active_group);
    } else if (bg->geometry_key != 0) {
        snprintf(out, size, "BG: %016" PRIx64 "   Group: %u",
                 bg->geometry_key, bg->active_group);
    } else if (room >= 0) {
        snprintf(out, size, "Room %d   Scene: 0x%08X", room, (unsigned)g_SceneDispatchToken);
    } else {
        snprintf(out, size, "Scene: 0x%08X", (unsigned)g_SceneDispatchToken);
    }
}

static void Host_TakeScreenshot(SDL_Window *game) {
    /* Capture the clean game frame before drawing the screenshot modal. */
    int frameW = 0, frameH = 0;
    unsigned char *rgb = (unsigned char *)Psyz_VideoAllocRenderedFrame(&frameW, &frameH);
    if (!rgb || frameW <= 0 || frameH <= 0) {
        if (rgb) free(rgb);
        rgb = (unsigned char *)Psyz_VideoAllocCapturedFrame(&frameW, &frameH);
    }
    if (!rgb || frameW <= 0 || frameH <= 0) {
        if (rgb) free(rgb);
        frameW = 16;
        frameH = 16;
        rgb = (unsigned char *)calloc((size_t)frameW * (size_t)frameH * 3u, 1);
    }

    PeBackgroundInfo bg;
    Render_GetBackgroundInfo(&bg);
    int room = Host_CrashRoom();

    /* Another overlay (the settings panel) is open: keep its state instead of
     * wiping it, and leave this trigger unhandled so its own keybinds stay in
     * charge. The screenshot key can be pressed again after closing it. */
    if (s_overlayState.open) {
        free(rgb);
        return;
    }

    int useGpuOverlay = (game != NULL && s_overlayGpuDevice != NULL);
    SDL_Window *fallbackWindow = NULL;
    SDL_Renderer *fallbackRenderer = NULL;
    SDL_Texture *fallbackTexture = NULL;
    int fallbackTexW = 0, fallbackTexH = 0;

    if (!useGpuOverlay) {
        fallbackWindow = SDL_CreateWindow(
            "Parasite Eve - Save Screenshot", 680, 620, SDL_WINDOW_HIGH_PIXEL_DENSITY
        );
        if (!fallbackWindow) {
            free(rgb);
            return;
        }
        fallbackRenderer = SDL_CreateRenderer(fallbackWindow, NULL);
        if (!fallbackRenderer) {
            SDL_DestroyWindow(fallbackWindow);
            free(rgb);
            return;
        }
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST);
    }

    Psyz_PauseHostClock_SDL3(true);
    int paused = Psyz_AudioIsPaused();
    Psyz_AudioPause();
    Host_ResetSpeedHold();

    SDL_Window *inputWin = fallbackWindow ? fallbackWindow : game;
    if (inputWin) {
        SDL_StartTextInput(inputWin);
    }

    s_overlayState = (HostOverlayState){
        .open = 1,
        .row = SCREENSHOT_ROW_NOTE,
        .dirty = 1,
        .screenshot = 1,
        .save_shot = 0,
        .tag_index = 0,
        .osk_open = 0,
        .osk_row = 0,
        .osk_col = 0
    };
    Host_FormatBackgroundSummary(
        s_overlayState.bg_summary, sizeof(s_overlayState.bg_summary), &bg, room
    );

    while (s_overlayState.open) {
        if (useGpuOverlay) {
            Host_OverlayRefreshGPU(s_overlayGpuDevice, game, &s_overlayState);
            Psyz_VideoVSync(0);
        } else {
            Host_OverlayRenderFallback(
                fallbackRenderer,
                fallbackWindow,
                &s_overlayState,
                &fallbackTexture,
                &fallbackTexW,
                &fallbackTexH
            );
            SDL_Event event;
            if (SDL_WaitEventTimeout(&event, 20)) {
                Host_ProcessSettingsEvent(&s_overlayState, &event, game, fallbackWindow);
            }
        }
    }

    if (inputWin) {
        SDL_StopTextInput(inputWin);
    }

    int should_save = s_overlayState.save_shot;
    int quit = s_overlayState.quit;
    HostOverlayState finishedState = s_overlayState;
    s_overlayState = (HostOverlayState){0};

    if (should_save) {
        Host_SaveAndUploadScreenshot(&finishedState, rgb, frameW, frameH, &bg, room);
        Host_SaveOptions();
    }
    free(rgb);

    if (fallbackTexture != NULL) {
        SDL_DestroyTexture(fallbackTexture);
    }
    if (fallbackRenderer != NULL) {
        SDL_DestroyRenderer(fallbackRenderer);
    }
    if (fallbackWindow != NULL) {
        SDL_DestroyWindow(fallbackWindow);
    }

    SDL_ResetKeyboard();
    Psyz_PauseHostClock_SDL3(false);
    if (!paused) {
        Psyz_AudioUnpause();
    }
    if (quit) {
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&event);
    }
}

static struct { SDL_JoystickID id; int held; } host_screenshot_pads[16];

static bool Host_ScreenshotTriggerEvent(const SDL_Event *event, SDL_Window *game) {
    int key = host_options.keys[HOST_SCREENSHOT_BINDING];
    int button = host_options.buttons[HOST_SCREENSHOT_BINDING];
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        if (key == HOST_UNBOUND_KEY || (int)event->key.scancode != key) return false;
        if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
            Host_TakeScreenshot(game);
        }
        return true;
    }
    if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        for (unsigned i = 0; i < 16; ++i)
            if (host_screenshot_pads[i].id == event->gdevice.which)
                host_screenshot_pads[i].id = host_screenshot_pads[i].held = 0;
        return false;
    }
    if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
        event->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (button < 0 || event->gbutton.button != button) return false;
        if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            Host_TakeScreenshot(game);
        }
        return true;
    }
    if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        int axis = button == SDL_GAMEPAD_BUTTON_COUNT ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                 : button == SDL_GAMEPAD_BUTTON_COUNT + 1 ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : -1;
        if (axis < 0 || event->gaxis.axis != axis) return false;
        SDL_JoystickID device = event->gaxis.which;
        int was_held = 0;
        unsigned slot = 16;
        for (unsigned i = 0; i < 16; ++i) {
            if (host_screenshot_pads[i].id == device) {
                was_held = host_screenshot_pads[i].held;
                slot = i;
                break;
            }
        }
        int held = event->gaxis.value > (was_held ? 8000 : 16000);
        if (slot == 16 && held) {
            for (unsigned i = 0; i < 16; ++i) {
                if (!host_screenshot_pads[i].id) {
                    slot = i;
                    break;
                }
            }
        }
        if (slot < 16) {
            host_screenshot_pads[slot].id = held ? device : 0;
            host_screenshot_pads[slot].held = held;
        }
        if (held && !was_held) {
            Host_TakeScreenshot(game);
        }
    }
    return false;
}

static int Host_PadBindingHeld(SDL_Gamepad *pad, int binding) {
    if (!pad || binding < 0) return 0;
    if (binding == SDL_GAMEPAD_BUTTON_COUNT) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000;
    if (binding == SDL_GAMEPAD_BUTTON_COUNT + 1) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000;
    return binding < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(pad, (SDL_GamepadButton)binding);
}

static struct { SDL_JoystickID id; int held; } host_settings_pads[16];
static int host_settings_keys_held;

/* Both Settings inputs held (or the one bound) open the menu; the inputs still reach the game. */
static bool Host_SettingsBindingEvent(const SDL_Event *event, SDL_Window *game) {
    const int first = host_options.buttons[HOST_SETTINGS_BINDING];
    const int second = host_options.buttons[HOST_SETTINGS2_BINDING];
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        const int a = host_options.keys[HOST_SETTINGS_BINDING], b = host_options.keys[HOST_SETTINGS2_BINDING];
        const bool *keys = SDL_GetKeyboardState(NULL);
        int held;
        if (a == HOST_UNBOUND_KEY && b == HOST_UNBOUND_KEY) return false;
        if ((int)event->key.scancode != a && (int)event->key.scancode != b) return false;
        held = (a == HOST_UNBOUND_KEY || keys[a]) && (b == HOST_UNBOUND_KEY || keys[b]);
        if (held && !host_settings_keys_held && event->type == SDL_EVENT_KEY_DOWN) {
            host_settings_keys_held = 1;
            Host_Settings(game);
            return true;
        }
        host_settings_keys_held = held;
        return false;
    }
    if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        for (unsigned i = 0; i < 16; ++i)
            if (host_settings_pads[i].id == event->gdevice.which) host_settings_pads[i].id = host_settings_pads[i].held = 0;
        return false;
    }
    SDL_JoystickID device;
    if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (event->gbutton.button != first && event->gbutton.button != second) return false;
        device = event->gbutton.which;
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        const int trigger = event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? SDL_GAMEPAD_BUTTON_COUNT
                          : event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? SDL_GAMEPAD_BUTTON_COUNT + 1 : -1;
        if (trigger < 0 || (trigger != first && trigger != second)) return false;
        device = event->gaxis.which;
    } else return false;
    if (first < 0 && second < 0) return false;
    SDL_Gamepad *pad = SDL_GetGamepadFromID(device);
    const int held = (first < 0 || Host_PadBindingHeld(pad, first)) && (second < 0 || Host_PadBindingHeld(pad, second));
    unsigned slot;
    for (slot = 0; slot < 16; ++slot) if (host_settings_pads[slot].id == device) break;
    if (slot == 16)
        for (slot = 0; slot < 16; ++slot) if (!host_settings_pads[slot].id) break;
    if (slot == 16) return false;
    const int was = host_settings_pads[slot].held;
    host_settings_pads[slot].id = device;
    host_settings_pads[slot].held = held;
    if (held && !was) {
        Host_Settings(game);
        /* The modal menu consumes releases and may change these bindings or
         * disconnect the pad. Refresh the latch before the next event batch;
         * otherwise two freshly pumped presses can look like the old hold. */
        pad = SDL_GetGamepadFromID(device);
        const int current_first = host_options.buttons[HOST_SETTINGS_BINDING];
        const int current_second = host_options.buttons[HOST_SETTINGS2_BINDING];
        host_settings_pads[slot].id = pad ? device : 0;
        host_settings_pads[slot].held = pad && (current_first >= 0 || current_second >= 0) &&
            (current_first < 0 || Host_PadBindingHeld(pad, current_first)) &&
            (current_second < 0 || Host_PadBindingHeld(pad, current_second));
        return true;
    }
    return false;
}

#ifndef PE_PS5
static void Host_Setup(SDL_Window *game) {
    host_setup_mode = 1;
    for (;;) {
        host_open_mods = 0;
        Host_Settings(game);
#ifdef PE_MODS
        if (host_open_mods && pe_mod_panel_open()) continue;
#endif
        break;
    }
    host_open_mods = 0;
    host_setup_mode = 0;
}
#endif

static bool Host_SettingsEvent(const SDL_Event *event) {
#ifdef PE_PS5_GPU_NATIVE
    if(s_install.active)return Host_InstallerEvent(event)!=0;
#endif
    SDL_Window *game = Psyz_GetWindow_SDL3();
#ifndef PE_PS5
    if (host_setup_pending && game && !s_overlayState.open) {
        host_setup_pending = 0;
        Host_Setup(game);
    }
#endif
#if PE_NATIVE_STATE_CPU_COMPONENTS
    if(!s_overlayState.prompt&&!s_overlayState.capturing_binding && Host_StateChord(event))return true;
#endif
    if (s_overlayState.open) {
        if (event->type == SDL_EVENT_WINDOW_RESIZED ||
            event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            event->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
            event->type == SDL_EVENT_GAMEPAD_ADDED ||
            event->type == SDL_EVENT_GAMEPAD_REMOVED) {
            s_overlayState.dirty = 1;
            return false;
        }
        Host_ProcessSettingsEvent(&s_overlayState, event, game, NULL);
        return true;
    }
    if (game && event->type == SDL_EVENT_WINDOW_FOCUS_LOST &&
        event->window.windowID == SDL_GetWindowID(game)) {
        return Host_FocusLost(game);
    }
#ifdef PE_PS5
    if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
        (event->gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK ||
         event->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
        SDL_Gamepad *pad = SDL_GetGamepadFromID(event->gbutton.which);
        if (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK) &&
            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
            Host_Settings(game);
            return true;
        }
    }
#endif
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_ESCAPE) {
        if (!event->key.repeat) {
            Host_Settings(game);
        }
        return true;
    }
#if HOST_CARD_IMPORT_UI
    /* A memory card or save dropped on the window: the import panel opens over the paused game. */
    if (event->type == SDL_EVENT_DROP_FILE && event->drop.data && game) {
        SDL_strlcpy(host_import_drop, event->drop.data, sizeof(host_import_drop));
        Host_Settings(game);
        return true;
    }
#endif
    if (Host_SettingsBindingEvent(event, game)) {
        return true;
    }
    if (Host_ScreenshotTriggerEvent(event, game)) {
        return true;
    }
    return Host_SpeedHoldEvent(event);
}

static void Host_InstallSettingsOverlay(void) {
    static int installed;if(installed)return;installed=1;
    s_prevOverlayInit = Psyz_OverlayInit_SDL3GPU(Host_OverlayInitGPU);
    s_prevOverlayRender = Psyz_OverlayRender_SDL3GPU(Host_OverlayRenderGPU);
    s_prevOverlayDestroy = Psyz_OverlayDestroyCB(Host_OverlayDestroyGPU);
    Psyz_SetOverlayEventFilter_SDL3(Host_SettingsEvent);
}

#ifdef PE_PS5_GPU_NATIVE
#include "installer/pe_native_install_ui.h"

/* Explicit in-session asset setup, reusing the existing controller browser and
 * validated read-only subset adapter. The caller already owns the paused menu. */
static void Host_CharacterPackAction(int choose){
    static char status[256];
    if(s_install.active)return;
    HostOverlayState previous=s_overlayState;memset(&s_install,0,sizeof s_install);s_install.active=1;
    SDL_strlcpy(s_install.characters,Psyz_GpuHdModelsRoot(),sizeof s_install.characters);
    s_overlayState.installer=1;s_overlayState.dirty=1;
    int selected=1;
    if(choose){
        if(!pe_install_character_pack_hint(s_install.characters))InstallFindCharacters();
        InstallBrowse(4);
        while(!s_install.cancel&&s_install.phase==PE_IV_BROWSER)InstallFrame();
        selected=s_install.browser_selected&&!s_install.cancel;
    }
    int committed=0;status[0]=0;
    if(selected&&!s_install.cancel){
        s_install.phase=PE_IV_PROGRESS;s_overlayState.dirty=1;InstallFrame();
        if(InstallCheckCharacters(s_install.characters,NULL)&&!s_install.cancel){
            if(Psyz_GpuReloadHdModels(s_install.characters)==0){
                SDL_strlcpy(host_options.hd_model_directory,s_install.characters,sizeof host_options.hd_model_directory);
                int saved=Host_SaveOptions();committed=1;
                if(!saved)SDL_strlcpy(status,"Character pack reloaded for this launch; settings could not be saved",sizeof status);
                else SDL_strlcpy(status,host_options.hd_models?"Character pack checked and reloaded; waiting for exact matches":"Character pack checked and reloaded; HD models remain Off",sizeof status);
            }else SDL_strlcpy(status,"Character pack reload failed; previous pack retained",sizeof status);
        }else if(!s_install.cancel)SDL_strlcpy(status,s_install.status[0]?s_install.status:"Choose a valid USB native character texture folder",sizeof status);
    }
    if(!status[0])SDL_strlcpy(status,"Character pack check cancelled; previous pack retained",sizeof status);
    SDL_Log("[HD models setup] choose=%d committed=%d requested=%d root=%s result=%s",choose,committed,host_options.hd_models,host_options.hd_model_directory,status);
    s_install.active=0;s_overlayState=previous;s_overlayState.status=status;s_overlayState.dirty=1;SDL_ResetKeyboard();pe_toast(status);
}

#endif

#define STATE_FLAG_IMAGE_BUSY 0x00100000U
#define STATE_FLAG_READY 0x00000100U

/* The main loop cannot go on (usually the disc image could not be read). This is
 * no crash, so there is no crash report: the reason goes to the log, and
 * Host_TellStop shows it once the game is shut down. */
static char host_stop_reason[160];
static void Host_StopGame(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(host_stop_reason, sizeof(host_stop_reason), format, args);
    va_end(args);
    fprintf(stderr, "%s\n", host_stop_reason);
}

#ifndef PE_PS5_GPU_NATIVE
static void Host_TellStop(int interactive) {
    char log[4096] = "", message[5200];
    if (!host_stop_reason[0] || !interactive) return;
    int kept = CrashReport_KeepLog(log, sizeof(log));
    snprintf(message, sizeof(message),
             "Sorry, the game had to close: it could not load what comes next.\n\n"
             "Error: %s\n\n"
             "The usual reason is a disc image that is incomplete or can no longer be read. "
             "Copy both disc images to this computer's own drive again, then continue from your last save.%s%s",
             host_stop_reason, kept ? "\n\nIf it happens again, please send us this file on Discord:\n" : "", log);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Parasite Eve", message, NULL);
}
#endif

#ifndef PE_HOST_SETTINGS_TEST
/* Appends to a crash report section; text past its end is dropped. */
static void Host_CrashAppend(char *out, size_t size, size_t *used, const char *format, ...) {
    if (*used >= size) return;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(out + *used, size - *used, format, args);
    va_end(args);
    if (n > 0) *used += (size_t)n < size - *used ? (size_t)n : size - *used - 1;
}

/* The staff roll played in silence: say why, without stopping the game before its Clear Data save. */
static void Host_CreditsMusicLost(void) {
    fprintf(stderr, "Credits music could not be read from Disc 2 (XASTREAM/CREDITS.XA)\n");
    CrashReport_KeepLog(NULL, 0);
#if defined(PE_MODS) && !defined(PE_PS5)
    pe_toast("The credits music could not be read. Your Disc 2 image may be incomplete.");
#endif
}

/* File name only: reports are shared, and folders can hold the user's name. */
static const char *Host_CrashFileName(const char *path) {
    const char *name = path;
    for (const char *s = path; *s; ++s) {
        if (*s == '/' || *s == '\\') name = s + 1;
    }
    return *name ? name : "(not set)";
}

/* Crash report: what the game was doing and every desktop setting. Runs
 * inside the crash handler, so it only reads values. */
static void Host_DescribeCrash(char *out, size_t size) {
    const unsigned token = (unsigned)g_SceneDispatchToken;
    const int room = Host_CrashRoom();
    const unsigned speed = Psyz_VideoGetSpeed();
    size_t used = 0;
    out[0] = 0;
    Host_CrashAppend(out, size, &used,
                     "Game: room %d, scene token 0x%08X (current 0x%08X), disc %u, VBlank %u, game frame %u\r\n"
                     "Game state: flags 0x%08X / 0x%08X, %s\r\n"
                     "Aya: HP %u/%u, level %u, EXP %u\r\n"
                     "Story: day %d on the save card (progress %u), story day %d (next %d), day flags 0x%02X\r\n",
                     room, token, (unsigned)g_SceneDispatchCur, (unsigned)g_PeImageMountFlags,
                     (unsigned)g_BootHostVBlankCount, g_GlobalFrameCounter[0],
                     (unsigned)g_GameStateFlags, (unsigned)g_GameStateFlagsWord,
                     (g_GameStateFlags & 2) ? "in battle" : "not in battle",
                     (unsigned)g_AyaSaveState.current_hp, (unsigned)g_AyaSaveState.max_hp,
                     (unsigned)g_AyaSaveState.level + 1u, (unsigned)g_AyaSaveState.total_exp,
                     Save_ClassifyPlaytime((int)g_PlayTimeFrameCounter), (unsigned)g_PlayTimeFrameCounter,
                     g_GameState.current_story_day, g_GameState.pending_story_day,
                     (unsigned)g_GameState.story_day_flags);
    if (speed > 1) {
        Host_CrashAppend(out, size, &used, "Speed-up: ON at the crash, the game was running at %ux\r\n", speed);
    } else {
        Host_CrashAppend(out, size, &used, "Speed-up: off at the crash (normal speed)\r\n");
    }

    /* The same names as the settings screen (settings_overlay.h). */
    Host_CrashAppend(out, size, &used,
                     "\r\n== Settings ==\r\n"
                     "Settings file: %s\r\n"
#ifdef PE_PS5
                     "Graphics: requested CPU geometry %ux (last prepared %ux), fullscreen %s, aspect ratio %s, "
#else
                     "Graphics: render resolution %ux (renderer %ux), fullscreen %s, aspect ratio %s, "
#endif
                     "dithering %s, geometry correction %s, antialiasing %s, model textures %s, "
                     "dynamic lighting %s, effect geometry %s, VSync %s\r\n"
                     "Audio: master volume %u%%\r\n"
                     "Controls: speed-up %ux while %s, field run threshold %u\r\n"
                     "Discs: disc 1 %s, disc 2 %s\r\n",
                     host_options.enabled && *host_options.user_file ? Host_CrashFileName(host_options.user_file)
                                                                      : "none (defaults, not saved)",
                     host_options.scale,
#ifdef PE_PS5
                     Psyz_CpuGeometryEffective(),
#else
                     Psyz_VideoGetInternalResolution(),
#endif
                     kSwitchNames[host_options.fullscreen != 0],
                     kAspectNames[host_options.aspect != 0], kDitherNames[host_options.dither != 0],
                     kSwitchNames[host_options.geometry_correction != 0], kAntialiasNames[host_options.antialiasing != 0],
                     kFilterNames[host_options.model_filtering != 0],
                     kSwitchNames[host_options.dynamic_lighting != 0],
                     kSwitchNames[host_options.effect_geometry_correction != 0],
                     host_options.vsync == HOST_VSYNC_ON ? "On" : host_options.vsync == HOST_VSYNC_OFF ? "Off" : "Auto",
                     host_options.volume, host_options.speed_factor,
                     host_options.speed_toggle ? "toggled on" : "held",
                     host_options.analog_run_threshold, Host_CrashFileName(host_options.discs[0]),
                     Host_CrashFileName(host_options.discs[1]));
    Host_CrashAppend(out, size, &used, "Keyboard:");
    for (unsigned i = 0; i < HOST_BINDING_COUNT; ++i) {
        const int key = host_options.keys[i];
        const char *name = key != HOST_UNBOUND_KEY ? SDL_GetScancodeName((SDL_Scancode)key) : NULL;
        Host_CrashAppend(out, size, &used, "%s %s = %s", i ? "," : "", host_button_names[i],
                         name && *name ? name : "none");
    }
    Host_CrashAppend(out, size, &used, "\r\nController:");
    for (unsigned i = 0; i < HOST_BINDING_COUNT; ++i) {
        const int button = host_options.buttons[i];
        const char *name = button == SDL_GAMEPAD_BUTTON_COUNT       ? "Left trigger"
                           : button == SDL_GAMEPAD_BUTTON_COUNT + 1 ? "Right trigger"
                           : button != HOST_UNBOUND_BUTTON ? SDL_GetGamepadStringForButton((SDL_GamepadButton)button)
                                                           : NULL;
        Host_CrashAppend(out, size, &used, "%s %s = %s", i ? "," : "", host_button_names[i],
                         name && *name ? name : "none");
    }
    Host_CrashAppend(out, size, &used, "\r\n");
}

/* Crash report room snapshot: what a save made at the start of the current
 * room would hold, file offsets 0x100 up to the checksum at 0x1C8C (Aya,
 * items, key items, equipment, storage, then script variables, day and Aya's
 * battle record), and with mods the save's free tail from 0x1C90 and the
 * companion file's sections (each mod's per-save data, packed from memory with
 * no mod code running, one checksum over all of it; PE Restore publishes the
 * companion with the rebuilt save). Taken whole each time a room
 * starts outside a battle, on the game thread, so a save can be rebuilt from
 * any report and the crash handler only copies it out. Two copies: a crash
 * while one is being taken reports the other, never a part of one.
 * Save_BuildHeader fills the header fields as the save menu does; the game's
 * own copy of them is put back afterwards. Save_SerializeTailData refuses when
 * Aya's two record links are not the saved records, which only a damaged
 * record does, so those links are set back for the copy and restored. */
typedef struct HostRoomSnapshot {
    u8 data[0x12E4 + 0x8A8];
#ifdef PE_MODS
    PeModRecoverySnapshot recovery;
#endif
    int room, story_day, links_fixed;
    u32 vblank;
} HostRoomSnapshot;

static HostRoomSnapshot host_room_snapshots[2];
static SDL_AtomicInt host_room_snapshot = {-1}; /* the complete copy, -1: none yet */
#ifdef PE_MODS
static unsigned host_room_snapshots_skipped; /* rooms since then whose mods' data couldn't be taken */
#endif

static void Host_TakeRoomSnapshot(void) {
    static SaveRuntimeState header;
    if (g_GameStateFlags & 2) return; /* a battle: the room's own snapshot stays */
    HostRoomSnapshot *snapshot = &host_room_snapshots[SDL_GetAtomicInt(&host_room_snapshot) == 0];

    memcpy(&header, &g_SaveRuntimeState, sizeof(header));
    Save_BuildHeader();
    memcpy(snapshot->data, &g_SaveRuntimeState, 0x12E4);
    memcpy(&g_SaveRuntimeState, &header, sizeof(header));

    u8 *cursor = g_SaveIoCursor;
    BattleStateTail *action = g_AyaBattleState.action;
    BattleAttributes *attributes = g_AyaBattleState.attributes;
    snapshot->links_fixed = (action && action != &g_SavedBattleStateTail) ||
                            (attributes && attributes != &g_BattleEquipStateBlock);
    if (snapshot->links_fixed) {
        g_AyaBattleState.action = &g_SavedBattleStateTail;
        g_AyaBattleState.attributes = &g_BattleEquipStateBlock;
    }
    g_SaveIoCursor = snapshot->data + 0x12E4;
    const int have_tail = Save_SerializeTailData() == 0;
    g_SaveIoCursor = cursor;
    g_AyaBattleState.action = action;
    g_AyaBattleState.attributes = attributes;
    if (!have_tail) return;
#ifdef PE_MODS
    /* Never publish new native bytes with absent or stale companion state: while a complete
     * snapshot exists, it stays when this room's mods' data can't be taken (mod code running, a
     * purchase in flight, mods' data over capacity). With none to keep, the native bytes are still
     * published, marked as having no mods' data (version 0), so a report can always rebuild the game's own save. */
    if (pe_mod_snapshot_recovery(snapshot->data, sizeof(snapshot->data), &snapshot->recovery) < 0) {
        const int current = SDL_GetAtomicInt(&host_room_snapshot);
        if (current >= 0 && host_room_snapshots[current].recovery.version) {
            ++host_room_snapshots_skipped;
            return;
        }
        snapshot->recovery.version = 0;
        snapshot->recovery.companion_size = 0;
    } else {
        host_room_snapshots_skipped = 0;
    }
#endif
    snapshot->room = Host_CrashRoom();
    snapshot->story_day = g_GameState.current_story_day;
    snapshot->vblank = g_BootHostVBlankCount;
    SDL_SetAtomicInt(&host_room_snapshot,(int)(snapshot - host_room_snapshots));
}

/* --test-save-after: the save menu's save to memory card 1, slot 1, without
 * the menu: Save_BuildHeader, then Save_BuildCardFile (the save data, every
 * mod's save write handler, the checksum) on the path the menu formats for an
 * empty card's first slot, written whole to that card file. Only in the free
 * field (no battle, event, menu or movie), where a phone is used. The game's
 * own header fields and Aya's record links are put back as for the room
 * snapshot above. */
static int Host_TestSave(void) {
    static SaveRuntimeState header;
    char path[0x20], target[4096], temporary[4120];
    if ((g_GameStateFlags & 0x2006u) || (g_GameStateFlagsWord & 0xB600u) ||
        g_GameState.scene_audio.tracks.movie_active)
        return 0;
    BattleStateTail *action = g_AyaBattleState.action;
    BattleAttributes *attributes = g_AyaBattleState.attributes;
    const int transfer = D_800A5D50;
    memcpy(&header, &g_SaveRuntimeState, sizeof(header));
    Save_BuildHeader();
    if (action && action != &g_SavedBattleStateTail) g_AyaBattleState.action = &g_SavedBattleStateTail;
    if (attributes && attributes != &g_BattleEquipStateBlock) g_AyaBattleState.attributes = &g_BattleEquipStateBlock;
    snprintf(path, sizeof(path), g_MemCardFilenameFormatPtr, 0, '0', 'A');
    const int built = Save_BuildCardFile(path);
    g_AyaBattleState.action = action;
    g_AyaBattleState.attributes = attributes;
    memcpy(&g_SaveRuntimeState, &header, sizeof(header));
    D_800A5D50 = transfer;
    Psyz_AdjustPath(target, path, sizeof(target));
    snprintf(temporary, sizeof(temporary), "%s.tmp", target);
    SDL_IOStream *io = built < 0 ? NULL : SDL_IOFromFile(temporary, "wb");
    int ok = io && SDL_WriteIO(io, g_MemCardFileBuffer, sizeof(g_MemCardFileBuffer)) == sizeof(g_MemCardFileBuffer);
    if (io && !SDL_CloseIO(io)) ok = 0;
    if (ok) {
#ifdef PE_MODS
        ok = pe_mod_save_publish(temporary, target);
        if (ok) pe_mod_save_committed(target);
#else
        SDL_RemovePath(target);
        ok = SDL_RenamePath(temporary, target);
#endif
    }
#ifdef PE_MODS
    /* As the save menu does: a failed save must not leave a staged companion behind. */
    if (!ok) pe_mod_save_cancelled();
#endif
    if (!ok) SDL_RemovePath(temporary);
    fprintf(stderr, "Test save: %s %s at VBlank %u\n", ok ? "wrote" : built < 0 ? "refused" : "failed to write",
            target, (unsigned)g_BootHostVBlankCount);
    fflush(stderr);
    return 1;
}

static void Host_CrashHex(char *out, size_t size, size_t *used, const u8 *data, size_t count, unsigned address) {
    for (size_t i = 0; i < count && *used + 1 < size; ++i) {
        const char *end = i % 32 == 31 || i + 1 == count ? "\r\n" : "";
        if (i % 32) {
            Host_CrashAppend(out, size, used, " %02X%s", data[i], end);
        } else {
            Host_CrashAppend(out, size, used, "%04X: %02X%s", address + (unsigned)i, data[i], end);
        }
    }
}

static void Host_DescribeSaveData(char *out, size_t size) {
    const int index = SDL_GetAtomicInt(&host_room_snapshot);
    size_t used = 0;
    out[0] = 0;
    Host_CrashAppend(out, size, &used, "\r\n== Room snapshot ==\r\n");
    if (index < 0) {
        Host_CrashAppend(out, size, &used, "None: no room had started yet, so there is no save data.\r\n");
        return;
    }
    const HostRoomSnapshot *snapshot = &host_room_snapshots[index];
    Host_CrashAppend(out, size, &used,
                     "Taken when room %d started, story day %d, %u seconds before the crash. The save data below "
                     "is all from that moment.\r\n%s",
                     snapshot->room, snapshot->story_day, (unsigned)((g_BootHostVBlankCount - snapshot->vblank) / 60u),
                     snapshot->links_fixed ? "Note: Aya's battle record links were damaged; written as the saved records.\r\n" : "");
    Host_CrashAppend(out, size, &used, "\r\n== Save data (save file bytes from 0x0100) ==\r\n");
    Host_CrashHex(out, size, &used, snapshot->data, sizeof(snapshot->data), 0x100u);
#ifdef PE_MODS
    Host_CrashAppend(out, size, &used, "\r\n== Save tail (save file bytes from 0x1C90) ==\r\n");
    if (!snapshot->recovery.version) {
        Host_CrashAppend(out, size, &used,
                         "Not available: the mods' save data could not be taken when the room started.\r\n");
        return;
    }
    Host_CrashHex(out, size, &used, snapshot->recovery.card + 0x1C90, 0x2000 - 0x1C90, 0x1C90u);
    Host_CrashAppend(out, size, &used,
                     "\r\n== Mod recovery snapshot v1 ==\r\n"
                     "Native bytes: %u\r\nTail bytes: %u\r\nCompanion bytes: %u\r\nSnapshot CRC32: %08X\r\n",
                     (unsigned)sizeof(snapshot->data), 0x2000u - 0x1C90u, snapshot->recovery.companion_size,
                     snapshot->recovery.checksum);
    if (host_room_snapshots_skipped) {
        Host_CrashAppend(out, size, &used,
                         "Note: this is the last complete snapshot; the mods' data of %u newer room(s) could not be taken.\r\n",
                         host_room_snapshots_skipped);
    }
    if (snapshot->recovery.companion_size) {
        Host_CrashAppend(out, size, &used, "\r\n== Mod companion (PEEX v1, snapshot bytes from 0x0000) ==\r\n");
        Host_CrashHex(out, size, &used, snapshot->recovery.companion, snapshot->recovery.companion_size, 0);
    }
#endif
}

/* Select portable storage before any preferences, cards, mods or installer
 * paths are initialized. An explicit PE_CONFIG_HOME remains authoritative.
 * RecompLauncher passes its data folder as RECOMPLAUNCHER_DATA; it wins over
 * portable.txt, but not over --portable. */
static int Host_ConfigurePortable(int *argc, char **argv) {
#if !defined(PE_PS5) && !defined(__ANDROID__)
    int requested = 0, count = 1;
    for (int i = 1; i < *argc; ++i) {
        if (!strcmp(argv[i], "--portable")) requested = 1;
        else argv[count++] = argv[i];
    }
    *argc = count; argv[count] = NULL;
    const char *override = SDL_getenv("PE_CONFIG_HOME");
    const char *launcher = SDL_getenv("RECOMPLAUNCHER_DATA");
    if (!requested && !(override && *override) && launcher && *launcher) {
        if (!SDL_CreateDirectory(launcher) ||
            !SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PE_CONFIG_HOME", launcher, true)) {
            fprintf(stderr, "Cannot prepare the launcher's data folder: %s\n", SDL_GetError());
            return 0;
        }
        return 1;
    }
    char directory[4096], marker[4096], data[4096];
    if (!Host_PortableRoot(directory, sizeof(directory))) return !requested;
    int n = snprintf(marker, sizeof(marker), "%s/portable.txt", directory);
    if (n < 0 || (size_t)n >= sizeof(marker)) return 0;
    SDL_PathInfo info;
    requested |= SDL_GetPathInfo(marker, &info) && info.type == SDL_PATHTYPE_FILE;
    if (!requested || (override && *override)) return 1;
    n = snprintf(data, sizeof(data), "%s/userdata", directory);
    if (n < 0 || (size_t)n >= sizeof(data) || !SDL_CreateDirectory(data) ||
        !SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PE_CONFIG_HOME", data, true)) {
        fprintf(stderr, "Cannot prepare portable storage beside the application: %s\n", SDL_GetError());
        return 0;
    }
    host_portable_active = 1;
#else
    (void)argc; (void)argv;
#endif
    return 1;
}

#if !defined(PE_PS5) && !defined(__ANDROID__)
/* Save import from the command line (save import design, step 3): the same import, plan and
 * journal the import screen will use, with no window or disc. */
static int Host_CardRoot(char *out, size_t size) {
    const char *override = SDL_getenv("PE_CONFIG_HOME");
    int n;
    if (override && *override) n = snprintf(out, size, "%s/memory-cards", override);
    else {
#if defined(__linux__) && !defined(__ANDROID__)
        const char *xdg = SDL_getenv("XDG_CONFIG_HOME"), *home = SDL_getenv("HOME");
        if (xdg && *xdg) n = snprintf(out, size, "%s/parasite-eve/memory-cards", xdg);
        else if (home) n = snprintf(out, size, "%s/.config/parasite-eve/memory-cards", home);
        else return 0;
#else
        char *pref = SDL_GetPrefPath("", "Parasite Eve");
        if (!pref) return 0;
        n = snprintf(out, size, "%smemory-cards", pref);
        SDL_free(pref);
#endif
    }
    return n > 0 && (size_t)n < size;
}

static void Host_CardPrintPlan(const CardImportSource *source, const CardPlan *plan, int done) {
    for (int i = 0; i < plan->count; ++i) {
        const CardPlanItem *item = &plan->items[i];
        const char *name = source->candidates[item->candidate].name;
        printf("  %-20s  ", *name ? name : "(no name)");
        if (item->verdict == CARD_OK)
            printf("%s Card %d, Slot %c\n", done ? "added to" : "would go to", item->card + 1, 'A' + item->letter);
        else if (item->verdict == CARD_ALREADY_THERE)
            printf("skipped: already on Card %d, Slot %c\n", item->card + 1, 'A' + item->letter);
        else printf("skipped: %s\n", CardVerdict_Text(item->verdict));
        if (item->notes & CARD_NOTE_DIRECTORY) printf("  %20s  note: %s\n", "", CardPlan_NoteText(CARD_NOTE_DIRECTORY));
    }
}

static int Host_CardList(const CardStore *store) {
    static char ids[50][CARD_OP_ID_SIZE];
    CardSlots usa, japan;
    CardStore_Scan(store, &g_CardProfileUsa, &usa);
    CardStore_Scan(store, &g_CardProfileJapan, &japan);
    printf("Memory cards: %s\n", store->root);
    for (int card = 0; card < CARD_PORTS; ++card) {
        printf("  Card %d:", card + 1);
        int any = 0;
        for (int letter = 0; letter < CARD_SLOTS; ++letter)
            if (usa.used[card][letter] || japan.used[card][letter]) { printf(" %c", 'A' + letter); any = 1; }
        printf("%s\n", any ? "" : " empty");
    }
    CardOp *op = SDL_malloc(sizeof(*op));
    int count = op ? CardJournal_List(store, ids, 50) : 0;
    printf("History (newest first):%s\n", count ? "" : " none");
    for (int i = 0; i < count; ++i) {
        int loaded = CardJournal_Load(store, ids[i], op);
        if (loaded < 0) { printf("  %s  (from a newer version)\n", ids[i]); continue; }
        if (!loaded) { printf("  %s  (unreadable)\n", ids[i]); continue; }
        int saves = 0;
        for (int f = 0; f < op->count; ++f) saves += !op->files[f].replaced;
        printf("  %s  %s, %s, %d save%s  %s\n", op->id, op->kind, CardJournal_StateText(op->state),
               saves, saves == 1 ? "" : "s", op->source);
    }
    SDL_free(op);
    return EXIT_SUCCESS;
}

/* --card history (restore == NULL) and --card restore 1A/<version file>. Both releases' saves. */
static int Host_CardHistoryCli(CardStore *store, const char *restore) {
    static const CardProfile *const profiles[] = {&g_CardProfileUsa, &g_CardProfileJapan};
    CardVersion *versions = SDL_calloc(CARD_HISTORY_MAX, sizeof(CardVersion));
    int listed = 0, code = EXIT_FAILURE;
    if (!versions) return EXIT_FAILURE;
    if (CardStore_Lock(store) == CARD_LOCK_OK) { CardJournal_Recover(store); CardStore_Unlock(store); }
    for (size_t p = 0; p < sizeof(profiles) / sizeof(profiles[0]); ++p) {
        int count = CardHistory_List(store, profiles[p], versions, CARD_HISTORY_MAX);
        for (int i = 0; i < count; ++i) {
            const CardVersion *v = &versions[i];
            char name[80];
            snprintf(name, sizeof(name), "%d%c/%s", v->card + 1, 'A' + v->letter, v->file);
            if (!restore) {
                if (!listed++) printf("Earlier saves kept for each slot, newest first (restore with --card restore <name>):\n");
                printf("  %-44s %s  %s\n", name, profiles[p]->release, v->title[0] ? v->title : v->name);
                continue;
            }
            if (strcmp(name, restore)) continue;
            char id[CARD_OP_ID_SIZE];
            switch (CardHistory_Restore(store, profiles[p], v, id)) {
            case CARD_RESTORE_OK:
                printf("Restored Card %d, Slot %c. The save it replaced was kept; to switch back: --card undo %s\n",
                       v->card + 1, 'A' + v->letter, id);
                code = EXIT_SUCCESS;
                break;
            case CARD_RESTORE_SAME: printf("Card %d, Slot %c already holds this save; nothing was changed.\n", v->card + 1, 'A' + v->letter); code = EXIT_SUCCESS; break;
            case CARD_RESTORE_BUSY: fprintf(stderr, "The memory cards are busy; try again in a moment.\n"); break;
            case CARD_RESTORE_NOT_FOUND: fprintf(stderr, "That version is gone. See --card history.\n"); break;
            default: fprintf(stderr, "The restore failed; nothing was changed.\n"); break;
            }
            SDL_free(versions);
            return code;
        }
    }
    SDL_free(versions);
    if (restore) { fprintf(stderr, "No kept save %s. See --card history.\n", restore); return EXIT_FAILURE; }
    if (!listed) printf("No earlier saves kept yet. When the game saves over a slot, the old save is kept here.\n");
    return EXIT_SUCCESS;
}

static int Host_CardCli(int argc, char **argv) {
    static const char usage[] =
        "Usage: --card import <file> [--dry-run] [--to 1|2] [--release usa|japan]\n"
        "       --card undo <operation>\n"
        "       --card list\n"
        "       --card history\n"
        "       --card restore <version>\n"
        "       --card export 1|2 <file.mcd>\n"
        "Imports never overwrite a save. Every import and restore can be undone; see --card list for operations.\n"
        "--card history lists the earlier saves kept for each slot; restore one by the name it shows (1A/...).\n";
    char root[4096];
    CardStore store;
    if (argc < 1) { fputs(usage, stderr); return EXIT_FAILURE; }
    if (!Host_CardRoot(root, sizeof(root)) || !CardStore_Init(&store, root)) {
        fprintf(stderr, "Cannot open the memory card folder.\n");
        return EXIT_FAILURE;
    }
    if (!strcmp(argv[0], "list") && argc == 1) {
        if (CardStore_Lock(&store) == CARD_LOCK_OK) { CardJournal_Recover(&store); CardStore_Unlock(&store); }
        return Host_CardList(&store);
    }
    if (!strcmp(argv[0], "undo") && argc == 2) {
        CardOp *op = SDL_calloc(1, sizeof(*op));
        if (!op) return EXIT_FAILURE;
        CardLockResult lock = CardStore_Lock(&store);
        if (lock != CARD_LOCK_OK) {
            fprintf(stderr, lock == CARD_LOCK_BUSY ? "The memory cards are busy; try again in a moment.\n"
                                                   : "Cannot lock the memory cards.\n");
            SDL_free(op);
            return EXIT_FAILURE;
        }
        CardJournal_Recover(&store);
        CardUndoResult result = CardJournal_Undo(&store, argv[1], op);
        CardStore_Unlock(&store);
        int code = EXIT_FAILURE;
        switch (result) {
        case CARD_UNDO_OK:
            printf("Undid %s (%s from %s):\n", op->id, op->kind, op->source);
            for (int i = 0; i < op->count; ++i) {
                const CardOpFile *f = &op->files[i];
                printf("  Card %d %s: %s\n", f->card + 1, f->name,
                       f->outcome == CARD_FILE_REMOVED ? "taken back (kept in the history folder)"
                       : f->outcome == CARD_FILE_RETURNED ? "put back"
                       : f->outcome == CARD_FILE_KEPT ? (f->replaced ? "left in the history folder: the slot is in use again"
                                                                     : "kept: it was saved over since")
                       : "already gone");
            }
            code = EXIT_SUCCESS;
            break;
        case CARD_UNDO_NOT_FOUND: fprintf(stderr, "No operation %s. See --card list.\n", argv[1]); break;
        case CARD_UNDO_NOT_DONE: fprintf(stderr, "Operation %s is already %s.\n", argv[1], CardJournal_StateText(op->state)); break;
        case CARD_UNDO_NEWER: fprintf(stderr, "Operation %s was made by a newer version; undo it there.\n", argv[1]); break;
        default: fprintf(stderr, "Could not undo %s; nothing that couldn't be taken back was changed.\n", argv[1]); break;
        }
        SDL_free(op);
        return code;
    }
    if (!strcmp(argv[0], "export") && argc == 3 && (!strcmp(argv[1], "1") || !strcmp(argv[1], "2"))) {
        uint8_t *image = SDL_malloc(CARD_IMAGE_SIZE);
        int card = argv[1][0] - '1', count = image ? CardTransfer_ExportImage(&store, card, image) : -1;
        if (count < 0) fprintf(stderr, "Cannot read Card %d.\n", card + 1);
        else if (!SDL_SaveFile(argv[2], image, CARD_IMAGE_SIZE)) { fprintf(stderr, "Cannot write %s.\n", argv[2]); count = -1; }
        else printf("Card %d: %d save%s written to %s (a raw memory card any PS1 emulator reads).\n",
                    card + 1, count, count == 1 ? "" : "s", argv[2]);
        SDL_free(image);
        return count < 0 ? EXIT_FAILURE : EXIT_SUCCESS;
    }
    if ((!strcmp(argv[0], "history") && argc == 1) || (!strcmp(argv[0], "restore") && argc == 2))
        return Host_CardHistoryCli(&store, argc == 2 ? argv[1] : NULL);
    if (strcmp(argv[0], "import") || argc < 2) { fputs(usage, stderr); return EXIT_FAILURE; }

    const char *file = argv[1];
    const CardProfile *profile = NULL;
    CardChoices choices = {NULL, -1};
    int dry_run = 0;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--dry-run")) dry_run = 1;
        else if (!strcmp(argv[i], "--to") && i + 1 < argc && (!strcmp(argv[i + 1], "1") || !strcmp(argv[i + 1], "2")))
            choices.card = argv[++i][0] - '1';
        else if (!strcmp(argv[i], "--release") && i + 1 < argc && !strcmp(argv[i + 1], "usa")) { profile = &g_CardProfileUsa; ++i; }
        else if (!strcmp(argv[i], "--release") && i + 1 < argc && !strcmp(argv[i + 1], "japan")) { profile = &g_CardProfileJapan; ++i; }
        else { fputs(usage, stderr); return EXIT_FAILURE; }
    }
    CardImportSource source;
    CardPlan *plan = SDL_calloc(1, sizeof(*plan));
    int loaded = plan ? CardImport_Load(file, &source) : 0;
    if (loaded <= 0) {
        fprintf(stderr, loaded < 0 ? "%s is not a memory card or save this version can read (.mcd, .mcr, .srm, .gme, .mcs, or a save file).\n"
                                   : "Cannot read %s.\n", file);
        CardImport_Free(&source);
        SDL_free(plan);
        return EXIT_FAILURE;
    }
    if (!profile) profile = CardImport_GuessProfile(&source);
    /* The journal records where the saves came from: whole, so it still means something later. */
    if (file[0] != '/' && !(file[0] && file[1] == ':')) {
        char *cwd = SDL_GetCurrentDirectory();
        if (cwd) snprintf(source.path, sizeof(source.path), "%s%s", cwd, file);
        SDL_free(cwd);
    }
    printf("%s: %d file%s, %s saves\n", file, source.count, source.count == 1 ? "" : "s", profile->release);
    int code = EXIT_SUCCESS;
    if (dry_run) {
        CardImport_Plan(&store, profile, &source, &choices, plan);
        Host_CardPrintPlan(&source, plan, 0);
        printf("Dry run: nothing was changed. %d save%s would be imported.\n", plan->imports, plan->imports == 1 ? "" : "s");
    } else {
        char id[CARD_OP_ID_SIZE];
        switch (CardImport_Apply(&store, profile, &source, &choices, plan, id)) {
        case CARD_IMPORT_DONE:
            Host_CardPrintPlan(&source, plan, 1);
            printf("Imported %d save%s. To take %s back: --card undo %s\n", plan->imports,
                   plan->imports == 1 ? "" : "s", plan->imports == 1 ? "it" : "them", id);
            break;
        case CARD_IMPORT_NOTHING:
            Host_CardPrintPlan(&source, plan, 0);
            printf("Nothing to import; nothing was changed.\n");
            break;
        case CARD_IMPORT_BUSY:
            fprintf(stderr, "The memory cards are busy; try again in a moment.\n");
            code = EXIT_FAILURE;
            break;
        default:
            fprintf(stderr, "The import failed; any save it had added was taken back.\n");
            code = EXIT_FAILURE;
            break;
        }
    }
    CardImport_Free(&source);
    SDL_free(plan);
    return code;
}
#endif

static void Host_PrintHelp(const char *program_name) {
    printf(
        "Usage: %s [--game <Disc 1 CUE/BIN/CHD>] [--disc <Disc 1 CUE/BIN/CHD>] [--disc2 <Disc 2 CUE/BIN/CHD>] [--choose-discs] "
        "[--geometry-correction 0|1] [--antialiasing 0|1] [--model-filtering 0|1] [--widescreen 0|1] [--frame-interpolation 0|1] "
        "[--dynamic-lighting 0|1] [--effect-geometry-correction 0|1] "
        "[--headless | --headless-gpu] [--internal-resolution 1..8] [--frame-limit N] [--control-at N] "
        "[--dump-vram PATH] [--dump-frame PATH] [--dump-audio PATH] [--pad-at VBLANK:BUTTON_MASK ...] "
        "[--test-crash-after N | --test-abort-after N] [--test-save-after N] [--test-ignore-hit-reactions] [--skip-intro]\n",
        program_name
    );
    printf("--download-backgrounds / --verify-backgrounds manage the optional HD pack without opening a window.\n");
#if !defined(PE_PS5) && !defined(__ANDROID__)
    printf("--card import <file> [--dry-run] [--to 1|2] / --card undo <operation> / --card list import\n"
           "emulator memory cards and saves without opening a window; imports never overwrite and can be undone.\n");
#endif
    printf("--portable or portable.txt beside the application keeps settings, cards and mods in its userdata directory. PE_CONFIG_HOME overrides this location.\n");
    printf("--game works like --disc for Disc 1 but keeps a saved Disc 2, so one launch argument is enough for a two-disc setup.\n");
    printf("Without --disc, opens a native multi-select CUE/BIN/CHD dialog. --choose-discs selects new images. ESC opens desktop settings.\n");
    printf("--setup opens the setup wizard (every settings page and the Mods menu) before the game starts, as on the first launch.\n");
    printf("--skip-intro starts at the title, without the publisher logo and the opening movie, as Escape > Graphics > Skip intro does.\n");
    printf("--headless uses native-resolution software rendering; --headless-gpu keeps the actual GPU window hidden and supports internal scaling.\n");
    printf("--dump-frame writes the rendered display as RGB888 PPM at each control/terminal boundary.\n");
    printf("--dump-audio writes stereo 44100 Hz signed-16-bit little-endian PCM; requires headless and PSYZ_AUDIO_CLOCK=video.\n");
    printf("Headless editor capture: lighting-export PATH writes the original posed Aya mesh and PATH.vram (requires --dump-vram).\n");
    printf("Headless control: --control-at N pauses for stdin commands: advance FRAMES BUTTON_MASK, mouse X Y move|left|right|middle|up|down FRAMES (at a 320x224 screen point), graphics PGXP AA FILTER (0/1; advances 8 blanks), or quit (requires --frame-limit).\n");
    printf("Headless fixtures only: --diagnostic-hp-at VBLANK:EXPECTED_HP:VALUE (requires --frame-limit; output is marked coverage-only)\n");
    printf("--test-crash-after N / --test-abort-after N crash on purpose at VBlank N to check the crash report (its path is printed).\n");
    printf("--test-ignore-hit-reactions lands every hit as a plain hit (no criticals or grazes), for route replays recorded that way.\n");
    printf("--test-save-after N saves to memory card 1, slot 1 at the first free field frame from VBlank N, as the save menu does (the file is printed).\n");
}

static int Host_ParsePadEventArg(const char *spec, int argc) {
    char *end = NULL;
    char *mask_end = NULL;
    errno = 0;
    unsigned long tick = strtoul(spec, &end, 10);
    if (!tick || tick > INT_MAX || errno || *end != ':') {
        fprintf(stderr, "Invalid input frame\n");
        return 0;
    }
    unsigned long buttons = strtoul(end + 1, &mask_end, 0);
    if (mask_end == end + 1 || *mask_end || errno || buttons > 65535 ||
        (g_BootHostPadEventCount && tick < g_BootHostPadEvents[g_BootHostPadEventCount - 1].vblank)) {
        fprintf(stderr, "Invalid input buttons/order\n");
        return 0;
    }
    if (!g_BootHostPadEvents) {
        /* There cannot be more events than command-line arguments. */
        g_BootHostPadEvents = calloc((size_t)argc, sizeof(*g_BootHostPadEvents));
        if (!g_BootHostPadEvents) {
            fprintf(stderr, "Cannot allocate input schedule\n");
            return 0;
        }
    }
    g_BootHostPadEvents[g_BootHostPadEventCount++] = (BootHostPadEvent){(u32)tick, (u16)buttons};
    return 1;
}

static int Host_ParseHealthEventArg(const char *cursor, int argc) {
    unsigned long values[3];
    for (unsigned field = 0; field < 3; ++field) {
        char *end = NULL;
        errno = 0;
        if (*cursor < '0' || *cursor > '9') {
            fprintf(stderr, "Invalid diagnostic HP event\n");
            return 0;
        }
        values[field] = strtoul(cursor, &end, 10);
        if (errno ||
            (field ? values[field] > USHRT_MAX : (!values[field] || values[field] > INT_MAX)) ||
            *end != (field == 2 ? '\0' : ':')) {
            fprintf(stderr, "Invalid diagnostic HP event\n");
            return 0;
        }
        cursor = end + 1;
    }
    if (g_BootHostHealthEventCount &&
        values[0] <= g_BootHostHealthEvents[g_BootHostHealthEventCount - 1].vblank) {
        fprintf(stderr, "Diagnostic HP events must have strictly increasing frames\n");
        return 0;
    }
    if (!g_BootHostHealthEvents) {
        g_BootHostHealthEvents = calloc((size_t)argc, sizeof(*g_BootHostHealthEvents));
        if (!g_BootHostHealthEvents) {
            fprintf(stderr, "Cannot allocate diagnostic HP schedule\n");
            return 0;
        }
    }
    g_BootHostHealthEvents[g_BootHostHealthEventCount++] = (BootHostHealthEvent){
        (u32)values[0],
        (u16)values[1],
        (u16)values[2]
    };
    return 1;
}

#ifndef PE_PS5
/* Portable mode: a "userdata" folder beside the executable holds the preferences, memory cards,
 * mod files and HD backgrounds (as PE_CONFIG_HOME would), and the working directory becomes the
 * executable's folder so relative disc paths in the preferences resolve next to it. */
static void Host_PortableMode(void) {
    const char *config = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PE_CONFIG_HOME");
    const char *base = SDL_GetBasePath();
    char path[4096];
    SDL_PathInfo info;
    if ((config && *config) || !base) return;
    if (snprintf(path, sizeof(path), "%suserdata", base) >= (int)sizeof(path)) return;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return;
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PE_CONFIG_HOME", path, true);
    host_portable_active = 1;
#ifdef _WIN32
    _chdir(base);
#else
    chdir(base);
#endif
}
#include "welcome.h"
#endif

int main(int argc, char **argv) {
    if (!Host_ConfigurePortable(&argc, argv)) return EXIT_FAILURE;
#ifdef PE_PS5
    if (!Host_InitPaths()) return EXIT_FAILURE;
#else
    Host_PortableMode();
#endif
    int mode;
    u32 token;
    Pe1GameState *state;
    PeDisc images[2] = {{0}};
#ifdef PE_PS5_GPU_NATIVE
    host_images=images; /* Also own early-open failure cleanup, before image admission. */
#endif
    const char *paths[2] = {NULL, NULL};
    int result = EXIT_FAILURE;
    int interactive = 1;
    int choose_discs = 0;
    int game_argument = 0;

#if !defined(PE_PS5) && !defined(__ANDROID__)
    if (argc >= 2 && !strcmp(argv[1], "--card")) return Host_CardCli(argc - 2, argv + 2);
#endif
    const char *environment_headless = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_HEADLESS");
    if (environment_headless && *environment_headless) {
        interactive = 0;
    }
    for (int i = 1; i < argc; ++i) {
#if defined(__ANDROID__) && !defined(NDEBUG)
        if (!strcmp(argv[i], "--test-select-disc")) interactive = 0;
#endif
        if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--headless-gpu") || !strcmp(argv[i], "--help") || !strcmp(argv[i], "--download-backgrounds") || !strcmp(argv[i], "--verify-backgrounds")) {
            interactive = 0;
        }
    }
/* The Android launcher already imports discs and passes the selected CUE. */
#if !defined(PE_PS5) && !defined(__ANDROID__)
    int setup_argument = 0;
    for (int i = 1; i < argc; ++i) if (!strcmp(argv[i], "--setup")) setup_argument = 1;
#ifdef __APPLE__
    /* In a bundle SDL_GetBasePath() is Contents/Resources, not where the executable is. */
    {
        uint32_t size = sizeof(host_executable);
        if (_NSGetExecutablePath(host_executable, &size) != 0) host_executable[0] = '\0';
    }
    if (!*host_executable)
#endif
    snprintf(host_executable, sizeof(host_executable), "%s%s", SDL_GetBasePath() ? SDL_GetBasePath() : "",
             Welcome_FileName(argv[0]));
    const int first_launch = interactive && Host_FirstLaunch();
    if (interactive && (first_launch || setup_argument)) {
        /* --setup: the current preferences fill the disc rows before the storage may change. */
        if (!first_launch) Host_InitOptions(interactive);
        if (!Host_Welcome(first_launch, first_launch ? NULL : host_options.discs)) return EXIT_SUCCESS;
    }
#endif

#ifdef __ANDROID__
    /* An APK has no terminal to collect the existing headless JSON stream.
     * Keep it in app-private storage for autonomous diagnostic runs. */
    if (!interactive) {
        const char *directory = SDL_GetAndroidInternalStoragePath();
        char log_path[4096];
        int length = directory ? snprintf(log_path, sizeof(log_path), "%s/diagnostics.log", directory) : -1;
        if (length < 0 || (size_t)length >= sizeof(log_path) || !freopen(log_path, "w", stdout))
            return EXIT_FAILURE;
        setvbuf(stdout, NULL, _IONBF, 0);
        if (dup2(fileno(stdout), STDERR_FILENO) < 0) return EXIT_FAILURE;
    }
#endif
    CrashReport_Install(interactive, Host_DescribeCrash);
    CrashReport_SetSaveData(Host_DescribeSaveData);
    g_BootSceneStarted = Host_TakeRoomSnapshot;
    g_BootTestSave = Host_TestSave;
#ifdef PE_MODS
    CrashReport_SetMods(pe_mod_crash_describe);
#endif
    Host_InitOptions(interactive);
#if HOST_CARD_IMPORT_UI && !defined(__ANDROID__)
    if (interactive) Mouse_SetTitleScreenHook(Host_CardTitleScreen);
#endif
#ifdef PE_PS5
    SDL_Log("[CPE NATIVE GPU launch] SDL_GPU/static RADV requested; normal display preferences; controls/audio/cheats/paths preserved; exclusive launch log");
#endif
#ifdef PE_PS5
    if (!Host_InstallCardPaths(SDL_GetBasePath())) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "PS5 memory card path setup failed: %s", host_options.user_file);
        return EXIT_FAILURE;
    }
#ifndef PE_PS5_GPU_NATIVE
    /* The legacy CPU renderer still cannot enable GPU-only features. */
    host_options.geometry_correction = host_options.antialiasing = host_options.model_filtering = 0;
    host_options.widescreen = 0;
#endif
#endif
    if(argc==2 && (!strcmp(argv[1],"--download-backgrounds") || !strcmp(argv[1],"--verify-backgrounds")))return Host_HdCli(!strcmp(argv[1],"--verify-backgrounds"));
#if defined(__ANDROID__) && !defined(NDEBUG)
    /* Exercise the same JNI picker and original image validator without
     * requiring a campaign playthrough. Debug APK only, no game-state writes. */
    if (argc == 3 && !strcmp(argv[1], "--test-select-disc")) {
        unsigned identity = (unsigned)atoi(argv[2]), found = 0;
        if (identity != 1 && identity != 2) return EXIT_FAILURE;
        if (!SDL_Init(SDL_INIT_VIDEO)) return EXIT_FAILURE;
        char path[4096]; PeDisc image = {0};
        int selected = Host_SelectImage(identity, path, sizeof(path));
        if (selected > 0 && (!Host_OpenDisc(&image, path) ||
            Asset_ValidatePeImage(&image, &found) || found != identity)) selected = -1;
        printf("{\"event\":\"android_disc_selection\",\"requested\":%u,\"selected\":%d,\"identity\":%u}\n",
               identity, selected, found);
        pe_disc_close(&image);
        SDL_Quit();
        return selected == 1 ? EXIT_SUCCESS : EXIT_FAILURE;
    }
#endif
    unsigned internal_resolution = host_options.scale;
    int resolution_argument = 0;
    int headless_argument = 0;
#if defined(__ANDROID__) && !defined(NDEBUG)
    int android_test_disc_dialogs = 0;
#endif
    unsigned effect_arguments = 0;

    for (int arg = 1; arg < argc; ++arg) {
#if defined(__ANDROID__) && !defined(NDEBUG)
        if (!strcmp(argv[arg], "--test-android-disc-dialogs")) {
            android_test_disc_dialogs = 1;
            continue;
        }
#endif
        if (!strcmp(argv[arg], "--help")) {
            Host_PrintHelp(argv[0]);
            return EXIT_SUCCESS;
        }
        if (!strcmp(argv[arg], "--choose-discs")) {
            choose_discs = 1;
#ifndef PE_PS5
        } else if (!strcmp(argv[arg], "--setup")) {
#endif
        } else if (!strcmp(argv[arg], "--skip-intro")) {
            g_BootSkipIntro = 1;
        } else if (!strcmp(argv[arg], "--headless") || !strcmp(argv[arg], "--headless-gpu")) {
            if (headless_argument++) {
                fprintf(stderr, "Duplicate or conflicting headless mode\n");
                return EXIT_FAILURE;
            }
            const char *backend = !strcmp(argv[arg], "--headless-gpu") ? "gpu" : "1";
            if (!SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_HEADLESS", backend, true)) {
                return EXIT_FAILURE;
            }
        } else if (!strcmp(argv[arg], "--internal-resolution")) {
            if (resolution_argument++ || arg + 1 >= argc) {
                fprintf(stderr, "Missing or duplicate internal resolution\n");
                return EXIT_FAILURE;
            }
            char *end = NULL;
            errno = 0;
            const char *value = argv[++arg];
            unsigned long scale = strtoul(value, &end, 10);
            if (*value < '1' || *value > '9' || *end || errno || scale > PSYZ_INTERNAL_RES_MAX
#ifdef PE_PS5
                || !(scale==1 || scale==2 || scale==4 || scale==6 || scale==8)
#endif
            ) {
                fprintf(stderr, "Invalid internal resolution\n");
                return EXIT_FAILURE;
            }
            internal_resolution = (unsigned)scale;
        } else if (!strcmp(argv[arg], "--geometry-correction") ||
                   !strcmp(argv[arg], "--antialiasing") ||
                   !strcmp(argv[arg], "--model-filtering") ||
                   !strcmp(argv[arg], "--widescreen") ||
                   !strcmp(argv[arg], "--frame-interpolation") ||
                   !strcmp(argv[arg], "--dynamic-lighting") ||
                   !strcmp(argv[arg], "--effect-geometry-correction")) {
            unsigned effect = !strcmp(argv[arg], "--geometry-correction") ? 1u :
                              !strcmp(argv[arg], "--antialiasing") ? 2u :
                              !strcmp(argv[arg], "--model-filtering") ? 4u :
                              !strcmp(argv[arg], "--widescreen") ? 8u :
                              !strcmp(argv[arg], "--frame-interpolation") ? 16u :
                              !strcmp(argv[arg], "--dynamic-lighting") ? 32u : 64u;
            if ((effect_arguments & effect) || arg + 1 >= argc ||
                (strcmp(argv[arg+1], "0") && strcmp(argv[arg+1], "1"))) {
                fprintf(stderr, "Missing, invalid or duplicate graphics effect (use 0 or 1)\n");
                return EXIT_FAILURE;
            }
            effect_arguments |= effect;
            int enabled = argv[++arg][0] == '1';
            if (effect == 1u) host_options.geometry_correction = enabled;
            else if (effect == 2u) host_options.antialiasing = enabled;
            else if (effect == 4u) host_options.model_filtering = enabled;
            else if(effect==8u) host_options.widescreen = enabled;
            else if (effect == 16u) host_options.frame_interpolation=enabled;
            else if (effect == 32u) host_options.dynamic_lighting = enabled;
            else host_options.effect_geometry_correction = enabled;
        } else if (!strcmp(argv[arg], "--frame-limit")) {
            char *end = NULL;
            errno = 0;
            unsigned long limit = arg + 1 < argc ? strtoul(argv[++arg], &end, 10) : 0;
            if (!limit || limit > INT_MAX || errno || *end) {
                fprintf(stderr, "Invalid frame limit\n");
                return EXIT_FAILURE;
            }
            g_BootHostVBlankLimit = (u32)limit;
        } else if (!strcmp(argv[arg], "--control-at")) {
            char *end = NULL;
            errno = 0;
            unsigned long tick = arg + 1 < argc ? strtoul(argv[++arg], &end, 10) : 0;
            if (!tick || tick > INT_MAX || errno || *end || g_BootHostControlAt) {
                fprintf(stderr, "Invalid control boundary\n");
                return EXIT_FAILURE;
            }
            g_BootHostControlAt = (u32)tick;
        } else if (!strcmp(argv[arg], "--test-crash-after") || !strcmp(argv[arg], "--test-abort-after")) {
            char *end = NULL;
            errno = 0;
            int abort_crash = !strcmp(argv[arg], "--test-abort-after");
            unsigned long tick = arg + 1 < argc ? strtoul(argv[++arg], &end, 10) : 0;
            if (!tick || tick > INT_MAX || errno || *end || g_BootHostCrashAt) {
                fprintf(stderr, "Invalid or duplicate test crash VBlank\n");
                return EXIT_FAILURE;
            }
            g_BootHostCrashAt = (u32)tick;
            g_BootHostCrashAbort = abort_crash;
        } else if (!strcmp(argv[arg], "--test-ignore-hit-reactions")) {
            g_BattleTestIgnoreHitReactions = 1;
        } else if (!strcmp(argv[arg], "--test-save-after")) {
            char *end = NULL;
            errno = 0;
            unsigned long tick = arg + 1 < argc ? strtoul(argv[++arg], &end, 10) : 0;
            if (!tick || tick > INT_MAX || errno || *end || g_BootHostSaveAt) {
                fprintf(stderr, "Invalid or duplicate test save VBlank\n");
                return EXIT_FAILURE;
            }
            g_BootHostSaveAt = (u32)tick;
        } else if (!strcmp(argv[arg], "--dump-vram")) {
            if (arg + 1 >= argc || g_BootHostVramPath) {
                fprintf(stderr, "Missing or duplicate capture path\n");
                return EXIT_FAILURE;
            }
            g_BootHostVramPath = argv[++arg];
        } else if (!strcmp(argv[arg], "--dump-frame")) {
            if (arg + 1 >= argc || g_BootHostFramePath) {
                fprintf(stderr, "Missing or duplicate rendered capture path\n");
                return EXIT_FAILURE;
            }
            g_BootHostFramePath = argv[++arg];
        } else if (!strcmp(argv[arg], "--dump-audio")) {
            if (arg + 1 >= argc || g_BootHostAudioPath) {
                fprintf(stderr, "Missing or duplicate audio capture path\n");
                return EXIT_FAILURE;
            }
            g_BootHostAudioPath = argv[++arg];
        } else if (!strcmp(argv[arg], "--pad-at")) {
            if (arg + 1 >= argc) {
                fprintf(stderr, "Invalid input schedule\n");
                return EXIT_FAILURE;
            }
            if (!Host_ParsePadEventArg(argv[++arg], argc)) {
                return EXIT_FAILURE;
            }
        } else if (!strcmp(argv[arg], "--diagnostic-hp-at")) {
            if (arg + 1 >= argc) {
                fprintf(stderr, "Invalid diagnostic HP schedule\n");
                return EXIT_FAILURE;
            }
            if (!Host_ParseHealthEventArg(argv[++arg], argc)) {
                return EXIT_FAILURE;
            }
        } else if (!strcmp(argv[arg], "--disc-env")) {
            if (paths[0] || arg+1>=argc || !(paths[0]=SDL_GetEnvironmentVariable(SDL_GetEnvironment(),argv[++arg])) || !*paths[0]) {
                fprintf(stderr,"Missing image environment variable\n");return EXIT_FAILURE;
            }
        } else if (!strcmp(argv[arg], "--game")) {
            /* Disc 1 for this run, like --disc, but a saved Disc 2 is kept. */
            if (game_argument++ || paths[0] || arg + 1 >= argc) {
                fprintf(stderr, "Missing or duplicate image argument\n");
                return EXIT_FAILURE;
            }
            paths[0] = argv[++arg];
        } else if (!strcmp(argv[arg], "--disc") || !strcmp(argv[arg], "--disc2")) {
            int slot = !strcmp(argv[arg], "--disc2");
            if (paths[slot] || arg + 1 >= argc) {
                fprintf(stderr, "Missing or duplicate image argument\n");
                return EXIT_FAILURE;
            }
            paths[slot] = argv[++arg];
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[arg]);
            return EXIT_FAILURE;
        }
    }

#ifdef PE_PS5
    char capture_paths[3][4096];
    const char **capture_targets[] = {&g_BootHostVramPath, &g_BootHostFramePath, &g_BootHostAudioPath};
    for (unsigned i = 0; i < 3; ++i) if (*capture_targets[i]) {
        if (!Host_DataPath(capture_paths[i], sizeof(capture_paths[i]), *capture_targets[i])) return EXIT_FAILURE;
        *capture_targets[i] = capture_paths[i];
    }
#endif
#ifdef PE_PS5_GPU_NATIVE
    if(interactive){int first_run=Host_NativeFirstRun();if(first_run<0)return EXIT_FAILURE;if(!first_run)return EXIT_SUCCESS;if(first_run==2){
        int geo=host_options.geometry_correction,aa=host_options.antialiasing,filter=host_options.model_filtering,wide=host_options.widescreen;
        Host_LoadOptions(host_options.user_file);if(effect_arguments&1)host_options.geometry_correction=geo;if(effect_arguments&2)host_options.antialiasing=aa;if(effect_arguments&4)host_options.model_filtering=filter;if(effect_arguments&8)host_options.widescreen=wide;
        if(!resolution_argument)internal_resolution=host_options.scale;}}
#endif
    if (interactive) {
#if !defined(PE_PS5) && !defined(__ANDROID__)
        Host_WelcomeApplyDiscs();
        host_setup_pending = setup_argument || first_launch;
#endif
        if (game_argument && !paths[1] && *host_options.discs[1]) {
            paths[1] = host_options.discs[1];
        }
        if (!paths[0] && !paths[1]) {
            for (unsigned i = 0; i < 2; ++i) {
                if (*host_options.discs[i]) {
                    paths[i] = host_options.discs[i];
                }
            }
        }
        if (choose_discs || (!paths[0] && !paths[1])) {
            int selected = Host_ChooseDiscs(paths);
            if (selected <= 0) {
                return selected < 0 ? EXIT_FAILURE : EXIT_SUCCESS;
            }
        }
    }
    if (!paths[0] && !paths[1]) {
        fprintf(stderr, "Supply --disc or --disc2 with a USA CUE/BIN or CHD image\n");
        return EXIT_FAILURE;
    }

    const char *headless_mode = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_HEADLESS");
    if ((host_options.antialiasing || host_options.model_filtering) &&
        headless_mode && !strcmp(headless_mode, "1")) {
        fprintf(stderr, "Graphics enhancements require --headless-gpu\n");
        return EXIT_FAILURE;
    }
    if (internal_resolution > 1 && headless_mode && !strcmp(headless_mode, "1")) {
        fprintf(stderr, "Software headless supports only internal resolution 1; use --headless-gpu\n");
        return EXIT_FAILURE;
    }
    if (g_BootHostVramPath && !g_BootHostVBlankLimit) {
        fprintf(stderr, "VRAM capture requires --frame-limit\n");
        return EXIT_FAILURE;
    }
    if (g_BootHostFramePath && !g_BootHostVBlankLimit) {
        fprintf(stderr, "Rendered capture requires --frame-limit\n");
        return EXIT_FAILURE;
    }
    if (g_BootHostFramePath && g_BootHostVramPath && !strcmp(g_BootHostFramePath, g_BootHostVramPath)) {
        fprintf(stderr, "Capture paths must differ\n");
        return EXIT_FAILURE;
    }
    if (g_BootHostAudioPath) {
        const char *clock = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_AUDIO_CLOCK");
        if (!g_BootHostVBlankLimit || !headless_mode ||
            (strcmp(headless_mode, "1") && strcmp(headless_mode, "gpu")) ||
            !clock || strcmp(clock, "video")) {
            fprintf(stderr, "Audio capture requires headless mode, --frame-limit and PSYZ_AUDIO_CLOCK=video\n");
            return EXIT_FAILURE;
        }
        if ((g_BootHostVramPath && !strcmp(g_BootHostAudioPath, g_BootHostVramPath)) ||
            (g_BootHostFramePath && !strcmp(g_BootHostAudioPath, g_BootHostFramePath))) {
            fprintf(stderr, "Capture paths must differ\n");
            return EXIT_FAILURE;
        }
    }
    if (g_BootHostControlAt) {
        const char *headless = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_HEADLESS");
        if (!headless || (strcmp(headless, "1") && strcmp(headless, "gpu")) ||
            !g_BootHostVBlankLimit || g_BootHostControlAt >= g_BootHostVBlankLimit) {
            fprintf(stderr, "Control requires headless mode and a later frame limit\n");
            return EXIT_FAILURE;
        }
        if (g_BootHostPadEventCount &&
            g_BootHostPadEvents[g_BootHostPadEventCount - 1].vblank > g_BootHostControlAt) {
            fprintf(stderr, "Input schedule extends beyond control boundary\n");
            return EXIT_FAILURE;
        }
    }
    if (g_BootHostHealthEventCount) {
        const char *headless = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "PSYZ_HEADLESS");
        if (!headless || strcmp(headless, "1") || !g_BootHostVBlankLimit ||
            g_BootHostHealthEvents[g_BootHostHealthEventCount - 1].vblank > g_BootHostVBlankLimit) {
            fprintf(stderr, "Diagnostic HP schedule requires headless mode and a frame limit covering every event\n");
            return EXIT_FAILURE;
        }
    }

mount_images:;
    unsigned mounted_region = ~0u;
    for (unsigned slot = 0; slot < 2; ++slot) {
        if (!paths[slot]) {
            continue;
        }
        if (!Host_OpenDisc(&images[slot], paths[slot])) {
            fprintf(stderr, "Cannot open image: %s\n", images[slot].error);
            goto image_error;
        }
        CdRom_BindImage(&images[slot], NULL);
        int mounted = Asset_OpenPeImage();
        unsigned identity = g_PeImageMountFlags;
        if (mounted || (identity != 1 && identity != 2) || g_CdImageVolumes[identity - 1]) {
            fprintf(stderr, "Invalid or duplicate Parasite Eve disc image (status %d)\n", mounted);
            goto image_error;
        }
        if (mounted_region != ~0u && mounted_region != g_GameRegion) {
            fprintf(stderr, "Disc 1 and Disc 2 are from different releases (USA and Japanese)\n");
            goto image_error;
        }
        mounted_region = g_GameRegion;
        g_CdImageVolumes[identity - 1] = &images[slot];
    }
    CdRom_BindImage(g_CdImageVolumes[0] ? g_CdImageVolumes[0] : g_CdImageVolumes[1], NULL);
    goto images_ready;

image_error:
    CdRom_BindImage(NULL, NULL);
    g_CdImageVolumes[0] = g_CdImageVolumes[1] = NULL;
    pe_disc_close(&images[0]);
    pe_disc_close(&images[1]);
#ifdef PE_PS5
    goto shutdown;
#endif
    if (!interactive) {
        goto shutdown;
    }
    SDL_ShowSimpleMessageBox(
        SDL_MESSAGEBOX_ERROR,
        "Parasite Eve",
        "Cannot mount these images. Select Disc 1 and Disc 2 of the same release (USA or Japanese) together. Cancel to quit.",
        NULL
    );
    {
        int selected = Host_ChooseDiscs(paths);
        if (selected > 0) {
            goto mount_images;
        }
        if (!selected) {
            result = EXIT_SUCCESS;
        }
        goto shutdown;
    }

images_ready:;
    host_options.scale = internal_resolution;
    g_BootHostGraphicsOptions = Host_ControlGraphics;
    g_BootHostHdOptions = Host_ControlHd;
    {
        /* Keep CLI/headless disc names accurate in reports too. Copy both
         * before replacing picker storage: selection can be reversed. */
        char ordered[2][4096] = {{0}};
        for (unsigned i = 0; i < 2; ++i) {
            const char *path = NULL;
            for (unsigned j = 0; j < 2; ++j) {
                if (g_CdImageVolumes[i] == &images[j]) {
                    path = paths[j];
                }
            }
#ifdef PE_PS5
            snprintf(ordered[i], sizeof(ordered[i]), "%s", path ? path : "");
#else
            Host_FormatDiscForSave(ordered[i], sizeof(ordered[i]), path ? path : "");
#endif
        }
        memcpy(host_options.discs, ordered, sizeof(ordered));
    }
    if(!interactive) {
        const char *config_home=SDL_getenv("PE_CONFIG_HOME");
        if(config_home&&*config_home) {
            int n=snprintf(host_options.user_file,sizeof(host_options.user_file),"%s/parasite-eve.toml",config_home);
            if(n>0&&(size_t)n<sizeof(host_options.user_file))Host_HdInit();
        }
    }
#if defined(__ANDROID__) && !defined(NDEBUG)
    if (android_test_disc_dialogs) {
        /* Opt-in emulator testing: keep native game execution accelerated and
         * its GPU hidden, but exercise the real missing-disc/card frontend. */
        if (interactive || !g_BootHostVBlankLimit || !Host_InstallCardPaths(SDL_GetBasePath()))
            goto shutdown;
        host_images = images;
        g_CdImageRequest = Host_RequestImage;
    }
#endif
    if (interactive) {
        host_images = images;
        g_CdImageRequest = Host_RequestImage;
        g_BootMovieSkipConfirm = Host_ConfirmMovieSkip;
        if (host_options.skip_intro) g_BootSkipIntro = 1;
        host_options.scale = internal_resolution;
        Host_HdInit();
        Host_InstallSettingsOverlay();
        Host_ApplyOptions(NULL);
        Host_SaveOptions();
    }

#ifdef __ANDROID__
    if (interactive && !Host_AndroidTouchInit())
        SDL_Log("Android touch controller unavailable: %s", SDL_GetError());
#endif
    g_BootHostActive = 1;
#ifdef PE_MODS
    pe_mod_bind_native();
    pe_speed_bind(Host_ModSpeedChanged, PSYZ_SPEED_MAX);
#endif
    PE_HOOK(PE_HOOK_INIT, (&(PeHookInit){interactive, host_options.user_file}));
#if PE_NATIVE_STATE_CPU_COMPONENTS
    Host_StateUiRegister();
#endif
    if (
#if defined(PE_PS5) && !defined(PE_PS5_GPU_NATIVE)
        Psyz_CpuGeometryConfigure(internal_resolution)<0 || Psyz_VideoSetInternalResolution(1)<0
#else
        Psyz_VideoSetInternalResolution(internal_resolution)<0
#endif
    ) {
        fprintf(stderr, "Cannot select internal resolution\n");
        goto shutdown;
    }
    if (!interactive) {
        if (internal_resolution > 1 || (effect_arguments & 1u) ||
            host_options.antialiasing || host_options.model_filtering)
            Psyz_VideoSetGeometryCorrection(host_options.geometry_correction != 0);
        Psyz_GpuSetFrameInterpolation(host_options.frame_interpolation);
        Psyz_VideoSetAntialiasing(host_options.antialiasing);
        Psyz_VideoSetModelFiltering(host_options.model_filtering);
        Psyz_VideoSetWidescreen(host_options.widescreen);
        Psyz_VideoSetDynamicLighting(host_options.dynamic_lighting != 0);
        Psyz_VideoSetEffectGeometryCorrection(host_options.effect_geometry_correction != 0);
    }
    /* Widescreen reads background texels to find where a room's picture
     * ends (mesh_list.c); kept on so switching it on mid-game works. */
    Psyz_GpuSetVramCopy(1);
    Boot_InitSystem();
#ifdef PE_PS5
    if (!Psyz_PS5PlatformReady()) {
        fprintf(stderr, "PS5 platform initialization failed: %s\n",
                Psyz_PS5PlatformInitError());
        goto shutdown;
    }
#endif
#ifdef PSYZ_HAS_VIDEO_INIT_ERROR
    /* The game would run on with sound and a black screen. */
    if (interactive && *Psyz_VideoInitError()) {
        char message[768];
        snprintf(message, sizeof(message), "Could not start the graphics.\n\n%s\n\n"
                 "Please report this message with your device or graphics card model.", Psyz_VideoInitError());
        fprintf(stderr, "%s\n", message);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Parasite Eve", message, NULL);
        goto shutdown;
    }
#endif
    if (
#if defined(PE_PS5) && !defined(PE_PS5_GPU_NATIVE)
        (internal_resolution>1 && !Psyz_CpuGeometryAvailable()) || Psyz_CpuGeometryRequested()!=internal_resolution
#elif defined(PE_PS5_GPU_NATIVE)
        Psyz_VideoGetInternalResolution()!=internal_resolution
#else
        (!interactive || resolution_argument) &&
        Psyz_VideoGetInternalResolution() != internal_resolution
#endif
    ) {
        fprintf(stderr, "Requested internal resolution unavailable\n");
        goto shutdown;
    }
    if (interactive) {
        SDL_Window *window = Psyz_GetWindow_SDL3();
        Host_ApplyOptions(window);
        Host_SaveOptions();
    }
#ifdef PE_MODS
    else if (Psyz_GetWindow_SDL3()) {   /* --headless-gpu: draw the previews as a player sees them */
        host_options.scale = internal_resolution;
        Host_UpdatePreviewGraphics(Psyz_GetWindow_SDL3());
    }
#endif
    mode = 0;

    for (;;) {
        state = &g_GameState;
        Boot_SyncShutdown();

        int image_status = Asset_OpenPeImage();
        if (image_status != 0) {
            Host_StopGame("Game image mount failed: %d", image_status);
            goto shutdown;
        }

        Boot_InitGameState();
        Boot_InitSubsystems();
        int startup_status = Scene_LoadSceneData();
        if (startup_status < 0) {
            Host_StopGame("Scene startup failed: %d", startup_status);
            goto shutdown;
        }

        g_SceneDispatchToken = 0xA9400048;

        do {
            if (g_GameState.flags & STATE_FLAG_IMAGE_BUSY) {
                int display_status = Render_InitDisplayLists(mode);
                if (display_status < 0) {
                    /* No image: the player was asked for the disc and chose to quit. */
                    if (!g_CdImageVolumes[mode - 1]) fprintf(stderr, "Disc %d was not selected\n", mode);
                    else Host_StopGame("Game image selection failed: %d", display_status);
                    goto shutdown;
                }
                g_GameState.flags &= ~STATE_FLAG_IMAGE_BUSY;
            }

            Scene_LoadFieldBg();
            token = g_SceneDispatchToken;
            g_SceneDispatchCur = token;

            switch (token) {
            case 0xA8000048: {
                int overlay_status = Boot_LoadOverlayTables();
                if (overlay_status < 0) {
                    Host_StopGame("Boot assets failed: %d", overlay_status);
                    goto shutdown;
                }
                if (FxCommon_RunFrameLoop() < 0) {
                    Host_StopGame("Effect scene startup failed");
                    goto shutdown;
                }
                g_GameState.flags |= 1;
                break;
            }
            case 0xAA108448:
                if ((g_GameState.display_list_modes & 2) == 0) {
                    mode = 2;
                    g_GameState.flags |= STATE_FLAG_IMAGE_BUSY;
                    break;
                }
                if (CdRom_LoadBootAudio() < 0) {
                    Host_StopGame("Boot display assets failed");
                    goto shutdown;
                }
                if (BootDisplay_RunDisplay() < 0) {
                    Host_StopGame("Boot display failed");
                    goto shutdown;
                }
                if (g_BootDisplayMusicLost) Host_CreditsMusicLost();
                g_SceneDispatchToken = 0xA80830C8;
                g_GameState.flags |= 1;
                break;
            case 0xA9400048: {
                int title_status = CdRom_LoadInitialImage();
                if (title_status < 0) {
                    Host_StopGame("Title assets failed: %d", title_status);
                    goto shutdown;
                }
                int title_choice = MenuCard_RunListScreen();
                if (title_choice == PE_NEW_GAME_TITLE || title_choice == PE_NEW_GAME_TUTORIAL)
                    PE_HOOK(PE_HOOK_NEW_GAME, (&(PeHookNewGame){title_choice}));
                Draw_InitDisplay(title_choice);
                g_GameState.flags |= 3;
                break;
            }
            default: {
                int frame_status = Boot_RunFrame();
                if (frame_status < 0) {
                    Host_StopGame("Scene frame startup failed: %d", frame_status);
                    goto shutdown;
                }
                break;
            }
            }

            if (g_SceneDispatchToken != 0xA80651C8 && g_SceneDispatchToken != 0xA8065248 &&
                g_SceneDispatchToken != 0xA80652C8 && g_SceneDispatchToken != 0xA80660C8 &&
                g_SceneDispatchToken != 0xA8066148 && g_SceneDispatchToken != 0xA80661C8 &&
                g_SceneDispatchToken != 0xA8066348) {
                if (g_PlayTimeFrameCounter < 600) {
                    if ((g_GameState.display_list_modes & 1) == 0) {
                        mode = 1;
                        g_GameState.flags |= STATE_FLAG_IMAGE_BUSY;
                    }
                } else if ((g_GameState.display_list_modes & 2) == 0) {
                    mode = 2;
                    g_GameState.flags |= STATE_FLAG_IMAGE_BUSY;
                }
            }
        } while ((state->flags & STATE_FLAG_READY) == 0);

        VSync(0);
        SetDispMask(0);
        state->flags &= ~STATE_FLAG_READY;
    }

shutdown:
#ifdef PE_PS5_GPU_NATIVE
    Psyz_VideoSetShutdownCallback(Host_NativeApplicationShutdown);
    Psyz_VideoShutdown();
    return result; /* Existing CRT exit/constructors/loader teardown remain authoritative. */
#else
    Host_ScreenshotUploadWait();
    Host_HdStop();
    if (g_BootDisplayPlaybackActive) {
        BootDisplay_WaitForCdAndRestoreCallbacks();
    }
#ifdef PE_MODS
    pe_mods_shutdown_now();
#endif
    Psyz_AudioDestroy();
    CdRom_BindImage(NULL, NULL);
    g_CdImageVolumes[0] = g_CdImageVolumes[1] = NULL;
    g_CdImageRequest = NULL;
    g_BootMovieSkipConfirm = NULL;
    g_BootSceneStarted = NULL;
    host_images = NULL;
    pe_disc_close(&images[0]);
    pe_disc_close(&images[1]);
    free(g_BootHostHealthEvents);
    g_BootHostHealthEvents = NULL;
    g_BootHostHealthEventCount = g_BootHostHealthApplied = 0;
    free(g_BootHostPadEvents);
    g_BootHostPadEvents = NULL;
    g_BootHostPadEventCount = 0;
    Host_TellStop(interactive);
    return result;
#endif
}
#endif


#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "state_ui.h"
/* Scoped addon only: merge into manager's latest boot main, never replace it.
 * Platform GPU metadata separately rejects every paused modal/focus/background. */
unsigned CPE_StateHostReasonBits(void){
#if defined(PE_PS5_GPU_NATIVE) && defined(PE_MODS)
    extern int pe_mod_state_idle(void);unsigned bits=0;
    const char *headless=SDL_GetEnvironmentVariable(SDL_GetEnvironment(),"PSYZ_HEADLESS");
    if(headless&&headless[0]&&strcmp(headless,"0"))bits|=1u;
    if(host_open_assists)bits|=2u;if(s_overlayState.open)bits|=4u;if(s_install.active)bits|=8u;if(s_state_preparing)bits|=16u;
    if(!host_options.enabled)bits|=32u;if(host_options.battle_debris_3d<0||host_options.battle_debris_3d>2||host_options.battle_debris_3d!=FieldFx_GetParticleAugment())bits|=64u;
    if(Psyz_AudioIsPaused())bits|=128u;if(g_BootHostControlAt)bits|=256u;if(g_BootHostVBlankLimit)bits|=512u;
    if(g_BootHostPadEventCount)bits|=1024u;if(g_BootHostHealthEventCount)bits|=2048u;if(!pe_mod_state_idle())bits|=4096u;if(!Psyz_GpuHdModelsStateSafe())bits|=16384u;if(!g_CdImageVolumes[0]||!g_CdImageVolumes[1])bits|=32768u;
    return bits;
#else
    return 8192u;
#endif
}
const char *CPE_StateHostReasonText(unsigned bits){
    if(bits&32768u)return "Add both disc images in System before checkpointing";
    if(bits&16384u)return "HD character texture pack: waiting for a valid character texture index";
    if(bits&64u)return "Particle mode has not applied; reselect Extra particle geometry in Advanced";
    if(bits&1u)return "Headless mode cannot capture gameplay";
    if(bits&2u)return "Finish opening the Cheats menu";
    if(bits&4u)return "Close Settings and resume gameplay";
    if(bits&8u)return "Finish or cancel the installer operation";
    if(bits&16u)return "Wait for disc identity verification";
    if(bits&32u)return "Interactive gameplay is required";
    if(bits&128u)return "Resume gameplay audio after closing pause menus";
    if(bits&(256u|512u|1024u|2048u))return "Remove diagnostic input/frame-limit launch options";
    if(bits&4096u)return pe_mod_state_blocker();
    if(bits)return "This build has no native checkpoint host";
    return "Host ready; game owners are checked at the CPU boundary";
}
int CPE_StateHostIdle(void){return CPE_StateHostReasonBits()==0;}
#endif
#ifdef PE_PS5_GPU_NATIVE
#include "native_tabs.h"
#endif
