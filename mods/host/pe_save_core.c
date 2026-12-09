/* Host-neutral mod save container ("PEMC" format 1) and record lifecycle (pe_save_core.h).
 * Zero engine headers, zero host globals, zero dynamic allocation. */
#include <string.h>

#include "pe_mod_api.h"
#include "pe_save_core.h"

typedef struct {
    unsigned api, writer;
    int damaged;
    unsigned lost;
} CoreParseInfo;

uint32_t pe_save_core_fnv(const char *name) {
    uint32_t h = 0x811C9DC5u;
    for (; name && *name; ++name) h = (h ^ (uint8_t)*name) * 0x01000193u;
    return h;
}

static uint32_t crc32_add(uint32_t crc, const uint8_t *p, unsigned n) {
    unsigned i, bit;
    for (i = 0; i < n; ++i) {
        crc ^= p[i];
        for (bit = 0; bit < 8; ++bit) crc = crc & 1u ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
    }
    return crc;
}

uint32_t pe_save_core_crc32(const uint8_t *bytes, unsigned size) {
    return ~crc32_add(0xFFFFFFFFu, bytes, size);
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFFu); put16(p + 2, v >> 16); }

static uint32_t record_crc(const uint8_t *header, const uint8_t *bytes, unsigned size) {
    return ~crc32_add(crc32_add(0xFFFFFFFFu, header, 8), bytes, size);
}

static int parse_buffer(const uint8_t *buf, unsigned size, PeSaveCoreEntry *out, CoreParseInfo *info) {
    unsigned total, at, rsize, i;
    uint32_t crc, calc;
    int n = 0, whole;
    uint8_t zero4[4] = {0, 0, 0, 0};

    memset(info, 0, sizeof *info);
    if (!buf || size < 4 || memcmp(buf, PE_SAVE_CORE_MAGIC, 4) != 0) return 0;
    if (size < PE_SAVE_CORE_HEADER_SIZE) return -1;
    if (buf[4] > PE_SAVE_CORE_FORMAT || (buf[4] == PE_SAVE_CORE_FORMAT && buf[5] != 0)) return -2;
    total = get16(buf + 6);
    if (buf[4] != PE_SAVE_CORE_FORMAT || total < PE_SAVE_CORE_HEADER_SIZE || total > size) return -1;

    crc = get32(buf + 8);
    calc = crc32_add(0xFFFFFFFFu, buf, 8);
    calc = crc32_add(calc, zero4, 4);
    calc = ~crc32_add(calc, buf + 12, total - 12);
    whole = calc == crc;

    info->api = get16(buf + 16);
    info->writer = get16(buf + 18);

    for (at = PE_SAVE_CORE_HEADER_SIZE; at < total;) {
        const uint8_t *h = buf + at;
        if (total - at < PE_SAVE_CORE_RECORD_HEADER_SIZE ||
            (rsize = get16(h + 6)) > total - at - PE_SAVE_CORE_RECORD_HEADER_SIZE) {
            ++info->lost;
            break;
        }
        at += PE_SAVE_CORE_RECORD_HEADER_SIZE + rsize;
        for (i = 0; i < (unsigned)n && out[i].id != get32(h); ++i) {}
        if ((unsigned)n == PE_SAVE_CORE_MAX_ENTRIES || i < (unsigned)n ||
            record_crc(h, h + PE_SAVE_CORE_RECORD_HEADER_SIZE, rsize) != get32(h + 8)) {
            ++info->lost;
            continue;
        }
        out[n].id = get32(h);
        out[n].version = get16(h + 4);
        out[n].size = (uint16_t)rsize;
        out[n].bytes = h + PE_SAVE_CORE_RECORD_HEADER_SIZE;
        ++n;
    }
    if (whole && info->lost) return -1;
    info->damaged = !whole;
    return n;
}

static PeSaveCoreSource classify_source(const uint8_t *buf, unsigned size, int parsed, const CoreParseInfo *info) {
    unsigned i;
    if (parsed == -2) return PE_SAVE_CORE_SOURCE_NEWER;
    if (parsed < 0) return PE_SAVE_CORE_SOURCE_CORRUPT;
    if (buf && size >= 4 && memcmp(buf, PE_SAVE_CORE_MAGIC, 4) == 0)
        return info->damaged ? PE_SAVE_CORE_SOURCE_RECOVERED : PE_SAVE_CORE_SOURCE_SUPPORTED;
    for (i = 0; buf && i < size; ++i)
        if (buf[i]) return PE_SAVE_CORE_SOURCE_OPAQUE;
    return PE_SAVE_CORE_SOURCE_EMPTY;
}

static const PeSaveCoreEntry *find_carried(const PeSaveCore *core, uint32_t id) {
    unsigned i;
    for (i = 0; i < core->carried_count; ++i)
        if (core->carried[i].id == id) return &core->carried[i];
    return NULL;
}

static void reset_record(const PeSaveCoreRecord *r) {
    if (r->reset) r->reset(r->data);
    else memset(r->data, 0, r->size);
}

static void carry_buffer(PeSaveCore *core, const uint8_t *buf, unsigned size, int loading) {
    CoreParseInfo info;
    int n;
    unsigned copy_len = size < core->capacity ? size : core->capacity;

    memset(core->carried_buf, 0, sizeof core->carried_buf);
    if (buf && copy_len) memcpy(core->carried_buf, buf, copy_len);
    core->carried_buf_len = copy_len;

    n = parse_buffer(core->carried_buf, copy_len, core->carried, &info);
    core->carried_count = n < 0 ? 0u : (unsigned)n;
    core->foreign = n == -2;
    core->info_api = info.api;
    core->info_writer = info.writer;
    core->info_damaged = info.damaged;
    core->info_lost = info.lost;
    core->carried_source = classify_source(core->carried_buf, copy_len, n, &info);
    if (loading) core->loaded_source = core->carried_source;
}

static void load_one(PeSaveCore *core, unsigned i) {
    const PeSaveCoreRecord *r = core->reg[i].record;
    const PeSaveCoreEntry *e = find_carried(core, core->reg[i].id);

    core->reg[i].kept = 0;
    core->reg[i].load = PE_SAVE_CORE_RECORD_MISSING;
    if (!e) {
        if (core->foreign ||
            core->loaded_source == PE_SAVE_CORE_SOURCE_CORRUPT ||
            core->loaded_source == PE_SAVE_CORE_SOURCE_RECOVERED ||
            core->loaded_source == PE_SAVE_CORE_SOURCE_OPAQUE)
            core->reg[i].load = PE_SAVE_CORE_RECORD_UNAVAILABLE;
        reset_record(r);
        return;
    }
    if (e->version == r->version && e->size == r->size) {
        memcpy(r->data, e->bytes, r->size);
        if (r->check && r->check(r->data) != 0) {
            core->reg[i].load = PE_SAVE_CORE_RECORD_REJECTED;
            core->reg[i].kept = 1;
            reset_record(r);
        } else {
            core->reg[i].load = PE_SAVE_CORE_RECORD_LOADED;
        }
    } else if (e->version < r->version && r->upgrade) {
        if (r->upgrade(r->data, e->bytes, e->size, e->version) != 0 ||
            (r->check && r->check(r->data) != 0)) {
            core->reg[i].load = PE_SAVE_CORE_RECORD_REJECTED;
            core->reg[i].kept = 1;
            reset_record(r);
        } else {
            core->reg[i].load = PE_SAVE_CORE_RECORD_UPGRADED;
        }
    } else if (e->version > r->version) {
        core->reg[i].load = PE_SAVE_CORE_RECORD_NEWER;
        core->reg[i].kept = 1;
        reset_record(r);
    } else {
        core->reg[i].load = PE_SAVE_CORE_RECORD_REJECTED;
        core->reg[i].kept = 1;
        reset_record(r);
    }
}

int pe_save_core_init(PeSaveCore *core, unsigned capacity) {
    if (!core || capacity < PE_SAVE_CORE_HEADER_SIZE || capacity > PE_SAVE_CORE_MAX_BYTES) return -1;
    memset(core, 0, sizeof *core);
    core->capacity = capacity;
    core->reg_bytes = PE_SAVE_CORE_HEADER_SIZE;
    return 0;
}

int pe_save_core_register(PeSaveCore *core, const PeSaveCoreRecord *record, const char *mod_id) {
    uint32_t id;
    unsigned i;
    if (!core || !record || !record->name || !*record->name || !record->data || !record->size) return -1;
    if (record->version < 1u || record->version > 0xFFFFu) return -1;
    if (core->capacity < PE_SAVE_CORE_HEADER_SIZE + PE_SAVE_CORE_RECORD_HEADER_SIZE ||
        record->size > core->capacity - PE_SAVE_CORE_HEADER_SIZE - PE_SAVE_CORE_RECORD_HEADER_SIZE)
        return -1;
    id = pe_save_core_fnv(record->name);
    for (i = 0; i < core->reg_count; ++i)
        if (core->reg[i].id == id) return -1;
    if (core->reg_count >= PE_SAVE_CORE_MAX_RECORDS ||
        core->reg_bytes + PE_SAVE_CORE_RECORD_HEADER_SIZE + record->size > core->capacity)
        return -1;
    core->reg[core->reg_count].record = record;
    core->reg[core->reg_count].mod_id = mod_id;
    core->reg[core->reg_count].id = id;
    core->reg[core->reg_count].kept = 0;
    core->reg[core->reg_count].load = PE_SAVE_CORE_RECORD_NOT_READ;
    core->reg_count++;
    core->reg_bytes += PE_SAVE_CORE_RECORD_HEADER_SIZE + record->size;
    return 0;
}

void pe_save_core_new_game(PeSaveCore *core) {
    unsigned i;
    if (!core) return;
    memset(core->carried_buf, 0, sizeof core->carried_buf);
    core->carried_buf_len = 0;
    core->carried_count = 0;
    core->foreign = 0;
    core->info_api = core->info_writer = core->info_lost = 0;
    core->info_damaged = 0;
    core->loaded_source = core->carried_source = PE_SAVE_CORE_SOURCE_NEW_GAME;
    for (i = 0; i < core->reg_count; ++i) {
        core->reg[i].kept = 0;
        core->reg[i].load = PE_SAVE_CORE_RECORD_NOT_READ;
        if (pe_mod_active(core->reg[i].mod_id)) reset_record(core->reg[i].record);
    }
}

const char *pe_save_core_wants_alone(PeSaveCore *core, const uint8_t *buf, unsigned size) {
    unsigned i;
    if (!core) return NULL;
    carry_buffer(core, buf, size, 1);
    for (i = 0; i < core->reg_count; ++i) {
        if (core->reg[i].record->wants_alone && pe_mod_active(core->reg[i].mod_id)) {
            load_one(core, i);
            if (core->reg[i].record->wants_alone(core->reg[i].record->data))
                return core->reg[i].mod_id;
        }
    }
    return NULL;
}

void pe_save_core_read(PeSaveCore *core, const uint8_t *buf, unsigned size) {
    unsigned i;
    if (!core) return;
    carry_buffer(core, buf, size, 1);
    for (i = 0; i < core->reg_count; ++i) {
        core->reg[i].load = PE_SAVE_CORE_RECORD_NOT_READ;
        if (pe_mod_active(core->reg[i].mod_id)) load_one(core, i);
    }
}

int pe_save_core_write(PeSaveCore *core, uint8_t *out, unsigned size, unsigned *written) {
    PeSaveCoreEntry entries[PE_SAVE_CORE_MAX_ENTRIES];
    uint8_t staged[PE_SAVE_CORE_MAX_BYTES];
    unsigned count = 0, total = PE_SAVE_CORE_HEADER_SIZE, i, j, at, limit;

    if (!core || !out || size < PE_SAVE_CORE_HEADER_SIZE) return -1;
    limit = size < core->capacity ? size : core->capacity;

    if (core->foreign) {
        unsigned copy_len = core->carried_buf_len < size ? core->carried_buf_len : size;
        memset(out, 0, size);
        if (copy_len) memcpy(out, core->carried_buf, copy_len);
        if (written) *written = copy_len;
        return 0;
    }

    for (i = 0; i < core->reg_count; ++i) {
        const PeSaveCoreRecord *r = core->reg[i].record;
        if (core->reg[i].kept || !pe_mod_active(core->reg[i].mod_id)) continue;
        if (count >= PE_SAVE_CORE_MAX_ENTRIES ||
            total + PE_SAVE_CORE_RECORD_HEADER_SIZE + r->size > limit)
            return -2;
        entries[count++] = (PeSaveCoreEntry){core->reg[i].id, (uint16_t)r->version,
                                             (uint16_t)r->size, (const uint8_t *)r->data};
        total += PE_SAVE_CORE_RECORD_HEADER_SIZE + r->size;
    }

    for (i = 0; i < core->carried_count; ++i) {
        int replaced = 0;
        for (j = 0; j < count; ++j)
            if (entries[j].id == core->carried[i].id) { replaced = 1; break; }
        if (replaced) continue;
        if (count >= PE_SAVE_CORE_MAX_ENTRIES ||
            total + PE_SAVE_CORE_RECORD_HEADER_SIZE + core->carried[i].size > limit)
            return -2;
        entries[count++] = core->carried[i];
        total += PE_SAVE_CORE_RECORD_HEADER_SIZE + core->carried[i].size;
    }

    if (count == 0) {
        unsigned copy_len = core->carried_buf_len < size ? core->carried_buf_len : size;
        memset(out, 0, size);
        if (copy_len) memcpy(out, core->carried_buf, copy_len);
        if (written) *written = copy_len;
        return 0;
    }

    /* Sort entries by record ID ascending. */
    for (i = 1; i < count; ++i)
        for (j = i; j > 0 && entries[j - 1].id > entries[j].id; --j) {
            PeSaveCoreEntry t = entries[j];
            entries[j] = entries[j - 1];
            entries[j - 1] = t;
        }

    memset(staged, 0, limit);
    memcpy(staged, PE_SAVE_CORE_MAGIC, 4);
    staged[4] = (uint8_t)PE_SAVE_CORE_FORMAT;
    staged[5] = 0;
    put16(staged + 6, total);
    put32(staged + 12, 0u);
    put16(staged + 16, PE_MOD_API_VERSION);
    put16(staged + 18, PE_SAVE_CORE_WRITER);

    for (i = 0, at = PE_SAVE_CORE_HEADER_SIZE; i < count; ++i) {
        put32(staged + at, entries[i].id);
        put16(staged + at + 4, entries[i].version);
        put16(staged + at + 6, entries[i].size);
        memcpy(staged + at + PE_SAVE_CORE_RECORD_HEADER_SIZE, entries[i].bytes, entries[i].size);
        put32(staged + at + 8, record_crc(staged + at, entries[i].bytes, entries[i].size));
        at += PE_SAVE_CORE_RECORD_HEADER_SIZE + entries[i].size;
    }
    put32(staged + 8, pe_save_core_crc32(staged, total));

    memset(out, 0, size);
    memcpy(out, staged, total);
    carry_buffer(core, staged, total, 0);
    if (written) *written = total;
    return 0;
}

int pe_save_core_peek(const uint8_t *buf, unsigned size, const char *name,
                      unsigned *version, void *out, unsigned out_capacity, unsigned *out_size) {
    PeSaveCoreEntry entries[PE_SAVE_CORE_MAX_ENTRIES];
    CoreParseInfo info;
    uint32_t id;
    int n, i;

    if (!buf || !name || !*name || !out) return -1;
    n = parse_buffer(buf, size, entries, &info);
    if (n < 0) return -1;
    id = pe_save_core_fnv(name);
    for (i = 0; i < n; ++i)
        if (entries[i].id == id) {
            if (entries[i].size > out_capacity) return -1;
            memcpy(out, entries[i].bytes, entries[i].size);
            if (version) *version = entries[i].version;
            if (out_size) *out_size = entries[i].size;
            return 1;
        }
    return info.damaged ? -1 : 0;
}

int pe_save_core_owner_available(const PeSaveCore *core, const char *mod_id) {
    unsigned i;
    if (!core || !mod_id) return 1;
    for (i = 0; i < core->reg_count; ++i)
        if (core->reg[i].mod_id && strcmp(core->reg[i].mod_id, mod_id) == 0 && core->reg[i].kept)
            return 0;
    return 1;
}

int pe_save_core_status(const PeSaveCore *core, PeSaveCoreStatus *out) {
    if (!core || !out) return -1;
    out->loaded_source = core->loaded_source;
    out->carried_source = core->carried_source;
    out->api = core->info_api;
    out->writer = core->info_writer;
    out->carried_count = core->carried_count;
    out->lost_count = core->info_lost;
    out->capacity = core->capacity;
    return 0;
}

PeSaveCoreRecordLoad pe_save_core_record_load(const PeSaveCore *core, const char *name) {
    unsigned i;
    uint32_t id;
    if (!core || !name || !*name) return PE_SAVE_CORE_RECORD_NOT_READ;
    id = pe_save_core_fnv(name);
    for (i = 0; i < core->reg_count; ++i)
        if (core->reg[i].id == id && strcmp(core->reg[i].record->name, name) == 0)
            return core->reg[i].load;
    return PE_SAVE_CORE_RECORD_NOT_READ;
}
