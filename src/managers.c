/* managers.c - built-in package-manager definitions, detection, command templates.
 *
 * Template placeholders:
 *   {exe}         quoted path of the detected executable
 *   {pkgs}        all selected package ids, space separated (one command)
 *   {pkg}         one package id (one command per package)
 *   {pkg@latest}  id + "@latest" unless the id already pins a version
 *   {loc}         package folder/file (one command per package)
 *   {root}        cache/repository folder of the manager
 * A command starting with "@rmdir " or "@del " is executed natively. */
#include "app.h"

Manager *g_mgrs;
int      g_nmgrs;
static int s_builtins;

const WCHAR *const g_categories[] = { L"JavaScript", L"Python", L"JVM & .NET", L"Languages", L"System", L"Custom" };
const int g_ncategories = 6;

typedef struct {
    const WCHAR *id, *name, *cat, *badge;
    COLORREF color;
    const WCHAR *url, *hint;
    const WCHAR *exeNames, *exePaths, *fsRoots, *folders;
    const WCHAR *cmd[C_COUNT];
    const WCHAR *cleanLabel, *rebuildLabel;
    int parser, outParser, flags;
    const WCHAR *x[MAX_EXTRA * 2];
} MgrDef;

/* Windows PowerShell started from PowerShell 7 inherits a PSModulePath that
 * breaks PowerShellGet; every PS command first restores the 5.1 default. */
#define PS L"{exe} -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
#define PSFIX L"$env:PSModulePath=[IO.Path]::Combine([Environment]::GetFolderPath('MyDocuments'),'WindowsPowerShell\\Modules')+';'+$env:ProgramFiles+'\\WindowsPowerShell\\Modules;'+[Environment]::GetEnvironmentVariable('PSModulePath','Machine'); "
#define WG_ACCEPT L" --accept-package-agreements --accept-source-agreements --disable-interactivity"

#define CONDA_CMDS(base) { \
    [C_VERSION] = L"{exe} --version", \
    [C_LIST] = L"{exe} list -n base --json", \
    [C_OUTDATED] = L"{exe} update -n base --all --dry-run --json", \
    [C_INSTALL] = L"{exe} install -y -n base {pkgs}", \
    [C_REMOVE] = L"{exe} remove -y -n base {pkgs}", \
    [C_UPDATE] = L"{exe} update -y -n base {pkgs}", \
    [C_UPDATEALL] = L"{exe} update -y -n base --all", \
    [C_CLEAN] = L"{exe} clean --all -y", \
    [C_REBUILD] = L"{exe} clean --index-cache -y", \
    [C_INFO] = L"{exe} list -n base {pkg}", \
    [C_SEARCH] = L"{exe} search {pkgs}", \
    [C_ROOT] = L"{exe} info --base" }

static const MgrDef DEFS[] = {
    /* ------------------------------ JavaScript ------------------------------ */
    { L"npm", L"npm", L"JavaScript", L"npm", RGB(203, 56, 55), L"https://www.npmjs.com", L"typescript eslint@9",
      L"npm", L"%ProgramFiles%\\nodejs\\npm.cmd;%APPDATA%\\npm\\npm.cmd", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} ls -g --depth=0 --json",
        [C_OUTDATED] = L"{exe} outdated -g --json", [C_INSTALL] = L"{exe} install -g {pkgs}",
        [C_REMOVE] = L"{exe} uninstall -g {pkgs}", [C_UPDATE] = L"{exe} install -g {pkg@latest}",
        [C_UPDATEALL] = L"{exe} update -g", [C_CLEAN] = L"{exe} cache clean --force",
        [C_REBUILD] = L"{exe} cache verify", [C_INFO] = L"{exe} view {pkg} name version description homepage license",
        [C_SEARCH] = L"{exe} search {pkgs}", [C_ROOT] = L"{exe} root -g" },
      L"Clear cache", L"Verify cache", P_JSON, P_JSON, 0,
      { L"Show npm config", L"{exe} config list", L"Check environment (npm doctor)", L"{exe} doctor" } },

    { L"pnpm", L"pnpm", L"JavaScript", L"pn", RGB(246, 146, 32), L"https://pnpm.io", L"typescript",
      L"pnpm", L"%LOCALAPPDATA%\\pnpm\\pnpm.exe;%LOCALAPPDATA%\\pnpm\\pnpm.cmd", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} ls -g --depth=0 --json",
        [C_OUTDATED] = L"{exe} outdated -g --format json", [C_INSTALL] = L"{exe} add -g {pkgs}",
        [C_REMOVE] = L"{exe} remove -g {pkgs}", [C_UPDATE] = L"{exe} update -g --latest {pkgs}",
        [C_UPDATEALL] = L"{exe} update -g --latest", [C_CLEAN] = L"{exe} store prune",
        [C_REBUILD] = L"{exe} store status", [C_INFO] = L"{exe} view {pkg} name version description homepage",
        [C_ROOT] = L"{exe} root -g" },
      L"Prune store", L"Verify store", P_JSON, P_JSON, 0,
      { L"Show store path", L"{exe} store path" } },

    { L"yarn", L"Yarn (classic)", L"JavaScript", L"yn", RGB(44, 142, 187), L"https://classic.yarnpkg.com", L"typescript",
      L"yarn", L"%ProgramFiles(x86)%\\Yarn\\bin\\yarn.cmd;%ProgramFiles%\\Yarn\\bin\\yarn.cmd", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} global list --depth=0",
        [C_INSTALL] = L"{exe} global add {pkgs}", [C_REMOVE] = L"{exe} global remove {pkgs}",
        [C_UPDATE] = L"{exe} global upgrade {pkgs}", [C_UPDATEALL] = L"{exe} global upgrade",
        [C_CLEAN] = L"{exe} cache clean", [C_INFO] = L"{exe} info {pkg}", [C_ROOT] = L"{exe} global dir" },
      L"Clear cache", NULL, P_TEXT, P_AUTO, 0,
      { L"Show cache folder", L"{exe} cache dir" } },

    { L"bun", L"Bun", L"JavaScript", L"bun", RGB(251, 240, 223), L"https://bun.sh", L"typescript",
      L"bun", L"%USERPROFILE%\\.bun\\bin\\bun.exe", NULL, L"%USERPROFILE%\\.bun\\install\\global",
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} pm ls -g",
        [C_INSTALL] = L"{exe} add -g {pkgs}", [C_REMOVE] = L"{exe} remove -g {pkgs}",
        [C_UPDATE] = L"{exe} add -g {pkg@latest}", [C_CLEAN] = L"{exe} pm cache rm" },
      L"Clear cache", NULL, P_TEXT, P_AUTO, 0,
      { L"Upgrade Bun itself", L"{exe} upgrade" } },

    { L"volta", L"Volta", L"JavaScript", L"vo", RGB(45, 164, 78), L"https://volta.sh", L"typescript node@22",
      L"volta", L"%ProgramFiles%\\Volta\\volta.exe;%LOCALAPPDATA%\\Volta\\bin\\volta.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list all --format plain",
        [C_INSTALL] = L"{exe} install {pkgs}", [C_REMOVE] = L"{exe} uninstall {pkg}",
        [C_UPDATE] = L"{exe} install {pkg@latest}" },
      NULL, NULL, P_TEXT, P_AUTO, 0, { 0 } },

    /* -------------------------------- Python -------------------------------- */
    { L"pip", L"pip", L"Python", L"pip", RGB(55, 117, 169), L"https://pypi.org", L"requests rich==13.7.1",
      L"python;py", L"%LOCALAPPDATA%\\Programs\\Python\\Python313\\python.exe;%LOCALAPPDATA%\\Programs\\Python\\Python312\\python.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} -m pip --version",
        [C_LIST] = L"{exe} -m pip list --format=json --disable-pip-version-check",
        [C_OUTDATED] = L"{exe} -m pip list --outdated --format=json --disable-pip-version-check",
        [C_INSTALL] = L"{exe} -m pip install {pkgs}", [C_REMOVE] = L"{exe} -m pip uninstall -y {pkgs}",
        [C_UPDATE] = L"{exe} -m pip install -U {pkgs}", [C_CLEAN] = L"{exe} -m pip cache purge",
        [C_REBUILD] = L"{exe} -m pip check", [C_INFO] = L"{exe} -m pip show {pkg}",
        [C_ROOT] = L"{exe} -c \"import sysconfig;print(sysconfig.get_paths()['purelib'])\"" },
      L"Purge cache", L"Check dependencies", P_JSON, P_JSON, MF_SKIPSTORE,
      { L"Upgrade pip itself", L"{exe} -m pip install -U pip", L"Show cache info", L"{exe} -m pip cache info" } },

    { L"pipx", L"pipx", L"Python", L"px", RGB(43, 91, 132), L"https://pipx.pypa.io", L"black httpie",
      L"pipx", L"%USERPROFILE%\\.local\\bin\\pipx.exe;%APPDATA%\\Python\\Scripts\\pipx.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list --json",
        [C_INSTALL] = L"{exe} install {pkg}", [C_REMOVE] = L"{exe} uninstall {pkg}",
        [C_UPDATE] = L"{exe} upgrade {pkg}", [C_UPDATEALL] = L"{exe} upgrade-all",
        [C_REBUILD] = L"{exe} reinstall-all", [C_ROOT] = L"{exe} environment --value PIPX_LOCAL_VENVS" },
      NULL, L"Reinstall all", P_JSON, P_AUTO, 0,
      { L"Ensure PATH", L"{exe} ensurepath" } },

    { L"uv", L"uv tools", L"Python", L"uv", RGB(222, 95, 233), L"https://docs.astral.sh/uv", L"ruff black",
      L"uv", L"%USERPROFILE%\\.local\\bin\\uv.exe;%USERPROFILE%\\.cargo\\bin\\uv.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} tool list",
        [C_OUTDATED] = L"{exe} tool list --outdated", [C_INSTALL] = L"{exe} tool install {pkg}",
        [C_REMOVE] = L"{exe} tool uninstall {pkgs}", [C_UPDATE] = L"{exe} tool upgrade {pkgs}",
        [C_UPDATEALL] = L"{exe} tool upgrade --all", [C_CLEAN] = L"{exe} cache clean",
        [C_REBUILD] = L"{exe} cache prune", [C_ROOT] = L"{exe} tool dir" },
      L"Clean cache", L"Prune cache", P_TEXT, P_TEXT, 0,
      { L"Update uv itself", L"{exe} self update", L"Installed Pythons", L"{exe} python list --only-installed" } },

    { L"conda", L"Conda", L"Python", L"co", RGB(68, 168, 51), L"https://docs.conda.io", L"numpy pandas",
      L"conda", L"%CONDA_EXE%", NULL, NULL, CONDA_CMDS(), L"Clean all", L"Refresh index cache", P_JSON, P_JSON, 0,
      { L"List environments", L"{exe} env list", L"Update conda itself", L"{exe} update -y -n base conda" } },

    { L"miniconda", L"Miniconda", L"Python", L"mc", RGB(67, 176, 42), L"https://docs.anaconda.com/miniconda", L"numpy",
      NULL, L"%USERPROFILE%\\miniconda3\\Scripts\\conda.exe;%LOCALAPPDATA%\\miniconda3\\Scripts\\conda.exe;%ProgramData%\\miniconda3\\Scripts\\conda.exe;C:\\miniconda3\\Scripts\\conda.exe",
      NULL, NULL, CONDA_CMDS(), L"Clean all", L"Refresh index cache", P_JSON, P_JSON, 0,
      { L"List environments", L"{exe} env list" } },

    { L"anaconda", L"Anaconda", L"Python", L"an", RGB(62, 176, 73), L"https://www.anaconda.com", L"numpy",
      NULL, L"%USERPROFILE%\\anaconda3\\Scripts\\conda.exe;%LOCALAPPDATA%\\anaconda3\\Scripts\\conda.exe;%ProgramData%\\anaconda3\\Scripts\\conda.exe;C:\\anaconda3\\Scripts\\conda.exe",
      NULL, NULL, CONDA_CMDS(), L"Clean all", L"Refresh index cache", P_JSON, P_JSON, 0,
      { L"List environments", L"{exe} env list" } },

    { L"miniforge", L"Miniforge", L"Python", L"mf", RGB(232, 108, 0), L"https://conda-forge.org/miniforge", L"numpy",
      NULL, L"%USERPROFILE%\\miniforge3\\Scripts\\conda.exe;%LOCALAPPDATA%\\miniforge3\\Scripts\\conda.exe;%ProgramData%\\miniforge3\\Scripts\\conda.exe",
      NULL, NULL, CONDA_CMDS(), L"Clean all", L"Refresh index cache", P_JSON, P_JSON, 0,
      { L"List environments", L"{exe} env list" } },

    { L"mamba", L"Mamba", L"Python", L"ma", RGB(47, 140, 126), L"https://mamba.readthedocs.io", L"numpy",
      L"mamba", L"%USERPROFILE%\\miniforge3\\Scripts\\mamba.exe;%USERPROFILE%\\mambaforge\\Scripts\\mamba.exe", NULL, NULL,
      CONDA_CMDS(), L"Clean all", L"Refresh index cache", P_JSON, P_JSON, 0,
      { L"List environments", L"{exe} env list" } },

    { L"micromamba", L"Micromamba", L"Python", L"\x00B5m", RGB(37, 120, 108), L"https://mamba.readthedocs.io", L"numpy",
      L"micromamba", L"%LOCALAPPDATA%\\micromamba\\micromamba.exe;%USERPROFILE%\\micromamba\\micromamba.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list -n base --json",
        [C_INSTALL] = L"{exe} install -y -n base {pkgs}", [C_REMOVE] = L"{exe} remove -y -n base {pkgs}",
        [C_UPDATE] = L"{exe} update -y -n base {pkgs}", [C_UPDATEALL] = L"{exe} update -y -n base --all",
        [C_CLEAN] = L"{exe} clean --all -y", [C_SEARCH] = L"{exe} search {pkgs}" },
      L"Clean all", NULL, P_JSON, P_AUTO, 0,
      { L"List environments", L"{exe} env list" } },

    /* ------------------------------ JVM & .NET ------------------------------ */
    { L"maven", L"Maven repository", L"JVM & .NET", L"mvn", RGB(199, 26, 54), L"https://maven.apache.org",
      L"groupId:artifactId:version  (e.g. com.google.guava:guava:33.0.0-jre)",
      L"mvn", L"%MAVEN_HOME%\\bin\\mvn.cmd;%M2_HOME%\\bin\\mvn.cmd", L"%USERPROFILE%\\.m2\\repository", NULL,
      { [C_VERSION] = L"{exe} -v", [C_INSTALL] = L"{exe} dependency:get -Dartifact={pkg}",
        [C_REMOVE] = L"@rmdir {loc}", [C_CLEAN] = L"@rmdir {root}" },
      L"Delete local repository", NULL, P_FS_MAVEN, P_AUTO, MF_FSOK, { 0 } },

    { L"gradle", L"Gradle cache", L"JVM & .NET", L"gr", RGB(32, 155, 196), L"https://gradle.org", NULL,
      L"gradle", L"%GRADLE_HOME%\\bin\\gradle.bat",
      L"%GRADLE_USER_HOME%\\caches\\modules-2\\files-2.1;%USERPROFILE%\\.gradle\\caches\\modules-2\\files-2.1", NULL,
      { [C_VERSION] = L"{exe} --version", [C_REMOVE] = L"@rmdir {loc}", [C_CLEAN] = L"@rmdir {root}" },
      L"Delete dependency cache", NULL, P_FS_GRADLE, P_AUTO, MF_FSOK,
      { L"Stop Gradle daemons", L"{exe} --stop" } },

    { L"nuget", L"NuGet packages", L"JVM & .NET", L"nu", RGB(43, 108, 176), L"https://www.nuget.org", NULL,
      L"dotnet", L"%ProgramFiles%\\dotnet\\dotnet.exe", L"%NUGET_PACKAGES%;%USERPROFILE%\\.nuget\\packages", NULL,
      { [C_REMOVE] = L"@rmdir {loc}", [C_CLEAN] = L"{exe} nuget locals global-packages --clear" },
      L"Clear global packages", NULL, P_FS_NUGET, P_AUTO, MF_FSOK,
      { L"Clear all NuGet caches", L"{exe} nuget locals all --clear", L"Show cache folders", L"{exe} nuget locals all --list" } },

    { L"dotnet", L".NET tools", L"JVM & .NET", L".N", RGB(81, 43, 212), L"https://www.nuget.org/packages?packagetype=dotnettool",
      L"dotnet-ef csharpier", L"dotnet", L"%ProgramFiles%\\dotnet\\dotnet.exe", NULL, L"%USERPROFILE%\\.dotnet\\tools",
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} tool list -g",
        [C_INSTALL] = L"{exe} tool install -g {pkg}", [C_REMOVE] = L"{exe} tool uninstall -g {pkg}",
        [C_UPDATE] = L"{exe} tool update -g {pkg}", [C_SEARCH] = L"{exe} tool search {pkg}" },
      NULL, NULL, P_TABLE, P_AUTO, 0,
      { L"Installed SDKs", L"{exe} --list-sdks", L"Installed runtimes", L"{exe} --list-runtimes" } },

    /* ------------------------------- Languages ------------------------------ */
    { L"cargo", L"Cargo", L"Languages", L"rs", RGB(222, 165, 132), L"https://crates.io", L"ripgrep fd-find",
      L"cargo", L"%CARGO_HOME%\\bin\\cargo.exe;%USERPROFILE%\\.cargo\\bin\\cargo.exe", NULL,
      L"%CARGO_HOME%\\bin;%USERPROFILE%\\.cargo\\bin",
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} install --list",
        [C_INSTALL] = L"{exe} install {pkgs}", [C_REMOVE] = L"{exe} uninstall {pkgs}",
        [C_UPDATE] = L"{exe} install {pkgs}", [C_CLEAN] = L"@rmdir %USERPROFILE%\\.cargo\\registry\\cache",
        [C_INFO] = L"{exe} search {pkg} --limit 1", [C_SEARCH] = L"{exe} search {pkgs}" },
      L"Clear registry cache", NULL, P_TEXT, P_AUTO, 0, { 0 } },

    { L"rustup", L"Rust toolchains", L"Languages", L"ru", RGB(183, 65, 14), L"https://rustup.rs", L"stable nightly 1.80",
      L"rustup", L"%CARGO_HOME%\\bin\\rustup.exe;%USERPROFILE%\\.cargo\\bin\\rustup.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} toolchain list",
        [C_INSTALL] = L"{exe} toolchain install {pkgs}", [C_REMOVE] = L"{exe} toolchain uninstall {pkgs}",
        [C_UPDATE] = L"{exe} update {pkgs}", [C_UPDATEALL] = L"{exe} update" },
      NULL, NULL, P_WORDS, P_AUTO, 0,
      { L"Update rustup itself", L"{exe} self update", L"Installed components", L"{exe} component list --installed",
        L"Check for updates", L"{exe} check" } },

    { L"go", L"Go binaries", L"Languages", L"go", RGB(0, 173, 216), L"https://pkg.go.dev",
      L"golang.org/x/tools/gopls@latest", L"go", L"%ProgramFiles%\\Go\\bin\\go.exe;%GOROOT%\\bin\\go.exe", NULL,
      L"%GOBIN%;%GOPATH%\\bin;%USERPROFILE%\\go\\bin",
      { [C_VERSION] = L"{exe} version",
        [C_LIST] = L"for /f \"delims=\" %i in ('{exe} env GOPATH') do @{exe} version -m \"%i\\bin\"",
        [C_INSTALL] = L"{exe} install {pkg@latest}", [C_REMOVE] = L"@del {loc}",
        [C_UPDATE] = L"{exe} install {pkg@latest}", [C_CLEAN] = L"{exe} clean -cache",
        [C_ROOT] = L"{exe} env GOPATH" },
      L"Clean build cache", NULL, P_GO, P_AUTO, 0,
      { L"Clean module cache", L"{exe} clean -modcache", L"Show Go environment", L"{exe} env" } },

    { L"gem", L"RubyGems", L"Languages", L"gem", RGB(204, 52, 45), L"https://rubygems.org", L"rails bundler",
      L"gem", NULL, NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list --local",
        [C_OUTDATED] = L"{exe} outdated", [C_INSTALL] = L"{exe} install {pkgs}",
        [C_REMOVE] = L"{exe} uninstall -a -x -I {pkgs}", [C_UPDATE] = L"{exe} update {pkgs}",
        [C_UPDATEALL] = L"{exe} update", [C_CLEAN] = L"{exe} cleanup",
        [C_INFO] = L"{exe} list {pkg} --details", [C_SEARCH] = L"{exe} search {pkgs}",
        [C_ROOT] = L"{exe} environment gemdir" },
      L"Remove old versions", NULL, P_TEXT, P_TEXT, 0,
      { L"Update RubyGems itself", L"{exe} update --system" } },

    { L"composer", L"Composer", L"Languages", L"php", RGB(136, 86, 48), L"https://packagist.org", L"laravel/installer",
      L"composer", L"%ProgramData%\\ComposerSetup\\bin\\composer.bat", NULL, NULL,
      { [C_VERSION] = L"{exe} --version --no-ansi", [C_LIST] = L"{exe} global show --format=json --no-ansi",
        [C_OUTDATED] = L"{exe} global outdated --direct --format=json --no-ansi",
        [C_INSTALL] = L"{exe} global require --no-interaction {pkgs}",
        [C_REMOVE] = L"{exe} global remove --no-interaction {pkgs}",
        [C_UPDATE] = L"{exe} global update --no-interaction {pkgs}",
        [C_UPDATEALL] = L"{exe} global update --no-interaction", [C_CLEAN] = L"{exe} clear-cache",
        [C_INFO] = L"{exe} global show {pkg}", [C_SEARCH] = L"{exe} search {pkgs}",
        [C_ROOT] = L"{exe} global config home" },
      L"Clear cache", NULL, P_JSON, P_JSON, 0,
      { L"Update Composer itself", L"{exe} self-update", L"Diagnose", L"{exe} diagnose" } },

    { L"vcpkg", L"vcpkg", L"Languages", L"vc", RGB(60, 110, 180), L"https://vcpkg.io", L"zlib fmt:x64-windows",
      L"vcpkg", L"%VCPKG_ROOT%\\vcpkg.exe;C:\\vcpkg\\vcpkg.exe;C:\\src\\vcpkg\\vcpkg.exe;C:\\dev\\vcpkg\\vcpkg.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} version", [C_LIST] = L"{exe} list",
        [C_INSTALL] = L"{exe} install {pkgs}", [C_REMOVE] = L"{exe} remove --recurse {pkgs}",
        [C_UPDATE] = L"{exe} upgrade {pkgs} --no-dry-run", [C_UPDATEALL] = L"{exe} upgrade --no-dry-run",
        [C_SEARCH] = L"{exe} search {pkgs}" },
      NULL, NULL, P_TEXT, P_AUTO, 0,
      { L"Preview upgrades", L"{exe} upgrade" } },

    /* -------------------------------- System -------------------------------- */
    { L"winget", L"winget", L"System", L"wg", RGB(0, 120, 212), L"https://winget.run", L"Microsoft.PowerToys 7zip.7zip",
      L"winget", L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\winget.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version",
        [C_LIST] = L"{exe} list --accept-source-agreements --disable-interactivity",
        [C_INSTALL] = L"{exe} install --id {pkg} -e" WG_ACCEPT,
        [C_REMOVE] = L"{exe} uninstall --id {pkg} -e --disable-interactivity",
        [C_UPDATE] = L"{exe} upgrade --id {pkg} -e" WG_ACCEPT,
        [C_UPDATEALL] = L"{exe} upgrade --all" WG_ACCEPT,
        [C_REBUILD] = L"{exe} source update", [C_INFO] = L"{exe} show --id {pkg} -e --accept-source-agreements",
        [C_SEARCH] = L"{exe} search {pkg} --accept-source-agreements" },
      NULL, L"Update sources", P_TABLE, P_AUTO, 0,
      { L"List available upgrades", L"{exe} upgrade --accept-source-agreements", L"Reset sources (admin)", L"{exe} source reset --force" } },

    { L"choco", L"Chocolatey", L"System", L"ch", RGB(128, 181, 227), L"https://community.chocolatey.org", L"git 7zip",
      L"choco", L"%ChocolateyInstall%\\bin\\choco.exe;%ProgramData%\\chocolatey\\bin\\choco.exe", NULL,
      L"%ChocolateyInstall%\\lib;%ProgramData%\\chocolatey\\lib",
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list -r",
        [C_OUTDATED] = L"{exe} outdated -r", [C_INSTALL] = L"{exe} install -y {pkgs}",
        [C_REMOVE] = L"{exe} uninstall -y {pkgs}", [C_UPDATE] = L"{exe} upgrade -y {pkgs}",
        [C_UPDATEALL] = L"{exe} upgrade all -y", [C_CLEAN] = L"{exe} cache remove -y",
        [C_INFO] = L"{exe} info {pkg}", [C_SEARCH] = L"{exe} search {pkgs}" },
      L"Clear cache", NULL, P_TEXT, P_TEXT, MF_ADMIN, { 0 } },

    { L"scoop", L"Scoop", L"System", L"sc", RGB(97, 162, 91), L"https://scoop.sh", L"git extras/vscode",
      L"scoop", L"%SCOOP%\\shims\\scoop.cmd;%USERPROFILE%\\scoop\\shims\\scoop.cmd", NULL,
      L"%SCOOP%\\apps;%USERPROFILE%\\scoop\\apps",
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} list", [C_OUTDATED] = L"{exe} status",
        [C_INSTALL] = L"{exe} install {pkgs}", [C_REMOVE] = L"{exe} uninstall {pkgs}",
        [C_UPDATE] = L"{exe} update {pkgs}", [C_UPDATEALL] = L"{exe} update *",
        [C_CLEAN] = L"{exe} cache rm *", [C_REBUILD] = L"{exe} cleanup *",
        [C_INFO] = L"{exe} info {pkg}", [C_SEARCH] = L"{exe} search {pkg}" },
      L"Clear download cache", L"Remove old versions", P_TABLE, P_TABLE, 0,
      { L"Update Scoop & buckets", L"{exe} update", L"Run checkup", L"{exe} checkup", L"List buckets", L"{exe} bucket list" } },

    { L"pacman", L"MSYS2 pacman", L"System", L"ms", RGB(140, 86, 191), L"https://packages.msys2.org", L"mingw-w64-ucrt-x86_64-gcc",
      L"pacman", L"C:\\msys64\\usr\\bin\\pacman.exe;%ProgramFiles%\\msys64\\usr\\bin\\pacman.exe", NULL, NULL,
      { [C_VERSION] = L"{exe} --version", [C_LIST] = L"{exe} -Q", [C_OUTDATED] = L"{exe} -Qu",
        [C_INSTALL] = L"{exe} -S --noconfirm {pkgs}", [C_REMOVE] = L"{exe} -R --noconfirm {pkgs}",
        [C_UPDATE] = L"{exe} -S --noconfirm {pkgs}", [C_UPDATEALL] = L"{exe} -Syu --noconfirm",
        [C_CLEAN] = L"{exe} -Scc --noconfirm", [C_REBUILD] = L"{exe} -Sy",
        [C_INFO] = L"{exe} -Qi {pkg}", [C_SEARCH] = L"{exe} -Ss {pkg}" },
      L"Clear package cache", L"Refresh databases", P_TEXT, P_TEXT, 0, { 0 } },

    { L"psgallery", L"PowerShell modules", L"System", L"ps", RGB(38, 113, 190), L"https://www.powershellgallery.com", L"PSReadLine Pester",
      NULL, L"%SystemRoot%\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", NULL, NULL,
      { [C_VERSION] = PS L"\"$PSVersionTable.PSVersion.ToString()\"",
        [C_LIST] = PS L"\"" PSFIX L"Get-InstalledModule | Select-Object Name,@{n='Version';e={$_.Version.ToString()}},Description | ConvertTo-Json -Compress\"",
        [C_INSTALL] = PS L"\"" PSFIX L"Install-Module -Name '{pkg}' -Scope CurrentUser -Force -AllowClobber\"",
        [C_REMOVE] = PS L"\"" PSFIX L"Uninstall-Module -Name '{pkg}' -AllVersions -Force\"",
        [C_UPDATE] = PS L"\"" PSFIX L"Update-Module -Name '{pkg}' -Force\"",
        [C_UPDATEALL] = PS L"\"" PSFIX L"Get-InstalledModule | Update-Module -Force\"",
        [C_INFO] = PS L"\"" PSFIX L"Get-InstalledModule -Name '{pkg}' | Format-List Name,Version,Author,Description,InstalledLocation\"",
        [C_SEARCH] = PS L"\"" PSFIX L"Find-Module -Name '*{pkg}*' | Select-Object -First 30 Name,Version,Description | Format-Table -AutoSize\"" },
      NULL, NULL, P_JSON, P_AUTO, 0,
      { L"List repositories", PS L"\"" PSFIX L"Get-PSRepository | Format-Table -AutoSize\"" } },
};

static int s_ndefs = sizeof(DEFS) / sizeof(DEFS[0]);

void mgr_set(WCHAR **field, const WCHAR *v)
{
    free(*field);
    *field = (v && *v) ? xwcsdup(v) : NULL;
}

void mgr_init_builtins(void)
{
    g_mgrs = xcalloc((size_t)s_ndefs + 64, sizeof(Manager));
    for (int i = 0; i < s_ndefs; i++) {
        const MgrDef *d = &DEFS[i];
        Manager *m = &g_mgrs[i];
        m->id = xwcsdup(d->id);
        m->name = xwcsdup(d->name);
        m->cat = xwcsdup(d->cat);
        m->badge = xwcsdup(d->badge);
        m->color = d->color;
        m->url = d->url ? xwcsdup(d->url) : NULL;
        m->hint = d->hint ? xwcsdup(d->hint) : NULL;
        m->exeNames = d->exeNames ? xwcsdup(d->exeNames) : NULL;
        m->exePaths = d->exePaths ? xwcsdup(d->exePaths) : NULL;
        m->fsRoots = d->fsRoots ? xwcsdup(d->fsRoots) : NULL;
        m->folders = d->folders ? xwcsdup(d->folders) : NULL;
        for (int c = 0; c < C_COUNT; c++) m->cmd[c] = d->cmd[c] ? xwcsdup(d->cmd[c]) : NULL;
        m->cleanLabel = d->cleanLabel ? xwcsdup(d->cleanLabel) : NULL;
        m->rebuildLabel = d->rebuildLabel ? xwcsdup(d->rebuildLabel) : NULL;
        m->parser = d->parser;
        m->outParser = d->outParser;
        m->flags = d->flags;
        m->admin = (d->flags & MF_ADMIN) != 0;
        for (int x = 0; x < MAX_EXTRA && d->x[x * 2]; x++) {
            m->extra[x].label = xwcsdup(d->x[x * 2]);
            m->extra[x].cmd = xwcsdup(d->x[x * 2 + 1]);
            m->nextra++;
        }
    }
    g_nmgrs = s_builtins = s_ndefs;
}

int mgr_builtin_count(void) { return s_builtins; }

int mgr_index(const WCHAR *id)
{
    for (int i = 0; i < g_nmgrs; i++) if (g_mgrs[i].id && !_wcsicmp(g_mgrs[i].id, id)) return i;
    return -1;
}

Manager *mgr_add_custom(void)
{
    if (g_nmgrs >= s_builtins + 64) return NULL;
    Manager *m = &g_mgrs[g_nmgrs++];
    memset(m, 0, sizeof(*m));
    m->custom = TRUE;
    m->parser = P_AUTO;
    m->outParser = P_AUTO;
    return m;
}

void mgr_free_fields(Manager *m)
{
    free(m->id); free(m->name); free(m->cat); free(m->badge); free(m->url); free(m->hint);
    free(m->exeNames); free(m->exePaths); free(m->fsRoots); free(m->folders);
    for (int c = 0; c < C_COUNT; c++) free(m->cmd[c]);
    free(m->cleanLabel); free(m->rebuildLabel);
    for (int x = 0; x < m->nextra; x++) { free(m->extra[x].label); free(m->extra[x].cmd); }
    pkglist_clear(&m->pkgs);
    pkglist_clear(&m->outdated);
    free(m->error);
    memset(m, 0, sizeof(*m));
}

void mgr_remove(int index)
{
    if (index < 0 || index >= g_nmgrs) return;
    mgr_free_fields(&g_mgrs[index]);
    memmove(&g_mgrs[index], &g_mgrs[index + 1], (size_t)(g_nmgrs - index - 1) * sizeof(Manager));
    g_nmgrs--;
}

/* Searches only the PATH directories. SearchPathW(NULL, ...) would also look
 * in the app's folder and the current folder, where a stray npm.cmd could
 * shadow the real one. */
static BOOL search_name(const WCHAR *path, const WCHAR *name, BOOL skipStore, WCHAR *out, WCHAR *storeFallback)
{
    static const WCHAR *const exts[] = { L".exe", L".cmd", L".bat", L".com" };
    if (!path || !*path || wcspbrk(name, L"\\/:")) return FALSE;
    BOOL hasExt = wcschr(name, '.') != NULL;
    for (int e = 0; e < (hasExt ? 1 : 4); e++) {
        WCHAR buf[MAX_PATH];
        if (SearchPathW(path, name, hasExt ? NULL : exts[e], MAX_PATH, buf, NULL)) {
            if (skipStore && StrStrIW(buf, L"\\Microsoft\\WindowsApps\\")) {
                if (!storeFallback[0]) copy_str(storeFallback, MAX_PATH, buf);
                continue;
            }
            copy_str(out, MAX_PATH, buf);
            return TRUE;
        }
    }
    return FALSE;
}

void mgr_detect(Manager *m)
{
    m->exe[0] = m->root[0] = 0;
    if (m->override_[0]) {
        WCHAR *e = expand_env(m->override_);
        if (file_exists(e)) copy_str(m->exe, MAX_PATH, e);
        free(e);
    }
    WCHAR storeFb[MAX_PATH] = L"";
    if (!m->exe[0] && m->exeNames) {
        DWORD pn = GetEnvironmentVariableW(L"PATH", NULL, 0);
        WCHAR *path = xmalloc((pn + 1) * sizeof(WCHAR));
        if (!pn || !GetEnvironmentVariableW(L"PATH", path, pn)) path[0] = 0;
        WCHAR *dup = xwcsdup(m->exeNames), *ctx = NULL;
        for (WCHAR *t = wcstok_s(dup, L";", &ctx); t && !m->exe[0]; t = wcstok_s(NULL, L";", &ctx))
            search_name(path, wtrim(t), (m->flags & MF_SKIPSTORE) != 0, m->exe, storeFb);
        free(dup);
        free(path);
    }
    if (!m->exe[0] && m->exePaths) first_existing(m->exePaths, FALSE, m->exe, MAX_PATH);
    if (!m->exe[0] && storeFb[0]) copy_str(m->exe, MAX_PATH, storeFb);
    if (m->fsRoots) first_existing(m->fsRoots, TRUE, m->root, MAX_PATH);
    if (!m->root[0] && m->folders) first_existing(m->folders, TRUE, m->root, MAX_PATH);
    m->found = m->exe[0] || ((m->flags & MF_FSOK) && m->root[0]);
}

void mgr_detect_all(void)
{
    env_refresh();      /* pick up managers installed after we started */
    for (int i = 0; i < g_nmgrs; i++) mgr_detect(&g_mgrs[i]);
}

const WCHAR *mgr_cmd_label(int c)
{
    static const WCHAR *const L_[] = { L"Version", L"List", L"Check updates", L"Install", L"Remove", L"Update",
                                       L"Update all", L"Clear cache", L"Rebuild cache", L"Info", L"Search", L"Folder" };
    return (c >= 0 && c < C_COUNT) ? L_[c] : L"";
}

/* ---------- template expansion ---------- */
static void add_quoted(WBuf *b, const WCHAR *s, BOOL native)
{
    BOOL q = FALSE;
    if (!native) for (const WCHAR *p = s; *p; p++) if (wcschr(L" &|<>^()!,;=", *p)) q = TRUE;
    if (q) wb_addc(b, '"');
    for (const WCHAR *p = s; *p; p++) if (*p != '"') wb_addc(b, *p);
    if (q) wb_addc(b, '"');
}

static WCHAR *expand_one(Manager *m, const WCHAR *tpl, const Target *t, int nt, int one)
{
    WBuf b = { 0 };
    BOOL native = tpl[0] == '@';
    wb_add(&b, L"");
    for (const WCHAR *p = tpl; *p;) {
        if (*p == '{') {
            if (!wcsncmp(p, L"{exe}", 5)) {
                if (m->exe[0]) { wb_addc(&b, '"'); wb_add(&b, m->exe); wb_addc(&b, '"'); }
                else if (m->exeNames) { const WCHAR *e = wcschr(m->exeNames, ';'); wb_addn(&b, m->exeNames, e ? (size_t)(e - m->exeNames) : wcslen(m->exeNames)); }
                p += 5; continue;
            }
            if (!wcsncmp(p, L"{root}", 6)) { add_quoted(&b, m->root, native); p += 6; continue; }
            if (!wcsncmp(p, L"{pkgs}", 6)) {
                for (int i = 0; i < nt; i++) { if (i) wb_addc(&b, ' '); add_quoted(&b, t[i].id, native); }
                p += 6; continue;
            }
            if (!wcsncmp(p, L"{pkg@latest}", 12)) {
                if (one >= 0) {
                    add_quoted(&b, t[one].id, native);
                    const WCHAR *at = wcsrchr(t[one].id, '@');
                    if (!at || at == t[one].id) wb_add(&b, L"@latest");
                }
                p += 12; continue;
            }
            if (!wcsncmp(p, L"{pkg}", 5)) { if (one >= 0) add_quoted(&b, t[one].id, native); p += 5; continue; }
            if (!wcsncmp(p, L"{loc}", 5)) { if (one >= 0) add_quoted(&b, t[one].loc ? t[one].loc : L"", native); p += 5; continue; }
        }
        wb_addc(&b, *p++);
    }
    return b.s;
}

/* Returns an array of command lines (one per package when the template uses a
 * per-package placeholder, otherwise a single line). */
WCHAR **mgr_expand(Manager *m, const WCHAR *tpl, const Target *t, int nt, int *outN)
{
    *outN = 0;
    if (!tpl || !*tpl) return NULL;
    BOOL per = wcsstr(tpl, L"{pkg}") || wcsstr(tpl, L"{pkg@latest}") || wcsstr(tpl, L"{loc}");
    if (per && nt == 0) return NULL;
    int n = per ? nt : 1;
    WCHAR **v = xcalloc((size_t)n, sizeof(WCHAR *));
    for (int i = 0; i < n; i++) v[i] = expand_one(m, tpl, t, nt, per ? i : -1);
    *outN = n;
    return v;
}

/* Human-readable form of a template: "npm install -g <packages>". */
void command_preview(Manager *m, const WCHAR *tpl, WCHAR *out, int cch)
{
    WBuf b = { 0 };
    wb_add(&b, L"");
    WCHAR exe[MAX_PATH];
    if (m->exe[0]) copy_str(exe, MAX_PATH, PathFindFileNameW(m->exe));
    else if (m->exeNames) { copy_str(exe, MAX_PATH, m->exeNames); WCHAR *s = wcschr(exe, ';'); if (s) *s = 0; }
    else exe[0] = 0;
    PathRemoveExtensionW(exe);
    for (const WCHAR *p = tpl ? tpl : L""; *p;) {
        if (!wcsncmp(p, L"{exe}", 5)) { wb_add(&b, exe); p += 5; }
        else if (!wcsncmp(p, L"{pkgs}", 6)) { wb_add(&b, L"<packages>"); p += 6; }
        else if (!wcsncmp(p, L"{pkg@latest}", 12)) { wb_add(&b, L"<package>@latest"); p += 12; }
        else if (!wcsncmp(p, L"{pkg}", 5)) { wb_add(&b, L"<package>"); p += 5; }
        else if (!wcsncmp(p, L"{loc}", 5)) { wb_add(&b, L"<folder>"); p += 5; }
        else if (!wcsncmp(p, L"{root}", 6)) { wb_add(&b, m->root[0] ? m->root : L"<cache>"); p += 6; }
        else wb_addc(&b, *p++);
    }
    _snwprintf_s(out, cch, _TRUNCATE, L"Runs: %s", b.s);
    wb_free(&b);
}

void free_strv(WCHAR **v, int n)
{
    if (!v) return;
    for (int i = 0; i < n; i++) free(v[i]);
    free(v);
}
