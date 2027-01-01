"""Run from the repository root with python -m unittest discover -s tests -p test_release.py -v."""
from contextlib import redirect_stdout
import hashlib
import io
import json
import re
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
import zipfile
from unittest.mock import patch

from Packaging import release

COMMIT = "a" * 40
REPO = "roodkcab/gacpass"
VERSION = re.search(r"VERSION (\d+\.\d+)\.", Path("CMakeLists.txt").read_text(encoding="utf-8"))[1]
FINAL = "refs/tags/" + VERSION
RC = FINAL + "-rc1"
FILES = {
    f"GacPass-{VERSION}-windows-x64.exe": b"windows",
    f"GacPass-{VERSION}-linux-x86_64.tar.gz": b"linux",
    f"GacPass-{VERSION}-macos-arm64.zip": b"mac",
    f"GacPass-{VERSION}-licenses.zip": b"licenses",
}
SUMS = "SHA256SUMS.txt"


class AnnotationTests(unittest.TestCase):
    def test_publish_timeout(self):
        output = io.StringIO()
        timeout = subprocess.TimeoutExpired("publish", 840, output=b"private diagnostic")
        with patch("sys.argv", ["run.py", "publish"]), patch("subprocess.run", side_effect=timeout), \
                redirect_stdout(output), self.assertRaises(SystemExit) as error:
            runpy.run_path("Packaging/ci/run.py", run_name="__main__")
        self.assertEqual(error.exception.code, 1)
        self.assertEqual(output.getvalue(), "Publish\n::error title=Publish::Publish timed out. "
                         "Check the draft and release state before retrying.\n")

    def test_api_error(self):
        failure = subprocess.CompletedProcess("gh", 1, stdout=b"private body", stderr=b"private diagnostic")
        with patch("subprocess.run", return_value=failure), self.assertRaises(ValueError) as error:
            release.api("actions/workflows/release.yml")
        self.assertEqual(str(error.exception), "GET actions/workflows/release.yml failed (gh exit 1). "
                         "Check permissions, tags and release state before retrying.")


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.tags = {RC: COMMIT, FINAL: COMMIT}
        self.releases = {}
        self.blobs = {}
        self.events = []
        self.runs = [dict(id=10, workflow_id=7, path=".github/workflows/release.yml", run_number=1,
                          repository=dict(full_name=REPO, id=8), head_repository=dict(full_name=REPO, id=8),
                          event="push", head_branch="release/next", head_sha=COMMIT,
                          status="completed", conclusion="success")]
        self.archives = {}
        self.artifacts = []
        self.archive("Windows", ["windows-x64.exe"])
        self.archive("macOS", ["macos-arm64.zip"])
        self.archive("Linux", ["linux-x86_64.tar.gz", "licenses.zip"])
        mock = patch.object(release, "api", self.github)
        mock.start()
        self.addCleanup(mock.stop)

    def archive(self, platform, suffixes):
        key = len(self.artifacts) + 1
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as archive:
            for suffix in suffixes:
                name = f"GacPass-{VERSION}-{suffix}"
                archive.writestr(name, FILES.get(name, b"extra"))
        self.archives[key] = buffer.getvalue()
        self.artifacts.append(dict(id=key, name="GacPass-" + platform, expired=False,
                                   workflow_run=dict(id=10, repository_id=8, head_repository_id=8,
                                                     head_sha=COMMIT, head_branch="release/next"),
                                   digest="sha256:" + hashlib.sha256(buffer.getvalue()).hexdigest()))

    def github(self, path, method="GET", *, data=None, upload=None, download=False):
        if method != "GET":
            self.events.append((method, path))
        if path == "actions/workflows/release.yml":
            return {"id": 7}
        if path == f"actions/workflows/7/runs?head_sha={COMMIT}&event=push&per_page=100&page=1":
            return {"workflow_runs": self.runs}
        if path == "actions/runs/10/artifacts":
            return {"total_count": len(self.artifacts), "artifacts": self.artifacts}
        if path.startswith("actions/artifacts/") and download:
            return self.archives[int(path.split("/")[2])]
        if path == "releases?per_page=100&page=1":
            return list(self.releases.values())
        if path.startswith("commits/"):
            return {"sha": self.tags["refs/" + path.removeprefix("commits/")]}
        if path == "releases":
            key = len(self.releases) + 1
            self.releases[key] = dict(data, id=key, assets=[])
            return self.releases[key]
        if download:
            return self.blobs[int(path.split("/")[-1])]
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

    def candidate(self, ref=RC):
        self.tags[ref] = COMMIT
        release.publish(REPO, ref, COMMIT, self.folder / ref.split("/")[-1])
        self.events.clear()

    def promote(self):
        release.publish(REPO, FINAL, COMMIT, self.folder / "download")

    def test_workflow(self):
        workflow = Path(".github/workflows/release.yml").read_text(encoding="utf-8")
        self.assertEqual(workflow.split("on:\n", 1)[1].split("\npermissions:")[0], """  push:
    branches: ['release/*']
    tags: ['[0-9]+.[0-9]+', '[0-9]+.[0-9]+-rc[1-9]', '[0-9]+.[0-9]+-rc[1-9][0-9]+']
""")
        build, publish = workflow.split("  publish:")
        self.assertIn("permissions:\n  contents: read\n", build)
        self.assertIn("if: github.repository == 'roodkcab/gacpass' && !github.event.deleted && github.ref_type == 'branch'\n", build)
        self.assertIn("github.repository == 'roodkcab/gacpass' && github.ref_type == 'tag' &&", publish)
        self.assertIn("github.actor == github.repository_owner && github.triggering_actor == github.repository_owner &&", publish)
        self.assertIn("!github.event.deleted && !github.event.forced\n", publish)
        self.assertIn("permissions:\n      contents: write\n      actions: read\n", publish)
        self.assertNotIn("needs: build", publish)
        self.assertEqual(re.findall(r"run: (.*)", publish), ["python3 Packaging/ci/run.py publish"])
        for action in re.findall(r"uses: (\S+)", workflow):
            self.assertRegex(action, r"^actions/(checkout|upload-artifact)@[a-f0-9]{40}$")

    def test_version(self):
        manifest = Path("Chrome/manifest.json").read_text(encoding="utf-8")
        self.assertEqual(json.loads(re.sub(r"(?m)^\s*//.*$", "", manifest))["version"], VERSION)

    def test_invalid_ref(self):
        for ref in ("refs/heads/" + VERSION, "refs/tags/v" + VERSION, FINAL + ".0", FINAL + "-rc0",
                    FINAL + "-rc01", FINAL + "-rc", FINAL + "\n", RC + "\n", RC + "x", VERSION):
            with self.assertRaisesRegex(ValueError, "unexpected repository or tag"):
                release.publish(REPO, ref, COMMIT, self.folder)
        self.assertEqual(self.events, [])

    def test_fork(self):
        with self.assertRaisesRegex(ValueError, "unexpected repository or tag"):
            release.publish("fork/gacpass", RC, COMMIT, self.folder)

    def test_wrong_version(self):
        wrong = "2.2" if VERSION == "2.1" else "2.1"
        for suffix in ("", "-rc1"):
            with self.assertRaisesRegex(ValueError, "tag version mismatch"):
                release.publish(REPO, "refs/tags/" + wrong + suffix, COMMIT, self.folder)
        self.assertEqual(self.events, [])

    def reject_build(self, message):
        with self.assertRaisesRegex(ValueError, message):
            self.candidate()
        self.assertEqual(self.events, [])

    def test_no_build(self):
        self.runs.clear()
        self.reject_build("no matching release build")

    def test_failed_build(self):
        self.runs[0]["conclusion"] = "failure"
        self.reject_build("build failed")

    def test_running_build(self):
        self.runs[0].update(status="in_progress", conclusion=None)
        self.reject_build("build still running")

    def test_wrong_source(self):
        original = self.runs[0]
        changes = (dict(event="pull_request"), dict(workflow_id=9), dict(path=".github/workflows/other.yml"),
                   dict(head_sha="b" * 40), dict(head_branch="master"), dict(head_branch="release/next/sub"),
                   dict(repository=dict(full_name="fork/gacpass")), dict(head_repository=dict(full_name="fork/gacpass")))
        for index, change in enumerate(changes):
            with self.subTest(change=change):
                self.runs = [dict(original, **change)]
                with self.assertRaisesRegex(ValueError, "no matching release build"):
                    release.publish(REPO, RC, COMMIT, self.folder / str(index))
                self.assertEqual(self.events, [])

    def test_latest_success(self):
        run = self.runs[0]
        run["run_number"] = 2
        self.runs = [dict(run, id=9, run_number=1), run, dict(run, id=11, run_number=3, conclusion="failure")]
        self.candidate()
        self.assertFalse(self.releases[1]["draft"])

    def test_expired(self):
        self.artifacts[0]["expired"] = True
        self.reject_build("artifact expired")

    def test_missing_platform(self):
        self.artifacts.pop()
        self.reject_build("missing or extra build artifacts")

    def test_extra_artifact(self):
        self.archive("extra", ["extra"])
        self.reject_build("missing or extra build artifacts")

    def test_extra_file(self):
        self.artifacts.pop()
        self.archive("Linux", ["linux-x86_64.tar.gz", "licenses.zip", "unexpected"])
        self.reject_build("unexpected archive files")

    def test_wrong_artifact_source(self):
        source = self.artifacts[0]["workflow_run"]
        for key, value in (("id", 11), ("head_sha", "b" * 40), ("head_branch", "master"),
                           ("repository_id", 9), ("head_repository_id", 9)):
            with self.subTest(key=key):
                self.artifacts[0]["workflow_run"] = dict(source, **{key: value})
                with self.assertRaisesRegex(ValueError, "artifact source mismatch"):
                    release.publish(REPO, RC, COMMIT, self.folder / key)
                self.assertEqual(self.events, [])

    def test_bad_archive_digest(self):
        self.archives[1] += b"changed"
        self.reject_build("asset digest mismatch")

    def test_two_candidates(self):
        self.candidate()
        self.releases[1]["target_commitish"] = self.tags[RC] = "b" * 40
        self.candidate(FINAL + "-rc2")
        self.releases[1]["assets"] = []
        self.releases[3] = dict(self.releases[1], id=3, tag_name=VERSION + "0-rc1")
        self.releases[4] = dict(self.releases[1], id=4, tag_name=VERSION + "-rc3", draft=True)
        self.promote()
        self.assertFalse(self.releases[5]["draft"])
        self.assertEqual(set(self.releases), {3, 4, 5})
        self.assertEqual(self.tags, {FINAL: COMMIT})
        self.assertEqual(self.events[-5:], [("PATCH", "releases/5"), ("DELETE", "releases/1"),
                                            ("DELETE", "git/" + RC), ("DELETE", "releases/2"),
                                            ("DELETE", "git/" + FINAL + "-rc2")])

    def test_newer_candidate_on_other_commit(self):
        self.candidate()
        self.candidate(FINAL + "-rc10")
        self.releases[2]["target_commitish"] = self.tags[FINAL + "-rc10"] = "b" * 40
        self.promote()
        self.assertEqual(set(self.releases), {3})
        self.assertEqual(self.tags, {FINAL: COMMIT})

    def test_no_matching_candidate(self):
        self.candidate()
        self.releases[1]["target_commitish"] = "b" * 40
        with self.assertRaisesRegex(ValueError, "no published candidate"):
            self.promote()
        self.assertEqual(self.events, [])

    def test_different_commit(self):
        self.candidate()
        self.tags[RC] = "b" * 40
        with self.assertRaisesRegex(ValueError, f"tag {re.escape(VERSION)}-rc1 does not point at this commit"):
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

    def test_tag_moves_during_upload(self):
        self.candidate()

        def move_tag(path, *args, **kwargs):
            if kwargs.get("upload"):
                self.tags[RC] = "b" * 40
            return self.github(path, *args, **kwargs)

        with patch.object(release, "api", move_tag), self.assertRaisesRegex(ValueError, "does not point"):
            self.promote()
        self.assertTrue(self.releases[2]["draft"])
        self.assertIn(1, self.releases)

    def test_draft_changes_during_upload(self):
        def change_draft(path, *args, **kwargs):
            if kwargs.get("upload"):
                self.releases[1]["tag_name"] = "other"
            return self.github(path, *args, **kwargs)

        with patch.object(release, "api", change_draft), self.assertRaisesRegex(ValueError, "draft changed"):
            self.candidate()
        self.assertTrue(self.releases[1]["draft"])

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
            f"GacPass-{VERSION}-windows-x64.exe", f"GacPass-{VERSION}-macos-arm64.zip",
            f"GacPass-{VERSION}-linux-x86_64.tar.gz", f"GacPass-{VERSION}-licenses.zip"))
        expected = {**FILES, SUMS: sums.encode()}
        self.promote()
        item = self.releases[2]
        self.assertEqual(item["name"], f"GacPass {VERSION}")
        self.assertFalse(item["draft"])
        self.assertFalse(item["prerelease"])
        self.assertEqual({a["name"]: self.blobs[a["id"]] for a in item["assets"]}, expected)
        self.assertEqual(self.events[-3:], [("PATCH", "releases/2"), ("DELETE", "releases/1"),
                                            ("DELETE", "git/" + RC)])


if __name__ == "__main__":
    unittest.main()
