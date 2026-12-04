"""Check the actual platform-specific disc tools action without a renderer."""
import os,pathlib,shlex,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
s=(root/'src/main/boot/main.c').read_text()
a=s.index('        if (state->row == 2) {',s.index('} else if (state->page == HOST_PAGE_IMAGES)'))
b=s.index('\n#endif',s.index('            return;',a))
block=s[a:b]
header='struct State {int row,quit,open;}; static int host_relaunch_setup; void action(struct State *state) {\n'
checks='''
}
int main(void) {
 struct State s={2,0,1}; action(&s);
 if(!s.quit || s.open) return 1;
#ifdef __ANDROID__
 if(host_relaunch_setup) return 2;
#else
 if(!host_relaunch_setup) return 3;
#endif
 return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=pathlib.Path(tmp);(p/'test.c').write_text(header+block+checks)
 for android in (False,True):
  cmd=shlex.split(os.environ.get('CC','cc'))+[str(p/'test.c'),'-o',str(p/'test.exe')]
  if android:cmd+=['-D__ANDROID__']
  subprocess.run(cmd,check=True);subprocess.run([str(p/'test.exe')],check=True)
  print('PASS launcher action:', 'Android' if android else 'desktop')
