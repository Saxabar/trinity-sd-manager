// Automatic test of the window on an image (only in TrinityGUI-selftest.exe, never in the real program)
static int st_answer = IDYES;
static void st_out(const wchar_t *f, ...) {
    static HANDLE h; wchar_t t[4096]; char u[9000]; DWORD d; va_list a;
    if (!h) h = CreateFileW(_wgetenv(L"ST_LOG"), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    va_start(a, f); _vsnwprintf(t, 4095, f, a); t[4095] = 0; va_end(a);
    int n = WideCharToMultiByte(CP_UTF8, 0, t, -1, u, 8998, NULL, NULL) - 1; u[n++] = '\n'; WriteFile(h, u, (DWORD)n, &d, NULL);
}
int selftest_message(const wchar_t *t, const wchar_t *title, UINT flags) { st_out(L"--- [%ls] %ls", title, t); return flags & MB_YESNO ? st_answer : IDOK; }
static void st_disk(int n, DiskInfo *d) { *d = (DiskInfo){ .found = n == 7, .bus = 7, .size = 32112640, .id = L"x" }; }
static void st_pump(void) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) if (!IsDialogMessageW(g_wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static void st_snap(const wchar_t *f) {
    RECT r; GetWindowRect(g_wnd, &r); int w = r.right - r.left, h = r.bottom - r.top; HDC s = GetDC(NULL), d = CreateCompatibleDC(s);
    BITMAPINFO bi = { .bmiHeader = { sizeof bi.bmiHeader, w, h, 1, 32, BI_RGB, (DWORD)(w * h * 4), 0, 0, 0, 0 } }; void *px;
    HBITMAP b = CreateDIBSection(d, &bi, 0, &px, NULL, 0); SelectObject(d, b); RedrawWindow(g_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW); PrintWindow(g_wnd, d, 2); GdiFlush();
    BITMAPFILEHEADER fh = { 0x4d42, (DWORD)(54 + w * h * 4), 0, 0, 54 }; HANDLE o = CreateFileW(f, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n;
    WriteFile(o, &fh, 14, &n, NULL); WriteFile(o, &bi.bmiHeader, 40, &n, NULL); WriteFile(o, px, (DWORD)(w * h * 4), &n, NULL); CloseHandle(o);
}
static void CALLBACK st_mid(HWND w, UINT m, UINT_PTR id, DWORD t) {      // picture taken while the card is being copied
    (void)m; (void)t; wchar_t a[120], f[PATHLEN]; GetWindowTextW(ctl(L_PROG), a, 120);
    st_out(L"progress '%ls' bar %d", a, (int)SendMessageW(ctl(PROG), PBM_GETPOS, 0, 0));
    fmt(f, PATHLEN, L"%ls.progress.bmp", _wgetenv(L"ST_PIC")); st_snap(f); SendMessageW(w, WM_CLOSE, 0, 0); (void)id;
}
static void st_state(const wchar_t *what) {
    wchar_t a[100], b[100], c[100], d[100], e[100]; int r = selected();
    GetWindowTextW(ctl(L_REN), a, 100); GetWindowTextW(ctl(T_REN), b, 100); GetWindowTextW(ctl(B_WR), c, 100); GetWindowTextW(ctl(B_CLR), d, 100); GetWindowTextW(ctl(T_NAME), e, 100);
    st_out(L"%ls | '%ls' '%ls' | img '%ls' | write[%d] '%ls' | clear[%d] '%ls' | rename[%d] save[%d] | list '%ls' kind %d busy %d", what, a, b, e, IsWindowEnabled(ctl(B_WR)), c,
        IsWindowEnabled(ctl(B_CLR)), d, IsWindowEnabled(ctl(B_REN)), IsWindowEnabled(ctl(B_SAV)), r ? wide(rec_name(r)) : L"-", r ? g_states[r].kind : -1, g_busy);
}
static void st_pick(int r) { select_record(r); st_pump(); }
static void st_click(int id) { SendMessageW(ctl(id), BM_CLICK, 0, 0); st_pump(); }
static void st_drop(const wchar_t *f) {
    size_t n = wcslen(f) + 2; HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + n * 2); DROPFILES *d = GlobalLock(g);
    d->pFiles = sizeof *d; d->fWide = TRUE; wcscpy((wchar_t *)(d + 1), f); GlobalUnlock(g); SendMessageW(g_wnd, WM_DROPFILES, (WPARAM)g, 0); st_pump();
}
static void CALLBACK st_run(HWND w, UINT m, UINT_PTR id, DWORD t) {
    (void)m; (void)t; if (g_busy || !g_ncards) return;
    KillTimer(w, id); wchar_t f[PATHLEN]; const wchar_t *img = _wgetenv(L"ST_IMG");
    st_out(L"cards %d records %d last %d dpi %d", g_ncards, g_card->records, g_card->last_full, g_dpi);
    st_state(L"start"); st_drop(img); st_state(L"dropped image");
    st_pick(1); st_state(L"locked"); st_pick(40); st_state(L"incomplete"); st_pick(13); st_state(L"empty"); st_click(B_CLR); st_pick(6); st_state(L"pick 6");
    st_click(B_REN); text(T_REN, L"Trinity X"); st_click(B_REN); text(T_REN, L"A game with name"); st_answer = IDNO; st_click(B_REN); st_state(L"rename: no");
    text(T_REN, L"A game with name"); st_answer = IDYES; SetFocus(ctl(T_REN)); SendMessageW(g_wnd, WM_COMMAND, IDOK, 0); st_pump(); st_state(L"rename: yes (enter)");
    st_pick(9); st_answer = IDNO; st_click(B_CLR); st_state(L"clear: no"); st_answer = IDYES; st_click(B_CLR); st_state(L"clear: yes");
    st_click(B_FREE); st_state(L"free"); st_click(B_WR); st_state(L"written"); st_pick(10); st_answer = IDNO; st_click(B_WR); st_state(L"overwrite: no");
    text(T_NAME, L""); st_click(B_WR); st_pick(6);
    st_snap(_wgetenv(L"ST_PIC")); SetWindowPos(g_wnd, NULL, 0, 0, 10, 10, SWP_NOMOVE | SWP_NOZORDER); st_pump(); fmt(f, PATHLEN, L"%ls.small.bmp", _wgetenv(L"ST_PIC")); st_snap(f);
    fmt(f, PATHLEN, L"%ls.hdf", _wgetenv(L"ST_PIC")); DeleteFileW(f); SetTimer(g_wnd, 2, 1500, st_mid); begin(1); show_progress(1); int bk = backup_card(g_card, f); show_progress(0); end(bk); KillTimer(g_wnd, 2); st_out(L"backup_card %d", bk);
    fmt(f, PATHLEN, L"%ls\\card.hdf", g_work); CopyFileW(f, _wgetenv(L"ST_AFTER"), FALSE);
    st_out(L"done"); SendMessageW(w, WM_CLOSE, 0, 0);
}
static void selftest_setup(void) {
    wchar_t t[PATHLEN]; g_disk_info = st_disk; fmt(g_samdisk, PATHLEN, L"%ls", _wgetenv(L"ST_SAMDISK"));
    fmt(t, PATHLEN, L"%ls\\card.hdf", g_work); CopyFileW(_wgetenv(L"ST_CARD"), t, FALSE); SetTimer(g_wnd, 1, 300, st_run);
}
