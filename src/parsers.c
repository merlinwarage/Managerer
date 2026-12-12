/* parsers.c - turn package-manager output into package lists.
 *
 *   P_JSON   npm/pnpm/pip/conda/composer/pipx/PowerShell/... (shape-sniffing)
 *   P_TABLE  column tables with a dashes line (winget, scoop, dotnet tool)
 *   P_TEXT   line heuristics: name@ver, name==ver, name|ver|latest,
 *            "name (ver)", "name ver", "name old -> new", "[latest: x]"
 *   P_WORDS  first word per line (rustup toolchains)
 *   P_GO     `go version -m <dir>`
 *   P_FS_*   folder scans of Maven / Gradle / NuGet caches                 */
#include "app.h"

BOOL parser_is_fs(int k) { return k == P_FS_MAVEN || k == P_FS_GRADLE || k == P_FS_NUGET; }

/* ---------------- JSON ---------------- */
static const WCHAR *const K_NAME[]   = { L"name", L"Name", L"package", L"Package", L"Id", NULL };
static const WCHAR *const K_ID[]     = { L"Id", NULL };
static const WCHAR *const K_VER[]    = { L"version", L"InstalledVersion", L"current", L"installed_version",
                                         L"package_version", NULL };
static const WCHAR *const K_LATEST[] = { L"latest_version", L"latest", L"LatestVersion", L"Available",
                                         L"AvailableVersion", NULL };
static const WCHAR *const K_DESC[]   = { L"description", L"Summary", NULL };
static const WCHAR *const K_LOC[]    = { L"location", L"InstalledLocation", NULL };

static void json_pkg(JVal *o, const WCHAR *keyName, PkgList *out)
{
    if (!o || o->t != J_OBJ) return;
    const WCHAR *name = keyName ? keyName : json_str_any(o, K_NAME);
    if (!name) return;
    const WCHAR *ver = json_str_any(o, K_VER);
    WCHAR vbuf[64] = L"";
    if (!ver) {   /* PowerShell [version] serialised as an object */
        JVal *v = json_get(o, L"Version");
        if (v && v->t == J_OBJ) {
            const WCHAR *ma = json_text(json_get(v, L"Major")), *mi = json_text(json_get(v, L"Minor"));
            const WCHAR *bu = json_text(json_get(v, L"Build"));
            if (ma && mi) {
                _snwprintf_s(vbuf, 64, _TRUNCATE, L"%s.%s%s%s", ma, mi,
                             bu && wcscmp(bu, L"-1") ? L"." : L"", bu && wcscmp(bu, L"-1") ? bu : L"");
                ver = vbuf;
            }
        }
    }
    pkglist_add(out, name, json_str_any(o, K_ID), ver, json_str_any(o, K_LATEST),
                json_str_any(o, K_LOC), json_str_any(o, K_DESC));
}

static void json_dict(JVal *o, PkgList *out)
{
    if (!o || o->t != J_OBJ) return;
    for (int i = 0; i < o->n; i++) {
        JVal *v = o->v[i];
        if (v->t == J_OBJ) json_pkg(v, o->k[i], out);
        else if (v->t == J_STR) pkglist_add(out, o->k[i], NULL, v->s, NULL, NULL, NULL);
    }
}

static void json_collect(JVal *v, PkgList *out, int depth)
{
    if (!v || depth > 4) return;
    if (v->t == J_ARR) {
        for (int i = 0; i < v->n; i++) {
            JVal *e = v->v[i];
            if (e->t != J_OBJ) continue;
            JVal *deps = json_get(e, L"dependencies");      /* pnpm ls -g */
            if (deps && deps->t == J_OBJ) json_dict(deps, out);
            else json_pkg(e, NULL, out);
        }
        return;
    }
    if (v->t != J_OBJ) return;
    JVal *x;
    if ((x = json_get(v, L"dependencies")) && x->t == J_OBJ) { json_dict(x, out); return; }   /* npm ls   */
    if ((x = json_get(v, L"installed")) && x->t == J_ARR) { json_collect(x, out, depth + 1); return; } /* composer */
    if ((x = json_get(v, L"apps")) && x->t == J_ARR) { json_collect(x, out, depth + 1); return; }      /* scoop export */
    if ((x = json_get(v, L"venvs")) && x->t == J_OBJ) {                                                 /* pipx */
        for (int i = 0; i < x->n; i++) {
            JVal *mp = json_get(json_get(x->v[i], L"metadata"), L"main_package");
            const WCHAR *ver = json_text(json_get(mp, L"package_version"));
            const WCHAR *pkg = json_text(json_get(mp, L"package"));
            pkglist_add(out, pkg ? pkg : x->k[i], NULL, ver, NULL, NULL, NULL);
        }
        return;
    }
    if ((x = json_get(v, L"actions")) && x->t == J_OBJ) {   /* conda --dry-run: LINK = new versions */
        JVal *link = json_get(x, L"LINK");
        if (link && link->t == J_ARR)
            for (int i = 0; i < link->n; i++) {
                const WCHAR *n = json_text(json_get(link->v[i], L"name"));
                const WCHAR *ver = json_text(json_get(link->v[i], L"version"));
                if (n) pkglist_add(out, n, NULL, NULL, ver, NULL, NULL);
            }
        return;
    }
    if (json_str_any(v, K_NAME)) { json_pkg(v, NULL, out); return; }   /* single object */
    json_dict(v, out);                                                  /* npm/pnpm outdated */
}

/* ---------------- helpers ---------------- */
typedef struct { WCHAR **v; int n, cap; } Lines;

static void split_lines(WCHAR *text, Lines *L)
{
    L->v = NULL; L->n = L->cap = 0;
    WCHAR *p = text;
    while (p && *p) {
        WCHAR *e = wcschr(p, '\n');
        if (e) *e = 0;
        size_t n = wcslen(p);
        if (n && p[n - 1] == '\r') p[n - 1] = 0;
        if (L->n == L->cap) { L->cap = L->cap ? L->cap * 2 : 128; L->v = xrealloc(L->v, (size_t)L->cap * sizeof(WCHAR *)); }
        L->v[L->n++] = p;
        p = e ? e + 1 : NULL;
    }
}

static BOOL is_dash_line(const WCHAR *s)
{
    int dashes = 0;
    for (; *s; s++) {
        if (*s == '-' || *s == 0x2500) dashes++;
        else if (*s != ' ') return FALSE;
    }
    return dashes >= 3;
}

static BOOL is_ver(const WCHAR *t)
{
    if (*t == '"' || *t == '\'' || *t == '(' || *t == '[') t++;
    if (*t == 'v' || *t == 'V') t++;
    return iswdigit(*t) != 0;
}

static void clean_ver(WCHAR *dst, int cch, const WCHAR *src)
{
    while (*src == '"' || *src == '\'' || *src == '(' || *src == '[') src++;
    if ((*src == 'v' || *src == 'V') && iswdigit(src[1])) src++;
    copy_str(dst, cch, src);
    size_t n = wcslen(dst);
    while (n && wcschr(L":,)]\"';", dst[n - 1])) dst[--n] = 0;
}

static int tokenize(WCHAR *line, WCHAR **tok, int max)
{
    int n = 0;
    WCHAR *p = line;
    while (*p && n < max) {
        while (*p && iswspace(*p)) p++;
        if (!*p) break;
        tok[n++] = p;
        while (*p && !iswspace(*p)) p++;
        if (*p) *p++ = 0;
    }
    return n;
}

/* ---------------- text lines ---------------- */
static void text_line(WCHAR *raw, PkgList *out)
{
    WCHAR *line = wtrim(raw);
    if (!*line || *line == '#') return;
    WCHAR ver[128], lat[128];

    if (wcschr(line, '|')) {                                   /* choco -r: name|ver|latest|pinned */
        WCHAR *f[6] = { 0 }; int n = 0;
        WCHAR *ctx = NULL;
        WCHAR *cp = xwcsdup(line);
        for (WCHAR *t = wcstok_s(cp, L"|", &ctx); t && n < 6; t = wcstok_s(NULL, L"|", &ctx)) f[n++] = wtrim(t);
        if (n >= 2 && *f[0] && is_ver(f[1])) {
            clean_ver(ver, 128, f[1]);
            lat[0] = 0;
            if (n >= 3 && is_ver(f[2])) clean_ver(lat, 128, f[2]);
            pkglist_add(out, f[0], NULL, ver, lat, NULL, NULL);
        }
        free(cp);
        return;
    }
    WCHAR *eq = wcsstr(line, L"==");                          /* pip freeze */
    if (eq && eq > line && !wcschr(line, ' ')) {
        *eq = 0;
        pkglist_add(out, line, NULL, eq + 2, NULL, NULL, NULL);
        return;
    }
    size_t len = wcslen(line);
    WCHAR *par = wcsstr(line, L" (");                          /* gem: name (1.2, 1.1) / (1.0 < 1.1) */
    if (par && line[len - 1] == ')') {
        BOOL nameHasSpace = FALSE;
        for (WCHAR *q = line; q < par; q++) if (iswspace(*q)) nameHasSpace = TRUE;
        if (!nameHasSpace) {
            *par = 0;
            WCHAR *in = par + 2;
            in[wcslen(in) - 1] = 0;
            WCHAR *lt = wcsstr(in, L" < ");
            lat[0] = 0;
            if (lt) { *lt = 0; clean_ver(lat, 128, lt + 3); }
            WCHAR *comma = wcschr(in, ',');
            if (comma) *comma = 0;
            if (!wcsncmp(in, L"default: ", 9)) in += 9;
            if (is_ver(in)) {
                clean_ver(ver, 128, in);
                pkglist_add(out, line, NULL, ver, lat, NULL, NULL);
            }
            return;
        }
    }
    WCHAR *tok[32];
    WCHAR *cp = xwcsdup(line);
    int n = tokenize(cp, tok, 32);
    for (int i = 0; i < n; i++) {                              /* name@version (yarn, bun, volta) */
        WCHAR *t = tok[i];
        while (*t == '"' || *t == '\'') t++;
        WCHAR *at = wcsrchr(t, '@');
        if (at && at > t && is_ver(at + 1)) {
            *at = 0;
            clean_ver(ver, 128, at + 1);
            pkglist_add(out, t, NULL, ver, NULL, NULL, NULL);
            free(cp);
            return;
        }
    }
    if (n >= 2 && is_ver(tok[1]) && !is_ver(tok[0]) && tok[0][0] != '-') {   /* name ver ... */
        WCHAR name[512];
        copy_str(name, 512, tok[0]);
        size_t nl = wcslen(name);
        if (nl && name[nl - 1] == ':') name[nl - 1] = 0;
        clean_ver(ver, 128, tok[1]);
        lat[0] = 0;
        int descFrom = 2;
        if (n >= 4 && !wcscmp(tok[2], L"->")) { clean_ver(lat, 128, tok[3]); descFrom = 4; }
        for (int i = 2; i + 1 < n; i++)
            if (!_wcsicmp(tok[i], L"[latest:") || !_wcsicmp(tok[i], L"latest:") || !_wcsicmp(tok[i], L"(latest:")) {
                clean_ver(lat, 128, tok[i + 1]);
                descFrom = n;
            }
        WBuf d = { 0 };
        for (int i = descFrom; i < n; i++) { if (d.len) wb_addc(&d, ' '); wb_add(&d, tok[i]); }
        pkglist_add(out, name, NULL, ver, lat, NULL, d.s);
        wb_free(&d);
    }
    free(cp);
}

static void parse_textlines(WCHAR *text, PkgList *out)
{
    Lines L;
    split_lines(text, &L);
    for (int i = 0; i < L.n; i++) text_line(L.v[i], out);
    free(L.v);
}

static void parse_words(WCHAR *text, PkgList *out)
{
    Lines L;
    split_lines(text, &L);
    for (int i = 0; i < L.n; i++) {
        WCHAR *s = wtrim(L.v[i]);
        if (!*s) continue;
        WCHAR *sp = s;
        while (*sp && !iswspace(*sp)) sp++;
        WCHAR *rest = L"";
        if (*sp) { *sp = 0; rest = wtrim(sp + 1); }
        pkglist_add(out, s, NULL, NULL, NULL, NULL, rest);
    }
    free(L.v);
}

/* ---------------- tables ---------------- */
static int find_col(WCHAR names[][64], int n, const WCHAR *const *cands)
{
    for (; *cands; cands++)
        for (int i = 0; i < n; i++) if (!_wcsicmp(names[i], *cands)) return i;
    return -1;
}

static void cell(const WCHAR *line, int s, int e, WCHAR *out, int cch)
{
    int len = (int)wcslen(line);
    out[0] = 0;
    if (s >= len) return;
    if (e < 0 || e > len) e = len;
    int n = e - s;
    if (n >= cch) n = cch - 1;
    wcsncpy_s(out, cch, line + s, n);
    WCHAR *t = wtrim(out);
    if (t != out) memmove(out, t, (wcslen(t) + 1) * sizeof(WCHAR));
}

static void parse_table(WCHAR *text, PkgList *out)
{
    Lines L;
    split_lines(text, &L);
    int d = -1;
    for (int i = 1; i < L.n; i++) if (is_dash_line(L.v[i]) && !is_blank(L.v[i - 1])) { d = i; break; }
    if (d < 0) { free(L.v); return; }

    const WCHAR *hdr = L.v[d - 1], *dash = L.v[d];
    int start[16], ncol = 0;
    int dl = (int)wcslen(dash);
    while (dl && dash[dl - 1] == ' ') dl--;
    int firstDash = 0;
    while (firstDash < dl && dash[firstDash] == ' ') firstDash++;
    BOOL gaps = FALSE;
    for (int i = firstDash; i < dl; i++) if (dash[i] == ' ') gaps = TRUE;
    if (gaps) {                     /* PowerShell Format-Table: one dash run per column */
        for (int i = 0; i < dl && ncol < 16; i++)
            if (dash[i] != ' ' && (i == 0 || dash[i - 1] == ' ')) start[ncol++] = i;
    } else {                        /* winget / dotnet: columns start after 2+ spaces */
        int hl = (int)wcslen(hdr);
        for (int i = 0; i < hl && ncol < 16; i++)
            if (hdr[i] != ' ' && (i == 0 || (i >= 2 && hdr[i - 1] == ' ' && hdr[i - 2] == ' '))) start[ncol++] = i;
    }
    if (!ncol) { free(L.v); return; }
    WCHAR names[16][64];
    for (int c = 0; c < ncol; c++) cell(hdr, start[c], c + 1 < ncol ? start[c + 1] : -1, names[c], 64);

    static const WCHAR *const nName[] = { L"Name", L"Package Id", L"Package", L"Id", NULL };
    static const WCHAR *const nId[]   = { L"Id", L"Package Id", NULL };
    static const WCHAR *const nVer[]  = { L"Version", L"Installed Version", L"Installed", L"Current", NULL };
    static const WCHAR *const nLat[]  = { L"Available", L"Latest Version", L"Latest", L"Available Version", NULL };
    static const WCHAR *const nDesc[] = { L"Info", L"Description", L"Commands", L"Source", NULL };
    int cn = find_col(names, ncol, nName), ci = find_col(names, ncol, nId);
    int cv = find_col(names, ncol, nVer), cl = find_col(names, ncol, nLat), cd = find_col(names, ncol, nDesc);
    if (cn < 0) {                   /* localised headers: fall back to column order */
        cn = 0;
        if (ncol >= 5) { ci = 1; cv = 2; cl = 3; cd = -1; }
        else if (ncol == 4) { ci = 1; cv = 2; cd = 3; cl = -1; }
        else if (ncol >= 2) { ci = -1; cv = 1; cd = ncol > 2 ? 2 : -1; cl = -1; }
    }
    if (ci == cn) ci = -1;

    WCHAR vn[512], vi[512], vv[128], vl[128], vd[512];
    int rows = 0;
    for (int i = d + 1; i < L.n; i++) {
        const WCHAR *ln = L.v[i];
        if (is_blank(ln)) { if (rows) break; else continue; }
        if (is_dash_line(ln)) continue;
#define CELL(c, buf) if ((c) >= 0) cell(ln, start[c], (c) + 1 < ncol ? start[(c) + 1] : -1, buf, (int)(sizeof(buf) / sizeof(WCHAR))); else buf[0] = 0
        CELL(cn, vn); CELL(ci, vi); CELL(cv, vv); CELL(cl, vl); CELL(cd, vd);
#undef CELL
        if (!vn[0]) continue;
        if (ci >= 0 && !vi[0]) continue;            /* footer lines ("3 upgrades available.") */
        pkglist_add(out, vn, ci >= 0 ? vi : NULL, vv, vl, NULL, vd);
        rows++;
    }
    free(L.v);
}

/* ---------------- go version -m ---------------- */
static void parse_go(WCHAR *text, PkgList *out)
{
    Lines L;
    split_lines(text, &L);
    WCHAR file[MAX_PATH] = L"", path[512] = L"", ver[128] = L"";
#define FLUSH() if (path[0]) { pkglist_add(out, path, NULL, ver, NULL, file, PathFindFileNameW(file)); } path[0] = ver[0] = 0
    for (int i = 0; i < L.n; i++) {
        WCHAR *s = L.v[i];
        if (*s != '\t' && *s != ' ') {
            WCHAR *c = wcsstr(s, L": go");
            if (c) { FLUSH(); *c = 0; copy_str(file, MAX_PATH, s); }
            continue;
        }
        WCHAR *tok[6];
        int n = tokenize(s, tok, 6);
        if (n >= 2 && !wcscmp(tok[0], L"path")) copy_str(path, 512, tok[1]);
        else if (n >= 3 && !wcscmp(tok[0], L"mod")) clean_ver(ver, 128, tok[2]);
    }
    FLUSH();
#undef FLUSH
    free(L.v);
}

/* ---------------- dispatcher ---------------- */
void parse_output(int kind, WCHAR *text, PkgList *out)
{
    if (!text) return;
    normalize_cr(text);
    strip_ansi(text);
    switch (kind) {
    case P_JSON: {
        JVal *v = json_parse(text);
        json_collect(v, out, 0);
        json_free(v);
        break;
    }
    case P_TABLE: parse_table(text, out); break;
    case P_TEXT:  parse_textlines(text, out); break;
    case P_WORDS: parse_words(text, out); break;
    case P_GO:    parse_go(text, out); break;
    default: {
        WCHAR *t = text;
        while (*t && iswspace(*t)) t++;
        if (*t == '[' || *t == '{') {
            JVal *v = json_parse(t);
            if (v) { json_collect(v, out, 0); json_free(v); }
            if (out->count) break;
        }
        WCHAR *copy = xwcsdup(text);
        parse_table(copy, out);
        free(copy);
        if (!out->count) parse_textlines(text, out);
        break;
    }
    }
}

/* ---------------- folder scans ---------------- */
static void add_fs(PkgList *out, const WCHAR *name, const WCHAR *id, const WCHAR *ver, const WCHAR *loc)
{
    pkglist_add(out, name, id, ver, NULL, loc, NULL);
}

typedef void (*DirCb)(const WCHAR *dir, const WCHAR *name, void *ctx);

static int for_subdirs(const WCHAR *dir, DirCb cb, void *ctx, BOOL *hasPom)
{
    WCHAR pat[MAX_PATH * 2];
    _snwprintf_s(pat, MAX_PATH * 2, _TRUNCATE, L"%s\\*", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (cb) cb(dir, fd.cFileName, ctx);
            n++;
        } else if (hasPom) {
            size_t l = wcslen(fd.cFileName);
            if (l > 4 && !_wcsicmp(fd.cFileName + l - 4, L".pom")) *hasPom = TRUE;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

typedef struct { PkgList *out; const WCHAR *root; int depth; WCHAR **subs; int nsub, cap; } MvnCtx;

static void collect_sub(const WCHAR *dir, const WCHAR *name, void *c)
{
    MvnCtx *x = c;
    if (x->nsub == x->cap) { x->cap = x->cap ? x->cap * 2 : 16; x->subs = xrealloc(x->subs, (size_t)x->cap * sizeof(WCHAR *)); }
    WCHAR p[MAX_PATH * 2];
    _snwprintf_s(p, MAX_PATH * 2, _TRUNCATE, L"%s\\%s", dir, name);
    x->subs[x->nsub++] = xwcsdup(p);
}

static void mvn_scan(const WCHAR *root, const WCHAR *dir, int depth, PkgList *out)
{
    MvnCtx x = { out, root, depth, NULL, 0, 0 };
    BOOL pom = FALSE;
    for_subdirs(dir, collect_sub, &x, &pom);
    if (pom && depth >= 3) {
        /* dir = root\g\r\o\u\p\artifact\version */
        WCHAR buf[MAX_PATH * 2];
        copy_str(buf, MAX_PATH * 2, dir);
        WCHAR *v = wcsrchr(buf, '\\');
        if (v) {
            *v++ = 0;
            WCHAR *a = wcsrchr(buf, '\\');
            if (a) {
                *a++ = 0;
                size_t rl = wcslen(root);
                WCHAR *g = buf + (wcslen(buf) > rl ? rl + 1 : wcslen(buf));
                WCHAR group[MAX_PATH];
                copy_str(group, MAX_PATH, g);
                for (WCHAR *q = group; *q; q++) if (*q == '\\') *q = '.';
                WCHAR name[MAX_PATH * 2], id[MAX_PATH * 2];
                _snwprintf_s(name, MAX_PATH * 2, _TRUNCATE, L"%s:%s", group, a);
                _snwprintf_s(id, MAX_PATH * 2, _TRUNCATE, L"%s:%s:%s", group, a, v);
                add_fs(out, name, id, v, dir);
            }
        }
    } else if (depth < 24) {
        for (int i = 0; i < x.nsub; i++) mvn_scan(root, x.subs[i], depth + 1, out);
    }
    for (int i = 0; i < x.nsub; i++) free(x.subs[i]);
    free(x.subs);
}

static void nested_scan(const WCHAR *root, int levels, PkgList *out)
{
    /* levels 2: <id>\<version> (NuGet). levels 3: <group>\<artifact>\<version> (Gradle). */
    MvnCtx a = { 0 };
    for_subdirs(root, collect_sub, &a, NULL);
    for (int i = 0; i < a.nsub; i++) {
        MvnCtx b = { 0 };
        for_subdirs(a.subs[i], collect_sub, &b, NULL);
        for (int j = 0; j < b.nsub; j++) {
            if (levels == 2) {
                add_fs(out, PathFindFileNameW(a.subs[i]), NULL, PathFindFileNameW(b.subs[j]), b.subs[j]);
                continue;
            }
            MvnCtx c = { 0 };
            for_subdirs(b.subs[j], collect_sub, &c, NULL);
            for (int k = 0; k < c.nsub; k++) {
                WCHAR name[MAX_PATH * 2], id[MAX_PATH * 2];
                const WCHAR *g = PathFindFileNameW(a.subs[i]), *ar = PathFindFileNameW(b.subs[j]);
                const WCHAR *v = PathFindFileNameW(c.subs[k]);
                _snwprintf_s(name, MAX_PATH * 2, _TRUNCATE, L"%s:%s", g, ar);
                _snwprintf_s(id, MAX_PATH * 2, _TRUNCATE, L"%s:%s:%s", g, ar, v);
                add_fs(out, name, id, v, c.subs[k]);
            }
            for (int k = 0; k < c.nsub; k++) free(c.subs[k]);
            free(c.subs);
        }
        for (int j = 0; j < b.nsub; j++) free(b.subs[j]);
        free(b.subs);
    }
    for (int i = 0; i < a.nsub; i++) free(a.subs[i]);
    free(a.subs);
}

void scan_fs(int kind, const WCHAR *root, PkgList *out)
{
    if (!root || !*root || !dir_exists(root)) return;
    if (kind == P_FS_MAVEN) mvn_scan(root, root, 0, out);
    else if (kind == P_FS_GRADLE) nested_scan(root, 3, out);
    else if (kind == P_FS_NUGET) nested_scan(root, 2, out);
}
