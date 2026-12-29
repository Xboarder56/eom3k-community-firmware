#!/usr/bin/env python3
"""Tests of tools/publish_replay_page.sh: the replay page goes into its own folder of the GitHub
Pages branch and the firmware update feeds stay as they are.

    python3 tools/replay/test_pages.py

Everything happens in a temporary folder, against a local git repository that stands in for
GitHub (PAGES_REMOTE): the real feed publisher (tools/publish_pages.sh) makes a site with both
update channels, then the page is published next to them, then more feeds. Needs git and sh.
"""
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FEED = os.path.join(ROOT, "tools", "publish_pages.sh")
PAGE = os.path.join(ROOT, "tools", "publish_replay_page.sh")


@unittest.skipUnless(shutil.which("git") and shutil.which("sh"), "git and sh are needed")
class PagesTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="replay-pages-test-")
        self.remote = os.path.join(self.dir, "site.git")
        subprocess.run(["git", "init", "-q", "--bare", self.remote], check=True)
        self.env = dict(os.environ, PAGES_REMOTE=self.remote, TMPDIR=self.dir)
        self.page = self.write("index.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">page one\n")
        self.image = self.write("firmware.bin", "not really firmware\n")

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w") as handle:
            handle.write(text)
        return path

    def feed(self, channel, version):
        args = [FEED, "feed %s %s" % (channel, version), channel, version, "https://example.invalid/fw-%s.bin" % version]
        if channel == "beta":
            args.append(self.image)
        done = subprocess.run(args, env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)

    def publish(self, *args):
        return subprocess.run([PAGE, "Replay page (test)"] + list(args), env=self.env, capture_output=True, text=True)

    def site(self):
        """{path: bytes} of the published branch, and how many commits it has."""
        out = os.path.join(self.dir, "checkout")
        shutil.rmtree(out, ignore_errors=True)
        subprocess.run(["git", "clone", "-q", "--branch", "gh-pages", self.remote, out], check=True)
        commits = subprocess.run(["git", "-C", out, "rev-list", "--count", "HEAD"], capture_output=True, text=True).stdout
        files = {}
        for folder, names, found in os.walk(out):
            if ".git" in names:
                names.remove(".git")
            for name in found:
                path = os.path.join(folder, name)
                with open(path, "rb") as handle:
                    files[os.path.relpath(path, out)] = handle.read()
        return files, int(commits)

    def test_the_page_lands_next_to_the_feeds_and_changes_none_of_them(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        before, _ = self.site()
        self.assertEqual(sorted(before), sorted([".nojekyll", "firmware/index.html", "firmware/beta/fw-2.1.1-dev.3.bin",
                                          "firmware/beta/index.html", "firmware/beta/version.txt", "firmware/version.txt",
                                          "index.html", "test/index.html", "test/version.txt", "version.txt"]))
        done = self.publish(self.page)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("10 other file(s) unchanged", done.stdout)
        after, commits = self.site()
        self.assertEqual(commits, 1)  # still one commit, as the feed publisher keeps it
        self.assertEqual(after.pop("replay/index.html").decode().strip()[-8:], "page one")
        self.assertEqual(after, before)

    def test_later_feeds_keep_the_page(self):
        self.feed("stable", "2.1.0")
        self.assertEqual(self.publish(self.page).returncode, 0)
        self.feed("beta", "2.1.1-dev.4")
        self.feed("beta", "2.1.1-dev.5")
        self.feed("stable", "2.1.1")
        files, commits = self.site()
        self.assertEqual(commits, 1)
        self.assertIn(b"page one", files["replay/index.html"])
        self.assertEqual(files["version.txt"], b"2.1.1")
        self.assertEqual(files["test/version.txt"], b"2.1.1-dev.5")
        self.assertIn(b"fw-2.1.1.bin", files["index.html"])  # the root is still the stable feed

    def test_a_new_page_replaces_the_old_one_and_the_same_page_publishes_nothing(self):
        self.feed("stable", "2.1.0")
        self.assertEqual(self.publish(self.page).returncode, 0)
        head = subprocess.run(["git", "-C", self.remote, "rev-parse", "gh-pages"], capture_output=True, text=True).stdout
        again = self.publish(self.page)
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertIn("already holds this page", again.stdout)
        self.assertEqual(subprocess.run(["git", "-C", self.remote, "rev-parse", "gh-pages"], capture_output=True, text=True).stdout, head)
        newer = self.write("newer.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">page two\n")
        self.assertEqual(self.publish(newer, "replay").returncode, 0)
        files, commits = self.site()
        self.assertEqual(commits, 1)
        self.assertIn(b"page two", files["replay/index.html"])
        self.assertEqual(sorted(files), sorted([".nojekyll", "firmware/index.html", "firmware/version.txt", "index.html", "replay/index.html", "version.txt"]))

    def test_the_release_page_and_the_test_page_live_side_by_side(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        self.assertEqual(self.publish(self.page, "replay").returncode, 0)
        test_page = self.write("test-page.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">test page\n")
        done = self.publish(test_page, "replay/test")
        self.assertEqual(done.returncode, 0, done.stderr)
        before, _ = self.site()
        self.assertIn(b"page one", before["replay/index.html"])
        self.assertIn(b"test page", before["replay/test/index.html"])
        # A new release page keeps the test page, and the other way round; feeds keep both.
        newer = self.write("newer.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">page two\n")
        self.assertEqual(self.publish(newer, "replay").returncode, 0)
        self.feed("beta", "2.1.1-dev.4")
        self.feed("stable", "2.1.1")
        files, _ = self.site()
        self.assertIn(b"page two", files["replay/index.html"])
        self.assertEqual(files["replay/test/index.html"], before["replay/test/index.html"])
        test_two = self.write("test-two.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">test two\n")
        self.assertEqual(self.publish(test_two, "replay/test").returncode, 0)
        after, _ = self.site()
        self.assertIn(b"test two", after.pop("replay/test/index.html"))
        files.pop("replay/test/index.html")
        self.assertEqual(after, files)  # every other file byte for byte

    def test_it_refuses_what_could_touch_a_feed(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        before, _ = self.site()
        for folder in ("test", "", ".", "..", "../x", "a/b/c", "/replay", "replay/", "replay//test", "replay/.git",
                       "replay/../test", "test/replay", "Replay", ".git"):
            done = self.publish(self.page, folder)
            self.assertEqual(done.returncode, 1, folder)
            self.assertIn("Folder", done.stderr, folder)
        other = self.write("other.html", "<p>some other page</p>\n")
        done = self.publish(other)
        self.assertEqual(done.returncode, 1)
        self.assertIn("not the built replay page", done.stderr)
        self.assertEqual(self.publish(os.path.join(self.dir, "missing.html")).returncode, 1)
        self.assertEqual(self.site()[0], before)

    def test_it_does_not_create_the_site(self):
        done = self.publish(self.page)
        self.assertEqual(done.returncode, 1)
        self.assertIn("gh-pages does not exist yet", done.stderr)
        self.assertNotEqual(subprocess.run(["git", "-C", self.remote, "rev-parse", "-q", "--verify", "gh-pages"],
                                           capture_output=True).returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
