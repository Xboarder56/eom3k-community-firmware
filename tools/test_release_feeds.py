#!/usr/bin/env python3
"""Tests of tools/publish_release_feeds.sh: which update channels a release tag moves.

    python3 tools/test_release_feeds.py

A final tag (v2.1.3) moves the stable and the beta channel; a prerelease tag (v2.1.3-rc.1) moves
only the beta channel and leaves every stable file byte for byte as it was. Everything happens in
a temporary folder, against a local git repository that stands in for GitHub (PAGES_REMOTE), with
the real feed publisher (tools/publish_pages.sh). Needs git and sh.
"""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RELEASE_FEEDS = os.path.join(ROOT, "tools", "publish_release_feeds.sh")
REPO = "owner/repo"


@unittest.skipUnless(shutil.which("git") and shutil.which("sh"), "git and sh are needed")
class ReleaseFeedsTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="release-feeds-test-")
        self.remote = os.path.join(self.dir, "site.git")
        subprocess.run(["git", "init", "-q", "--bare", self.remote], check=True)
        self.env = dict(os.environ, PAGES_REMOTE=self.remote, TMPDIR=self.dir)
        self.env.pop("FEED_FORCE", None)

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def release(self, tag):
        return subprocess.run([RELEASE_FEEDS, tag, REPO], env=self.env, capture_output=True, text=True)

    def site(self):
        """{path: bytes} of the published gh-pages branch."""
        out = os.path.join(self.dir, "checkout")
        shutil.rmtree(out, ignore_errors=True)
        subprocess.run(["git", "clone", "-q", "--branch", "gh-pages", self.remote, out], check=True)
        files = {}
        for folder, names, found in os.walk(out):
            if ".git" in names:
                names.remove(".git")
            for name in found:
                path = os.path.join(folder, name)
                with open(path, "rb") as handle:
                    files[os.path.relpath(path, out)] = handle.read()
        return files

    @staticmethod
    def stable(files):
        return {path: data for path, data in files.items() if not path.startswith(("test/", "firmware/beta/"))}

    @staticmethod
    def feed(data):
        return {key: value for key, value in json.loads(data).items() if key != "page"}

    def test_a_final_release_moves_both_channels(self):
        done = self.release("v2.1.2")
        self.assertEqual(done.returncode, 0, done.stderr)
        files = self.site()
        self.assertEqual(files["version.txt"], b"2.1.2")
        self.assertEqual(files["test/version.txt"], b"2.1.2")
        url = b"https://github.com/owner/repo/releases/download/v2.1.2/eom3k-firmware-2.1.2.bin"
        for path in ("index.html", "test/index.html", "firmware/index.html", "firmware/beta/index.html"):
            self.assertIn(url, files[path], path)

    def test_the_old_addresses_end_at_the_bridge(self):
        # Firmware up to 2.1.3-rc.4 asks the site itself and /test: it finds 2.1.3 there for good, which
        # then asks firmware/.
        for tag in ("v2.1.2", "v2.1.3-rc.5"):
            self.assertEqual(self.release(tag).returncode, 0)
        files = self.site()
        self.assertEqual((files["version.txt"], files["test/version.txt"]), (b"2.1.2", b"2.1.3-rc.5"))
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        bridge = self.site()
        old = ("version.txt", "index.html", "test/version.txt", "test/index.html")
        for path in old:
            self.assertIn(b"2.1.3", bridge[path])
            self.assertNotIn(b"rc", bridge[path])
        self.assertEqual(self.feed(bridge["index.html"]), self.feed(bridge["firmware/index.html"]))
        for tag in ("v2.1.4-rc.1", "v2.1.4", "v2.2.0"):
            self.assertEqual(self.release(tag).returncode, 0)
            files = self.site()
            self.assertEqual([files[p] for p in old], [bridge[p] for p in old], tag)
        self.assertEqual((files["firmware/version.txt"], files["firmware/beta/version.txt"]), (b"2.2.0", b"2.2.0"))

    def test_the_first_release_after_the_move(self):
        # The site as 2.1.2 and rc.4 left it: no firmware/ yet. Older ones stay refused.
        for tag in ("v2.1.2", "v2.1.3-rc.4"):
            self.assertEqual(self.release(tag).returncode, 0)
        out = os.path.join(self.dir, "old-site")
        subprocess.run(["git", "clone", "-q", "--branch", "gh-pages", self.remote, out], check=True)
        shutil.rmtree(os.path.join(out, "firmware"))
        git = ["git", "-C", out, "-c", "user.name=t", "-c", "user.email=t@example.org"]
        subprocess.run(git + ["commit", "-q", "-a", "-m", "old"], check=True)
        subprocess.run(git + ["push", "-q", "origin", "gh-pages"], check=True)
        before = self.site()
        self.assertEqual(self.release("v2.1.1").returncode, 0)
        self.assertEqual(self.site(), before)
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        files = self.site()
        for path in ("version.txt", "test/version.txt", "firmware/version.txt", "firmware/beta/version.txt"):
            self.assertEqual(files[path], b"2.1.3", path)

    def test_a_browser_goes_on_from_the_root_to_the_projects_page(self):
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        files = self.site()
        self.assertTrue(files["index.html"].startswith(b'{"page":"<title>'))
        self.assertIn(b"<meta http-equiv=refresh content=0;url=start/>", files["index.html"])
        self.assertEqual(json.loads(files["index.html"])["version"], "2.1.3")
        for path in ("test/index.html", "firmware/index.html", "firmware/beta/index.html"):
            self.assertNotIn(b"http-equiv", files[path])

    def test_a_release_candidate_leaves_the_stable_channel_untouched(self):
        self.assertEqual(self.release("v2.1.2").returncode, 0)
        before = self.site()
        done = self.release("v2.1.3-rc.1")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("beta channel only", done.stdout)
        after = self.site()
        self.assertEqual(self.stable(after), self.stable(before))  # every stable file byte for byte
        self.assertEqual(after["version.txt"], b"2.1.2")
        self.assertEqual(after["test/version.txt"], b"2.1.3-rc.1")
        self.assertIn(b"/download/v2.1.3-rc.1/eom3k-firmware-2.1.3-rc.1.bin", after["test/index.html"])

    def test_a_release_candidate_on_an_empty_site_creates_no_stable_feed(self):
        done = self.release("v2.1.3-rc.1")
        self.assertEqual(done.returncode, 0, done.stderr)
        files = self.site()
        self.assertNotIn("version.txt", files)
        self.assertNotIn("index.html", files)
        self.assertEqual(files["test/version.txt"], b"2.1.3-rc.1")

    def test_the_final_release_after_its_candidates_moves_stable(self):
        for tag in ("v2.1.2", "v2.1.3-rc.1", "v2.1.3-rc.2"):
            self.assertEqual(self.release(tag).returncode, 0)
        self.assertEqual(self.site()["version.txt"], b"2.1.2")
        done = self.release("v2.1.3")
        self.assertEqual(done.returncode, 0, done.stderr)
        files = self.site()
        self.assertEqual(files["version.txt"], b"2.1.3")
        self.assertEqual(files["test/version.txt"], b"2.1.3")

    def test_a_channel_that_is_already_newer_is_left_alone_and_the_job_passes(self):
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        before = self.site()
        done = self.release("v2.1.2")  # an older tag that finished last
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("already offers a newer version", done.stdout)
        self.assertEqual(self.site(), before)

    def test_a_version_published_again_leaves_the_feeds_and_the_job_passes(self):
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        before = self.site()
        again = self.release("v2.1.3")
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertEqual(again.stdout.count("::notice::"), 2)
        self.assertEqual(self.site(), before)

    def test_a_feed_that_cannot_be_updated_fails(self):
        self.env["PAGES_REMOTE"] = os.path.join(self.dir, "missing", "site.git")
        for tag in ("v2.1.3", "v2.1.3-rc.1"):
            self.assertNotEqual(self.release(tag).returncode, 0, tag)

    def test_wrong_arguments_fail(self):
        done = subprocess.run([RELEASE_FEEDS, "v2.1.3"], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 2)


if __name__ == "__main__":
    unittest.main()
