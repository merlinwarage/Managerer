# CLAUDE.md: Managerer

Project memory for Claude Code. Update the **Task log** after every task.

## What this is
Native Win32 app in C17 that collects the package managers on Windows (npm, pip, uv, conda, winget, scoop, cargo, …), lists their global packages and runs install / update / remove / cache actions. The UI copies the dark "LlamaC" look the user supplied: sidebar with a purple accent button, cards, slim scrollbars, an output panel.

## Hard rules (from the user)
- **No third-party dependencies.** Only Windows system components (Win32, GDI, comctl32, comdlg32, shell32, shlwapi, dwmapi, uxtheme, Msftedit RichEdit).
- **Compile with cl.exe**: `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe` (`build.bat` sets this up through `vcvars64.bat`).
- Look commands up on the web when unsure; don't guess.
- Keep this file and README.md current.

## Build & test
- `build.bat` (release) / `build.bat debug` → `build\Managerer.exe`. Libraries are linked with `#pragma comment(lib, …)` in `main.c`, the comctl6 manifest with `#pragma comment(linker, …)`.
- `tests\build_probe.bat` → `build\probe.exe <id> [<id>…]` runs real version/list/outdated commands through the runner and parsers and prints the result. Use it after changing commands or parsers. `probe.exe --parse <parserId> <file>` parses saved output.
- UI checks: launch the exe, then post clicks with PostMessage and capture with PrintWindow (a throwaway PowerShell helper in the scratchpad, not part of the repo).

## Architecture
| File | Role |
|---|---|
| `src/app.h` | All shared types: `Manager`, `Package`/`PkgList`, `Job`, `Form`, `Gfx`, colours `C_*`, glyphs `IC_*`, messages |
| `src/main.c` | Main window. Layout rects (`layout()`), immediate-mode painting with a hit-region list (`add_hit`/`hit_at`), view = filtered+sorted index array (`rebuild_view`), job queue (`queue_action`, `start_next_action`, `on_job_done`), menus, custom-manager editor |
| `src/managers.c` | `DEFS[]` table of built-in managers (designated initialisers per command slot `C_*`), detection (`mgr_detect`: override → PATH names via SearchPath (.exe/.cmd/.bat/.com) → default paths), template expansion `mgr_expand`, `command_preview` |
| `src/parsers.c` | `P_JSON` shape-sniffing collector (npm/pnpm/pip/conda/composer/pipx/PS/scoop export), `P_TABLE` (dash-line tables; spans from dash runs or from 2-space header gaps; positional fallback for localised headers), `P_TEXT` line heuristics, `P_WORDS`, `P_GO`, `P_FS_*` folder scans |
| `src/runner.c` | Worker thread per job. `cmd.exe /d /s /c "<cmd>"`, stdout+stderr pipes with reader threads, `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, Job Object for cancel, `runas` elevation with a temp-file tail, native `@rmdir`/`@del` with a safety deny-list. Sets NO_COLOR, PYTHONUTF8 etc. for children |
| `src/dialogs.c` | `form_run()` modal form: top-level window = footer buttons, child "pane" = scrolling cards + native EDIT/COMBOBOX. `confirm_box`, `message_box` |
| `src/gfx.c` | 32-bit DIB back buffer; AA rounded rects/circles by per-pixel coverage; GDI ClearType text; fonts (Segoe UI Variable / Segoe Fluent Icons / Cascadia Mono, with fallbacks); runtime app icon; dark mode (DWM attributes 20/34/35/36, uxtheme ordinals 133/135/136) |
| `src/config.c` | `%APPDATA%\Managerer\managerer.ini` (UTF-16 so the profile API writes Unicode). Sections: `[window]`, `[app]`, `[paths]`, `[admin]`, `[custom:<id>]` |
| `src/json.c`, `src/util.c` | JSON DOM; strings, encodings (strict UTF-8 → OEM fallback, UTF-16 sniffing), `normalize_cr`, `strip_ansi`, package lists |

Data flow: `select_manager` → `load_manager` → `start_query(JK_VERSION/JK_LIST)` → worker parses → `WM_APP_JOBDONE` → `on_job_done` swaps `m->pkgs` (keeps selection), `apply_outdated`, maybe `JK_OUTDATED`. Jobs carry `mgrId` (not just an index) so deleting a custom manager can't misroute results; `listGen` drops stale list results.

## Gotchas learned (keep these)
- **Never write `f(g(&n), n)`**: argument evaluation order is unspecified, and MSVC /O2 read `n` first, so every job ran zero commands. Use `job_add_tpl()` or two statements.
- `small` is a macro in `rpcndr.h` (pulled in by windows.h). The font field is `F.sm`.
- `logf` clashes with `<math.h>`. The logger is `logfmt`.
- Windows PowerShell started from PowerShell 7 inherits a PSModulePath that breaks PowerShellGet. Every PS command starts with the `PSFIX` reset (managers.c).
- `PostMessage(NULL, …)` posts to the *calling* (worker) thread. The probe needs a message-only window.
- Concurrent jobs must restrict inherited handles (handle list), or pipes never reach EOF. A grandchild (build server, daemon) can still hold a pipe: readers get 3 s of grace after exit, then `CancelSynchronousIo`.
- npm/pnpm `outdated` exit with code 1 when updates exist: judge by the parsed result, not the exit code.
- winget output is a fixed-width table with spinner `\r` noise. `normalize_cr` keeps the text after the last bare CR.
- RichEdit separates lines with a bare `\r`; convert to CRLF when copying.
- Node.js 25+ no longer bundles Corepack, but nvm installs can still carry old `yarn.cmd`/`pnpm.cmd` shims that point at `node_modules\corepack\dist\*.js` → MODULE_NOT_FOUND. That's the user's environment, not a bug: `diagnose()` (util.c) explains it. Fix: `npm install -g yarn`, or `npm install -g corepack` + `corepack enable`.
- A failing version command must not yield a version from stderr (it could be node's or python's version). `m->broken` is set when exit ≠ 0 and stdout gives no version.
- `env_refresh()` (util.c, called by `mgr_detect_all`) rebuilds the environment with `CreateEnvironmentBlock` (userenv.lib). PATH = registry entries first, then inherited extras (an activated venv/conda loses precedence). Other variables are set only if not inherited, so shell overrides win, but an *inherited* stale value is not updated. `search_name` passes this PATH to `SearchPathW` explicitly, so it never searches the app folder or the current folder.
- `NoDefaultCurrentDirectoryInExePath=1` is set for children. Tested: cmd.exe then skips its working folder. Note that the Claude Code shell already sets this variable, so to test the current-folder search, remove it from the child's environment.
- `pip list --outdated` takes about 65 s here (it queries PyPI once per package). A long "Checking for updates…" on pip is normal, not a hang.
- Popup menus can't be captured with PrintWindow. Use CopyFromScreen after SetForegroundWindow, and close the menu with WM_CANCELMODE (scratchpad `menushot.ps1`).
- Two app instances share the window class `ManagererMain` and the INI. In UI tests, find the window by PID, and back up/restore the INI. A running exe locks `build\Managerer.exe` (LNK1104): link a test copy elsewhere instead of closing the user's instance.

## Verification status
- Checked against real output on the dev machine: npm, pnpm, pip, uv, bun, cargo, rustup, dotnet tools, winget (480 rows), PowerShell modules, Gradle cache scan. Actions verified end to end: Info (`npm view`) with streaming, queue status, auto-scroll.
- **Not verified live** (no install available, from docs/knowledge): yarn (broken corepack locally), volta, pipx, conda family + `--dry-run --json` update check, maven, nuget scan, go, gem, composer, vcpkg, choco (2.x `list -r`, `cache remove` needs 2.1+), scoop (`list`/`status` table parsing), pacman, `uv tool list --outdated` output format.
- Install/remove/update/clean actions were not executed on the dev machine, to avoid changing its software.

## Ideas / backlog
- Conda environment picker; per-environment lists.
- Background "load all" with counts in the sidebar on startup (setting).
- Resource file (.rc) for an Explorer icon and version info (the window icon is drawn at runtime today).
- Light theme.

## Task log
- **2026-12-12**: Initial implementation. 29 built-in managers in 6 groups, custom managers, async runner with queue/cancel/elevation, parsers, dark custom-drawn UI (sidebar, header actions, filter + All/Updates chips, sortable list, selection bar, output panel with splitter), dialogs, INI config, export/import, probe harness, README. Builds clean with /W4.
- **2026-12-12**: Failure diagnosis. `diagnose()` in util.c matches known error text (Corepack missing on Node 25+, Store Python stub, "not recognized", execution policy, EPERM/EACCES/access denied/elevation, DNS errors, missing pip) and returns a hint. The hint goes to the output panel after a failed action/version job, and as a card in the list error state (`m->errHint`). The header shows a red "not working" pill when `m->broken`. Checked against the real Yarn/Corepack failure (screenshot).
- **2026-12-12**: Detection on other PCs. `env_refresh()` reads PATH and new variables from the registry at start-up and on Re-detect. Children inherit the refreshed environment. SearchPathW is limited to the PATH folders. NoDefaultCurrentDirectoryInExePath is set. Verified: with probe run under PATH=System32 only and a fake npm.cmd in its working folder, it still found the real nvm npm (16 packages) and pip (42). GUI still finds 15/29.
- **2026-12-12**: Update by level. *Update all* opens a menu (`do_update_all(x,y)`): all / minor+patch / patch, with counts. It appears only when the manager has both C_UPDATE and C_OUTDATED; otherwise the button runs `do_update_all_now()` directly. `pkg_update_level()` (util.c) uses caret rules. `update_by_level()` confirms with a "name old → new" list, then runs C_UPDATE per package (each update command installs the newest version, which is inside the level by construction). `pkg_outdated` now compares the numeric parts first (pre-release → release counts as an update; equal numbers with a suffix on both sides fall back to StrCmpLogicalW for pacman `-1 → -2`). Tested with a scratch unit test (20 cases) and a GUI menu capture on pip (7/5/1). The confirm dialog was not opened in the test, and no updates were run.
  - Same day: the Add/Edit manager dialog is capped at 60% of the work-area height (new `Form.maxPct`, 0 = default 85%). It was 85% and too tall; the content scrolls. Checked: 874 px tall on this screen. The old height was not measured; it was the 85% cap.
  - Possible follow-up: update to the newest version *within* a level (1.2.3 → 1.2.9 when 2.0 exists). This needs per-manager version-range templates (npm `pkg@~1.2.3`, pip `pkg~=1.2.3`, cargo `--version ~1.2.3`, gem `-v '~> 1.2.3'`, composer `pkg:~1.2.3`). Not done; verify the syntax first.
