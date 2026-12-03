#!/usr/bin/env python3
"""Publish and package a complete native Windows Corpus Workbench installer."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
LANGUAGES = ("en", "es", "fr", "pt", "de", "el")
OPENNLP = ["opennlp-tools-2.5.12.jar", "slf4j-api-2.0.17.jar", "slf4j-nop-2.0.17.jar"] + [
    f"opennlp-models-{task}-{code}-1.3.0.jar" for code in LANGUAGES for task in ("sentdetect", "tokenizer", "pos")]
ASSEMBLIES = ("CorpusWorkbench", "CorpusCrawler", "WikipediaCorpus", "NgramTrie", "NgramTrie.UI",
              "NgramTrie.Reader", "KeyboardSimulator", "GBUTest", "GBUTest.Fuzzer", "GBUTest.UI")
CRT = ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")
CRT_BY_ARCH = {"x64": CRT, "x86": ("msvcp140.dll", "vcruntime140.dll")}
RUNTIME_VERSION = "8.0.34"
ICON_FILE = HERE.parent / "Resources" / "CorpusWorkbench.ico"
ICON_RESOURCE = "CorpusWorkbench.AppIcon.ico"
PORTUGUESE_ASSETS = ("words_pt.txt", "Portuguese-BR-NOTICE.txt", "Portuguese-PT-NOTICE.txt",
                    "Portuguese-PT-LICENSES.txt", "Portuguese-LGPL-3.0.txt", "Portuguese-GPL-3.0.txt",
                    "Portuguese-MPL-1.1.txt", "portuguese-provenance.json")


def digest(path: Path) -> str:
    value = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(data)
    return value.hexdigest()


def numeric_file_version(release: str) -> str:
    """Keep the public release spelling while supplying Windows' four fields."""
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?", release):
        raise ValueError("Use three or four numeric release components")
    parts = [int(part) for part in release.split(".")]
    if any(part > 65535 for part in parts):
        raise ValueError("Windows release components must be between 0 and 65535")
    return ".".join(str(part) for part in parts + [0] * (4 - len(parts)))


def source_state() -> dict:
    """Record the producer checkout without requiring Git in source archives."""
    try:
        revision = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "HEAD"], check=True,
                                  capture_output=True, text=True).stdout.strip()
        changes = subprocess.run(["git", "-C", str(ROOT), "status", "--porcelain", "--untracked-files=no"],
                                 check=True, capture_output=True, text=True).stdout
    except (OSError, subprocess.CalledProcessError):
        return {"sourceRevision": None, "sourceDirty": None}
    return {"sourceRevision": revision, "sourceDirty": bool(changes.strip())}


def validate_icon(path: Path) -> None:
    """Require complete Windows icon frames before building a branded setup."""
    data = path.read_bytes()
    if len(data) < 6 or data[:4] != b"\0\0\1\0":
        raise ValueError("Invalid Corpus Workbench Windows icon")
    count = struct.unpack_from("<H", data, 4)[0]
    if not count or len(data) < 6 + 16 * count:
        raise ValueError("Truncated Corpus Workbench icon directory")
    sizes = set()
    for index in range(count):
        width, height, _, reserved, planes, bits, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * index)
        width, height = width or 256, height or 256
        if width != height or reserved or planes not in (0, 1) or bits != 32 or size == 0 or offset < 6 + 16 * count or offset + size > len(data):
            raise ValueError("Invalid or truncated Corpus Workbench icon frame")
        if width in sizes:
            raise ValueError("Duplicate Corpus Workbench icon size")
        sizes.add(width)
    if not {16, 20, 24, 32, 40, 48, 64, 128, 256}.issubset(sizes):
        raise ValueError("Corpus Workbench icon is missing required Windows sizes")


def safe_name(value: str) -> str:
    path = PurePosixPath(value)
    if not value or path.is_absolute() or any(part in ("", ".", "..") for part in path.parts) or any(
            ord(char) < 32 or char in '\\:*?<>"|' for char in value):
        raise ValueError("Unsafe payload path: " + value)
    return value


def nsi_quote(value: str) -> str:
    return '"' + value.replace('$', '$$').replace('"', '$' + '\\' + '"') + '"'


def copy_file(source: Path, destination: Path) -> None:
    if source.is_symlink() or not source.is_file():
        raise ValueError("Missing or linked release input: " + str(source))
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def copy_tree(source: Path, destination: Path) -> None:
    if not source.is_dir():
        raise ValueError("Missing release directory: " + str(source))
    for path in sorted(source.rglob("*")):
        if path.is_symlink():
            raise ValueError("Linked release input: " + str(path))
        if path.is_file():
            copy_file(path, destination / safe_name(path.relative_to(source).as_posix()))


def pe_native(path: Path, architecture: str = "x64") -> None:
    if architecture not in CRT_BY_ARCH:
        raise ValueError("Unsupported Windows architecture: " + architecture)
    data = path.read_bytes()
    if len(data) < 64 or data[:2] != b"MZ":
        raise ValueError("Expected a Windows PE executable: " + str(path))
    offset = struct.unpack_from("<I", data, 0x3c)[0]
    expected = 0x8664 if architecture == "x64" else 0x14c
    if offset + 6 > len(data) or data[offset:offset + 4] != b"PE\0\0" or struct.unpack_from("<H", data, offset + 4)[0] != expected:
        raise ValueError("Expected native Windows " + architecture + ": " + str(path))


def pe_x64(path: Path) -> None:
    """Compatibility helper for existing callers of the x64-only producer."""
    pe_native(path, "x64")


def inventory(payload: Path) -> list[dict]:
    return [{"path": safe_name(path.relative_to(payload).as_posix()), "bytes": path.stat().st_size,
             "sha256": digest(path)} for path in sorted(payload.rglob("*")) if path.is_file()]


def write_file_macros(payload: Path, records: list[dict], target: Path) -> None:
    # Explicit inventory is intentional: never recursively uninstall user data.
    names = [item["path"] for item in records] + ["install-manifest.json"]
    directories = set()
    lines = ["; Generated from the verified payload; do not hand-edit.", "!macro InstallOwnedFiles"]
    for name in names:
        safe_name(name)
        relative = PurePosixPath(name)
        folder = relative.parent.as_posix()
        suffix = "" if folder == "." else "\\" + folder.replace("/", "\\")
        lines.append('  SetOutPath "$INSTDIR' + suffix.replace('$', '$$') + '"')
        lines.append("  File " + nsi_quote("/oname=" + relative.name) + " " + nsi_quote(str(payload / name)))
        for parent in relative.parents:
            if parent.as_posix() != ".":
                directories.add(parent.as_posix())
    lines += ["!macroend", "", "!macro UninstallOwnedFiles"]
    for name in names:
        lines.append('  Delete "$INSTDIR\\' + name.replace('/', '\\').replace('$', '$$') + '"')
        lines.append('  IfFileExists "$INSTDIR\\' + name.replace('/', '\\').replace('$', '$$') + '" 0 +3')
        lines.append('    SetErrorLevel 5')
        lines.append('    Abort')
    for folder in sorted(directories, key=lambda value: (-len(PurePosixPath(value).parts), value)):
        lines.append('  RMDir "$INSTDIR\\' + folder.replace('/', '\\').replace('$', '$$') + '"')
    lines += ["!macroend", ""]
    target.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def add_notices(payload: Path, packages: Path, architecture: str = "x64") -> None:
    copy_file(ROOT / "LICENSE", payload / "LICENSE.txt")
    docs = payload / "licenses"
    dependencies = json.loads((payload / "CorpusWorkbench.deps.json").read_text(encoding="utf-8"))
    records = []
    for identifier, details in sorted(dependencies["libraries"].items()):
        if details.get("type") != "package":
            continue
        name, version = identifier.rsplit("/", 1)
        directory = packages / name.lower() / version.lower()
        if not directory.is_dir():
            raise ValueError("Package metadata unavailable for release notices: " + str(directory))
        notice_files = [path for path in directory.rglob("*") if path.is_file() and (
            path.suffix == ".nuspec" or re.search(r"(?:license|notice|copying)", path.name, re.I))]
        if not notice_files:
            raise ValueError("Package has no source/license metadata: " + identifier)
        for path in notice_files:
            copy_file(path, docs / "NuGet" / name / version / path.relative_to(directory))
        records.append({"package": name, "version": version, "source": f"https://www.nuget.org/packages/{name}/{version}"})
    # Runtime packs contain Microsoft's original MIT/third-party notices even
    # when the SDK does not copy those documents into dotnet publish output.
    for name in ("microsoft.netcore.app.runtime.win-" + architecture, "microsoft.windowsdesktop.app.runtime.win-" + architecture):
        directory = packages / name / RUNTIME_VERSION
        for path in directory.iterdir():
            if path.is_file() and re.search(r"license|notice", path.name, re.I):
                copy_file(path, docs / "dotnet" / name / path.name)
    jars = []
    for name in OPENNLP:
        path = payload / "OpenNlp" / "dependencies" / name
        if not path.is_file():
            raise ValueError("Required OpenNLP release input missing; run tools/CorpusCrawler/setup-opennlp.ps1: " + name)
        notices = 0
        with zipfile.ZipFile(path) as archive:
            for member in archive.namelist():
                leaf = PurePosixPath(member).name
                if re.fullmatch(r"(?:license|notice|copying)(?:\.[a-z]+)?", leaf, re.I):
                    destination = docs / "OpenNLP" / path.stem / f"{notices:02}-{leaf}"
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    destination.write_bytes(archive.read(member))
                    notices += 1
        if not notices:
            raise ValueError("OpenNLP JAR has no embedded license/notice: " + name)
        jars.append({"file": name, "sha256": digest(path)})
    docs.mkdir(exist_ok=True)
    (docs / "dependencies.json").write_text(json.dumps({"NuGet": records, "OpenNLP": jars}, indent=2) + "\n", encoding="utf-8")
    (docs / "THIRD_PARTY_NOTICES.md").write_text(
        "# Corpus Workbench third-party components\n\n"
        "AdvancedKeyboard and these desktop tools retain the repository LICENSE.txt.\n"
        "The self-contained Microsoft .NET8 Windows runtime original licenses/notices are under dotnet/.\n"
        "NuGet package source/license metadata is under NuGet/; dependencies.json identifies exact versions.\n"
        "OpenNLP/model and SLF4J original embedded licenses/notices are under OpenNLP/.\n"
        f"The C++ helper requires the bundled Microsoft Visual C++ {architecture} runtime files, redistributed under Microsoft vendor terms:\n"
        "https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files\n"
        "Vocabulary and offensive-list sources/licenses are preserved under wordlists/ and language-models/offensive/.\n"
        "Pinyin data attribution is in PinyinData.LICENSE.txt.\n", encoding="utf-8")


def validate_payload(payload: Path, architecture: str = "x64") -> None:
    if architecture not in CRT_BY_ARCH:
        raise ValueError("Unsupported Windows architecture: " + architecture)
    native = ("CorpusWorkbench.exe", "KeyboardSimulator.exe", "UICreatorModelGen.exe", "coreclr.dll", "clrjit.dll", "hostfxr.dll", "hostpolicy.dll", *CRT_BY_ARCH[architecture])
    required = [f"{name}.dll" for name in ASSEMBLIES] + list(native) + [
        "System.Windows.Forms.dll", "common-misspellings.jsonl",
        "PinyinData.LICENSE.txt", "OpenNlp/SentenceWorker.java", "Keyboards/en-US-qwerty.json",
        *["wordlists/" + name for name in PORTUGUESE_ASSETS]]
    for name in required:
        if not (payload / name).is_file():
            raise ValueError("Incomplete Corpus Workbench payload: " + name)
    if (payload / "OpenNlp/java-home.txt").exists():
        raise ValueError("Machine-specific java-home.txt must never be shipped")
    config = json.loads((payload / "CorpusWorkbench.runtimeconfig.json").read_text(encoding="utf-8"))["runtimeOptions"]
    if not config.get("includedFrameworks") or config.get("framework") or config.get("frameworks"):
        raise ValueError("Workbench must be self-contained; installed users must not require the .NET SDK/runtime")
    for name in native:
        pe_native(payload / name, architecture)
    manifest = json.loads((payload / "language-models/offensive/manifest.json").read_text(encoding="utf-8"))
    for item in manifest["languages"]:
        if digest(payload / "language-models/offensive" / item["file"]) != item["sha256"]:
            raise ValueError("Offensive-word release asset hash mismatch: " + item["file"])


def validate_helper_capabilities(capabilities: dict) -> None:
    if capabilities.get("offensiveFiltering") is not True:
        raise ValueError("Packaged native helper lacks offensive filtering")
    languages = capabilities.get("languages")
    if not isinstance(languages, list) or "pt" not in languages:
        raise ValueError("Packaged native helper lacks Portuguese vocabulary support")


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", default="0.9.6.3")
    parser.add_argument("--architecture", choices=("x64", "x86"), default="x64")
    parser.add_argument("--native-runtime", type=Path, required=True, help="Verified matching-architecture native helper and VC runtime directory")
    parser.add_argument("--nsis", type=Path, help="makensis.exe; required unless --stage-only")
    parser.add_argument("--build-root", type=Path)
    parser.add_argument("--publish-directory", type=Path)
    parser.add_argument("--skip-publish", action="store_true", help="Use an already self-contained publish directory")
    parser.add_argument("--stage-only", action="store_true")
    parser.add_argument("--nuget-packages", type=Path, default=Path(os.environ.get("NUGET_PACKAGES", str(Path.home() / ".nuget/packages"))))
    args = parser.parse_args(argv)
    try:
        file_version = numeric_file_version(args.version)
    except ValueError as error:
        parser.error(str(error))
    validate_icon(ICON_FILE)
    suffix = "" if args.architecture == "x64" else "-" + args.architecture
    build = (args.build_root or ROOT / "build" / ("release-" + args.version + suffix)).resolve()
    build.mkdir(parents=True, exist_ok=True)
    publish = (args.publish_directory or build / "publish").resolve()
    if not args.skip_publish:
        subprocess.run(["dotnet", "publish", str(ROOT / "tools/CorpusWorkbench/CorpusWorkbench.csproj"), "-c", "Release",
            "-r", "win-" + args.architecture, "--self-contained", "true", "-p:RuntimeFrameworkVersion=" + RUNTIME_VERSION, "-p:CorpusWorkbenchRelease=true",
            "-p:Version=" + args.version, "-p:FileVersion=" + file_version, "-p:AssemblyVersion=" + file_version,
            "-p:AdvancedKeyboardToolsBuildRoot=" + str(build / "dotnet"), "-m:1", "-nr:false", "--ignore-failed-sources",
            "-o", str(publish)], check=True)
    payload = Path(tempfile.mkdtemp(prefix="payload-", dir=build)).resolve()
    if (publish / "OpenNlp/java-home.txt").exists():
        raise ValueError("Publish contains private Java settings; publish with -p:CorpusWorkbenchRelease=true")
    for source in sorted(publish.rglob("*")):
        if source.is_file() and source.suffix.lower() != ".pdb":
            copy_file(source, payload / safe_name(source.relative_to(publish).as_posix()))
    for name in ("UICreatorModelGen.exe", *CRT_BY_ARCH[args.architecture]):
        copy_file(args.native_runtime / name, payload / name)
    copy_tree(ROOT / "tools/NativeTrieGenerator/source/wordlists", payload / "wordlists")
    copy_tree(ROOT / "tools/wordlists/offensive", payload / "language-models/offensive")
    copy_file(HERE / "INSTALLED_README.txt", payload / "README.txt")
    add_notices(payload, args.nuget_packages, args.architecture)
    validate_payload(payload, args.architecture)
    capabilities = subprocess.run([str(payload / "UICreatorModelGen.exe"), "--capabilities"], check=True, capture_output=True, text=True)
    validate_helper_capabilities(json.loads(capabilities.stdout))
    records = inventory(payload)
    manifest = {"format": 1, "product": "CorpusWorkbench", "version": args.version, "fileVersion": file_version, "runtimeIdentifier": "win-" + args.architecture,
                "selfContained": True, "runtimeFrameworkVersion": RUNTIME_VERSION, "files": records,
                "applicationIcon": {"resource": ICON_RESOURCE, "sha256": digest(ICON_FILE)}}
    (payload / "install-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    include = build / "Files.nsh"
    write_file_macros(payload, records, include)
    packages = build / "packages"
    packages.mkdir(exist_ok=True)
    installer = packages / f"CorpusWorkbench-{args.version}-windows-{args.architecture}-setup.exe"
    result = {"payload": str(payload), "files": len(records), "payloadBytes": sum(item["bytes"] for item in records),
              "installer": str(installer), "include": str(include), "runtimeIdentifier": "win-" + args.architecture,
              "architecture": args.architecture, "fileVersion": file_version}
    result.update(source_state())
    result["applicationIcon"] = manifest["applicationIcon"]
    if not args.stage_only:
        if args.nsis is None or not args.nsis.is_file():
            parser.error("Provide --nsis path/to/makensis.exe")
        subprocess.run([str(args.nsis.resolve()), "/V2", "/DRELEASE_VERSION=" + args.version, "/DFILE_VERSION=" + file_version,
            "/DTARGET_ARCH=" + args.architecture, "/DPAYLOAD_ROOT=" + str(payload), "/DOUTPUT_FILE=" + str(installer), "/DFILES_INCLUDE=" + str(include),
            str(HERE / "Installer.nsi")], check=True)
        pe_native(payload / "CorpusWorkbench.exe", args.architecture)
        sha = digest(installer)
        Path(str(installer) + ".sha256").write_text(f"{sha}  {installer.name}\n", encoding="ascii")
        result.update({"file": installer.name, "bytes": installer.stat().st_size, "sha256": sha, "version": args.version})
        Path(str(installer) + ".manifest.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    (build / "package-result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
