/* Production Bestiary and host widgets; drawing, creatures and models are simulated. */
/* This fixture supplies the real interface service boundary, including extended
 * translations; the generic isolated-fixture ASCII fallback would bypass it. */
#ifdef PE_INTERFACE_TEXT_FALLBACK
#undef PE_INTERFACE_TEXT_FALLBACK
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pe_test_state_writer.h"
#include "../mods/host/pe_main_menu.c"
#include "../mods/host/pe_viewer.c"
#include "../mods/pe_collection/pe_bestiary_menu.c"
static size_t frame_bytes, max_frame_bytes;
_Alignas(RenderTexturedQuad) static unsigned char packet_arena[0x4000];
static RenderNativeTag ordering;
static int force_large_icon, effect_sprites;

int g_InvItemUsableFlag;
ItemDataRecord *g_MenuActionItemData;
int pe_in_battle(void) { return 0; }
const char *pe_mod_current(void) { return NULL; }
int pe_mod_active(const char *m) { (void)m; return 1; }
int g_MenuItemContextFlag, g_MenuBattleStatusOverlayActive;
MenuWidgetNode *g_MenuWidgetActiveListHead, *g_MenuActiveWidget;
u8 g_MenuItemLabelBuffer[128];
int g_MenuItemPrimListHandles[2], g_MenuActionTextBase;
MenuConfirmCallback g_MenuConfirmCallback;
void Menu_DrawItemLabel(MenuWidgetNode *n) { (void)n; }
void Draw_PrintCenteredText(u8 *text) { (void)text; }
void Menu_DrawActionOptionList(MenuWidgetNode *n) { (void)n; }
int Menu_ConfirmDialogHandler(MenuWidgetNode *n, unsigned int f) { (void)n;(void)f;return 1; }
static int font_advance=7;
int Draw_MeasureTextWidth(u8 *t) { int n=0;while(*t!=0xFF){t+=Pe_ExtendedGlyph(t,NULL)?4:1;++n;}return n*font_advance; }
unsigned char *g_DrawPacketCursor, *g_DrawPacketArenaBase;
unsigned int g_DrawPrimColor, g_DrawColorShaded, *g_DrawOrderingTableEntry;
int g_DrawTextDimmed, g_TextCursorX, g_TextCursorY, g_DrawTextPosX, g_MenuListRowHeight;
DrawGlyphDescriptor *Draw_LookupGlyphDescriptor(int i) {
    static DrawGlyphDescriptor d={.width=25,.height=12},large={.width=200,.height=40};
    return force_large_icon&&i<0x80?&large:&d;
}
void Draw_OffsetCursor(int x,int y) { g_TextCursorX+=x;g_TextCursorY+=y; }
static int stat_sprites;
void Draw_AllocSprite(int i) {
    ++stat_sprites;if(i>=0x23&&i<=0x46)++effect_sprites;
    frame_bytes+=sizeof(RenderSpritePacket)+sizeof(RenderDrawModePacket);
}

static MenuWidgetNode pool[24], *current;
static unsigned char used[24];
static MenuWidgetNode *allocate(MenuWidgetNode *parent,MenuWidgetNode *owner) {
    for(int i=0;i<24;++i)if(!used[i]) {
        used[i]=1;MenuWidgetNode *n=&pool[i];memset(n,0,sizeof *n);n->parent=parent;
        n->next=g_MenuWidgetActiveListHead;g_MenuWidgetActiveListHead=n;
        if(owner){int k;for(k=0;k<4;++k)if(!owner->children[k]){owner->children[k]=n;break;}assert(k<4);}
        return n;
    }
    assert(!"native widget pool exhausted");return NULL;
}
MenuWidgetNode *MenuWidget_CreateSimpleNode(int mode,MenuWidgetNode *parent,MenuWidgetNode *owner,int x) {
    MenuWidgetNode *n=allocate(parent,owner);n->mode=1;n->selected_base=mode;n->cursor_x=x;n->visible_rows=20;return n;
}
MenuWidgetNode *MenuWidget_CreateNode(int mode,MenuWidgetNode *parent,MenuWidgetNode *owner) {
    MenuWidgetNode *n=allocate(parent,owner);n->mode=2;n->selected_base=mode;n->x=n->y=6;
    n->grid_width=n->x_limit=1;n->visible_rows=n->visible_rows_mirror=8;n->disabled=12;n->draw_state=68;n->layout_flags=0x10;return n;
}
void MenuWidget_DestroyNode(MenuWidgetNode *n) {
    for(int i=0;i<4;++i)if(n->children[i])MenuWidget_DestroyNode(n->children[i]);
    for(int i=0;i<24;++i)for(int j=0;j<4;++j)if(pool[i].children[j]==n)pool[i].children[j]=NULL;
    MenuWidgetNode **p=&g_MenuWidgetActiveListHead;while(*p&&*p!=n)p=&(*p)->next;if(*p)*p=n->next;
    used[n-pool]=0;
}
MenuWidgetNode *MenuWidget_GetCurrentNode(void) { return current; }
void MenuWidget_SetCurrentNode(MenuWidgetNode *n) { current=n; }
int MenuWidget_GridCellIndex(MenuWidgetNode *n) { return n->cursor_y; }
MenuWidgetSimpleDescriptor *MenuWidget_LookupSimpleDescriptor(unsigned int i) {
    /* the discs' own: 0 the icon rail, 1 the screen area, 7 the status screen's right-hand panel */
    static MenuWidgetSimpleDescriptor rail={8,32,20,132},area={28,32,252,132},status={180,32,128,132};
    return i==0?&rail:i==7?&status:&area;
}
void Draw_SetPrimCallback(MenuWidgetNode *n,int rows) {
    int old=n->visible_rows;n->y_limit=(rows+n->grid_width-1)/n->grid_width;n->visible_rows=n->y_limit<n->visible_rows_mirror?n->y_limit:n->visible_rows_mirror;
    n->parent->visible_rows+=n->disabled*(n->visible_rows-old);
    if(n->y_limit>n->visible_rows_mirror&&!n->popup_node){n->popup_node=allocate(n->parent,n->parent);n->popup_node->mode=3;}
    else if(n->y_limit<=n->visible_rows_mirror&&n->popup_node){MenuWidget_DestroyNode(n->popup_node);n->popup_node=NULL;}
}
static int inject_row=-1,inject_top,inject_adjust;
int Menu_StepScrollCursor(MenuWidgetNode *n,unsigned int b) {
    if(inject_row>=0){n->cursor_y=inject_row;n->scroll_y=inject_top;n->scroll_adjust=inject_adjust;inject_row=-1;return 1;}
    if(b&0x1000)n->cursor_y=n->cursor_y? n->cursor_y-1:n->y_limit-1;
    if(b&0x4000)n->cursor_y=(n->cursor_y+1)%n->y_limit;
    return (b&0xF000u)!=0;
}
static int print_limit,print_count,type_labels;
static u8 last_text[128];
void Draw_SetColor(int c) { g_DrawPrimColor=c; }
void Draw_SetTextDimmed(int d) { g_DrawTextDimmed=d; }
void Draw_PrintRawText(u8 *text) {
    assert(Draw_MeasureTextWidth(text)<=print_limit);++print_count;
    int copy=0;do {last_text[copy]=text[copy];}while(text[copy++]!=0xFF&&copy<127);
    for(u8 *p=text;*p!=0xFF;p+=Pe_ExtendedGlyph(p,NULL)?4:1)frame_bytes+=sizeof(RenderTexturedQuad);
    u8 word[32];pe_text_from_ascii(word,sizeof word,"Weapon");if(!memcmp(word,text,7))type_labels|=1;
    pe_text_from_ascii(word,sizeof word,"Armor");if(!memcmp(word,text,6))type_labels|=2;
}
void MenuWidget_DrawList(MenuWidgetNode *n,void (*draw)(int)) {
    for(int row=0;row<n->visible_rows;++row) {
        g_DrawTextPosX=n->draw_state;g_TextCursorX=2;g_TextCursorY=2;print_limit=n->draw_state-4;
        for(int col=0;col<n->grid_width;++col)draw((n->scroll_y+row)*n->grid_width+col);
    }
}
void Menu_DrawItemList(MenuWidgetNode *n) { (void)n; }
void Menu_PlayErrorSound(void) {}
void Menu_PlayConfirmSound(void) {}
void Menu_PlayCancelSound(void) {}
void Menu_PlayMoveSound(void) {}
int Menu_GetBattleEquipMode(void) { return 0; }
int pe_game_loaded(void) { return 1; }

void pe_log(const char *t,const char *f,...) {(void)t;(void)f;}
void pe_mod_log(const char *t,const char *f,...) {(void)t;(void)f;}
int pe_hook_add(int i,PeHookFn f,void *u,int p,const char *m) {(void)i;(void)f;(void)u;(void)p;(void)m;return 0;}
int pe_hook_dispatch(int i,void *ctx) {(void)i;(void)ctx;return 0;}

static PeCreatureInfo creatures[8] = {
 {.name="EX Monster Box",.section="Day 1",.hp=40000,.defense=130,.weak=31,.strong=31,
  .drop="Medicine 4 50%, Full Cure 25%, Super Tool 25%",.steal="Offense 1 50%, Defense 1 29 50%"},
 {.name="Rat",.section="Day 1",.hp=17,.defense=4,.drop="Ammo 6",.steal="nothing"},
 {.name="A longer creature",.section="Day 1",.hp=99},
 {.name="Another creature",.section="Day 1",.hp=99},
 {.name="A third creature",.section="Day 1",.hp=99},
 {.name="A fourth creature",.section="Day 1",.hp=99},
 {.name="A fifth creature",.section="Day 1",.hp=99},
 {.name="Eve",.section="Day 2",.boss=1,.hp=92,.defense=5,.drop="nothing",.steal="nothing"}
};
static unsigned known=PE_BESTIARY_MET|PE_BESTIARY_WEAK|PE_BESTIARY_LOOT;
static const PeCreatureInfo *info(int h) {return h>=0&&h<8?&creatures[h]:NULL;}
static unsigned state(int h) {(void)h;return known;}
static unsigned kills(int h) {(void)h;return 999999;}
static int model(int h,int f,PeModelSource *out) {(void)h;if(f)return 0;if(out)*out=(PeModelSource){.kind=PE_MODEL_ROOM};return 1;}
const PeBestiaryApi g_pe_bestiary_api={.info=info,.state=state,.kills=kills,.model=model};
unsigned pe_bestiary_new(int h) {(void)h;return known;}
void pe_bestiary_seen(int h) {(void)h;}
unsigned pe_bestiary_next_price(int h,unsigned *bit) {(void)h;*bit=0;return 0;}
int pe_bestiary_buy(int h) {(void)h;return 0;}
int pe_col_junk_ready(char *why,unsigned size) {(void)why;(void)size;return 1;}
unsigned pe_col_junk(void) {return 1000;}
const char *pe_col_last_said(void) {return "";}
static int extended;
static unsigned encode(unsigned char *out,unsigned size,const char *text) {
 unsigned n=0;for(;*text && n+4<size;++text) {if(*text==' '){out[n++]=0x0F;}else{out[n++]=0xF1;out[n++]=0xC5;out[n++]=1;out[n++]=1;}}
 out[n]=G_END;return n;
}
/* A hostile language pack (translation hardening): random text, stray and changed % directives,
 * over-long lines, English with words around it. pe_l10n_ui must turn away what a printf could
 * misread, and the screens must fit whatever it lets through. */
static int fuzz_l10n;
static uint32_t s_fz=0x2545F491u;
static uint32_t fz(void) {s_fz^=s_fz<<13;s_fz^=s_fz>>17;s_fz^=s_fz<<5;return s_fz;}
static uint32_t lz(void);
static void fz_words(char *out,unsigned n) {
 static const char letters[]="abcdefghij KLMNOP  qrstuvwxyz.,:()-";
 for(unsigned i=0;i<n;++i)out[i]=letters[lz()%(sizeof letters-1)];out[n]=0;
}
/* One pack at a time: the same source gives the same text until s_pack changes (a real pack is
 * fixed, and the screens measure a text once and draw it later). */
static uint32_t s_pack=1,s_lz;
static uint32_t lz(void) {s_lz^=s_lz<<13;s_lz^=s_lz>>17;s_lz^=s_lz<<5;return s_lz;}
static const char *localize(const char *source) {
 static char ring[16][420];static unsigned slot;
 char *out=ring[slot++%16];
 const size_t len=strlen(source);
 uint32_t h=2166136261u;for(const char *c=source;*c;++c)h=(h^(unsigned char)*c)*16777619u;
 s_lz=(h^s_pack)|1u;
 switch(fuzz_l10n?lz()%6:0) {
 case 0:return NULL;                                       /* no translation */
 case 1:{static const char wild[]="aZ %%%%dsuxn*.-+#0123456789lhzq ";   /* anything, a stray % included */
  const unsigned n=lz()%400;for(unsigned i=0;i<n;++i)out[i]=wild[lz()%(sizeof wild-1)];out[n]=0;return out;}
 case 2:{char a[200],b[200];fz_words(a,lz()%200);fz_words(b,lz()%200);   /* the English, longer */
  snprintf(out,420,"%s%s%s",a,source,b);return out;}
 case 3:{snprintf(out,420,"%s",source);                   /* one byte changed */
  if(len){static const char swap[]="%%dsnu*. 9";out[lz()%len]=swap[lz()%(sizeof swap-1)];}return out;}
 case 4:snprintf(out,420,"%s %%",source);return out;       /* a stray % at the end */
 default:fz_words(out,1+lz()%40);return out;               /* a short word, no directives */
 }
}
const void *pe_service_get(const char *name,int version) {
 static const PeInterfaceTextApi api={.localize=localize,.encode=encode},plain={.localize=localize};(void)version;
 if(strcmp(name,"interface_text"))return NULL;
 return extended?&api:fuzz_l10n?&plain:NULL;
}
static int shows, hides;
static unsigned held;                                 /* the held pad state, in menu bits */
int Draw_RemapStatusFlags(void) { return (int)held; }
static const PeModel *const stub_model=(const PeModel *)&held;   /* never read: only "a model on show" */
void pe_stage_fullscreen_top(PeModelStage *s,int lines) {s->fullscreen_top=lines;}
void pe_stage_reset_yaw(PeModelStage *s) {s->manual=0;s->yaw=PE_STAGE_FRONT_YAW;}
int pe_stage_anim(const PeModelStage *s,int *count,int *row) {if(count)*count=s->model?3:1;if(row)*row=-1;return s->anim;}
int pe_stage_set_anim(PeModelStage *s,int i) {s->anim=((i%3)+3)%3;return s->anim;}
void pe_stage_init(PeModelStage *s,int slot,uint32_t rgb) {memset(s,0,sizeof *s);s->slot=slot;s->box_rgb=rgb;}
void pe_stage_place(PeModelStage *s,int x,int y,int w,int h) {s->x=x;s->y=y;s->w=w;s->h=h;}
int pe_stage_show(PeModelStage *s,const PeModelSource *src,int silhouette) {
    (void)silhouette;++shows;s->has_source=src!=NULL;s->model=src?stub_model:NULL;s->anim=0;if(src)s->source=*src;return src!=NULL;
}
void pe_stage_pause(PeModelStage *s,int p) {s->paused=p;}
void pe_stage_draw(PeModelStage *s) {(void)s;}
void pe_stage_fullscreen(PeModelStage *s,int on) {s->fullscreen=on;}
void pe_stage_turn(PeModelStage *s,int delta) {s->manual=1;s->yaw+=delta;}
void pe_stage_hide(PeModelStage *s) {++hides;s->has_source=0;s->model=NULL;s->fullscreen=0;}
static void send(unsigned b) {
    MenuWidgetNode *node=current;
    while(node) { if(node->update && node->update(node,b))return; node=node->parent; }
    assert(!"input was not handled");
}

static void draw_all(void) {
 frame_bytes=0;g_DrawPacketCursor=packet_arena;
 pe_draw_list(s_screen.list);pe_draw_info(s_info);
 if(frame_bytes>max_frame_bytes)max_frame_bytes=frame_bytes;
 if(frame_bytes>0x2800)fprintf(stderr,"advance %d bytes %zu quad %zu\n",font_advance,frame_bytes,sizeof(RenderTexturedQuad));
 assert(frame_bytes<=0x2800);
}
/* Whether the title bar ever offers L2 R2 over a full cycle of its pages. */
static int help_offers_scroll(void) {
 u8 want[8];int seen=0;pe_text_from_ascii(want,sizeof want,"L2 R2");
 s_said_tick=-100000;pe_viewer_note(&s_viewer,NULL);
 for(s_tick=0;s_tick<8*PE_HELP_TICKS;s_tick+=PE_HELP_TICKS) {u8 *text=NULL;pe_on_help_text(&text,NULL);assert(text);seen|=!memcmp(text,want,5);}
 return seen;
}
static void check_all_lines(void) {
 pe_build_info();
 assert(s_info_count>PE_INFO_ROWS);
 unsigned offsets[4]={0};
 for(int i=0;i<s_info_count;++i) {
  const PeInfoLine *line=&s_info_lines[i];
  unsigned *offset=&offsets[line->source];
  while(s_info_text[line->source][*offset]==0x0F)++*offset;
  assert(*offset==line->start); /* no lost text between wrapped lines */
  *offset+=line->length;
  memcpy(s_text,s_info_text[line->source]+line->start,line->length);s_text[line->length]=G_END;
  assert(Draw_MeasureTextWidth(s_text)<=s_info->draw_state-4);
 }
 for(int i=0;i<4;++i) {while(s_info_text[i][offsets[i]]==0x0F)++offsets[i];assert(s_info_text[i][offsets[i]]==G_END);}
 int selected=s_screen.list->cursor_y;
 while(s_info_top<s_info_count-PE_INFO_ROWS) {send(PE_MENU_R2|PE_VIEWER_REPEAT);draw_all();}
 assert(s_screen.list->cursor_y==selected);
 int last=s_info_top;send(PE_MENU_R2);assert(s_info_top==last);
 while(s_info_top)send(PE_MENU_L2|PE_VIEWER_REPEAT);
 send(PE_MENU_L2);assert(s_info_top==0);
}
static void test_formats_and_fit(void) {
 /* what a pack's printf template may be */
 assert(pe_format_well_formed("Junk %u (%d%%)") && pe_format_well_formed("no directive"));
 assert(!pe_format_well_formed("100%") && !pe_format_well_formed("%y") && !pe_format_well_formed("% "));
 assert(!pe_format_well_formed("%n") && !pe_format_well_formed("%*d") && !pe_format_well_formed("%.*s"));
 assert(pe_format_compatible("Need %u Junk (have %u)","Faltan %u de chatarra (tienes %u)"));
 assert(pe_format_compatible("Need %u Junk (have %u)","%u / %u (100%%)"));
 assert(!pe_format_compatible("Need %u Junk (have %u)","Faltan %u (tienes %u) 100%"));   /* a stray % */
 assert(!pe_format_compatible("Loot: %u Junk","Botín: %u %y"));
 assert(!pe_format_compatible("Need %u","Faltan %s") && !pe_format_compatible("%s %u","%u %s"));
 assert(!pe_format_compatible("Need %u","Faltan %u %n") && !pe_format_compatible("Need %u","Faltan"));
 assert(pe_format_compatible("Drop 90%","Botín 90%"));    /* a label with a plain % is no format */
 assert(pe_l10n_ui("Need %u")!=NULL);
 /* Both public widgets share a bounded glyph-aware fit, including tiny buffers. */
 for (int widget = 0; widget < 2; ++widget) {
  u8 raw[9]={0xF1,0xC5,1,2,0x10,0x11,0x12,0x13,G_END};
  if(widget) pe_screen_text_fit(raw,sizeof raw,28); else pe_viewer_fit(raw,sizeof raw,28);
  assert(raw[0]==0xF1 && raw[1]==0xC5 && raw[2]==1 && raw[3]==2);
  assert(raw[4]==pe_glyph('.') && raw[7]==G_END);
  u8 unterminated[2]={0x10,0x11};
  if(widget) pe_screen_text_fit(unterminated,2,7); else pe_viewer_fit(unterminated,2,7);
  assert(unterminated[0]==G_END);
  u8 tiny[1]={0x10};
  if(widget) pe_screen_text_fit(tiny,1,100); else pe_viewer_fit(tiny,1,100);
  assert(tiny[0]==G_END);
 }
 /* fitting a title: whole glyphs, "..." where cut, never past the width or the buffer */
 u8 text[64],dots[8];unsigned n;
 extended=1;font_advance=7;
 pe_tr_ascii(text,sizeof text,"ABCDEFGH");assert(text[32]==G_END);
 assert(pe_viewer_fit(text,sizeof text,56)==text && text[32]==G_END);   /* fits: untouched */
 pe_viewer_fit(text,sizeof text,35);
 pe_text_from_ascii(dots,sizeof dots,"...");
 for(n=0;text[n]!=G_END;n+=Pe_ExtendedGlyph(text+n,NULL)?4:1)assert(n<sizeof text);
 assert(Draw_MeasureTextWidth(text)<=35 && n==8+3 && !memcmp(text+8,dots,3));   /* 2 glyphs + "..." */
 pe_tr_ascii(text,sizeof text,"ABCDEFGH");pe_viewer_fit(text,sizeof text,14);assert(text[0]==G_END);   /* not even "..." */
 const u8 half[6]={0xF1,0xC5,1,1,0xF1,0xC5};            /* a glyph cut short, no terminator */
 memcpy(text,half,6);pe_viewer_fit(text,6,1000);assert(!memcmp(text,dots,3) && text[3]==G_END);   /* cut: "..." */
 memcpy(text,half,6);pe_viewer_fit(text,6,7);assert(text[0]==G_END);
 pe_tr_ascii(text,sizeof text,"ABCDEFGH");pe_viewer_fit(text,13,1000);   /* cut by size, not width */
 assert(Draw_MeasureTextWidth(text)==5*7 && !memcmp(text+8,dots,3) && text[11]==G_END);
 extended=0;
 pe_text_from_ascii(text,sizeof text,"Plain title");pe_viewer_fit(text,sizeof text,1000);
 for(n=0;text[n]!=G_END;++n){}assert(n==11);
}
/* Random translations through every screen the Bestiary draws: lists, details, the title bar's
 * pages, notes. Every printf template a pack offers is checked as the screens would use it (the
 * Windows C runtime prints a stray % quietly, so the check is asserted, not left to a crash);
 * under -Sanitize an overrun stops the test. */
static void test_hostile_pack(void) {
 static const unsigned keys[]={PE_MENU_R2,PE_MENU_L2,PE_MENU_R1,PE_MENU_L1,0x4000,PE_VIEWER_SQUARE,PE_VIEWER_START};
 const unsigned saved_known=known;
 fuzz_l10n=1;
 for(int round=0;round<4000;++round) {
  extended=(int)(fz()&1);font_advance=4+(int)(fz()%7);s_pack=fz()|1u;
  known=(unsigned[]){0,PE_BESTIARY_MET,7}[fz()%3];
  if(fz()%8==0)send(s_viewer.stage.fullscreen?PE_MENU_CROSS:PE_MENU_TRIANGLE);
  else send(keys[fz()%(sizeof keys/sizeof keys[0])]);
  pe_build_info();draw_all();
  for(int i=0;i<s_info_count;++i) {
   const PeInfoLine *line=&s_info_lines[i];
   memcpy(s_text,s_info_text[line->source]+line->start,line->length);s_text[line->length]=G_END;
   assert(Draw_MeasureTextWidth(s_text)<=s_info->draw_state-4);
  }
  { static const char *const templates[]={"%s  HP %u  Def %u  Kills %u","Need %u Junk (have %u)",
     "L2 R2: Info   %u / %u","Loot: %u Junk","Drop: %s","Learn its %s for %u Junk?","%s   %d / %d   Junk %u"};
   for(unsigned i=0;i<sizeof templates/sizeof templates[0];++i) {
    const char *r=pe_l10n_ui(templates[i]);
    assert(r==templates[i] || (pe_format_well_formed(r) && pe_format_compatible(templates[i],r)));
   }
  }
  s_said_tick=fz()%2?s_tick:-100000;
  for(int page=0;page<8;++page) {
   u8 *text=NULL;s_tick+=PE_HELP_TICKS;pe_on_help_text(&text,NULL);assert(text);
   unsigned n=0;while(n<sizeof s_text&&text[n]!=G_END)++n;
   assert(n<sizeof s_text && Draw_MeasureTextWidth(text)<=PE_VIEWER_TITLE_WIDTH);
  }
 }
 fuzz_l10n=0;extended=0;font_advance=7;known=saved_known;
 if(s_viewer.stage.fullscreen)send(PE_MENU_CROSS);
 draw_all();
}
int main(void) {
 test_formats_and_fit();
 g_DrawPacketArenaBase=g_DrawPacketCursor=packet_arena;g_DrawOrderingTableEntry=(unsigned int *)&ordering;
 pe_bestiary_menu_register("test");MenuWidgetNode from={0};pe_open(&from);
 /* right of the icon rail, under the title bar, out to the status screen's right edge */
 assert(s_screen.panel->x==28 && s_screen.panel->y==32 && s_info->parent->x==28 && s_info->parent->grid_width==280);
 assert(s_info->parent->x+s_info->parent->grid_width<=308);
 assert(s_screen.list->visible_rows_mirror==6 && s_info->visible_rows_mirror==4);
 for(font_advance=4;font_advance<=10;++font_advance) {draw_all();check_all_lines();}
 send(PE_MENU_R2);assert(s_info_top==1);
 send(0x4000);draw_all();assert(s_info_top==0 && pe_current()==1);
 send(PE_MENU_R1);draw_all();assert(s_info_top==0 && pe_current()==7);
 send(PE_MENU_TRIANGLE);assert(s_viewer.stage.fullscreen);
 send(PE_MENU_CROSS);assert(!s_viewer.stage.fullscreen);
 send(PE_VIEWER_SQUARE);assert(s_viewer.paused);
 { /* the shared viewer's watchdog: no menu frame drawn for 3 game frames hides the picture, once */
  draw_all();const int before=hides;
  pe_on_frame(NULL,NULL);pe_on_frame(NULL,NULL);assert(hides==before && s_shown>=0);
  pe_on_frame(NULL,NULL);assert(hides==before+1 && s_shown==-1);
  pe_on_frame(NULL,NULL);assert(hides==before+1);
  draw_all();assert(s_shown>=0);
  assert(!pe_input(s_screen.panel,PE_VIEWER_SQUARE|PE_VIEWER_REPEAT) && s_viewer.paused);   /* a held Square doesn't toggle */
 }
 { /* the button table (pe_viewer.h), box and full screen */
  u8 want[64];u8 *text;
  send(PE_VIEWER_SQUARE);assert(!s_viewer.paused && !strcmp(pe_viewer_note_text(&s_viewer),"Playing"));
  int yaw=s_viewer.stage.yaw;
  send(PE_VIEWER_RIGHT);assert(s_viewer.stage.yaw==yaw);          /* the press alone doesn't turn */
  held=PE_VIEWER_RIGHT;draw_all();draw_all();assert(s_viewer.stage.yaw==yaw+2*PE_VIEWER_TURN_FRAME);   /* held: every frame */
  held=PE_VIEWER_LEFT;draw_all();assert(s_viewer.stage.yaw==yaw+PE_VIEWER_TURN_FRAME);
  held=PE_VIEWER_LEFT|PE_VIEWER_RIGHT;draw_all();assert(s_viewer.stage.yaw==yaw+PE_VIEWER_TURN_FRAME);
  held=0;draw_all();assert(s_viewer.stage.yaw==yaw+PE_VIEWER_TURN_FRAME && s_viewer.stage.manual);
  send(PE_VIEWER_START);assert(s_viewer.stage.yaw==PE_STAGE_FRONT_YAW && !s_viewer.stage.manual);   /* front again */
  assert(!strcmp(pe_viewer_note_text(&s_viewer),"Front view"));
  send(PE_MENU_R2);assert(s_viewer.stage.anim==0 && s_info_top==1);   /* box: L2 R2 scroll the details */
  send(PE_MENU_L2);assert(s_info_top==0);
  assert(!pe_input(s_screen.panel,0x200));                       /* box: an unused button isn't taken */
  assert(s_viewer.stage.fullscreen_top==32);                      /* full screen under the title bar */
  send(PE_MENU_TRIANGLE);assert(s_viewer.stage.fullscreen);
  send(PE_MENU_R2);assert(s_viewer.stage.anim==1 && s_info_top==0 && !strcmp(pe_viewer_note_text(&s_viewer),"Animation 2 / 3"));
  { /* the live state for test tools says the same */
   const char *st=pe_test_state("bestiary_screen");
   assert(st && strstr(st,"open=true;") && strstr(st,"viewer={;") && strstr(st,"fullscreen=true;"));
   assert(strstr(st,"anim=1;anim_count=3;anim_row=-1;note=Animation 2 / 3;") && strstr(st,"rows="));
  }
  send(PE_MENU_L2);send(PE_MENU_L2);assert(s_viewer.stage.anim==2);   /* wraps */
  assert(pe_input(s_screen.panel,0x200) && s_viewer.stage.fullscreen);   /* full screen takes every button */
  /* L1 / R1 land on a creature with a picture, and name the area */
  const int area=s_area;
  known=0;send(PE_MENU_L1);assert(s_area==area);known=7;          /* nothing to show anywhere: stays */
  send(PE_MENU_L1);draw_all();assert(s_area!=area && pe_current()==1 && !strcmp(pe_viewer_note_text(&s_viewer),"Day 1   Rat"));
  assert(s_viewer.stage.anim==0);                                  /* a new creature starts at its idle */
  send(0x4000);draw_all();assert(pe_current()==2 && !strcmp(pe_viewer_note_text(&s_viewer),"A longer creature"));   /* browsed: named */
  pe_viewer_note(&s_viewer,NULL);s_said_tick=-100000;s_tick=0;text=NULL;pe_on_help_text(&text,NULL);
  pe_text_from_ascii(want,sizeof want,"A longer creature");assert(text && !memcmp(text,want,17));   /* full screen: its name first */
  { /* the help pages name the full screen's buttons, the animation among them */
   int anim_page=0;u8 anim[24];pe_text_from_ascii(anim,sizeof anim,"L2 R2: Animation");
   for(s_tick=0;s_tick<8*PE_HELP_TICKS;s_tick+=PE_HELP_TICKS){text=NULL;pe_on_help_text(&text,NULL);anim_page|=!memcmp(text,anim,16);}
   assert(anim_page);
  }
  send(PE_MENU_CROSS);assert(!s_viewer.stage.fullscreen);          /* back */
  send(0x1000);send(PE_MENU_R1);draw_all();assert(pe_current()==7);   /* as it was: Rat remembered, Eve shown */
 }
 known=PE_BESTIARY_MET;draw_all();check_all_lines();
 known=0;draw_all();assert(s_info_top==0);
 assert(s_info_count<=PE_INFO_ROWS && !help_offers_scroll());   /* one page: no Info page in the title bar */
 known=7;draw_all();assert(s_info_count>PE_INFO_ROWS && help_offers_scroll());
 known=0;draw_all();
 known=7;send(PE_MENU_L1);draw_all();
 { /* the glyph that overflows is a space: the word before it stays on the line */
  const int saved_advance=font_advance;font_advance=14;draw_all();   /* the width, not the glyph budget, binds */
  const int fit=(s_info->draw_state-4)/font_advance;
  static char edge[128];const PeCreatureInfo *c=info(pe_current());const char *saved_drop=c->drop;
  assert(fit>8 && fit+4<(int)sizeof edge);
  memset(edge,'A',fit-6);strcpy(edge+fit-6," BB");     /* "Drop: " + word = exactly the width */
  creatures[pe_current()].drop=edge;pe_build_info();
  int first=-1;for(int i=0;i<s_info_count;++i)if(s_info_lines[i].source==2){first=i;break;}
  assert(first>=0 && s_info_lines[first].length==fit);
  assert(s_info_lines[first+1].source==2 && s_info_lines[first+1].length==2);
  creatures[pe_current()].drop=saved_drop;font_advance=saved_advance;draw_all();
 }
 static char long_loot[400];memset(long_loot,'A',sizeof long_loot-1);creatures[1].drop=long_loot;
 draw_all();check_all_lines();
 extended=1;draw_all();check_all_lines();
 for(int i=0;i<s_info_count;++i) {const PeInfoLine *l=&s_info_lines[i];assert(s_info_text[l->source][l->start]!=0xC5);}
 extended=0;
 test_hostile_pack();
 send(PE_MENU_CIRCLE);assert(current==&from && !s_screen.list);
 pe_open(&from);draw_all();assert(s_info_top==0);
 send(PE_MENU_CIRCLE);for(int i=0;i<24;++i)assert(!used[i]);
 printf("Bestiary checks passed: full-width panel, complete wrapped details, overflowing-space breaks, bounded scrolling, Info page only when it scrolls, selection reset, locked tiers, viewer controls, live state, hostile translations, teardown; peak %zu bytes.\n",max_frame_bytes);
 return 0;
}
