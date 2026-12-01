# Windows Corpus Workbench installer

This canonical packaging entry point produces the actual per-user NSIS setup
`CorpusWorkbench-<version>-windows-x64-setup.exe`. Both ESP-OS and LVGL UI Creator
release distributions include the same setup executable. It is a Windows x64
WinForms application, not a Linux/macOS GUI package.

From a complete AdvancedKeyboard checkout, build the native helper and prepare
the original six-language OpenNLP assets with `tools/CorpusCrawler/setup-opennlp.ps1`.
The latter downloads versioned Maven artifacts and verifies their published
checksums. Supply a verified native runtime folder containing the x64
`UICreatorModelGen.exe` and matching `msvcp140.dll`, `vcruntime140.dll` and
`vcruntime140_1.dll` (the normal Creator runtime contains these files).

```powershell
python tools/CorpusWorkbench/Packaging/build_installer.py --version 0.9.6.2 `
  --native-runtime C:\verified-native-runtime --nsis C:\NSIS\makensis.exe
```

The build uses a self-contained .NET 8.0.34 `win-x64` publish. A .NET SDK is only
needed on the build host. Cached official runtime packs can be used offline;
otherwise .NET restore downloads its versioned official packages. Publish build
intermediates are isolated under `build/release-<version>/dotnet` so packaging
does not replace normal developer outputs. `--skip-publish --publish-directory`
accepts an already prepared self-contained publish with the release properties.
`--stage-only` verifies/stages the payload without running NSIS.

All linked tool assemblies, data and keyboards are packaged together. The native
helper and VC runtime, vocabulary/offensive lists and original notices are
included. Package validation rejects a missing tool/runtime/data file, a
framework-dependent publish or private `OpenNlp/java-home.txt`. Original licenses
and NuGet/OpenNLP source/version metadata are preserved. See `INSTALLED_README.txt`
for the clearly documented external JDK 17+ requirement of the original six
OpenNLP collection profiles; no .NET runtime/SDK is required by installed users.

`install-manifest.json` owns exact file hashes. Generated NSIS macros install and
delete only those files, with nonrecursive empty-directory removal. User settings
and corpora are not reset. An isolated smoke prefix can be exercised with the
companion installer test. `CorpusWorkbench.exe --smoke-test <report.json>` builds
all six real tool pages without displaying a top-level window or starting jobs;
it uses an isolated Workbench store and disposes pages without their
settings-saving FormClosing handlers.

The `.sha256` and producer manifest beside the setup are build/release evidence.
The producer manifest records `sourceRevision` and `sourceDirty` when built from
a Git checkout; release builds should identify their final clean revision.
Installer-only distribution collectors copy the setup executable, not these
sidecars or the publish/build directories.

## Bundling from another setup

The ESP-OS and LVGL UI Creator setups can bundle this executable and invoke it
with `/S`. It installs or upgrades the shared per-user Workbench at
`%LOCALAPPDATA%\Programs\CorpusWorkbench`. Wait for the process and require exit
code zero before reporting that the parent setup succeeded. A child failure must
fail the parent installation; do not silently skip Workbench. Parent uninstall
must leave the independently registered Workbench intact because both products
can use it.

For isolated installer tests, use `/S /ISOLATED /D=<new owned prefix>`, with `/D`
last using NSIS's unquoted-directory grammar. Isolated mode suppresses normal
registry entries and shortcuts, requires a separate prefix, and cannot replace a
production-mode installation. The checks exercise rejection of foreign folders,
mode mismatches and locked-file failures as well as a successful upgrade. Exit
codes are 0 for success, 2 for unsupported/isolation setup, 3 for foreign/mismatched
ownership, 4 for a failed previous uninstaller, and 5 for required file or
registration I/O failure. User files and preferences remain outside parent
uninstall ownership.
