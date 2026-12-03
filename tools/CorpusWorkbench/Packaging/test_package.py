from pathlib import Path
import importlib.util
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest import mock

SPEC = importlib.util.spec_from_file_location("workbench_package", Path(__file__).with_name("build_installer.py"))
PACKAGE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PACKAGE)


class WorkbenchPackagingTests(unittest.TestCase):
    def setUp(self):
        base = PACKAGE.ROOT / "build" / "workbench-packaging-tests"
        base.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=base)
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def payload(self, architecture):
        payload = self.root / architecture
        native = ("CorpusWorkbench.exe", "KeyboardSimulator.exe", "UICreatorModelGen.exe", "coreclr.dll",
                  "clrjit.dll", "hostfxr.dll", "hostpolicy.dll", *PACKAGE.CRT_BY_ARCH[architecture])
        names = [f"{name}.dll" for name in PACKAGE.ASSEMBLIES] + list(native) + [
            "System.Windows.Forms.dll", "common-misspellings.jsonl", "PinyinData.LICENSE.txt",
            "OpenNlp/SentenceWorker.java", "Keyboards/en-US-qwerty.json",
            *["wordlists/" + name for name in PACKAGE.PORTUGUESE_ASSETS]]
        for name in names:
            path = payload / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(self.image(architecture) if name in native else b"fixture")
        (payload / "CorpusWorkbench.runtimeconfig.json").write_text(json.dumps({
            "runtimeOptions": {"includedFrameworks": [{"name": "Microsoft.WindowsDesktop.App", "version": "8.0.34"}]}
        }), encoding="utf-8")
        offensive = payload / "language-models/offensive"
        offensive.mkdir(parents=True)
        (offensive / "en.txt").write_bytes(b"fixture\n")
        (offensive / "manifest.json").write_text(json.dumps({"languages": [
            {"file": "en.txt", "sha256": PACKAGE.digest(offensive / "en.txt")}
        ]}), encoding="utf-8")
        return payload

    @staticmethod
    def image(architecture):
        data = bytearray(128)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 0x3c, 64)
        data[64:68] = b"PE\0\0"
        struct.pack_into("<H", data, 68, 0x8664 if architecture == "x64" else 0x14c)
        return data

    def test_inventory_and_uninstall_only_name_owned_files(self):
        payload = self.root / "payload"
        (payload / "data" / "nested").mkdir(parents=True)
        (payload / "application.exe").write_bytes(b"example")
        (payload / "data" / "nested" / "file $ literal.txt").write_text("payload", encoding="utf-8")
        records = PACKAGE.inventory(payload)
        (payload / "install-manifest.json").write_text("{}", encoding="utf-8")
        target = self.root / "Files.nsh"
        PACKAGE.write_file_macros(payload, records, target)
        text = target.read_text(encoding="utf-8")
        self.assertEqual(len(records), 2)
        self.assertIn('File "/oname=application.exe"', text)
        self.assertIn('Delete "$INSTDIR\\application.exe"', text)
        self.assertIn('IfFileExists "$INSTDIR\\application.exe" 0 +3\n    SetErrorLevel 5\n    Abort', text)
        self.assertIn('Delete "$INSTDIR\\data\\nested\\file $$ literal.txt"', text)
        self.assertIn('Delete "$INSTDIR\\install-manifest.json"', text)
        self.assertLess(text.index('RMDir "$INSTDIR\\data\\nested"'), text.index('RMDir "$INSTDIR\\data"'))
        self.assertNotIn("RMDir /r", text)
        self.assertNotIn("user-corpus.txt", text)
        self.assertNotIn('Delete "$INSTDIR\\*', text)

    def test_nsis_literals_are_escaped_without_shell_interpolation(self):
        self.assertEqual(PACKAGE.nsi_quote('a $ b " c'), '"a $$ b $' + '\\' + '" c"')
        for name in ("../outside", "/absolute", "C:/drive", "bad\\path", "file\nname"):
            with self.subTest(name=name):
                with self.assertRaises(ValueError):
                    PACKAGE.safe_name(name)

    def test_native_architecture_check_rejects_wrong_or_truncated_inputs(self):
        path = self.root / "native.exe"
        for architecture in ("x64", "x86"):
            data = self.image(architecture)
            path.write_bytes(data)
            PACKAGE.pe_native(path, architecture)
            other = "x86" if architecture == "x64" else "x64"
            for value in (b"not executable", data[:65], self.image(other)):
                path.write_bytes(value)
                with self.subTest(architecture=architecture), self.assertRaises(ValueError):
                    PACKAGE.pe_native(path, architecture)
        with self.assertRaises(ValueError):
            PACKAGE.pe_native(path, "arm64")

    def test_icon_requires_complete_valid_windows_size_frames(self):
        PACKAGE.validate_icon(PACKAGE.ICON_FILE)
        original = PACKAGE.ICON_FILE.read_bytes()
        path = self.root / "icon.ico"
        for invalid in (b"not an icon", original[:8], original[:-1]):
            path.write_bytes(invalid)
            with self.subTest(bytes=len(invalid)), self.assertRaises(ValueError):
                PACKAGE.validate_icon(path)
        invalid = bytearray(original)
        invalid[6] = 15
        path.write_bytes(invalid)
        with self.assertRaises(ValueError):
            PACKAGE.validate_icon(path)

    def test_complete_payloads_require_matching_native_runtime_and_helper(self):
        for architecture in ("x64", "x86"):
            payload = self.payload(architecture)
            PACKAGE.validate_payload(payload, architecture)
            for name in ("KeyboardSimulator.exe", "UICreatorModelGen.exe", "coreclr.dll", "clrjit.dll", "hostfxr.dll", *PACKAGE.CRT_BY_ARCH[architecture]):
                original = (payload / name).read_bytes()
                (payload / name).write_bytes(self.image("x86" if architecture == "x64" else "x64"))
                with self.subTest(architecture=architecture, name=name), self.assertRaisesRegex(ValueError, "Expected native"):
                    PACKAGE.validate_payload(payload, architecture)
                (payload / name).write_bytes(original)
            self.assertEqual((payload / "vcruntime140_1.dll").exists(), architecture == "x64")

    def test_private_java_setting_and_framework_dependent_publish_are_rejected(self):
        payload = self.payload("x86")
        private = payload / "OpenNlp/java-home.txt"
        private.write_text("C:/private-developer-jdk", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "java-home"):
            PACKAGE.validate_payload(payload, "x86")
        private.unlink()
        (payload / "CorpusWorkbench.runtimeconfig.json").write_text(json.dumps({
            "runtimeOptions": {"framework": {"name": "Microsoft.WindowsDesktop.App", "version": "8.0.34"}}
        }), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "self-contained"):
            PACKAGE.validate_payload(payload, "x86")

    def test_portuguese_payload_requires_vocabulary_and_all_redistribution_notices(self):
        payload = self.payload("x64")
        for name in PACKAGE.PORTUGUESE_ASSETS:
            path = payload / "wordlists" / name
            original = path.read_bytes()
            path.unlink()
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "Incomplete Corpus Workbench payload"):
                PACKAGE.validate_payload(payload)
            path.write_bytes(original)

    def test_helper_must_advertise_portuguese_and_offensive_filtering(self):
        PACKAGE.validate_helper_capabilities({"offensiveFiltering": True, "languages": ["en", "pt"]})
        for capabilities in ({"offensiveFiltering": True}, {"offensiveFiltering": True, "languages": ["en"]},
                             {"offensiveFiltering": True, "languages": "pt"}, {"languages": ["pt"]}):
            with self.subTest(capabilities=capabilities), self.assertRaises(ValueError):
                PACKAGE.validate_helper_capabilities(capabilities)

    def test_windows_file_versions_accept_three_or_four_release_components(self):
        self.assertEqual(PACKAGE.numeric_file_version("1.0.0"), "1.0.0.0")
        self.assertEqual(PACKAGE.numeric_file_version("0.9.6.3"), "0.9.6.3")
        for release in ("1.0", "1.0.0.0.0", "1.0.0-beta", "1.-1.0", "1.0.65536", "1.0.0.65536", "v1.0.0"):
            with self.subTest(release=release), self.assertRaises(ValueError):
                PACKAGE.numeric_file_version(release)

    def test_architecture_drives_publish_nsis_filename_and_producer_manifest(self):
        for architecture in ("x64", "x86"):
            version = "1.0.0" if architecture == "x64" else "0.9.6.2"
            file_version = "1.0.0.0" if architecture == "x64" else version
            payload = self.payload(architecture)
            native = self.root / (architecture + "-native")
            native.mkdir()
            for name in ("UICreatorModelGen.exe", *PACKAGE.CRT_BY_ARCH[architecture]):
                (native / name).write_bytes(self.image(architecture))
            nsis = self.root / "makensis.exe"
            nsis.touch()
            build = self.root / (architecture + "-build")
            calls = []
            def run(command, **kwargs):
                calls.append(command)
                if command[0] == str(nsis):
                    output = next(item.removeprefix("/DOUTPUT_FILE=") for item in command if item.startswith("/DOUTPUT_FILE="))
                    Path(output).write_bytes(self.image("x86"))
                return mock.Mock(stdout='{"offensiveFiltering":true,"languages":["en","pt"]}')
            with mock.patch.object(PACKAGE.subprocess, "run", side_effect=run), mock.patch.object(PACKAGE, "copy_tree"), \
                    mock.patch.object(PACKAGE, "add_notices"), mock.patch.object(PACKAGE, "source_state", return_value={"sourceRevision": "a" * 40, "sourceDirty": False}), \
                    mock.patch("builtins.print"):
                PACKAGE.main(["--version", version, "--architecture", architecture, "--native-runtime", str(native),
                              "--nsis", str(nsis), "--build-root", str(build), "--publish-directory", str(payload)])
            publish = next(command for command in calls if command[0] == "dotnet")
            self.assertEqual(publish[publish.index("-r") + 1], "win-" + architecture)
            self.assertIn("-p:Version=" + version, publish)
            self.assertIn("-p:FileVersion=" + file_version, publish)
            self.assertIn("-p:AssemblyVersion=" + file_version, publish)
            self.assertIn("/DTARGET_ARCH=" + architecture, next(command for command in calls if command[0] == str(nsis)))
            self.assertIn("/DFILE_VERSION=" + file_version, next(command for command in calls if command[0] == str(nsis)))
            result = json.loads((build / "package-result.json").read_text())
            self.assertEqual(result["file"], f"CorpusWorkbench-{version}-windows-{architecture}-setup.exe")
            self.assertEqual(result["version"], version)
            self.assertEqual(result["fileVersion"], file_version)
            self.assertEqual(result["runtimeIdentifier"], "win-" + architecture)
            self.assertEqual(result["sha256"], PACKAGE.digest(Path(result["installer"])))
            installed = json.loads((Path(result["payload"]) / "install-manifest.json").read_text())
            self.assertEqual(installed["runtimeIdentifier"], "win-" + architecture)
            self.assertEqual(installed["version"], version)
            self.assertEqual(installed["fileVersion"], file_version)
            self.assertEqual(installed["applicationIcon"], {
                "resource": "CorpusWorkbench.AppIcon.ico", "sha256": PACKAGE.digest(PACKAGE.ICON_FILE)})
            self.assertEqual(result["applicationIcon"], installed["applicationIcon"])

    @unittest.skipUnless(os.environ.get("ADVKBD_TEST_NSIS") or shutil.which("makensis"), "NSIS is required for native setup compilation")
    def test_real_nsis_compiler_builds_both_architectures_with_matching_os_guards(self):
        compiler = os.environ.get("ADVKBD_TEST_NSIS") or shutil.which("makensis")
        for architecture in ("x64", "x86"):
            version = "1.0.0" if architecture == "x64" else "0.9.6.2"
            file_version = "1.0.0.0" if architecture == "x64" else version
            payload = self.payload(architecture)
            (payload / "LICENSE.txt").write_text("Test fixture license", encoding="utf-8")
            records = PACKAGE.inventory(payload)
            (payload / "install-manifest.json").write_text("{}")
            include = self.root / (architecture + ".nsh")
            PACKAGE.write_file_macros(payload, records, include)
            command = [compiler, "/V2", "/DRELEASE_VERSION=" + version, "/DFILE_VERSION=" + file_version, "/DTARGET_ARCH=" + architecture,
                       "/DPAYLOAD_ROOT=" + str(payload), "/DFILES_INCLUDE=" + str(include),
                       "/DOUTPUT_FILE=" + str(self.root / (architecture + ".exe")), str(PACKAGE.HERE / "Installer.nsi")]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            PACKAGE.pe_native(self.root / (architecture + ".exe"), "x86")
            processed = subprocess.run(command[:1] + ["/PPO"] + command[1:], check=True, capture_output=True, text=True).stdout
            self.assertEqual("Corpus Workbench requires 64-bit Windows." in processed, architecture == "x64")
            self.assertIn("SetRegView " + ("64" if architecture == "x64" else "32"), processed)
            self.assertIn('"RuntimeIdentifier" "win-' + architecture + '"', processed)
            self.assertIn('VIProductVersion "' + file_version + '"', processed)
            self.assertIn('VIAddVersionKey "ProductVersion" "' + version + '"', processed)


if __name__ == "__main__":
    unittest.main(verbosity=2)
