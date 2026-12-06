"""Shared interface-key/printf contracts and the generated runtime Unicode bridge."""
import re
from . import gametext as gt, latin, cyrillic
PRINTF = re.compile(r'%(?:[-+ #0]*)(?:[0-9]+|\*)?(?:\.(?:[0-9]+|\*))?[hljztL]*[diuoxXfFeEgGaAcspn%]')
def key(source):
    h=0x811c9dc5
    for b in source.encode('utf-8'): h=((h^b)*0x1000193)&0xffffffff
    return f'mod/ui/{h:08x}'
def directives(text):
    return [m[0] for m in PRINTF.finditer(text) if m[0]!='%%']
def well_formed(text):
    """Every % is %% or starts a whole directive (no %n, no *, at most 16): what a printf can't misread.
    Mirrors pe_format_well_formed (mods/host/pe_localize.h)."""
    i,count=0,0
    while (i:=text.find('%',i))>=0:
        if text[i+1:i+2]=='%': i+=2; continue
        m=PRINTF.match(text,i)
        if not m or m[0].endswith(('n','%')) or '*' in m[0]: return False
        count+=1
        if count>16: return False
        i=m.end()
    return True
def check(source,raw):
    plain=''.join(gt.CHARS.get(b,'?') for b in raw)
    if well_formed(source) and not well_formed(plain):
        return ['a stray or unfinished % (write %% for a percent sign): the game would misread it as a printf directive']
    return [] if directives(source)==directives(plain) else ['printf directives must match the source in count, order and type']
def write_header(path):
    chars={**{k:ord(v) for k,v in gt.CHARS.items()},**{g.code:ord(g.char) for g in latin.GLYPHS}}
    for ch,code in cyrillic.CODE_OF.items():
        if code not in chars: chars[code]=ord(ch)
    text='/* Generated from petext/gametext.py, latin.py and cyrillic.py. */\nstatic const unsigned kPeTextUnicode[241] = {\n'
    for start in range(0,241,12):text+='    '+', '.join(f'0x{chars.get(i,0):X}' for i in range(start,min(start+12,241)))+',\n'
    path.write_text(text+'};\n',encoding='utf-8')
