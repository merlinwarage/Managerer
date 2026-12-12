/* runner.c - runs package-manager commands on worker threads.
 *
 * Every command goes through `cmd.exe /d /s /c "..."` so .cmd/.bat shims work.
 * stdout is captured for parsing, stdout+stderr are streamed line by line to
 * the UI (WM_APP_LOG). Each job owns a Job Object so Cancel kills the whole
 * process tree. Elevated jobs run through ShellExecuteEx("runas") with output
 * redirected to a temp file that is tailed while the process runs. */
#include "app.h"

static HWND s_notify;
static WCHAR s_comspec[MAX_PATH];
static WCHAR s_home[MAX_PATH];

void runner_init(HWND notify)
{
    s_notify = notify;
    if (!GetEnvironmentVariableW(L"ComSpec", s_comspec, MAX_PATH)) {
        GetSystemDirectoryW(s_comspec, MAX_PATH);
        wcscat_s(s_comspec, MAX_PATH, L"\\cmd.exe");
    }
    if (!GetEnvironmentVariableW(L"USERPROFILE", s_home, MAX_PATH)) s_home[0] = 0;

    /* cmd.exe and CreateProcess must not run a same-named program from the
     * working folder (%USERPROFILE%) before the one on PATH. Checked on
     * Windows 11: cmd.exe honours this variable. */
    SetEnvironmentVariableW(L"NoDefaultCurrentDirectoryInExePath", L"1");
    /* Child processes: plain, non-interactive, UTF-8 output where supported. */
    SetEnvironmentVariableW(L"NO_COLOR", L"1");
    SetEnvironmentVariableW(L"FORCE_COLOR", L"0");
    SetEnvironmentVariableW(L"npm_config_color", L"false");
    SetEnvironmentVariableW(L"npm_config_fund", L"false");
    SetEnvironmentVariableW(L"npm_config_update_notifier", L"false");
    SetEnvironmentVariableW(L"npm_config_progress", L"false");
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");
    SetEnvironmentVariableW(L"PIP_DISABLE_PIP_VERSION_CHECK", L"1");
    SetEnvironmentVariableW(L"PIP_NO_INPUT", L"1");
    SetEnvironmentVariableW(L"PIPX_DISABLE_EMOJI", L"1");
    SetEnvironmentVariableW(L"DOTNET_CLI_TELEMETRY_OPTOUT", L"1");
    SetEnvironmentVariableW(L"DOTNET_NOLOGO", L"1");
    SetEnvironmentVariableW(L"DOTNET_SKIP_FIRST_TIME_EXPERIENCE", L"1");
    SetEnvironmentVariableW(L"MSBUILDDISABLENODEREUSE", L"1");
    SetEnvironmentVariableW(L"DOTNET_CLI_USE_MSBUILD_SERVER", L"0");
    SetEnvironmentVariableW(L"COMPOSER_NO_INTERACTION", L"1");
    SetEnvironmentVariableW(L"CONDA_YES", L"1");
    SetEnvironmentVariableW(L"UV_NO_PROGRESS", L"1");
    SetEnvironmentVariableW(L"CARGO_TERM_COLOR", L"never");
    SetEnvironmentVariableW(L"CARGO_TERM_PROGRESS_WHEN", L"never");
}

Job *job_new(int kind, int mgr, const WCHAR *title)
{
    Job *j = xcalloc(1, sizeof(Job));
    j->kind = kind;
    j->mgr = mgr;
    if (mgr >= 0 && mgr < g_nmgrs) {
        copy_str(j->mgrId, 64, g_mgrs[mgr].id);
        if (g_mgrs[mgr].exe[0]) {
            _snwprintf_s(j->exeFull, MAX_PATH, _TRUNCATE, L"\"%s\"", g_mgrs[mgr].exe);
            copy_str(j->exeShort, 64, PathFindFileNameW(g_mgrs[mgr].exe));
            PathRemoveExtensionW(j->exeShort);
        }
    }
    copy_str(j->title, 200, title);
    j->stream = kind == JK_ACTION;
    InitializeCriticalSection(&j->cs);
    return j;
}

void job_add_cmds(Job *j, WCHAR **cmds, int n)
{
    if (n <= 0) { free(cmds); return; }
    j->cmds = xrealloc(j->cmds, (size_t)(j->ncmds + n) * sizeof(WCHAR *));
    for (int i = 0; i < n; i++) j->cmds[j->ncmds++] = cmds[i];
    free(cmds);
}

/* Expands a template (no package targets) and appends the commands.
 * Two statements on purpose: the argument evaluation order of
 * job_add_cmds(j, mgr_expand(..., &n), n) is unspecified in C. */
void job_add_tpl(Job *j, Manager *m, const WCHAR *tpl)
{
    int n = 0;
    WCHAR **v = mgr_expand(m, tpl, NULL, 0, &n);
    job_add_cmds(j, v, n);
}

void job_free(Job *j)
{
    if (!j) return;
    free_strv(j->cmds, j->ncmds);
    free(j->out);
    free(j->err);
    free(j->text);
    pkglist_clear(&j->result);
    if (j->hJobObj) CloseHandle(j->hJobObj);
    DeleteCriticalSection(&j->cs);
    free(j);
}

void job_cancel(Job *j)
{
    if (!j) return;
    InterlockedExchange(&j->cancel, 1);
    EnterCriticalSection(&j->cs);
    if (j->hJobObj) TerminateJobObject(j->hJobObj, 1);
    LeaveCriticalSection(&j->cs);
}

static void post_log(int kind, const WCHAR *s)
{
    PostMessageW(s_notify, WM_APP_LOG, (WPARAM)kind, (LPARAM)xwcsdup(s));
}

static void buf_append(char **b, size_t *len, size_t *cap, const char *s, size_t n)
{
    if (*len + n + 1 > *cap) {
        size_t nc = *cap ? *cap * 2 : 8192;
        while (nc < *len + n + 1) nc *= 2;
        *b = xrealloc(*b, nc);
        *cap = nc;
    }
    memcpy(*b + *len, s, n);
    *len += n;
    (*b)[*len] = 0;
}

/* ---------- line splitter for live output ---------- */
typedef struct { char buf[4096]; int len; BOOL cr; int kind; } LineSplit;

static void ls_emit(LineSplit *l)
{
    WCHAR *w = bytes_to_wide(l->buf, (size_t)l->len);
    strip_ansi(w);
    post_log(l->kind, w);
    free(w);
    l->len = 0;
}

static void ls_feed(LineSplit *l, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (l->cr) {
            l->cr = FALSE;
            if (c == '\n') { ls_emit(l); continue; }
            l->len = 0;                       /* lone CR: progress line overwrite */
        }
        if (c == '\r') { l->cr = TRUE; continue; }
        if (c == '\n') { ls_emit(l); continue; }
        if (l->len == (int)sizeof(l->buf) - 1) ls_emit(l);
        l->buf[l->len++] = c;
    }
}

static void ls_flush(LineSplit *l) { if (l->len) ls_emit(l); }

/* ---------- pipe reader threads ---------- */
typedef struct { Job *j; HANDLE h; BOOL isErr; } ReadCtx;

static DWORD WINAPI read_thread(LPVOID p)
{
    ReadCtx *c = p;
    LineSplit ls = { .kind = c->isErr ? LOG_ERR : LOG_OUT };
    char buf[8192];
    DWORD rd;
    while (ReadFile(c->h, buf, sizeof buf, &rd, NULL) && rd) {
        EnterCriticalSection(&c->j->cs);
        if (c->isErr) buf_append(&c->j->err, &c->j->errLen, &c->j->errCap, buf, rd);
        else buf_append(&c->j->out, &c->j->outLen, &c->j->outCap, buf, rd);
        LeaveCriticalSection(&c->j->cs);
        if (c->j->stream) ls_feed(&ls, buf, rd);
    }
    if (c->j->stream) ls_flush(&ls);
    return 0;
}

/* A grandchild (build server, daemon) can keep the pipe open after the
 * command itself exited; give readers a grace period, then cancel the read. */
static void join_reader(HANDLE t)
{
    if (!t) return;
    if (WaitForSingleObject(t, 3000) == WAIT_TIMEOUT) {
        CancelSynchronousIo(t);
        WaitForSingleObject(t, 2000);
    }
    CloseHandle(t);
}

static DWORD run_process(Job *j, const WCHAR *cmd)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE outR = NULL, outW = NULL, errR = NULL, errW = NULL;
    if (!CreatePipe(&outR, &outW, &sa, 0)) return (DWORD)-1;
    if (!CreatePipe(&errR, &errW, &sa, 0)) { CloseHandle(outR); CloseHandle(outW); return (DWORD)-1; }
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);

    /* Only these three handles are inherited: concurrent jobs must not leak
     * their pipe ends into each other's children (reads would never end). */
    HANDLE inherit[3] = { nul, outW, errW };
    SIZE_T asz = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    LPPROC_THREAD_ATTRIBUTE_LIST al = xmalloc(asz);
    InitializeProcThreadAttributeList(al, 1, 0, &asz);
    UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, NULL, NULL);

    STARTUPINFOEXW si = { 0 };
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.StartupInfo.wShowWindow = SW_HIDE;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdOutput = outW;
    si.StartupInfo.hStdError = errW;
    si.lpAttributeList = al;

    size_t cl = wcslen(cmd) + wcslen(s_comspec) + 32;
    WCHAR *line = xmalloc(cl * sizeof(WCHAR));
    _snwprintf_s(line, cl, _TRUNCATE, L"\"%s\" /d /s /c \"%s\"", s_comspec, cmd);

    PROCESS_INFORMATION pi = { 0 };
    BOOL ok = CreateProcessW(NULL, line, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                             NULL, s_home[0] ? s_home : NULL, &si.StartupInfo, &pi);
    DWORD gle = GetLastError();
    free(line);
    DeleteProcThreadAttributeList(al);
    free(al);
    CloseHandle(outW);
    CloseHandle(errW);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(outR); CloseHandle(errR);
        WCHAR msg[256];
        _snwprintf_s(msg, 256, _TRUNCATE, L"Could not start the command (error %lu).", gle);
        post_log(LOG_ERR, msg);
        return (DWORD)-1;
    }

    EnterCriticalSection(&j->cs);
    if (!j->hJobObj) j->hJobObj = CreateJobObjectW(NULL, NULL);
    if (j->hJobObj) AssignProcessToJobObject(j->hJobObj, pi.hProcess);
    LeaveCriticalSection(&j->cs);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    if (j->cancel && j->hJobObj) TerminateJobObject(j->hJobObj, 1);

    ReadCtx oc = { j, outR, FALSE }, ec = { j, errR, TRUE };
    HANDLE ot = CreateThread(NULL, 0, read_thread, &oc, 0, NULL);
    HANDLE et = CreateThread(NULL, 0, read_thread, &ec, 0, NULL);
    WaitForSingleObject(pi.hProcess, INFINITE);
    join_reader(ot);
    join_reader(et);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(outR);
    CloseHandle(errR);
    return code;
}

static DWORD run_elevated(Job *j, const WCHAR *cmd)
{
    WCHAR tmpDir[MAX_PATH], tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmpDir);
    GetTempFileNameW(tmpDir, L"mgr", 0, tmp);
    size_t cl = wcslen(cmd) + wcslen(tmp) + 64;
    WCHAR *params = xmalloc(cl * sizeof(WCHAR));
    _snwprintf_s(params, cl, _TRUNCATE, L"/d /s /c \"%s > \"%s\" 2>&1\"", cmd, tmp);

    SHELLEXECUTEINFOW se = { sizeof se };
    se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    se.hwnd = s_notify;
    se.lpVerb = L"runas";
    se.lpFile = s_comspec;
    se.lpParameters = params;
    se.lpDirectory = s_home[0] ? s_home : NULL;
    se.nShow = SW_HIDE;
    BOOL ok = ShellExecuteExW(&se);
    free(params);
    if (!ok || !se.hProcess) {
        DeleteFileW(tmp);
        post_log(LOG_ERR, GetLastError() == ERROR_CANCELLED ? L"Elevation was cancelled." : L"Could not start the elevated command.");
        return (DWORD)-1;
    }
    post_log(LOG_META, L"Running as administrator - output appears as it is written.");
    LineSplit ls = { .kind = LOG_OUT };
    LONGLONG pos = 0;
    BOOL done = FALSE;
    while (!done) {
        done = WaitForSingleObject(se.hProcess, 250) == WAIT_OBJECT_0;
        if (j->cancel) { TerminateProcess(se.hProcess, 1); done = TRUE; }
        HANDLE h = CreateFileW(tmp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        LARGE_INTEGER li; li.QuadPart = pos;
        SetFilePointerEx(h, li, NULL, FILE_BEGIN);
        char buf[8192];
        DWORD rd;
        while (ReadFile(h, buf, sizeof buf, &rd, NULL) && rd) {
            pos += rd;
            buf_append(&j->out, &j->outLen, &j->outCap, buf, rd);
            ls_feed(&ls, buf, rd);
        }
        CloseHandle(h);
    }
    ls_flush(&ls);
    DWORD code = 0;
    GetExitCodeProcess(se.hProcess, &code);
    CloseHandle(se.hProcess);
    DeleteFileW(tmp);
    return code;
}

/* ---------- native commands ---------- */
static int delete_tree(const WCHAR *dir, Job *j, int *count)
{
    WCHAR pat[MAX_PATH * 2];
    _snwprintf_s(pat, MAX_PATH * 2, _TRUNCATE, L"%s\\*", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    int fails = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (j->cancel) break;
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            WCHAR p[MAX_PATH * 2];
            _snwprintf_s(p, MAX_PATH * 2, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(p, fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) fails += delete_tree(p, j, count);
                else if (!RemoveDirectoryW(p)) fails++;      /* junction: remove the link only */
            } else {
                if (DeleteFileW(p)) (*count)++; else fails++;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!RemoveDirectoryW(dir)) fails++;
    return fails;
}

static BOOL path_is_safe(const WCHAR *p)
{
    if (wcslen(p) < 8 || PathIsRootW(p)) return FALSE;
    static const WCHAR *const deny[] = { L"%USERPROFILE%", L"%SystemRoot%", L"%ProgramFiles%",
                                         L"%ProgramFiles(x86)%", L"%ProgramData%", L"%APPDATA%", L"%LOCALAPPDATA%" };
    for (int i = 0; i < (int)(sizeof deny / sizeof deny[0]); i++) {
        WCHAR *e = expand_env(deny[i]);
        BOOL same = !_wcsicmp(e, p);
        free(e);
        if (same) return FALSE;
    }
    return TRUE;
}

static DWORD run_native(Job *j, const WCHAR *cmd)
{
    BOOL isDir = !wcsncmp(cmd, L"@rmdir ", 7);
    WCHAR *arg = expand_env(cmd + (isDir ? 7 : 5));
    WCHAR *p = wtrim(arg);
    if (*p == '"') { p++; WCHAR *q = wcschr(p, '"'); if (q) *q = 0; }
    size_t n = wcslen(p);
    while (n && (p[n - 1] == '\\' || p[n - 1] == '/')) p[--n] = 0;
    DWORD rc = 0;
    WCHAR msg[MAX_PATH + 96];
    if (!path_is_safe(p)) {
        _snwprintf_s(msg, MAX_PATH + 96, _TRUNCATE, L"Refusing to delete \"%s\".", p);
        post_log(LOG_ERR, msg);
        rc = 1;
    } else if (isDir) {
        if (!dir_exists(p)) {
            _snwprintf_s(msg, MAX_PATH + 96, _TRUNCATE, L"Nothing to delete: %s", p);
            post_log(LOG_OUT, msg);
        } else {
            int count = 0, fails = delete_tree(p, j, &count);
            _snwprintf_s(msg, MAX_PATH + 96, _TRUNCATE, L"Deleted %d files from %s%s", count, p,
                         fails ? L" (some items were in use)" : L"");
            post_log(fails ? LOG_ERR : LOG_OUT, msg);
            rc = fails ? 1 : 0;
        }
    } else {
        SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
        if (DeleteFileW(p)) _snwprintf_s(msg, MAX_PATH + 96, _TRUNCATE, L"Deleted %s", p);
        else { _snwprintf_s(msg, MAX_PATH + 96, _TRUNCATE, L"Could not delete %s (error %lu)", p, GetLastError()); rc = 1; }
        post_log(rc ? LOG_ERR : LOG_OUT, msg);
    }
    free(arg);
    return rc;
}

/* ---------- job thread ---------- */
static DWORD WINAPI job_thread(LPVOID param)
{
    Job *j = param;
    j->t0 = GetTickCount64();
    if (j->kind == JK_LIST && parser_is_fs(j->parser)) {
        scan_fs(j->parser, j->fsRoot, &j->result);
    } else {
        for (int i = 0; i < j->ncmds && !j->cancel; i++) {
            const WCHAR *c = j->cmds[i];
            if (j->stream) {
                WBuf b = { 0 };
                wb_add(&b, L"> ");
                const WCHAR *x = j->exeFull[0] ? wcsstr(c, j->exeFull) : NULL;
                if (x) {                      /* show "npm view ..." instead of the full path */
                    wb_addn(&b, c, (size_t)(x - c));
                    wb_add(&b, j->exeShort);
                    wb_add(&b, x + wcslen(j->exeFull));
                } else wb_add(&b, c);
                post_log(LOG_META, b.s);
                wb_free(&b);
            }
            if (!wcsncmp(c, L"@rmdir ", 7) || !wcsncmp(c, L"@del ", 5)) j->exitCode = run_native(j, c);
            else if (j->elevate) j->exitCode = run_elevated(j, c);
            else j->exitCode = run_process(j, c);
            if (j->exitCode != 0 && j->kind == JK_ACTION && i + 1 < j->ncmds) {
                post_log(LOG_ERR, L"Command failed - continuing with the next package.");
            }
        }
        j->text = bytes_to_wide(j->out ? j->out : "", j->outLen);
        if (j->kind == JK_LIST || j->kind == JK_OUTDATED) {
            WCHAR *copy = xwcsdup(j->text);
            parse_output(j->kind == JK_LIST ? j->parser : j->parser, copy, &j->result);
            free(copy);
        }
    }
    j->cancelled = j->cancel != 0;
    j->t1 = GetTickCount64();
    PostMessageW(s_notify, WM_APP_JOBDONE, 0, (LPARAM)j);
    return 0;
}

void job_start(Job *j)
{
    HANDLE t = CreateThread(NULL, 0, job_thread, j, 0, NULL);
    if (t) CloseHandle(t);
    else { j->exitCode = (DWORD)-1; PostMessageW(s_notify, WM_APP_JOBDONE, 0, (LPARAM)j); }
}
