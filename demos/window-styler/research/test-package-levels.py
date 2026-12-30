"""Check UAC policy without launching a program or requesting elevation."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

SOURCE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SOURCE))
from research import package_levels as policy


class PackageLevels(unittest.TestCase):
    def test_manifest_policy(self):
        for filename, expected in (("admin.manifest", "requireAdministrator"),
                                   ("app.manifest", "asInvoker")):
            xml = (SOURCE / filename).read_bytes()
            policy.check_level(xml, expected, filename)
            for old, new in ((expected.encode(), b"highestAvailable"),
                             (b'uiAccess="false"', b'uiAccess="true"'),
                             (b"requestedExecutionLevel", b"other"),
                             (b"asm.v3", b"asm.v1"),
                             (b"asm.v1", b"asm.v2"),
                             (b'</security>', b'<requestedPrivileges><requestedExecutionLevel '
                              b'level="asInvoker" uiAccess="false"/></requestedPrivileges></security>')):
                with self.subTest(program=filename, change=old):
                    self.assertIn(old, xml)
                    with self.assertRaises(ValueError):
                        policy.check_level(xml.replace(old, new), expected, filename)

    def test_launcher_wrappers(self):
        wrapper = (b'<assembly xmlns="urn:schemas-microsoft-com:asm.v1">'
                   b'<trustInfo xmlns="urn:schemas-microsoft-com:asm.v2"><security>'
                   b'<requestedPrivileges xmlns="urn:schemas-microsoft-com:asm.v3">'
                   b'<requestedExecutionLevel level="asInvoker" uiAccess="false"/>'
                   b'</requestedPrivileges></security></trustInfo></assembly>')
        policy.check_level(wrapper, "asInvoker", "launcher")
        with self.assertRaises(ValueError):
            policy.check_level(wrapper, "requireAdministrator", "controller")

    def test_every_language_and_architecture(self):
        admin = (SOURCE / "admin.manifest").read_bytes()
        user = (SOURCE / "app.manifest").read_bytes()
        elevated = {prefix + exe for prefix in ("", "x86/")
                    for exe in ("WindowStyler.exe", "WindowInjector.exe")}
        other = {"WindowStyleHost.exe", "x86/WindowStyleHost.exe", "WindowChangerUI.exe",
                 "host/QtHost.exe", "TitleLaunch.exe", "SystemTitleLaunch.exe"}
        files = {name: name for name in elevated | other}
        with patch.object(policy, "process_manifests") as manifests:
            manifests.side_effect = lambda name: [(0, admin if name in elevated else user)]
            levels = policy.verify_levels(files, files)
            self.assertEqual({key for key in levels if levels[key] == "requireAdministrator"}, elevated)
            self.assertEqual({key for key in levels if levels[key] == "asInvoker"}, other)
            manifests.side_effect = None
            manifests.return_value = [(1033, admin), (2052, user)]
            with self.assertRaisesRegex(ValueError, "2052"):
                policy.verify_levels(files, ["x86/WindowStyler.exe"])


if __name__ == "__main__":
    unittest.main()
