/* Managerer - native Windows package-manager hub.
 * Shared types, constants and prototypes. Pure Win32 + C17, no third-party code. */
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <math.h>

#define APP_NAME    L"Managerer"
#define APP_VERSION L"1.0.0"

/* ---------- colours (dark theme) ---------- */
#define C_BG        RGB(25, 25, 28)
#define C_SIDE      RGB(32, 32, 36)
#define C_SURFACE   RGB(38, 38, 43)
#define C_SURFACE2  RGB(47, 47, 54)
#define C_SURFACE3  RGB(58, 58, 66)
#define C_BORDER    RGB(60, 60, 68)
#define C_DIVIDER   RGB(43, 43, 49)
#define C_TEXT      RGB(230, 230, 236)
#define C_TEXT2     RGB(160, 160, 172)
#define C_TEXT3     RGB(112, 112, 124)
#define C_ACCENT    RGB(108, 99, 255)
#define C_ACCENT_HI RGB(128, 120, 255)
#define C_GREEN     RGB(74, 222, 128)
#define C_RED       RGB(248, 113, 113)
#define C_YELLOW    RGB(250, 204, 21)
#define C_LINK      RGB(122, 146, 255)
#define C_CONSOLE   RGB(19, 19, 22)
#define C_WHITE     RGB(255, 255, 255)

/* ---------- messages ---------- */
#define WM_APP_LOG      (WM_APP + 1)   /* lParam: WCHAR* line (free it), wParam: LOG_* */
#define WM_APP_JOBDONE  (WM_APP + 2)   /* lParam: Job*                               */

enum { LOG_OUT = 0, LOG_ERR = 1, LOG_META = 2, LOG_OK = 3, LOG_FAIL = 4 };

/* ---------- utilities (util.c) ---------- */
typedef struct { WCHAR *s; size_t len, cap; } WBuf;

void   *xmalloc(size_t n);
void   *xcalloc(size_t c, size_t n);
void   *xrealloc(void *p, size_t n);
WCHAR  *xwcsdup(const WCHAR *s);
WCHAR  *xwcsndup(const WCHAR *s, size_t n);
void    wb_addn(WBuf *b, const WCHAR *s, size_t n);
void    wb_add(WBuf *b, const WCHAR *s);
void    wb_addc(WBuf *b, WCHAR c);
void    wb_free(WBuf *b);
WCHAR  *bytes_to_wide(const char *s, size_t len);
char   *wide_to_utf8(const WCHAR *w, int *outLen);
void    strip_ansi(WCHAR *s);
void    normalize_cr(WCHAR *s);
WCHAR  *wtrim(WCHAR *s);
BOOL    file_exists(const WCHAR *p);
BOOL    dir_exists(const WCHAR *p);
WCHAR  *expand_env(const WCHAR *s);
BOOL    first_existing(const WCHAR *list, BOOL wantDir, WCHAR *out, int cch);
void    extract_version(const WCHAR *text, WCHAR *out, int cch);
void    copy_str(WCHAR *dst, int cch, const WCHAR *src);
BOOL    is_blank(const WCHAR *s);
WCHAR  *read_file_utf(const WCHAR *path);
BOOL    write_file_utf8(const WCHAR *path, const WCHAR *text);
void    clipboard_set(HWND h, const WCHAR *text);
void    format_ago(ULONGLONG ms, WCHAR *out, int cch);
const WCHAR *diagnose(const WCHAR *errorText);
void    env_refresh(void);

/* ---------- packages ---------- */
typedef struct {
    WCHAR *name, *id, *version, *latest, *loc, *desc;
    BOOL sel;
} Package;

typedef struct { Package *items; int count, cap; } PkgList;

void     pkglist_add(PkgList *l, const WCHAR *name, const WCHAR *id, const WCHAR *ver,
                     const WCHAR *latest, const WCHAR *loc, const WCHAR *desc);
void     pkglist_clear(PkgList *l);
Package *pkglist_find(PkgList *l, const WCHAR *key);
BOOL     pkg_outdated(const Package *p);
enum { UL_NONE, UL_PATCH, UL_MINOR, UL_MAJOR };
int      pkg_update_level(const Package *p);   /* UL_* step from version to latest */

/* ---------- JSON (json.c) ---------- */
enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
typedef struct JVal JVal;
struct JVal { int t; WCHAR *s; int n; JVal **v; WCHAR **k; };
JVal        *json_parse(const WCHAR *text);
void         json_free(JVal *v);
JVal        *json_get(JVal *o, const WCHAR *key);
const WCHAR *json_text(JVal *v);
const WCHAR *json_str_any(JVal *o, const WCHAR *const *keys);

/* ---------- parsers (parsers.c) ---------- */
enum { P_AUTO, P_JSON, P_TABLE, P_TEXT, P_WORDS, P_GO, P_FS_MAVEN, P_FS_GRADLE, P_FS_NUGET, P_COUNT };
void parse_output(int kind, WCHAR *text, PkgList *out);
void scan_fs(int kind, const WCHAR *root, PkgList *out);
BOOL parser_is_fs(int kind);

/* ---------- managers (managers.c) ---------- */
enum { C_VERSION, C_LIST, C_OUTDATED, C_INSTALL, C_REMOVE, C_UPDATE, C_UPDATEALL,
       C_CLEAN, C_REBUILD, C_INFO, C_SEARCH, C_ROOT, C_COUNT };

#define MF_ADMIN     0x01   /* actions need elevation by default            */
#define MF_SKIPSTORE 0x02   /* skip the WindowsApps "python" store stub     */
#define MF_FSOK      0x04   /* "installed" if the cache folder exists       */
#define MAX_EXTRA 4

typedef struct { WCHAR *label, *cmd; BOOL confirm; } ExtraAction;

typedef struct Manager {
    WCHAR *id, *name, *cat, *badge, *url, *hint;
    COLORREF color;
    WCHAR *exeNames, *exePaths, *fsRoots, *folders;
    WCHAR *cmd[C_COUNT];
    WCHAR *cleanLabel, *rebuildLabel;
    int    parser, outParser, flags;
    ExtraAction extra[MAX_EXTRA];
    int    nextra;
    /* runtime */
    BOOL   custom, found, admin;
    WCHAR  exe[MAX_PATH], root[MAX_PATH], override_[MAX_PATH];
    WCHAR  version[48];
    PkgList pkgs, outdated;
    BOOL   loaded, loading, verLoaded, verLoading, outLoading, outChecked;
    ULONGLONG outTime, loadTime;
    WCHAR *error;
    const WCHAR *errHint;    /* static text from diagnose(), or NULL      */
    BOOL   broken;           /* found, but the version command fails      */
    int    outdatedCount;
    int    listGen;          /* bumps on every list reload (drops stale results) */
} Manager;

extern Manager *g_mgrs;
extern int      g_nmgrs;
extern const WCHAR *const g_categories[];
extern const int g_ncategories;

void     mgr_init_builtins(void);
void     mgr_detect(Manager *m);
void     mgr_detect_all(void);
Manager *mgr_add_custom(void);
void     mgr_remove(int index);
void     mgr_free_fields(Manager *m);
void     mgr_set(WCHAR **field, const WCHAR *v);
int      mgr_index(const WCHAR *id);
int      mgr_builtin_count(void);
const WCHAR *mgr_cmd_label(int c);

typedef struct { const WCHAR *id; const WCHAR *loc; } Target;
WCHAR  **mgr_expand(Manager *m, const WCHAR *tpl, const Target *t, int nt, int *outN);
void     free_strv(WCHAR **v, int n);
void     command_preview(Manager *m, const WCHAR *tpl, WCHAR *out, int cch);

/* ---------- jobs (runner.c) ---------- */
enum { JK_VERSION, JK_LIST, JK_OUTDATED, JK_ACTION, JK_ROOT };

typedef struct Job {
    struct Job *next;
    int     kind, mgr, listGen;
    WCHAR   mgrId[64];
    WCHAR   exeFull[MAX_PATH], exeShort[64];   /* for readable command echo */
    WCHAR   title[200];
    WCHAR **cmds;
    int     ncmds;
    BOOL    elevate, stream, refreshAfter;
    int     parser;
    WCHAR   fsRoot[MAX_PATH];
    /* results */
    char   *out;  size_t outLen, outCap;
    char   *err;  size_t errLen, errCap;
    WCHAR  *text;
    PkgList result;
    DWORD   exitCode;
    BOOL    cancelled;
    ULONGLONG t0, t1;
    /* internal */
    CRITICAL_SECTION cs;
    HANDLE  hJobObj;
    volatile LONG cancel;
} Job;

void runner_init(HWND notify);
Job *job_new(int kind, int mgr, const WCHAR *title);
void job_add_cmds(Job *j, WCHAR **cmds, int n);
void job_add_tpl(Job *j, Manager *m, const WCHAR *tpl);
void job_start(Job *j);
void job_cancel(Job *j);
void job_free(Job *j);

/* ---------- config (config.c) ---------- */
typedef struct {
    int  x, y, w, h, maximized;
    int  consoleH, consoleOpen;
    int  autoCheck, showMissing, confirmRemove;
    WCHAR last[64];
} Settings;
extern Settings g_set;
extern WCHAR g_iniPath[MAX_PATH];

void config_load(void);
void config_save_settings(void);
void config_load_managers(void);      /* overrides, admin flags, custom managers */
void config_save_manager(Manager *m); /* override/admin, or full custom def      */
void config_delete_custom(const WCHAR *id);

/* ---------- graphics (gfx.c) ---------- */
typedef struct {
    HDC dc; HBITMAP bmp, old; DWORD *px; int w, h; RECT clip; HRGN rgn;
} Gfx;

typedef struct {
    HFONT ui, uiBold, sm, smallBold, title, h1, icon, iconSmall, iconLarge, mono, badge, tiny;
} Fonts;
extern Fonts F;
extern int   g_dpi;
#define S(v) MulDiv((v), g_dpi, 96)

void gfx_init_fonts(int dpi);
void gfx_resize(Gfx *g, int w, int h);
void gfx_destroy(Gfx *g);
void gfx_begin(Gfx *g);
void gfx_clip(int l, int t, int r, int b);
void gfx_noclip(void);
void gfx_fill(int x, int y, int w, int h, COLORREF c);
void gfx_fill_a(int x, int y, int w, int h, COLORREF c, int a);
void gfx_rrect(int x, int y, int w, int h, float r, COLORREF c, int a);
void gfx_rrect_border(int x, int y, int w, int h, float r, COLORREF fill, COLORREF border);
void gfx_circle(float cx, float cy, float r, COLORREF c, int a);
void gfx_text(const WCHAR *s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT fmt);
int  gfx_text_w(const WCHAR *s, HFONT f);
void gfx_glyph(WCHAR g, int x, int y, int w, int h, HFONT f, COLORREF c);
void gfx_spinner(int cx, int cy, int r, COLORREF c, ULONGLONG t);
void gfx_checkbox(int x, int y, int sz, BOOL on, BOOL partial, BOOL hover);
void gfx_badge(int x, int y, int sz, const WCHAR *txt, COLORREF c);
void gfx_blit(HDC dst, int w, int h);
COLORREF mix(COLORREF a, COLORREF b, int t255);
HICON make_app_icon(int size);
void  dark_window(HWND h);
void  dark_control(HWND h, const WCHAR *theme);
void  dark_init(void);

/* glyphs from Segoe Fluent Icons / Segoe MDL2 Assets */
#define IC_ADD      0xE710
#define IC_CANCEL   0xE711
#define IC_SETTINGS 0xE713
#define IC_SEARCH   0xE721
#define IC_REFRESH  0xE72C
#define IC_CHECK    0xE73E
#define IC_DELETE   0xE74D
#define IC_DOWN     0xE70D
#define IC_UP       0xE70E
#define IC_RIGHT    0xE76C
#define IC_MORE     0xE712
#define IC_SYNC     0xE895
#define IC_DOWNLOAD 0xE896
#define IC_FOLDER   0xE8B7
#define IC_COPY     0xE8C8
#define IC_INFO     0xE946
#define IC_WARN     0xE7BA
#define IC_CONSOLE  0xE756
#define IC_ARROWUP  0xE74A

/* ---------- dialogs (dialogs.c) ---------- */
enum { FF_TEXT, FF_MULTI, FF_COMBO, FF_TOGGLE, FF_PATH, FF_NOTE };

typedef struct FormField {
    int    type;
    const WCHAR *label, *desc;
    WCHAR  value[2048];
    const WCHAR *const *options;  /* combo */
    int    nopt, sel;             /* combo selection                 */
    BOOL   on;                    /* toggle                          */
    BOOL   required, mono;
    const WCHAR *cue;
    /* runtime */
    HWND   h;
    int    y, hgt;
} FormField;

typedef struct Form {
    const WCHAR *title, *subtitle, *okText, *extraText;
    FormField *f;
    int    n;
    BOOL   danger, noCancel;
    int    width;
    int    maxPct;                /* max height, % of the work area (0 = 85) */
    void (*onChange)(struct Form *form, int field);
    void (*onExtra)(struct Form *form);
    void  *user;
    /* runtime */
    HWND   hwnd, pane;
    int    result, scroll, contentH, viewH, hover;
    BOOL   done;
    RECT   rcOk, rcCancel, rcExtra;
    Gfx    g, gp;
} Form;

int  form_run(HWND owner, Form *f);                 /* IDOK / IDCANCEL */
void form_set_text(Form *f, int i, const WCHAR *s);
void form_get_text(Form *f, int i);
BOOL confirm_box(HWND owner, const WCHAR *title, const WCHAR *msg, const WCHAR *ok, BOOL danger);
void message_box(HWND owner, const WCHAR *title, const WCHAR *msg);
