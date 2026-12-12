/* dialogs.c - modal, custom-drawn forms (settings-card style).
 * Top-level window = footer with buttons; a scrolling child "pane" holds the
 * title, cards and the native EDIT / COMBOBOX controls. */
#include "app.h"

#define FORM_CLASS L"ManagererForm"
#define PANE_CLASS L"ManagererFormPane"

static HBRUSH s_brSurface;

static int measure_wrap(const WCHAR *s, HFONT f, int w)
{
    if (!s || !*s || w <= 0) return 0;
    HDC dc = GetDC(NULL);
    HGDIOBJ o = SelectObject(dc, f);
    RECT rc = { 0, 0, w, 0 };
    DrawTextW(dc, s, -1, &rc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    SelectObject(dc, o);
    ReleaseDC(NULL, dc);
    return rc.bottom;
}

static BOOL right_ctrl(const FormField *ff) { return ff->type == FF_COMBO || ff->type == FF_TOGGLE; }

/* Geometry of a field's control, in pane coordinates (unscrolled). */
typedef struct { RECT card, label, desc, frame, browse, toggle; } FieldGeo;

static void field_geo(Form *f, int i, int paneW, FieldGeo *g)
{
    FormField *ff = &f->f[i];
    int pad = S(24), cp = S(16);
    int cw = paneW - 2 * pad;
    int rw = right_ctrl(ff) ? S(230) : 0;
    SetRect(&g->card, pad, ff->y, pad + cw, ff->y + ff->hgt);
    int ty = ff->y + cp;
    int lh = ff->label && *ff->label ? S(20) : 0;
    SetRect(&g->label, pad + cp, ty, pad + cw - cp - rw, ty + lh);
    int dh = measure_wrap(ff->desc, F.sm, cw - 2 * cp - rw);
    SetRect(&g->desc, pad + cp, ty + lh + (lh && dh ? S(2) : 0), pad + cw - cp - rw, ty + lh + dh + (lh && dh ? S(2) : 0));
    SetRectEmpty(&g->frame);
    SetRectEmpty(&g->browse);
    SetRectEmpty(&g->toggle);
    if (ff->type == FF_TEXT || ff->type == FF_PATH || ff->type == FF_MULTI) {
        int y = g->desc.bottom + S(10);
        int h = ff->type == FF_MULTI ? S(100) : S(34);
        int right = pad + cw - cp;
        if (ff->type == FF_PATH) {
            SetRect(&g->browse, right - S(88), y, right, y + h);
            right -= S(96);
        }
        SetRect(&g->frame, pad + cp, y, right, y + h);
    } else if (ff->type == FF_COMBO) {
        int cy = ff->y + ff->hgt / 2 - S(17);
        SetRect(&g->frame, pad + cw - cp - S(220), cy, pad + cw - cp, cy + S(34));
    } else if (ff->type == FF_TOGGLE) {
        int cy = ff->y + ff->hgt / 2 - S(11);
        SetRect(&g->toggle, pad + cw - cp - S(44), cy, pad + cw - cp, cy + S(22));
    }
}

static int subtitle_h(Form *f, int paneW)
{
    return measure_wrap(f->subtitle, F.ui, paneW - 2 * S(24));
}

static void form_layout(Form *f)
{
    RECT rc;
    GetClientRect(f->pane, &rc);
    int w = rc.right;
    int y = S(22) + S(30);
    if (f->subtitle) y += subtitle_h(f, w) + S(6);
    y += S(14);
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        ff->y = y;
        ff->hgt = 0;
        FieldGeo g;
        int cp = S(16);
        ff->hgt = 1000;                 /* provisional, only label/desc matter */
        field_geo(f, i, w, &g);
        int h;
        if (ff->type == FF_TEXT || ff->type == FF_PATH || ff->type == FF_MULTI) {
            h = (g.desc.bottom - y) + S(10) + (ff->type == FF_MULTI ? S(100) : S(34)) + cp;
        } else if (right_ctrl(ff)) {
            int t = g.desc.bottom - y - cp;
            if (t < S(34)) t = S(34);
            h = t + 2 * cp;
        } else {
            h = g.desc.bottom - y + cp;
        }
        ff->hgt = h;
        y += h + S(10);
    }
    f->contentH = y + S(14);
    f->viewH = rc.bottom;
    int maxScroll = f->contentH - f->viewH;
    if (maxScroll < 0) maxScroll = 0;
    if (f->scroll > maxScroll) f->scroll = maxScroll;
    if (f->scroll < 0) f->scroll = 0;

    HDWP dw = BeginDeferWindowPos(f->n + 1);
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        if (!ff->h) continue;
        FieldGeo g;
        field_geo(f, i, w, &g);
        RECT r = g.frame;
        OffsetRect(&r, 0, -f->scroll);
        if (ff->type == FF_COMBO) {
            dw = DeferWindowPos(dw, ff->h, NULL, r.left, r.top + S(4), r.right - r.left, S(300), SWP_NOZORDER | SWP_NOACTIVATE);
        } else if (ff->type == FF_MULTI) {
            dw = DeferWindowPos(dw, ff->h, NULL, r.left + S(10), r.top + S(7), r.right - r.left - S(14), r.bottom - r.top - S(12),
                                SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            HFONT fnt = ff->mono ? F.mono : F.ui;
            TEXTMETRICW tm;
            HDC dc = GetDC(NULL);
            HGDIOBJ o = SelectObject(dc, fnt);
            GetTextMetricsW(dc, &tm);
            SelectObject(dc, o);
            ReleaseDC(NULL, dc);
            int eh = tm.tmHeight + S(2);
            dw = DeferWindowPos(dw, ff->h, NULL, r.left + S(11), r.top + (r.bottom - r.top - eh) / 2,
                                r.right - r.left - S(20), eh, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    EndDeferWindowPos(dw);
    InvalidateRect(f->pane, NULL, FALSE);
}

void form_set_text(Form *f, int i, const WCHAR *s)
{
    copy_str(f->f[i].value, 2048, s ? s : L"");
    if (f->f[i].h) SetWindowTextW(f->f[i].h, f->f[i].value);
}

void form_get_text(Form *f, int i)
{
    if (f->f[i].h && f->f[i].type != FF_COMBO) GetWindowTextW(f->f[i].h, f->f[i].value, 2048);
}

static void form_collect(Form *f)
{
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        if (ff->type == FF_COMBO && ff->h) ff->sel = (int)SendMessageW(ff->h, CB_GETCURSEL, 0, 0);
        else form_get_text(f, i);
    }
}

static void form_submit(Form *f)
{
    form_collect(f);
    for (int i = 0; i < f->n; i++) {
        if (f->f[i].required && is_blank(f->f[i].value)) {
            SetFocus(f->f[i].h);
            FLASHWINFO fw = { sizeof fw, f->hwnd, FLASHW_CAPTION, 2, 0 };
            FlashWindowEx(&fw);
            MessageBeep(MB_ICONWARNING);
            return;
        }
    }
    f->result = IDOK;
    f->done = TRUE;
}

static void browse(Form *f, int i)
{
    WCHAR file[MAX_PATH];
    GetWindowTextW(f->f[i].h, file, MAX_PATH);
    if (wcschr(file, '%')) file[0] = 0;
    OPENFILENAMEW of = { sizeof of };
    of.hwndOwner = f->hwnd;
    of.lpstrFilter = L"Programs (*.exe;*.cmd;*.bat)\0*.exe;*.cmd;*.bat\0All files\0*.*\0";
    of.lpstrFile = file;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (GetOpenFileNameW(&of)) SetWindowTextW(f->f[i].h, file);
}

/* ---------------- pane ---------------- */
static void pane_paint(Form *f, HDC hdc)
{
    RECT rc;
    GetClientRect(f->pane, &rc);
    gfx_resize(&f->gp, rc.right, rc.bottom);
    gfx_begin(&f->gp);
    gfx_fill(0, 0, rc.right, rc.bottom, C_BG);
    int pad = S(24), off = -f->scroll;
    gfx_text(f->title, pad, S(18) + off, rc.right - 2 * pad, S(34), F.title, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (f->subtitle)
        gfx_text(f->subtitle, pad, S(22) + S(32) + off, rc.right - 2 * pad, subtitle_h(f, rc.right) + S(4), F.ui, C_TEXT2, DT_WORDBREAK);
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        FieldGeo g;
        field_geo(f, i, rc.right, &g);
        OffsetRect(&g.card, 0, off); OffsetRect(&g.label, 0, off); OffsetRect(&g.desc, 0, off);
        OffsetRect(&g.frame, 0, off); OffsetRect(&g.browse, 0, off); OffsetRect(&g.toggle, 0, off);
        if (g.card.bottom < 0 || g.card.top > rc.bottom) continue;
        if (ff->type == FF_NOTE) {
            gfx_rrect(g.card.left, g.card.top, g.card.right - g.card.left, g.card.bottom - g.card.top, (float)S(8),
                      mix(C_BG, C_ACCENT, 28), 255);
            gfx_rrect(g.card.left, g.card.top, S(3), g.card.bottom - g.card.top, (float)S(1), C_ACCENT, 255);
        } else {
            gfx_rrect_border(g.card.left, g.card.top, g.card.right - g.card.left, g.card.bottom - g.card.top, (float)S(8),
                             C_SIDE, C_DIVIDER);
        }
        if (ff->label && *ff->label) {
            WCHAR lbl[160];
            _snwprintf_s(lbl, 160, _TRUNCATE, L"%s%s", ff->label, ff->required ? L"  *" : L"");
            gfx_text(lbl, g.label.left, g.label.top, g.label.right - g.label.left, g.label.bottom - g.label.top,
                     F.uiBold, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        }
        if (ff->desc)
            gfx_text(ff->desc, g.desc.left, g.desc.top, g.desc.right - g.desc.left, g.desc.bottom - g.desc.top + S(2),
                     F.sm, ff->type == FF_NOTE ? C_TEXT2 : C_TEXT3, DT_WORDBREAK);
        if (!IsRectEmpty(&g.frame) && ff->type != FF_COMBO) {
            BOOL focus = ff->h && GetFocus() == ff->h;
            gfx_rrect_border(g.frame.left, g.frame.top, g.frame.right - g.frame.left, g.frame.bottom - g.frame.top,
                             (float)S(6), C_SURFACE, focus ? C_ACCENT : C_BORDER);
        }
        if (!IsRectEmpty(&g.browse)) {
            BOOL hv = f->hover == 1000 + i;
            gfx_rrect_border(g.browse.left, g.browse.top, g.browse.right - g.browse.left, g.browse.bottom - g.browse.top,
                             (float)S(6), hv ? C_SURFACE3 : C_SURFACE2, C_BORDER);
            gfx_text(L"Browse\x2026", g.browse.left, g.browse.top, g.browse.right - g.browse.left,
                     g.browse.bottom - g.browse.top, F.ui, C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        if (!IsRectEmpty(&g.toggle)) {
            int tw = g.toggle.right - g.toggle.left, th = g.toggle.bottom - g.toggle.top;
            BOOL hv = f->hover == 2000 + i;
            if (ff->on) gfx_rrect(g.toggle.left, g.toggle.top, tw, th, th / 2.f, hv ? C_ACCENT_HI : C_ACCENT, 255);
            else gfx_rrect_border(g.toggle.left, g.toggle.top, tw, th, th / 2.f, C_SURFACE, hv ? C_TEXT2 : C_TEXT3);
            float kx = ff->on ? (float)(g.toggle.right - th / 2) : (float)(g.toggle.left + th / 2);
            gfx_circle(kx, g.toggle.top + th / 2.f, th / 2.f - S(4), ff->on ? C_WHITE : C_TEXT2, 255);
        }
    }
    /* thin scrollbar */
    if (f->contentH > f->viewH) {
        int trackH = rc.bottom - S(8);
        int th = trackH * f->viewH / f->contentH;
        if (th < S(30)) th = S(30);
        int ty = S(4) + (trackH - th) * f->scroll / (f->contentH - f->viewH);
        gfx_rrect(rc.right - S(7), ty, S(4), th, (float)S(2), C_SURFACE3, 255);
    }
    gfx_blit(hdc, rc.right, rc.bottom);
}

static int pane_hit(Form *f, int x, int y)
{
    RECT rc;
    GetClientRect(f->pane, &rc);
    POINT pt = { x, y + f->scroll };
    for (int i = 0; i < f->n; i++) {
        FieldGeo g;
        field_geo(f, i, rc.right, &g);
        if (PtInRect(&g.browse, pt)) return 1000 + i;
        if (f->f[i].type == FF_TOGGLE && PtInRect(&g.card, pt)) return 2000 + i;
    }
    return 0;
}

static LRESULT CALLBACK pane_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    Form *f = (Form *)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (f) pane_paint(f, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE: if (f) form_layout(f); return 0;
    case WM_MOUSEWHEEL: {
        if (!f) break;
        f->scroll -= GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA;
        form_layout(f);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!f) break;
        int hv = pane_hit(f, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (hv != f->hover) { f->hover = hv; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE: if (f && f->hover) { f->hover = 0; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_LBUTTONDOWN: {
        if (!f) break;
        int hv = pane_hit(f, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (hv >= 2000) { FormField *ff = &f->f[hv - 2000]; ff->on = !ff->on; InvalidateRect(h, NULL, FALSE); if (f->onChange) f->onChange(f, hv - 2000); }
        else if (hv >= 1000) browse(f, hv - 1000);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_SURFACE);
        return (LRESULT)s_brSurface;
    case WM_COMMAND:
        if (!f) break;
        if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) {
            /* keep the focused field visible and redraw focus rings */
            HWND c = (HWND)lp;
            for (int i = 0; i < f->n; i++)
                if (f->f[i].h == c && HIWORD(wp) == EN_SETFOCUS) {
                    int top = f->f[i].y - S(10), bot = f->f[i].y + f->f[i].hgt + S(10);
                    if (top < f->scroll) { f->scroll = top; form_layout(f); }
                    else if (bot > f->scroll + f->viewH) { f->scroll = bot - f->viewH; form_layout(f); }
                }
            InvalidateRect(h, NULL, FALSE);
        }
        if (HIWORD(wp) == CBN_SELCHANGE && f->onChange) {
            for (int i = 0; i < f->n; i++)
                if (f->f[i].h == (HWND)lp) { f->f[i].sel = (int)SendMessageW(f->f[i].h, CB_GETCURSEL, 0, 0); f->onChange(f, i); }
        }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ---------------- top-level (footer) ---------------- */
static void footer_paint(Form *f, HDC hdc)
{
    RECT rc;
    GetClientRect(f->hwnd, &rc);
    int fh = S(64);
    gfx_resize(&f->g, rc.right, fh);
    gfx_begin(&f->g);
    gfx_fill(0, 0, rc.right, fh, C_SIDE);
    gfx_fill(0, 0, rc.right, S(1), C_DIVIDER);
    int bh = S(36), by = (fh - bh) / 2, x = rc.right - S(24);
    const WCHAR *ok = f->okText ? f->okText : L"OK";
    int ow = gfx_text_w(ok, F.uiBold) + S(36);
    if (ow < S(96)) ow = S(96);
    x -= ow;
    SetRect(&f->rcOk, x, by, x + ow, by + bh);
    COLORREF base = f->danger ? RGB(220, 60, 60) : C_ACCENT;
    gfx_rrect(x, by, ow, bh, (float)S(8), f->hover == 1 ? mix(base, C_WHITE, 30) : base, 255);
    gfx_text(ok, x, by, ow, bh, F.uiBold, C_WHITE, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetRectEmpty(&f->rcCancel);
    if (!f->noCancel) {
        int cw = gfx_text_w(L"Cancel", F.ui) + S(36);
        x -= cw + S(10);
        SetRect(&f->rcCancel, x, by, x + cw, by + bh);
        gfx_rrect_border(x, by, cw, bh, (float)S(8), f->hover == 2 ? C_SURFACE3 : C_SURFACE2, C_BORDER);
        gfx_text(L"Cancel", x, by, cw, bh, F.ui, C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SetRectEmpty(&f->rcExtra);
    if (f->extraText) {
        int ew = gfx_text_w(f->extraText, F.ui) + S(36);
        SetRect(&f->rcExtra, S(24), by, S(24) + ew, by + bh);
        gfx_rrect_border(S(24), by, ew, bh, (float)S(8), f->hover == 3 ? C_SURFACE3 : C_SURFACE2, C_BORDER);
        gfx_text(f->extraText, S(24), by, ew, bh, F.ui, C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    BitBlt(hdc, 0, rc.bottom - fh, rc.right, fh, f->g.dc, 0, 0, SRCCOPY);
}

static int footer_hit(Form *f, int x, int y)
{
    RECT rc;
    GetClientRect(f->hwnd, &rc);
    POINT pt = { x, y - (rc.bottom - S(64)) };
    if (PtInRect(&f->rcOk, pt)) return 1;
    if (PtInRect(&f->rcCancel, pt)) return 2;
    if (PtInRect(&f->rcExtra, pt)) return 3;
    return 0;
}

static LRESULT CALLBACK form_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    Form *f = (Form *)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (f) footer_paint(f, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (f && f->pane) MoveWindow(f->pane, 0, 0, LOWORD(lp), HIWORD(lp) - S(64), TRUE);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        if (!f) break;
        int hv = footer_hit(f, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (hv != f->hover) { f->hover = hv; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE: if (f && f->hover) { f->hover = 0; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_LBUTTONUP: {
        if (!f) break;
        int hv = footer_hit(f, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (hv == 1) form_submit(f);
        else if (hv == 2) { f->result = IDCANCEL; f->done = TRUE; }
        else if (hv == 3 && f->onExtra) { form_collect(f); f->onExtra(f); }
        return 0;
    }
    case WM_COMMAND:
        if (!f) break;
        if (LOWORD(wp) == IDOK) { form_submit(f); return 0; }
        if (LOWORD(wp) == IDCANCEL) { f->result = IDCANCEL; f->done = TRUE; return 0; }
        break;
    case WM_CLOSE:
        if (f) { f->result = IDCANCEL; f->done = TRUE; }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void register_classes(void)
{
    static BOOL done;
    if (done) return;
    done = TRUE;
    s_brSurface = CreateSolidBrush(C_SURFACE);
    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = form_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = FORM_CLASS;
    RegisterClassExW(&wc);
    wc.lpfnWndProc = pane_proc;
    wc.lpszClassName = PANE_CLASS;
    RegisterClassExW(&wc);
}

int form_run(HWND owner, Form *f)
{
    register_classes();
    f->result = IDCANCEL;
    f->done = FALSE;
    f->scroll = 0;
    f->hover = 0;
    int w = S(f->width ? f->width : 600);

    /* estimate the content height to size the window */
    int cw = w - 2 * S(24), y = S(52) + S(14);
    if (f->subtitle) y += measure_wrap(f->subtitle, F.ui, cw) + S(6);
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        int rw = right_ctrl(ff) ? S(230) : 0;
        int t = (ff->label && *ff->label ? S(22) : 0) + measure_wrap(ff->desc, F.sm, cw - S(32) - rw);
        if (ff->type == FF_TEXT || ff->type == FF_PATH) t += S(44);
        else if (ff->type == FF_MULTI) t += S(110);
        else if (right_ctrl(ff) && t < S(34)) t = S(34);
        y += t + S(32) + S(10);
    }
    int h = y + S(14) + S(64);
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(mon, &mi);
    int maxH = (mi.rcWork.bottom - mi.rcWork.top) * (f->maxPct > 0 ? f->maxPct : 85) / 100;
    if (h > maxH) h = maxH;
    if (h < S(200)) h = S(200);
    RECT wr = { 0, 0, w, h };
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_DLGMODALFRAME, (UINT)g_dpi);
    RECT orc;
    GetWindowRect(owner, &orc);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int x = orc.left + (orc.right - orc.left - ww) / 2, yy = orc.top + (orc.bottom - orc.top - wh) / 2;
    if (yy < mi.rcWork.top) yy = mi.rcWork.top;

    f->hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, FORM_CLASS, f->title, style,
                              x, yy, ww, wh, owner, NULL, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(f->hwnd, GWLP_USERDATA, (LONG_PTR)f);
    dark_window(f->hwnd);
    RECT crc;
    GetClientRect(f->hwnd, &crc);
    f->pane = CreateWindowExW(WS_EX_CONTROLPARENT, PANE_CLASS, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                              0, 0, crc.right, crc.bottom - S(64), f->hwnd, NULL, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(f->pane, GWLP_USERDATA, (LONG_PTR)f);

    HWND first = NULL;
    for (int i = 0; i < f->n; i++) {
        FormField *ff = &f->f[i];
        ff->h = NULL;
        if (ff->type == FF_TEXT || ff->type == FF_PATH) {
            ff->h = CreateWindowExW(0, L"EDIT", ff->value, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                    0, 0, 10, 10, f->pane, (HMENU)(INT_PTR)(100 + i), NULL, NULL);
        } else if (ff->type == FF_MULTI) {
            ff->h = CreateWindowExW(0, L"EDIT", ff->value, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE |
                                    ES_WANTRETURN | ES_AUTOVSCROLL, 0, 0, 10, 10, f->pane,
                                    (HMENU)(INT_PTR)(100 + i), NULL, NULL);
            dark_control(ff->h, NULL);
        } else if (ff->type == FF_COMBO) {
            ff->h = CreateWindowExW(0, L"COMBOBOX", NULL, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                    0, 0, 10, 300, f->pane, (HMENU)(INT_PTR)(100 + i), NULL, NULL);
            dark_control(ff->h, L"DarkMode_CFD");
            for (int k = 0; k < ff->nopt; k++) SendMessageW(ff->h, CB_ADDSTRING, 0, (LPARAM)ff->options[k]);
            SendMessageW(ff->h, CB_SETCURSEL, ff->sel, 0);
        }
        if (ff->h) {
            SendMessageW(ff->h, WM_SETFONT, (WPARAM)(ff->mono ? F.mono : F.ui), TRUE);
            if (ff->cue && ff->type != FF_COMBO) SendMessageW(ff->h, EM_SETCUEBANNER, TRUE, (LPARAM)ff->cue);
            if (ff->type != FF_COMBO) SendMessageW(ff->h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
            if (!first && ff->type != FF_COMBO) first = ff->h;
        }
    }
    form_layout(f);

    EnableWindow(owner, FALSE);
    ShowWindow(f->hwnd, SW_SHOW);
    if (first) { SetFocus(first); SendMessageW(first, EM_SETSEL, 0, -1); }
    else SetFocus(f->hwnd);

    MSG m = { 0 };
    BOOL quit = FALSE;
    while (!f->done) {
        if (!GetMessageW(&m, NULL, 0, 0)) { quit = TRUE; break; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN && (GetKeyState(VK_CONTROL) & 0x8000)) { form_submit(f); continue; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) {
            HWND fo = GetFocus();
            BOOL dropped = FALSE;
            for (int i = 0; i < f->n; i++)
                if (f->f[i].type == FF_COMBO && f->f[i].h == fo && SendMessageW(fo, CB_GETDROPPEDSTATE, 0, 0)) dropped = TRUE;
            if (!dropped) { f->result = IDCANCEL; f->done = TRUE; continue; }
        }
        if (IsDialogMessageW(f->hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    DestroyWindow(f->hwnd);
    f->hwnd = f->pane = NULL;
    for (int i = 0; i < f->n; i++) f->f[i].h = NULL;
    gfx_destroy(&f->g);
    gfx_destroy(&f->gp);
    if (quit) PostQuitMessage((int)m.wParam);
    return f->result;
}

BOOL confirm_box(HWND owner, const WCHAR *title, const WCHAR *msg, const WCHAR *ok, BOOL danger)
{
    Form f = { 0 };
    f.title = title;
    f.subtitle = msg;
    f.okText = ok;
    f.danger = danger;
    f.width = 520;
    return form_run(owner, &f) == IDOK;
}

void message_box(HWND owner, const WCHAR *title, const WCHAR *msg)
{
    Form f = { 0 };
    f.title = title;
    f.subtitle = msg;
    f.okText = L"OK";
    f.noCancel = TRUE;
    f.width = 520;
    form_run(owner, &f);
}
