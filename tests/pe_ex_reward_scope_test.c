#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include "../mods/pe_rebalance/pe_ex_balance.c"

SaveRuntimeState g_SaveRuntimeState;
static int s_room;
int pe_room_number(void) { return s_room; }

int main(void) {
    s_ex_enabled = s_ex_rewards = 1;
    const int normal[] = {59, 85, 324, 358, 999};
    for (unsigned i = 0; i < sizeof normal / sizeof normal[0]; ++i) {
        s_room = normal[i];
        assert(!ex_rewards_bonus_active());
    }
    s_room = 308;
    assert(ex_rewards_bonus_active());
    s_room = 413;
    assert(ex_rewards_bonus_active());
    s_room = 59;
    g_AyaSaveState.new_game_count = 1;
    assert(ex_rewards_bonus_active());
    s_ex_enabled = 0;
    assert(!ex_rewards_bonus_active());
    s_ex_enabled = 1;
    s_ex_rewards = 0;
    assert(!ex_rewards_bonus_active());
    return 0;
}
