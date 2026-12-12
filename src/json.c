/* json.c - minimal DOM JSON parser over wide strings */
#include "app.h"

typedef struct { const WCHAR *p; BOOL err; } JP;

static void ws(JP *j) { while (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r') j->p++; }

static JVal *jnew(int t) { JVal *v = xcalloc(1, sizeof(JVal)); v->t = t; return v; }

static int hexv(WCHAR c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static WCHAR *jstring(JP *j)
{
    if (*j->p != '"') { j->err = TRUE; return NULL; }
    j->p++;
    WBuf b = { 0 };
    wb_add(&b, L"");
    while (*j->p && *j->p != '"') {
        WCHAR c = *j->p++;
        if (c == '\\') {
            WCHAR e = *j->p++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                int v = 0;
                for (int i = 0; i < 4; i++) {
                    int h = hexv(*j->p);
                    if (h < 0) { j->err = TRUE; break; }
                    v = v * 16 + h; j->p++;
                }
                c = (WCHAR)v;
                break;
            }
            case 0: j->err = TRUE; j->p--; c = 0; break;
            default: c = e; break;
            }
            if (j->err) break;
        }
        wb_addc(&b, c);
    }
    if (*j->p != '"') j->err = TRUE; else j->p++;
    return b.s;
}

static JVal *jvalue(JP *j, int depth);

static void jpush(JVal *a, JVal *v, WCHAR *key)
{
    if ((a->n & (a->n - 1)) == 0) {            /* grow at powers of two */
        int cap = a->n ? a->n * 2 : 4;
        a->v = xrealloc(a->v, (size_t)cap * sizeof(JVal *));
        if (a->t == J_OBJ) a->k = xrealloc(a->k, (size_t)cap * sizeof(WCHAR *));
    }
    a->v[a->n] = v;
    if (a->t == J_OBJ) a->k[a->n] = key;
    a->n++;
}

static JVal *jvalue(JP *j, int depth)
{
    ws(j);
    if (depth > 64) { j->err = TRUE; return NULL; }
    WCHAR c = *j->p;
    if (c == '{') {
        JVal *o = jnew(J_OBJ);
        j->p++;
        ws(j);
        if (*j->p == '}') { j->p++; return o; }
        for (;;) {
            ws(j);
            WCHAR *k = jstring(j);
            if (j->err) { free(k); return o; }
            ws(j);
            if (*j->p != ':') { free(k); j->err = TRUE; return o; }
            j->p++;
            JVal *v = jvalue(j, depth + 1);
            jpush(o, v ? v : jnew(J_NULL), k);
            if (j->err) return o;
            ws(j);
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == '}') { j->p++; return o; }
            j->err = TRUE;
            return o;
        }
    }
    if (c == '[') {
        JVal *a = jnew(J_ARR);
        j->p++;
        ws(j);
        if (*j->p == ']') { j->p++; return a; }
        for (;;) {
            JVal *v = jvalue(j, depth + 1);
            jpush(a, v ? v : jnew(J_NULL), NULL);
            if (j->err) return a;
            ws(j);
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == ']') { j->p++; return a; }
            j->err = TRUE;
            return a;
        }
    }
    if (c == '"') { JVal *v = jnew(J_STR); v->s = jstring(j); return v; }
    if (!wcsncmp(j->p, L"true", 4)) { j->p += 4; JVal *v = jnew(J_BOOL); v->s = xwcsdup(L"true"); return v; }
    if (!wcsncmp(j->p, L"false", 5)) { j->p += 5; JVal *v = jnew(J_BOOL); v->s = xwcsdup(L"false"); return v; }
    if (!wcsncmp(j->p, L"null", 4)) { j->p += 4; return jnew(J_NULL); }
    if (c == '-' || iswdigit(c)) {
        const WCHAR *s = j->p;
        j->p++;
        while (iswdigit(*j->p) || *j->p == '.' || *j->p == 'e' || *j->p == 'E' || *j->p == '+' || *j->p == '-') j->p++;
        JVal *v = jnew(J_NUM);
        v->s = xwcsndup(s, (size_t)(j->p - s));
        return v;
    }
    j->err = TRUE;
    return NULL;
}

/* Parses the first JSON document found in text (tools sometimes print a
 * banner first). Tries each '{' / '[' start until one parses cleanly. */
JVal *json_parse(const WCHAR *text)
{
    if (!text) return NULL;
    const WCHAR *p = text;
    for (int tries = 0; tries < 8; tries++) {
        const WCHAR *a = wcschr(p, '{'), *b = wcschr(p, '[');
        const WCHAR *s = (a && b) ? (a < b ? a : b) : (a ? a : b);
        if (!s) return NULL;
        JP j = { s, FALSE };
        JVal *v = jvalue(&j, 0);
        if (!j.err && v) return v;
        json_free(v);
        p = s + 1;
    }
    return NULL;
}

void json_free(JVal *v)
{
    if (!v) return;
    for (int i = 0; i < v->n; i++) {
        json_free(v->v[i]);
        if (v->k) free(v->k[i]);
    }
    free(v->v);
    free(v->k);
    free(v->s);
    free(v);
}

JVal *json_get(JVal *o, const WCHAR *key)
{
    if (!o || o->t != J_OBJ) return NULL;
    for (int i = 0; i < o->n; i++) if (!wcscmp(o->k[i], key)) return o->v[i];
    for (int i = 0; i < o->n; i++) if (!_wcsicmp(o->k[i], key)) return o->v[i];
    return NULL;
}

const WCHAR *json_text(JVal *v)
{
    if (!v) return NULL;
    if (v->t == J_STR || v->t == J_NUM || v->t == J_BOOL) return v->s;
    return NULL;
}

const WCHAR *json_str_any(JVal *o, const WCHAR *const *keys)
{
    for (; *keys; keys++) {
        const WCHAR *s = json_text(json_get(o, *keys));
        if (s && *s) return s;
    }
    return NULL;
}
