"""Compile the actual settings chord handler against a deterministic SDL input shim."""
import os, pathlib, shlex, subprocess, tempfile
root = pathlib.Path(__file__).resolve().parents[1]
s = (root/'src/main/boot/main.c').read_text()
start = s.index('static int Host_PadBindingHeld(')
end = s.index('\n#ifndef PE_PS5', start)
code = s[start:end]
preamble = r'''
#include <stdbool.h>
#include <stddef.h>
typedef unsigned SDL_JoystickID;
typedef int SDL_Window;
typedef int SDL_GamepadButton;
typedef struct { int buttons[24], axes[6]; } SDL_Gamepad;
static SDL_Gamepad pads[2];
static bool keys[64];
static int opens, release_during_menu;
enum { SDL_EVENT_KEY_DOWN=1, SDL_EVENT_KEY_UP, SDL_EVENT_GAMEPAD_REMOVED,
SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP, SDL_EVENT_GAMEPAD_AXIS_MOTION };
enum { SDL_GAMEPAD_AXIS_LEFT_TRIGGER=4, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER=5, SDL_GAMEPAD_BUTTON_COUNT=24 };
#define HOST_SETTINGS_BINDING 18
#define HOST_SETTINGS2_BINDING 19
#define HOST_UNBOUND_KEY -1
static struct { int keys[21], buttons[21]; } host_options;
typedef struct { int type; struct {int scancode,repeat;} key;
struct {unsigned which;} gdevice; struct {int button;unsigned which;} gbutton;
struct {int axis;unsigned which;} gaxis; } SDL_Event;
static const bool *SDL_GetKeyboardState(void *unused) { (void)unused; return keys; }
static SDL_Gamepad *SDL_GetGamepadFromID(unsigned id) {return id>=1 && id<=2 ? &pads[id-1] : NULL;}
static int SDL_GetGamepadAxis(SDL_Gamepad *p,int a) {return p->axes[a];}
static int SDL_GetGamepadButton(SDL_Gamepad *p,int b) {return p->buttons[b];}
static void Host_Settings(SDL_Window *game) {
 (void)game; ++opens;
 if(release_during_menu) {pads[0].buttons[7]=pads[0].buttons[8]=0;}
}
'''
checks = r'''
int main(void) {
 host_options.keys[18]=host_options.keys[19]=-1;
 host_options.buttons[18]=7;host_options.buttons[19]=8;
 SDL_Event e={.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN,.gbutton={.button=7,.which=1}};
 pads[0].buttons[7]=1;
 if(Host_SettingsBindingEvent(&e,NULL) || opens) return 1;
 pads[1].buttons[8]=1;e.gbutton.which=2;e.gbutton.button=8;
 if(Host_SettingsBindingEvent(&e,NULL) || opens) return 2;
 e.gbutton.which=1;pads[0].buttons[8]=1;release_during_menu=1;
 if(!Host_SettingsBindingEvent(&e,NULL) || opens!=1) return 3;
 /* SDL may pump both presses before delivering either event. Releases during
    the modal menu never went through the outer shortcut event handler. */
 pads[0].buttons[7]=pads[0].buttons[8]=1;e.gbutton.button=7;
 if(!Host_SettingsBindingEvent(&e,NULL) || opens!=2) return 4;
 release_during_menu=0;pads[0].buttons[7]=pads[0].buttons[8]=1;
 if(!Host_SettingsBindingEvent(&e,NULL) || opens!=3) return 5;
 if(Host_SettingsBindingEvent(&e,NULL) || opens!=3) return 6;
 e.type=SDL_EVENT_GAMEPAD_REMOVED;e.gdevice.which=1;
 Host_SettingsBindingEvent(&e,NULL);
 e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;
 if(!Host_SettingsBindingEvent(&e,NULL) || opens!=4) return 7;
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='pe-controller-chord-') as tmp:
 p=pathlib.Path(tmp);(p/'test.c').write_text(preamble+code+checks)
 subprocess.run(shlex.split(os.environ.get('CC','cc'))+[str(p/'test.c'),'-o',str(p/'test.exe')],check=True)
 subprocess.run([str(p/'test.exe')],check=True)
 print('PASS chord: partial/cross-device, modal release, duplicate press, reconnect')
