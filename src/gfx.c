/* gfx.c - software renderer on a 32-bit DIB back buffer.
 * Anti-aliased rounded rectangles and circles are rasterised here (per-pixel
 * coverage on the corners); text goes through GDI with ClearType. */
#include "app.h"

Fonts F;
int   g_dpi = 96;
static Gfx *G;

static WCHAR s_uiFace[LF_FACESIZE] = L"Segoe UI";
static WCHAR s_iconFace[LF_FACESIZE] = L"Segoe MDL2 Assets";
static WCHAR s_monoFace[LF_FACESIZE] = L"Consolas";

static int CALLBACK font_exists_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    (void)lf; (void)tm; (void)type;
    *(BOOL *)lp = TRUE;
    return 0;
}

static BOOL font_exists(const WCHAR *face)
{
    HDC dc = GetDC(NULL);
    LOGFONTW lf = { 0 };
    lf.lfCharSet = DEFAULT_CHARSET;
    copy_str(lf.lfFaceName, LF_FACESIZE, face);
    BOOL found = FALSE;
    EnumFontFamiliesExW(dc, &lf, font_exists_cb, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static HFONT mkfont(const WCHAR *face, int px, int weight, BOOL ct)
{
    return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ct ? CLEARTYPE_QUALITY : ANTIALIASED_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

void gfx_init_fonts(int dpi)
{
    static BOOL probed;
    if (!probed) {
        probed = TRUE;
        if (font_exists(L"Segoe UI Variable Text")) copy_str(s_uiFace, LF_FACESIZE, L"Segoe UI Variable Text");
        if (font_exists(L"Segoe Fluent Icons")) copy_str(s_iconFace, LF_FACESIZE, L"Segoe Fluent Icons");
        if (font_exists(L"Cascadia Mono")) copy_str(s_monoFace, LF_FACESIZE, L"Cascadia Mono");
    }
    HFONT *all = (HFONT *)&F;
    for (int i = 0; i < (int)(sizeof(Fonts) / sizeof(HFONT)); i++) if (all[i]) DeleteObject(all[i]);
    g_dpi = dpi;
    F.ui = mkfont(s_uiFace, 14, FW_NORMAL, TRUE);
    F.uiBold = mkfont(s_uiFace, 14, FW_SEMIBOLD, TRUE);
    F.sm = mkfont(s_uiFace, 12, FW_NORMAL, TRUE);
    F.smallBold = mkfont(s_uiFace, 12, FW_SEMIBOLD, TRUE);
    F.tiny = mkfont(s_uiFace, 11, FW_SEMIBOLD, TRUE);
    F.title = mkfont(s_uiFace, 23, FW_BOLD, TRUE);
    F.h1 = mkfont(s_uiFace, 19, FW_SEMIBOLD, TRUE);
    F.icon = mkfont(s_iconFace, 14, FW_NORMAL, FALSE);
    F.iconSmall = mkfont(s_iconFace, 11, FW_NORMAL, FALSE);
    F.iconLarge = mkfont(s_iconFace, 32, FW_NORMAL, FALSE);
    F.mono = mkfont(s_monoFace, 13, FW_NORMAL, TRUE);
    F.badge = mkfont(s_uiFace, 10, FW_BOLD, TRUE);
}

/* ---------- surface ---------- */
void gfx_resize(Gfx *g, int w, int h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (g->dc && g->w == w && g->h == h) return;
    if (!g->dc) {
        HDC s = GetDC(NULL);
        g->dc = CreateCompatibleDC(s);
        ReleaseDC(NULL, s);
        SetBkMode(g->dc, TRANSPARENT);
    }
    if (g->bmp) { SelectObject(g->dc, g->old); DeleteObject(g->bmp); }
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    g->bmp = CreateDIBSection(g->dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    g->old = SelectObject(g->dc, g->bmp);
    g->px = bits;
    g->w = w;
    g->h = h;
}

void gfx_destroy(Gfx *g)
{
    if (g->bmp) { SelectObject(g->dc, g->old); DeleteObject(g->bmp); }
    if (g->dc) DeleteDC(g->dc);
    if (g->rgn) DeleteObject(g->rgn);
    memset(g, 0, sizeof(*g));
}

void gfx_begin(Gfx *g)
{
    G = g;
    gfx_noclip();
}

void gfx_clip(int l, int t, int r, int b)
{
    if (l < 0) l = 0;
    if (t < 0) t = 0;
    if (r > G->w) r = G->w;
    if (b > G->h) b = G->h;
    SetRect(&G->clip, l, t, r, b);
    if (!G->rgn) G->rgn = CreateRectRgn(l, t, r, b); else SetRectRgn(G->rgn, l, t, r, b);
    SelectClipRgn(G->dc, G->rgn);
}

void gfx_noclip(void)
{
    SetRect(&G->clip, 0, 0, G->w, G->h);
    SelectClipRgn(G->dc, NULL);
}

void gfx_blit(HDC dst, int w, int h) { BitBlt(dst, 0, 0, w, h, G->dc, 0, 0, SRCCOPY); }

COLORREF mix(COLORREF a, COLORREF b, int t)
{
    int r = GetRValue(a) + ((GetRValue(b) - GetRValue(a)) * t) / 255;
    int g = GetGValue(a) + ((GetGValue(b) - GetGValue(a)) * t) / 255;
    int bl = GetBValue(a) + ((GetBValue(b) - GetBValue(a)) * t) / 255;
    return RGB(r, g, bl);
}

static inline DWORD to_px(COLORREF c) { return ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) | GetBValue(c); }

static inline void blend(DWORD *d, DWORD s, int a)     /* a: 0..256 */
{
    if (a >= 256) { *d = s; return; }
    if (a <= 0) return;
    DWORD x = *d;
    int r = (int)((x >> 16) & 255), g = (int)((x >> 8) & 255), b = (int)(x & 255);
    int sr = (int)((s >> 16) & 255), sg = (int)((s >> 8) & 255), sb = (int)(s & 255);
    r += ((sr - r) * a) >> 8;
    g += ((sg - g) * a) >> 8;
    b += ((sb - b) * a) >> 8;
    *d = ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
}

static void span(int x, int y, int w, DWORD c, int a)
{
    if (y < G->clip.top || y >= G->clip.bottom) return;
    int x0 = x < G->clip.left ? G->clip.left : x;
    int x1 = x + w > G->clip.right ? G->clip.right : x + w;
    DWORD *row = G->px + (size_t)y * G->w;
    if (a >= 256) for (int i = x0; i < x1; i++) row[i] = c;
    else for (int i = x0; i < x1; i++) blend(&row[i], c, a);
}

static void plot(int x, int y, DWORD c, int a)
{
    if (x < G->clip.left || x >= G->clip.right || y < G->clip.top || y >= G->clip.bottom) return;
    blend(G->px + (size_t)y * G->w + x, c, a);
}

void gfx_fill(int x, int y, int w, int h, COLORREF c) { gfx_fill_a(x, y, w, h, c, 255); }

void gfx_fill_a(int x, int y, int w, int h, COLORREF c, int a)
{
    DWORD p = to_px(c);
    int aa = a >= 255 ? 256 : a;
    for (int j = 0; j < h; j++) span(x, y + j, w, p, aa);
}

static inline float clampf(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

void gfx_rrect(int x, int y, int w, int h, float r, COLORREF c, int a)
{
    if (w <= 0 || h <= 0) return;
    if (r > w / 2.f) r = w / 2.f;
    if (r > h / 2.f) r = h / 2.f;
    if (r < 0.5f) { gfx_fill_a(x, y, w, h, c, a); return; }
    DWORD p = to_px(c);
    int aa = a >= 255 ? 256 : a;
    int ri = (int)ceilf(r);
    for (int j = 0; j < h; j++) {
        int py = y + j;
        if (py < G->clip.top || py >= G->clip.bottom) continue;
        float fy = j + 0.5f, vy = 0;
        if (fy < r) vy = r - fy;
        else if (fy > h - r) vy = fy - (h - r);
        if (vy <= 0) { span(x, py, w, p, aa); continue; }
        if (w > 2 * ri) {
            for (int i = 0; i < ri; i++) {
                float vx = r - (i + 0.5f);
                if (vx < 0) vx = 0;
                float cov = clampf(r - sqrtf(vx * vx + vy * vy) + 0.5f);
                int ca = (int)(cov * aa);
                plot(x + i, py, p, ca);
                plot(x + w - 1 - i, py, p, ca);
            }
            span(x + ri, py, w - 2 * ri, p, (int)(clampf(r - vy + 0.5f) * aa));
        } else {
            for (int i = 0; i < w; i++) {
                float fx = i + 0.5f, vx = 0;
                if (fx < r) vx = r - fx; else if (fx > w - r) vx = fx - (w - r);
                plot(x + i, py, p, (int)(clampf(r - sqrtf(vx * vx + vy * vy) + 0.5f) * aa));
            }
        }
    }
}

void gfx_rrect_border(int x, int y, int w, int h, float r, COLORREF fill, COLORREF border)
{
    int t = S(1) > 0 ? S(1) : 1;
    gfx_rrect(x, y, w, h, r, border, 255);
    gfx_rrect(x + t, y + t, w - 2 * t, h - 2 * t, r - t, fill, 255);
}

void gfx_circle(float cx, float cy, float r, COLORREF c, int a)
{
    DWORD p = to_px(c);
    int aa = a >= 255 ? 256 : a;
    int x0 = (int)floorf(cx - r - 1), x1 = (int)ceilf(cx + r + 1);
    int y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float cov = clampf(r - sqrtf(dx * dx + dy * dy) + 0.5f);
            if (cov > 0) plot(x, y, p, (int)(cov * aa));
        }
}

/* ---------- text ---------- */
void gfx_text(const WCHAR *s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT fmt)
{
    if (!s || w <= 0 || h <= 0) return;
    HGDIOBJ o = SelectObject(G->dc, f);
    SetTextColor(G->dc, c);
    RECT rc = { x, y, x + w, y + h };
    DrawTextW(G->dc, s, -1, &rc, fmt | DT_NOPREFIX);
    SelectObject(G->dc, o);
}

int gfx_text_w(const WCHAR *s, HFONT f)
{
    if (!s || !*s) return 0;
    HDC dc = G ? G->dc : NULL;
    BOOL own = !dc;
    if (own) dc = GetDC(NULL);
    HGDIOBJ o = SelectObject(dc, f);
    SIZE sz = { 0 };
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, o);
    if (own) ReleaseDC(NULL, dc);
    return sz.cx;
}

void gfx_glyph(WCHAR g, int x, int y, int w, int h, HFONT f, COLORREF c)
{
    WCHAR s[2] = { g, 0 };
    gfx_text(s, x, y, w, h, f, c, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---------- widgets ---------- */
void gfx_spinner(int cx, int cy, int r, COLORREF c, ULONGLONG t)
{
    const int N = 8;
    float phase = (float)(t % 960) / 960.f * N;
    for (int i = 0; i < N; i++) {
        float ang = (float)i / N * 6.2831853f - 1.5707963f;
        float d = phase - i;
        while (d < 0) d += N;
        int a = 255 - (int)(d * 200 / N);
        if (a < 40) a = 40;
        gfx_circle(cx + cosf(ang) * r, cy + sinf(ang) * r, r * 0.28f, c, a);
    }
}

void gfx_checkbox(int x, int y, int sz, BOOL on, BOOL partial, BOOL hover)
{
    float rad = (float)S(4);
    if (on || partial) {
        gfx_rrect(x, y, sz, sz, rad, hover ? C_ACCENT_HI : C_ACCENT, 255);
        if (on) gfx_glyph(IC_CHECK, x, y, sz, sz, F.iconSmall, C_WHITE);
        else gfx_fill(x + sz / 4, y + sz / 2 - S(1), sz / 2, S(2) > 1 ? S(2) : 2, C_WHITE);
    } else {
        gfx_rrect_border(x, y, sz, sz, rad, hover ? C_SURFACE2 : C_BG, hover ? C_TEXT3 : C_SURFACE3);
    }
}

void gfx_badge(int x, int y, int sz, const WCHAR *txt, COLORREF c)
{
    gfx_rrect(x, y, sz, sz, (float)S(6), c, 255);
    int lum = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
    gfx_text(txt, x, y, sz, sz, F.badge, lum > 170 ? RGB(30, 30, 30) : C_WHITE, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---------- app icon (drawn at runtime, no resource file needed) ---------- */
HICON make_app_icon(int size)
{
    Gfx g = { 0 }, *prev = G;
    gfx_resize(&g, size, size);
    gfx_begin(&g);
    gfx_fill(0, 0, size, size, RGB(0, 0, 0));
    gfx_rrect(0, 0, size, size, size * 0.24f, RGB(255, 255, 255), 255);     /* coverage mask */
    DWORD *mask = xmalloc((size_t)size * size * sizeof(DWORD));
    memcpy(mask, g.px, (size_t)size * size * sizeof(DWORD));
    gfx_fill(0, 0, size, size, RGB(0, 0, 0));
    HFONT f = CreateFontW(-(size * 7 / 10), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    gfx_text(L"M", 0, 0, size, size, f, RGB(255, 255, 255), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(f);
    DWORD acc = to_px(C_ACCENT);
    for (int i = 0; i < size * size; i++) {
        int cov = mask[i] & 255, txt = g.px[i] & 255;
        DWORD col = acc;
        blend(&col, 0xFFFFFF, txt + (txt >> 7));
        g.px[i] = ((DWORD)cov << 24) | col;
    }
    free(mask);
    HBITMAP bmMask = CreateBitmap(size, size, 1, 1, NULL);
    SelectObject(g.dc, g.old);
    ICONINFO ii = { TRUE, 0, 0, bmMask, g.bmp };
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(bmMask);
    DeleteObject(g.bmp);
    DeleteDC(g.dc);
    G = prev;
    return ic;
}

/* ---------- dark mode plumbing ---------- */
typedef BOOL (WINAPI *AllowDarkFn)(HWND, BOOL);
typedef int  (WINAPI *PrefModeFn)(int);
typedef void (WINAPI *FlushFn)(void);
static AllowDarkFn s_allowDark;

void dark_init(void)
{
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    /* Undocumented but stable since Windows 10 1903: dark context menus and
     * dark common controls. Silently skipped if unavailable. */
    PrefModeFn pref = (PrefModeFn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    FlushFn flush = (FlushFn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    s_allowDark = (AllowDarkFn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(133));
    if (pref) pref(2 /* ForceDark */);
    if (flush) flush();
}

void dark_window(HWND h)
{
    BOOL on = TRUE;
    DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof on);
    COLORREF cap = C_SIDE, txt = C_TEXT, border = C_DIVIDER;
    DwmSetWindowAttribute(h, 35 /* DWMWA_CAPTION_COLOR */, &cap, sizeof cap);
    DwmSetWindowAttribute(h, 36 /* DWMWA_TEXT_COLOR */, &txt, sizeof txt);
    DwmSetWindowAttribute(h, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof border);
    if (s_allowDark) s_allowDark(h, TRUE);
}

void dark_control(HWND h, const WCHAR *theme)
{
    if (s_allowDark) s_allowDark(h, TRUE);
    SetWindowTheme(h, theme ? theme : L"DarkMode_Explorer", NULL);
}
