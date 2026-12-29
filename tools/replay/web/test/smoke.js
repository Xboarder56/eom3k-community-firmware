// node smoke.js PAGE.html RECORDING.csv EXPECT.json [--shots DIR]
// Opens the built page in a headless browser (Playwright), as a user would from their disk:
// chooses a recording, reads the check, changes a setting, opens the example. Fails if the
// page asks the network for anything. For test_web.py; EXPECT.json holds what replay.py says
// about the same file: {"stops": n, "limit": value to set, "stopsAtLimit": n}, and more files
// to open: "limitChange" and "speedChange" (a setting changed during the recording), "offset" (a
// limit that is not the settings'), "noSettings" (made before 2.1.3; "noSettingsStops" with the
// defaults, "speedAt" a line for "Settings changed during the recording"), "old" (an older format) and
// "damaged" (a damaged file read with repairs; "damagedSays" is how its banner begins).
"use strict";
const fs = require("fs");
const path = require("path");
const url = require("url");

let playwright;
try {
    playwright = require("playwright");
} catch (first) {
    try {
        playwright = require("playwright-core");
    } catch (second) {
        console.log(JSON.stringify({ skipped: "the Playwright package for Node was not found (" + first.code + ")" }));
        process.exit(0);
    }
}

const argv = process.argv.slice(2);
const [pageFile, recording, expectFile] = argv.splice(0, 3);
const shots = argv[0] === "--shots" ? argv[1] : null;
const expect = JSON.parse(fs.readFileSync(expectFile, "utf8"));
const problems = [];
const check = function (good, what) {
    if (!good) problems.push(what);
};

(async function () {
    let browser;
    try {
        // REPLAY_BROWSER=webkit or firefox tries another engine, if Playwright has it (or its program
        // is given as REPLAY_BROWSER_PATH).
        browser = await playwright[process.env.REPLAY_BROWSER || "chromium"].launch(process.env.REPLAY_BROWSER_PATH ? { executablePath: process.env.REPLAY_BROWSER_PATH } : {});
    } catch (error) {
        console.log(JSON.stringify({ skipped: "no browser for Playwright (" + String(error.message).split("\n")[0] + ")" }));
        return;
    }
    // Offline from the start: the page comes from the disk and must need nothing else.
    const context = await browser.newContext({ viewport: { width: 1280, height: 900 }, acceptDownloads: true, offline: true });
    const page = await context.newPage();
    const pageUrl = url.pathToFileURL(path.resolve(pageFile)).href;
    const requests = [];
    const errors = [];
    page.on("request", (request) => requests.push(request.url()));
    page.on("pageerror", (error) => errors.push(String(error)));
    page.on("console", (message) => {
        if (message.type() === "error") errors.push(message.text());
    });
    const shot = async function (name, whole) {
        if (shots) await page.screenshot({ path: path.join(shots, name + ".png"), fullPage: whole !== false });
    };
    const runs = () => page.evaluate(() => Number(document.body.dataset.runs || 0));
    const afterRun = async function (act) {
        const before = await runs();
        await act();
        await page.waitForFunction((n) => Number(document.body.dataset.runs || 0) > n, before);
    };
    const summary = () => page.locator("#summary").innerText();

    await page.goto(pageUrl);
    await page.waitForFunction(() => document.body.dataset.ready === "1");
    check(await page.locator("#work").isHidden(), "the working area shows before a file is opened");
    check(await page.locator(".sitebar").isHidden() && await page.locator("#other-tool").isHidden(), "a page opened from the disk shows the bar of a site that is not next to it");
    check((await page.locator(".lede").innerText()).indexOf("Open a CSV recording from the device's SD card.") === 0, "the first sentence does not say which file to open");

    // A recording, from the disk. It is all the page takes.
    check((await page.locator("input[type=file]").count()) === 1, "the page has more than one file to choose");
    check((await page.locator("body").innerText()).indexOf("config.json") < 0, "the page speaks of a config.json before it is open");
    await afterRun(() => page.setInputFiles("#file-recording", recording));
    check((await page.locator("#about").innerText()).indexOf("in the recording") >= 0, "the settings are not taken from the recording: " + await page.locator("#about").innerText());
    check(await page.locator("#changes-box").isHidden(), "the page asks for changes that the recording holds");
    check((await page.locator("#banner").getAttribute("class")).split(" ").indexOf("pass") >= 0, "the check does not pass on the fixture: " + await page.locator("#banner").innerText());
    check((await page.locator("#verdict-badge").innerText()) === "PASS", "the badge does not say PASS");
    check((await summary()).indexOf("Stops (denials): " + expect.stops + " in the replay, " + expect.stops + " in the recording") >= 0,
        "unchanged replay: expected " + expect.stops + " stops, the page says: " + (await summary()).split("\n")[0]);
    check((await page.locator("#changed").innerText()).indexOf("No setting changed") >= 0, "the page reports a change before any was made");
    check((await page.locator("#stops tbody tr").count()) === expect.stops, "the table of stops has another number of rows");
    // (The chart is painted with the next frame, which WebKit has a moment after the run.)
    await page.evaluate(() => new Promise((go) => requestAnimationFrame(() => requestAnimationFrame(go))));
    const painted = await page.evaluate(function () {
        const canvas = document.getElementById("chart");
        const data = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
        let n = 0;
        for (let i = 3; i < data.length; i += 4) if (data[i]) n++;
        return n;
    });
    check(painted > 2000, "the chart is empty");
    await shot("1-opened");

    // A setting changed: the replay runs again and says so.
    await afterRun(() => page.fill("#set-sensitivity_threshold", String(expect.limit)));
    check((await summary()).indexOf("Stops (denials): " + expect.stopsAtLimit + " in the replay, " + expect.stops + " in the recording") >= 0,
        "limit " + expect.limit + ": expected " + expect.stopsAtLimit + " stops, the page says: " + (await summary()).split("\n")[0]);
    check((await page.locator("#changed").innerText()).indexOf("sensitivity_threshold") >= 0, "the changed setting is not named");
    check((await page.locator("#verdict-badge").innerText()) === "PASS", "a what-if change altered the check of the recording");
    await shot("2-changed");

    // A value that cannot be used is refused where it was typed, and nothing runs.
    await page.click("#controls details:has(#set-motor_max_speed) > summary");
    await page.fill("#set-motor_max_speed", "999");
    check((await page.locator(".item[data-key=motor_max_speed] .bad").innerText()).indexOf("does not fit") >= 0, "an impossible value is not refused");

    // Back to the recording's settings.
    await afterRun(() => page.click("#reset"));
    check((await page.locator("#changed").innerText()).indexOf("No setting changed") >= 0, "reset leaves a change behind");
    check((await page.inputValue("#set-motor_max_speed")) !== "999", "reset leaves the refused value in its field");

    // The chart: zooming and moving by button, mouse, wheel and keys throws nothing and redraws.
    const shown = () => page.evaluate(function () {
        const canvas = document.getElementById("chart");
        const data = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
        let sum = 0;
        for (let i = 0; i < data.length; i += 97) sum = (sum * 31 + data[i]) >>> 0;
        return sum;
    });
    // (The pointer rests on the middle of the chart for both pictures of the whole recording.)
    const box = await page.locator("#chart").boundingBox();
    await page.mouse.move(box.x + box.width * 0.5, box.y + box.height * 0.5);
    await page.waitForTimeout(100);
    const whole = await shown();
    await page.click("#stop-next");
    await page.click("#zoom-in");
    await page.waitForTimeout(100);
    const zoomed = await shown();
    check(zoomed !== whole, "zooming in does not change the chart");
    await page.mouse.move(box.x + box.width * 0.4, box.y + box.height * 0.5);
    await page.waitForTimeout(60);
    check((await page.locator("#readout").innerText()).indexOf("pressure") >= 0, "no values are shown at the pointer");
    await page.mouse.down();
    await page.mouse.move(box.x + box.width * 0.6, box.y + box.height * 0.5, { steps: 4 });
    await page.mouse.up();
    await page.keyboard.down("Control");
    await page.mouse.wheel(0, -120);
    await page.keyboard.up("Control");
    await page.locator("#chart").focus();
    for (const key of ["ArrowLeft", "ArrowRight", "+", "-"]) await page.keyboard.press(key);
    await page.click("#stop-prev");
    await page.click("#zoom-out");
    await page.waitForTimeout(100);
    check((await shown()) !== whole, "the chart went back to the whole recording by itself");
    await page.locator("#chart").dblclick({ position: { x: box.width * 0.5, y: box.height * 0.5 } });
    await page.waitForTimeout(100);
    check((await shown()) === whole, "a double-click does not bring back the whole recording");

    // Limit Scaling by its slider, and automatic mode for the whole recording.
    await page.click("#controls details:has(#special-scale) > summary");
    await afterRun(() => page.evaluate(function () {
        const slider = document.getElementById("special-scale");
        slider.value = "150";
        slider.dispatchEvent(new Event("input", { bubbles: true }));
    }));
    check((await page.locator("#changed").innerText()).indexOf("cal_clench") >= 0, "the scale slider changes no setting");
    await page.evaluate(() => { document.querySelector("#controls details:has(#special-allAuto)").open = true; });
    await afterRun(() => page.check("#special-allAuto"));
    check((await page.locator("#changed").innerText()).indexOf("automatic mode for the whole recording") >= 0, "automatic mode for the whole recording is not named");
    await afterRun(() => page.click("#reset"));
    check(!(await page.isChecked("#special-allAuto")), "reset leaves automatic mode for the whole recording on");

    // Settings are shown only while they matter: the series settings only in series mode, the
    // sustained fallback there only with Clench Boost; settings a replay cannot use are not offered at all.
    await page.evaluate(() => { document.querySelector("#controls details:has(#set-od_mode)").open = true; });
    check(await page.locator("#set-od_series_min_rise").isHidden(), "a series setting shows outside series mode");
    check(await page.locator("#set-od_sustained_fallback_ms").isVisible(), "the sustained fallback is hidden in auto mode");
    await afterRun(() => page.selectOption("#set-od_mode", "3"));
    check(await page.locator("#set-od_series_min_rise").isVisible(), "the series settings stay hidden in series mode");
    check(await page.locator("#set-od_sustained_fallback_ms").isVisible(), "the sustained fallback, which ends Clench Boost, is hidden in series mode with the boost on");
    await page.evaluate(() => { document.querySelector("#controls details:has(#set-od_clench_arousal_boost)").open = true; });
    check(!expect.seriesReports || (await summary()).indexOf(expect.seriesReports) >= 0,
        "series mode: expected \"" + expect.seriesReports + "\", the page says: " + (await summary()));
    // A value the device would not take as it is: said, with the one it would use.
    const device = (key) => page.locator(".item[data-key=" + key + "] .device").innerText();
    await afterRun(() => page.fill("#set-od_auto_rezero_ms", "1000"));
    check((await device("od_auto_rezero_ms")).indexOf("The device would use 30000") === 0, "Auto Re-zero 1000: the page says: " + await device("od_auto_rezero_ms"));
    await afterRun(() => page.fill("#set-od_auto_rezero_ms", "40000"));
    check((await device("od_auto_rezero_ms")) === "", "Auto Re-zero 40000 is said to be another value on the device");
    await afterRun(() => page.fill("#set-arousal_drift_follow_s", "2"));
    check((await device("arousal_drift_follow_s")).indexOf("The device would use 5") === 0, "Drift follow 2: the page says: " + await device("arousal_drift_follow_s"));
    await afterRun(() => page.uncheck("#set-od_clench_arousal_boost"));
    check(await page.locator("#set-od_sustained_fallback_ms").isHidden(), "the sustained fallback shows in series mode without Clench Boost");
    await afterRun(() => page.click("#reset"));
    check(await page.locator("#set-od_series_min_rise").isHidden(), "the series settings stay after a reset to auto mode");
    for (const key of ["update_frequency_hz", "inflation_target_percent"]) {
        check((await page.locator("#set-" + key).count()) === 0, key + " is offered, but a replay does not use it");
    }

    // Settings changed during the recording are in it: replayed at their row, until they are set here.
    await afterRun(() => page.setInputFiles("#file-recording", expect.limitChange));
    check((await page.locator("#verdict-badge").innerText()) === "PASS", "a limit changed during the recording: " + await page.locator("#banner").innerText());
    check((await page.locator("#about").innerText()).indexOf("changed during it: sensitivity_threshold=380 from ") >= 0, "the change is not named: " + await page.locator("#about").innerText());
    check(!(await page.isChecked("#special-follow")), "the limit is followed although the recording names its change");
    const limits = () => page.evaluate(() => document.querySelector("#stops tbody") ? Array.from(document.querySelectorAll("#stops tbody tr td:nth-child(3)")).map((cell) => cell.textContent.split(" / ")[1]) : []);
    check((await limits()).indexOf("380") >= 0, "no stop at the changed limit: " + await limits());
    await afterRun(() => page.fill("#set-sensitivity_threshold", "300"));
    check((await limits()).every((limit) => limit === "300"), "a limit set on the page is not used for the whole recording: " + await limits());
    await afterRun(() => page.setInputFiles("#file-recording", expect.speedChange));
    check((await page.locator("#verdict-badge").innerText()) === "PASS", "a motor setting changed during the recording: " + await page.locator("#banner").innerText());

    // A limit that is not the settings' (a plugin's offset): found, and taken from the recording.
    await afterRun(() => page.setInputFiles("#file-recording", expect.offset));
    check((await page.locator("#verdict-badge").innerText()) === "PASS with the recorded limit", "a limit changed during the recording is not followed: " + await page.locator("#banner").innerText());
    check(await page.isChecked("#special-follow"), "the limit is not taken from the recording");
    check(await page.isDisabled("#set-sensitivity_threshold"), "the limit can be set while the recording's is used");
    check((await page.locator("#changed").innerText()).indexOf("No setting changed") >= 0, "following the recorded limit counts as a change");
    await afterRun(() => page.uncheck("#special-follow"));
    check(!(await page.isDisabled("#set-sensitivity_threshold")), "the limit cannot be set with the switch off");
    check((await page.locator("#changed").innerText()).indexOf("one limit for the whole recording") >= 0, "one limit for the whole recording is not named");

    // A recording made before 2.1.3: opens with the defaults, and one line says so. Its changes can be told.
    await afterRun(() => page.setInputFiles("#file-recording", expect.noSettings));
    check((await page.locator("#about .note", { hasText: "made before 2.1.3" }).count()) === 1, "a recording without settings is not noted: " + await page.locator("#about").innerText());
    check((await summary()).indexOf("Stops (denials): " + expect.noSettingsStops + " in the replay") >= 0, "a recording without settings: " + await summary());
    check((await page.locator("#verdict-badge").innerText()) === "FAIL", "a recording of other settings than the defaults passes the check");
    check((await page.locator("#banner").innerText()).indexOf("does not say all of its settings") >= 0, "the page does not say why the check fails");
    await shot("6-no-settings");
    await page.click("#changes-box > summary");
    await page.fill("#changes", "nonsense");
    await afterRun(() => page.locator("#changes").blur());
    check((await page.locator("#changes-error").innerText()).indexOf("expected SECONDS:setting=value") >= 0, "a wrong line is not explained");
    await page.fill("#changes", expect.speedAt);
    await afterRun(() => page.locator("#changes").blur());
    check(await page.locator("#changes-error").isHidden(), "the error of the wrong line stays");

    // An older format: the page asks for the mode.
    await page.setInputFiles("#file-recording", expect.old);
    await page.waitForFunction(() => !document.getElementById("error").hidden);
    check((await page.locator("#error").innerText()).indexOf("older format") >= 0, "an older format is not explained");
    check(await page.locator("#assume-box").isVisible(), "the mode cannot be chosen for an older format");
    check((await page.inputValue("#changes")) === "", "the changes of the last recording were kept for a new one");
    await afterRun(() => page.selectOption("#assume", "auto"));
    check(await page.locator("#error").isHidden(), "the error stays after the mode was chosen");
    check((await page.locator("#about").innerText()).indexOf("Older format") >= 0, "the older format is not noted");

    // A damaged file: read with repairs, said in a banner that can be dismissed, the breaks drawn.
    if (expect.damaged) {
        await afterRun(() => page.setInputFiles("#file-recording", expect.damaged));
        check(await page.locator("#error").isHidden(), "a damaged file is refused: " + await page.locator("#error").innerText());
        check(await page.locator("#repairs").isVisible(), "the repairs are not said");
        const said = await page.locator("#repairs-text").innerText();
        check(said.indexOf(expect.damagedSays) === 0, "the repairs banner says: " + said);
        await page.click("#repairs-details > summary");
        check((await page.locator("#repairs-lines").innerText()).indexOf("parts, each replayed from a fresh start") >= 0, "the details do not list the parts");
        check((await summary()).indexOf("Less reliable near a break") >= 0, "the results do not say that rows near a break are less reliable");
        await shot("5-damaged");
        await page.click("#repairs-close");
        check(await page.locator("#repairs").isHidden(), "the repairs banner cannot be dismissed");
    }

    // The page names the firmware it was built from; a recording of another firmware is noted.
    check((await page.locator("#version").innerText()).indexOf("Built from firmware " + expect.firmware + " (") === 0,
        "the page does not name its firmware: " + await page.locator("#version").innerText());
    if (expect.versioned) {
        await afterRun(() => page.setInputFiles("#file-recording", expect.versioned));
        check(await page.locator("#repairs").isVisible(), "a recording of another firmware is not noted");
        check((await page.locator("#repairs-version").innerText()) === "Recorded with firmware 0.0.1-elsewhere; this replay runs " +
            expect.firmware + ". Results may differ.", "the firmware note says: " + await page.locator("#repairs-version").innerText());
        check(await page.locator("#repairs-details").isHidden(), "repair details are shown for an undamaged file");
        await afterRun(() => page.setInputFiles("#file-recording", recording));
        check(await page.locator("#repairs").isHidden(), "the firmware note stays for a recording without one");
    }

    // Something that is not a recording is refused with a reason.
    await page.setInputFiles("#file-recording", { name: "config.json", mimeType: "application/json", buffer: Buffer.from('{"sensitivity_threshold": 500}') });
    await page.waitForFunction(() => !document.getElementById("error").hidden);
    check((await page.locator("#error").innerText()).indexOf("JSON file, not a recording") >= 0, "a JSON file given as the recording is not explained");
    check(await page.locator("#work").isHidden(), "the old replay stays on show after a file was refused");

    // The example that is built into the page: the button, the badge, the same rows as the
    // command line tool gives for the same files, and the badge gone once a file of one's own is opened.
    check(await page.locator("#example-badge").isHidden(), "the example badge shows before the example is loaded");
    check((await page.locator("#example").innerText()) === "Load example", "the example button is not called Load example");
    check((await page.locator("#example-note").innerText()).indexOf("Made-up example session; not from a person.") === 0, "the note about the example is missing");
    await afterRun(() => page.click("#example"));
    check(await page.locator("#example-badge").isVisible(), "the example badge does not show while the example is open");
    check((await page.locator("#verdict-badge").innerText()) === "PASS", "the example does not pass its check: " + await page.locator("#banner").innerText());
    check((await page.locator("#stops tbody tr").count()) === expect.example.stops, "the example's table of stops has another number of rows");
    const [exampleDownload] = await Promise.all([page.waitForEvent("download"), page.click("#save-rows")]);
    check(fs.readFileSync(await exampleDownload.path(), "utf8") === fs.readFileSync(expect.example.rows, "utf8"),
        "the example's replayed rows are not those of replay.py run");
    // A setting changed on the example works as on any recording.
    await afterRun(() => page.fill("#set-motor_max_speed", "150"));
    check((await page.locator("#changed").innerText()).indexOf("motor_max_speed") >= 0, "the example's settings cannot be changed");
    // A file of one's own replaces it.
    await afterRun(async function () {
        await page.setInputFiles("#file-recording", recording);
    });
    check(await page.locator("#example-badge").isHidden(), "the example badge stays after a recording of one's own was opened");
    check((await page.locator("#about").innerText()).indexOf("example") < 0, "the example is still named after a recording of one's own was opened: " + await page.locator("#about").innerText());
    // The example again, then another file clears it as well.
    await afterRun(() => page.click("#example"));
    check(await page.locator("#example-badge").isVisible(), "the example badge does not come back");
    await afterRun(() => page.setInputFiles("#file-recording", recording));
    check(await page.locator("#example-badge").isHidden(), "the example badge stays after a file of one's own was opened");

    // A browser that cannot unpack the example says so, and the rest still works.
    const old = await context.newPage();
    await old.addInitScript(() => { delete window.DecompressionStream; });
    await old.goto(pageUrl);
    await old.waitForFunction(() => document.body.dataset.ready === "1");
    await old.click("#example");
    await old.waitForFunction(() => !document.getElementById("error").hidden);
    check((await old.locator("#error").innerText()).indexOf("too old to unpack the built-in example") >= 0, "a browser without DecompressionStream is not told why the example does not open");
    check(await old.locator("#work").isHidden(), "the working area shows after the example failed to open");
    await old.close();

    // Saving the rows gives a file made in the page.
    const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-rows")]);
    const saved = fs.readFileSync(await download.path(), "utf8").split("\n");
    check(saved[0].indexOf("millis,pressure") === 0 && saved.length > 100, "the saved rows are not a table of the replay");

    // A phone: nothing wider than the screen, and the light theme.
    await page.setViewportSize({ width: 390, height: 800 });
    await page.emulateMedia({ colorScheme: "light" });
    await page.waitForTimeout(150);
    const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
    check(overflow <= 0, "on a phone the page is " + overflow + " px wider than the screen");
    // (The charts stay at the top of a narrow screen while the settings scroll under them.)
    await page.locator("#set-arousal_decay_rate").scrollIntoViewIfNeeded();
    await page.evaluate(() => window.scrollBy(0, 200));
    await shot("3-phone-light", false);
    const chartTop = await page.evaluate(() => document.getElementById("charts").getBoundingClientRect().top);
    check(Math.abs(chartTop) < 2, "on a phone the charts scroll away from the settings (top " + chartTop + ")");
    await page.emulateMedia({ colorScheme: "dark" });
    await shot("4-phone-dark", false);

    const outside = requests.filter((request) => request !== pageUrl && !/^(data|blob):/.test(request));
    check(outside.length === 0, "the page asked for: " + outside.join(", "));
    check(errors.length === 0, "errors in the page: " + errors.join(" | "));

    // Last, the lock itself: a connection tried from inside the page is refused by the browser
    // (the page's Content-Security-Policy), before it reaches any network.
    const refused = await page.evaluate(() => new Promise(function (done) {
        document.addEventListener("securitypolicyviolation", (event) => done(event.violatedDirective), { once: true });
        fetch("https://replay-test.invalid/").then(() => done("answered"), () => {});
        setTimeout(() => done("not refused"), 3000);
    }));
    check(/^connect-src/.test(refused), "a connection from inside the page is not refused by its policy: " + refused);
    await browser.close();
    console.log(JSON.stringify({ problems: problems, requests: requests.length }));
    process.exitCode = problems.length ? 1 : 0;
})().catch(function (error) {
    console.log(JSON.stringify({ problems: problems.concat(["the smoke test itself failed: " + (error.stack || error)]) }));
    process.exit(1);
});
