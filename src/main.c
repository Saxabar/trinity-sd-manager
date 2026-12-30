// Trinity SD Manager - window
// Copyright (c) 2026 Giuseppe Papa
#include "core.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define TITLE L"Trinity SD Manager"
enum { L_CARD = 100, CBO, B_REF, B_BAK, LV, TXT, L_IMG, T_FILE, B_BRW, L_NAME, T_NAME, L_REN, T_REN, B_REN, B_FREE, B_WR, B_SAV, B_CLR, LOG, L_COPY, L_PROG, PROG };
enum { AL = 1, AT = 2, AR = 4, AB = 8 };        // window edges a control is anchored to

static const struct { int id; const wchar_t *cls, *text; DWORD style, ex; int x, y, w, h, anchor; } CTL[] = {
    { L_CARD, L"STATIC", L"Card:", 0, 0, 12, 16, 50, 20, AL | AT },
    { CBO, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, 66, 12, 520, 200, AL | AT | AR },
    { B_REF, L"BUTTON", L"Refresh", WS_TABSTOP, 0, 596, 11, 100, 26, AT | AR },
    { B_BAK, L"BUTTON", L"Copy the whole card to the PC...", WS_TABSTOP, 0, 704, 11, 224, 26, AT | AR },
    { LV, WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, WS_EX_CLIENTEDGE, 12, 48, 400, 390, AL | AT | AB },
    { TXT, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 422, 48, 506, 390, AL | AT | AR | AB },
    { L_IMG, L"STATIC", L"Image:", 0, 0, 12, 452, 62, 20, AL | AB },
    { T_FILE, L"EDIT", L"Press Browse or drop a disk image here", ES_READONLY | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 76, 449, 612, 24, AL | AR | AB },
    { B_BRW, L"BUTTON", L"Browse...", WS_TABSTOP, 0, 696, 448, 110, 26, AR | AB },
    { L_NAME, L"STATIC", L"Name:", 0, 0, 12, 484, 62, 20, AL | AB },
    { T_NAME, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 76, 481, 180, 24, AL | AB },
    { L_REN, L"STATIC", L"Record name:", SS_RIGHT, 0, 266, 484, 174, 20, AL | AB },
    { T_REN, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 448, 481, 190, 24, AL | AB },
    { B_REN, L"BUTTON", L"Rename record", WS_TABSTOP, 0, 646, 480, 190, 26, AL | AB },
    { B_FREE, L"BUTTON", L"Find a free record", WS_TABSTOP, 0, 12, 514, 150, 32, AL | AB },
    { B_WR, L"BUTTON", L"Write to the selected record", WS_TABSTOP, 0, 170, 514, 270, 32, AL | AB },
    { B_SAV, L"BUTTON", L"Save record to the PC...", WS_TABSTOP, 0, 448, 514, 190, 32, AL | AB },
    { B_CLR, L"BUTTON", L"Clear record...", WS_TABSTOP, 0, 646, 514, 190, 32, AL | AB },
    { LOG, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, WS_EX_CLIENTEDGE, 12, 554, 916, 76, AL | AR | AB },
    { L_COPY, L"STATIC", L"Copyright © 2026 Giuseppe Papa", 0, 0, 12, 639, 260, 18, AL | AB },
    { L_PROG, L"STATIC", L"", SS_RIGHT, 0, 280, 639, 368, 18, AL | AR | AB },
    { PROG, PROGRESS_CLASSW, L"", 0, 0, 658, 638, 270, 18, AR | AB },
};
#define NCTL ((int)(sizeof CTL / sizeof *CTL))
#define BASE_W 940
#define BASE_H 664

static HWND g_wnd;
static HFONT g_font, g_mono, g_small;
static int g_dpi = 96;
static int g_busy;                  // operation in progress: no other command starts
static int g_locked_ui;             // long operation: controls disabled
static Card g_cards[32], *g_card;
static int g_ncards;
static Names g_names;
static State *g_states;             // [1..records]
static int g_has_image;
static Image g_image;
static wchar_t g_work[PATHLEN], g_backup[PATHLEN], g_here[PATHLEN], g_image_file[PATHLEN];

static HWND ctl(int id) { return GetDlgItem(g_wnd, id); }
static int S(int v) { return MulDiv(v, g_dpi, 96); }
static void text(int id, const wchar_t *t) { SetWindowTextW(ctl(id), t); }

static int message(const wchar_t *t, const wchar_t *title, UINT flags) {
#ifdef SELFTEST
    extern int selftest_message(const wchar_t *, const wchar_t *, UINT);
    return selftest_message(t, title, flags);
#else
    return MessageBoxW(g_wnd, t, title, flags);
#endif
}
static void info(const wchar_t *f, ...) { wchar_t t[4096]; va_list a; va_start(a, f); _vsnwprintf(t, 4096, f, a); t[4095] = 0; va_end(a); message(t, TITLE, MB_ICONINFORMATION); }
static int confirm(const wchar_t *title, UINT icon, const wchar_t *t) { return message(t, title, MB_YESNO | MB_DEFBUTTON2 | icon) == IDYES; }

static void log_line(const wchar_t *t) {
    HWND h = ctl(LOG);
    wchar_t l[2300]; fmt(l, 2300, L"%ls\r\n", t);
    int n = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, (WPARAM)n, n); SendMessageW(h, EM_REPLACESEL, FALSE, (LPARAM)l);
}

static void show_text(const char *t) {
    size_t n = strlen(t), k = 0; wchar_t *w = malloc((n * 2 + 1) * sizeof *w), *s = malloc((n + 1) * sizeof *s);
    if (w && s) {
        int m = MultiByteToWideChar(CP_ACP, 0, t, (int)n, s, (int)n);
        for (int i = 0; i < m; i++) { if (s[i] == '\n') w[k++] = '\r'; w[k++] = s[i]; }
        w[k] = 0; text(TXT, w);
    }
    free(w); free(s);
}

static int ask_unsaved(const wchar_t *why) {
    wchar_t t[4096];
    fmt(t, 4096, L"I cannot tell whether the record holds anything, and I cannot save it:\n\n%ls\n\nThis usually means it was never used. Write to this record anyway?", why);
    return confirm(L"Unreadable record", MB_ICONWARNING, t);
}

static void wait_process(HANDLE p, DWORD ms) {
    MSG m;
    MsgWaitForMultipleObjects(1, &p, FALSE, ms, QS_ALLINPUT);
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); return; }
        if (!IsDialogMessageW(g_wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
}

// ------------------------------------------------------------ state and buttons
static int selected(void) { int i = ListView_GetNextItem(ctl(LV), -1, LVNI_SELECTED); return g_card && i >= 0 ? i + 1 : 0; }
static const char *rec_name(int r) { return name_of(&g_names, r); }
static void enable(int id, int on) { HWND h = ctl(id); if (IsWindowEnabled(h) != !!on) EnableWindow(h, !!on); }
static void show_name(void) { int r = selected(); text(T_REN, r ? wide(rec_name(r)) : L""); }

static void update_buttons(void) {
    int on = !g_locked_ui, has = on && g_card, r = selected(); wchar_t t[80] = L"Write to the selected record";
    int locked = r && is_locked(rec_name(r)), part = r && r > g_card->last_full, ok = has && r && !part && !locked;
    int ren = ok && g_states[r].kind == ST_FULL;
    enable(CBO, on); enable(B_REF, on); enable(LV, on); enable(B_BRW, on); enable(T_NAME, on);
    enable(B_BAK, has); enable(B_FREE, has); enable(B_SAV, has && r);
    enable(B_WR, ok && g_has_image); enable(B_CLR, ok); enable(T_REN, ren); enable(B_REN, ren);
    if (r) fmt(t, 80, locked ? L"Record %d is protected (Trinity)" : part ? L"Record %d is incomplete" : L"Write to record %d", r);
    text(B_WR, t);
    if (ok) fmt(t, 80, L"Clear record %d...", r); else wcscpy(t, L"Clear record...");
    text(B_CLR, t);
    if (r) fmt(t, 80, L"Name of record %d:", r); else wcscpy(t, L"Record name:");
    text(L_REN, t);
}

static HWND g_focus;
static int begin(int lock) {
    if (g_busy) return 0;
    g_busy = 1; g_focus = GetFocus(); g_err[0] = 0;
    if (lock) { g_locked_ui = 1; update_buttons(); }
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    return 1;
}
static void end(int ok) {
    g_locked_ui = 0; update_buttons();
    if (g_focus && IsWindowEnabled(g_focus) && GetForegroundWindow() == g_wnd) SetFocus(g_focus);
    SetCursor(LoadCursorW(NULL, IDC_ARROW));
    if (!ok) { wchar_t t[4200]; fmt(t, 4200, L"ERROR: %ls", g_err); log_line(t); message(g_err, TITLE, MB_ICONERROR); }
    g_busy = 0;
}

static int show_record(int r, int visible) {
    State st; char *t = read_record_info(g_card, r, g_work, &st);
    if (!t) return 0;
    g_states[r] = st;
    ListView_RedrawItems(ctl(LV), r - 1, r - 1);
    if (visible) show_text(t);
    free(t);
    return 1;
}

static int update_records(void) {
    free_names(&g_names); free(g_states); g_states = NULL;
    text(TXT, L""); text(T_REN, L"");
    ListView_SetItemState(ctl(LV), -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemCountEx(ctl(LV), 0, 0);
    if (!g_card) return 1;
    if (!(g_states = calloc((size_t)g_card->records + 1, sizeof *g_states))) { g_card = NULL; return fail(L"Memoria insufficiente."); }
    if (!read_names(g_card, g_work, &g_names)) { g_card = NULL; return 0; }
    ListView_SetItemCountEx(ctl(LV), g_card->records, 0);
    InvalidateRect(ctl(LV), NULL, TRUE);
    if (g_card->records <= 64) for (int i = 1; i <= g_card->last_full; i++) if (!show_record(i, 0)) return 0;
    return 1;
}

static int update_cards(void) {
    g_card = NULL; ComboBox_ResetContent(ctl(CBO));
    g_ncards = get_cards(g_work, g_cards, 32);
    if (g_ncards < 0) { g_ncards = 0; update_records(); return 0; }
    for (int i = 0; i < g_ncards; i++) {
        wchar_t t[300]; Card *c = g_cards + i;
        fmt(t, 300, L"%d: %ls - %lld MB - %d records", c->number, wide(c->name), (c->bytes + 500000) / 1000000, c->records);
        ComboBox_AddString(ctl(CBO), t);
    }
    if (g_ncards == 1) { ComboBox_SetCurSel(ctl(CBO), 0); g_card = g_cards; }
    else log_line(g_ncards ? L"There is more than one card: choose the right one from the list." : L"No SD card in BDOS format found. Insert it and press Refresh.");
    return update_records();
}

static int load_image(const wchar_t *path) {
    wchar_t t[PATHLEN + 40]; char l[17];
    g_has_image = 0; fmt(g_image_file, PATHLEN, L"%ls", path); text(T_FILE, path);
    if (!prepare_image(path, g_work, &g_image)) return 0;
    g_has_image = 1;
    const wchar_t *base = wcsrchr(path, L'\\'); fmt(t, PATHLEN, L"%ls", base ? base + 1 : path);
    wchar_t *dot = wcsrchr(t, L'.'); if (dot) *dot = 0;
    for (wchar_t *p = t; *p; p++) if (*p == L'_') *p = L' ';
    make_label(t, l); text(T_NAME, wide(l));
    fmt(t, PATHLEN + 40, L"Image ready: %ls", path); log_line(t);
    return 1;
}

// -------------------------------------------------------------------- commands
static int describe(wchar_t *t, size_t n, int r) {
    return fmt(t, n, L"Card:  %d: %ls, %lld MB, %d records\nRecord:  %d%ls%ls%ls\n", g_card->number, wide(g_card->name), (g_card->bytes + 500000) / 1000000, g_card->records,
        r, *rec_name(r) ? L" (" : L"", wide(rec_name(r)), *rec_name(r) ? L")" : L""), 1;
}
static void content(wchar_t t[40], State s) { if (s.kind == ST_FULL) fmt(t, 40, s.files == 1 ? L"%d file" : L"%d files", s.files); else wcscpy(t, s.kind == ST_EMPTY ? L"empty" : s.kind == ST_UNKNOWN ? L"?" : L""); }

static int refresh_after(int r) {
    Names n;
    if (!read_names(g_card, g_work, &n)) return 0;
    free_names(&g_names); g_names = n;
    int ok = show_record(r, 1); show_name();
    return ok;
}

static void refresh_failed(int r) {
    // After a failed write the window shows what is really on the card; the error to report stays the first one
    wchar_t e[4096]; wcscpy(e, g_err);
    refresh_after(r);
    wcscpy(g_err, e);
}

static void cmd_write(int r) {
    wchar_t t[4096], nm[64], saved[PATHLEN], what[40]; char l[17]; int ok;
    if (!g_has_image || !begin(1)) return;
    if (!(ok = show_record(r, 1))) goto done;
    GetWindowTextW(ctl(T_NAME), nm, 64); make_label(nm, l);
    if (!*l) { ok = fail(L"Type a name for the game."); goto done; }
    if (is_locked(l)) { ok = fail(L"Names starting with \"Trinity\" are reserved: the record would stay locked."); goto done; }
    State st = g_states[r]; content(what, st); describe(t, 4096, r);
    size_t u = wcslen(t);
    fmt(t + u, 4096 - u, L"File:  %ls\nName:  %ls\n\n", g_image_file, wide(l)); u = wcslen(t);
    if (st.kind == ST_EMPTY) fmt(t + u, 4096 - u, L"The record is empty.");
    else fmt(t + u, 4096 - u, L"WARNING: the record already contains %ls.\nIt will be saved to the backup folder and then replaced.", st.kind == ST_FULL ? what : L"something");
    wcscat(t, L"\n\nWrite to the card?");
    if (!confirm(L"Confirm write", st.kind == ST_EMPTY ? MB_ICONQUESTION : MB_ICONWARNING, t)) { log_line(L"Write cancelled."); goto done; }
    ok = set_image_label(g_image.path, l) && write_record(g_card, r, &g_image, &g_names, g_backup, g_work, saved);
    if (ok) { fmt(t, 4096, L"Record %d written and verified.", r); log_line(t); } else refresh_failed(r);
    if (ok && (ok = refresh_after(r))) info(L"Record %d written and verified.\n\nOn the SAM:\n    RECORD %d\n    BOOT%ls%ls", r, r, *saved ? L"\n\nThe previous contents are in:\n" : L"", saved);
done:
    end(ok);
}

static void cmd_clear(int r) {
    wchar_t t[4096], saved[PATHLEN], what[40]; int ok;
    if (!begin(1)) return;
    if (!(ok = show_record(r, 1))) goto done;
    State st = g_states[r]; content(what, st);
    if (st.kind == ST_EMPTY && !*rec_name(r)) { info(L"Record %d is already empty.", r); goto done; }
    describe(t, 4096, r); size_t u = wcslen(t);
    fmt(t + u, 4096 - u, L"Contents:  %ls\n\nWARNING: the contents and the name of the record will be erased from the card.%ls\n\nClear record %d?",
        what, st.kind == ST_EMPTY ? L"" : L"\nA copy will be saved to the backup folder first.", r);
    if (!confirm(L"Confirm clearing", MB_ICONWARNING, t)) { log_line(L"Clearing cancelled."); goto done; }
    ok = clear_record(g_card, r, &g_names, g_backup, g_work, saved);
    if (ok) { fmt(t, 4096, L"Record %d cleared and verified.", r); log_line(t); } else refresh_failed(r);
    if (ok && (ok = refresh_after(r))) info(L"Record %d cleared and verified.%ls%ls", r, *saved ? L"\n\nThe previous contents are in:\n" : L"", saved);
done:
    end(ok);
}

static void cmd_rename(int r) {
    wchar_t t[4096], nm[64], saved[PATHLEN]; char l[17]; int ok = 1;
    if (!begin(1)) return;
    GetWindowTextW(ctl(T_REN), nm, 64); make_label(nm, l);
    if (!strcmp(l, rec_name(r))) { info(L"Record %d already has this name.", r); goto done; }
    if (!*l) { ok = fail(L"Type a name for the record."); goto done; }
    if (is_locked(l)) { ok = fail(L"Names starting with \"Trinity\" are reserved: the record would stay locked."); goto done; }
    describe(t, 4096, r); size_t u = wcslen(t);
    fmt(t + u, 4096 - u, L"\nCurrent name:  %ls\nNew name:  %ls\n\nRename record %d?", wide(rec_name(r)), wide(l), r);
    if (!confirm(L"Confirm name", MB_ICONQUESTION, t)) { show_name(); log_line(L"Name not changed."); goto done; }
    ok = rename_record(g_card, r, nm, &g_names, g_backup, g_work, saved);
    if (ok) { fmt(t, 4096, L"Record %d renamed and verified: %ls", r, wide(l)); log_line(t); ok = refresh_after(r); } else refresh_failed(r);
done:
    end(ok);
}

static void select_record(int r) {
    ListView_SetItemState(ctl(LV), -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemState(ctl(LV), r - 1, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(ctl(LV), r - 1, FALSE);
}

static void cmd_free(void) {
    int ok = 1, found = 0;
    if (!g_card || !begin(1)) return;
    for (int i = 1; i <= g_card->last_full && !found; i++) {
        if (*rec_name(i)) continue;
        if (!g_states[i].kind && !(ok = show_record(i, 0))) break;
        if (g_states[i].kind == ST_EMPTY) found = i;
    }
    if (found) { wchar_t t[60]; select_record(found); fmt(t, 60, L"Record %d: free", found); text(TXT, t); show_name(); }
    else if (ok) ok = fail(L"No free records found.");
    end(ok);
}

static int save_dialog(wchar_t *file, const wchar_t *filter, const wchar_t *ext, DWORD flags) {
    OPENFILENAMEW o = { .lStructSize = sizeof o, .hwndOwner = g_wnd, .lpstrFilter = filter, .lpstrFile = file, .nMaxFile = PATHLEN, .lpstrDefExt = ext,
        .Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | flags };
    return GetSaveFileNameW(&o);
}

static void cmd_save(int r) {
    wchar_t f[PATHLEN]; fmt(f, PATHLEN, L"record%d.mgt", r);
    if (g_busy || !save_dialog(f, L"SAM image (*.mgt)\0*.mgt\0", L"mgt", OFN_OVERWRITEPROMPT) || !begin(1)) return;
    int ok = save_record(g_card, r, f, g_work);
    if (ok) info(L"Record %d saved to:\n%ls", r, f);
    end(ok);
}

static ULONGLONG g_prog_start;
static void show_progress(int on) {
    ShowWindow(ctl(PROG), on ? SW_SHOW : SW_HIDE); text(L_PROG, L"");
    SendMessageW(ctl(PROG), PBM_SETRANGE32, 0, 1000); SendMessageW(ctl(PROG), PBM_SETPOS, 0, 0);
    g_prog_start = GetTickCount64();
}

static void on_progress(long long done, long long total) {
    static wchar_t last[120]; wchar_t t[120], left[50] = L"";
    if (done > total) done = total;                     // the file also has a small header
    ULONGLONG ms = GetTickCount64() - g_prog_start;
    if (done > 0 && ms > 3000) {
        long long s = (long long)((double)ms * (double)(total - done) / (double)done / 1000);
        if (s >= 90) fmt(left, 50, L", about %lld min left", (s + 30) / 60); else fmt(left, 50, L", about %lld s left", s);
    }
    fmt(t, 120, L"%d%% - %lld of %lld MB%ls", (int)(done * 100 / total), done / 1000000, (total + 500000) / 1000000, left);
    if (wcscmp(t, last)) { wcscpy(last, t); text(L_PROG, t); }
    SendMessageW(ctl(PROG), PBM_SETPOS, (WPARAM)(done * 1000 / total), 0);
}

static void cmd_backup(void) {
    wchar_t f[PATHLEN], t[PATHLEN + 40]; SYSTEMTIME n; GetLocalTime(&n);
    fmt(f, PATHLEN, L"trinity_%04d%02d%02d_%02d%02d.hdf", n.wYear, n.wMonth, n.wDay, n.wHour, n.wMinute);
    if (g_busy || !save_dialog(f, L"Card copy (*.hdf)\0*.hdf\0", L"hdf", 0) || !begin(1)) return;
    show_progress(1);
    int ok = backup_card(g_card, f);
    show_progress(0);
    if (ok) { fmt(t, PATHLEN + 40, L"Full copy saved to %ls", f); log_line(t); info(L"Full copy saved to:\n%ls", f); }
    end(ok);
}

static int open_dialog(wchar_t *file, const wchar_t *title, const wchar_t *filter) {
    OPENFILENAMEW o = { .lStructSize = sizeof o, .hwndOwner = g_wnd, .lpstrFilter = filter, .lpstrFile = file, .nMaxFile = PATHLEN, .lpstrTitle = title,
        .Flags = OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY };
    file[0] = 0;
    return GetOpenFileNameW(&o);
}

static void cmd_image(const wchar_t *f) { if (begin(1)) end(load_image(f)); }

static void on_select(void) {
    // The arrow keys may change record while SAMdisk is reading: repeat until the choice is stable
    int r, ok = 1;
    show_name(); update_buttons();
    if (!selected() || !begin(0)) return;
    do { r = selected(); ok = !r || show_record(r, 1); } while (ok && r != selected());
    end(ok);
}

static void start(void) {
    wchar_t f[PATHLEN]; int argc; wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
#ifndef SELFTEST
    fmt(g_samdisk, PATHLEN, L"%ls\\samdisk.exe", g_here);
#endif
    if (GetFileAttributesW(g_samdisk) == INVALID_FILE_ATTRIBUTES) {
        if (!open_dialog(f, L"Where is samdisk.exe?", L"samdisk.exe\0samdisk.exe\0")) { DestroyWindow(g_wnd); return; }
        wcscpy(g_samdisk, f);
    }
    if (begin(1)) end(update_cards());
    if (argc > 1) cmd_image(argv[1]);
    LocalFree(argv);
}

// -------------------------------------------------------------------- window
static void layout(int w, int h) {
    int dx = w - S(BASE_W), dy = h - S(BASE_H); HDWP d = BeginDeferWindowPos(NCTL);
    for (int i = 0; i < NCTL; i++) {
        int a = CTL[i].anchor, x = S(CTL[i].x), y = S(CTL[i].y), cw = S(CTL[i].w), ch = S(CTL[i].h);
        if (a & AR) { if (a & AL) cw += dx; else x += dx; }
        if (a & AB) { if (a & AT) ch += dy; else y += dy; }
        d = DeferWindowPos(d, ctl(CTL[i].id), NULL, x, y, cw, ch, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    EndDeferWindowPos(d);
}

static HFONT make_font(const wchar_t *face, int pt) {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

static void create_controls(HWND w) {
    g_wnd = w;
    g_font = make_font(L"Segoe UI", 9); g_mono = make_font(L"Consolas", 9); g_small = make_font(L"Consolas", 8);
    for (int i = 0; i < NCTL; i++) {
        HWND h = CreateWindowExW(CTL[i].ex, CTL[i].cls, CTL[i].text, WS_CHILD | WS_VISIBLE | CTL[i].style, 0, 0, 10, 10, w, (HMENU)(INT_PTR)CTL[i].id, GetModuleHandleW(NULL), NULL);
        SendMessageW(h, WM_SETFONT, (WPARAM)(CTL[i].id == TXT ? g_mono : CTL[i].id == LOG ? g_small : g_font), FALSE);
    }
    show_progress(0);
    ListView_SetExtendedListViewStyle(ctl(LV), LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    static const struct { wchar_t *t; int w; } col[] = { { L"Record", 60 }, { L"Name", 190 }, { L"Contents", 120 } };
    for (int i = 0; i < 3; i++) { LVCOLUMNW c = { .mask = LVCF_TEXT | LVCF_WIDTH, .cx = S(col[i].w), .pszText = col[i].t }; ListView_InsertColumn(ctl(LV), i, &c); }
    Edit_LimitText(ctl(T_NAME), 16); Edit_LimitText(ctl(T_REN), 16);
    Edit_LimitText(ctl(TXT), 0); Edit_LimitText(ctl(LOG), 0);
    // The program runs as administrator: without these permissions Windows blocks drag and drop from Explorer
    ChangeWindowMessageFilterEx(w, WM_DROPFILES, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(w, WM_COPYDATA, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(w, 0x0049, MSGFLT_ALLOW, NULL);     // WM_COPYGLOBALDATA
    DragAcceptFiles(w, TRUE);
}

static LRESULT on_notify(NMHDR *n) {
    if (n->idFrom != LV) return 0;
    if (n->code == LVN_GETDISPINFOW) {
        LVITEMW *it = &((NMLVDISPINFOW *)n)->item; int r = it->iItem + 1;
        if (!(it->mask & LVIF_TEXT) || !g_card || !g_states || r > g_card->records) return 0;
        wchar_t t[40] = L"";
        if (it->iSubItem == 0) fmt(t, 40, L"%d", r);
        else if (it->iSubItem == 1) fmt(t, 40, L"%ls", wide(rec_name(r)));
        else if (r > g_card->last_full) wcscpy(t, L"incomplete");
        else content(t, g_states[r]);
        fmt(it->pszText, (size_t)it->cchTextMax, L"%ls", t);
    } else if (n->code == LVN_ITEMCHANGED) {
        NMLISTVIEW *v = (NMLISTVIEW *)n;
        if ((v->uChanged & LVIF_STATE) && (v->uOldState ^ v->uNewState) & LVIS_SELECTED && !g_locked_ui) PostMessageW(g_wnd, WM_APP, 0, 0);
    } else if (n->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW *c = (NMLVCUSTOMDRAW *)n;
        if (c->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (c->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && g_card) {
            int r = (int)c->nmcd.dwItemSpec + 1;
            if (r > g_card->last_full || is_locked(rec_name(r))) c->clrText = GetSysColor(COLOR_GRAYTEXT);
        }
    }
    return 0;
}

static void on_command(int id, int code) {
    int r = selected(); wchar_t f[PATHLEN];
    if (id == IDOK) { if (GetFocus() == ctl(T_REN)) id = B_REN; else return; }     // Enter in the record name
    if (id == CBO && code == CBN_SELCHANGE) {
        int i = ComboBox_GetCurSel(ctl(CBO));
        if (i >= 0 && i < g_ncards && begin(1)) { g_card = g_cards + i; end(update_records()); }
        return;
    }
    if (code != BN_CLICKED || g_busy || !IsWindowEnabled(ctl(id))) return;
    switch (id) {
    case B_REF: if (begin(1)) end(update_cards()); break;
    case B_BAK: cmd_backup(); break;
    case B_BRW: if (open_dialog(f, L"Choose a disk", L"SAM disks (*.dsk;*.mgt;*.sad;*.img;*.zip)\0*.dsk;*.mgt;*.sad;*.img;*.edsk;*.zip\0")) cmd_image(f); break;
    case B_FREE: cmd_free(); break;
    case B_WR: if (r) cmd_write(r); break;
    case B_SAV: if (r) cmd_save(r); break;
    case B_CLR: if (r) cmd_clear(r); break;
    case B_REN: if (r) cmd_rename(r); break;
    }
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: create_controls(w); return 0;
    case WM_SIZE: if (wp != SIZE_MINIMIZED) layout(LOWORD(lp), HIWORD(lp)); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ S(864), S(584) }; return 0;
    case WM_COMMAND: on_command(LOWORD(wp), HIWORD(wp)); return 0;
    case WM_NOTIFY: return on_notify((NMHDR *)lp);
    case WM_APP: if (!g_locked_ui) on_select(); return 0;
    case WM_APP + 1: start(); return 0;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == ctl(TXT) || (HWND)lp == ctl(LOG)) { SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW)); return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
        break;
    case WM_SETCURSOR: if (g_busy && LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(NULL, IDC_WAIT)); return TRUE; } break;
    case WM_DROPFILES: {
        wchar_t f[PATHLEN]; UINT n = DragQueryFileW((HDROP)wp, ~0u, NULL, 0); f[0] = 0;
        DragQueryFileW((HDROP)wp, 0, f, PATHLEN); DragFinish((HDROP)wp);
        if (g_busy) return 0;
        SetForegroundWindow(w);
        if (n > 1) info(L"Drop one disk at a time.");
        else if (*f) cmd_image(f);
        return 0;
    }
    case WM_CLOSE: if (g_busy) { info(L"Wait for the current operation to finish."); return 0; } break;
    case WM_QUERYENDSESSION: return !g_busy;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

#ifdef SELFTEST
#include "selftest.c"
#endif

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show) {
    (void)prev; (void)args;
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&ic); CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetModuleFileNameW(NULL, g_here, PATHLEN); *wcsrchr(g_here, L'\\') = 0;
    fmt(g_backup, PATHLEN, L"%ls\\backup", g_here);
    if (!make_work_dir(g_work)) { MessageBoxW(NULL, g_err, TITLE, MB_ICONERROR); return 1; }
    g_log = log_line; g_wait = wait_process; g_ask_unsaved = ask_unsaved; g_progress = on_progress;
    HDC dc = GetDC(NULL); g_dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc);
    WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = proc, .hInstance = inst, .hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)), .hCursor = LoadCursorW(NULL, IDC_ARROW),
        .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = L"TrinitySDManager",
        .hIconSm = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0) };
    RegisterClassExW(&wc);
    RECT r = { 0, 0, S(BASE_W), S(BASE_H) }, a; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE); SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0);
    int w = r.right - r.left, h = r.bottom - r.top;
    CreateWindowExW(0, wc.lpszClassName, TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, a.left + max(0, (a.right - a.left - w) / 2), a.top + max(0, (a.bottom - a.top - h) / 2), w, h, NULL, NULL, inst, NULL);
#ifdef SELFTEST
    selftest_setup();
#endif
    update_buttons(); ShowWindow(g_wnd, show); UpdateWindow(g_wnd);
    PostMessageW(g_wnd, WM_APP + 1, 0, 0);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) if (!IsDialogMessageW(g_wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    delete_work_dir(g_work);
    return 0;
}
