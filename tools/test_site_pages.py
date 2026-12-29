#!/usr/bin/env python3
"""Tests of tools/publish_site_page.sh: the phone page and the start page go into their own folders of
the GitHub Pages branch, and the firmware update feeds and the replay page stay as they are.

    python3 tools/test_site_pages.py

Everything happens in a temporary folder, against a local git repository that stands in for
GitHub (PAGES_REMOTE): the real feed publisher (tools/publish_pages.sh) makes a site with both
update channels, then the page is published next to them, then more feeds. Needs git and sh.
Nothing is published anywhere.
"""
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPLAY = os.path.join(ROOT, "tools", "publish_replay_page.sh")
FEED = os.path.join(ROOT, "tools", "publish_pages.sh")
START = os.path.join(ROOT, "web", "start", "index.html")
PAGE = os.path.join(ROOT, "tools", "publish_site_page.sh")


@unittest.skipUnless(shutil.which("git") and shutil.which("sh"), "git and sh are needed")
class PagesTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="phone-pages-test-")
        self.remote = os.path.join(self.dir, "site.git")
        subprocess.run(["git", "init", "-q", "--bare", self.remote], check=True)
        self.env = dict(os.environ, PAGES_REMOTE=self.remote, TMPDIR=self.dir)
        self.page = self.write("index.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>page one\n")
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
        if len(args) == 1:
            args += ("phone",)
        return subprocess.run([PAGE, "Phone page (test)"] + list(args), env=self.env, capture_output=True, text=True)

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
        self.assertEqual(after.pop("phone/index.html").decode().strip()[-8:], "page one")
        self.assertEqual(after, before)

    def test_later_feeds_keep_the_page(self):
        self.feed("stable", "2.1.0")
        self.assertEqual(self.publish(self.page).returncode, 0)
        self.feed("beta", "2.1.1-dev.4")
        self.feed("beta", "2.1.1-dev.5")
        self.feed("stable", "2.1.1")
        files, commits = self.site()
        self.assertEqual(commits, 1)
        self.assertIn(b"page one", files["phone/index.html"])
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
        newer = self.write("newer.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>page two\n")
        self.assertEqual(self.publish(newer, "phone").returncode, 0)
        files, commits = self.site()
        self.assertEqual(commits, 1)
        self.assertIn(b"page two", files["phone/index.html"])
        self.assertEqual(sorted(files), sorted([".nojekyll", "firmware/index.html", "firmware/version.txt", "index.html", "phone/index.html", "version.txt"]))

    def test_the_release_page_and_the_test_page_live_side_by_side(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        self.assertEqual(self.publish(self.page, "phone").returncode, 0)
        test_page = self.write("test-page.html", "<!DOCTYPE html><html data-channel=\"test\"><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>test page\n")
        done = self.publish(test_page, "phone/test")
        self.assertEqual(done.returncode, 0, done.stderr)
        before, _ = self.site()
        self.assertIn(b"page one", before["phone/index.html"])
        self.assertIn(b"test page", before["phone/test/index.html"])
        # A new release page keeps the test page, and the other way round; feeds keep both.
        newer = self.write("newer.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>page two\n")
        self.assertEqual(self.publish(newer, "phone").returncode, 0)
        self.feed("beta", "2.1.1-dev.4")
        self.feed("stable", "2.1.1")
        files, _ = self.site()
        self.assertIn(b"page two", files["phone/index.html"])
        self.assertEqual(files["phone/test/index.html"], before["phone/test/index.html"])
        test_two = self.write("test-two.html", "<!DOCTYPE html><html data-channel=\"test\"><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>test two\n")
        self.assertEqual(self.publish(test_two, "phone/test").returncode, 0)
        after, _ = self.site()
        self.assertIn(b"test two", after.pop("phone/test/index.html"))
        files.pop("phone/test/index.html")
        self.assertEqual(after, files)  # every other file byte for byte

    def test_it_refuses_what_could_touch_a_feed(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        before, _ = self.site()
        for folder in ("test", "", ".", "..", "../x", "replay", "replay/test", "phone/", "/phone", "phone//test",
                       "phone/x", "phone/.git", "Phone", ".git", "test/phone", "start/test", "start/", "index.html"):
            done = self.publish(self.page, folder)
            self.assertEqual(done.returncode, 1, folder)
            self.assertIn("Folder", done.stderr, folder)
        for name, text in (("other.html", "<p>some other page</p>\n"),
                           ("replay.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">replay page\n"),
                           ("device.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\"><script>const conn = new Conn(wsUrl());"
                                           " new BleConn();</script>\n")):
            done = self.publish(self.write(name, text))
            self.assertEqual(done.returncode, 1, name)
            self.assertIn("not the phone page of a release", done.stderr, name)
        self.assertEqual(self.publish(os.path.join(self.dir, "missing.html")).returncode, 1)
        self.assertEqual(self.site()[0], before)

    def test_a_page_goes_only_where_it_belongs(self):
        self.feed("stable", "2.1.0")
        before, _ = self.site()
        test_page = self.write("test-page.html", "<!DOCTYPE html><html data-channel=\"test\"><meta content=\"connect-src 'none'\"><script>const conn = new BleConn();</script>\n")
        with open(START, encoding="utf-8") as handle:
            script = self.write("script.html", handle.read().replace("</body>", "<script>1</script></body>"))
        for page, folder in ((test_page, "phone"), (self.page, "phone/test"), (self.page, "start"), (test_page, "start"),
                             (START, "phone"), (START, "phone/test"), (script, "start")):
            done = self.publish(page, folder)
            self.assertEqual(done.returncode, 1, (page, folder))
            self.assertIn(" is not ", done.stderr)
        self.assertEqual(self.site()[0], before)

    def test_the_start_page_lands_next_to_the_others(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        self.assertEqual(self.publish(self.page, "phone").returncode, 0)
        before, _ = self.site()
        done = self.publish(START, "start")
        self.assertEqual(done.returncode, 0, done.stderr)
        after, commits = self.site()
        self.assertEqual(commits, 1)
        with open(START, "rb") as handle:
            self.assertEqual(after.pop("start/index.html"), handle.read())
        self.assertEqual(after, before)  # the root is still the feed the devices read
        self.feed("stable", "2.1.1")
        self.assertIn("start/index.html", self.site()[0])

    def test_the_replay_page_stays(self):
        self.feed("stable", "2.1.0")
        replay = self.write("replay.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">replay page\n")
        done = subprocess.run([REPLAY, "Replay page (test)", replay, "replay"], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        before, _ = self.site()
        self.assertEqual(self.publish(self.page).returncode, 0)
        after, commits = self.site()
        self.assertEqual(commits, 1)
        self.assertIn(b"page one", after.pop("phone/index.html"))
        self.assertEqual(after, before)
        # and the replay publisher keeps the phone page
        newer = self.write("replay2.html", "<!DOCTYPE html><meta content=\"connect-src 'none'\">replay two\n")
        done = subprocess.run([REPLAY, "Replay page (test)", newer, "replay"], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        files, _ = self.site()
        self.assertIn(b"page one", files["phone/index.html"])

    def test_it_does_not_create_the_site(self):
        done = self.publish(self.page)
        self.assertEqual(done.returncode, 1)
        self.assertIn("gh-pages does not exist yet", done.stderr)
        self.assertNotEqual(subprocess.run(["git", "-C", self.remote, "rev-parse", "-q", "--verify", "gh-pages"],
                                           capture_output=True).returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
