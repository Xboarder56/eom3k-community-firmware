#!/usr/bin/env python3
"""Tests of tools/publish_release_feeds.sh: which update channels a release tag moves.

    python3 tools/test_release_feeds.py

A final tag (v2.1.3) moves the stable and the test channel; a prerelease tag (v2.1.3-rc.1) moves
only the test channel and leaves every stable file byte for byte as it was. Everything happens in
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

    def image(self, tag):
        path = os.path.join(self.dir, "eom3k-firmware-%s.bin" % tag[1:])
        with open(path, "wb") as handle:
            handle.write(b"image of " + tag.encode())
        return path

    def release(self, tag, image=None):
        return subprocess.run([RELEASE_FEEDS, tag, REPO, image or self.image(tag)], env=self.env,
                              capture_output=True, text=True)

    def images(self):
        return sorted(path for path in self.site() if path.endswith(".bin"))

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
        return {path: data for path, data in files.items() if not path.startswith("test/")}

    def test_a_final_release_moves_both_channels(self):
        done = self.release("v2.1.2")
        self.assertEqual(done.returncode, 0, done.stderr)
        files = self.site()
        self.assertEqual(files["version.txt"], b"2.1.2")
        self.assertEqual(files["test/version.txt"], b"2.1.2")
        # Each feed names the copy beside it, and it is the image that was given.
        for feed, path in (("index.html", "firmware/"), ("test/index.html", "test/")):
            path += "eom3k-firmware-2.1.2.bin"
            asset = json.loads(files[feed])["assets"][0]
            self.assertEqual(asset["url"], "https://owner.github.io/repo/" + path)
            self.assertEqual(asset["name"], "eom3k-firmware-2.1.2.bin")
            self.assertEqual(files[path], b"image of v2.1.2")

    def test_the_image_offered_before_stays_and_older_ones_go(self):
        for tag in ("v2.1.2", "v2.1.3-rc.1", "v2.1.3-rc.2", "v2.1.3-rc.3"):
            self.assertEqual(self.release(tag).returncode, 0)
        self.assertEqual(self.images(), ["firmware/eom3k-firmware-2.1.2.bin",
                                         "test/eom3k-firmware-2.1.3-rc.2.bin", "test/eom3k-firmware-2.1.3-rc.3.bin"])
        self.assertEqual(self.site()["test/eom3k-firmware-2.1.3-rc.2.bin"], b"image of v2.1.3-rc.2")
        for tag in ("v2.1.3", "v2.1.4"):
            self.assertEqual(self.release(tag).returncode, 0)
        self.assertEqual(self.images(), [folder + "eom3k-firmware-%s.bin" % v for folder in ("firmware/", "test/")
                                         for v in ("2.1.3", "2.1.4")])

    def test_other_folders_of_the_site_stay(self):
        self.assertEqual(self.release("v2.1.2").returncode, 0)
        out = os.path.join(self.dir, "edit")
        subprocess.run(["git", "clone", "-q", "--branch", "gh-pages", self.remote, out], check=True)
        for path in ("phone/index.html", "firmware/README.txt"):
            os.makedirs(os.path.dirname(os.path.join(out, path)), exist_ok=True)
            with open(os.path.join(out, path), "w") as handle:
                handle.write("mine")
        git = ["git", "-C", out, "-c", "user.name=t", "-c", "user.email=t@example.com"]
        subprocess.run(git + ["add", "-A"], check=True)
        subprocess.run(git + ["commit", "-q", "-m", "x"], check=True)
        subprocess.run(git + ["push", "-q"], check=True)
        self.assertEqual(self.release("v2.1.3").returncode, 0)
        files = self.site()
        self.assertEqual(files["phone/index.html"], b"mine")
        self.assertEqual(files["firmware/README.txt"], b"mine")

    def test_a_wrong_or_empty_image_publishes_nothing(self):
        self.assertEqual(self.release("v2.1.3", self.image("v2.1.2")).returncode, 2)
        empty = self.image("v2.1.3")
        open(empty, "wb").close()
        self.assertEqual(self.release("v2.1.3", empty).returncode, 2)
        done = subprocess.run(["git", "ls-remote", self.remote], capture_output=True, text=True)
        self.assertEqual(done.stdout, "")

    def test_a_release_candidate_leaves_the_stable_channel_untouched(self):
        self.assertEqual(self.release("v2.1.2").returncode, 0)
        before = self.site()
        done = self.release("v2.1.3-rc.1")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("test channel only", done.stdout)
        after = self.site()
        self.assertEqual(self.stable(after), self.stable(before))  # every stable file byte for byte
        self.assertEqual(after["version.txt"], b"2.1.2")
        self.assertEqual(after["test/version.txt"], b"2.1.3-rc.1")
        self.assertIn(b"github.io/repo/test/eom3k-firmware-2.1.3-rc.1.bin", after["test/index.html"])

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

    def test_a_feed_that_cannot_be_updated_fails(self):
        self.env["PAGES_REMOTE"] = os.path.join(self.dir, "missing", "site.git")
        for tag in ("v2.1.3", "v2.1.3-rc.1"):
            self.assertNotEqual(self.release(tag).returncode, 0, tag)

    def test_wrong_arguments_fail(self):
        done = subprocess.run([RELEASE_FEEDS, "v2.1.3"], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 2)


if __name__ == "__main__":
    unittest.main()
