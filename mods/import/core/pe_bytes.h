/* Reading game data safely: numbers stored little-endian (as the PlayStation stores them) at any byte,
 * and records laid over a game's bytes. Game-neutral, with no allocation; any game, reader or host
 * can use it.
 *
 * Game files and scripts put 16- and 32-bit numbers at odd addresses (an RE2 script command starts
 * wherever the one before it ended). In C a cast such as *(uint16_t *)(p + 3) is then undefined: on
 * x86 it happens to work, but other CPUs can fault or read the wrong bytes, and the compiler may
 * assume the address is even. So:
 *   - read a number with pe_le16 / pe_le16s / pe_le32 / pe_le32s (pe_be16 / pe_be32 for big-endian
 *     data), and write one with pe_put_le16 / pe_put_le32; they go byte by byte, so any address is
 *     fine and the result doesn't depend on the CPU;
 *   - where a size is known, PeBytes and pe_bytes_* also check that the bytes are there, giving 0
 *     past the end instead of reading past it;
 *   - a struct laid over game bytes (a script record, a file header) is declared between
 *     PE_BYTES_VIEW_BEGIN and PE_BYTES_VIEW_END, which makes it byte-aligned, so the compiler reads
 *     its fields byte-safely; PE_BYTES_VIEW_CHECK(Type, size) then proves it at compile time.
 * The portability check (mods/cmake/CheckRawReads.cmake) refuses a raw cast like the one above in
 * shared code, so new code comes here. */
#ifndef PE_BYTES_H
#define PE_BYTES_H

#include <stddef.h>
#include <stdint.h>

/* Little-endian, at any address */
static inline uint32_t pe_le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static inline int16_t pe_le16s(const uint8_t *p) { return (int16_t)(uint16_t)pe_le16(p); }
static inline uint32_t pe_le32(const uint8_t *p) { return pe_le16(p) | pe_le16(p + 2) << 16; }
static inline int32_t pe_le32s(const uint8_t *p) { return (int32_t)pe_le32(p); }
static inline void pe_put_le16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static inline void pe_put_le32(uint8_t *p, uint32_t v) { pe_put_le16(p, v), pe_put_le16(p + 2, v >> 16); }

/* Big-endian, at any address (some formats' headers) */
static inline uint32_t pe_be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | (uint32_t)p[1]; }
static inline uint32_t pe_be32(const uint8_t *p) { return pe_be16(p) << 16 | pe_be16(p + 2); }

/* n bytes at p: a file, a script, a table. Reads past the end give 0 and read nothing. */
typedef struct {
    const uint8_t *p;
    size_t n;
} PeBytes;

static inline PeBytes pe_bytes(const void *p, size_t n) { PeBytes b = {(const uint8_t *)p, p ? n : 0}; return b; }
/* Whether len bytes at `at` are inside (without overflowing) */
static inline int pe_bytes_has(PeBytes b, size_t at, size_t len) { return at <= b.n && len <= b.n - at; }
static inline uint32_t pe_bytes_u8(PeBytes b, size_t at) { return pe_bytes_has(b, at, 1) ? b.p[at] : 0; }
static inline uint32_t pe_bytes_le16(PeBytes b, size_t at) { return pe_bytes_has(b, at, 2) ? pe_le16(b.p + at) : 0; }
static inline int16_t pe_bytes_le16s(PeBytes b, size_t at) { return pe_bytes_has(b, at, 2) ? pe_le16s(b.p + at) : 0; }
static inline uint32_t pe_bytes_le32(PeBytes b, size_t at) { return pe_bytes_has(b, at, 4) ? pe_le32(b.p + at) : 0; }
/* The bytes from `at` on (none when past the end) */
static inline PeBytes pe_bytes_from(PeBytes b, size_t at) {
    PeBytes r = {b.p + (at <= b.n ? at : b.n), at <= b.n ? b.n - at : 0};
    return r;
}

/* Records laid over game bytes: declared between these, they are byte-aligned (no padding, any
 * address), so reading a field is byte-safe. Only for views of game data: a struct the program keeps
 * in its own memory stays as it is. */
#if defined(_MSC_VER)
#define PE_BYTES_VIEW_BEGIN __pragma(pack(push, 1))
#define PE_BYTES_VIEW_END __pragma(pack(pop))
#else
#define PE_BYTES_VIEW_BEGIN _Pragma("pack(push, 1)")
#define PE_BYTES_VIEW_END _Pragma("pack(pop)")
#endif
/* Type is a view of exactly `size` bytes, readable at any address */
#define PE_BYTES_VIEW_CHECK(Type, size) \
    _Static_assert(_Alignof(Type) == 1 && sizeof(Type) == (size), #Type " must be a byte-aligned view of " #size " bytes")

#endif
