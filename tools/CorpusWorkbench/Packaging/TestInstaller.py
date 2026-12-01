"""Verify an actual Corpus Workbench setup without changing production settings.

Windows only. Install, exercise, upgrade and uninstall inside a new repository
build folder with /ISOLATED. The original registry, shortcuts and preferences
must remain byte-for-byte unchanged. No recursive deletion is performed.
"""
from __future__ import annotations

import argparse
import configparser
import ctypes
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import struct
import time
import uuid


ROOT = Path(__file__).resolve().parents[3]


def digest(path: Path) -> str:
    result = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def manifest_files(payload: Path) -> tuple[dict, list[dict]]:
    document = json.loads((payload / "install-manifest.json").read_text(encoding="utf-8-sig"))
    if document.get("format") != 1 or document.get("product") != "CorpusWorkbench" or document.get("runtimeIdentifier") not in ("win-x64", "win-x86") or document.get("selfContained") is not True:
        raise ValueError("Not a self-contained Windows x64/x86 Corpus Workbench payload")
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:\.\d+)?", document.get("version", "")):
        raise ValueError("Invalid payload release version")
    records = document.get("files")
    if not isinstance(records, list) or not records:
        raise ValueError("The payload inventory is empty")
    known = set()
    for record in records:
        name = record.get("path", "")
        relative = PurePosixPath(name)
        if not name or relative.is_absolute() or ".." in relative.parts or "\\" in name or ":" in name or relative.as_posix() != name or name.casefold() in known:
            raise ValueError("Invalid or duplicate payload path: " + name)
        known.add(name.casefold())
        source = (payload / name).resolve(strict=True)
        if not source.is_relative_to(payload) or not source.is_file():
            raise ValueError("Payload path escapes its root: " + name)
        if type(record.get("bytes")) is not int or record["bytes"] < 0 or not re.fullmatch(r"[0-9a-f]{64}", record.get("sha256", "")):
            raise ValueError("Invalid payload file metadata: " + name)
        if source.stat().st_size != record["bytes"] or digest(source) != record["sha256"]:
            raise ValueError("Payload hash/size mismatch: " + name)
    return document, records


def known_folder(csidl: int) -> Path:
    # Windows known folders, rather than a possibly overridden environment var.
    buffer = ctypes.create_unicode_buffer(32768)
    if ctypes.windll.shell32.SHGetFolderPathW(None, csidl, None, 0, buffer) != 0:
        raise OSError("Cannot resolve Windows known folder")
    return Path(buffer.value)


def production_snapshot() -> dict:
    import winreg
    def registry(path: str, view: int):
        try:
            key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, path, 0, winreg.KEY_READ | view)
        except FileNotFoundError:
            return None
        with key:
            values, children = {}, {}
            index = 0
            while True:
                try:
                    name, data, kind = winreg.EnumValue(key, index)
                except OSError:
                    break
                values[name] = (kind, data.hex() if isinstance(data, bytes) else data)
                index += 1
            index = 0
            while True:
                try:
                    name = winreg.EnumKey(key, index)
                except OSError:
                    break
                children[name] = registry(path + "\\" + name, view)
                index += 1
            return {"values": values, "children": children}
    programs = known_folder(2)
    local = known_folder(0x1c)
    installation = local / "Programs/CorpusWorkbench"
    installation_marker = installation / "install-mode.ini"
    paths = [local / "espos-corpus-workbench/workspace.json", local / "espos-ngram-dotnet/ui-settings.json",
             programs / "Corpus Workbench.lnk"]
    shortcuts = programs / "Corpus Workbench"
    if shortcuts.is_dir():
        paths.extend(path for path in shortcuts.rglob("*") if path.is_file())
    return {
        "registration": {name: registry(r"Software\ESP-OS\CorpusWorkbench", view)
                         for name, view in (("32", winreg.KEY_WOW64_32KEY), ("64", winreg.KEY_WOW64_64KEY))},
        "uninstall": {name: registry(r"Software\Microsoft\Windows\CurrentVersion\Uninstall\CorpusWorkbench", view)
                      for name, view in (("32", winreg.KEY_WOW64_32KEY), ("64", winreg.KEY_WOW64_64KEY))},
        "files": {str(path): digest(path) if path.is_file() else None for path in paths},
        "shortcutDirectory": shortcuts.exists(),
        "installationDirectory": {"path": str(installation), "exists": installation.exists(),
                                  "markerSha256": digest(installation_marker) if installation_marker.is_file() else None},
    }


def run(command, environment: dict, *, timeout: int = 480) -> subprocess.CompletedProcess:
    result = subprocess.run(command, env=environment, capture_output=True, text=True, encoding="utf-8", errors="replace",
                            timeout=timeout, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode:
        raise RuntimeError(f"Installer/application returned {result.returncode}: {result.stdout[-1500:]} {result.stderr[-1500:]}")
    return result


def reject(command, environment: dict, expected: int) -> None:
    result = subprocess.run(command, env=environment, capture_output=True, text=True, encoding="utf-8", errors="replace",
                            timeout=480, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode != expected:
        raise RuntimeError(f"Expected installer failure {expected}, got {result.returncode}: {result.stdout[-1000:]} {result.stderr[-1000:]}")


class DenyDelete:
    """Hold one owned fixture file open without FILE_SHARE_DELETE."""
    def __init__(self, path: Path):
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.kernel.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_void_p,
                                          ctypes.c_ulong, ctypes.c_ulong, ctypes.c_void_p]
        self.kernel.CreateFileW.restype = ctypes.c_void_p
        self.kernel.CloseHandle.argtypes = [ctypes.c_void_p]
        self.kernel.CloseHandle.restype = ctypes.c_int
        self.handle = self.kernel.CreateFileW(str(path), 0x80000000, 1, None, 3, 0x80, None)
        if self.handle == ctypes.c_void_p(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.kernel.CloseHandle(self.handle)


def installed_files(prefix: Path, records: list[dict], payload: Path) -> None:
    for record in records:
        path = prefix / record["path"]
        if not path.is_file() or path.stat().st_size != record["bytes"] or digest(path) != record["sha256"]:
            raise ValueError("Installed file differs from the payload: " + record["path"])
    if digest(prefix / "install-manifest.json") != digest(payload / "install-manifest.json"):
        raise ValueError("Installed ownership inventory differs")
    mode = configparser.ConfigParser()
    mode_bytes = (prefix / "install-mode.ini").read_bytes()
    mode.read_string(mode_bytes.decode("utf-16" if mode_bytes.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"))
    if mode.get("Installer", "Product") != "CorpusWorkbench" or mode.get("Installer", "Isolated") != "1":
        raise ValueError("Installer did not preserve isolated mode")
    document = json.loads((payload / "install-manifest.json").read_text(encoding="utf-8-sig"))
    if mode.get("Installer", "RuntimeIdentifier") != document["runtimeIdentifier"]:
        raise ValueError("Installed architecture marker differs from its payload")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--installer", type=Path, required=True)
    parser.add_argument("--payload", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("Actual NSIS installation tests require Windows")
    installer = args.installer.resolve(strict=True)
    payload = args.payload.resolve(strict=True)
    document, records = manifest_files(payload)
    architecture = document["runtimeIdentifier"].removeprefix("win-")
    expected = f"CorpusWorkbench-{document['version']}-windows-{architecture}-setup.exe"
    if installer.name != expected:
        parser.error("The installer filename does not match its payload version")
    output = (args.output or ROOT / "build/installer-tests" / ("run-" + uuid.uuid4().hex)).resolve()
    if not output.is_relative_to((ROOT / "build").resolve()) or output.exists():
        parser.error("Choose a new output directory inside this repository's build folder")
    output.mkdir(parents=True)
    prefix = output / "installed"
    temporary = output / "temp"
    temporary.mkdir()
    environment = dict(os.environ, TEMP=str(temporary), TMP=str(temporary))
    before = production_snapshot()
    # Parents depend on a real nonzero result, including under silent install.
    # These cases must fail before changing a foreign or normal installation.
    reject(subprocess.list2cmdline([str(installer), "/S", "/ISOLATED"]), environment, 2)
    foreign = output / "foreign"
    foreign.mkdir()
    original = foreign / "user-corpus.txt"
    original.write_bytes(b"Never replace unrelated files.\n")
    reject(subprocess.list2cmdline([str(installer), "/S", "/ISOLATED"]) + " /D=" + str(foreign), environment, 3)
    if list(foreign.iterdir()) != [original] or original.read_bytes() != b"Never replace unrelated files.\n":
        raise RuntimeError("Rejected foreign destination was changed")
    # /D must be last and unquoted in NSIS's native command-line grammar.
    command = subprocess.list2cmdline([str(installer), "/S", "/ISOLATED"]) + " /D=" + str(prefix)
    run(command, environment)
    installed_files(prefix, records, payload)
    reject(subprocess.list2cmdline([str(installer), "/S"]) + " /D=" + str(prefix), environment, 3)
    installed_files(prefix, records, payload)
    if production_snapshot() != before:
        raise RuntimeError("Isolated installation changed production registration or preferences")

    smoke = output / "application-smoke.json"
    clean_environment = dict(environment)
    clean_environment["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32") + os.pathsep + os.environ["SystemRoot"]
    for name in ("UICREATOR_MODELGEN", "DOTNET_ROOT", "DOTNET_ROOT_X64", "DOTNET_ROOT_X86", "DOTNET_STARTUP_HOOKS", "DOTNET_ADDITIONAL_DEPS", "DOTNET_SHARED_STORE"):
        clean_environment.pop(name, None)
    run([str(prefix / "CorpusWorkbench.exe"), "--smoke-test", str(smoke)], clean_environment)
    report = json.loads(smoke.read_text(encoding="utf-8-sig"))
    if report.get("status") != "passed" or report.get("pointerBits") != (64 if architecture == "x64" else 32):
        raise RuntimeError("The installed " + architecture + " Workbench application smoke did not pass")
    if document.get("applicationIcon") is not None:
        icon = report.get("icon", {})
        if (any(icon.get(key) != document["applicationIcon"].get(key) for key in ("resource", "sha256"))
                or icon.get("width", 0) <= 0 or icon.get("height", 0) <= 0):
            raise RuntimeError("The installed Workbench did not load its packaged application icon")
    if production_snapshot() != before:
        raise RuntimeError("Workbench smoke changed production settings or registration")

    # Exercise the shipped native helper/data with host tool overrides removed.
    # A UI-only launch must not hide an unusable default radix generator.
    generation = output / "native-generation"
    generation.mkdir()
    blocked = next(term for term in (prefix / "language-models/offensive/en.txt").read_text(encoding="utf-8").splitlines()
                   if term.isascii() and term.isalpha())
    corpus = generation / "corpus.txt"
    corpus.write_text(f"hello {blocked} world.\nhello world.\n", encoding="utf-8")
    model = generation / "model.ngtr"
    counts = generation / "model.json"
    run([str(prefix / "UICreatorModelGen.exe"), "--file", str(corpus), "--no-cache", "--no-wordlist",
         "--format", "radix", "--smoothing", "counts", "--trie-size", "65536", "--workers", "1",
         "--scratch-directory", str(generation / "scratch"), "--trie-output", str(model), "--output", str(counts)], clean_environment)
    data = model.read_bytes()
    if len(data) < 8 or struct.unpack_from("<4sI", data) != (b"NGTR", 4) or len(data) + model.with_suffix(".ngix").stat().st_size > 65536:
        raise RuntimeError("The installed helper did not generate a valid 64 KiB radix model")
    selected = json.loads(counts.read_text(encoding="utf-8"))
    if {tuple(item["tokens"]): item["count"] for item in selected["unigrams"]} != {("hello",): 2, ("world",): 2}:
        raise RuntimeError("The installed native offensive filter did not remove its selected-language term")
    if {tuple(item["tokens"]): item["count"] for item in selected["bigrams"]} != {("hello", "world"): 1}:
        raise RuntimeError("The installed filter joined context across a removed term")

    sentinel = prefix / "user-corpus-must-survive.txt"
    sentinel.write_bytes(b"Preserve user corpus files.\n")
    # An upgrade must not report success if an old required file is locked.
    # _?= runs the old uninstaller synchronously in place, matching parent use.
    with DenyDelete(prefix / "CorpusWorkbench.exe"):
        reject(command, environment, 4)
        reject(subprocess.list2cmdline([str(prefix / "Uninstall.exe"), "/S"]) + " _?=" + str(prefix), environment, 5)
    if not (prefix / "CorpusWorkbench.exe").is_file() or not (prefix / "install-mode.ini").is_file():
        raise RuntimeError("Failed uninstall lost its ownership marker or locked file")
    run(command, environment)
    installed_files(prefix, records, payload)
    if sentinel.read_bytes() != b"Preserve user corpus files.\n":
        raise RuntimeError("Upgrade changed an unknown user file")
    run([str(prefix / "Uninstall.exe"), "/S"], environment)
    owned = [prefix / record["path"] for record in records] + [prefix / "install-manifest.json", prefix / "install-mode.ini", prefix / "Uninstall.exe"]
    deadline = time.monotonic() + 30
    while any(path.exists() for path in owned) and time.monotonic() < deadline:
        time.sleep(0.1)
    if any(path.exists() for path in owned) or sentinel.read_bytes() != b"Preserve user corpus files.\n":
        raise RuntimeError("Uninstall left packaged files or changed unknown user files")
    if production_snapshot() != before:
        raise RuntimeError("Isolated upgrade/uninstall changed production registration or preferences")
    summary = {"status": "passed", "version": document["version"], "runtimeIdentifier": document["runtimeIdentifier"], "installer": installer.name,
               "sha256": digest(installer), "payloadFiles": len(records), "unknownFilesPreserved": True,
               "productionStateUnchanged": True, "applicationSmoke": smoke.name}
    summary["nativeRadixFilteringSmoke"] = True
    summary["silentFailureExitCodes"] = {"isolatedDefault": 2, "foreignDirectory": 3, "modeMismatch": 3,
                                          "lockedUpgrade": 4, "lockedOwnedFile": 5}
    (output / "report.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("Corpus Workbench isolated install/application/upgrade/uninstall passed: " + str(output))


if __name__ == "__main__":
    main()
