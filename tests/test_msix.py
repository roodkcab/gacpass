"""Run from the repository root with python -m unittest discover -s tests -p test_msix.py -v."""
import hashlib
import re
import struct
from pathlib import Path
import unittest
import xml.etree.ElementTree as ET

ASSETS = Path("Packaging/msix/Assets")
SIZES = {
    "StoreLogo.png": (50, 50),
    "StoreLogo.scale-200.png": (100, 100),
    "Square44x44Logo.png": (44, 44),
    "Square44x44Logo.scale-200.png": (88, 88),
    "Square44x44Logo.targetsize-48.png": (48, 48),
    "Square44x44Logo.targetsize-48_altform-unplated.png": (48, 48),
    "Square150x150Logo.png": (150, 150),
    "Square150x150Logo.scale-200.png": (300, 300),
    "Wide310x150Logo.png": (310, 150),
}
SCHEMA = "http://schemas.microsoft.com/appx/manifest/"
NS = {
    "": SCHEMA + "foundation/windows10",
    "uap": SCHEMA + "uap/windows10",
    "uap5": SCHEMA + "uap/windows10/5",
    "desktop6": SCHEMA + "desktop/windows10/6",
    "rescap": SCHEMA + "foundation/windows10/restrictedcapabilities",
}


def read(path):
    return Path(path).read_text(encoding="utf-8")


class ManifestTests(unittest.TestCase):
    def setUp(self):
        self.root = ET.parse("Packaging/msix/AppxManifest.xml.in").getroot()

    def attributes(self, path):
        return [item.attrib for item in self.root.findall(path, NS)]

    def texts(self, path):
        return [item.text for item in self.root.findall(path, NS)]

    def test_namespaces(self):
        declared = dict(item for _, item in ET.iterparse("Packaging/msix/AppxManifest.xml.in", ["start-ns"]))
        self.assertEqual(declared, NS)
        self.assertEqual(self.root.tag, f"{{{NS['']}}}Package")
        self.assertEqual(self.root.get("IgnorableNamespaces").split(), ["uap", "uap5", "desktop6", "rescap"])

    def test_identity(self):
        self.assertEqual(self.attributes("Identity"), [{
            "Name": "24933ColossalFruit.GacPass", "Publisher": "CN=CC3CF2A6-5B66-43EE-82F2-592E9E18089B",
            "Version": "@MSIX_VERSION@", "ProcessorArchitecture": "x64"}])
        self.assertEqual(self.texts("Properties/DisplayName"), ["GacPass"])
        self.assertEqual(self.texts("Properties/PublisherDisplayName"), ["roodkcab"])
        self.assertEqual(self.attributes("Dependencies/TargetDeviceFamily"), [{
            "Name": "Windows.Desktop", "MinVersion": "10.0.18362.0", "MaxVersionTested": "10.0.26100.0"}])

    def test_unvirtualized(self):
        self.assertEqual(self.texts("Properties/desktop6:FileSystemWriteVirtualization"), ["disabled"])
        self.assertEqual(self.texts("Properties/desktop6:RegistryWriteVirtualization"), ["disabled"])
        self.assertEqual([(item.tag, item.attrib) for item in self.root.find("Capabilities", NS)], [
            (f"{{{NS['rescap']}}}Capability", {"Name": "runFullTrust"}),
            (f"{{{NS['rescap']}}}Capability", {"Name": "unvirtualizedResources"})])

    def test_languages(self):
        self.assertEqual([item["Language"] for item in self.attributes("Resources/Resource")],
                         ["en-US", "zh-Hans", "ja", "fr", "de", "es", "ar"])

    def test_application(self):
        self.assertEqual(self.attributes("Applications/Application"), [{
            "Id": "GacPass", "Executable": "GacPass.exe", "EntryPoint": "Windows.FullTrustApplication"}])
        extensions = "Applications/Application/Extensions/uap5:Extension"
        self.assertEqual(self.attributes(extensions), [{"Category": "windows.appExecutionAlias"}])
        # uap5:AppExecutionAlias only accepts uap5:ExecutionAlias. desktop:ExecutionAlias belongs to uap3.
        self.assertEqual(self.attributes(extensions + "/uap5:AppExecutionAlias/uap5:ExecutionAlias"),
                         [{"Alias": "gacpass.exe"}])

    def test_assets(self):
        visual = "Applications/Application/uap:VisualElements"
        self.assertEqual(self.texts("Properties/Logo"), [r"Assets\StoreLogo.png"])
        self.assertEqual(self.attributes(visual), [{
            "DisplayName": "GacPass", "Description": "GacPass", "BackgroundColor": "transparent",
            "Square150x150Logo": r"Assets\Square150x150Logo.png", "Square44x44Logo": r"Assets\Square44x44Logo.png"}])
        self.assertEqual(self.attributes(visual + "/uap:DefaultTile"),
                         [{"Wide310x150Logo": r"Assets\Wide310x150Logo.png"}])
        actual = {}
        for path in ASSETS.iterdir():
            header = path.read_bytes()[:26]
            self.assertEqual(header[:16], b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR", path.name)
            *size, depth, color = struct.unpack(">IIBB", header[16:])
            self.assertEqual((depth, color), (8, 6), f"{path.name} must be 8-bit RGBA")
            actual[path.name] = tuple(size)
        self.assertEqual(actual, SIZES)


class PackagingTests(unittest.TestCase):
    def test_version(self):
        script = read("Packaging/ci/msix.ps1")
        pattern = re.search(r"-notmatch '(project.+)'\)", script)[1]
        for text, expected in (("project(GacPass VERSION 2.2.0 LANGUAGES C CXX)", ("2.2", "0")),
                               ("project(GacPass VERSION 10.3.14 LANGUAGES C CXX)", ("10.3", "14"))):
            self.assertEqual(re.search(pattern, text).groups(), expected)
        self.assertIn('$short = $Matches[1]\n$version = "$short.$($Matches[2]).0"\n', script)
        self.assertIn(".Replace('@MSIX_VERSION@', $version)", script)
        short, patch = re.search(pattern, read("CMakeLists.txt")).groups()
        rendered = read("Packaging/msix/AppxManifest.xml.in").replace("@MSIX_VERSION@", f"{short}.{patch}.0")
        self.assertRegex(ET.fromstring(rendered.encode()).find("Identity", NS).get("Version"),
                         r"^[1-9]\d*\.\d+\.\d+\.0$")

    def test_script(self):
        script = read("Packaging/ci/msix.ps1")
        for line in (
            'Copy-Item "$root\\Packaging\\msix\\Assets" $stage -Recurse',
            'Copy-Item -LiteralPath $Exe "$stage\\GacPass.exe"',
            'Copy-Item "$root\\LICENSE.md", "$root\\ThirdParty\\licenses\\*" "$stage\\licenses"',
            '$package = "$((Resolve-Path $OutDir).Path)\\GacPass-$short-windows-x64.msix"',
            'if ($SelfTest) { Test-Package $package $manifest $work "$sdk\\signtool.exe" }',
            "$ErrorActionPreference = 'Stop'",
        ):
            self.assertRegex(script, rf"(?m)^ *{re.escape(line)}$")
        # Only the temporary copy is signed.
        self.assertEqual(re.findall(r"'sign',.*", script),
                         ["'sign', '/fd', 'SHA256', '/sha1', $cert.Thumbprint, $signed)"])
        self.assertNotIn("SilentlyContinue", script)

    def test_workflow(self):
        workflow = read(".github/workflows/msix.yml")
        uses = re.findall(r"uses:\s*(\S+)", workflow)
        self.assertEqual([item.split("@")[0] for item in uses], ["actions/checkout", "actions/upload-artifact"])
        for item in uses:
            self.assertRegex(item, r"@[0-9a-f]{40}$")
            self.assertIn(item, read(".github/workflows/release.yml"))
        self.assertIn("\non:\n  workflow_dispatch:\n  pull_request:\n    branches: [master]\n"
                      "  push:\n    branches: ['release/*']\n\npermissions:\n  contents: read\n\njobs:\n", workflow)
        self.assertEqual(workflow.count("permissions:"), 1)
        self.assertIn("runs-on: windows-2025-vs2026\n", workflow)
        self.assertEqual(re.findall(r"run: (.+)", workflow), [
            "python -X utf8 Packaging/ci/run.py",
            "./Packaging/ci/msix.ps1 -Exe out/windows/Release/GacPass.exe -OutDir dist -SelfTest"])
        self.assertIn("name: GacPass-MSIX\n          path: dist/GacPass-*-windows-x64.msix\n"
                      "          if-no-files-found: error\n", workflow)

    def test_release_workflow_unchanged(self):
        # Update the hash together with any deliberate change to the release workflow.
        self.assertEqual(hashlib.sha256(read(".github/workflows/release.yml").encode()).hexdigest(),
                         "abb1fbea77fc3a9db556bfbfbfedabced9609ed661b79826f84add0b6d727770")


class PrivacyTests(unittest.TestCase):
    def test_links(self):
        for page, navigation, readme, link in (
            ("docs/privacy.md", "[← 返回首页](../README.md) · [English](privacy.en.md)",
             "README.md", "[隐私政策](docs/privacy.md)"),
            ("docs/privacy.en.md", "[← Back to the README](../README.en.md) · [中文](privacy.md)",
             "README.en.md", "[Privacy policy](docs/privacy.en.md)"),
        ):
            self.assertEqual(read(page).splitlines()[2], navigation)
            self.assertEqual(read(readme).count(link), 1)
            self.assertIn("https://github.com/roodkcab/gacpass", read(page))
