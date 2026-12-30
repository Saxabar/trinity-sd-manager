// ============================================================================
//  Trinity SD Manager - logic
//  Copyright (c) 2026 Giuseppe Papa
//  Needs samdisk.exe (https://simonowen.com/samdisk/) in the same folder.
//
//  Safety rules (do not remove them):
//   - only USB/SD cards in BDOS format, up to 128 GB, can be chosen
//   - never the Windows or boot disk, nor a disk with volumes Windows can read
//   - only ONE record is ever written (never the whole card, never :0)
//   - the card is checked again right before every write
//   - the previous contents of the record are saved before overwriting
//   - after writing, the record is read back and compared
//   - "Trinity..." records are never touched
// ============================================================================
#include "core.h"
#include <winioctl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#define MAX_BYTES (128LL << 30)
#define MAX_IMAGE (8u << 20)

static void no_log(const wchar_t *t) { (void)t; }
static void plain_wait(HANDLE p, DWORD ms) { WaitForSingleObject(p, ms); }
static int never(const wchar_t *w) { (void)w; return 0; }
static void no_progress(long long d, long long t) { (void)d; (void)t; }

wchar_t g_err[4096], g_samdisk[PATHLEN];
void (*g_log)(const wchar_t *) = no_log;
void (*g_wait)(HANDLE, DWORD) = plain_wait;
void (*g_progress)(long long, long long) = no_progress;
int  (*g_ask_unsaved)(const wchar_t *) = never;
void (*g_disk_info)(int, DiskInfo *) = windows_disk_info;

// ------------------------------------------------------------------- helpers
static void vfmt(wchar_t *out, size_t n, const wchar_t *f, va_list a) {
    if (!n) return;
    _vsnwprintf(out, n, f, a);
    out[n - 1] = 0;
}
void fmt(wchar_t *out, size_t n, const wchar_t *f, ...) { va_list a; va_start(a, f); vfmt(out, n, f, a); va_end(a); }

int fail(const wchar_t *f, ...) {
    wchar_t t[4096]; va_list a;             // copy: g_err may be one of the arguments
    va_start(a, f); vfmt(t, 4096, f, a); va_end(a);
    wcscpy(g_err, t);
    return 0;
}

const wchar_t *wide(const char *s) {
    static wchar_t buf[8][2048]; static int k;
    wchar_t *b = buf[k = (k + 1) & 7];
    int n = MultiByteToWideChar(CP_ACP, 0, s, (int)strnlen(s, 2047), b, 2047);
    b[n] = 0;
    return b;
}

uint8_t *read_file(const wchar_t *path, size_t max, size_t *n) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz; DWORD got; uint8_t *b = NULL;
    if (h == INVALID_HANDLE_VALUE) { fail(L"Cannot open the file:\n%ls", path); return NULL; }
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart > (LONGLONG)max) fail(L"The file is too large to be a floppy disk.");
    else if (!(b = malloc((size_t)sz.QuadPart + 1))) fail(L"Out of memory.");
    else if (!ReadFile(h, b, (DWORD)sz.QuadPart, &got, NULL) || got != sz.QuadPart) { free(b); b = NULL; fail(L"Read error:\n%ls", path); }
    else { b[got] = 0; *n = got; }
    CloseHandle(h);
    return b;
}

int write_file(const wchar_t *path, const void *data, size_t n) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD done = 0;
    int ok = h != INVALID_HANDLE_VALUE && WriteFile(h, data, (DWORD)n, &done, NULL) && done == n;
    if (h != INVALID_HANDLE_VALUE) ok = CloseHandle(h) && ok;
    return ok ? 1 : fail(L"Cannot write the file:\n%ls", path);
}

static long long file_size(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a) || a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return -1;
    return (long long)a.nFileSizeHigh << 32 | a.nFileSizeLow;
}

static long long open_file_size(const wchar_t *path) {
    // Size of a file another program is still writing: the folder entry would be out of date
    LARGE_INTEGER n = { .QuadPart = 0 };
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) { if (!GetFileSizeEx(h, &n)) n.QuadPart = 0; CloseHandle(h); }
    return n.QuadPart;
}

int make_work_dir(wchar_t out[PATHLEN]) {
    wchar_t t[MAX_PATH + 1]; LARGE_INTEGER c;
    GetTempPathW(MAX_PATH, t); QueryPerformanceCounter(&c);
    for (int i = 0; i < 100; i++) {
        fmt(out, PATHLEN, L"%lstrinitygui_%08x%02x", t, (unsigned)(c.QuadPart ^ GetCurrentProcessId() << 12), i);
        if (CreateDirectoryW(out, NULL)) return 1;
    }
    return fail(L"Cannot create the working folder in:\n%ls", t);
}

void delete_work_dir(const wchar_t *dir) {
    // Only the folder created by make_work_dir, which has no subfolders
    if (!wcsstr(dir, L"\\trinitygui_")) return;
    wchar_t p[PATHLEN]; WIN32_FIND_DATAW f;
    fmt(p, PATHLEN, L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(p, &f);
    if (h != INVALID_HANDLE_VALUE) {
        do if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { fmt(p, PATHLEN, L"%ls\\%ls", dir, f.cFileName); DeleteFileW(p); }
        while (FindNextFileW(h, &f));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

// ---------------------------------------------------------------- running
static int add_arg(wchar_t *cmd, size_t n, const wchar_t *a) {
    if (wcspbrk(a, L"\"\r\n")) return fail(L"Character not allowed in the argument: %ls", a);
    if (!_wcsicmp(a, L"-f") || !_wcsicmp(a, L"--force")) return fail(L"Option --force is not allowed");
    size_t u = wcslen(cmd);
    fmt(cmd + u, n - u, !*a || wcspbrk(a, L" \t()&^;,") ? L" \"%ls\"" : L" %ls", a);
    return 1;
}

static char *clean_output(char *t) {
    // Drops ANSI colours, keeps the last state of progress lines and discards empty ones
    char *o = t, *p = t;
    while (*p) {
        if (*p == 27 && p[1] == '[') { p += 2; while (*p && !isalpha((unsigned char)*p)) p++; if (*p) p++; }
        else *o++ = *p++;
    }
    *o = 0; o = p = t;
    while (*p) {
        char *e = p + strcspn(p, "\n"), *next = *e ? e + 1 : e, *best = NULL, *best_end = NULL;
        for (char *s = p; s < e; ) {
            char *q = s; int text = 0;
            while (q < e && *q != '\r') { if (!isspace((unsigned char)*q)) text = 1; q++; }
            if (text) { best = s; best_end = q; }
            s = q + 1;
        }
        if (best) { size_t l = (size_t)(best_end - best); if (o != t) *o++ = '\n'; memmove(o, best, l); o += l; }
        p = next;
    }
    while (o > t && isspace((unsigned char)o[-1])) o--;
    *o = 0;
    return t;
}

static const wchar_t *watch_file;       // file whose growth measures the progress of a card backup
static long long watch_total;

char *samdisk(const wchar_t *dir, int timeout, const wchar_t *a, const wchar_t *b) {
    wchar_t cmd[4 * PATHLEN], out[PATHLEN], line[2 * PATHLEN];
    fmt(cmd, 4 * PATHLEN, L"\"%ls\"", g_samdisk);
    if (!add_arg(cmd, 4 * PATHLEN, a) || (b && !add_arg(cmd, 4 * PATHLEN, b))) return NULL;
    fmt(out, PATHLEN, L"%ls\\samdisk.out", dir);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    // Any question SAMdisk asks gets no answer: its input is empty
    HANDLE in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    HANDLE of = CreateFileW(out, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = of, .hStdError = of };
    PROCESS_INFORMATION pi;
    int ok = in != INVALID_HANDLE_VALUE && of != INVALID_HANDLE_VALUE
          && CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, dir, &si, &pi);
    DWORD why = GetLastError();
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (of != INVALID_HANDLE_VALUE) CloseHandle(of);
    if (!ok) { fail(L"Cannot start SAMdisk (error %lu):\n%ls", why, g_samdisk); return NULL; }
    CloseHandle(pi.hThread);
    ULONGLONG start = GetTickCount64(); int late = 0;
    while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        g_wait(pi.hProcess, 200);
        if (watch_file) g_progress(open_file_size(watch_file), watch_total);
        if (timeout && !late && GetTickCount64() - start > timeout * 1000ULL) { late = 1; TerminateProcess(pi.hProcess, 1); }
    }
    CloseHandle(pi.hProcess);
    fmt(line, 2 * PATHLEN, L"> samdisk %ls%ls%ls", a, b ? L" " : L"", b ? b : L"");
    g_log(line);
    if (late) { fail(L"SAMdisk is not responding (command: %ls %ls)", a, b ? b : L""); return NULL; }
    size_t n; char *t = (char *)read_file(out, 64u << 20, &n);
    return t ? clean_output(t) : NULL;
}

// ------------------------------------------------------------------- reading
static const char *next_line(const char *p) { p = strchr(p, '\n'); return p ? p + 1 : NULL; }
static const char *skip(const char *p) { while (*p == ' ' || *p == '\t') p++; return p; }

static void copy_trim(char *out, size_t n, const char *s, size_t l) {
    while (l && isspace((unsigned char)*s)) { s++; l--; }
    while (l && isspace((unsigned char)s[l - 1])) l--;
    if (l >= n) l = n - 1;
    memcpy(out, s, l); out[l] = 0;
}

int parse_cards(const char *text, Card *out, int max) {
    int n = 0; Card *c = NULL;
    for (const char *l = text; l; l = next_line(l)) {
        const char *p = skip(l); size_t len = strcspn(p, "\n"); char *e;
        if (isdigit((unsigned char)*p)) {
            long v = strtol(p, &e, 10);
            if (*e == ':' && strspn(e + 1, " \t\r") == len - (size_t)(e + 1 - p)) {
                if (n == max) break;
                c = out + n++; ZeroMemory(c, sizeof *c); c->number = (int)v;
                continue;
            }
        }
        if (!c) continue;
        if (!strncmp(p, "Name:", 5)) copy_trim(c->name, sizeof c->name, p + 5, len - 5);
        else if (!strncmp(p, "Capacity:", 9)) {
            long long b, s;
            if (sscanf(p + 9, " %lld bytes = %lld sectors", &b, &s) == 2) { c->bytes = b; c->sectors = s; }
        } else if (!strncmp(p, "Format:", 7)) {
            const char *q = skip(p + 7), *r = strchr(q, ')'); int k;
            if (!strncmp(q, "BDOS (", 6) && r && r < p + len && sscanf(r + 1, ", %d records", &k) == 1) {
                copy_trim(c->format, sizeof c->format, q, (size_t)(r + 1 - q)); c->records = k;
            }
        }
    }
    return n;
}

void free_names(Names *n) { free(n->v); n->v = NULL; n->n = 0; }
const char *name_of(const Names *n, int rec) { return rec > 0 && rec < n->n ? n->v[rec] : ""; }

int parse_names(const char *text, Names *n) {
    n->n = 0; n->v = NULL;
    for (const char *l = text; l; l = next_line(l)) {
        const char *p = skip(l); char *e;
        if (!isdigit((unsigned char)*p)) continue;
        long r = strtol(p, &e, 10);
        if (strncmp(e, " : ", 3) || r < 1 || r > 1000000) continue;
        if (r >= n->n) {
            int size = (int)r + 1024; void *v = realloc(n->v, (size_t)size * sizeof *n->v);
            if (!v) { free_names(n); return fail(L"Out of memory."); }
            n->v = v; memset(n->v + n->n, 0, (size_t)(size - n->n) * sizeof *n->v); n->n = size;
        }
        size_t len = strcspn(e + 3, "\n");
        while (len && isspace((unsigned char)e[2 + len])) len--;
        if (len > 31) len = 31;
        memset(n->v[r], 0, 32); memcpy(n->v[r], e + 3, len);
    }
    return 1;
}

static int same_names(const Names *a, const Names *b) {
    for (int i = 1; i < a->n || i < b->n; i++) if (strcmp(name_of(a, i), name_of(b, i))) return 0;
    return 1;
}

State parse_state(const char *text) {
    for (const char *p = text; *p; p++) if (!_strnicmp(p, "not formatted", 13)) return (State){ ST_EMPTY, 0 };
    for (const char *l = text; l; l = next_line(l)) {
        const char *p = l; char *e;
        while (*p != '\n' && isspace((unsigned char)*p)) p++;
        if (!isdigit((unsigned char)*p)) continue;
        long n = strtol(p, &e, 10);
        if (strncmp(e, " file", 5)) continue;
        e += 5; if (*e == 's') e++;
        if (isalnum((unsigned char)*e) || *e == '_') continue;
        return (State){ n ? ST_FULL : ST_EMPTY, (int)n };
    }
    return (State){ ST_UNKNOWN, 0 };
}

int last_full_record(const Card *c) {
    // Same calculation as SAMdisk: the last record may be incomplete and is not writable
    long long s = c->sectors < 104858050 ? c->sectors : 104858050, n = (s - (s / 51200 + 2)) / 1600;
    return (int)(n < c->records ? n : c->records);
}

const wchar_t *check_card(const Card *c) {
    static wchar_t why[400]; DiskInfo d;
    if (!c->format[0] || c->records < 1) return L"not in BDOS format";
    if (c->bytes <= 0 || c->bytes > MAX_BYTES) return L"implausible capacity for an SD card";
    g_disk_info(c->number, &d);
    if (!d.found) return L"not confirmed by Windows";
    if (d.boot || d.system) return L"it is a system disk";
    if (d.bus != BusTypeUsb && d.bus != BusTypeSd && d.bus != BusTypeMmc) { fmt(why, 400, L"not connected through USB/SD (type %d)", d.bus); return why; }
    if (llabs(d.size - c->bytes) > 16 << 20) return L"SAMdisk and Windows report different sizes";
    if (d.volumes[0]) { fmt(why, 400, L"it contains Windows volumes (%ls)", d.volumes); return why; }
    return L"";
}

int get_cards(const wchar_t *dir, Card *out, int max) {
    Card all[64]; DiskInfo d; int n = 0;
    char *t = samdisk(dir, 60, L"list", NULL);
    if (!t) return -1;
    int k = parse_cards(t, all, 64);
    free(t);
    for (int i = 0; i < k && n < max; i++) {
        Card *c = all + i;
        if (!c->format[0]) continue;
        const wchar_t *why = check_card(c);
        if (*why) { wchar_t m[700]; fmt(m, 700, L"Disk %d (%ls) excluded: %ls", c->number, wide(c->name), why); g_log(m); continue; }
        g_disk_info(c->number, &d);
        fmt(c->print, 700, L"%d|%ls|%lld|%lld|%ls|%d|%ls", c->number, wide(c->name), c->bytes, c->sectors, wide(c->format), c->records, d.id);
        c->last_full = last_full_record(c);
        out[n++] = *c;
    }
    return n;
}

int read_names(const Card *c, const wchar_t *dir, Names *n) {
    wchar_t a[32]; fmt(a, 32, L"%d:", c->number);
    n->n = 0; n->v = NULL;
    char *t = samdisk(dir, 60, L"list", a);
    if (!t) return 0;
    int ok = parse_names(t, n);
    free(t);
    return ok;
}

char *read_record_info(const Card *c, int rec, const wchar_t *dir, State *st) {
    wchar_t a[32]; fmt(a, 32, L"%d:%d", c->number, rec);
    char *t = samdisk(dir, 60, L"list", a);
    if (t) *st = parse_state(t);
    return t;
}

int assert_same_card(const Card *c, const Names *n, const wchar_t *dir) {
    // Last check, to be done right before writing
    Card now[64]; int k = get_cards(dir, now, 64), hits = 0; Card *f = NULL;
    if (k < 0) return 0;
    for (int i = 0; i < k; i++) if (now[i].number == c->number) { f = now + i; hits++; }
    if (hits != 1) return fail(L"Card number %d is no longer there. Nothing was written.", c->number);
    if (wcscmp(f->print, c->print)) return fail(L"The card at number %d is no longer the same one. Nothing was written.", c->number);
    Names m;
    if (!read_names(c, dir, &m)) return 0;
    int same = same_names(n, &m);
    free_names(&m);
    return same ? 1 : fail(L"The list of records has changed: the card may have been swapped. Press Refresh. Nothing was written.");
}

// ------------------------------------------------------------------ images
static int bad_format(wchar_t why[300], const wchar_t *f, ...) { va_list a; va_start(a, f); vfmt(why, 300, f, a); va_end(a); return 0; }

static int standard_format(const uint8_t *b, size_t n, wchar_t why[300]) {
    // A record only holds 80 tracks x 2 sides x 10 sectors of 512 bytes
    if (n < 512) return bad_format(why, L"the file is too short");
    int edsk = !memcmp(b, "EXTENDED CPC DSK", 16);
    if (edsk || !memcmp(b, "MV - CPC", 8)) {
        int cyls = b[0x30], sides = b[0x31], bad = 0; size_t pos = 256; wchar_t first[120] = L"";
        if (sides != 2 || cyls < 80) return bad_format(why, L"%d tracks and %d sides instead of 80 and 2", cyls, sides);
        for (int t = 0; t < 160; t++) {
            size_t len = edsk ? 256u * b[0x34 + t] : b[0x32] + 256u * b[0x33]; wchar_t w[60] = L"";
            if (!len) wcscpy(w, L"not formatted");
            else if (pos + 256 > n || memcmp(b + pos, "Track-Info", 10)) return bad_format(why, L"damaged or incomplete file");
            else {
                int k = b[pos + 0x15], std = k == 10, seen = 0;
                for (int i = 0; i < k && i < 29; i++) {
                    const uint8_t *q = b + pos + 0x18 + 8 * i;
                    if (q[3] != 2 || q[2] < 1 || q[2] > 10) std = 0; else seen |= 1 << q[2];
                }
                if (!std || seen != 0x7fe) fmt(w, 60, L"%d non-standard sectors", k);
            }
            if (*w && !bad++) fmt(first, 120, L"track %d side %d: %ls", t / 2, t % 2, w);
            pos += len;
        }
        return bad ? bad_format(why, L"%d tracks out of 160 are not standard (%ls)", bad, first) : 1;
    }
    if (!memcmp(b, "Aley's disk backup", 18)) {
        if (b[18] != 2 || b[19] != 80 || b[20] != 10 || b[21] != 8) return bad_format(why, L"SAD with %d tracks, %d sides, %d sectors", b[19], b[18], b[20]);
        return n < 22 + RECORD_SIZE ? bad_format(why, L"incomplete file") : 1;
    }
    return n == RECORD_SIZE ? 1 : bad_format(why, L"%llu bytes instead of %d", (unsigned long long)n, RECORD_SIZE);
}

static int missing_sectors(const char *t) {
    for (const char *p = t; *p; p++) if (!_strnicmp(p, "missing", 7)) {
        const char *q = p + 7; size_t a = strspn(q, " \t"); q += a; size_t d = strspn(q, "0123456789"); q += d; size_t s = strspn(q, " \t");
        if (a && d && s && !_strnicmp(q + s, "sector", 6)) return 1;
    }
    return 0;
}

int prepare_image(const wchar_t *path, const wchar_t *dir, Image *img) {
    // Converts the image to an 800K MGT file, the exact shape of a record
    static const wchar_t *exts[] = { L".dsk", L".mgt", L".sad", L".img", L".edsk", L".zip" };
    const wchar_t *dot = wcsrchr(path, L'.'); wchar_t ext[16] = L"", src[32], full[PATHLEN], why[300]; int known = 0;
    if (dot && wcslen(dot) < 16 && !wcschr(dot, L'\\')) wcscpy(ext, dot);
    _wcslwr(ext);
    for (int i = 0; i < 6; i++) known |= !wcscmp(ext, exts[i]);
    if (!known) return fail(L"File type not allowed: %ls (use .dsk, .mgt, .sad, .img or .zip)", ext);
    if (file_size(path) < 0) return fail(L"File not found:\n%ls", path);
    size_t n, m;
    uint8_t *raw = read_file(path, MAX_IMAGE, &n), *b = raw ? unpack_image(raw, n, ext, &m) : NULL;
    free(raw);
    if (!b) return 0;
    if (!standard_format(b, m, why)) {
        free(b);
        return fail(L"This disk cannot be copied to a record: it is not in the standard 800K SAM format.\n%ls.\n"
                    L"This is usually copy protection: a hard disk/SD version of the game is needed. Nothing was written to the card.", why);
    }
    fmt(src, 32, L"src%ls", ext); fmt(full, PATHLEN, L"%ls\\%ls", dir, src);
    wcscpy(img->name, L"record.mgt"); fmt(img->path, PATHLEN, L"%ls\\%ls", dir, img->name);
    int ok = write_file(full, b, m);
    free(b);
    if (!ok) return 0;
    DeleteFileW(img->path);
    char *t = samdisk(dir, 120, src, img->name);
    if (!t) return 0;
    long long size = file_size(img->path);
    if (size < 0) ok = fail(L"SAMdisk cannot read the image:\n%ls", wide(t));
    else if (size != RECORD_SIZE || missing_sectors(t)) ok = fail(L"The conversion to 800K is incomplete, so it will not be used.\n%ls", wide(t));
    free(t);
    return ok;
}

void make_label(const wchar_t *in, char out[17]) {
    char t[256]; size_t n = 0;
    for (; *in && n < 255; in++) if (*in >= 0x20 && *in <= 0x7e) t[n++] = (char)*in;
    t[n] = 0;
    char a[256]; copy_trim(a, 256, t, n);
    copy_trim(out, 17, a, strlen(a) > 16 ? 16 : strlen(a));
}

int set_image_label(const wchar_t *path, const char *label) {
    // Same place used by the B-DOS RENAME TO: 10 characters at +210, 6 at +250, signature at +232
    if (!*label) return 1;
    size_t n; uint8_t *b = read_file(path, RECORD_SIZE, &n); char l[17];
    if (!b) return 0;
    if (n != RECORD_SIZE) { free(b); return fail(L"Invalid image."); }
    snprintf(l, 17, "%-16s", label);
    memcpy(b + 210, l, 10); memcpy(b + 250, l + 10, 6); memcpy(b + 232, "BDOS", 4);
    int ok = write_file(path, b, n);
    free(b);
    return ok;
}

int compare_images(const wchar_t *a, const wchar_t *b) {
    size_t n = 0, m = 0; uint8_t *x = read_file(a, RECORD_SIZE, &n), *y = x ? read_file(b, RECORD_SIZE, &m) : NULL;
    int same = y && n == RECORD_SIZE && m == RECORD_SIZE;
    if (same) {                                     // fields SAMdisk may update: name and signature
        memcpy(y + 210, x + 210, 10); memcpy(y + 232, x + 232, 4); memcpy(y + 250, x + 250, 6);
        same = !memcmp(x, y, RECORD_SIZE);
    }
    free(x); free(y);
    return same;
}

// ------------------------------------------------------------------- records
int is_locked(const char *name) {
    while (isspace((unsigned char)*name)) name++;
    return !_strnicmp(name, "Trinity", 7) && !isalnum((unsigned char)name[7]) && name[7] != '_';
}

static int check_locked(const Names *n, int rec) {
    return is_locked(name_of(n, rec)) ? fail(L"Record %d (%ls) holds the Trinity software and is protected.", rec, wide(name_of(n, rec))) : 1;
}

int record_target(const Card *c, int rec, wchar_t out[32]) {
    if (rec < 1 || rec > c->last_full) return fail(L"Record %d is not writable: use 1 to %d.", rec, c->last_full);
    if (c->number < 1) return fail(L"Destination not allowed: %d:%d", c->number, rec);     // never disk 0
    fmt(out, 32, L"%d:%d", c->number, rec);
    return 1;
}

int save_record(const Card *c, int rec, const wchar_t *out, const wchar_t *dir) {
    wchar_t tmp[PATHLEN], a[32];
    fmt(tmp, PATHLEN, L"%ls\\read.mgt", dir); fmt(a, 32, L"%d:%d", c->number, rec);
    DeleteFileW(tmp);
    char *t = samdisk(dir, 300, a, L"read.mgt");
    if (!t) return 0;
    long long size = file_size(tmp); int ok = 1;
    if (size < 0) ok = fail(L"Could not read record %d:\n%ls", rec, wide(t));
    else if (size != RECORD_SIZE) ok = fail(L"Record %d was not read completely.", rec);
    free(t);
    if (ok && !CopyFileW(tmp, out, FALSE)) ok = fail(L"Cannot write the file:\n%ls", out);
    return ok;
}

int write_record(const Card *c, int rec, const Image *img, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]) {
    wchar_t target[32], back[PATHLEN]; State st; SYSTEMTIME now;
    saved[0] = 0;
    if (!check_locked(n, rec) || !record_target(c, rec, target)) return 0;
    if (file_size(img->path) != RECORD_SIZE) return fail(L"Invalid image.");

    // 1. current state and backup copy
    char *t = read_record_info(c, rec, dir, &st);
    if (!t) return 0;
    free(t);
    if (st.kind != ST_EMPTY) {
        CreateDirectoryW(backup, NULL); GetLocalTime(&now);
        fmt(saved, PATHLEN, L"%ls\\record%05d_%04d%02d%02d_%02d%02d%02d.mgt", backup, rec, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        if (!save_record(c, rec, saved, dir)) {
            saved[0] = 0;
            if (st.kind == ST_FULL) return 0;
            if (!g_ask_unsaved(g_err)) return fail(L"The contents of record %d cannot be saved: nothing was written.", rec);
        }
    }
    // 2. check the card again, 3. write
    if (!assert_same_card(c, n, dir)) return 0;
    t = samdisk(dir, 0, img->name, target);
    if (!t) return 0;

    // 4. read back and compare
    fmt(back, PATHLEN, L"%ls\\verify.mgt", dir);
    int ok = save_record(c, rec, back, dir);
    if (ok && !compare_images(img->path, back)) ok = fail(L"Record %d does not match the image when read back.\n%ls", rec, wide(t));
    if (!ok && saved[0]) fail(L"%ls\nThe previous contents are safe in:\n%ls", g_err, saved);
    free(t);
    return ok;
}

static int listed_name(const Card *c, int rec, const wchar_t *dir, char got[32]) {
    // Name shown by the list of the card after a write
    Names n;
    if (!read_names(c, dir, &n)) return 0;
    strcpy(got, name_of(&n, rec));
    free_names(&n);
    return 1;
}

int clear_record(const Card *c, int rec, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]) {
    // An empty record is all zeros with the BDOS signature at +232. It is written like any image,
    // so the checks, the backup copy and the read back of write_record all apply.
    Image img = { .name = L"empty.mgt" }; char got[32]; uint8_t *b = calloc(1, RECORD_SIZE);
    if (!b) return fail(L"Out of memory.");
    memcpy(b + 232, "BDOS", 4);
    fmt(img.path, PATHLEN, L"%ls\\%ls", dir, img.name);
    int ok = write_file(img.path, b, RECORD_SIZE);
    free(b);
    if (!ok || !write_record(c, rec, &img, n, backup, dir, saved) || !listed_name(c, rec, dir, got)) return 0;
    if (*got) return fail(L"Record %d was cleared, but the list still shows the name \"%ls\".", rec, wide(got));
    return 1;
}

int rename_record(const Card *c, int rec, const wchar_t *name, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]) {
    // Reads the record, changes only its label and writes it back with the checks of write_record;
    // SAMdisk also updates the list of names.
    Image img = { .name = L"rename.mgt" }; char got[32]; State st; char label[17]; wchar_t target[32];
    make_label(name, label);
    if (!check_locked(n, rec)) return 0;
    if (!*label) return fail(L"Type a name for the record.");
    if (is_locked(label)) return fail(L"Names starting with \"Trinity\" are reserved: the record would stay locked.");
    if (!record_target(c, rec, target)) return 0;
    char *t = read_record_info(c, rec, dir, &st);
    if (!t) return 0;
    free(t);
    if (st.kind != ST_FULL) return fail(L"Record %d is empty: there is nothing to rename.", rec);
    fmt(img.path, PATHLEN, L"%ls\\%ls", dir, img.name);
    if (!save_record(c, rec, img.path, dir) || !set_image_label(img.path, label)) return 0;
    if (!write_record(c, rec, &img, n, backup, dir, saved) || !listed_name(c, rec, dir, got)) return 0;
    if (strcmp(got, label)) return fail(L"The contents of record %d are fine, but the list shows the name \"%ls\" instead of \"%ls\".", rec, wide(got), wide(label));
    return 1;
}

int backup_card(const Card *c, const wchar_t *file) {
    wchar_t dir[PATHLEN], a[32]; ULARGE_INTEGER avail; const wchar_t *dot = wcsrchr(file, L'.');
    if (GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES) return fail(L"The file already exists: choose another name.");
    if (!dot || _wcsicmp(dot, L".hdf")) return fail(L"The file name must end with .hdf");
    fmt(dir, PATHLEN, L"%ls", file);
    wchar_t *s = wcsrchr(dir, L'\\');
    if (!s) return fail(L"Invalid path:\n%ls", file);
    s[1] = 0;
    if (!GetDiskFreeSpaceExW(dir, &avail, NULL, NULL) || (long long)avail.QuadPart < c->bytes + (50 << 20)) return fail(L"There is not enough free space on the PC.");
    fmt(a, 32, L"%d:", c->number);
    // SAMdisk runs in the temporary folder, so it gets the full path of the file
    wchar_t work[PATHLEN];
    if (!make_work_dir(work)) return 0;
    watch_file = file; watch_total = c->bytes; g_progress(0, watch_total);
    char *t = samdisk(work, 0, a, file); int ok = t != NULL;
    watch_file = NULL;
    if (ok && file_size(file) < c->bytes) ok = fail(L"Copy failed:\n%ls", wide(t));
    free(t); delete_work_dir(work);
    return ok;
}
