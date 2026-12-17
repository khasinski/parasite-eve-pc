/* Memory the scripted run keeps, room by room. See pe_re_route_heap.h. */
#include "pe_re_route_heap.h"

#include <string.h>
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
#include <malloc.h>
#define PE_RE_HEAP_MALLINFO 1
#endif

/* Growth worth naming: less than this over a whole run is noise (a cache settling, a log line) */
#define PE_RE_HEAP_NOTE (64u * 1024u)

typedef struct {
    size_t first, last;       /* in use at the first and the latest entry */
    unsigned visits, rises;   /* entries; entries with more in use than the one before */
} HeapRoom;

static HeapRoom s_room[PE_RE_HEAP_ROOMS];
static size_t s_before;
static int s_last = -1;

size_t pe_re_heap_in_use(void) {
#ifdef PE_RE_HEAP_MALLINFO
    const struct mallinfo2 m = mallinfo2();
    return m.uordblks + m.hblkhd;          /* small blocks handed out, plus the ones given their own mapping */
#else
    return 0;
#endif
}

void pe_re_heap_begin(size_t before) {
    memset(s_room, 0, sizeof s_room);
    s_before = before, s_last = -1;
}

void pe_re_heap_enter(int key, size_t bytes) {
    if (key < 0 || key >= PE_RE_HEAP_ROOMS) return;
    HeapRoom *r = &s_room[key];
    if (!r->visits) r->first = bytes;
    else if (bytes > r->last) r->rises++;
    r->last = bytes, r->visits++;
}

void pe_re_heap_frame(int key) {
    if (key == s_last) return;
    s_last = key;
    const size_t now = pe_re_heap_in_use();
    if (now) pe_re_heap_enter(key, now);
}

int pe_re_heap_growing(size_t at_least, int *rooms, size_t *grew, int max) {
    int n = 0;
    for (int k = 0; k < PE_RE_HEAP_ROOMS; k++) {
        const HeapRoom *r = &s_room[k];
        if (r->visits < 3 || r->rises + 1 != r->visits || r->last - r->first < at_least) continue;
        const size_t g = r->last - r->first;
        int at;                             /* sorted in, the most first; the least falls off */
        if (n < max) at = n++;
        else if (grew[max - 1] >= g) continue;
        else at = max - 1;
        while (at > 0 && grew[at - 1] < g) rooms[at] = rooms[at - 1], grew[at] = grew[at - 1], at--;
        rooms[at] = k, grew[at] = g;
    }
    return n;
}

int pe_re_heap_report(FILE *out, size_t after, const char *(*room_name)(int key, char *out, size_t n)) {
    if (!s_before || !after) {
        fprintf(out, "memory: not measured (this C library doesn't say how much is in use)\n");
        return 0;
    }
    int rooms[8], suspect = 0;
    size_t grew[8];
    const int n = pe_re_heap_growing(PE_RE_HEAP_NOTE, rooms, grew, 8);
    if (!n) fprintf(out, "memory: no room kept more each time it was played\n");
    for (int i = 0; i < n; i++) {
        char name[16];
        fprintf(out, "memory: %s kept more on each of its %u visits, %zu KB in all\n",
                room_name(rooms[i], name, sizeof name), s_room[rooms[i]].visits, grew[i] / 1024);
        suspect = 1;
    }
    const long long left = (long long)after - (long long)s_before;
    if (left >= (long long)PE_RE_HEAP_NOTE) {
        fprintf(out, "memory: %lld KB still in use after the session ended\n", left / 1024);
        suspect = 1;
    } else {
        fprintf(out, "memory: nothing kept after the session ended\n");
    }
    return suspect;
}

int pe_re_heap_self_check(void) {
    pe_re_heap_begin(1);
    /* room 1 grows on every entry; room 2 goes up and down; room 3 grows but is entered only twice;
     * room 4 grows on every entry, by less than the bar; room 5 grows most */
    const size_t one[] = {100000, 200000, 300000}, two[] = {100000, 300000, 200000, 400000};
    for (int i = 0; i < 3; i++) pe_re_heap_enter(1, one[i]);
    for (int i = 0; i < 4; i++) pe_re_heap_enter(2, two[i]);
    pe_re_heap_enter(3, 100000), pe_re_heap_enter(3, 900000);
    for (int i = 0; i < 4; i++) pe_re_heap_enter(4, 100000 + (size_t)i * 1000);
    for (int i = 0; i < 3; i++) pe_re_heap_enter(5, 100000 + (size_t)i * 500000);
    int rooms[2];
    size_t grew[2];
    const int n = pe_re_heap_growing(PE_RE_HEAP_NOTE, rooms, grew, 2);
    const int ok = n == 2 && rooms[0] == 5 && grew[0] == 1000000 && rooms[1] == 1 && grew[1] == 200000;
    int one_room[1];
    size_t one_grew[1];
    const int ok1 = pe_re_heap_growing(PE_RE_HEAP_NOTE, one_room, one_grew, 1) == 1 && one_room[0] == 5;
    pe_re_heap_begin(0);
    return ok && ok1 ? 0 : 1;
}
