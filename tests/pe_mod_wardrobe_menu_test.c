/* Production Wardrobe and host widgets; game drawing and the model stage are simulated. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "pe_test_state_writer.h"
#include "../mods/host/pe_main_menu.c"
#include "../mods/host/pe_viewer.c"
#include "../mods/pe_wardrobe/adapters/pe1/pe1_menu.c"
static size_t frame_bytes, max_frame_bytes;
_Alignas(RenderTexturedQuad) static unsigned char packet_arena[0x4000];
static RenderNativeTag ordering;
static int force_large_icon, effect_sprites, custom_badges;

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
int Draw_MeasureTextWidth(u8 *t) { int n=0;while(*t++!=0xFF)++n;return n*font_advance; }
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
MenuWidgetSimpleDescriptor *MenuWidget_LookupSimpleDescriptor(unsigned int i) { static MenuWidgetSimpleDescriptor d={28,24,252,0};(void)i;return &d; }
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
static int name_queries,price_queries,tool_queries;
static u8 last_text[128];
void Draw_SetColor(int c) { g_DrawPrimColor=c; }
void Draw_SetTextDimmed(int d) { g_DrawTextDimmed=d; }
void Draw_PrintRawText(u8 *text) {
    assert(Draw_MeasureTextWidth(text)<=print_limit);++print_count;
    int copy=0;do {last_text[copy]=text[copy];}while(text[copy++]!=0xFF&&copy<127);
    for(u8 *p=text;*p!=0xFF;++p)frame_bytes+=sizeof(RenderTexturedQuad);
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
static PeCostume costumes[40];
static const PeCostume *worn;
static int wears, provider_loads, shows, hides, story_bank=10;
/* Costumes are cosmetic: the Wardrobe has no combat-style hooks to stub. */
int pe_wardrobe_owned_count(void) {return 40;}
const PeCostume *pe_wardrobe_owned(int k) {return k>=0&&k<40?&costumes[k]:NULL;}
const PeCostume *pe_wardrobe_worn(void) {return worn;}
void pe_wardrobe_wear_later(const PeCostume *c) {++wears;worn=c;}
int pe_wardrobe_story_bank(void) {return story_bank;}
int pe_skin_preview_source(const char *folder, PeModelSource *out) {
    if (!folder || strcmp(folder, "harlequin") != 0 || !out) return 0;
    *out = (PeModelSource){.kind = PE_MODEL_SKIN, .folder = folder};
    return 1;
}
static void provider(int wearing) {(void)wearing;++provider_loads;}
/* Weapons on view (pe_wardrobe_weapons.c), simulated: Aya's gun and two imported. */
static int weapon_refreshes, weapon_releases, weapon_stale;
static const char *const weapon_names[3]={"Aya's gun","Knife (Claire)","Handgun Claire (Claire)"};
void pe_ward_weapons_refresh(void) {++weapon_refreshes;weapon_stale=0;}
int pe_ward_weapons_stale(void) {return weapon_stale;}
void pe_ward_weapons_release(void) {++weapon_releases;}
int pe_ward_weapons_count(void) {return 3;}
const char *pe_ward_weapon_name(int k) {return k>=0&&k<3?weapon_names[k]:"";}
const char *pe_ward_weapon_group(int k) {return k==0?"Parasite Eve":"Resident Evil 2";}
/* the second is a melee weapon, the third a gun; a fourth look can stand in for neither */
static char gun_look[64],melee_look[64];
static PeImpWeaponInfo infos[3]={{0},{.uses=PE_IMP_WEAPON_MELEE,.hands=1},{.uses=PE_IMP_WEAPON_GUN,.hands=1}};
const char *pe_ward_weapon_id(int k) {static const char *const id[3]={"","re2:weapon/knife","re2:weapon/handgun"};return k>=0&&k<3?id[k]:"";}
const PeImpWeaponInfo *pe_ward_weapon_info(int k) {return k>0&&k<3?&infos[k]:NULL;}
uint32_t pe1_weapon_uses(const PeImpWeaponInfo *i,char *why,size_t n) {if(i->hands==1)return i->uses;snprintf(why,n,"it comes in a pair");return 0;}
const char *pe_ward_weapon_look(uint32_t use) {const char *l=use==PE_IMP_WEAPON_GUN?gun_look:melee_look;return *l?l:NULL;}
int pe_ward_weapon_look_set(uint32_t use,const char *id) {snprintf(use==PE_IMP_WEAPON_GUN?gun_look:melee_look,64,"%s",id?id:"");return 0;}
const char *pe_ward_weapon_note(int k) {return k==0?"Every gun Aya holds":"Imported from Resident Evil 2";}
int pe_ward_weapon_source(int k,PeModelSource *src) {
    memset(src,0,sizeof *src);if(k<0||k>=3)return 0;src->kind=PE_MODEL_CALLBACK;src->user=(void *)(intptr_t)(k+1);return 1;
}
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
    pe_draw_list(s_screen.list);pe_draw_preview(s_frame);pe_draw_info(s_info);
    if(frame_bytes>max_frame_bytes)max_frame_bytes=frame_bytes;
    assert(frame_bytes<=0x2800);  /* reserve 6 KB for native frames, title, clock and side rail */
}
int main(void) {
    for(int i=0;i<40;++i) costumes[i]=(PeCostume){.key="test",.name="A very long custom costume name that must not spill into the preview",
        .group=i<20?"First group":"Second group",.bank=-1,.bundle="harlequin",.price=999};
    costumes[0].bank=10; costumes[1].load=provider; costumes[1].bundle=NULL;
    worn=&costumes[39];
    g_DrawPacketArenaBase=g_DrawPacketCursor=packet_arena;g_DrawOrderingTableEntry=(unsigned int *)&ordering;
    pe_wardrobe_menu_register("test");assert(s_viewer.stage.slot==3);
    MenuWidgetNode from={0}; pe_open(&from);
    assert(current==s_screen.list && s_screen.list->visible_rows_mirror==6 && s_info->visible_rows_mirror==3);
    assert(s_screen.list->draw_state==112 && s_frame->draw_state==112);
    assert(s_viewer.stage.x>=156 && s_viewer.stage.w<=128 && s_info->parent->y<224);
    assert(s_members==41 && pe_current()==40 && s_screen.list->scroll_y==35);
    draw_all();assert(!wears && !provider_loads && s_viewer.stage.source.kind==PE_MODEL_SKIN);
    /* Costumes are cosmetic: combat styles are their own mod (pe_styles). */
    assert(worn==&costumes[39] && !wears);
    assert(!strcmp(s_viewer.stage.source.folder,"harlequin"));
    send(PE_VIEWER_TRIANGLE);assert(s_viewer.stage.fullscreen);
    send(PE_MENU_CROSS);assert(!s_viewer.stage.fullscreen && !wears); /* fullscreen Cross only exits */
    int selected=s_screen.list->cursor_y;
    assert(s_screen.list->update==pe_screen_preview_input);
    send(PE_VIEWER_RIGHT);assert(s_viewer.stage.yaw==0 && s_screen.list->cursor_y==selected);   /* turned as it draws: */
    held=PE_VIEWER_RIGHT;draw_all();assert(s_viewer.stage.yaw==PE_VIEWER_TURN_FRAME);           /* held, every frame */
    held=PE_VIEWER_LEFT;draw_all();assert(s_viewer.stage.yaw==0 && s_screen.list->cursor_y==selected);held=0;
    send(PE_VIEWER_START);assert(s_viewer.stage.yaw==PE_STAGE_FRONT_YAW && !s_viewer.stage.manual);   /* front again */
    assert(s_viewer.stage.fullscreen_top==24);                       /* full screen under the title bar (the screen area's top) */
    send(PE_VIEWER_R2);assert(s_viewer.stage.anim==1 && !strcmp(pe_viewer_note_text(&s_viewer),"Animation 2 / 3"));   /* L2 R2: animation */
    { const char *st=pe_test_state("wardrobe_screen");   /* the live state for test tools */
      assert(st && strstr(st,"open=true;mode=outfits;") && strstr(st,"anim=1;anim_count=3;")); }
    send(PE_VIEWER_L2);assert(s_viewer.stage.anim==0 && s_mode==0); /* no longer outfits / weapons */
    send(0x1000);assert(s_screen.list->cursor_y==selected-1);draw_all();
    send(0x4000);assert(s_screen.list->cursor_y==selected);draw_all();
    send(PE_VIEWER_SQUARE);assert(!pe_input(s_screen.panel,PE_VIEWER_SQUARE|PE_VIEWER_REPEAT));assert(s_viewer.paused);draw_all();assert(s_viewer.stage.paused);
    send(PE_R1);assert(s_members==1 && pe_current()==0);draw_all();
    assert(s_viewer.stage.source.folder==NULL && s_viewer.stage.source.map==10);
    send(PE_MENU_CROSS);assert(wears==1 && !worn);
    send(PE_R1);assert(s_members==20);draw_all();assert(s_viewer.stage.source.map==10);
    pe_info_row(1);
    u8 wear_label[32]; pe_text_from_ascii(wear_label,sizeof wear_label,"X: Wear this outfit");
    assert(!memcmp(last_text,wear_label,20)); /* complete action label, including terminator */
    s_screen.list->cursor_y=1;draw_all();assert(!s_preview && !provider_loads);
    send(PE_VIEWER_TRIANGLE);assert(!s_viewer.stage.fullscreen);
    send(PE_MENU_CROSS);assert(wears==2 && worn==&costumes[1] && !provider_loads);
    s_screen.list->cursor_y=19;s_screen.list->scroll_y=14;draw_all();
    send(PE_R1);draw_all();send(PE_L1);assert(s_screen.list->cursor_y==19 && s_screen.list->scroll_y==14);
    for(int advance=4;advance<=10;++advance) {font_advance=advance;draw_all();u8 *help=NULL;pe_on_help_text(&help,NULL);assert(help && Draw_MeasureTextWidth(help)<=278);}
    for(int i=0;i<3;++i)pe_on_frame(NULL,NULL);assert(!s_viewer.stage.has_source && s_shown==-1);
    draw_all();assert(s_viewer.stage.has_source);
    /* Select: weapons; outfits keep their place meanwhile */
    { const int before=weapon_refreshes;                /* a scan while playing: never under the open screen */
      weapon_stale=1;assert(pe_row_shown() && weapon_refreshes==before && weapon_stale);
      MenuWidgetNode *const list=s_screen.list;s_screen.list=NULL;
      assert(pe_row_shown() && weapon_refreshes==before+1 && pe_row_shown() && weapon_refreshes==before+1);
      s_screen.list=list; }
    const int outfit_group=s_category,outfit_row=s_screen.list->cursor_y;
    send(PE_SELECT);assert(!strcmp(pe_viewer_note_text(&s_viewer),"Weapons"));
    assert(s_mode==1 && s_members==3 && s_groups==3 && pe_current()==0);draw_all();
    assert(s_viewer.stage.source.kind==PE_MODEL_CALLBACK && s_viewer.stage.source.user==(void *)1 && s_preview);
    send(PE_MENU_CROSS);assert(wears==2 && worn==&costumes[1] && !*gun_look && !*melee_look);   /* her own, already in use */
    /* No button in Weapons changes what Aya wears or runs a provider's gameplay loader */
    for(unsigned bit=0;bit<16;++bit) {
        const unsigned b=1u<<bit;
        if(b&(PE_SELECT|PE_MENU_CIRCLE))continue;                   /* leave the mode or the screen */
        if(b&(0x1000u|0x4000u|PE_VIEWER_LEFT|PE_VIEWER_RIGHT|PE_L1|PE_R1|PE_VIEWER_L2|PE_VIEWER_R2|PE_VIEWER_START|PE_VIEWER_TRIANGLE|PE_VIEWER_SQUARE|PE_MENU_CROSS)) {
            pe_input(s_screen.panel,b);if(s_viewer.stage.fullscreen)pe_viewer_fullscreen(&s_viewer,0);draw_all();
        }
        assert(s_mode==1 && wears==2 && worn==&costumes[1] && !provider_loads);
    }
    if(s_viewer.paused){send(PE_VIEWER_SQUARE);}
    memset(s_cursor,0,sizeof s_cursor);s_category=0;pe_set_group(0);
    pe_info_row(2);{u8 note[32];pe_text_from_ascii(note,sizeof note,"Every gun Aya holds");assert(!memcmp(last_text,note,19));}
    send(PE_R1);assert(s_members==1);send(PE_R1);assert(s_members==2 && pe_current()==1);draw_all();
    assert(s_viewer.stage.source.user==(void *)2);
    send(PE_VIEWER_TRIANGLE);assert(s_viewer.stage.fullscreen);
    { /* full screen takes every button; L1 R1 and Select still work there, and say what changed */
        assert(pe_input(s_screen.panel,0x200) && s_viewer.stage.fullscreen);
        send(PE_L1);assert(s_viewer.stage.fullscreen && !strcmp(pe_viewer_note_text(&s_viewer),s_group[s_category]));
        send(PE_R1);assert(s_members==2);
        send(0x4000);draw_all();assert(!strcmp(pe_viewer_note_text(&s_viewer),pe_item_name(pe_current())));   /* browsed: named */
        send(0x1000);draw_all();assert(pe_current()==1);
        pe_viewer_note(&s_viewer,NULL);s_tick=0;u8 *help=NULL,want[64];pe_on_help_text(&help,NULL);
        pe_text_from_ascii(want,sizeof want,pe_item_name(1));assert(help && !memcmp(help,want,strlen(pe_item_name(1))));   /* its name first */
    }
    send(PE_MENU_CIRCLE);assert(!s_viewer.stage.fullscreen);
    /* Cross: a look for what it can stand in for, taken off by another Cross; her own gun takes both off */
#define LINE(text) do {u8 l_[40];pe_info_row(1);pe_text_from_ascii(l_,sizeof l_,text);assert(!memcmp(last_text,l_,strlen(text)+1));} while(0)
    *gun_look=*melee_look=0;font_advance=7;assert(pe_current()==1);LINE("X: Use for melee");
    send(PE_MENU_CROSS);assert(!strcmp(melee_look,"re2:weapon/knife") && !*gun_look && wears==2);LINE("In use   X: Take off");
    assert(!strcmp(pe_viewer_note_text(&s_viewer),"New weapon look"));
    { const char *st=pe_test_state("wardrobe_screen");assert(st && strstr(st,"melee_look=re2:weapon/knife;")); }
    send(0x4000);LINE("X: Use for guns");send(PE_MENU_CROSS);assert(!strcmp(gun_look,"re2:weapon/handgun") && *melee_look);
    pe_row(1);assert(g_DrawPrimColor==0x808080);                       /* in yellow, then back to the list's colour */
    send(PE_MENU_CROSS);assert(!*gun_look && *melee_look);LINE("X: Use for guns");
    infos[2].traits=PE_IMP_WEAPON_TWO_HANDED;LINE("X: Use for long guns");infos[2].traits=0;                   /* a rifle */
    infos[2].uses=PE_IMP_WEAPON_GUN|PE_IMP_WEAPON_MELEE;LINE("X: Use for all weapons");                   /* a gunblade */
    send(PE_MENU_CROSS);assert(!strcmp(gun_look,"re2:weapon/handgun") && !strcmp(melee_look,gun_look));LINE("In use   X: Take off");
    infos[2].hands=2;LINE("it comes in a pair");send(PE_MENU_CROSS);assert(*gun_look && *melee_look);infos[2].hands=1;
    send(0x1000);assert(pe_current()==1);
    { int back=s_category;pe_set_group(0);s_screen.list->cursor_y=0;assert(pe_current()==0);LINE("X: Back to her own");
      send(PE_MENU_CROSS);assert(!*gun_look && !*melee_look && wears==2);LINE("In use");
      pe_set_group(back);assert(pe_current()==1); }
    for(int advance=4;advance<=10;++advance) {font_advance=advance;s_tick+=150;u8 *help=NULL;pe_on_help_text(&help,NULL);assert(help && Draw_MeasureTextWidth(help)<=278);}
    send(PE_SELECT);assert(s_mode==0 && s_category==outfit_group && s_screen.list->cursor_y==outfit_row);draw_all();   /* outfits, where they were */
    send(PE_SELECT);assert(s_mode==1 && pe_current()==1);send(PE_SELECT);   /* weapons, where they were */
    s_category=0;pe_set_group(0);s_screen.list->cursor_y=2;draw_all();   /* the worn one: no preview */
    assert(!s_preview && !s_viewer.stage.has_source && !provider_loads);
    send(PE_MENU_CIRCLE);assert(weapon_releases==1);assert(current==&from && !s_screen.list && !s_viewer.stage.has_source);
    for(int i=0;i<24;++i)assert(!used[i]);
    assert(!provider_loads && wears==2);
    printf("Wardrobe checks passed: owned-only, equip-only, previews, grouping, scrolling, long text, fullscreen, pause, smooth turn, animation, live state, Select for weapons with each mode's place, teardown; body peak %zu bytes.\n",max_frame_bytes);
    return 0;
}
