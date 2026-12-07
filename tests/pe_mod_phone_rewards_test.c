#include <assert.h>
#include "../mods/pe_phone/pe_phone_service.c"

static PeRegResult enable_result;
static int rewards;
void pe_mod_log(const char *id, const char *fmt, ...) { (void)id; (void)fmt; }
PeRegResult pe_extension_enable(const PeExtensionSection *section) { (void)section; return enable_result; }
void pe_phone_record_played(PePhoneRecord *record, const PePhoneCall *call) { (void)record; (void)call; }
void pe_phone_pools_played(const PePhonePickSetup *setup, int pool, const PePhoneContext *context) {
    (void)setup; (void)pool; (void)context;
}
uint32_t pe_phone_key_hash32(const char *key) { (void)key; return 42; }
void pe_phone_actions_run(const char *actions) { (void)actions; ++rewards; }

int main(void) {
    PePhoneCall call = {0};
    int i;
    call.key = "reward";
    call.kind = PE_CALL_KIND_GAMEPLAY;
    call.does = "economy.junk 1";
    s_kept_registered = 1;
    enable_result = PE_REG_CAPACITY;
    pe_phone_kept_clear(&s_kept);
    pe_phone_calls_ended(&call, 1);
    assert(rewards == 0);

    enable_result = PE_REG_OK;
    pe_phone_calls_ended(&call, 0);
    assert(rewards == 0);
    pe_phone_calls_ended(&call, 1);
    assert(rewards == 1);
    pe_phone_calls_ended(&call, 1);
    assert(rewards == 1);

    pe_phone_kept_clear(&s_kept);
    for (i = 0; i < 48; ++i)
        assert(pe_phone_kept_put(&s_kept, PE_KEPT_ACTIONS, 1000 + i, 0, 0) >= 0);
    pe_phone_calls_ended(&call, 1);
    assert(rewards == 1);
    for (i = 0; i < 48; ++i)
        assert(pe_phone_kept_find(&s_kept, PE_KEPT_ACTIONS, 1000 + i) >= 0);
    return 0;
}
