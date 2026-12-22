#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pe_catalog.h"
#include "pe_catalog_mod.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_save.h"
#include "pe_services.h"
#include "pe1/inventory_slots.h"
SaveRuntimeState g_SaveRuntimeState;
GameStateBlock g_GameStateBlock;
Pe1GameState g_GameState;
InventoryItemWorkspace g_InventoryItemWorkspace;
static ItemDataRecord bases[256];
int g_InvBonusSlotCount;
s16 *g_InvActiveListOverride;
int g_InvOverrideSlotLimit;
s32 g_InvSavedSelectionFromStorage[2], g_InvSavedSelectionIndex[2];
static PeHookFn tool_transfer_hook;
int pe_service_publish(const char *n,int v,const void *a,const char *m){(void)n;(void)v;(void)a;(void)m;return 0;}
int pe_save_register(const PeSaveRecord *b){(void)b;return 0;}
int pe_menu_register_int(const char *p,const char *l,const char *d,int *v,int lo,int hi,int step){(void)p;(void)l;(void)d;(void)v;(void)lo;(void)hi;(void)step;return 0;}
void pe_catalog_pages_register(void){}
void pe_mod_log(const char *m,const char *fmt,...){(void)m;(void)fmt;}
int pe_hook_add(int id,PeHookFn fn,void *u,int p,const char *m){
    (void)u;(void)p;(void)m;
    if(id==PE_HOOK_TOOL_TRANSFER) tool_transfer_hook=fn;
    return 0;
}
static unsigned junk=1000;
static int enabled=1;
int pe_game_loaded(void) { return 1; }
int pe_catw_enabled(void) { return enabled; }
uint32_t pe_catw_price(uint32_t v) { return v; }
uint32_t pe_catw_junk(void) { return junk; }
void pe_catw_give_junk(uint32_t n) { junk+=n; }
int pe_catw_spend_junk(uint32_t n) { if(junk<n)return 0;junk-=n;return 1; }
int pe_catw_armor_has(int e) { (void)e;return 0; }
ItemDataRecord *pe_base_item(unsigned id) { return id<256?&bases[id]:NULL; }
ItemDataRecord *pe_equipped(int armor) { return pe_cat_bag_record(armor?g_AyaSaveState.equipped_armor_slot:g_AyaSaveState.equipped_weapon_slot); }
void pe_toast(const char *text) { (void)text; }
void pe_log(const char *tag,const char *fmt,...) { (void)tag;(void)fmt; }
static int stack_extra;
static int test_take(int l,int slot) {
    if(l==0 && g_AyaSaveState.inventory_items[slot] && stack_extra>0){--stack_extra;return 1;}
    if(l==0)g_AyaSaveState.inventory_items[slot]=0;
    else g_WayneStorageItems[slot]=0;
    return 1;
}
static const PeStacksApi test_stacks={.take=test_take};
const void *pe_service_get(const char *n,int v) { return (!strcmp(n,"stacks")&&v==1&&stack_extra>=0)?&test_stacks:NULL; }
int pe_catalog_armor_unlocked(int effect);
int pe_catalog_unlock_armor(int effect);
int main(void) {
    /* The "catalog" service (Requisition, battle rewards) and the Catalog's own install rule read
     * one record: unlocking an economy effect sets that effect alone (issue #210). */
    for (int e=PE_FX_BARGAIN;e<=PE_FX_SALVAGER;++e) {
        pe_catalog_state()->bits[1]=0;
        assert(pe_catalog_unlock_armor(e) && !pe_catalog_unlock_armor(e));
        for (int k=1;k<32;++k) assert(pe_catalog_armor_unlocked(k)==(k==e) && pe_cat_unlocked(1,k)==(k==e));
    }
    pe_catalog_state()->bits[1]=0;
    g_AyaSaveState.inventory_slot_count=10;
    g_AyaSaveState.equipped_weapon_slot=0;g_AyaSaveState.equipped_armor_slot=1;
    bases[0x45]=(ItemDataRecord){.iconId=1,.itemId=0x45,.kind=1,.tailCount=3,.tailCapacity=3};
    ItemDataRecord *gun=&g_InventoryRuntime.equipment[0],*armor=&g_InventoryRuntime.equipment[1];
    *gun=bases[0x45];*armor=(ItemDataRecord){.iconId=17,.itemId=0x97,.kind=9,.tailCount=3,.tailCapacity=3};
    g_AyaSaveState.inventory_items[0]=0x100;g_AyaSaveState.inventory_items[1]=0x101;
    PeCatalogState *cat=pe_catalog_state();cat->bits[0]=(1u<<1)|(1u<<2)|(1u<<20);cat->bits[1]=1u<<12;
    gun->tailData[0]=0x21;
    ItemDataRecord before=*gun;unsigned balance=junk;
    assert(pe_cat_install(0,1,2,1)==PE_CAT_OK && !memcmp(&before,gun,sizeof before) && junk==balance);
    assert(pe_cat_install(0,1,2,0)==PE_CAT_OK && gun->tailData[0]==0 && gun->tailData[1]==0x22 && junk==balance-30);
    assert(pe_cat_install(0,2,20,0)==PE_CAT_TOOL);
    g_AyaSaveState.inventory_items[2]=0x16;stack_extra=2;balance=junk;
    assert(pe_cat_install(0,2,20,0)==PE_CAT_OK && gun->tailData[2]==0x74 && g_AyaSaveState.inventory_items[2]==0x16 && stack_extra==1 && junk==balance-80);
    gun->tailData[2]=0;stack_extra=0;balance=junk;
    assert(pe_cat_install(0,2,20,0)==PE_CAT_OK && gun->tailData[2]==0x74 && g_AyaSaveState.inventory_items[2]==0 && junk==balance-80);
    /* Issue #366: Stash-space armor mods (Bag +1/+2/+4) can be upgraded on a full bag,
     * downgraded/removed when enough free slots exist (compacting tail slots safely),
     * and refused only when shrinking would strand items. */
    cat->bits[1]=(1u<<8)|(1u<<9)|(1u<<10)|(1u<<12);
    armor->tailData[0]=0xa9; /* Bag +2 -> limit 12 */
    g_InvBonusSlotCount=2;
    for(int i=2;i<12;++i) g_AyaSaveState.inventory_items[i]=0x06; /* 12/12 full bag */
    assert(pe_cat_remove(1,0,1)==PE_CAT_BAG && pe_cat_remove(1,0,0)==PE_CAT_BAG);
    assert(pe_cat_install(1,0,12,0)==PE_CAT_BAG && pe_cat_install(1,0,8,0)==PE_CAT_BAG);
    assert(armor->tailData[0]==0xa9 && g_InvBonusSlotCount==2);
    /* Upgrading Bag +2 -> Bag +4 on a 100% full bag succeeds and grows g_InvBonusSlotCount immediately. */
    assert(pe_cat_install(1,1,10,1)==PE_CAT_OK);
    assert(pe_cat_install(1,1,10,0)==PE_CAT_OK);
    assert(armor->tailData[0]==0 && armor->tailData[1]==0xaa && g_InvBonusSlotCount==4);
    /* Downgrading Bag +4 -> Bag +1 when items sit in tail slots [11..13] compacts them safely. */
    for(int i=2;i<14;++i) g_AyaSaveState.inventory_items[i]=0;
    g_AyaSaveState.inventory_items[1]=0;
    g_AyaSaveState.inventory_items[12]=0x06;
    g_AyaSaveState.inventory_items[13]=0x101; /* equipped armor parked in tail slot 13 */
    g_AyaSaveState.equipped_armor_slot=13;
    g_InventoryRuntime.tracked[2]=13;
    assert(pe_cat_install(1,1,8,1)==PE_CAT_OK && g_AyaSaveState.equipped_armor_slot==13 && g_InvBonusSlotCount==4);
    assert(pe_cat_install(1,1,8,0)==PE_CAT_OK);
    assert(armor->tailData[1]==0xa8 && g_InvBonusSlotCount==1);
    assert(!g_AyaSaveState.inventory_items[12] && !g_AyaSaveState.inventory_items[13]);
    assert(g_AyaSaveState.equipped_armor_slot>=0 && g_AyaSaveState.equipped_armor_slot<11);
    assert(g_InventoryRuntime.tracked[2]==g_AyaSaveState.equipped_armor_slot);
    assert(g_AyaSaveState.inventory_items[g_AyaSaveState.equipped_armor_slot]==0x101);
    /* Removing Bag +1 with plenty of free space succeeds and drops bonus to 0. */
    assert(pe_cat_remove(1,1,0)==PE_CAT_OK && armor->tailData[1]==0 && g_InvBonusSlotCount==0);
    /* At the 50-slot cap, removing Bag +4 is always allowed even when all 50 slots are full. */
    g_AyaSaveState.inventory_slot_count=50;
    armor->tailData[0]=0xaa;g_InvBonusSlotCount=4;
    for(int i=0;i<50;++i) if(!g_AyaSaveState.inventory_items[i]) g_AyaSaveState.inventory_items[i]=0x06;
    assert(pe_cat_remove(1,0,0)==PE_CAT_OK && armor->tailData[0]==0 && g_InvBonusSlotCount==0);
    /* Restore clean bag state for the dismantle/rebuild test below. */
    g_AyaSaveState.inventory_slot_count=10;g_InvBonusSlotCount=0;
    memset(g_AyaSaveState.inventory_items,0,sizeof g_AyaSaveState.inventory_items);
    g_AyaSaveState.inventory_items[0]=0x100;g_AyaSaveState.inventory_items[1]=0x101;
    g_AyaSaveState.equipped_weapon_slot=0;g_AyaSaveState.equipped_armor_slot=1;
    enabled=0;before=*gun;balance=junk;
    assert(pe_cat_install(0,0,1,0)==PE_CAT_OFF && !memcmp(&before,gun,sizeof before) && junk==balance);
    enabled=1;
    /* Dismantle an unequipped weapon and rebuild the exact bonuses and slots. */
    g_InventoryRuntime.equipment[2]=bases[0x45];
    g_InventoryRuntime.equipment[2].bonusStats[0]=23;
    g_InventoryRuntime.equipment[2].tailData[0]=0x21;
    g_AyaSaveState.inventory_items[2]=0x102;
    assert(pe_dismantle_list_count()==1);*pe_dismantle_choice()=0;
    pe_dismantle_run();assert(g_AyaSaveState.inventory_items[2]==0x102);
    pe_dismantle_run();assert(!g_AyaSaveState.inventory_items[2] && pe_rebuild_count()==1);
    char msg[96];balance=junk;unsigned price=pe_rebuild_price_index(0);
    assert(pe_rebuild_index(0,msg,sizeof msg) && junk==balance-price && !pe_rebuild_count());
    ItemDataRecord *rebuilt=pe_cat_bag_record(2);
    assert(rebuilt && rebuilt->itemId==0x45 && rebuilt->kind==1 && rebuilt->bonusStats[0]==23 && rebuilt->tailCount==3);
    for(int i=0;i<10;++i)assert(rebuilt->tailData[i]==0);
    /* A damaged/imported catalog must not manufacture an invalid game record. */
    cat->rebuild_count=1;cat->rebuild[0]=(PeRebuildEntry){.id=0x45,.slots=255};
    balance=junk;ItemDataRecord saved=*rebuilt;
    assert(!pe_rebuild_index(0,msg,sizeof msg));
    assert(junk==balance && cat->rebuild_count==1 && !g_AyaSaveState.inventory_items[3]);
    assert(!memcmp(&saved,rebuilt,sizeof saved));

    /* Issue #366: Learn mods in Mod Catalog on Tool / Super Tool transfer (Super Tool default). */
    pe_dismantle_register("pe_catalog");
    assert(tool_transfer_hook != NULL);
    assert(*pe_dismantle_learn_on_tool() == PE_TOOL_LEARN_SUPER_TOOL);
    cat->bits[0] = 0; cat->bits[1] = 0; cat->rebuild_count = 0;
    /* Donor gun in bag slot 0 (ROF 5 = 0x23, Heat = 0x09), Dest gun in bag slot 1 (ROF 2 = 0x21). */
    g_InventoryRuntime.equipment[0] = (ItemDataRecord){.iconId=1,.itemId=0x45,.kind=1,.tailCount=2,.tailCapacity=2,.tailData={0x23,0x09}};
    g_InventoryRuntime.equipment[1] = (ItemDataRecord){.iconId=1,.itemId=0x45,.kind=1,.tailCount=2,.tailCapacity=2,.tailData={0x21,0}};
    g_AyaSaveState.inventory_items[0] = 0x100;
    g_AyaSaveState.inventory_items[1] = 0x101;
    g_InvSavedSelectionFromStorage[0] = 0; g_InvSavedSelectionIndex[0] = 0;
    g_InvSavedSelectionFromStorage[1] = 0; g_InvSavedSelectionIndex[1] = 1;
    /* 1. Default (Super Tool only): Super Tool (flags=1) moving ROF 5 onto ROF 2 learns both
     *    ROF 5 (moved) and ROF 2 (overwritten), without salvaging donor or paying Junk. */
    balance = junk;
    PeHookToolTransfer tx = {.selection=0, .modifier=0, .flags=1, .cost=1};
    tool_transfer_hook(&tx, NULL);
    assert(pe_catalog_is_unlocked(0, 3) && pe_catalog_is_unlocked(0, 1) && !pe_catalog_is_unlocked(0, 9));
    assert(junk == balance && cat->rebuild_count == 0);
    /* 2. Full destination (no free slot, no matching group): transfer cannot fit -> must NOT learn Heat (9). */
    g_InventoryRuntime.equipment[1].tailData[1] = 0x0A; /* Frost (ungrouped) fills last slot */
    tx = (PeHookToolTransfer){.selection=0, .modifier=1, .flags=1, .cost=1};
    tool_transfer_hook(&tx, NULL);
    assert(!pe_catalog_is_unlocked(0, 9));
    /* 3. Default (Super Tool only): regular Tool (flags=0) moving Heat (9) does NOT learn Heat (9),
     *    while still salvaging remaining donor mod ROF 5 (3). */
    g_InventoryRuntime.equipment[1].tailData[1] = 0;
    cat->bits[0] = 0; cat->rebuild_count = 0; balance = junk;
    tx = (PeHookToolTransfer){.selection=0, .modifier=1, .flags=0, .cost=1};
    tool_transfer_hook(&tx, NULL);
    assert(!pe_catalog_is_unlocked(0, 9) && pe_catalog_is_unlocked(0, 3));
    assert(cat->rebuild_count == 1 && junk > balance);
    /* 4. Opt-in (Tool + Super Tool): regular Tool (flags=0) moving Heat (9) DOES learn Heat (9)
     *    AND salvages remaining donor mod ROF 5 (3). */
    *pe_dismantle_learn_on_tool() = PE_TOOL_LEARN_ANY_TOOL;
    cat->bits[0] = 0; cat->rebuild_count = 0; balance = junk;
    tool_transfer_hook(&tx, NULL);
    assert(pe_catalog_is_unlocked(0, 9) && pe_catalog_is_unlocked(0, 3));
    assert(cat->rebuild_count == 1 && junk > balance);
    /* 5. Mode OFF: Super Tool does not learn moved mod, but still protects overwritten mod. */
    *pe_dismantle_learn_on_tool() = PE_TOOL_LEARN_OFF;
    cat->bits[0] = 0;
    tx = (PeHookToolTransfer){.selection=0, .modifier=0, .flags=1, .cost=1};
    tool_transfer_hook(&tx, NULL);
    assert(!pe_catalog_is_unlocked(0, 3) && pe_catalog_is_unlocked(0, 1));
    *pe_dismantle_learn_on_tool() = PE_TOOL_LEARN_SUPER_TOOL;
    /* 6. Economy OFF: nothing learned. */
    enabled = 0; cat->bits[0] = 0;
    tool_transfer_hook(&tx, NULL);
    assert(cat->bits[0] == 0);
    /* 7. Economy OFF with "Use without Junk economy": a Super Tool learns the moved mod... */
    {
        int fresh = -1;
        ItemDataRecord donor = g_InventoryRuntime.equipment[0], *worn = &g_InventoryRuntime.equipment[1];
        s8 equipped = g_AyaSaveState.equipped_weapon_slot;
        g_AyaSaveState.equipped_weapon_slot = 1;
        memset(&g_AyaSaveState.inventory_items[2], 0, sizeof g_AyaSaveState.inventory_items - 2 * sizeof(s16));
        memset(g_WayneStorageItems, 0, sizeof g_WayneStorageItems);
        cat->rebuild_count = 0; balance = junk; stack_extra = -1;
        assert(!pe_cat_enabled() && pe_cat_install(0, 1, 9, 1) == PE_CAT_OFF);
        *pe_cat_standalone_option() = 1;
        assert(pe_cat_enabled());
        tx = (PeHookToolTransfer){.selection=0, .modifier=1, .flags=1, .cost=1};   /* Heat */
        tool_transfer_hook(&tx, NULL);
        assert(pe_catalog_is_unlocked(0, 9) && !pe_catalog_is_unlocked(0, 3));
        /* ...a Tool follows the same option, and never salvages: no Junk, no Rebuild entry. */
        cat->bits[0] = 0; tx.flags = 0;
        tool_transfer_hook(&tx, NULL);
        assert(!cat->bits[0]);
        *pe_dismantle_learn_on_tool() = PE_TOOL_LEARN_ANY_TOOL;
        tool_transfer_hook(&tx, NULL);
        assert(cat->bits[0] == 1u << 9 && junk == balance && !cat->rebuild_count);
        *pe_dismantle_learn_on_tool() = PE_TOOL_LEARN_SUPER_TOOL;
        /* An install costs one Tool (item 0x16) instead of Junk, whatever the tier: never free. */
        assert(pe_cat_price(0, 9) == 0 && pe_cat_needs_tool(0, 9));
        assert(pe_cat_install(0, 1, 9, 0) == PE_CAT_TOOL && worn->tailData[1] == 0);
        g_AyaSaveState.inventory_items[5] = 0x16;
        assert(pe_cat_install(0, 1, 9, 1) == PE_CAT_OK && g_AyaSaveState.inventory_items[5] == 0x16);
        assert(pe_cat_install(0, 1, 9, 0) == PE_CAT_OK && (worn->tailData[1] & 0x1F) == 9);
        assert(!g_AyaSaveState.inventory_items[5] && junk == balance);
        /* Dismantle stays the economy's. */
        assert(pe_dismantle_selected_payout(&fresh) > 0);
        pe_dismantle_run(); pe_dismantle_run();
        assert(!memcmp(&donor, &g_InventoryRuntime.equipment[0], sizeof donor) && junk == balance);
        /* With the economy on the option changes nothing. */
        enabled = 1;
        assert(pe_cat_price(0, 9) > 0 && !pe_cat_needs_tool(0, 9));
        *pe_cat_standalone_option() = 0;
        g_AyaSaveState.equipped_weapon_slot = equipped;
    }

    puts("Catalog: dry run, groups, premium Tools, Bag protection, disabled parity, rebuild, and Tool-transfer learning passed");
    return 0;
}
