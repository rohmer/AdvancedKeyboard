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
python tools/CorpusWorkbench/Packaging/build_installer.py --version 0.9.6.1 `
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
Installer-only distribution collectors copy the setup executable, not these
sidecars or the publish/build directories.
