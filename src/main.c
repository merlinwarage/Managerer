/* main.c - Managerer main window: sidebar, package list, console. */
#include "app.h"
#include <richedit.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#define CLASS_NAME L"ManagererMain"
#define T_ANIM 1
#define T_LOG  2

enum { H_NONE, H_MGR, H_ADD, H_GEAR, H_MISSING, H_BTN, H_CHIP, H_CHECKUPD, H_COL, H_HDRCHECK, H_LIST,
       H_PKG_SB, H_SIDE_SB, H_CON_TOGGLE, H_SPLIT, H_SIDELIST };
enum { A_INSTALL = 1, A_UPDATEALL, A_CLEAN, A_MORE, A_REFRESH, A_SETPATH, A_WEBSITE, A_RETRY,
       A_UPDATE_SEL, A_REMOVE_SEL, A_INFO_SEL, A_COPY_SEL, A_CLEAR_SEL, A_CANCEL, A_COPYLOG, A_CLEARLOG };

/* menu ids */
enum { IDM_REBUILD = 100, IDM_EXTRA = 110, IDM_CHECKUPD = 130, IDM_OPENFOLDER, IDM_OPENEXE, IDM_EXPORT, IDM_IMPORT,
       IDM_COPYALL, IDM_ADMIN, IDM_SETPATH, IDM_EDITCUSTOM, IDM_DUPLICATE, IDM_DELETECUSTOM, IDM_WEBSITE, IDM_REFRESH,
       IDM_S_AUTOCHECK = 200, IDM_S_SHOWMISSING, IDM_S_CONFIRM, IDM_S_REDETECT, IDM_S_LOADALL, IDM_S_ADDCUSTOM,
       IDM_S_OPENINI, IDM_S_ABOUT,
       IDM_R_UPDATE = 300, IDM_R_REMOVE, IDM_R_INFO, IDM_R_COPY, IDM_R_COPYVER, IDM_R_FOLDER };

typedef struct { RECT rc; int id, param; } Hit;
typedef struct { int type, mgr, y, h; const WCHAR *cat; } SItem;
typedef struct { int kind; WCHAR *text; } LogLine;

static HWND g_hwnd, g_hSearch, g_hFilter, g_hConsole;
static Gfx  g_gfx;
static HBRUSH g_brInput;
static int  g_W, g_H;
static int  g_cur = -1;

static int *g_view, g_nview, g_capview;
static int  g_sortCol, g_sortDesc, g_onlyOutdated;
static BOOL g_hasDetails;
static int  g_anchor = -1, g_focus = -1, g_hoverRow = -1;
static BOOL g_kbd;

static float g_pkgScroll, g_pkgTarget, g_sideScroll, g_sideTarget, g_selAnim;
static int  g_pkgContentH, g_sideContentH;

static Hit  g_hits[800];
static int  g_nhits;
static int  g_hotId, g_hotParam;
static int  g_drag, g_dragY;
static float g_dragScroll;
static int  g_dragH;
static BOOL g_animOn;

static SItem g_si[256];
static int  g_nsi, g_hidden;

static Job *g_running, *g_qHead, *g_qTail;
static int  g_nqueries;
static WCHAR g_status[300];
static int  g_statusKind;           /* LOG_OK / LOG_FAIL / 0 */

static LogLine *g_log;
static int  g_nlog, g_caplog;

/* layout rectangles */
static RECT rSide, rAdd, rSearch, rSideList, rSideFoot, rHeader, rToolbar, rFilter, rColHdr, rList, rSelBar, rConHdr, rConBody;

/* ------------------------------------------------------------------ */
static Manager *cur(void) { return (g_cur >= 0 && g_cur < g_nmgrs) ? &g_mgrs[g_cur] : NULL; }
static void redraw(void) { InvalidateRect(g_hwnd, NULL, FALSE); }
static int  row_h(void) { return S(36); }
static BOOL is_hot(int id, int param) { return g_hotId == id && g_hotParam == param; }

static void add_hit(int l, int t, int r, int b, int id, int param)
{
    if (g_nhits >= 800) return;
    SetRect(&g_hits[g_nhits].rc, l, t, r, b);
    g_hits[g_nhits].id = id;
    g_hits[g_nhits].param = param;
    g_nhits++;
}

static Hit *hit_at(int x, int y)
{
    POINT pt = { x, y };
    for (int i = g_nhits - 1; i >= 0; i--) if (PtInRect(&g_hits[i].rc, pt)) return &g_hits[i];
    return NULL;
}

static int sel_count(void)
{
    Manager *m = cur();
    int n = 0;
    if (m) for (int i = 0; i < m->pkgs.count; i++) n += m->pkgs.items[i].sel != 0;
    return n;
}

static void anim_start(void)
{
    if (!g_animOn) { SetTimer(g_hwnd, T_ANIM, 15, NULL); g_animOn = TRUE; }
}

/* ------------------------------------------------------------------ */
/* logging                                                             */
static void log_line(int kind, const WCHAR *s)
{
    if (g_nlog == g_caplog) { g_caplog = g_caplog ? g_caplog * 2 : 256; g_log = xrealloc(g_log, (size_t)g_caplog * sizeof(LogLine)); }
    g_log[g_nlog].kind = kind;
    g_log[g_nlog].text = xwcsdup(s);
    g_nlog++;
    SetTimer(g_hwnd, T_LOG, 40, NULL);
}

static void logfmt(int kind, const WCHAR *fmt, ...)
{
    WCHAR b[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(b, 1024, _TRUNCATE, fmt, ap);
    va_end(ap);
    log_line(kind, b);
}

static COLORREF log_color(int k)
{
    switch (k) {
    case LOG_ERR:  return RGB(236, 160, 120);
    case LOG_META: return RGB(156, 148, 255);
    case LOG_OK:   return C_GREEN;
    case LOG_FAIL: return C_RED;
    default:       return RGB(200, 200, 208);
    }
}

static void log_flush(void)
{
    KillTimer(g_hwnd, T_LOG);
    if (!g_nlog || !g_hConsole) return;
    SCROLLINFO si = { sizeof si, SIF_ALL };
    GetScrollInfo(g_hConsole, SB_VERT, &si);
    BOOL atBottom = si.nMax <= (int)si.nPage || si.nPos + (int)si.nPage >= si.nMax - 4;
    SendMessageW(g_hConsole, WM_SETREDRAW, FALSE, 0);
    GETTEXTLENGTHEX gl = { GTL_NUMCHARS, 1200 };
    LONG len = (LONG)SendMessageW(g_hConsole, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
    if (len > 600000) {
        CHARRANGE cr = { 0, 300000 };
        SendMessageW(g_hConsole, EM_EXSETSEL, 0, (LPARAM)&cr);
        SendMessageW(g_hConsole, EM_REPLACESEL, FALSE, (LPARAM)L"");
    }
    for (int i = 0; i < g_nlog; i++) {
        len = (LONG)SendMessageW(g_hConsole, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
        CHARRANGE cr = { len, len };
        SendMessageW(g_hConsole, EM_EXSETSEL, 0, (LPARAM)&cr);
        CHARFORMAT2W cf = { 0 };
        cf.cbSize = sizeof cf;
        cf.dwMask = CFM_COLOR | CFM_BOLD;
        cf.crTextColor = log_color(g_log[i].kind);
        cf.dwEffects = (g_log[i].kind == LOG_META || g_log[i].kind == LOG_OK || g_log[i].kind == LOG_FAIL) ? CFE_BOLD : 0;
        SendMessageW(g_hConsole, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        WBuf b = { 0 };
        if (len > 0) wb_add(&b, L"\r");
        wb_add(&b, g_log[i].text);
        SendMessageW(g_hConsole, EM_REPLACESEL, FALSE, (LPARAM)b.s);
        wb_free(&b);
        free(g_log[i].text);
    }
    g_nlog = 0;
    SendMessageW(g_hConsole, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hConsole, NULL, TRUE);
    if (atBottom) SendMessageW(g_hConsole, WM_VSCROLL, SB_BOTTOM, 0);
}

/* ------------------------------------------------------------------ */
/* layout                                                              */
static void layout(void)
{
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    g_W = rc.right;
    g_H = rc.bottom;
    int sw = S(264);
    SetRect(&rSide, 0, 0, sw, g_H);
    SetRect(&rAdd, S(14), S(74), sw - S(14), S(74) + S(40));
    SetRect(&rSearch, S(14), S(126), sw - S(14), S(126) + S(36));
    SetRect(&rSideList, 0, S(174), sw, g_H - S(48));
    SetRect(&rSideFoot, 0, g_H - S(48), sw, g_H);

    int L = sw;
    SetRect(&rHeader, L, 0, g_W, S(76));
    SetRect(&rToolbar, L, S(76), g_W, S(76) + S(56));
    int fw = S(320);
    if (fw > (g_W - L) / 3) fw = (g_W - L) / 3;
    SetRect(&rFilter, L + S(24), rToolbar.top + S(10), L + S(24) + fw, rToolbar.top + S(46));
    int conBody = g_set.consoleOpen ? g_set.consoleH : 0;
    int maxCon = g_H - S(320);
    if (conBody > maxCon) conBody = maxCon > S(80) ? maxCon : S(80);
    if (g_set.consoleOpen && conBody < S(80)) conBody = S(80);
    SetRect(&rConBody, L, g_H - conBody, g_W, g_H);
    SetRect(&rConHdr, L, rConBody.top - S(38), g_W, rConBody.top);
    int selH = (int)(S(58) * g_selAnim + 0.5f);
    SetRect(&rSelBar, L, rConHdr.top - selH, g_W, rConHdr.top);
    SetRect(&rColHdr, L, rToolbar.bottom, g_W, rToolbar.bottom + S(32));
    SetRect(&rList, L, rColHdr.bottom, g_W, rSelBar.top);

    /* child controls */
    HDWP dw = BeginDeferWindowPos(3);
    TEXTMETRICW tm;
    HDC dc = GetDC(g_hwnd);
    HGDIOBJ o = SelectObject(dc, F.ui);
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, o);
    ReleaseDC(g_hwnd, dc);
    int eh = tm.tmHeight + S(2);
    dw = DeferWindowPos(dw, g_hSearch, NULL, rSearch.left + S(34), rSearch.top + (S(36) - eh) / 2,
                        rSearch.right - rSearch.left - S(44), eh, SWP_NOZORDER | SWP_NOACTIVATE);
    dw = DeferWindowPos(dw, g_hFilter, NULL, rFilter.left + S(34), rFilter.top + (S(36) - eh) / 2,
                        rFilter.right - rFilter.left - S(44), eh, SWP_NOZORDER | SWP_NOACTIVATE);
    if (g_set.consoleOpen)
        dw = DeferWindowPos(dw, g_hConsole, NULL, rConBody.left + S(16), rConBody.top + S(4),
                            rConBody.right - rConBody.left - S(20), rConBody.bottom - rConBody.top - S(8),
                            SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else
        dw = DeferWindowPos(dw, g_hConsole, NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE);
    EndDeferWindowPos(dw);
    redraw();
}

/* ------------------------------------------------------------------ */
/* view (filtered + sorted package indices)                            */
static Manager *s_sortM;

static int cmp_view(const void *a, const void *b)
{
    Package *p = &s_sortM->pkgs.items[*(const int *)a], *q = &s_sortM->pkgs.items[*(const int *)b];
    int r = 0;
    switch (g_sortCol) {
    case 1: r = StrCmpLogicalW(p->version, q->version); break;
    case 2: r = (int)pkg_outdated(q) - (int)pkg_outdated(p); break;
    case 3: r = _wcsicmp(p->desc[0] ? p->desc : p->id, q->desc[0] ? q->desc : q->id); break;
    }
    if (!r) r = _wcsicmp(p->name, q->name);
    if (!r) r = StrCmpLogicalW(p->version, q->version);
    return g_sortDesc ? -r : r;
}

static void clamp_pkg_scroll(void)
{
    int viewH = rList.bottom - rList.top;
    float maxS = (float)(g_pkgContentH - viewH);
    if (maxS < 0) maxS = 0;
    if (g_pkgTarget > maxS) g_pkgTarget = maxS;
    if (g_pkgTarget < 0) g_pkgTarget = 0;
    if (g_pkgScroll > maxS) g_pkgScroll = maxS;
    if (g_pkgScroll < 0) g_pkgScroll = 0;
}

static void rebuild_view(void)
{
    Manager *m = cur();
    g_nview = 0;
    g_hasDetails = FALSE;
    if (m) {
        if (g_capview < m->pkgs.count) { g_capview = m->pkgs.count + 64; g_view = xrealloc(g_view, (size_t)g_capview * sizeof(int)); }
        WCHAR filt[256];
        GetWindowTextW(g_hFilter, filt, 256);
        WCHAR *f = wtrim(filt);
        for (int i = 0; i < m->pkgs.count; i++) {
            Package *p = &m->pkgs.items[i];
            if (g_onlyOutdated && !pkg_outdated(p)) continue;
            if (*f && !StrStrIW(p->name, f) && !StrStrIW(p->id, f) && !StrStrIW(p->desc, f)) continue;
            g_view[g_nview++] = i;
            if (p->desc[0] || p->loc[0] || _wcsicmp(p->id, p->name)) g_hasDetails = TRUE;
        }
        s_sortM = m;
        qsort(g_view, (size_t)g_nview, sizeof(int), cmp_view);
    }
    if (g_focus >= g_nview) g_focus = g_nview - 1;
    if (g_anchor >= g_nview) g_anchor = -1;
    g_pkgContentH = g_nview * row_h() + S(8);
    clamp_pkg_scroll();
    anim_start();
    redraw();
}

static void apply_outdated(Manager *m)
{
    if (m->outChecked)
        for (int i = 0; i < m->pkgs.count; i++) {
            Package *p = &m->pkgs.items[i];
            Package *o = pkglist_find(&m->outdated, p->id);
            if (!o) o = pkglist_find(&m->outdated, p->name);
            if (o && o->latest[0]) { free(p->latest); p->latest = xwcsdup(o->latest); }
            else if (!(m->parser == P_TABLE && p->latest[0])) { free(p->latest); p->latest = xwcsdup(p->version); }
        }
    int n = 0;
    for (int i = 0; i < m->pkgs.count; i++) n += pkg_outdated(&m->pkgs.items[i]);
    m->outdatedCount = n;
}

/* ------------------------------------------------------------------ */
/* jobs                                                                */
static void start_query(int mi, int kind)
{
    Manager *m = &g_mgrs[mi];
    WCHAR title[200];
    _snwprintf_s(title, 200, _TRUNCATE, L"%s %s", m->name, kind == JK_LIST ? L"list" : kind == JK_OUTDATED ? L"updates" : L"query");
    Job *j = job_new(kind, mi, title);
    if (kind == JK_VERSION) {
        if (!m->cmd[C_VERSION] || !m->exe[0]) { job_free(j); m->verLoaded = TRUE; return; }
        job_add_tpl(j, m, m->cmd[C_VERSION]);
        m->verLoading = TRUE;
    } else if (kind == JK_LIST) {
        j->parser = m->parser;
        j->listGen = ++m->listGen;
        if (parser_is_fs(m->parser)) copy_str(j->fsRoot, MAX_PATH, m->root);
        else if (m->cmd[C_LIST]) job_add_tpl(j, m, m->cmd[C_LIST]);
        else { job_free(j); m->loaded = TRUE; return; }
        m->loading = TRUE;
    } else if (kind == JK_OUTDATED) {
        if (!m->cmd[C_OUTDATED]) { job_free(j); return; }
        j->parser = m->outParser;
        job_add_tpl(j, m, m->cmd[C_OUTDATED]);
        m->outLoading = TRUE;
    } else if (kind == JK_ROOT) {
        if (!m->cmd[C_ROOT]) { job_free(j); return; }
        job_add_tpl(j, m, m->cmd[C_ROOT]);
    }
    g_nqueries++;
    job_start(j);
    anim_start();
    redraw();
}

static void load_manager(int mi, BOOL force)
{
    Manager *m = &g_mgrs[mi];
    if (!m->found) return;
    if (!m->verLoaded && !m->verLoading) start_query(mi, JK_VERSION);
    if (force || (!m->loaded && !m->loading)) start_query(mi, JK_LIST);
}

static void set_status(int kind, const WCHAR *s)
{
    g_statusKind = kind;
    copy_str(g_status, 300, s);
    redraw();
}

static void start_next_action(void)
{
    if (g_running || !g_qHead) return;
    g_running = g_qHead;
    g_qHead = g_qHead->next;
    if (!g_qHead) g_qTail = NULL;
    log_line(LOG_META, L"");
    logfmt(LOG_META, L"\x2500\x2500 %s", g_running->title);
    job_start(g_running);
    anim_start();
    redraw();
}

static void open_console(void)
{
    if (!g_set.consoleOpen) { g_set.consoleOpen = 1; layout(); }
}

static void queue_action(int mi, const WCHAR *tpl, const Target *t, int nt, const WCHAR *title, BOOL refresh)
{
    Manager *m = &g_mgrs[mi];
    int n = 0;
    WCHAR **cmds = mgr_expand(m, tpl, t, nt, &n);
    if (!cmds || !n) { message_box(g_hwnd, L"Nothing to run", L"This action needs at least one package."); return; }
    Job *j = job_new(JK_ACTION, mi, title);
    job_add_cmds(j, cmds, n);
    BOOL native = TRUE;
    for (int i = 0; i < j->ncmds; i++) if (j->cmds[i][0] != '@') native = FALSE;
    j->elevate = m->admin && !native;
    j->refreshAfter = refresh;
    if (g_qTail) g_qTail->next = j; else g_qHead = j;
    g_qTail = j;
    open_console();
    if (g_running) logfmt(LOG_META, L"Queued: %s", title);
    start_next_action();
}

static void on_job_done(Job *j)
{
    int mi = mgr_index(j->mgrId);
    Manager *m = mi >= 0 ? &g_mgrs[mi] : NULL;
    double secs = (double)(j->t1 - j->t0) / 1000.0;
    if (j->kind != JK_ACTION) g_nqueries--;

    if (j->kind == JK_ACTION) {
        g_running = NULL;
        BOOL ok = j->exitCode == 0 && !j->cancelled;
        WCHAR s[300];
        if (j->cancelled) _snwprintf_s(s, 300, _TRUNCATE, L"Cancelled: %s", j->title);
        else if (ok) _snwprintf_s(s, 300, _TRUNCATE, L"Done: %s (%.1f s)", j->title, secs);
        else _snwprintf_s(s, 300, _TRUNCATE, L"Failed: %s (exit code %ld, %.1f s)", j->title, (long)j->exitCode, secs);
        log_line(ok ? LOG_OK : LOG_FAIL, s);
        set_status(ok ? LOG_OK : LOG_FAIL, s);
        if (!ok && !j->cancelled) {
            WCHAR *e = j->err ? bytes_to_wide(j->err, j->errLen) : NULL;
            const WCHAR *hint = diagnose(e);
            if (!hint && j->text) hint = diagnose(j->text);
            if (hint) logfmt(LOG_META, L"Hint: %s", hint);
            free(e);
        }
        if (m && j->refreshAfter && !j->cancelled) {
            for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
            m->verLoaded = FALSE;
            load_manager(mi, TRUE);
        }
        if (!ok) MessageBeep(MB_ICONWARNING);
        FLASHWINFO fw = { sizeof fw, g_hwnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0 };
        FlashWindowEx(&fw);
        job_free(j);
        start_next_action();
        redraw();
        return;
    }
    if (!m) { job_free(j); return; }

    if (j->kind == JK_VERSION) {
        m->verLoading = FALSE;
        m->verLoaded = TRUE;
        WCHAR *e = j->err ? bytes_to_wide(j->err, j->errLen) : NULL;
        m->version[0] = 0;
        /* a failing version command means the tool is broken; never take a
         * "version" out of an error message (it may be node's, python's, ...) */
        BOOL bad = j->exitCode != 0 && !j->cancelled;
        WCHAR *t = j->text && !is_blank(j->text) ? j->text : (bad ? NULL : e);
        if (t) { strip_ansi(t); extract_version(t, m->version, 48); }
        m->broken = bad && !m->version[0];
        if (m->broken) {
            m->errHint = diagnose(e);
            if (!m->errHint) m->errHint = diagnose(j->text);
            logfmt(LOG_FAIL, L"%s does not run (exit code %ld).%s%s", m->name, (long)j->exitCode,
                   m->errHint ? L" Hint: " : L"", m->errHint ? m->errHint : L"");
        }
        free(e);
    } else if (j->kind == JK_LIST) {
        if (j->listGen != m->listGen) { job_free(j); return; }
        m->loading = FALSE;
        m->loaded = TRUE;
        m->loadTime = GetTickCount64();
        free(m->error);
        m->error = NULL;
        BOOL failed = j->result.count == 0 && (j->exitCode != 0 || j->cancelled) && !parser_is_fs(j->parser);
        /* keep selection across reloads */
        PkgList old = m->pkgs;
        m->pkgs = j->result;
        memset(&j->result, 0, sizeof j->result);
        for (int i = 0; i < m->pkgs.count; i++) {
            Package *o = pkglist_find(&old, m->pkgs.items[i].id);
            if (o && o->sel) m->pkgs.items[i].sel = TRUE;
            if (o && !m->pkgs.items[i].latest[0] && o->latest[0] && !m->outChecked) { free(m->pkgs.items[i].latest); m->pkgs.items[i].latest = xwcsdup(o->latest); }
        }
        pkglist_clear(&old);
        if (failed) {
            WCHAR *err = j->err ? bytes_to_wide(j->err, j->errLen) : NULL;
            if (err) { normalize_cr(err); strip_ansi(err); }
            WBuf b = { 0 };
            wb_add(&b, err && !is_blank(err) ? wtrim(err) : (j->text && !is_blank(j->text) ? j->text : L""));
            if (!b.len) { WCHAR t[64]; _snwprintf_s(t, 64, _TRUNCATE, L"The command exited with code %ld.", (long)j->exitCode); wb_add(&b, t); }
            if (b.len > 1500) { b.s[1500] = 0; b.len = 1500; }
            m->error = b.s;
            const WCHAR *h = diagnose(m->error);
            if (h || !m->broken) m->errHint = h;   /* else keep the version job's hint */
            free(err);
            logfmt(LOG_FAIL, L"%s: could not read the package list (exit %ld)", m->name, (long)j->exitCode);
        } else {
            logfmt(LOG_META, L"%s: %d packages (%.1f s)", m->name, m->pkgs.count, secs);
        }
        apply_outdated(m);
        if (!failed && m->cmd[C_OUTDATED] && !m->outLoading && (g_set.autoCheck || m->outChecked))
            start_query(mi, JK_OUTDATED);
        if (mi == g_cur) rebuild_view();
    } else if (j->kind == JK_OUTDATED) {
        m->outLoading = FALSE;
        if (!j->cancelled) {
            pkglist_clear(&m->outdated);
            m->outdated = j->result;
            memset(&j->result, 0, sizeof j->result);
            m->outChecked = TRUE;
            m->outTime = GetTickCount64();
            apply_outdated(m);
            if (m->outdated.count == 0 && j->exitCode != 0 && j->errLen) {
                WCHAR *err = bytes_to_wide(j->err, j->errLen);
                strip_ansi(err);
                WCHAR *t = wtrim(err);
                if (wcslen(t) > 400) t[400] = 0;
                logfmt(LOG_ERR, L"%s update check: %s", m->name, t);
                free(err);
            } else {
                logfmt(LOG_META, L"%s: %d update%s available (%.1f s)", m->name, m->outdatedCount, m->outdatedCount == 1 ? L"" : L"s", secs);
            }
        }
        if (mi == g_cur) rebuild_view();
    } else if (j->kind == JK_ROOT) {
        WCHAR *t = j->text ? j->text : L"";
        normalize_cr(t);
        WCHAR *ctx = NULL, *found = NULL;
        for (WCHAR *ln = wcstok_s(t, L"\n", &ctx); ln; ln = wcstok_s(NULL, L"\n", &ctx)) {
            ln = wtrim(ln);
            if (*ln && dir_exists(ln)) { found = ln; break; }
        }
        if (found) ShellExecuteW(g_hwnd, L"open", found, NULL, NULL, SW_SHOWNORMAL);
        else logfmt(LOG_ERR, L"%s: could not determine the packages folder.", m->name);
    }
    job_free(j);
    redraw();
}

/* ------------------------------------------------------------------ */
/* selection helpers                                                   */
static Target *selected_targets(int *n)
{
    Manager *m = cur();
    *n = 0;
    if (!m) return NULL;
    Target *t = xcalloc((size_t)m->pkgs.count + 1, sizeof(Target));
    for (int i = 0; i < m->pkgs.count; i++)
        if (m->pkgs.items[i].sel) { t[*n].id = m->pkgs.items[i].id; t[*n].loc = m->pkgs.items[i].loc; (*n)++; }
    return t;
}

static void names_text(const Target *t, int n, WBuf *b, int max)
{
    for (int i = 0; i < n && i < max; i++) { wb_add(b, L"\n\x2022 "); wb_add(b, t[i].id); }
    if (n > max) { WCHAR s[64]; _snwprintf_s(s, 64, _TRUNCATE, L"\n\x2026 and %d more", n - max); wb_add(b, s); }
}

static void title_for(WCHAR *out, Manager *m, const WCHAR *verb, const Target *t, int n)
{
    if (n == 1) _snwprintf_s(out, 200, _TRUNCATE, L"%s \x00B7 %s %s", m->name, verb, t[0].id);
    else if (n > 1) _snwprintf_s(out, 200, _TRUNCATE, L"%s \x00B7 %s %d packages", m->name, verb, n);
    else _snwprintf_s(out, 200, _TRUNCATE, L"%s \x00B7 %s", m->name, verb);
}

/* ------------------------------------------------------------------ */
/* actions                                                             */
static void select_manager(int mi);

static void do_update_selected(void)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_UPDATE]) return;
    int n;
    Target *t = selected_targets(&n);
    if (n) { WCHAR ti[200]; title_for(ti, m, L"Update", t, n); queue_action(g_cur, m->cmd[C_UPDATE], t, n, ti, TRUE); }
    free(t);
}

static void do_remove_selected(void)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_REMOVE]) return;
    int n;
    Target *t = selected_targets(&n);
    if (!n) { free(t); return; }
    BOOL native = m->cmd[C_REMOVE][0] == '@';
    if (g_set.confirmRemove || native) {
        WBuf b = { 0 };
        WCHAR head[200];
        _snwprintf_s(head, 200, _TRUNCATE, native ? L"These folders will be deleted from disk:" : L"%s will uninstall:", m->name);
        wb_add(&b, head);
        names_text(t, n, &b, 12);
        WCHAR ti[100];
        _snwprintf_s(ti, 100, _TRUNCATE, L"Remove %d package%s?", n, n == 1 ? L"" : L"s");
        BOOL ok = confirm_box(g_hwnd, ti, b.s, L"Remove", TRUE);
        wb_free(&b);
        if (!ok) { free(t); return; }
    }
    WCHAR ti[200];
    title_for(ti, m, L"Remove", t, n);
    queue_action(g_cur, m->cmd[C_REMOVE], t, n, ti, TRUE);
    free(t);
}

static void do_info_selected(void)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_INFO]) return;
    int n;
    Target *t = selected_targets(&n);
    if (!n && g_focus >= 0 && g_focus < g_nview) {
        Package *p = &m->pkgs.items[g_view[g_focus]];
        t[0].id = p->id; t[0].loc = p->loc; n = 1;
    }
    if (n > 5) n = 5;
    if (n) { WCHAR ti[200]; title_for(ti, m, L"Info", t, n); queue_action(g_cur, m->cmd[C_INFO], t, n, ti, FALSE); }
    free(t);
}

static void copy_selected(BOOL withVer)
{
    Manager *m = cur();
    if (!m) return;
    WBuf b = { 0 };
    for (int i = 0; i < m->pkgs.count; i++) {
        Package *p = &m->pkgs.items[i];
        if (!p->sel) continue;
        if (b.len) wb_add(&b, L"\r\n");
        wb_add(&b, p->id);
        if (withVer && p->version[0]) { wb_add(&b, L" "); wb_add(&b, p->version); }
    }
    if (b.len) { clipboard_set(g_hwnd, b.s); set_status(LOG_OK, L"Copied to clipboard."); }
    wb_free(&b);
}

static void clear_selection(void)
{
    Manager *m = cur();
    if (m) for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
    g_anchor = -1;
    anim_start();
    redraw();
}

/* Split user input into package ids (whitespace, commas, new lines). */
static Target *split_targets(WCHAR *text, int *n)
{
    *n = 0;
    Target *t = xcalloc(wcslen(text) / 2 + 2, sizeof(Target));
    WCHAR *ctx = NULL;
    for (WCHAR *tok = wcstok_s(text, L" \t\r\n,", &ctx); tok; tok = wcstok_s(NULL, L" \t\r\n,", &ctx)) {
        if (*tok == '#') { wcstok_s(NULL, L"\n", &ctx); continue; }
        t[(*n)++].id = tok;
    }
    return t;
}

static void install_search(Form *f)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_SEARCH]) return;
    WCHAR buf[2048];
    copy_str(buf, 2048, f->f[0].value);
    int n;
    Target *t = split_targets(buf, &n);
    if (n) { WCHAR ti[200]; title_for(ti, m, L"Search", t, n); queue_action(g_cur, m->cmd[C_SEARCH], t, n, ti, FALSE); }
    else MessageBeep(MB_ICONWARNING);
    free(t);
}

static void do_install(void)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_INSTALL]) return;
    FormField ff[1] = { 0 };
    ff[0].type = FF_MULTI;
    ff[0].label = L"Packages";
    WCHAR desc[400];
    _snwprintf_s(desc, 400, _TRUNCATE, L"Separate packages with spaces or new lines.%s%s%s",
                 m->hint ? L" Example: " : L"", m->hint ? m->hint : L"",
                 m->cmd[C_SEARCH] ? L"\nUse Search to look them up in the registry first (results appear in the output panel)." : L"");
    ff[0].desc = desc;
    ff[0].mono = TRUE;
    ff[0].required = TRUE;
    WCHAR title[120], sub[400];
    _snwprintf_s(title, 120, _TRUNCATE, L"Install with %s", m->name);
    command_preview(m, m->cmd[C_INSTALL], sub, 400);
    Form f = { 0 };
    f.title = title;
    f.subtitle = sub;
    f.okText = L"Install";
    f.extraText = m->cmd[C_SEARCH] ? L"Search" : NULL;
    f.onExtra = install_search;
    f.f = ff;
    f.n = 1;
    f.width = 600;
    if (form_run(g_hwnd, &f) != IDOK) return;
    int n;
    Target *t = split_targets(ff[0].value, &n);
    if (n) { WCHAR ti[200]; title_for(ti, m, L"Install", t, n); queue_action(g_cur, m->cmd[C_INSTALL], t, n, ti, TRUE); }
    free(t);
}

/* Update the outdated packages whose step to the latest version is at most
 * maxLevel (UL_PATCH / UL_MINOR). Each one goes through the manager's normal
 * update command, which installs the latest version: correct here because the
 * latest version is within the chosen step. */
static void update_by_level(int maxLevel)
{
    Manager *m = cur();
    if (!m || !m->cmd[C_UPDATE]) return;
    Target *t = xcalloc((size_t)m->pkgs.count + 1, sizeof(Target));
    WBuf list = { 0 };
    int n = 0, skipped = 0;
    for (int i = 0; i < m->pkgs.count; i++) {
        Package *p = &m->pkgs.items[i];
        int l = pkg_update_level(p);
        if (!l) continue;
        if (l > maxLevel) { skipped++; continue; }
        if (n < 12) {
            WCHAR s[300];
            _snwprintf_s(s, 300, _TRUNCATE, L"\n\x2022 %s   %s \x2192 %s", p->name, p->version, p->latest);
            wb_add(&list, s);
        }
        t[n].id = p->id; t[n].loc = p->loc; n++;
    }
    const WCHAR *what = maxLevel == UL_PATCH ? L"patch" : L"minor or patch";
    if (!n) {
        WCHAR msg[200];
        _snwprintf_s(msg, 200, _TRUNCATE, L"No package has a %s update. %d bigger update%s available.",
                     what, skipped, skipped == 1 ? L" is" : L"s are");
        message_box(g_hwnd, L"Nothing to update", msg);
        wb_free(&list); free(t);
        return;
    }
    WBuf b = { 0 };
    WCHAR s[200];
    _snwprintf_s(s, 200, _TRUNCATE, L"%d package%s with a %s update will be updated:", n, n == 1 ? L"" : L"s", what);
    wb_add(&b, s);
    wb_add(&b, list.s);
    if (n > 12) { _snwprintf_s(s, 200, _TRUNCATE, L"\n\x2026 and %d more", n - 12); wb_add(&b, s); }
    if (skipped) {
        _snwprintf_s(s, 200, _TRUNCATE, L"\n\n%d update%s with a bigger version step %s skipped.",
                     skipped, skipped == 1 ? L"" : L"s", skipped == 1 ? L"is" : L"are");
        wb_add(&b, s);
    }
    WCHAR ti[200];
    _snwprintf_s(ti, 200, _TRUNCATE, maxLevel == UL_PATCH ? L"Install patch updates?" : L"Install minor and patch updates?");
    if (confirm_box(g_hwnd, ti, b.s, L"Update", FALSE)) {
        title_for(ti, m, maxLevel == UL_PATCH ? L"Patch update" : L"Minor update", t, n);
        queue_action(g_cur, m->cmd[C_UPDATE], t, n, ti, TRUE);
    }
    wb_free(&b); wb_free(&list); free(t);
}

static void do_update_all_now(void);

/* Update all button: a menu to choose how far to update, when the manager
 * can update single packages and report their latest versions. */
static void do_update_all(int x, int y)
{
    Manager *m = cur();
    if (!m) return;
    if (!m->cmd[C_UPDATE] || !m->cmd[C_OUTDATED]) { do_update_all_now(); return; }
    int cnt[4] = { 0 };
    for (int i = 0; i < m->pkgs.count; i++) cnt[pkg_update_level(&m->pkgs.items[i])]++;
    int minor = cnt[UL_PATCH] + cnt[UL_MINOR], all = minor + cnt[UL_MAJOR];
    BOOL known = m->outChecked && !m->outLoading;
    enum { U_ALL = 1, U_MINOR, U_PATCH, U_CHECK };
    HMENU mn = CreatePopupMenu();
    WCHAR s[120];
    if (known) _snwprintf_s(s, 120, _TRUNCATE, L"All updates, including major\t%d", all);
    else copy_str(s, 120, L"All updates");
    AppendMenuW(mn, MF_STRING, U_ALL, s);
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    _snwprintf_s(s, 120, _TRUNCATE, known ? L"Minor and patch only (no major)\t%d" : L"Minor and patch only (no major)", minor);
    AppendMenuW(mn, MF_STRING | (known && minor ? 0 : MF_GRAYED), U_MINOR, s);
    _snwprintf_s(s, 120, _TRUNCATE, known ? L"Patch only (bug fixes)\t%d" : L"Patch only (bug fixes)", cnt[UL_PATCH]);
    AppendMenuW(mn, MF_STRING | (known && cnt[UL_PATCH] ? 0 : MF_GRAYED), U_PATCH, s);
    if (!known) {
        AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
        AppendMenuW(mn, MF_STRING | (m->outLoading ? MF_GRAYED : 0), U_CHECK,
                    m->outLoading ? L"Checking for updates\x2026" : L"Check for updates first");
    }
    POINT pt = { x, y };
    ClientToScreen(g_hwnd, &pt);
    int cmd = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(mn);
    switch (cmd) {
    case U_ALL: do_update_all_now(); break;
    case U_MINOR: update_by_level(UL_MINOR); break;
    case U_PATCH: update_by_level(UL_PATCH); break;
    case U_CHECK: start_query(g_cur, JK_OUTDATED); break;
    }
}

static void do_update_all_now(void)
{
    Manager *m = cur();
    if (!m) return;
    WCHAR ti[200];
    if (m->cmd[C_UPDATEALL]) {
        title_for(ti, m, L"Update all", NULL, 0);
        queue_action(g_cur, m->cmd[C_UPDATEALL], NULL, 0, ti, TRUE);
        return;
    }
    if (!m->cmd[C_UPDATE] || !m->pkgs.count) return;
    BOOL outdatedOnly = m->outChecked;
    Target *t = xcalloc((size_t)m->pkgs.count + 1, sizeof(Target));
    int n = 0;
    for (int i = 0; i < m->pkgs.count; i++) {
        Package *p = &m->pkgs.items[i];
        if (outdatedOnly && !pkg_outdated(p)) continue;
        t[n].id = p->id; t[n].loc = p->loc; n++;
    }
    if (!n) { free(t); message_box(g_hwnd, L"Everything is up to date", L"No package has a newer version."); return; }
    WCHAR msg[300];
    if (outdatedOnly)
        _snwprintf_s(msg, 300, _TRUNCATE, L"%d outdated package%s will be updated one by one.", n, n == 1 ? L"" : L"s");
    else
        _snwprintf_s(msg, 300, _TRUNCATE, L"Updates have not been checked for %s, so all %d packages will be updated "
                                          L"to their latest version, one by one.", m->name, n);
    if (confirm_box(g_hwnd, L"Update all packages?", msg, L"Update", FALSE)) {
        title_for(ti, m, L"Update", t, n);
        queue_action(g_cur, m->cmd[C_UPDATE], t, n, ti, TRUE);
    }
    free(t);
}

static void do_clean(BOOL rebuild)
{
    Manager *m = cur();
    if (!m) return;
    const WCHAR *cmd = m->cmd[rebuild ? C_REBUILD : C_CLEAN];
    if (!cmd) return;
    const WCHAR *label = rebuild ? (m->rebuildLabel ? m->rebuildLabel : L"Verify cache") : (m->cleanLabel ? m->cleanLabel : L"Clear cache");
    if (!rebuild) {
        WCHAR msg[700], *shown = NULL;
        int n = 0;
        WCHAR **v = mgr_expand(m, cmd, NULL, 0, &n);
        shown = n ? v[0] : (WCHAR *)cmd;
        _snwprintf_s(msg, 700, _TRUNCATE, L"%s\n\nCommand:\n%s", cmd[0] == '@' ? L"The folder and everything in it will be deleted. Packages will be downloaded again when needed."
                                                                       : L"Cached downloads will be removed. Packages will be downloaded again when needed.", shown);
        free_strv(v, n);
        WCHAR ti[120];
        _snwprintf_s(ti, 120, _TRUNCATE, L"%s?", label);
        if (!confirm_box(g_hwnd, ti, msg, label, TRUE)) return;
    }
    WCHAR ti[200];
    title_for(ti, m, label, NULL, 0);
    queue_action(g_cur, cmd, NULL, 0, ti, TRUE);
}

static void do_set_path(int mi)
{
    Manager *m = &g_mgrs[mi];
    FormField ff[2] = { 0 };
    WCHAR note[MAX_PATH + 100];
    _snwprintf_s(note, MAX_PATH + 100, _TRUNCATE, L"Detected: %s", m->exe[0] ? m->exe : L"nothing (not found on PATH or in the usual folders)");
    ff[0].type = FF_NOTE;
    ff[0].desc = note;
    ff[1].type = FF_PATH;
    ff[1].label = L"Executable";
    ff[1].desc = L"Full path to the program (.exe, .cmd or .bat). Leave empty to detect it automatically.";
    ff[1].mono = TRUE;
    ff[1].cue = L"C:\\path\\to\\tool.exe";
    copy_str(ff[1].value, 2048, m->override_);
    WCHAR title[120];
    _snwprintf_s(title, 120, _TRUNCATE, L"%s executable", m->name);
    Form f = { 0 };
    f.title = title;
    f.okText = L"Save";
    f.f = ff;
    f.n = 2;
    if (form_run(g_hwnd, &f) != IDOK) return;
    WCHAR *v = wtrim(ff[1].value);
    if (*v == '"') { v++; WCHAR *q = wcschr(v, '"'); if (q) *q = 0; }
    if (*v) {
        WCHAR *e = expand_env(v);
        BOOL ok = file_exists(e);
        free(e);
        if (!ok) { message_box(g_hwnd, L"File not found", v); return; }
    }
    copy_str(m->override_, MAX_PATH, v);
    config_save_manager(m);
    mgr_detect(m);
    m->loaded = m->verLoaded = FALSE;
    m->version[0] = 0;
    m->outChecked = FALSE;
    pkglist_clear(&m->outdated);
    select_manager(mi);
}

/* ---------- custom managers ---------- */
static const WCHAR *const PARSER_NAMES[] = { L"Auto-detect", L"JSON", L"Table (header + dashes)", L"Text lines", L"First word per line", L"Go binaries" };
static const int PARSER_KIND[] = { P_AUTO, P_JSON, P_TABLE, P_TEXT, P_WORDS, P_GO };
enum { CF_NOTE, CF_TEMPLATE, CF_NAME, CF_CAT, CF_EXE, CF_LIST, CF_PARSER, CF_VERSION, CF_OUTDATED, CF_OUTPARSER,
       CF_INSTALL, CF_REMOVE, CF_UPDATE, CF_UPDATEALL, CF_CLEAN, CF_REBUILD, CF_INFO, CF_SEARCH, CF_ADMIN, CF_N };
static const int CF_CMD[CF_N] = { [CF_LIST] = C_LIST + 1, [CF_VERSION] = C_VERSION + 1, [CF_OUTDATED] = C_OUTDATED + 1,
    [CF_INSTALL] = C_INSTALL + 1, [CF_REMOVE] = C_REMOVE + 1, [CF_UPDATE] = C_UPDATE + 1, [CF_UPDATEALL] = C_UPDATEALL + 1,
    [CF_CLEAN] = C_CLEAN + 1, [CF_REBUILD] = C_REBUILD + 1, [CF_INFO] = C_INFO + 1, [CF_SEARCH] = C_SEARCH + 1 };
static int s_tplIdx[64];
static const WCHAR *s_tplNames[64];
static int s_ntpl;

static int parser_combo(int p)
{
    for (int i = 0; i < 6; i++) if (PARSER_KIND[i] == p) return i;
    return 0;
}

static void prefill_from(Form *f, Manager *b)
{
    form_set_text(f, CF_NAME, b->name);
    form_set_text(f, CF_CAT, b->custom ? b->cat : L"Custom");
    WCHAR exe[MAX_PATH] = L"";
    if (b->exe[0]) copy_str(exe, MAX_PATH, b->exe);
    else if (b->exePaths) { copy_str(exe, MAX_PATH, b->exePaths); WCHAR *s = wcschr(exe, ';'); if (s) *s = 0; }
    else if (b->exeNames) { copy_str(exe, MAX_PATH, b->exeNames); WCHAR *s = wcschr(exe, ';'); if (s) *s = 0; }
    form_set_text(f, CF_EXE, exe);
    for (int i = 0; i < CF_N; i++) if (CF_CMD[i]) form_set_text(f, i, b->cmd[CF_CMD[i] - 1]);
    f->f[CF_PARSER].sel = parser_combo(b->parser);
    f->f[CF_OUTPARSER].sel = parser_combo(b->outParser);
    if (f->f[CF_PARSER].h) SendMessageW(f->f[CF_PARSER].h, CB_SETCURSEL, f->f[CF_PARSER].sel, 0);
    if (f->f[CF_OUTPARSER].h) SendMessageW(f->f[CF_OUTPARSER].h, CB_SETCURSEL, f->f[CF_OUTPARSER].sel, 0);
    f->f[CF_ADMIN].on = b->admin;
    if (f->pane) InvalidateRect(f->pane, NULL, FALSE);
}

static void custom_change(Form *f, int i)
{
    if (i != CF_TEMPLATE || f->f[i].sel <= 0) return;
    prefill_from(f, &g_mgrs[s_tplIdx[f->f[i].sel]]);
}

static void edit_custom(int editIdx, int fromIdx)
{
    Manager *em = editIdx >= 0 ? &g_mgrs[editIdx] : NULL;
    s_ntpl = 0;
    s_tplNames[s_ntpl] = L"Blank";
    s_tplIdx[s_ntpl++] = -1;
    int preSel = 0;
    for (int i = 0; i < mgr_builtin_count() && s_ntpl < 64; i++) {
        if (parser_is_fs(g_mgrs[i].parser)) continue;
        if (i == fromIdx) preSel = s_ntpl;
        s_tplNames[s_ntpl] = g_mgrs[i].name;
        s_tplIdx[s_ntpl++] = i;
    }
    static FormField ff[CF_N];
    memset(ff, 0, sizeof ff);
    ff[CF_NOTE].type = FF_NOTE;
    ff[CF_NOTE].desc = L"Commands run through cmd.exe. Placeholders: {exe} = executable, {pkgs} = all selected packages in one "
                       L"command, {pkg} = one command per package, {pkg@latest}, {loc} = package folder, {root} = cache folder. "
                       L"Start a command with @rmdir or @del to delete a folder or file natively. Empty commands hide their button.";
    ff[CF_TEMPLATE] = (FormField){ .type = FF_COMBO, .label = L"Start from", .desc = L"Copy the commands of a built-in manager.",
                                   .options = s_tplNames, .nopt = s_ntpl, .sel = preSel };
    ff[CF_NAME] = (FormField){ .type = FF_TEXT, .label = L"Name", .required = TRUE, .cue = L"My tool" };
    ff[CF_CAT] = (FormField){ .type = FF_TEXT, .label = L"Group", .desc = L"Sidebar group: JavaScript, Python, JVM & .NET, Languages, System or Custom." };
    copy_str(ff[CF_CAT].value, 2048, L"Custom");
    ff[CF_EXE] = (FormField){ .type = FF_PATH, .label = L"Executable", .desc = L"A full path, or a program name found on PATH.", .mono = TRUE, .required = TRUE };
    ff[CF_LIST] = (FormField){ .type = FF_TEXT, .label = L"List packages", .desc = L"Prints the installed packages.", .mono = TRUE, .required = TRUE, .cue = L"{exe} list --global" };
    ff[CF_PARSER] = (FormField){ .type = FF_COMBO, .label = L"List output format", .desc = L"Auto-detect handles JSON, tables and \"name version\" lines.",
                                 .options = PARSER_NAMES, .nopt = 6 };
    ff[CF_VERSION] = (FormField){ .type = FF_TEXT, .label = L"Version", .mono = TRUE, .cue = L"{exe} --version" };
    ff[CF_OUTDATED] = (FormField){ .type = FF_TEXT, .label = L"Check updates", .desc = L"Prints outdated packages with their latest version.", .mono = TRUE, .cue = L"{exe} outdated --global" };
    ff[CF_OUTPARSER] = (FormField){ .type = FF_COMBO, .label = L"Updates output format", .options = PARSER_NAMES, .nopt = 6 };
    ff[CF_INSTALL] = (FormField){ .type = FF_TEXT, .label = L"Install", .mono = TRUE, .cue = L"{exe} install --global {pkgs}" };
    ff[CF_REMOVE] = (FormField){ .type = FF_TEXT, .label = L"Remove", .mono = TRUE, .cue = L"{exe} uninstall --global {pkgs}" };
    ff[CF_UPDATE] = (FormField){ .type = FF_TEXT, .label = L"Update", .mono = TRUE, .cue = L"{exe} update --global {pkgs}" };
    ff[CF_UPDATEALL] = (FormField){ .type = FF_TEXT, .label = L"Update all", .mono = TRUE };
    ff[CF_CLEAN] = (FormField){ .type = FF_TEXT, .label = L"Clear cache", .mono = TRUE };
    ff[CF_REBUILD] = (FormField){ .type = FF_TEXT, .label = L"Rebuild / verify cache", .mono = TRUE };
    ff[CF_INFO] = (FormField){ .type = FF_TEXT, .label = L"Package info", .mono = TRUE, .cue = L"{exe} info {pkg}" };
    ff[CF_SEARCH] = (FormField){ .type = FF_TEXT, .label = L"Search registry", .mono = TRUE, .cue = L"{exe} search {pkgs}" };
    ff[CF_ADMIN] = (FormField){ .type = FF_TOGGLE, .label = L"Run actions as administrator", .desc = L"Install, remove, update and cache commands ask for elevation (UAC)." };

    Form f = { 0 };
    f.title = em ? L"Edit custom manager" : L"Add a package manager";
    f.okText = em ? L"Save" : L"Add manager";
    f.f = ff;
    f.n = CF_N;
    f.width = 680;
    f.maxPct = 60;          /* long form: scrolls instead of filling the screen */
    f.onChange = custom_change;

    if (em) {
        /* prefill text values before the controls exist */
        copy_str(ff[CF_NAME].value, 2048, em->name);
        copy_str(ff[CF_CAT].value, 2048, em->cat);
        copy_str(ff[CF_EXE].value, 2048, em->exePaths ? em->exePaths : em->exeNames);
        for (int i = 0; i < CF_N; i++) if (CF_CMD[i]) copy_str(ff[i].value, 2048, em->cmd[CF_CMD[i] - 1]);
        ff[CF_PARSER].sel = parser_combo(em->parser);
        ff[CF_OUTPARSER].sel = parser_combo(em->outParser);
        ff[CF_ADMIN].on = em->admin;
    } else if (fromIdx >= 0) {
        Manager *b = &g_mgrs[fromIdx];
        WCHAR nm[200];
        _snwprintf_s(nm, 200, _TRUNCATE, L"%s (custom)", b->name);
        copy_str(ff[CF_NAME].value, 2048, nm);
        WCHAR exe[MAX_PATH] = L"";
        if (b->exe[0]) copy_str(exe, MAX_PATH, b->exe);
        else if (b->exeNames) { copy_str(exe, MAX_PATH, b->exeNames); WCHAR *s = wcschr(exe, ';'); if (s) *s = 0; }
        copy_str(ff[CF_EXE].value, 2048, exe);
        for (int i = 0; i < CF_N; i++) if (CF_CMD[i]) copy_str(ff[i].value, 2048, b->cmd[CF_CMD[i] - 1]);
        ff[CF_PARSER].sel = parser_combo(b->parser);
        ff[CF_OUTPARSER].sel = parser_combo(b->outParser);
        ff[CF_ADMIN].on = b->admin;
    }
    if (form_run(g_hwnd, &f) != IDOK) return;

    Manager *m = em;
    if (!m) {
        m = mgr_add_custom();
        if (!m) { message_box(g_hwnd, L"Limit reached", L"Up to 64 custom managers are supported."); return; }
        WCHAR id[64];
        int k = 0;
        for (WCHAR *p = ff[CF_NAME].value; *p && k < 40; p++) if (iswalnum(*p)) id[k++] = (WCHAR)towlower(*p);
        id[k] = 0;
        if (!k) copy_str(id, 64, L"custom");
        WCHAR uid[64];
        copy_str(uid, 64, id);
        for (int n = 2; mgr_index(uid) >= 0 && mgr_index(uid) != (int)(m - g_mgrs); n++) _snwprintf_s(uid, 64, _TRUNCATE, L"%s%d", id, n);
        m->id = xwcsdup(uid);
        WCHAR bd[3] = { (WCHAR)towlower(ff[CF_NAME].value[0]), ff[CF_NAME].value[1] ? (WCHAR)towlower(ff[CF_NAME].value[1]) : 0, 0 };
        m->badge = xwcsdup(bd);
    }
    mgr_set(&m->name, wtrim(ff[CF_NAME].value));
    mgr_set(&m->cat, is_blank(ff[CF_CAT].value) ? L"Custom" : wtrim(ff[CF_CAT].value));
    unsigned h = 2166136261u;
    for (const WCHAR *p = m->name; *p; p++) h = (h ^ *p) * 16777619u;
    m->color = RGB(80 + (h & 0x7F), 80 + ((h >> 8) & 0x7F), 80 + ((h >> 16) & 0x7F));
    WCHAR *exe = wtrim(ff[CF_EXE].value);
    if (*exe == '"') { exe++; WCHAR *q = wcschr(exe, '"'); if (q) *q = 0; }
    mgr_set(&m->exePaths, NULL);
    mgr_set(&m->exeNames, NULL);
    if (wcschr(exe, '\\') || wcschr(exe, '/')) mgr_set(&m->exePaths, exe); else mgr_set(&m->exeNames, exe);
    for (int i = 0; i < CF_N; i++) if (CF_CMD[i]) mgr_set(&m->cmd[CF_CMD[i] - 1], wtrim(ff[i].value));
    m->parser = PARSER_KIND[ff[CF_PARSER].sel >= 0 && ff[CF_PARSER].sel < 6 ? ff[CF_PARSER].sel : 0];
    m->outParser = PARSER_KIND[ff[CF_OUTPARSER].sel >= 0 && ff[CF_OUTPARSER].sel < 6 ? ff[CF_OUTPARSER].sel : 0];
    m->admin = ff[CF_ADMIN].on;
    config_save_manager(m);
    mgr_detect(m);
    m->loaded = m->verLoaded = m->outChecked = FALSE;
    m->version[0] = 0;
    pkglist_clear(&m->pkgs);
    pkglist_clear(&m->outdated);
    select_manager((int)(m - g_mgrs));
}

static void delete_custom(int mi)
{
    Manager *m = &g_mgrs[mi];
    if (!m->custom) return;
    WCHAR msg[300];
    _snwprintf_s(msg, 300, _TRUNCATE, L"\"%s\" will be removed from Managerer. Installed packages are not touched.", m->name);
    if (!confirm_box(g_hwnd, L"Delete custom manager?", msg, L"Delete", TRUE)) return;
    config_delete_custom(m->id);
    mgr_remove(mi);
    if (g_cur == mi) g_cur = -1;
    else if (g_cur > mi) g_cur--;
    if (g_cur < 0) for (int i = 0; i < g_nmgrs; i++) if (g_mgrs[i].found) { select_manager(i); break; }
    rebuild_view();
}

/* ---------- export / import ---------- */
static void do_export(int mi)
{
    Manager *m = &g_mgrs[mi];
    WCHAR file[MAX_PATH];
    _snwprintf_s(file, MAX_PATH, _TRUNCATE, L"%s-packages.txt", m->id);
    OPENFILENAMEW of = { sizeof of };
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files\0*.*\0";
    of.lpstrFile = file;
    of.nMaxFile = MAX_PATH;
    of.lpstrDefExt = L"txt";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetSaveFileNameW(&of)) return;
    WBuf b = { 0 };
    SYSTEMTIME st;
    GetLocalTime(&st);
    WCHAR hdr[300];
    _snwprintf_s(hdr, 300, _TRUNCATE, L"# Managerer export: %s, %04d-%02d-%02d\r\n# <package id>\t<version>\r\n",
                 m->name, st.wYear, st.wMonth, st.wDay);
    wb_add(&b, hdr);
    for (int i = 0; i < m->pkgs.count; i++) {
        wb_add(&b, m->pkgs.items[i].id);
        wb_add(&b, L"\t");
        wb_add(&b, m->pkgs.items[i].version);
        wb_add(&b, L"\r\n");
    }
    BOOL ok = write_file_utf8(file, b.s ? b.s : L"");
    wb_free(&b);
    WCHAR s[MAX_PATH + 60];
    _snwprintf_s(s, MAX_PATH + 60, _TRUNCATE, ok ? L"Exported %d packages to %s" : L"Could not write %s", m->pkgs.count, file);
    if (!ok) _snwprintf_s(s, MAX_PATH + 60, _TRUNCATE, L"Could not write %s", file);
    set_status(ok ? LOG_OK : LOG_FAIL, s);
    log_line(ok ? LOG_OK : LOG_FAIL, s);
}

static void do_import(int mi)
{
    Manager *m = &g_mgrs[mi];
    if (!m->cmd[C_INSTALL]) return;
    WCHAR file[MAX_PATH] = L"";
    OPENFILENAMEW of = { sizeof of };
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = L"Package lists (*.txt)\0*.txt\0All files\0*.*\0";
    of.lpstrFile = file;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&of)) return;
    WCHAR *text = read_file_utf(file);
    if (!text) { message_box(g_hwnd, L"Could not read the file", file); return; }
    /* one package per line: first word, comments with # */
    Target *t = xcalloc(wcslen(text) / 2 + 2, sizeof(Target));
    int n = 0;
    WCHAR *ctx = NULL;
    for (WCHAR *ln = wcstok_s(text, L"\r\n", &ctx); ln; ln = wcstok_s(NULL, L"\r\n", &ctx)) {
        ln = wtrim(ln);
        if (!*ln || *ln == '#') continue;
        WCHAR *sp = ln;
        while (*sp && !iswspace(*sp)) sp++;
        *sp = 0;
        if (!pkglist_find(&m->pkgs, ln)) t[n++].id = ln;
    }
    if (!n) { message_box(g_hwnd, L"Nothing to install", L"Every package in the file is already installed."); }
    else {
        WBuf b = { 0 };
        wb_add(&b, L"These packages are not installed yet:");
        names_text(t, n, &b, 15);
        WCHAR ti[100];
        _snwprintf_s(ti, 100, _TRUNCATE, L"Install %d package%s?", n, n == 1 ? L"" : L"s");
        if (confirm_box(g_hwnd, ti, b.s, L"Install", FALSE)) {
            WCHAR tt[200];
            title_for(tt, m, L"Install", t, n);
            queue_action(mi, m->cmd[C_INSTALL], t, n, tt, TRUE);
        }
        wb_free(&b);
    }
    free(t);
    free(text);
}

static void open_folder(int mi)
{
    Manager *m = &g_mgrs[mi];
    if (m->root[0]) ShellExecuteW(g_hwnd, L"open", m->root, NULL, NULL, SW_SHOWNORMAL);
    else if (m->cmd[C_ROOT]) start_query(mi, JK_ROOT);
}

static void show_exe(int mi)
{
    Manager *m = &g_mgrs[mi];
    if (!m->exe[0]) return;
    WCHAR args[MAX_PATH + 20];
    _snwprintf_s(args, MAX_PATH + 20, _TRUNCATE, L"/select,\"%s\"", m->exe);
    ShellExecuteW(g_hwnd, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
}

/* ------------------------------------------------------------------ */
/* menus                                                               */
static void manager_menu(int mi, int x, int y)
{
    Manager *m = &g_mgrs[mi];
    HMENU mn = CreatePopupMenu();
    UINT dis = m->found ? 0 : MF_GRAYED;
    AppendMenuW(mn, MF_STRING | dis, IDM_REFRESH, L"Refresh\tF5");
    if (m->cmd[C_OUTDATED]) AppendMenuW(mn, MF_STRING | dis, IDM_CHECKUPD, L"Check for updates");
    if (m->cmd[C_REBUILD]) AppendMenuW(mn, MF_STRING | dis, IDM_REBUILD, m->rebuildLabel ? m->rebuildLabel : L"Verify cache");
    for (int i = 0; i < m->nextra; i++) AppendMenuW(mn, MF_STRING | dis, IDM_EXTRA + i, m->extra[i].label);
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    if (m->root[0] || m->cmd[C_ROOT]) AppendMenuW(mn, MF_STRING | dis, IDM_OPENFOLDER, L"Open packages folder");
    if (m->exe[0]) AppendMenuW(mn, MF_STRING, IDM_OPENEXE, L"Show executable in Explorer");
    AppendMenuW(mn, MF_STRING | (m->pkgs.count ? 0 : MF_GRAYED), IDM_EXPORT, L"Export package list\x2026");
    if (m->cmd[C_INSTALL]) AppendMenuW(mn, MF_STRING | dis, IDM_IMPORT, L"Install from list file\x2026");
    AppendMenuW(mn, MF_STRING | (m->pkgs.count ? 0 : MF_GRAYED), IDM_COPYALL, L"Copy all package names");
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    AppendMenuW(mn, MF_STRING | (m->admin ? MF_CHECKED : 0), IDM_ADMIN, L"Run actions as administrator");
    AppendMenuW(mn, MF_STRING, IDM_SETPATH, L"Set executable path\x2026");
    if (m->custom) {
        AppendMenuW(mn, MF_STRING, IDM_EDITCUSTOM, L"Edit manager\x2026");
        AppendMenuW(mn, MF_STRING, IDM_DELETECUSTOM, L"Delete manager");
    } else if (!parser_is_fs(m->parser)) {
        AppendMenuW(mn, MF_STRING, IDM_DUPLICATE, L"Duplicate as custom manager\x2026");
    }
    if (m->url) { AppendMenuW(mn, MF_SEPARATOR, 0, NULL); AppendMenuW(mn, MF_STRING, IDM_WEBSITE, L"Open website"); }
    POINT pt = { x, y };
    ClientToScreen(g_hwnd, &pt);
    int cmd = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(mn);
    if (!cmd) return;
    if (mi != g_cur && cmd != IDM_WEBSITE && cmd != IDM_OPENEXE) select_manager(mi);
    switch (cmd) {
    case IDM_REFRESH: m->verLoaded = FALSE; load_manager(mi, TRUE); break;
    case IDM_CHECKUPD: if (!m->outLoading) start_query(mi, JK_OUTDATED); break;
    case IDM_REBUILD: do_clean(TRUE); break;
    case IDM_OPENFOLDER: open_folder(mi); break;
    case IDM_OPENEXE: show_exe(mi); break;
    case IDM_EXPORT: do_export(mi); break;
    case IDM_IMPORT: do_import(mi); break;
    case IDM_COPYALL: {
        WBuf b = { 0 };
        for (int i = 0; i < m->pkgs.count; i++) { if (b.len) wb_add(&b, L"\r\n"); wb_add(&b, m->pkgs.items[i].id); }
        if (b.len) clipboard_set(g_hwnd, b.s);
        wb_free(&b);
        set_status(LOG_OK, L"Copied all package names.");
        break;
    }
    case IDM_ADMIN: m->admin = !m->admin; config_save_manager(m); break;
    case IDM_SETPATH: do_set_path(mi); break;
    case IDM_EDITCUSTOM: edit_custom(mi, -1); break;
    case IDM_DUPLICATE: edit_custom(-1, mi); break;
    case IDM_DELETECUSTOM: delete_custom(mi); break;
    case IDM_WEBSITE: ShellExecuteW(g_hwnd, L"open", m->url, NULL, NULL, SW_SHOWNORMAL); break;
    default:
        if (cmd >= IDM_EXTRA && cmd < IDM_EXTRA + m->nextra) {
            ExtraAction *xa = &m->extra[cmd - IDM_EXTRA];
            WCHAR ti[200];
            title_for(ti, m, xa->label, NULL, 0);
            queue_action(mi, xa->cmd, NULL, 0, ti, FALSE);
        }
    }
    redraw();
}

static void select_manager(int mi);

static void settings_menu(int x, int y)
{
    HMENU mn = CreatePopupMenu();
    AppendMenuW(mn, MF_STRING | (g_set.autoCheck ? MF_CHECKED : 0), IDM_S_AUTOCHECK, L"Check for updates automatically");
    AppendMenuW(mn, MF_STRING | (g_set.showMissing ? MF_CHECKED : 0), IDM_S_SHOWMISSING, L"Show managers that are not installed");
    AppendMenuW(mn, MF_STRING | (g_set.confirmRemove ? MF_CHECKED : 0), IDM_S_CONFIRM, L"Confirm before removing packages");
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    AppendMenuW(mn, MF_STRING, IDM_S_REDETECT, L"Re-detect package managers");
    AppendMenuW(mn, MF_STRING, IDM_S_LOADALL, L"Load all installed managers");
    AppendMenuW(mn, MF_STRING, IDM_S_ADDCUSTOM, L"Add custom manager\x2026");
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    AppendMenuW(mn, MF_STRING, IDM_S_OPENINI, L"Open settings file");
    AppendMenuW(mn, MF_STRING, IDM_S_ABOUT, L"About Managerer");
    POINT pt = { x, y };
    ClientToScreen(g_hwnd, &pt);
    int cmd = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(mn);
    switch (cmd) {
    case IDM_S_AUTOCHECK: g_set.autoCheck = !g_set.autoCheck; break;
    case IDM_S_SHOWMISSING: g_set.showMissing = !g_set.showMissing; break;
    case IDM_S_CONFIRM: g_set.confirmRemove = !g_set.confirmRemove; break;
    case IDM_S_REDETECT: {
        mgr_detect_all();
        int n = 0;
        for (int i = 0; i < g_nmgrs; i++) n += g_mgrs[i].found;
        WCHAR s[100];
        _snwprintf_s(s, 100, _TRUNCATE, L"Found %d package managers.", n);
        set_status(LOG_OK, s);
        if (g_cur >= 0) load_manager(g_cur, FALSE);
        break;
    }
    case IDM_S_LOADALL:
        for (int i = 0; i < g_nmgrs; i++) if (g_mgrs[i].found && !g_mgrs[i].loaded) load_manager(i, FALSE);
        break;
    case IDM_S_ADDCUSTOM: edit_custom(-1, -1); break;
    case IDM_S_OPENINI: ShellExecuteW(g_hwnd, L"open", L"notepad.exe", g_iniPath, NULL, SW_SHOWNORMAL); break;
    case IDM_S_ABOUT:
        message_box(g_hwnd, L"Managerer " APP_VERSION,
                    L"One place for the package managers on this PC: global packages, updates and caches.\n\n"
                    L"Native Win32, written in C with no third-party code.\n"
                    L"Settings: %APPDATA%\\Managerer\\managerer.ini\n\n"
                    L"Shortcuts: Ctrl+K search managers \x00B7 Ctrl+F filter \x00B7 F5 refresh \x00B7 Ctrl+I install \x00B7 "
                    L"Ctrl+U update selected \x00B7 Del remove \x00B7 Ctrl+A select all \x00B7 Ctrl+` output panel \x00B7 Alt+Up/Down switch manager");
        break;
    }
    config_save_settings();
    redraw();
}

static void row_menu(int x, int y)
{
    Manager *m = cur();
    if (!m) return;
    int n = sel_count();
    HMENU mn = CreatePopupMenu();
    if (m->cmd[C_UPDATE]) AppendMenuW(mn, MF_STRING, IDM_R_UPDATE, n > 1 ? L"Update selected\tCtrl+U" : L"Update\tCtrl+U");
    if (m->cmd[C_REMOVE]) AppendMenuW(mn, MF_STRING, IDM_R_REMOVE, n > 1 ? L"Remove selected\tDel" : L"Remove\tDel");
    if (m->cmd[C_INFO]) AppendMenuW(mn, MF_STRING, IDM_R_INFO, L"Show info\tEnter");
    AppendMenuW(mn, MF_SEPARATOR, 0, NULL);
    AppendMenuW(mn, MF_STRING, IDM_R_COPY, L"Copy name");
    AppendMenuW(mn, MF_STRING, IDM_R_COPYVER, L"Copy name and version");
    Package *fp = (g_focus >= 0 && g_focus < g_nview) ? &m->pkgs.items[g_view[g_focus]] : NULL;
    if (fp && fp->loc[0]) AppendMenuW(mn, MF_STRING, IDM_R_FOLDER, L"Open location");
    POINT pt = { x, y };
    ClientToScreen(g_hwnd, &pt);
    int cmd = TrackPopupMenu(mn, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(mn);
    switch (cmd) {
    case IDM_R_UPDATE: do_update_selected(); break;
    case IDM_R_REMOVE: do_remove_selected(); break;
    case IDM_R_INFO: do_info_selected(); break;
    case IDM_R_COPY: copy_selected(FALSE); break;
    case IDM_R_COPYVER: copy_selected(TRUE); break;
    case IDM_R_FOLDER:
        if (fp) {
            if (dir_exists(fp->loc)) ShellExecuteW(g_hwnd, L"open", fp->loc, NULL, NULL, SW_SHOWNORMAL);
            else { WCHAR a[MAX_PATH + 20]; _snwprintf_s(a, MAX_PATH + 20, _TRUNCATE, L"/select,\"%s\"", fp->loc); ShellExecuteW(g_hwnd, L"open", L"explorer.exe", a, NULL, SW_SHOWNORMAL); }
        }
        break;
    }
}

/* ------------------------------------------------------------------ */
/* sidebar model                                                       */
static int cat_of(const Manager *m)
{
    for (int c = 0; c < g_ncategories; c++) if (m->cat && !_wcsicmp(m->cat, g_categories[c])) return c;
    return g_ncategories - 1;
}

static void build_side(void)
{
    WCHAR q[128];
    GetWindowTextW(g_hSearch, q, 128);
    WCHAR *qs = wtrim(q);
    BOOL searching = *qs != 0;
    int y = S(4);
    g_nsi = 0;
    g_hidden = 0;
    for (int c = 0; c < g_ncategories; c++) {
        BOOL hdr = FALSE;
        for (int i = 0; i < g_nmgrs && g_nsi < 254; i++) {
            Manager *m = &g_mgrs[i];
            if (cat_of(m) != c) continue;
            if (searching) { if (!StrStrIW(m->name, qs) && !StrStrIW(m->id, qs)) continue; }
            else if (!m->found && !g_set.showMissing && i != g_cur) { g_hidden++; continue; }
            if (!hdr) {
                hdr = TRUE;
                g_si[g_nsi++] = (SItem){ 0, -1, y, S(30), g_categories[c] };
                y += S(30);
            }
            g_si[g_nsi++] = (SItem){ 1, i, y, S(36), NULL };
            y += S(36);
        }
    }
    g_sideContentH = y + S(8);
}

/* ------------------------------------------------------------------ */
/* painting                                                            */
static int btn_w(const WCHAR *label, WCHAR icon)
{
    if (!label) return S(34);
    int w = S(26) + gfx_text_w(label, F.ui);
    if (icon) w += S(16) + S(8);
    return w;
}

/* style: 0 ghost, 1 accent, 2 outlined, 3 danger */
static void draw_btn(int x, int y, int w, int h, const WCHAR *label, WCHAR icon, int style, BOOL hot)
{
    COLORREF fg = C_TEXT, ic = C_TEXT2;
    switch (style) {
    case 1: gfx_rrect(x, y, w, h, (float)S(8), hot ? C_ACCENT_HI : C_ACCENT, 255); fg = ic = C_WHITE; break;
    case 2: gfx_rrect_border(x, y, w, h, (float)S(8), hot ? C_SURFACE3 : C_SURFACE2, C_BORDER); break;
    case 3: gfx_rrect(x, y, w, h, (float)S(8), mix(C_BG, C_RED, hot ? 75 : 45), 255); fg = ic = RGB(255, 200, 200); break;
    default: if (hot) gfx_rrect(x, y, w, h, (float)S(8), C_SURFACE2, 255); break;
    }
    if (!label) { gfx_glyph(icon, x, y, w, h, F.icon, hot ? C_TEXT : C_TEXT2); return; }
    int cx = x + S(13);
    if (icon) { gfx_glyph(icon, cx, y, S(16), h, F.icon, ic); cx += S(24); }
    gfx_text(label, cx, y, x + w - cx, h, style == 1 ? F.uiBold : F.ui, fg, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
}

static void paint_sidebar(ULONGLONG now)
{
    int sw = rSide.right;
    gfx_fill(0, 0, sw, g_H, C_SIDE);
    gfx_fill(sw - S(1), 0, S(1), g_H, C_DIVIDER);

    /* title */
    gfx_text(APP_NAME, S(20), S(18), S(170), S(36), F.title, C_TEXT, DT_SINGLELINE | DT_VCENTER);
    int tw = gfx_text_w(APP_NAME, F.title);
    gfx_text(L"native", S(20) + tw + S(6), S(26), S(60), S(24), F.sm, C_ACCENT_HI, DT_SINGLELINE | DT_VCENTER);
    gfx_text(L"v" APP_VERSION, sw - S(80), S(26), S(64), S(24), F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

    /* add button */
    BOOL hot = is_hot(H_ADD, 0);
    gfx_rrect(rAdd.left, rAdd.top, rAdd.right - rAdd.left, rAdd.bottom - rAdd.top, (float)S(8), hot ? C_ACCENT_HI : C_ACCENT, 255);
    int lw = gfx_text_w(L"Add manager", F.uiBold) + S(24);
    int lx = (rAdd.left + rAdd.right - lw) / 2;
    gfx_glyph(IC_ADD, lx, rAdd.top, S(16), rAdd.bottom - rAdd.top, F.icon, C_WHITE);
    gfx_text(L"Add manager", lx + S(24), rAdd.top, lw, rAdd.bottom - rAdd.top, F.uiBold, C_WHITE, DT_SINGLELINE | DT_VCENTER);
    add_hit(rAdd.left, rAdd.top, rAdd.right, rAdd.bottom, H_ADD, 0);

    /* search */
    BOOL foc = GetFocus() == g_hSearch;
    gfx_rrect_border(rSearch.left, rSearch.top, rSearch.right - rSearch.left, rSearch.bottom - rSearch.top, (float)S(7),
                     C_SURFACE, foc ? C_ACCENT : C_BORDER);
    gfx_glyph(IC_SEARCH, rSearch.left + S(8), rSearch.top, S(20), rSearch.bottom - rSearch.top, F.iconSmall, C_TEXT3);

    /* list */
    build_side();
    int viewH = rSideList.bottom - rSideList.top;
    float maxS = (float)(g_sideContentH - viewH);
    if (maxS < 0) maxS = 0;
    if (g_sideTarget > maxS) g_sideTarget = maxS;
    if (g_sideScroll > maxS) g_sideScroll = maxS;
    gfx_clip(rSideList.left, rSideList.top, rSideList.right, rSideList.bottom);
    add_hit(rSideList.left, rSideList.top, rSideList.right, rSideList.bottom, H_SIDELIST, 0);
    int off = rSideList.top - (int)g_sideScroll;
    for (int k = 0; k < g_nsi; k++) {
        SItem *it = &g_si[k];
        int y = it->y + off;
        if (y + it->h < rSideList.top || y > rSideList.bottom) continue;
        if (it->type == 0) {
            WCHAR up[64];
            copy_str(up, 64, it->cat);
            CharUpperW(up);
            gfx_text(up, S(22), y + S(8), sw - S(40), S(20), F.tiny, C_TEXT3, DT_SINGLELINE | DT_VCENTER);
            continue;
        }
        Manager *m = &g_mgrs[it->mgr];
        BOOL sel = it->mgr == g_cur, hv = is_hot(H_MGR, it->mgr);
        int x = S(8), w = sw - S(16), h = it->h - S(2);
        if (sel) {
            gfx_rrect(x, y, w, h, (float)S(7), C_SURFACE2, 255);
            gfx_rrect(x, y + S(8), S(3), h - S(16), (S(3) / 2.f), C_ACCENT, 255);
        } else if (hv) gfx_rrect(x, y, w, h, (float)S(7), C_SURFACE, 255);
        int top = y + (h - S(22)) / 2;
        gfx_badge(S(20), top, S(22), m->badge, m->found ? m->color : mix(C_SIDE, m->color, 90));
        int right = x + w - S(10);
        if (m->loading || m->outLoading) {
            gfx_spinner(right - S(7), y + h / 2, S(6), C_TEXT2, now);
            right -= S(22);
        } else if (m->loaded && m->found) {
            WCHAR cnt[16];
            _snwprintf_s(cnt, 16, _TRUNCATE, L"%d", m->pkgs.count);
            int cw = gfx_text_w(cnt, F.sm);
            gfx_text(cnt, right - cw, y, cw, h, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER);
            right -= cw + S(8);
            if (m->outdatedCount > 0) {
                WCHAR up[16];
                _snwprintf_s(up, 16, _TRUNCATE, L"%d", m->outdatedCount);
                int pw = gfx_text_w(up, F.tiny) + S(14);
                int ph = S(18);
                gfx_rrect(right - pw, y + (h - ph) / 2, pw, ph, ph / 2.f, mix(C_SIDE, C_GREEN, 60), 255);
                gfx_text(up, right - pw, y + (h - ph) / 2, pw, ph, F.tiny, C_GREEN, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
                right -= pw + S(6);
            }
        } else if (!m->found) {
            gfx_text(L"not found", right - S(70), y, S(70), h, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            right -= S(76);
        }
        gfx_text(m->name, S(52), y, right - S(52), h, sel ? F.uiBold : F.ui, m->found ? C_TEXT : C_TEXT3,
                 DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        add_hit(x, y > rSideList.top ? y : rSideList.top, x + w, (y + h) < rSideList.bottom ? y + h : rSideList.bottom, H_MGR, it->mgr);
    }
    if (g_nsi == 0) gfx_text(L"No managers match.", S(22), rSideList.top + S(12), sw - S(40), S(24), F.ui, C_TEXT3, DT_SINGLELINE);
    /* scrollbar */
    if (g_sideContentH > viewH) {
        int th = viewH * viewH / g_sideContentH;
        if (th < S(30)) th = S(30);
        int ty = rSideList.top + (int)((viewH - th) * g_sideScroll / maxS);
        BOOL sh = is_hot(H_SIDE_SB, 0) || g_drag == 2;
        gfx_rrect(sw - S(sh ? 9 : 7), ty, S(sh ? 6 : 4), th, (float)S(3), sh ? C_TEXT3 : C_SURFACE3, 255);
        add_hit(sw - S(12), rSideList.top, sw, rSideList.bottom, H_SIDE_SB, 0);
    }
    gfx_noclip();

    /* footer */
    gfx_fill(0, rSideFoot.top, sw - S(1), S(1), C_DIVIDER);
    int fy = rSideFoot.top + S(7), fh = S(34);
    int gw = btn_w(L"Settings", IC_SETTINGS);
    draw_btn(S(10), fy, gw, fh, L"Settings", IC_SETTINGS, 0, is_hot(H_GEAR, 0));
    add_hit(S(10), fy, S(10) + gw, fy + fh, H_GEAR, 0);
    if (g_hidden || g_set.showMissing) {
        WCHAR t[48];
        if (g_set.showMissing) copy_str(t, 48, L"Hide missing");
        else _snwprintf_s(t, 48, _TRUNCATE, L"%d hidden", g_hidden);
        int pw = gfx_text_w(t, F.sm) + S(20), ph = S(24);
        int px = sw - S(14) - pw, py = rSideFoot.top + (S(48) - ph) / 2;
        BOOL h2 = is_hot(H_MISSING, 0);
        gfx_rrect_border(px, py, pw, ph, ph / 2.f, h2 ? C_SURFACE2 : C_SIDE, C_BORDER);
        gfx_text(t, px, py, pw, ph, F.sm, h2 ? C_TEXT : C_TEXT2, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        add_hit(px, py, px + pw, py + ph, H_MISSING, 0);
    }
}

static void col_layout(int *xs, int *ws, BOOL *showDet)
{
    int L = rList.left + S(24);
    xs[0] = L;                                  /* checkbox */
    int nameX = L + S(32);
    int avail = rList.right - S(28) - nameX;
    int verW = S(150), latW = S(160);
    int nameW = avail * 38 / 100;
    if (nameW < S(200)) nameW = S(200);
    *showDet = g_hasDetails && avail - nameW - verW - latW >= S(120);
    if (!*showDet) nameW = avail - verW - latW;
    if (nameW < S(120)) nameW = S(120);
    xs[1] = nameX;              ws[1] = nameW - S(12);
    xs[2] = nameX + nameW;      ws[2] = verW - S(12);
    xs[3] = xs[2] + verW;       ws[3] = latW - S(12);
    xs[4] = xs[3] + latW;       ws[4] = rList.right - S(28) - xs[4];
}

static void paint_empty(Manager *m, ULONGLONG now)
{
    int cx = (rList.left + rList.right) / 2, cy = rList.top + (rList.bottom - rList.top) / 2 - S(30);
    int w = S(460);
    if (!m) return;
    if (!m->found) {
        gfx_glyph(IC_WARN, cx - S(24), cy - S(70), S(48), S(48), F.iconLarge, C_TEXT3);
        WCHAR t[200];
        _snwprintf_s(t, 200, _TRUNCATE, L"%s was not found on this PC", m->name);
        gfx_text(t, cx - w / 2, cy - S(14), w, S(28), F.h1, C_TEXT, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        gfx_text(L"Install it, or point Managerer to its executable.", cx - w / 2, cy + S(16), w, S(22), F.ui, C_TEXT2,
                 DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        int b1 = btn_w(L"Set path\x2026", IC_FOLDER), b2 = m->url ? btn_w(L"Website", 0) : 0;
        int bx = cx - (b1 + (b2 ? b2 + S(10) : 0)) / 2, by = cy + S(56);
        draw_btn(bx, by, b1, S(36), L"Set path\x2026", IC_FOLDER, 1, is_hot(H_BTN, A_SETPATH));
        add_hit(bx, by, bx + b1, by + S(36), H_BTN, A_SETPATH);
        if (b2) {
            bx += b1 + S(10);
            draw_btn(bx, by, b2, S(36), L"Website", 0, 2, is_hot(H_BTN, A_WEBSITE));
            add_hit(bx, by, bx + b2, by + S(36), H_BTN, A_WEBSITE);
        }
        return;
    }
    if (m->loading && !m->pkgs.count) {
        gfx_spinner(cx, cy - S(20), S(14), C_ACCENT_HI, now);
        gfx_text(L"Loading packages\x2026", cx - w / 2, cy + S(6), w, S(24), F.ui, C_TEXT2, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        return;
    }
    if (m->error && !m->pkgs.count) {
        int ew = S(640);
        if (ew > rList.right - rList.left - S(48)) ew = rList.right - rList.left - S(48);
        int hh = 0;
        if (m->errHint) {                 /* hint card above the raw error */
            HDC mdc = GetDC(g_hwnd);
            HGDIOBJ o = SelectObject(mdc, F.ui);
            RECT mr = { 0, 0, ew - S(56), 0 };
            DrawTextW(mdc, m->errHint, -1, &mr, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
            SelectObject(mdc, o);
            ReleaseDC(g_hwnd, mdc);
            hh = mr.bottom + S(24);
            cy += hh / 2;
        }
        gfx_glyph(IC_WARN, cx - S(24), cy - S(90) - hh, S(48), S(48), F.iconLarge, C_RED);
        gfx_text(L"Could not read the package list", cx - w / 2, cy - S(36) - hh, w, S(28), F.h1, C_TEXT, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (m->errHint) {
            int hy = cy - hh - S(4);
            gfx_rrect(cx - ew / 2, hy, ew, hh - S(6), (float)S(8), mix(C_BG, C_ACCENT, 34), 255);
            gfx_rrect(cx - ew / 2, hy, S(3), hh - S(6), (float)S(1), C_ACCENT, 255);
            gfx_glyph(IC_INFO, cx - ew / 2 + S(14), hy + S(10), S(18), S(20), F.icon, C_ACCENT_HI);
            gfx_text(m->errHint, cx - ew / 2 + S(42), hy + S(10), ew - S(56), hh - S(18), F.ui, C_TEXT, DT_WORDBREAK);
        }
        gfx_rrect(cx - ew / 2, cy - S(2), ew, S(96), (float)S(8), C_CONSOLE, 255);
        gfx_text(m->error, cx - ew / 2 + S(12), cy + S(6), ew - S(24), S(80), F.mono, RGB(236, 160, 120), DT_WORDBREAK | DT_END_ELLIPSIS);
        int bw = btn_w(L"Retry", IC_REFRESH);
        draw_btn(cx - bw / 2, cy + S(106), bw, S(36), L"Retry", IC_REFRESH, 2, is_hot(H_BTN, A_RETRY));
        add_hit(cx - bw / 2, cy + S(106), cx + bw / 2, cy + S(142), H_BTN, A_RETRY);
        return;
    }
    if (!m->pkgs.count && m->loaded) {
        gfx_glyph(IC_DOWNLOAD, cx - S(24), cy - S(70), S(48), S(48), F.iconLarge, C_TEXT3);
        gfx_text(parser_is_fs(m->parser) ? L"The cache is empty" : L"No global packages installed", cx - w / 2, cy - S(14), w, S(28),
                 F.h1, C_TEXT, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (m->cmd[C_INSTALL]) {
            int bw = btn_w(L"Install packages", IC_ADD);
            draw_btn(cx - bw / 2, cy + S(30), bw, S(36), L"Install packages", IC_ADD, 1, is_hot(H_BTN, A_INSTALL));
            add_hit(cx - bw / 2, cy + S(30), cx + bw / 2, cy + S(66), H_BTN, A_INSTALL);
        }
        return;
    }
    if (m->pkgs.count && !g_nview) {
        WCHAR t[300], f[200];
        GetWindowTextW(g_hFilter, f, 200);
        if (g_onlyOutdated && !*f) copy_str(t, 300, m->outChecked ? L"Everything is up to date" : L"Updates have not been checked yet");
        else _snwprintf_s(t, 300, _TRUNCATE, L"No packages match \x201C%s\x201D", f);
        gfx_text(t, cx - w / 2, cy - S(14), w, S(28), F.h1, C_TEXT2, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    }
}

static void paint_content(ULONGLONG now)
{
    Manager *m = cur();
    int L = rHeader.left, R = g_W;
    gfx_fill(L, 0, R - L, g_H, C_BG);

    /* ---- header ---- */
    int bx = R - S(20), by = S(20), bh = S(36);
    if (m) {
        struct { const WCHAR *label; WCHAR icon; int act, style; BOOL show; } B[] = {
            { NULL, IC_REFRESH, A_REFRESH, 0, m->found },
            { L"More", IC_MORE, A_MORE, 0, TRUE },
            { m->cleanLabel ? m->cleanLabel : L"Clear cache", IC_DELETE, A_CLEAN, 0, m->found && m->cmd[C_CLEAN] },
            { L"Update all", IC_SYNC, A_UPDATEALL, 0, m->found && (m->cmd[C_UPDATEALL] || m->cmd[C_UPDATE]) && m->pkgs.count },
            { L"Install", IC_ADD, A_INSTALL, 1, m->found && m->cmd[C_INSTALL] },
        };
        for (int i = 0; i < 5; i++) {
            if (!B[i].show) continue;
            int w = btn_w(B[i].label, B[i].icon);
            bx -= w;
            draw_btn(bx, by, w, bh, B[i].label, B[i].icon, B[i].style, is_hot(H_BTN, B[i].act));
            add_hit(bx, by, bx + w, by + bh, H_BTN, B[i].act);
            bx -= S(6);
        }
        gfx_badge(L + S(24), S(20), S(36), m->badge, m->color);
        int nx = L + S(74), nmax = bx - nx - S(12);
        gfx_text(m->name, nx, S(12), nmax, S(30), F.h1, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        int sy = S(42), sx = nx;
        if (m->found) {
            if (m->version[0]) {
                WCHAR v[64];
                _snwprintf_s(v, 64, _TRUNCATE, L"v%s", m->version);
                int pw = gfx_text_w(v, F.tiny) + S(14);
                gfx_rrect(sx, sy + S(2), pw, S(18), (float)S(9), mix(C_BG, C_ACCENT, 50), 255);
                gfx_text(v, sx, sy + S(2), pw, S(18), F.tiny, RGB(200, 196, 255), DT_SINGLELINE | DT_VCENTER | DT_CENTER);
                sx += pw + S(8);
            } else if (m->verLoading) {
                gfx_spinner(sx + S(7), sy + S(11), S(5), C_TEXT3, now);
                sx += S(20);
            } else if (m->broken) {
                int pw = gfx_text_w(L"not working", F.tiny) + S(14);
                gfx_rrect(sx, sy + S(2), pw, S(18), (float)S(9), mix(C_BG, C_RED, 50), 255);
                gfx_text(L"not working", sx, sy + S(2), pw, S(18), F.tiny, C_RED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
                sx += pw + S(8);
            }
            if (m->admin) {
                int pw = gfx_text_w(L"admin", F.tiny) + S(14);
                gfx_rrect(sx, sy + S(2), pw, S(18), (float)S(9), mix(C_BG, C_YELLOW, 40), 255);
                gfx_text(L"admin", sx, sy + S(2), pw, S(18), F.tiny, C_YELLOW, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
                sx += pw + S(8);
            }
            const WCHAR *path = m->exe[0] ? m->exe : m->root;
            gfx_text(path, sx, sy, nx + nmax - sx, S(22), F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
        } else {
            gfx_text(L"Not installed", sx, sy, nmax, S(22), F.sm, C_RED, DT_SINGLELINE | DT_VCENTER);
        }
    }
    gfx_fill(L, rHeader.bottom - S(1), R - L, S(1), C_DIVIDER);

    /* ---- toolbar ---- */
    BOOL foc = GetFocus() == g_hFilter;
    gfx_rrect_border(rFilter.left, rFilter.top, rFilter.right - rFilter.left, rFilter.bottom - rFilter.top, (float)S(7),
                     C_SURFACE, foc ? C_ACCENT : C_BORDER);
    gfx_glyph(IC_SEARCH, rFilter.left + S(8), rFilter.top, S(20), rFilter.bottom - rFilter.top, F.iconSmall, C_TEXT3);
    if (m && m->found) {
        WCHAR a[32], u[32];
        _snwprintf_s(a, 32, _TRUNCATE, L"All  %d", m->pkgs.count);
        _snwprintf_s(u, 32, _TRUNCATE, L"Updates  %d", m->outdatedCount);
        int aw = gfx_text_w(a, F.sm) + S(24), uw = gfx_text_w(u, F.sm) + S(24);
        int cx = rFilter.right + S(12), ch = S(36), cy = rFilter.top;
        gfx_rrect(cx, cy, aw + uw + S(8), ch, (float)S(8), C_SURFACE, 255);
        for (int i = 0; i < 2; i++) {
            int x = cx + S(4) + (i ? aw : 0), w = i ? uw : aw;
            BOOL on = g_onlyOutdated == i;
            if (on) gfx_rrect(x, cy + S(4), w, ch - S(8), (float)S(6), C_SURFACE3, 255);
            else if (is_hot(H_CHIP, i)) gfx_rrect(x, cy + S(4), w, ch - S(8), (float)S(6), C_SURFACE2, 255);
            COLORREF col = on ? C_TEXT : C_TEXT2;
            if (i == 1 && m->outdatedCount > 0) col = on ? C_GREEN : mix(C_GREEN, C_TEXT2, 90);
            gfx_text(i ? u : a, x, cy, w, ch, on ? F.smallBold : F.sm, col, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            add_hit(x, cy, x + w, cy + ch, H_CHIP, i);
        }
        int sx = cx + aw + uw + S(24);
        int right = R - S(24);
        if (m->outLoading) {
            const WCHAR *t = L"Checking for updates\x2026";
            int tw = gfx_text_w(t, F.sm);
            gfx_spinner(right - tw - S(12), cy + ch / 2, S(6), C_TEXT2, now);
            gfx_text(t, right - tw, cy, tw, ch, F.sm, C_TEXT2, DT_SINGLELINE | DT_VCENTER);
        } else if (m->cmd[C_OUTDATED]) {
            const WCHAR *lnk = m->outChecked ? L"Check again" : L"Check for updates";
            int lw = gfx_text_w(lnk, F.sm) + S(16);
            BOOL h = is_hot(H_CHECKUPD, 0);
            if (h) gfx_rrect(right - lw, cy + S(4), lw, ch - S(8), (float)S(6), C_SURFACE2, 255);
            gfx_text(lnk, right - lw, cy, lw, ch, F.sm, C_LINK, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            add_hit(right - lw, cy, right, cy + ch, H_CHECKUPD, 0);
            if (m->outChecked) {
                WCHAR ago[40], t[80];
                format_ago(GetTickCount64() - m->outTime, ago, 40);
                _snwprintf_s(t, 80, _TRUNCATE, L"Checked %s  \x00B7", ago);
                int tw = gfx_text_w(t, F.sm);
                if (right - lw - tw - S(6) > sx) gfx_text(t, right - lw - tw - S(6), cy, tw, ch, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER);
            }
        } else if (m->loading) {
            gfx_spinner(right - S(8), cy + ch / 2, S(6), C_TEXT2, now);
        }
    }

    /* ---- column header ---- */
    int xs[5], ws[5];
    BOOL det;
    col_layout(xs, ws, &det);
    Manager *mm = m;
    BOOL listable = mm && mm->found && mm->pkgs.count;
    if (listable) {
        int y = rColHdr.top, h = rColHdr.bottom - rColHdr.top;
        int vsel = 0;
        for (int i = 0; i < g_nview; i++) vsel += mm->pkgs.items[g_view[i]].sel != 0;
        int cb = S(16);
        gfx_checkbox(xs[0], y + (h - cb) / 2, cb, g_nview && vsel == g_nview, vsel && vsel < g_nview, is_hot(H_HDRCHECK, 0));
        add_hit(xs[0] - S(6), y, xs[0] + cb + S(6), y + h, H_HDRCHECK, 0);
        const WCHAR *names[] = { NULL, L"Name", L"Installed", L"Latest", L"Details" };
        for (int c = 1; c <= (det ? 4 : 3); c++) {
            BOOL act = g_sortCol == c - 1, hv = is_hot(H_COL, c - 1);
            gfx_text(names[c], xs[c], y, ws[c], h, F.smallBold, act || hv ? C_TEXT : C_TEXT3, DT_SINGLELINE | DT_VCENTER);
            if (act) {
                int tw = gfx_text_w(names[c], F.smallBold);
                gfx_glyph(g_sortDesc ? IC_DOWN : IC_UP, xs[c] + tw + S(4), y, S(14), h, F.iconSmall, C_TEXT2);
            }
            add_hit(xs[c] - S(4), y, xs[c] + ws[c], y + h, H_COL, c - 1);
        }
        gfx_fill(L + S(16), rColHdr.bottom - S(1), R - L - S(32), S(1), C_DIVIDER);
    }

    /* ---- rows ---- */
    gfx_clip(rList.left, rList.top, rList.right, rList.bottom);
    if (listable && g_nview) {
        add_hit(rList.left, rList.top, rList.right, rList.bottom, H_LIST, 0);
        int rh = row_h();
        int first = (int)g_pkgScroll / rh;
        int cbs = S(16);
        for (int vi = first; vi < g_nview; vi++) {
            int y = rList.top + S(4) + vi * rh - (int)g_pkgScroll;
            if (y > rList.bottom) break;
            Package *p = &mm->pkgs.items[g_view[vi]];
            BOOL hv = vi == g_hoverRow && g_hotId == H_LIST;
            int rx = L + S(12), rw = R - L - S(24);
            if (p->sel) gfx_rrect(rx, y + S(1), rw, rh - S(2), (float)S(7), mix(C_BG, C_ACCENT, hv ? 60 : 46), 255);
            else if (hv) gfx_rrect(rx, y + S(1), rw, rh - S(2), (float)S(7), C_SURFACE, 255);
            if (vi == g_focus && g_kbd && GetFocus() == g_hwnd) {
                gfx_rrect_border(rx, y + S(1), rw, rh - S(2), (float)S(7), p->sel ? mix(C_BG, C_ACCENT, 46) : C_BG, C_ACCENT);
            }
            gfx_checkbox(xs[0], y + (rh - cbs) / 2, cbs, p->sel, FALSE, hv);
            gfx_text(p->name, xs[1], y, ws[1], rh, F.ui, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            gfx_text(p->version, xs[2], y, ws[2], rh, F.ui, C_TEXT2, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            if (pkg_outdated(p)) {
                gfx_glyph(IC_ARROWUP, xs[3], y, S(14), rh, F.iconSmall, C_GREEN);
                gfx_text(p->latest, xs[3] + S(18), y, ws[3] - S(18), rh, F.uiBold, C_GREEN, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            } else if (!p->version[0] && p->latest[0]) {
                gfx_text(p->latest, xs[3], y, ws[3], rh, F.ui, C_TEXT2, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            } else if (mm->outChecked || p->latest[0]) {
                gfx_text(L"up to date", xs[3], y, ws[3], rh, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER);
            }
            if (det) {
                const WCHAR *d = p->desc[0] ? p->desc : (_wcsicmp(p->id, p->name) ? p->id : p->loc);
                gfx_text(d, xs[4], y, ws[4], rh, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }
        /* scrollbar */
        int viewH = rList.bottom - rList.top;
        if (g_pkgContentH > viewH) {
            int th = viewH * viewH / g_pkgContentH;
            if (th < S(30)) th = S(30);
            float maxS = (float)(g_pkgContentH - viewH);
            int ty = rList.top + (int)((viewH - th) * g_pkgScroll / maxS);
            BOOL sh = is_hot(H_PKG_SB, 0) || g_drag == 1;
            gfx_rrect(R - S(sh ? 11 : 9), ty, S(sh ? 6 : 4), th, (float)S(3), sh ? C_TEXT3 : C_SURFACE3, 255);
            add_hit(R - S(14), rList.top, R, rList.bottom, H_PKG_SB, 0);
        }
    } else {
        paint_empty(m, now);
    }
    gfx_noclip();

    /* ---- selection bar ---- */
    if (g_selAnim > 0.02f && m) {
        int n = sel_count();
        int y = rSelBar.top + S(6), h = S(46);
        int cx = L + S(16), cw = R - L - S(32);
        gfx_clip(L, rSelBar.top, R, rSelBar.bottom);
        gfx_rrect_border(cx, y, cw, h, (float)S(10), C_SURFACE, C_BORDER);
        WCHAR t[64];
        _snwprintf_s(t, 64, _TRUNCATE, L"%d selected", n);
        gfx_text(t, cx + S(18), y, S(160), h, F.uiBold, C_TEXT, DT_SINGLELINE | DT_VCENTER);
        int x = cx + cw - S(8), bh2 = S(32), byy = y + (h - bh2) / 2;
        struct { const WCHAR *label; WCHAR icon; int act, style; BOOL show; } B[] = {
            { NULL, IC_CANCEL, A_CLEAR_SEL, 0, TRUE },
            { L"Copy", IC_COPY, A_COPY_SEL, 0, TRUE },
            { L"Info", IC_INFO, A_INFO_SEL, 0, m->cmd[C_INFO] && n <= 5 },
            { L"Remove", IC_DELETE, A_REMOVE_SEL, 3, m->cmd[C_REMOVE] != NULL },
            { L"Update", IC_SYNC, A_UPDATE_SEL, 1, m->cmd[C_UPDATE] != NULL },
        };
        for (int i = 0; i < 5; i++) {
            if (!B[i].show) continue;
            int w = btn_w(B[i].label, B[i].icon);
            if (!B[i].label) w = S(32);
            x -= w;
            draw_btn(x, byy, w, bh2, B[i].label, B[i].icon, B[i].style, is_hot(H_BTN, B[i].act));
            add_hit(x, byy, x + w, byy + bh2, H_BTN, B[i].act);
            x -= S(6);
        }
        gfx_noclip();
    }

    /* ---- console ---- */
    gfx_fill(L, rConHdr.top, R - L, rConHdr.bottom - rConHdr.top, C_SIDE);
    gfx_fill(L, rConHdr.top, R - L, S(1), C_DIVIDER);
    gfx_fill(L, rConBody.top, R - L, rConBody.bottom - rConBody.top, C_CONSOLE);
    add_hit(L, rConHdr.top, R, rConHdr.bottom, H_CON_TOGGLE, 0);
    if (g_set.consoleOpen) add_hit(L, rConHdr.top - S(3), R, rConHdr.top + S(3), H_SPLIT, 0);
    int hy = rConHdr.top, hh = rConHdr.bottom - rConHdr.top;
    gfx_glyph(g_set.consoleOpen ? IC_DOWN : IC_UP, L + S(16), hy, S(16), hh, F.iconSmall, C_TEXT2);
    gfx_text(L"Output", L + S(38), hy, S(70), hh, F.smallBold, C_TEXT, DT_SINGLELINE | DT_VCENTER);
    int sx = L + S(38) + gfx_text_w(L"Output", F.smallBold) + S(16);
    int rx = R - S(12);
    struct { const WCHAR *label; int act; BOOL show; } CB[] = {
        { L"Clear", A_CLEARLOG, TRUE }, { L"Copy", A_COPYLOG, TRUE }, { L"Cancel", A_CANCEL, g_running != NULL } };
    for (int i = 0; i < 3; i++) {
        if (!CB[i].show) continue;
        int w = gfx_text_w(CB[i].label, F.sm) + S(20);
        rx -= w;
        BOOL h = is_hot(H_BTN, CB[i].act);
        if (h) gfx_rrect(rx, hy + S(6), w, hh - S(12), (float)S(6), C_SURFACE2, 255);
        gfx_text(CB[i].label, rx, hy, w, hh, F.sm, CB[i].act == A_CANCEL ? C_RED : (h ? C_TEXT : C_TEXT2), DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        add_hit(rx, hy + S(4), rx + w, hy + hh - S(4), H_BTN, CB[i].act);
        rx -= S(4);
    }
    if (g_running) {
        int q = 0;
        for (Job *j = g_qHead; j; j = j->next) q++;
        WCHAR t[300];
        if (q) _snwprintf_s(t, 300, _TRUNCATE, L"%s   (+%d queued)", g_running->title, q);
        else copy_str(t, 300, g_running->title);
        gfx_spinner(sx + S(7), hy + hh / 2, S(6), C_ACCENT_HI, now);
        gfx_text(t, sx + S(22), hy, rx - sx - S(30), hh, F.sm, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else if (g_status[0]) {
        COLORREF c = g_statusKind == LOG_FAIL ? C_RED : (g_statusKind == LOG_OK ? C_GREEN : C_TEXT2);
        gfx_glyph(g_statusKind == LOG_FAIL ? IC_CANCEL : IC_CHECK, sx, hy, S(14), hh, F.iconSmall, c);
        gfx_text(g_status, sx + S(20), hy, rx - sx - S(28), hh, F.sm, C_TEXT2, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else {
        gfx_text(L"Ready", sx, hy, S(200), hh, F.sm, C_TEXT3, DT_SINGLELINE | DT_VCENTER);
    }
}

static void paint(HDC hdc)
{
    gfx_resize(&g_gfx, g_W, g_H);
    gfx_begin(&g_gfx);
    g_nhits = 0;
    ULONGLONG now = GetTickCount64();
    paint_sidebar(now);
    paint_content(now);
    gfx_blit(hdc, g_W, g_H);
}

/* ------------------------------------------------------------------ */
/* interaction                                                         */
static void select_manager(int mi)
{
    if (mi < 0 || mi >= g_nmgrs) return;
    BOOL changed = mi != g_cur;
    g_cur = mi;
    if (changed) {
        g_onlyOutdated = 0;
        g_focus = g_anchor = -1;
        g_pkgScroll = g_pkgTarget = 0;
        SetWindowTextW(g_hFilter, L"");
        copy_str(g_set.last, 64, g_mgrs[mi].id);
    }
    load_manager(mi, FALSE);
    rebuild_view();
    /* keep the selected item visible in the sidebar */
    build_side();
    for (int k = 0; k < g_nsi; k++)
        if (g_si[k].type == 1 && g_si[k].mgr == mi) {
            int viewH = rSideList.bottom - rSideList.top;
            if (g_si[k].y < g_sideTarget) g_sideTarget = (float)g_si[k].y - S(30);
            else if (g_si[k].y + g_si[k].h > g_sideTarget + viewH) g_sideTarget = (float)(g_si[k].y + g_si[k].h - viewH + S(8));
            if (g_sideTarget < 0) g_sideTarget = 0;
            anim_start();
        }
}

static void step_manager(int dir)
{
    build_side();
    int pos = -1;
    for (int k = 0; k < g_nsi; k++) if (g_si[k].type == 1 && g_si[k].mgr == g_cur) pos = k;
    for (int k = pos + dir; k >= 0 && k < g_nsi; k += dir)
        if (g_si[k].type == 1) { select_manager(g_si[k].mgr); return; }
}

static void ensure_visible(int vi)
{
    int rh = row_h(), viewH = rList.bottom - rList.top;
    int top = vi * rh, bot = top + rh + S(8);
    if (top < g_pkgTarget) g_pkgTarget = (float)top;
    else if (bot > g_pkgTarget + viewH) g_pkgTarget = (float)(bot - viewH);
    clamp_pkg_scroll();
    anim_start();
}

static int row_at(int y)
{
    int vi = (y - rList.top - S(4) + (int)g_pkgScroll) / row_h();
    if (y < rList.top || vi < 0 || vi >= g_nview) return -1;
    return vi;
}

static void click_row(int vi, int x, UINT keys)
{
    Manager *m = cur();
    if (!m || vi < 0) return;
    int xs[5], ws[5];
    BOOL det;
    col_layout(xs, ws, &det);
    Package *p = &m->pkgs.items[g_view[vi]];
    if (x < xs[1] - S(4) || (keys & MK_CONTROL)) {
        p->sel = !p->sel;
        g_anchor = vi;
    } else if ((keys & MK_SHIFT) && g_anchor >= 0) {
        for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
        int a = g_anchor < vi ? g_anchor : vi, b = g_anchor < vi ? vi : g_anchor;
        for (int i = a; i <= b; i++) m->pkgs.items[g_view[i]].sel = TRUE;
    } else {
        BOOL only = p->sel && sel_count() == 1;
        for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
        p->sel = !only;
        g_anchor = vi;
    }
    g_focus = vi;
    g_kbd = FALSE;
    anim_start();
    redraw();
}

static void select_all_view(BOOL on)
{
    Manager *m = cur();
    if (!m) return;
    for (int i = 0; i < g_nview; i++) m->pkgs.items[g_view[i]].sel = on;
    anim_start();
    redraw();
}

static void do_button(int act)
{
    Manager *m = cur();
    switch (act) {
    case A_INSTALL: do_install(); break;
    case A_UPDATEALL: do_update_all_now(); break;
    case A_CLEAN: do_clean(FALSE); break;
    case A_REFRESH: if (m) { m->verLoaded = FALSE; load_manager(g_cur, TRUE); } break;
    case A_RETRY: if (m) load_manager(g_cur, TRUE); break;
    case A_SETPATH: if (m) do_set_path(g_cur); break;
    case A_WEBSITE: if (m && m->url) ShellExecuteW(g_hwnd, L"open", m->url, NULL, NULL, SW_SHOWNORMAL); break;
    case A_UPDATE_SEL: do_update_selected(); break;
    case A_REMOVE_SEL: do_remove_selected(); break;
    case A_INFO_SEL: do_info_selected(); break;
    case A_COPY_SEL: copy_selected(FALSE); break;
    case A_CLEAR_SEL: clear_selection(); break;
    case A_CANCEL:
        if (g_running) { job_cancel(g_running); log_line(LOG_FAIL, L"Cancelling\x2026"); }
        break;
    case A_COPYLOG: {
        log_flush();
        int n = GetWindowTextLengthW(g_hConsole);
        WCHAR *t = xmalloc(((size_t)n + 1) * sizeof(WCHAR));
        GetWindowTextW(g_hConsole, t, n + 1);
        WBuf b = { 0 };
        wb_add(&b, L"");
        for (WCHAR *p = t; *p; p++) {          /* RichEdit uses bare CR between lines */
            if (*p == '\r' && p[1] != '\n') wb_add(&b, L"\r\n"); else wb_addc(&b, *p);
        }
        clipboard_set(g_hwnd, b.s);
        wb_free(&b);
        free(t);
        set_status(LOG_OK, L"Output copied to clipboard.");
        break;
    }
    case A_CLEARLOG: SetWindowTextW(g_hConsole, L""); g_status[0] = 0; break;
    }
    redraw();
}

static void on_click(Hit *h, int x, int y, UINT keys)
{
    switch (h->id) {
    case H_MGR: select_manager(h->param); break;
    case H_ADD: edit_custom(-1, -1); break;
    case H_GEAR: settings_menu(S(10), rSideFoot.top); break;
    case H_MISSING: g_set.showMissing = !g_set.showMissing; config_save_settings(); redraw(); break;
    case H_BTN:
        if (h->param == A_MORE) {
            manager_menu(g_cur, h->rc.left, h->rc.bottom + S(4));
        } else if (h->param == A_UPDATEALL) {
            do_update_all(h->rc.left, h->rc.bottom + S(4));
        } else do_button(h->param);
        break;
    case H_CHIP: g_onlyOutdated = h->param; g_pkgTarget = 0; rebuild_view(); break;
    case H_CHECKUPD: { Manager *m = cur(); if (m && !m->outLoading) start_query(g_cur, JK_OUTDATED); break; }
    case H_COL:
        if (g_sortCol == h->param) g_sortDesc = !g_sortDesc; else { g_sortCol = h->param; g_sortDesc = 0; }
        rebuild_view();
        break;
    case H_HDRCHECK: {
        Manager *m = cur();
        int vsel = 0;
        if (m) for (int i = 0; i < g_nview; i++) vsel += m->pkgs.items[g_view[i]].sel != 0;
        select_all_view(vsel < g_nview);
        break;
    }
    case H_LIST: click_row(row_at(y), x, keys); break;
    case H_PKG_SB:
    case H_SIDE_SB: {
        BOOL pk = h->id == H_PKG_SB;
        RECT *r = pk ? &rList : &rSideList;
        int contentH = pk ? g_pkgContentH : g_sideContentH, viewH = r->bottom - r->top;
        float *sc = pk ? &g_pkgScroll : &g_sideScroll, *tg = pk ? &g_pkgTarget : &g_sideTarget;
        int th = viewH * viewH / (contentH ? contentH : 1);
        if (th < S(30)) th = S(30);
        float maxS = (float)(contentH - viewH);
        int ty = r->top + (int)((viewH - th) * (*sc) / (maxS > 0 ? maxS : 1));
        if (y < ty || y > ty + th) {               /* jump to click */
            *tg = (y - r->top - th / 2.f) / (float)(viewH - th) * maxS;
            if (*tg < 0) *tg = 0;
            if (*tg > maxS) *tg = maxS;
            *sc = *tg;
        }
        g_drag = pk ? 1 : 2;
        g_dragY = y;
        g_dragScroll = *sc;
        SetCapture(g_hwnd);
        redraw();
        break;
    }
    case H_SPLIT:
        g_drag = 3;
        g_dragY = y;
        g_dragH = g_set.consoleH;
        SetCapture(g_hwnd);
        break;
    case H_CON_TOGGLE:
        g_set.consoleOpen = !g_set.consoleOpen;
        layout();
        config_save_settings();
        break;
    }
}

static void on_drag(int y)
{
    if (g_drag == 3) {
        int h = g_dragH - (y - g_dragY);
        if (h < S(80)) h = S(80);
        if (h > g_H - S(320)) h = g_H - S(320);
        g_set.consoleH = h;
        layout();
        return;
    }
    BOOL pk = g_drag == 1;
    RECT *r = pk ? &rList : &rSideList;
    int contentH = pk ? g_pkgContentH : g_sideContentH, viewH = r->bottom - r->top;
    int th = viewH * viewH / (contentH ? contentH : 1);
    if (th < S(30)) th = S(30);
    float maxS = (float)(contentH - viewH);
    if (maxS <= 0 || viewH <= th) return;
    float v = g_dragScroll + (y - g_dragY) * maxS / (viewH - th);
    if (v < 0) v = 0;
    if (v > maxS) v = maxS;
    if (pk) g_pkgScroll = g_pkgTarget = v; else g_sideScroll = g_sideTarget = v;
    redraw();
}

static void update_hover(int x, int y)
{
    Hit *h = hit_at(x, y);
    int id = h ? h->id : 0, param = h ? h->param : 0;
    int row = id == H_LIST ? row_at(y) : -1;
    if (id != g_hotId || param != g_hotParam || row != g_hoverRow) {
        g_hotId = id;
        g_hotParam = param;
        g_hoverRow = row;
        redraw();
    }
}

static BOOL handle_key(WPARAM vk)
{
    BOOL ctrl = GetKeyState(VK_CONTROL) & 0x8000, shift = GetKeyState(VK_SHIFT) & 0x8000;
    Manager *m = cur();
    switch (vk) {
    case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT: case VK_HOME: case VK_END: {
        if (!m || !g_nview) return TRUE;
        int page = (rList.bottom - rList.top) / row_h() - 1;
        int f = g_focus < 0 ? (vk == VK_UP ? g_nview : -1) : g_focus;
        if (vk == VK_UP) f--; else if (vk == VK_DOWN) f++;
        else if (vk == VK_PRIOR) f -= page; else if (vk == VK_NEXT) f += page;
        else if (vk == VK_HOME) f = 0; else f = g_nview - 1;
        if (f < 0) f = 0;
        if (f >= g_nview) f = g_nview - 1;
        if (shift) {
            if (g_anchor < 0) g_anchor = g_focus < 0 ? f : g_focus;
            for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
            int a = g_anchor < f ? g_anchor : f, b = g_anchor < f ? f : g_anchor;
            for (int i = a; i <= b; i++) m->pkgs.items[g_view[i]].sel = TRUE;
        } else if (!ctrl) {
            for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
            m->pkgs.items[g_view[f]].sel = TRUE;
            g_anchor = f;
        }
        g_focus = f;
        g_kbd = TRUE;
        ensure_visible(f);
        redraw();
        return TRUE;
    }
    case VK_SPACE:
        if (m && g_focus >= 0 && g_focus < g_nview) { Package *p = &m->pkgs.items[g_view[g_focus]]; p->sel = !p->sel; g_anchor = g_focus; anim_start(); redraw(); }
        return TRUE;
    case VK_DELETE: do_remove_selected(); return TRUE;
    case VK_RETURN: do_info_selected(); return TRUE;
    case VK_ESCAPE: clear_selection(); return TRUE;
    case 'A': if (ctrl) { select_all_view(TRUE); return TRUE; } break;
    case 'C': if (ctrl) { copy_selected(FALSE); return TRUE; } break;
    }
    return FALSE;
}

/* Global shortcuts, checked in the message loop for the main window. */
static BOOL global_key(MSG *msg)
{
    if (msg->message != WM_KEYDOWN && msg->message != WM_SYSKEYDOWN) return FALSE;
    if (!IsWindowEnabled(g_hwnd)) return FALSE;
    HWND root = GetAncestor(msg->hwnd, GA_ROOT);
    if (root != g_hwnd) return FALSE;
    BOOL ctrl = GetKeyState(VK_CONTROL) & 0x8000, alt = GetKeyState(VK_MENU) & 0x8000;
    WPARAM vk = msg->wParam;
    if (ctrl && vk == 'K') { SetFocus(g_hSearch); SendMessageW(g_hSearch, EM_SETSEL, 0, -1); redraw(); return TRUE; }
    if (ctrl && vk == 'F') { SetFocus(g_hFilter); SendMessageW(g_hFilter, EM_SETSEL, 0, -1); redraw(); return TRUE; }
    if (ctrl && vk == 'I') { do_install(); return TRUE; }
    if (ctrl && vk == 'U') { do_update_selected(); return TRUE; }
    if (ctrl && vk == VK_OEM_3) { g_set.consoleOpen = !g_set.consoleOpen; layout(); return TRUE; }
    if (vk == VK_F5) { do_button(A_REFRESH); return TRUE; }
    if (alt && (vk == VK_UP || vk == VK_DOWN)) { step_manager(vk == VK_UP ? -1 : 1); return TRUE; }
    if (msg->hwnd == g_hSearch) {
        if (vk == VK_RETURN || vk == VK_DOWN) {
            build_side();
            for (int k = 0; k < g_nsi; k++) if (g_si[k].type == 1) { select_manager(g_si[k].mgr); break; }
            if (vk == VK_DOWN) SetFocus(g_hwnd);
            return TRUE;
        }
        if (vk == VK_ESCAPE) { SetWindowTextW(g_hSearch, L""); SetFocus(g_hwnd); return TRUE; }
    }
    if (msg->hwnd == g_hFilter) {
        if (vk == VK_RETURN || vk == VK_DOWN) {
            SetFocus(g_hwnd);
            if (g_nview && g_focus < 0) handle_key(VK_DOWN);
            return TRUE;
        }
        if (vk == VK_ESCAPE) { SetWindowTextW(g_hFilter, L""); SetFocus(g_hwnd); return TRUE; }
    }
    return FALSE;
}

static void on_anim_tick(void)
{
    BOOL more = FALSE;
    float d = g_pkgTarget - g_pkgScroll;
    if (fabsf(d) > 0.5f) { g_pkgScroll += d * 0.28f; more = TRUE; } else g_pkgScroll = g_pkgTarget;
    d = g_sideTarget - g_sideScroll;
    if (fabsf(d) > 0.5f) { g_sideScroll += d * 0.28f; more = TRUE; } else g_sideScroll = g_sideTarget;
    float st = sel_count() > 0 ? 1.f : 0.f;
    d = st - g_selAnim;
    if (fabsf(d) > 0.01f) {
        g_selAnim += d * 0.3f;
        more = TRUE;
        layout();
        clamp_pkg_scroll();
    } else if (g_selAnim != st) {
        g_selAnim = st;
        layout();
        clamp_pkg_scroll();
    }
    if (g_running || g_nqueries > 0) more = TRUE;
    redraw();
    if (!more) { KillTimer(g_hwnd, T_ANIM); g_animOn = FALSE; }
}

/* ------------------------------------------------------------------ */
static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = h;
        g_dpi = (int)GetDpiForWindow(h);
        gfx_init_fonts(g_dpi);
        dark_window(h);
        g_brInput = CreateSolidBrush(C_SURFACE);
        DWORD es = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
        g_hSearch = CreateWindowExW(0, L"EDIT", L"", es, 0, 0, 10, 10, h, (HMENU)1, NULL, NULL);
        g_hFilter = CreateWindowExW(0, L"EDIT", L"", es, 0, 0, 10, 10, h, (HMENU)2, NULL, NULL);
        g_hConsole = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                     ES_AUTOVSCROLL | ES_NOHIDESEL, 0, 0, 10, 10, h, (HMENU)3, NULL, NULL);
        SendMessageW(g_hSearch, WM_SETFONT, (WPARAM)F.ui, TRUE);
        SendMessageW(g_hFilter, WM_SETFONT, (WPARAM)F.ui, TRUE);
        SendMessageW(g_hConsole, WM_SETFONT, (WPARAM)F.mono, TRUE);
        SendMessageW(g_hSearch, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search managers  (Ctrl+K)");
        SendMessageW(g_hFilter, EM_SETCUEBANNER, TRUE, (LPARAM)L"Filter packages  (Ctrl+F)");
        SendMessageW(g_hSearch, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        SendMessageW(g_hFilter, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        SendMessageW(g_hConsole, EM_SETBKGNDCOLOR, 0, C_CONSOLE);
        SendMessageW(g_hConsole, EM_EXLIMITTEXT, 0, 8 * 1024 * 1024);
        dark_control(g_hConsole, NULL);
        dark_control(g_hSearch, NULL);
        dark_control(g_hFilter, NULL);
        runner_init(h);
        layout();
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) { layout(); clamp_pkg_scroll(); }
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)lp;
        mi->ptMinTrackSize.x = S(900);
        mi->ptMinTrackSize.y = S(600);
        return 0;
    }
    case WM_DPICHANGED: {
        g_dpi = HIWORD(wp);
        gfx_init_fonts(g_dpi);
        SendMessageW(g_hSearch, WM_SETFONT, (WPARAM)F.ui, TRUE);
        SendMessageW(g_hFilter, WM_SETFONT, (WPARAM)F.ui, TRUE);
        SendMessageW(g_hConsole, WM_SETFONT, (WPARAM)F.mono, TRUE);
        RECT *r = (RECT *)lp;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        rebuild_view();
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_SURFACE);
        return (LRESULT)g_brInput;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE) {
            if ((HWND)lp == g_hFilter) { g_pkgTarget = 0; rebuild_view(); }
            else if ((HWND)lp == g_hSearch) { g_sideTarget = 0; anim_start(); redraw(); }
        } else if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) redraw();
        return 0;
    case WM_TIMER:
        if (wp == T_ANIM) on_anim_tick();
        else if (wp == T_LOG) log_flush();
        return 0;
    case WM_APP_LOG: {
        WCHAR *s = (WCHAR *)lp;
        log_line((int)wp, s);
        free(s);
        return 0;
    }
    case WM_APP_JOBDONE: on_job_done((Job *)lp); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            if (g_hotId == H_SPLIT || g_drag == 3) { SetCursor(LoadCursorW(NULL, IDC_SIZENS)); return TRUE; }
            SetCursor(LoadCursorW(NULL, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (g_drag) { on_drag(y); return 0; }
        update_hover(x, y);
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (!g_drag && (g_hotId || g_hoverRow >= 0)) { g_hotId = 0; g_hoverRow = -1; redraw(); }
        return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        Hit *ht = hit_at(x, y);
        if (!ht || ht->id == H_LIST || ht->id == H_HDRCHECK || ht->id == H_SIDELIST) SetFocus(h);
        if (ht) { Hit copy = *ht; on_click(&copy, x, y, (UINT)wp); }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        Hit *ht = hit_at(x, y);
        if (ht && ht->id == H_LIST) {
            int vi = row_at(y);
            Manager *m = cur();
            if (m && vi >= 0) {
                for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
                m->pkgs.items[g_view[vi]].sel = TRUE;
                g_focus = vi;
                do_info_selected();
            }
        } else if (ht) { Hit copy = *ht; on_click(&copy, x, y, (UINT)wp); }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_drag) {
            if (g_drag == 3) config_save_settings();
            g_drag = 0;
            ReleaseCapture();
            redraw();
        }
        return 0;
    case WM_RBUTTONUP: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        Hit *ht = hit_at(x, y);
        if (!ht) return 0;
        if (ht->id == H_MGR) manager_menu(ht->param, x, y);
        else if (ht->id == H_LIST) {
            int vi = row_at(y);
            Manager *m = cur();
            if (m && vi >= 0) {
                Package *p = &m->pkgs.items[g_view[vi]];
                if (!p->sel) {
                    for (int i = 0; i < m->pkgs.count; i++) m->pkgs.items[i].sel = FALSE;
                    p->sel = TRUE;
                    g_anchor = vi;
                }
                g_focus = vi;
                anim_start();
                redraw();
                row_menu(x, y);
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        float delta = -(float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * row_h() * 3;
        if (PtInRect(&rSideList, pt)) {
            g_sideTarget += delta;
            float maxS = (float)(g_sideContentH - (rSideList.bottom - rSideList.top));
            if (g_sideTarget > maxS) g_sideTarget = maxS;
            if (g_sideTarget < 0) g_sideTarget = 0;
        } else if (pt.y >= rList.top && pt.y < rList.bottom && pt.x >= rList.left) {
            g_pkgTarget += delta;
            clamp_pkg_scroll();
        }
        anim_start();
        return 0;
    }
    case WM_KEYDOWN:
        if (handle_key(wp)) return 0;
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        redraw();
        return 0;
    case WM_CLOSE:
        if (g_running) {
            if (!confirm_box(h, L"An action is still running", L"Quit anyway? The running command will be stopped.", L"Quit", TRUE)) return 0;
            job_cancel(g_running);
        }
        {
            WINDOWPLACEMENT wpl = { sizeof wpl };
            GetWindowPlacement(h, &wpl);
            g_set.maximized = wpl.showCmd == SW_SHOWMAXIMIZED;
            g_set.x = wpl.rcNormalPosition.left;
            g_set.y = wpl.rcNormalPosition.top;
            g_set.w = wpl.rcNormalPosition.right - wpl.rcNormalPosition.left;
            g_set.h = wpl.rcNormalPosition.bottom - wpl.rcNormalPosition.top;
            config_save_settings();
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE prev, PWSTR cmd, int show)
{
    (void)prev; (void)cmd;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    LoadLibraryExW(L"Msftedit.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    dark_init();

    config_load();
    mgr_init_builtins();
    config_load_managers();
    mgr_detect_all();

    g_dpi = (int)GetDpiForSystem();
    gfx_init_fonts(g_dpi);

    WNDCLASSEXW wc = { sizeof wc };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = make_app_icon(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = make_app_icon(GetSystemMetrics(SM_CXSMICON));
    wc.lpszClassName = CLASS_NAME;
    RegisterClassExW(&wc);

    int w = g_set.w > 0 ? g_set.w : S(1280), h = g_set.h > 0 ? g_set.h : S(820);
    int x = g_set.x, y = g_set.y;
    RECT test = { x, y, x + w, y + h };
    if (x == CW_USEDEFAULT || !MonitorFromRect(&test, MONITOR_DEFAULTTONULL)) { x = CW_USEDEFAULT; y = CW_USEDEFAULT; }
    HWND hwnd = CreateWindowExW(0, CLASS_NAME, APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, w, h,
                                NULL, NULL, hi, NULL);
    if (!hwnd) return 1;
    ShowWindow(hwnd, g_set.maximized ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(hwnd);

    /* initial selection: last used, else the first installed manager */
    int start = g_set.last[0] ? mgr_index(g_set.last) : -1;
    if (start >= 0 && !g_mgrs[start].found) start = -1;
    if (start < 0) {
        build_side();
        for (int k = 0; k < g_nsi; k++) if (g_si[k].type == 1 && g_mgrs[g_si[k].mgr].found) { start = g_si[k].mgr; break; }
    }
    if (start < 0 && g_nmgrs) start = 0;
    select_manager(start);
    int found = 0;
    for (int i = 0; i < g_nmgrs; i++) found += g_mgrs[i].found;
    logfmt(LOG_META, L"Managerer %s \x00B7 %d of %d package managers found", APP_VERSION, found, g_nmgrs);
    SetFocus(hwnd);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0)) {
        if (global_key(&m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return (int)m.wParam;
}
