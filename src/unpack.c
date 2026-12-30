// Unpacks zip and gzip without external libraries
// Copyright (c) 2026 Giuseppe Papa
#include "core.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define MAXOUT (8u << 20)

typedef struct { const uint8_t *in; size_t n, p; uint32_t bits; int cnt; uint8_t *out; size_t on, cap; int bad; } Inf;
typedef struct { uint16_t count[16], sym[288]; } Huff;

static int bits(Inf *s, int k) {
    while (s->cnt < k) {
        if (s->p >= s->n) { s->bad = 1; return 0; }
        s->bits |= (uint32_t)s->in[s->p++] << s->cnt; s->cnt += 8;
    }
    int v = s->bits & ((1u << k) - 1);
    s->bits >>= k; s->cnt -= k;
    return v;
}

static int build(Huff *h, const uint8_t *len, int n) {
    uint16_t off[16]; int left = 1;
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    for (int i = 1; i < 16; i++) { left = left * 2 - h->count[i]; if (left < 0) return 0; }
    off[1] = 0;
    for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->count[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (uint16_t)i;
    return 1;
}

static int decode(Inf *s, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= bits(s, 1);
        if (s->bad) return -1;
        int c = h->count[l];
        if (code - c < first) return h->sym[index + code - first];
        index += c; first = (first + c) << 1; code <<= 1;
    }
    s->bad = 1;
    return -1;
}

static void put(Inf *s, uint8_t b) { if (s->on < s->cap) s->out[s->on++] = b; else s->bad = 1; }

static int inflate_raw(Inf *s) {
    static const uint16_t lb[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t  le[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t db[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t  de[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const uint8_t  ord[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    int last;
    do {
        last = bits(s, 1);
        int type = bits(s, 2);
        if (s->bad || type == 3) return 0;
        if (type == 0) {
            s->bits = 0; s->cnt = 0;
            if (s->p + 4 > s->n) return 0;
            unsigned l = s->in[s->p] | s->in[s->p + 1] << 8, c = s->in[s->p + 2] | s->in[s->p + 3] << 8;
            s->p += 4;
            if (l != (~c & 0xffff) || s->p + l > s->n) return 0;
            while (l--) put(s, s->in[s->p++]);
        } else {
            Huff L, D; uint8_t len[320] = {0};
            if (type == 1) {
                for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                build(&L, len, 288);
                memset(len, 5, 30); build(&D, len, 30);
            } else {
                int nl = bits(s, 5) + 257, nd = bits(s, 5) + 1, nc = bits(s, 4) + 4;
                if (s->bad || nl > 286 || nd > 30) return 0;
                for (int i = 0; i < nc; i++) len[ord[i]] = (uint8_t)bits(s, 3);
                if (s->bad || !build(&L, len, 19)) return 0;
                memset(len, 0, sizeof len);
                for (int i = 0; i < nl + nd;) {
                    int c = decode(s, &L), rep, v = 0;
                    if (c < 0) return 0;
                    if (c < 16) { len[i++] = (uint8_t)c; continue; }
                    if (c == 16) { if (!i) return 0; v = len[i - 1]; rep = 3 + bits(s, 2); }
                    else rep = c == 17 ? 3 + bits(s, 3) : 11 + bits(s, 7);
                    if (s->bad || i + rep > nl + nd) return 0;
                    while (rep--) len[i++] = (uint8_t)v;
                }
                if (!build(&D, len + nl, nd) || !build(&L, len, nl)) return 0;
            }
            for (;;) {
                int c = decode(s, &L);
                if (c < 0) return 0;
                if (c < 256) put(s, (uint8_t)c);
                else if (c == 256) break;
                else {
                    if ((c -= 257) > 28) return 0;
                    int l = lb[c] + bits(s, le[c]), d = decode(s, &D);
                    if (d < 0 || d > 29) return 0;
                    size_t dist = db[d] + (size_t)bits(s, de[d]);
                    if (s->bad || dist > s->on) return 0;
                    while (l--) put(s, s->out[s->on - dist]);
                }
                if (s->bad) return 0;
            }
        }
    } while (!last && !s->bad);
    return !s->bad;
}

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320 & -(c & 1)); }
    return ~c;
}
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

static int image_ext(const char *name, size_t n, wchar_t ext[16]) {
    static const char *ok[] = { ".dsk", ".mgt", ".sad", ".img", ".edsk" };
    for (int i = 0; i < 5; i++) {
        size_t l = strlen(ok[i]);
        if (n > l && !_strnicmp(name + n - l, ok[i], l)) { fmt(ext, 16, L"%hs", ok[i]); return 1; }
    }
    return 0;
}

static uint8_t *unzip(const uint8_t *b, size_t n, wchar_t ext[16], size_t *out) {
    static const wchar_t broken[] = L"The zip file is damaged.";
    size_t e = n >= 22 ? n - 22 : 0;
    while (e && rd32(b + e) != 0x06054b50) e--;
    if (n < 22 || rd32(b + e) != 0x06054b50) { fail(broken); return NULL; }
    unsigned count = rd16(b + e + 10); size_t p = rd32(b + e + 16), found = 0; int good = 0;
    wchar_t list[1024] = L"";
    for (unsigned i = 0; i < count; i++) {
        if (p + 46 > n || rd32(b + p) != 0x02014b50) { fail(broken); return NULL; }
        size_t nl = rd16(b + p + 28), next = p + 46 + nl + rd16(b + p + 30) + rd16(b + p + 32);
        if (next > n) { fail(broken); return NULL; }
        const char *name = (const char *)b + p + 46; wchar_t x[16];
        if (rd32(b + p + 24) && !(nl >= 9 && !memcmp(name, "__MACOSX/", 9)) && image_ext(name, nl, x)) {
            char s[128]; size_t from = nl; while (from && name[from - 1] != '/') from--;
            snprintf(s, sizeof s, "%.*s", (int)(nl - from), name + from);
            size_t u = wcslen(list); fmt(list + u, 1024 - u, L"\n%ls", wide(s));
            if (!good++) { found = p; wcscpy(ext, x); }
        }
        p = next;
    }
    if (!good) { fail(L"There is no SAM disk (.dsk, .mgt, .sad or .img) in the zip file."); return NULL; }
    if (good > 1) { fail(L"The zip file contains more than one disk: extract them and choose one.%ls", list); return NULL; }
    p = found;
    unsigned flags = rd16(b + p + 8), method = rd16(b + p + 10);
    size_t csize = rd32(b + p + 20), size = rd32(b + p + 24), at = rd32(b + p + 42); uint32_t crc = rd32(b + p + 16);
    if (size > MAXOUT) { fail(L"The file is too large to be a floppy disk."); return NULL; }
    if (flags & 1) { fail(L"The zip file is password protected: extract the disk first."); return NULL; }
    if (method != 0 && method != 8) { fail(L"Unsupported zip compression method: extract the disk first."); return NULL; }
    if (at + 30 > n || rd32(b + at) != 0x04034b50) { fail(broken); return NULL; }
    at += 30 + rd16(b + at + 26) + rd16(b + at + 28);
    if (at > n || csize > n - at) { fail(broken); return NULL; }
    Inf s = { .in = b + at, .n = csize, .out = malloc(size), .cap = size };
    int ok = s.out != NULL;
    if (ok && method == 8) ok = inflate_raw(&s);
    else if (ok && (ok = csize == size)) { memcpy(s.out, b + at, size); s.on = size; }
    if (!ok || s.on != size || crc32(s.out, size) != crc) { free(s.out); fail(broken); return NULL; }
    *out = size;
    return s.out;
}

static uint8_t *gunzip(const uint8_t *b, size_t n, size_t *out) {
    size_t p = 10; int f = n > 18 ? b[3] : 0xff;
    if (f & 0xe0 || b[2] != 8) goto bad;
    if (f & 4) { p += 2 + (p + 2 <= n ? rd16(b + p) : n); }
    if (f & 8) { while (p < n && b[p]) p++; p++; }
    if (f & 16) { while (p < n && b[p]) p++; p++; }
    if (f & 2) p += 2;
    if (p + 8 >= n) goto bad;
    Inf s = { .in = b + p, .n = n - p, .out = malloc(MAXOUT), .cap = MAXOUT };
    if (!s.out || !inflate_raw(&s) || s.p + 8 > s.n || rd32(s.in + s.p) != crc32(s.out, s.on)) { free(s.out); goto bad; }
    *out = s.on;
    return s.out;
bad:
    fail(L"The compressed file (gzip) is damaged.");
    return NULL;
}

uint8_t *unpack_image(const uint8_t *raw, size_t n, wchar_t ext[16], size_t *out) {
    if (n > 4 && raw[0] == 'P' && raw[1] == 'K') return unzip(raw, n, ext, out);
    if (!_wcsicmp(ext, L".zip")) { fail(L"This is not a real zip file."); return NULL; }
    if (n > 4 && raw[0] == 0x1f && raw[1] == 0x8b) return gunzip(raw, n, out);
    uint8_t *c = malloc(n ? n : 1);
    if (!c) { fail(L"Out of memory."); return NULL; }
    memcpy(c, raw, n); *out = n;
    return c;
}
