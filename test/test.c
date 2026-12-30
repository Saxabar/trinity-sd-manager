// Tests of the logic with the fake SAMdisk (safety) and the real one (formats). See Makefile.
// Copyright (c) 2026 Giuseppe Papa
#include "core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, total;
static wchar_t T[PATHLEN], wd[PATHLEN], bk[PATHLEN], saved[PATHLEN], real_sd[PATHLEN], fake_sd[PATHLEN];
static DiskInfo W[8];
static void info(int n, DiskInfo *d) { if (n >= 0 && n < 8) *d = W[n]; else memset(d, 0, sizeof *d); }
static void ok(const char *n, int c) {
    total++;
    printf("  %s %s\n", c ? "ok  " : "FAIL", n);
    if (!c) { fails++; printf("       err: %ls\n", g_err); }
    fflush(stdout);
}
static int err(const wchar_t *s) { return wcsstr(g_err, s) != NULL; }
static const wchar_t *P(const wchar_t *f) { static wchar_t b[4][PATHLEN]; static int k; k = (k + 1) & 3; fmt(b[k], PATHLEN, L"%ls\\%ls", T, f); return b[k]; }
static void cfg(const char *j) { write_file(P(L"cfg.json"), j, strlen(j)); g_err[0] = 0; }
static uint8_t *card(void) { size_t n; return read_file(P(L"card.bin"), 64 << 20, &n); }
static int intact(uint8_t *h) { uint8_t *b = card(); int r = !memcmp(b, h, 17825792); free(b); return r; }
static Names nm(const Card *c) { Names n; read_names(c, wd, &n); return n; }
static int kind(const Card *c, int r) { State s = {0}; free(read_record_info(c, r, wd, &s)); return s.kind; }
static int yes(const wchar_t *w) { (void)w; return 1; }
static int no(const wchar_t *w) { (void)w; return 0; }

static void security(void) {
    Card c[8], z; Image img; Names n, sig; wchar_t s[PATHLEN];
    wcscpy(g_samdisk, fake_sd); g_disk_info = info; cfg("{}");
    W[0] = (DiskInfo){ 1, 1, 1, 11, 1000204886016, L"C: NTFS", L"0" }; W[1] = (DiskInfo){ 1, 0, 0, 11, 4000787030016, L"D: NTFS", L"1" };
    W[2] = (DiskInfo){ 1, 0, 0, 11, 2000398934016, L"", L"2" }; W[3] = (DiskInfo){ 1, 0, 0, 17, 1000204886016, L"", L"3" };
    DiskInfo sd = W[7] = (DiskInfo){ 1, 0, 0, 7, 17825792, L"", L"7" };
    #define ONE(x) (get_cards(wd, x, 8) == 1 && x[0].number == 7)
    ok("sees only the SD card", ONE(c) && c->records == 22);
    ok("last full record = 21", c->last_full == 21);
    Card q[8]; cfg("{\"fake\":[0,1,2,3]}"); ok("disks 0-3 excluded even if they looked like BDOS", ONE(q)); cfg("{}");
    wcscpy(W[7].volumes, L"E: FAT32"); ok("stick with a Windows volume excluded", !get_cards(wd, q, 8)); W[7] = sd;
    W[7].size = 64LL << 30; ok("inconsistent size excluded", !get_cards(wd, q, 8)); W[7] = sd;
    W[7].found = 0; ok("disk not confirmed by Windows excluded", !get_cards(wd, q, 8)); W[7] = sd;
    W[7].system = 1; ok("system disk excluded", !get_cards(wd, q, 8)); W[7] = sd;
    W[7].bus = 11; ok("SATA disk excluded", !get_cards(wd, q, 8)); W[7] = sd;
    z = *c; z.bytes = 200LL << 30; ok("card over 128 GB excluded", *check_card(&z));

    n = nm(c); ok("record names", !strcmp(name_of(&n, 1), "Trinity Software") && !strcmp(name_of(&n, 2), "Trinity Autoboot"));
    ok("image with spaces and brackets", prepare_image(P(L"Test game (1990).dsk"), wd, &img));
    set_image_label(img.path, "A game with name");
    ok("writes to an empty record", write_record(c, 5, &img, &n, bk, wd, saved) && !*saved);
    n = nm(c); ok("name assigned", !strcmp(name_of(&n, 5), "A game with name"));
    ok("overwrite with backup", write_record(c, 5, &img, &n, bk, wd, saved) && *saved && compare_images(saved, img.path));
    uint8_t *h = card();
    ok("Trinity record protected", !write_record(c, 1, &img, &n, bk, wd, saved) && err(L"protected"));
    ok("record 0 (boot) refused", !write_record(c, 0, &img, &n, bk, wd, saved) && err(L"not writable"));
    ok("incomplete record 22 refused", !write_record(c, 22, &img, &n, bk, wd, saved) && err(L"not writable"));
    ok("record 23 refused", !write_record(c, 23, &img, &n, bk, wd, saved) && err(L"not writable"));
    z = *c; z.number = 0; ok("disk 0 refused", !write_record(&z, 6, &img, &n, bk, wd, saved) && err(L"not allowed"));
    z.number = 3; ok("disk 3 refused", !write_record(&z, 6, &img, &n, bk, wd, saved));
    ok("--force refused", !samdisk(wd, 60, L"--force", NULL) && err(L"force"));
    ok("quotes refused", !samdisk(wd, 60, L"a\" --force", NULL) && err(L"not allowed"));
    ok(".hdf refused as an image", !prepare_image(P(L"x.hdf"), wd, &img) && err(L"not allowed"));
    ok("non-800K image refused", !prepare_image(P(L"short.dsk"), wd, &img) && err(L"300000"));
    prepare_image(P(L"Test game (1990).dsk"), wd, &img);
    cfg("{\"gone\":true}"); ok("card removed before writing", !write_record(c, 6, &img, &n, bk, wd, saved) && err(L"no longer there"));
    cfg("{\"card\":\"other.bin\"}"); ok("card swapped with an identical one", !write_record(c, 6, &img, &n, bk, wd, saved) && err(L"list of records"));
    cfg("{}"); wcscpy(W[7].id, L"other"); ok("different reader or card", !write_record(c, 6, &img, &n, bk, wd, saved) && err(L"no longer the same")); W[7] = sd;
    ok("card intact after all refusals", intact(h));
    cfg("{\"unf\":\"strange error\"}"); g_ask_unsaved = no;
    ok("unreadable record: not written without confirmation", !write_record(c, 7, &img, &n, bk, wd, saved) && err(L"nothing was written") && intact(h));
    g_ask_unsaved = yes; ok("unreadable record: written with confirmation", write_record(c, 7, &img, &n, bk, wd, saved) && !*saved);
    g_ask_unsaved = no; n = nm(c);
    cfg("{\"corrupt\":true}"); ok("bad write detected", !write_record(c, 8, &img, &n, bk, wd, saved) && err(L"does not match"));
    cfg("{\"nowrite\":true}"); n = nm(c); ok("missing write detected", !write_record(c, 9, &img, &n, bk, wd, saved));
    cfg("{}"); n = nm(c); free(h); h = card();

    ok("clear: Trinity record protected", !clear_record(c, 2, &n, bk, wd, saved) && err(L"protected"));
    ok("clear: records 0 and 22 refused", !clear_record(c, 0, &n, bk, wd, saved) && err(L"not writable") && !clear_record(c, 22, &n, bk, wd, saved));
    z.number = 0; ok("clear: disk 0 refused", !clear_record(&z, 5, &n, bk, wd, saved) && err(L"not allowed"));
    cfg("{\"card\":\"other.bin\"}"); ok("clear: card swapped", !clear_record(c, 5, &n, bk, wd, saved) && err(L"list of records"));
    cfg("{}"); ok("clear: card intact after refusals", intact(h));
    ok("clear: backup copy", clear_record(c, 5, &n, bk, wd, saved) && compare_images(saved, img.path));
    n = nm(c); ok("clear: record empty and unnamed", !*name_of(&n, 5) && kind(c, 5) == ST_EMPTY);
    set_image_label(img.path, "A game with name");
    ok("clear: the chosen image is still usable", write_record(c, 5, &img, &n, bk, wd, saved) && !*saved);
    n = nm(c); cfg("{\"corrupt\":true}"); ok("clear: bad write detected", !clear_record(c, 5, &n, bk, wd, saved) && err(L"does not match"));
    cfg("{}"); n = nm(c); write_record(c, 5, &img, &n, bk, wd, saved); sig = n = nm(c); free(h); h = card();

    ok("rename: Trinity record protected", !rename_record(c, 1, L"Hello", &n, bk, wd, saved) && err(L"protected"));
    ok("rename: empty name refused", !rename_record(c, 5, L"  \x263a ", &n, bk, wd, saved) && err(L"Type a name"));
    ok("rename: reserved name refused", !rename_record(c, 5, L" trinity X", &n, bk, wd, saved) && err(L"reserved"));
    ok("rename: records 0, 22 and empty refused", !rename_record(c, 0, L"X", &n, bk, wd, saved) && !rename_record(c, 22, L"X", &n, bk, wd, saved) && !rename_record(c, 20, L"X", &n, bk, wd, saved) && err(L"is empty"));
    cfg("{\"card\":\"other.bin\"}"); ok("rename: card swapped", !rename_record(c, 5, L"X", &sig, bk, wd, saved)); cfg("{}");
    ok("rename: card intact after refusals", intact(h));
    ok("rename: done with backup", rename_record(c, 5, L"Name of 16 chars", &n, bk, wd, saved) && *saved);
    fmt(s, PATHLEN, L"%ls\\ren.mgt", wd); save_record(c, 5, s, wd); n = nm(c);
    ok("rename: new name, same contents", !strcmp(name_of(&n, 5), "Name of 16 chars") && compare_images(s, img.path));

    size_t k; char *log = (char *)read_file(P(L"calls.log"), 1 << 20, &k); int bad = 0, writes = 0;
    for (char *l = strtok(log, "\r\n"); l; l = strtok(NULL, "\r\n")) {
        char *sp = strchr(l, ' '), *co = sp ? strchr(sp, ':') : NULL;
        if (!strncmp(l, "list", 4) || !co) continue;
        writes++; if (strncmp(sp + 1, "7:", 2) || strlen(co) != 2 || co[1] < '5' || co[1] > '9') { bad++; printf("       %s\n", l); }
    }
    ok("no misplaced write command", !bad && writes > 5);
}

static void one(const char *n, const wchar_t *f, const wchar_t *want) {
    Image i; int r = prepare_image(P(f), wd, &i); char t[100]; snprintf(t, 100, "format: %s", n);
    ok(t, want ? !r && err(want) : r && compare_images(i.path, P(L"a.mgt")));
}
static void formats(void) {
    wcscpy(g_samdisk, real_sd);
    one("mgt", L"a.mgt", NULL); one("edsk", L"a.dsk", NULL); one("sad", L"a.sad", NULL); one("zip", L"a.zip", NULL); one("zipped dsk", L"az.dsk", NULL);
    one("gzip", L"ag.dsk", NULL); one("stored zip", L"stored.zip", NULL); one("zip without disks", L"none.zip", L"no SAM disk"); one("zip with two disks", L"two.zip", L"more than one disk");
    one("fake zip", L"fake.zip", L"real zip"); one("broken zip", L"broken.zip", L"damaged"); one("zip with altered data", L"crc.zip", L"damaged"); one("broken gzip", L"brokeng.dsk", L"damaged");
    one("truncated edsk", L"trunc.dsk", L"damaged"); one("dos 720", L"dos.img", L"737280"); one("protected", L"prot.dsk", L"copy protection");
}
static void parsing(void) {
    Card c = { .sectors = 7864320, .records = 4916 }; char l[17];
    ok("4 GB: last full record 4915", last_full_record(&c) == 4915);
    c.sectors = 62720; c.records = 40; ok("32 MB: last full record 39", last_full_record(&c) == 39);
    make_label(L"Arkanoid: Revenge of DOH", l); ok("name cut to 16", !strcmp(l, "Arkanoid: Reveng"));
    ok("Trinitylike is not protected, trinity is", !is_locked("Trinitylike") && is_locked(" trinity-x") && is_locked("Trinity"));
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 4) return 2;
    GetFullPathNameW(argv[1], PATHLEN, T, NULL); GetFullPathNameW(argv[2], PATHLEN, fake_sd, NULL); GetFullPathNameW(argv[3], PATHLEN, real_sd, NULL);
    SetEnvironmentVariableW(L"SAMDISK", real_sd);       // used by the fake SAMdisk for conversions
    if (!make_work_dir(wd)) return 2;
    fmt(bk, PATHLEN, L"%ls\\bk", wd);
    parsing(); formats(); security();
    printf("Tests: %d  Failed: %d\n", total, fails);
    WIN32_FIND_DATAW f; wchar_t p[PATHLEN]; fmt(p, PATHLEN, L"%ls\\*.mgt", bk);
    HANDLE h = FindFirstFileW(p, &f); if (h != INVALID_HANDLE_VALUE) { do { fmt(p, PATHLEN, L"%ls\\%ls", bk, f.cFileName); DeleteFileW(p); } while (FindNextFileW(h, &f)); FindClose(h); }
    RemoveDirectoryW(bk); delete_work_dir(wd);
    return fails != 0;
}
