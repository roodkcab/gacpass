"""Run from the repository root with python -m unittest discover -s tests -p test_release.py -v."""
import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from Packaging import release

COMMIT = "a" * 40
REPO = "roodkcab/gacpass"
RC = "refs/tags/2.0-rc1"
FINAL = "refs/tags/2.0"
FILES = {
    "GacPass-2.0-windows-x64.exe": b"windows",
    "GacPass-2.0-linux-x86_64.tar.gz": b"linux",
    "GacPass-2.0-macos-arm64.zip": b"mac",
    "GacPass-2.0-licenses.zip": b"licenses",
}
SUMS = "SHA256SUMS.txt"


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.tags = {RC: COMMIT, FINAL: COMMIT}
        self.releases = {}
        self.blobs = {}
        self.events = []
        mock = patch.object(release, "api", self.github)
        mock.start()
        self.addCleanup(mock.stop)

    def github(self, path, method="GET", *, data=None, upload=None, download=False):
        if method != "GET":
            self.events.append((method, path))
        if path.startswith("commits/"):
            return {"sha": self.tags["refs/" + path.removeprefix("commits/")]}
        if path == "releases":
            key = len(self.releases) + 1
            self.releases[key] = dict(data, id=key, assets=[])
            return self.releases[key]
        if download:
            return self.blobs[int(path.split("/")[-1])]
        if path == "releases/tags/2.0-rc1":
            return self.releases[1]
        if method == "DELETE":
            if path.startswith("git/"):
                del self.tags[path[4:]]
            else:
                del self.releases[int(path.split("/")[-1])]
            return
        item = self.releases[int(path.split("/")[1])]
        if upload:
            key = len(self.blobs) + 1
            content = upload.read_bytes()
            self.blobs[key] = content
            item["assets"].append(dict(name=path.split("=")[1], id=key,
                                       digest="sha256:" + hashlib.sha256(content).hexdigest()))
        if method == "PATCH":
            item.update(data)
        return item

    def candidate(self):
        for name, content in FILES.items():
            (self.folder / name).write_bytes(content)
        release.publish(REPO, RC, COMMIT, self.folder)
        self.events.clear()

    def promote(self):
        release.publish(REPO, FINAL, COMMIT, self.folder / "download")

    def test_invalid_ref(self):
        for ref in ("refs/heads/2.0", "refs/tags/v2.0", "refs/tags/2.0-rc2", FINAL + "\n"):
            with self.assertRaisesRegex(ValueError, "unexpected repository or tag"):
                release.publish(REPO, ref, COMMIT, self.folder)
        self.assertEqual(self.events, [])

    def test_fork(self):
        with self.assertRaisesRegex(ValueError, "unexpected repository or tag"):
            release.publish("fork/gacpass", RC, COMMIT, self.folder)

    def test_different_commit(self):
        self.candidate()
        self.tags[RC] = "b" * 40
        with self.assertRaisesRegex(ValueError, "tag 2.0-rc1 does not point at this commit"):
            self.promote()
        self.assertEqual(self.events, [])

    def test_checksum_mismatch(self):
        self.candidate()
        asset = self.releases[1]["assets"][0]
        self.blobs[asset["id"]] = b"modified"
        asset["digest"] = "sha256:" + hashlib.sha256(b"modified").hexdigest()
        with self.assertRaisesRegex(ValueError, "SHA256SUMS mismatch"):
            self.promote()
        self.assertEqual(self.events, [])

    def test_broken_upload_stays_private(self):
        self.candidate()

        def broken(path, *args, **kwargs):
            result = self.github(path, *args, **kwargs)
            if kwargs.get("download") and 2 in self.releases:
                return b"truncated"
            return result

        with patch.object(release, "api", broken), self.assertRaisesRegex(ValueError, "asset digest mismatch"):
            self.promote()
        self.assertTrue(self.releases[2]["draft"])
        self.assertIn(1, self.releases)
        self.assertIn(RC, self.tags)

    def test_promotion(self):
        self.candidate()
        self.assertTrue(self.releases[1]["prerelease"])
        self.assertFalse(self.releases[1]["draft"])
        sums = "".join(f"{hashlib.sha256(FILES[name]).hexdigest()}  {name}\n" for name in (
            "GacPass-2.0-windows-x64.exe", "GacPass-2.0-macos-arm64.zip",
            "GacPass-2.0-linux-x86_64.tar.gz", "GacPass-2.0-licenses.zip"))
        expected = {**FILES, SUMS: sums.encode()}
        self.promote()
        item = self.releases[2]
        self.assertEqual(item["name"], "GacPass 2.0")
        self.assertFalse(item["draft"])
        self.assertFalse(item["prerelease"])
        self.assertEqual({a["name"]: self.blobs[a["id"]] for a in item["assets"]}, expected)
        self.assertEqual(self.events[-3:], [("PATCH", "releases/2"), ("DELETE", "releases/1"),
                                            ("DELETE", "git/refs/tags/2.0-rc1")])


if __name__ == "__main__":
    unittest.main()
