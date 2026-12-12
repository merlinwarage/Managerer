/* util.c - memory, strings, encodings, files, package lists */
#include "app.h"

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) FatalAppExitW(0, L"Managerer: out of memory");
    return p;
}

void *xcalloc(size_t c, size_t n)
{
    void *p = calloc(c ? c : 1, n ? n : 1);
    if (!p) FatalAppExitW(0, L"Managerer: out of memory");
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) FatalAppExitW(0, L"Managerer: out of memory");
    return q;
}

WCHAR *xwcsdup(const WCHAR *s)
{
    if (!s) return NULL;
    size_t n = wcslen(s) + 1;
    WCHAR *d = xmalloc(n * sizeof(WCHAR));
    memcpy(d, s, n * sizeof(WCHAR));
    return d;
}

WCHAR *xwcsndup(const WCHAR *s, size_t n)
{
    WCHAR *d = xmalloc((n + 1) * sizeof(WCHAR));
    memcpy(d, s, n * sizeof(WCHAR));
    d[n] = 0;
    return d;
}

void copy_str(WCHAR *dst, int cch, const WCHAR *src)
{
    if (cch <= 0) return;
    if (!src) { dst[0] = 0; return; }
    wcsncpy_s(dst, cch, src, _TRUNCATE);
}

BOOL is_blank(const WCHAR *s)
{
    if (!s) return TRUE;
    while (*s) { if (!iswspace(*s)) return FALSE; s++; }
    return TRUE;
}

/* ---------- growable wide buffer ---------- */
void wb_addn(WBuf *b, const WCHAR *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 256;
        while (nc < b->len + n + 1) nc *= 2;
        b->s = xrealloc(b->s, nc * sizeof(WCHAR));
        b->cap = nc;
    }
    memcpy(b->s + b->len, s, n * sizeof(WCHAR));
    b->len += n;
    b->s[b->len] = 0;
}
void wb_add(WBuf *b, const WCHAR *s) { if (s) wb_addn(b, s, wcslen(s)); }
void wb_addc(WBuf *b, WCHAR c) { wb_addn(b, &c, 1); }
void wb_free(WBuf *b) { free(b->s); b->s = NULL; b->len = b->cap = 0; }

/* ---------- encodings ----------
 * Child processes print UTF-8 (node, python with PYTHONUTF8, go, rust) or the
 * OEM code page (.NET tools, cmd). Try strict UTF-8 first, fall back to OEM.
 * UTF-16LE (some PowerShell redirections) is detected by its zero bytes. */
WCHAR *bytes_to_wide(const char *s, size_t len)
{
    if (len >= 3 && (BYTE)s[0] == 0xEF && (BYTE)s[1] == 0xBB && (BYTE)s[2] == 0xBF) { s += 3; len -= 3; }
    if (len >= 2 && (((BYTE)s[0] == 0xFF && (BYTE)s[1] == 0xFE) || (len >= 4 && s[1] == 0 && s[3] == 0 && s[0] && s[2]))) {
        if ((BYTE)s[0] == 0xFF && (BYTE)s[1] == 0xFE) { s += 2; len -= 2; }
        size_t n = len / 2;
        WCHAR *w = xmalloc((n + 1) * sizeof(WCHAR));
        memcpy(w, s, n * sizeof(WCHAR));
        w[n] = 0;
        return w;
    }
    if (len == 0) { WCHAR *w = xmalloc(sizeof(WCHAR)); w[0] = 0; return w; }
    int ilen = (int)(len > 0x7fffffff ? 0x7fffffff : len);
    UINT cp = CP_UTF8; DWORD fl = MB_ERR_INVALID_CHARS;
    int n = MultiByteToWideChar(cp, fl, s, ilen, NULL, 0);
    if (n <= 0) { cp = GetOEMCP(); fl = 0; n = MultiByteToWideChar(cp, fl, s, ilen, NULL, 0); }
    WCHAR *w = xmalloc(((size_t)n + 1) * sizeof(WCHAR));
    MultiByteToWideChar(cp, fl, s, ilen, w, n);
    w[n] = 0;
    return w;
}

char *wide_to_utf8(const WCHAR *w, int *outLen)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = xmalloc(n > 0 ? n : 1);
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else s[0] = 0;
    if (outLen) *outLen = n > 0 ? n - 1 : 0;
    return s;
}

/* Remove ANSI escape sequences and stray control characters, in place. */
void strip_ansi(WCHAR *s)
{
    WCHAR *d = s;
    while (*s) {
        if (*s == 0x1B) {
            s++;
            if (*s == '[') {                       /* CSI ... final byte */
                s++;
                while (*s && !(*s >= 0x40 && *s <= 0x7E)) s++;
                if (*s) s++;
            } else if (*s == ']') {                /* OSC ... BEL or ST */
                s++;
                while (*s && *s != 7 && !(*s == 0x1B && s[1] == '\\')) s++;
                if (*s == 7) s++; else if (*s) s += 2;
            } else if (*s) s++;
            continue;
        }
        if (*s < 32 && *s != '\t' && *s != '\n' && *s != '\r') { s++; continue; }
        *d++ = *s++;
    }
    *d = 0;
}

/* Spinners/progress bars overwrite a line with '\r'. Keep, per line, only the
 * text after the last '\r' that is not part of a "\r\n" pair. In place. */
void normalize_cr(WCHAR *s)
{
    WCHAR *r = s, *w = s;
    while (*r) {
        WCHAR *eol = wcschr(r, '\n');
        WCHAR *end = eol ? eol : r + wcslen(r);
        WCHAR *e2 = end;
        if (e2 > r && e2[-1] == '\r') e2--;
        WCHAR *start = r;
        for (WCHAR *p = r; p < e2; p++) if (*p == '\r') start = p + 1;
        size_t n = (size_t)(e2 - start);
        memmove(w, start, n * sizeof(WCHAR));
        w += n;
        if (eol) { *w++ = '\n'; r = eol + 1; } else r = end;
    }
    *w = 0;
}

WCHAR *wtrim(WCHAR *s)
{
    while (*s && iswspace(*s)) s++;
    size_t n = wcslen(s);
    while (n && iswspace(s[n - 1])) s[--n] = 0;
    return s;
}

BOOL file_exists(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

BOOL dir_exists(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

WCHAR *expand_env(const WCHAR *s)
{
    DWORD n = ExpandEnvironmentStringsW(s, NULL, 0);
    WCHAR *d = xmalloc((n + 2) * sizeof(WCHAR));
    ExpandEnvironmentStringsW(s, d, n + 1);
    return d;
}

/* list: ';'-separated paths with %ENV% vars. Unexpanded vars are skipped. */
BOOL first_existing(const WCHAR *list, BOOL wantDir, WCHAR *out, int cch)
{
    if (!list || !*list) return FALSE;
    WCHAR *dup = xwcsdup(list), *ctx = NULL;
    BOOL ok = FALSE;
    for (WCHAR *tok = wcstok_s(dup, L";", &ctx); tok; tok = wcstok_s(NULL, L";", &ctx)) {
        WCHAR *e = expand_env(wtrim(tok));
        if (*e && !wcschr(e, '%') && (wantDir ? dir_exists(e) : file_exists(e))) {
            copy_str(out, cch, e);
            ok = TRUE;
        }
        free(e);
        if (ok) break;
    }
    free(dup);
    return ok;
}

/* Find the first "1.2.3"-like token in text. */
void extract_version(const WCHAR *t, WCHAR *out, int cch)
{
    out[0] = 0;
    if (!t) return;
    for (const WCHAR *p = t; *p; p++) {
        if (!iswdigit(*p)) continue;
        if (p > t && (iswalnum(p[-1]) && p[-1] != 'v' && p[-1] != 'o')) continue;
        const WCHAR *q = p;
        while (iswdigit(*q)) q++;
        if (*q != '.' || !iswdigit(q[1])) { p = q - 1; continue; }
        while (iswalnum(*q) || *q == '.' || *q == '-' || *q == '+' || *q == '_') q++;
        while (q > p && (q[-1] == '.' || q[-1] == '-')) q--;
        int n = (int)(q - p);
        if (n >= cch) n = cch - 1;
        wcsncpy_s(out, cch, p, n);
        return;
    }
    /* no dotted version: first line, shortened */
    const WCHAR *e = wcschr(t, '\n');
    int n = e ? (int)(e - t) : (int)wcslen(t);
    if (n > 24) n = 24;
    if (n >= cch) n = cch - 1;
    wcsncpy_s(out, cch, t, n);
    wtrim(out);
}

WCHAR *read_file_utf(const WCHAR *path)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart > 64 * 1024 * 1024) { CloseHandle(h); return NULL; }
    char *buf = xmalloc((size_t)sz.QuadPart + 1);
    DWORD rd = 0;
    ReadFile(h, buf, (DWORD)sz.QuadPart, &rd, NULL);
    CloseHandle(h);
    WCHAR *w = bytes_to_wide(buf, rd);
    free(buf);
    return w;
}

BOOL write_file_utf8(const WCHAR *path, const WCHAR *text)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    int n = 0;
    char *u = wide_to_utf8(text, &n);
    DWORD wr = 0;
    BOOL ok = WriteFile(h, u, (DWORD)n, &wr, NULL) && wr == (DWORD)n;
    free(u);
    CloseHandle(h);
    return ok;
}

void clipboard_set(HWND h, const WCHAR *text)
{
    if (!OpenClipboard(h)) return;
    EmptyClipboard();
    size_t n = (wcslen(text) + 1) * sizeof(WCHAR);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
    if (g) {
        void *p = GlobalLock(g);
        memcpy(p, text, n);
        GlobalUnlock(g);
        if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    CloseClipboard();
}

void format_ago(ULONGLONG ms, WCHAR *out, int cch)
{
    ULONGLONG s = ms / 1000;
    if (s < 10) copy_str(out, cch, L"just now");
    else if (s < 60) _snwprintf_s(out, cch, _TRUNCATE, L"%llus ago", s);
    else if (s < 3600) _snwprintf_s(out, cch, _TRUNCATE, L"%llum ago", s / 60);
    else _snwprintf_s(out, cch, _TRUNCATE, L"%lluh ago", s / 3600);
}

/* ---------- package lists ---------- */
static WCHAR *dup_or_empty(const WCHAR *s) { return xwcsdup(s ? s : L""); }

void pkglist_add(PkgList *l, const WCHAR *name, const WCHAR *id, const WCHAR *ver,
                 const WCHAR *latest, const WCHAR *loc, const WCHAR *desc)
{
    if (!name || !*name) return;
    if (l->count == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->items = xrealloc(l->items, (size_t)l->cap * sizeof(Package));
    }
    Package *p = &l->items[l->count++];
    p->name = dup_or_empty(name);
    p->id = dup_or_empty(id && *id ? id : name);
    p->version = dup_or_empty(ver);
    p->latest = dup_or_empty(latest);
    p->loc = dup_or_empty(loc);
    p->desc = dup_or_empty(desc);
    p->sel = FALSE;
}

void pkglist_clear(PkgList *l)
{
    for (int i = 0; i < l->count; i++) {
        Package *p = &l->items[i];
        free(p->name); free(p->id); free(p->version); free(p->latest); free(p->loc); free(p->desc);
    }
    free(l->items);
    l->items = NULL;
    l->count = l->cap = 0;
}

Package *pkglist_find(PkgList *l, const WCHAR *key)
{
    for (int i = 0; i < l->count; i++)
        if (!_wcsicmp(l->items[i].id, key) || !_wcsicmp(l->items[i].name, key)) return &l->items[i];
    return NULL;
}

BOOL pkg_outdated(const Package *p)
{
    if (!p->latest[0] || !p->version[0]) return FALSE;
    if (!_wcsicmp(p->latest, p->version)) return FALSE;
    if (!_wcsicmp(p->latest, L"Unknown")) return FALSE;
    /* a "latest" lower than installed (pre-releases) is not an update */
    return StrCmpLogicalW(p->latest, p->version) > 0;
}
