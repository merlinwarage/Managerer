![Language: C](https://img.shields.io/badge/language-C-blue)
![Platform: Windows 10/11](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6)
![Dependencies: none](https://img.shields.io/badge/dependencies-none-brightgreen)

<p align="center">
  <img src="docs/main.png" alt="Main" width="100%">
</p>

# Managerer

A native Windows app for the package managers on your PC. It finds npm, pip, uv, conda, winget, Scoop, Cargo and two dozen others, shows each one's global packages, and lets you install, update, remove and clean caches from one window.

- **Native and small.** Win32 written in C. No frameworks, no runtimes, no third-party code. One ~350 KB `.exe`.
- **Fast.** Every command runs on a background thread. The list scrolls smoothly and nothing blocks the window.
- **Dark, modern UI.** Custom-drawn controls with anti-aliased rounded shapes, a title bar coloured to match, a live output panel, and keyboard shortcuts for everything.

## Features

- **Detection.** Finds each manager on `PATH` and in its usual install folders. You can set any executable path by hand. The `PATH` is read fresh from the registry at start-up and on *Re-detect*, so a manager installed while the app (or the terminal that started it) was open is found without signing out. Only the `PATH` folders are searched, never the app's folder or the current folder.
- **Package list.** Global packages with their installed version, latest version and details. Filter, sort, select several rows (click, Ctrl+click, Shift+click, keyboard).
- **Update check.** Outdated packages get a green arrow, and the sidebar shows how many updates each manager has.
- **Update by level.** *Update all* opens a menu: all updates, minor and patch only (no major), or patch only, each with its count. Levels follow the caret rule of npm and Cargo: a change in the left-most non-zero part is major, so `0.1.x → 0.2.0` counts as major. You see the list of packages before anything runs. Packages whose newest version is a bigger step are skipped, not moved to an in-between version.
- **Actions.** Install, update selected, update all, remove, clear cache, verify/rebuild cache and show package info, plus extra per-manager actions (for example *Upgrade pip itself* or *Stop Gradle daemons*).
- **Output panel.** Live, colour-coded command output. Actions run in a queue and can be cancelled (the whole process tree is stopped).
- **Failure hints.** A manager whose version command fails gets a red *not working* label. For common failures (missing Corepack on Node.js 25+, the Microsoft Store Python placeholder, blocked PowerShell scripts, permission and network errors) the app says what went wrong and how to fix it.
- **Administrator mode.** Turned on per manager (on by default for Chocolatey). Actions run elevated through UAC and their output still streams into the panel.
- **Export / import.** Save a manager's package list to a text file, or install everything listed in one.
- **Custom managers.** Add any command-line tool with your own commands, or duplicate a built-in manager and change it.

## Supported package managers

| Group | Manager | Packages listed | Update check |
|---|---|---|---|
| JavaScript | npm | `npm ls -g` | yes |
| | pnpm | `pnpm ls -g` | yes |
| | Yarn (classic) | `yarn global list` | no |
| | Bun | `bun pm ls -g` | no |
| | Volta | `volta list all` | no |
| Python | pip | `python -m pip list` | yes |
| | pipx | `pipx list --json` | no (Upgrade all available) |
| | uv | `uv tool list` | yes |
| | Conda, Miniconda, Anaconda, Miniforge, Mamba | `conda list -n base` | yes (dry-run solve) |
| | Micromamba | `micromamba list -n base` | no |
| JVM & .NET | Maven | scan of `~/.m2/repository` | no |
| | Gradle | scan of the Gradle module cache | no |
| | NuGet | scan of `~/.nuget/packages` | no |
| | .NET tools | `dotnet tool list -g` | no |
| Languages | Cargo | `cargo install --list` | no |
| | Rust toolchains | `rustup toolchain list` | `rustup check` (menu) |
| | Go binaries | `go version -m $GOPATH/bin` | no |
| | RubyGems | `gem list --local` | yes |
| | Composer | `composer global show` | yes |
| | vcpkg (classic) | `vcpkg list` | no |
| System | winget | `winget list` | yes (from the list itself) |
| | Chocolatey | `choco list -r` | yes |
| | Scoop | `scoop list` | yes (`scoop status`) |
| | MSYS2 pacman | `pacman -Q` | yes |
| | PowerShell modules | `Get-InstalledModule` | no |

Every command is listed in [`src/managers.c`](src/managers.c). Managers that are not installed are hidden; click **N hidden** at the bottom of the sidebar to show them.

> **How well each one is tested.** The managers I could run on the development machine were checked against their real output: npm, pnpm, pip, uv, Bun, Cargo, rustup, .NET tools, winget, PowerShell modules and the Gradle cache. The others are implemented from their documentation and have **not** been verified against a live install: Yarn, Volta, pipx, the Conda family, Maven, NuGet, Go, RubyGems, Composer, vcpkg, Chocolatey, Scoop and pacman. Please open an issue if a list comes out empty or wrong; the output panel shows the exact command and its error text.

## Build

Requirements: Windows 10 1809 or later, and the MSVC Build Tools (Visual Studio 2022 Build Tools with the Windows SDK).

```bat
build.bat          :: release build -> build\Managerer.exe
build.bat debug    :: debug build with symbols
```

`build.bat` calls `vcvars64.bat` from `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools`. To use another installation, set `VSROOT` (the Visual Studio folder) or `CL_EXE` (the full path to `cl.exe`) first.

The only libraries linked are Windows system libraries (`user32`, `gdi32`, `comctl32`, `comdlg32`, `shell32`, `shlwapi`, `dwmapi`, `uxtheme`, `advapi32`, `ole32`). The output panel uses the RichEdit control from `Msftedit.dll`, which ships with Windows.

## Using it

| Shortcut | Action |
|---|---|
| Ctrl+K | Search managers |
| Ctrl+F | Filter packages |
| Alt+Up / Alt+Down | Previous / next manager |
| F5 | Refresh the current manager |
| Ctrl+I | Install packages |
| Ctrl+U | Update selected |
| Del | Remove selected |
| Enter / double-click | Package info |
| Ctrl+A, Space, Shift+arrows | Select |
| Ctrl+C | Copy selected package names |
| Ctrl+\` | Show / hide the output panel |
| Esc | Clear the selection or the search box |

- **More** (header) and right-clicking a manager in the sidebar open the manager menu: check for updates, cache tools, extra actions, open the packages folder, export/import, run as administrator, set the executable path, duplicate as a custom manager.
- **Settings** (sidebar footer): automatic update checks, showing managers that are not installed, remove confirmation, re-detection, loading all managers at once.

### Custom managers

Click **Add manager**. Pick a built-in manager under *Start from* to copy its commands, or fill them in yourself. Commands run through `cmd.exe`, and these placeholders are replaced:

| Placeholder | Becomes |
|---|---|
| `{exe}` | The quoted executable path |
| `{pkgs}` | All selected package ids in one command |
| `{pkg}` | One package id; the command runs once per package |
| `{pkg@latest}` | The id with `@latest` appended, unless it already pins a version |
| `{loc}` | The package's folder or file (one command per package) |
| `{root}` | The manager's cache/repository folder |

A command that starts with `@rmdir <path>` or `@del <path>` deletes the folder or file directly, without a shell. A command left empty hides its button.

The list output can be **auto-detected** (JSON, tables with a dashes line, or text lines such as `name 1.2.3`, `name@1.2.3`, `name==1.2.3`, `name|1.2.3`), or set to one format explicitly.

### Settings file

Everything is saved in `%APPDATA%\Managerer\managerer.ini`: window placement, options, executable paths you set, the administrator flag per manager, and custom managers (one `[custom:<id>]` section each). **Settings → Open settings file** opens it in Notepad.

## How it works

| File | Contents |
|---|---|
| `src/main.c` | Main window: layout, painting, input, menus, actions, job queue |
| `src/managers.c` | Built-in manager table, detection, command templates |
| `src/parsers.c` | Output parsers (JSON, tables, text lines, `go version -m`, folder scans) |
| `src/runner.c` | Background jobs: `cmd.exe` with stdout/stderr pipes, Job Objects, UAC elevation |
| `src/dialogs.c` | Modal custom-drawn forms (install, custom manager, confirmations) |
| `src/gfx.c` | Software renderer: anti-aliased rounded shapes on a DIB, fonts, dark-mode plumbing |
| `src/json.c` | Small JSON parser |
| `src/config.c` | INI settings and custom managers |
| `src/util.c` | Strings, encodings, files, package lists |
| `tests/probe.c` | Console harness that runs a manager's real commands and prints the parsed result |

Child processes run with `NO_COLOR`, `PYTHONUTF8` and similar variables set, so their output is plain and predictable. Output is decoded as strict UTF-8 first and falls back to the OEM code page.

### Probe harness

```bat
tests\build_probe.bat
build\probe.exe npm pip winget        :: run real list/outdated commands and print the result
build\probe.exe --parse 2 output.txt  :: parse saved output (parser ids: 0 auto, 1 JSON, 2 table, 3 text, 4 words, 5 go)
```

## Limitations

- Conda-family managers work on the `base` environment. Other environments can be added as custom managers (`-n <env>`).
- Chocolatey commands assume Chocolatey 2.x (`choco list` lists local packages only from 2.0 on).
- winget output is a fixed-width table. Localised headers fall back to column order, and very wide characters in names can shift columns.
- The *Update all* fallback for managers without a native command (pip, .NET tools, Cargo, Bun…) updates packages one at a time.

## License

No license has been chosen yet. Add one before publishing.
