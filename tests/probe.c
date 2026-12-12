/* probe.c - console harness: runs a manager's list/outdated command through the
 * real runner + parser and prints what Managerer would show.
 *   build\probe.exe npm            list + outdated for npm
 *   build\probe.exe --parse P FILE  parse a saved output file with parser P */
#include "../src/app.h"
#include <stdio.h>

static void dump(PkgList *l)
{
    for (int i = 0; i < l->count && i < 40; i++) {
        Package *p = &l->items[i];
        wprintf(L"  %-40ls %-16ls %-16ls %ls\n", p->name, p->version, p->latest, p->id);
    }
    wprintf(L"  (%d packages)\n", l->count);
}

static Job *run(int mi, int kind)
{
    Manager *m = &g_mgrs[mi];
    Job *j = job_new(kind, mi, L"probe");
    int c = kind == JK_LIST ? C_LIST : kind == JK_OUTDATED ? C_OUTDATED : C_VERSION;
    j->parser = kind == JK_OUTDATED ? m->outParser : m->parser;
    if (kind == JK_LIST && parser_is_fs(m->parser)) copy_str(j->fsRoot, MAX_PATH, m->root);
    else if (m->cmd[c]) job_add_tpl(j, m, m->cmd[c]);
    for (int i = 0; i < j->ncmds; i++) wprintf(L"> %ls\n", j->cmds[i]);
    job_start(j);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (msg.message == WM_APP_JOBDONE) break;
        if (msg.message == WM_APP_LOG) free((void *)msg.lParam);
    }
    wprintf(L"  exit=%ld out=%zu bytes err=%zu bytes %.1fs\n", (long)j->exitCode, j->outLen, j->errLen, (j->t1 - j->t0) / 1000.0);
    if (j->errLen) { WCHAR *e = bytes_to_wide(j->err, j->errLen); wprintf(L"  stderr: %.300ls\n", e); free(e); }
    return j;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc >= 4 && !wcscmp(argv[1], L"--parse")) {
        WCHAR *t = read_file_utf(argv[3]);
        if (!t) { wprintf(L"cannot read %ls\n", argv[3]); return 1; }
        PkgList l = { 0 };
        parse_output(_wtoi(argv[2]), t, &l);
        dump(&l);
        return 0;
    }
    runner_init(CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL));
    config_load();
    mgr_init_builtins();
    config_load_managers();
    mgr_detect_all();
    for (int a = 1; a < argc; a++) {
        int mi = mgr_index(argv[a]);
        if (mi < 0) { wprintf(L"unknown manager %ls\n", argv[a]); continue; }
        Manager *m = &g_mgrs[mi];
        wprintf(L"== %ls  exe=%ls root=%ls found=%d\n", m->name, m->exe, m->root, m->found);
        if (!m->found) continue;
        Job *v = run(mi, JK_VERSION);
        if (v->text) { WCHAR ver[48]; extract_version(v->text, ver, 48); wprintf(L"  version: %ls\n", ver); }
        Job *j = run(mi, JK_LIST);
        dump(&j->result);
        if (m->cmd[C_OUTDATED]) { Job *o = run(mi, JK_OUTDATED); dump(&o->result); }
    }
    return 0;
}
