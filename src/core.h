// Trinity SD Manager - logic and safety checks (no window)
// Copyright (c) 2026 Giuseppe Papa
#ifndef CORE_H
#define CORE_H
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#define RECORD_SIZE 819200
#define PATHLEN 1024

typedef struct {
    int number, records, last_full;
    long long bytes, sectors;
    char name[128], format[64];
    wchar_t print[700];             // fingerprint used to recognise the same card
} Card;

typedef struct {
    int found, boot, system, bus;   // bus: Windows STORAGE_BUS_TYPE values
    long long size;
    wchar_t volumes[256], id[400];
} DiskInfo;

typedef struct { int n; char (*v)[32]; } Names;     // v[1..n-1]
enum { ST_NONE, ST_EMPTY, ST_FULL, ST_UNKNOWN };
typedef struct { int kind, files; } State;
typedef struct { wchar_t path[PATHLEN], name[32]; } Image;

extern wchar_t g_err[4096];                         // reason of the last error
extern wchar_t g_samdisk[PATHLEN];
extern void (*g_log)(const wchar_t *);
extern void (*g_wait)(HANDLE process, DWORD ms);    // wait (the window keeps responding)
extern void (*g_progress)(long long done, long long total);   // card backup only
extern int  (*g_ask_unsaved)(const wchar_t *why);
extern void (*g_disk_info)(int number, DiskInfo *);

// int functions return 1 on success, 0 with the reason in g_err
int   fail(const wchar_t *f, ...);
void  fmt(wchar_t *out, size_t n, const wchar_t *f, ...);
const wchar_t *wide(const char *s);                 // SAMdisk text for messages
char *samdisk(const wchar_t *dir, int timeout, const wchar_t *a, const wchar_t *b);   // NULL = error

int   parse_cards(const char *text, Card *out, int max);
int   parse_names(const char *text, Names *n);
void  free_names(Names *n);
const char *name_of(const Names *n, int rec);
State parse_state(const char *text);
int   last_full_record(const Card *c);
const wchar_t *check_card(const Card *c);           // L"" if usable
int   get_cards(const wchar_t *dir, Card *out, int max);        // number of cards, -1 on error
int   read_names(const Card *c, const wchar_t *dir, Names *n);
char *read_record_info(const Card *c, int rec, const wchar_t *dir, State *st);

int   is_locked(const char *name);
void  make_label(const wchar_t *in, char out[17]);
int   record_target(const Card *c, int rec, wchar_t out[32]);
int   assert_same_card(const Card *c, const Names *n, const wchar_t *dir);
int   prepare_image(const wchar_t *path, const wchar_t *dir, Image *img);
int   set_image_label(const wchar_t *path, const char *label);
int   compare_images(const wchar_t *a, const wchar_t *b);
int   save_record(const Card *c, int rec, const wchar_t *out, const wchar_t *dir);
int   write_record(const Card *c, int rec, const Image *img, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]);
int   clear_record(const Card *c, int rec, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]);
int   rename_record(const Card *c, int rec, const wchar_t *name, const Names *n, const wchar_t *backup, const wchar_t *dir, wchar_t saved[PATHLEN]);
int   backup_card(const Card *c, const wchar_t *file);

void     windows_disk_info(int number, DiskInfo *d);
uint8_t *read_file(const wchar_t *path, size_t max, size_t *n);
int      write_file(const wchar_t *path, const void *data, size_t n);
int      make_work_dir(wchar_t out[PATHLEN]);
void     delete_work_dir(const wchar_t *dir);
uint8_t *unpack_image(const uint8_t *raw, size_t n, wchar_t ext[16], size_t *out);    // zip, gzip or plain copy
#endif
