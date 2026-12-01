import os, pathlib, shlex, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
s=(root/'src/main/boot/main.c').read_text()
a=s.index('    for (unsigned i = HOST_SETTINGS_BINDING; i <= HOST_MODS_BINDING; ++i)')
b=s.index('    #ifdef PE_PS5_GPU_NATIVE',a)
block=s[a:b]
header='''
#define HOST_SETTINGS_BINDING 18
#define HOST_SETTINGS2_BINDING 19
#define HOST_MODS_BINDING 20
#define HOST_UNBOUND_KEY -1
#define HOST_UNBOUND_BUTTON -1
#define SDL_GAMEPAD_BUTTON_LEFT_STICK 7
#define SDL_GAMEPAD_BUTTON_RIGHT_STICK 8
static struct { int keys[21], buttons[21]; } host_options;
void defaults(void) {
'''
checks='''
}
int main(void) {
 defaults();
 if(host_options.keys[18]!=-1 || host_options.keys[19]!=-1 || host_options.buttons[20]!=-1) return 1;
#ifdef __ANDROID__
 if(host_options.buttons[18]!=7 || host_options.buttons[19]!=8) return 2;
#else
 if(host_options.buttons[18]!=-1 || host_options.buttons[19]!=-1) return 3;
#endif
 return 0;
}
'''
cc=shlex.split(os.environ.get('CC', 'cc'))
with tempfile.TemporaryDirectory(prefix='pe-android-bindings-') as tmp:
 p=pathlib.Path(tmp); (p/'check.c').write_text(header+block+checks)
 for android in (False,True):
  cmd=cc+[str(p/'check.c'),'-o',str(p/'check.exe')]
  if android: cmd.append('-D__ANDROID__')
  subprocess.run(cmd,check=True)
  subprocess.run([str(p/'check.exe')],check=True)
  print('PASS actual default initialization:', 'Android' if android else 'desktop')

