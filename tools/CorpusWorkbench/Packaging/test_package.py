from pathlib import Path
import importlib.util
import json
import struct
import tempfile
import unittest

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
        data = bytearray(128)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 0x3c, 64)
        data[64:68] = b"PE\0\0"
        struct.pack_into("<H", data, 68, 0x8664)
        path = self.root / "native.exe"
        path.write_bytes(data)
        PACKAGE.pe_x64(path)
        for value in (b"not executable", data[:65], bytes(data[:68]) + b"L\x01" + bytes(data[70:])):
            path.write_bytes(value)
            with self.assertRaises(ValueError):
                PACKAGE.pe_x64(path)

    def test_private_java_setting_and_framework_dependent_publish_are_rejected(self):
        required = [f"{name}.dll" for name in PACKAGE.ASSEMBLIES] + list(PACKAGE.CRT) + [
            "CorpusWorkbench.exe", "coreclr.dll", "hostfxr.dll", "hostpolicy.dll", "System.Windows.Forms.dll",
            "UICreatorModelGen.exe", "common-misspellings.jsonl", "PinyinData.LICENSE.txt",
            "OpenNlp/SentenceWorker.java", "Keyboards/en-US-qwerty.json"]
        for name in required:
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        private = self.root / "OpenNlp/java-home.txt"
        private.write_text("C:/private-developer-jdk", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "java-home"):
            PACKAGE.validate_payload(self.root)
        private.unlink()
        (self.root / "CorpusWorkbench.runtimeconfig.json").write_text(json.dumps({
            "runtimeOptions": {"framework": {"name": "Microsoft.WindowsDesktop.App", "version": "8.0.34"}}
        }), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "self-contained"):
            PACKAGE.validate_payload(self.root)


if __name__ == "__main__":
    unittest.main(verbosity=2)
