/* config.c - settings and custom managers in %APPDATA%\Managerer\managerer.ini
 * (UTF-16 INI through the native profile API). */
#include "app.h"

Settings g_set;
WCHAR g_iniPath[MAX_PATH];

static const WCHAR *const CMDKEYS[C_COUNT] = {
    L"version", L"list", L"outdated", L"install", L"remove", L"update", L"updateall",
    L"clean", L"rebuild", L"info", L"search", L"root" };

static void ensure_ini(void)
{
    WCHAR dir[MAX_PATH];
    if (!GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH)) GetTempPathW(MAX_PATH, dir);
    wcscat_s(dir, MAX_PATH, L"\\Managerer");
    CreateDirectoryW(dir, NULL);
    _snwprintf_s(g_iniPath, MAX_PATH, _TRUNCATE, L"%s\\managerer.ini", dir);
    if (!file_exists(g_iniPath)) {
        /* A UTF-16LE BOM makes the profile API write Unicode. */
        HANDLE h = CreateFileW(g_iniPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            static const BYTE bom[] = { 0xFF, 0xFE };
            const WCHAR *hdr = L"; Managerer settings\r\n";
            DWORD wr;
            WriteFile(h, bom, 2, &wr, NULL);
            WriteFile(h, hdr, (DWORD)(wcslen(hdr) * sizeof(WCHAR)), &wr, NULL);
            CloseHandle(h);
        }
    }
}

static int geti(const WCHAR *sec, const WCHAR *key, int def) { return (int)GetPrivateProfileIntW(sec, key, def, g_iniPath); }

static void seti(const WCHAR *sec, const WCHAR *key, int v)
{
    WCHAR b[32];
    _snwprintf_s(b, 32, _TRUNCATE, L"%d", v);
    WritePrivateProfileStringW(sec, key, b, g_iniPath);
}

static WCHAR *gets_dup(const WCHAR *sec, const WCHAR *key)
{
    WCHAR *b = xmalloc(4096 * sizeof(WCHAR));
    GetPrivateProfileStringW(sec, key, L"", b, 4096, g_iniPath);
    if (!*b) { free(b); return NULL; }
    return b;
}

void config_load(void)
{
    ensure_ini();
    g_set.x = geti(L"window", L"x", CW_USEDEFAULT);
    g_set.y = geti(L"window", L"y", CW_USEDEFAULT);
    g_set.w = geti(L"window", L"w", 0);
    g_set.h = geti(L"window", L"h", 0);
    g_set.maximized = geti(L"window", L"maximized", 0);
    g_set.consoleH = geti(L"window", L"consoleH", 200);
    g_set.consoleOpen = geti(L"window", L"consoleOpen", 1);
    g_set.autoCheck = geti(L"app", L"autoCheckUpdates", 1);
    g_set.showMissing = geti(L"app", L"showMissing", 0);
    g_set.confirmRemove = geti(L"app", L"confirmRemove", 1);
    GetPrivateProfileStringW(L"app", L"last", L"", g_set.last, 64, g_iniPath);
}

void config_save_settings(void)
{
    seti(L"window", L"x", g_set.x);
    seti(L"window", L"y", g_set.y);
    seti(L"window", L"w", g_set.w);
    seti(L"window", L"h", g_set.h);
    seti(L"window", L"maximized", g_set.maximized);
    seti(L"window", L"consoleH", g_set.consoleH);
    seti(L"window", L"consoleOpen", g_set.consoleOpen);
    seti(L"app", L"autoCheckUpdates", g_set.autoCheck);
    seti(L"app", L"showMissing", g_set.showMissing);
    seti(L"app", L"confirmRemove", g_set.confirmRemove);
    WritePrivateProfileStringW(L"app", L"last", g_set.last, g_iniPath);
}

static void load_custom(const WCHAR *sec)
{
    Manager *m = mgr_add_custom();
    if (!m) return;
    m->id = xwcsdup(sec + 7);                       /* after "custom:" */
    m->name = gets_dup(sec, L"name");
    if (!m->name) m->name = xwcsdup(m->id);
    m->cat = gets_dup(sec, L"category");
    if (!m->cat) m->cat = xwcsdup(L"Custom");
    m->badge = gets_dup(sec, L"badge");
    if (!m->badge) {
        WCHAR b[3] = { (WCHAR)towlower(m->name[0]), m->name[1] ? (WCHAR)towlower(m->name[1]) : 0, 0 };
        m->badge = xwcsdup(b);
    }
    m->url = gets_dup(sec, L"url");
    m->hint = gets_dup(sec, L"hint");
    WCHAR *exe = gets_dup(sec, L"exe");
    if (exe) {
        if (wcschr(exe, '\\') || wcschr(exe, '/')) m->exePaths = exe; else m->exeNames = exe;
    }
    m->fsRoots = gets_dup(sec, L"folder");
    for (int c = 0; c < C_COUNT; c++) m->cmd[c] = gets_dup(sec, CMDKEYS[c]);
    m->parser = geti(sec, L"parser", P_AUTO);
    m->outParser = geti(sec, L"outparser", P_AUTO);
    if (m->parser < 0 || m->parser >= P_COUNT) m->parser = P_AUTO;
    if (m->outParser < 0 || m->outParser >= P_COUNT) m->outParser = P_AUTO;
    m->admin = geti(sec, L"admin", 0);
    unsigned h = 2166136261u;
    for (const WCHAR *p = m->name; *p; p++) h = (h ^ *p) * 16777619u;
    m->color = RGB(80 + (h & 0x7F), 80 + ((h >> 8) & 0x7F), 80 + ((h >> 16) & 0x7F));
}

void config_load_managers(void)
{
    /* path overrides + admin flags for every manager */
    for (int i = 0; i < g_nmgrs; i++) {
        Manager *m = &g_mgrs[i];
        GetPrivateProfileStringW(L"paths", m->id, L"", m->override_, MAX_PATH, g_iniPath);
        int a = geti(L"admin", m->id, -1);
        if (a >= 0) m->admin = a;
    }
    /* custom managers: sections named "custom:<id>" */
    WCHAR *names = xmalloc(65536 * sizeof(WCHAR));
    DWORD n = GetPrivateProfileSectionNamesW(names, 65536, g_iniPath);
    for (WCHAR *p = names; n && *p; p += wcslen(p) + 1)
        if (!wcsncmp(p, L"custom:", 7)) {
            load_custom(p);
            Manager *m = &g_mgrs[g_nmgrs - 1];
            GetPrivateProfileStringW(L"paths", m->id, L"", m->override_, MAX_PATH, g_iniPath);
        }
    free(names);
}

static void put(const WCHAR *sec, const WCHAR *key, const WCHAR *v)
{
    WritePrivateProfileStringW(sec, key, (v && *v) ? v : NULL, g_iniPath);
}

void config_save_manager(Manager *m)
{
    put(L"paths", m->id, m->override_);
    if (!m->custom) {
        BOOL def = (m->flags & MF_ADMIN) != 0;
        if (m->admin != def) seti(L"admin", m->id, m->admin); else put(L"admin", m->id, NULL);
        return;
    }
    WCHAR sec[128];
    _snwprintf_s(sec, 128, _TRUNCATE, L"custom:%s", m->id);
    put(sec, L"name", m->name);
    put(sec, L"category", m->cat);
    put(sec, L"badge", m->badge);
    put(sec, L"url", m->url);
    put(sec, L"hint", m->hint);
    put(sec, L"exe", m->exePaths ? m->exePaths : m->exeNames);
    put(sec, L"folder", m->fsRoots);
    for (int c = 0; c < C_COUNT; c++) put(sec, CMDKEYS[c], m->cmd[c]);
    seti(sec, L"parser", m->parser);
    seti(sec, L"outparser", m->outParser);
    seti(sec, L"admin", m->admin);
}

void config_delete_custom(const WCHAR *id)
{
    WCHAR sec[128];
    _snwprintf_s(sec, 128, _TRUNCATE, L"custom:%s", id);
    WritePrivateProfileStringW(sec, NULL, NULL, g_iniPath);
    WritePrivateProfileStringW(L"paths", id, NULL, g_iniPath);
}
