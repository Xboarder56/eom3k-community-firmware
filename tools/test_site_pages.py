#!/usr/bin/env python3
"""Tests of tools/publish_site_page.sh: the phone page and the home page go into their own folders of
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
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPLAY = os.path.join(ROOT, "tools", "publish_replay_page.sh")
FEED = os.path.join(ROOT, "tools", "publish_pages.sh")
BUILD_START = os.path.join(ROOT, "web", "start", "build.py")
PAGE = os.path.join(ROOT, "tools", "publish_site_page.sh")


@unittest.skipUnless(shutil.which("git") and shutil.which("sh"), "git and sh are needed")
class PagesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.mkdtemp(prefix="home-page-test-")
        cls.start = os.path.join(cls.built, "index.html")
        subprocess.run([sys.executable, BUILD_START, "--version", "2.1.0", "--out", cls.start], check=True, capture_output=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.built, ignore_errors=True)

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
        for page, folder in ((test_page, "phone"), (self.page, "phone/test"), (self.page, "start"), (test_page, "start"),
                             (self.start, "phone"), (self.start, "phone/test")):
            done = self.publish(page, folder)
            self.assertEqual(done.returncode, 1, (page, folder))
            self.assertIn(" is not ", done.stderr)
        self.assertEqual(self.site()[0], before)

    def test_a_home_page_that_loads_from_elsewhere_is_refused(self):
        self.feed("stable", "2.1.0")
        before, _ = self.site()
        with open(self.start, encoding="utf-8") as handle:
            good = handle.read()
        policy = "connect-src 'self'"
        for name, old, new, why in (
            ("script", "</body>", '<script src="https://example.invalid/x.js"></script></body>', "<script src="),
            ("script in capitals, over lines", "</body>", "<SCRIPT\n  SRC = 'x.js'></SCRIPT></body>", "<script src="),
            ("script as data", "</body>", '<script src="data:text/javascript,1"></script></body>', "<script src="),
            ("picture", "</body>", '<img src="https://example.invalid/x.png" alt=""></body>', "<img src="),
            ("picture without a protocol", "</body>", '<img srcset="//example.invalid/x.png" alt=""></body>', "<img srcset="),
            ("style sheet", "</head>", '<link rel="stylesheet" href="//example.invalid/x.css"></head>', "<link href="),
            ("font", "</style>", "@font-face { src: url(https://example.invalid/x.woff2) }</style>", "in a style"),
            ("import", "</style>", '@import "https://example.invalid/x.css";</style>', "@import"),
            ("frame", "</body>", "<iframe></iframe></body>", "<iframe>"),
            ("base", "<title>", '<base href="https://example.invalid/"><title>', "<base>"),
            ("a page that leads on", "<title>", '<meta http-equiv="Refresh" content="0;url=https://example.invalid/"><title>', "leads on"),
            ("link that runs a script", "</body>", '<a href="javascript:alert(1)">x</a></body>', "a link to"),
            ("any connection", policy, "connect-src *", "policy: connect-src"),
            ("one more host", policy, policy + " https://example.invalid", "policy: connect-src"),
            ("no rule for connections", policy + "; ", "", "policy: connect-src"),
            ("scripts of a host", "script-src 'unsafe-inline'", "script-src 'unsafe-inline' https:", "policy: script-src"),
            ("no policy", "Content-Security-Policy", "X-Policy", "policies"),
            ("a script before the policy", '<meta charset="utf-8">', '<meta charset="utf-8"><script>1</script>', "before the policy"),
            ("another page", '<meta name="eom-page" content="start">', "", "eom-page"),
            ("no way to phone control", "../phone/", "../fone/", "no link to ../phone/"),
            ("a version not filled in", "2.1.0</a>", "{{stable}}</a>", "did not fill in"),
        ):
            self.assertIn(old, good, name)
            done = self.publish(self.write("bad.html", good.replace(old, new)), "start")
            self.assertEqual(done.returncode, 1, name)
            self.assertIn(why, done.stderr, name)
            self.assertIn("is not the home page", done.stderr, name)
        source = os.path.join(ROOT, "web", "start", "index.html")  # not built
        self.assertEqual(self.publish(source, "start").returncode, 1)
        self.assertEqual(self.site()[0], before)

    def test_the_home_page_lands_next_to_the_others(self):
        self.feed("stable", "2.1.0")
        self.feed("beta", "2.1.1-dev.3")
        self.assertEqual(self.publish(self.page, "phone").returncode, 0)
        before, _ = self.site()
        done = self.publish(self.start, "start")
        self.assertEqual(done.returncode, 0, done.stderr)
        after, commits = self.site()
        self.assertEqual(commits, 1)
        with open(self.start, "rb") as handle:
            self.assertEqual(after.pop("start/index.html"), handle.read())
        self.assertEqual(after, before)  # the root is still the feed the devices read
        self.assertIn(b"url=start/", after["index.html"])  # and leads a browser on to the page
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
