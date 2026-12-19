const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const dir = path.join(__dirname, "../../sdk-examples/org.example.calendar");
const code = fs.readFileSync(path.join(dir, "main.js"), "utf8");
const createApp = vm.runInNewContext(code + "\ncreateApp", {Date: undefined});

function launch(date) {
    let reads = 0;
    const app = createApp({
        clock: {now: () => {
            reads++;
            if (date instanceof Error) throw date;
            return date;
        }},
        ui: {
            page: spec => spec,
            text: label => ({label}),
            grid: spec => spec,
            button: (id, label) => ({id, label})
        }
    });
    app.onStart({});
    const render = () => app.render().children;
    return {
        action: id => app.onEvent({type: "action", id}),
        swipe: direction => app.onEvent({type: "swipe", direction}),
        back: () => app.onEvent({type: "back"}),
        setDate: value => { date = value; },
        reads: () => reads,
        heading: () => render()[0].label,
        cells: () => Array.from(render()[1].items, item => item.label),
        render
    };
}

test("external calendar needs no grants and renders without reading the clock again", () => {
    const manifest = JSON.parse(fs.readFileSync(path.join(dir, "manifest.json")));
    assert.equal(manifest.id, "org.example.calendar");
    assert.equal(manifest.sdk, 1);
    assert.deepEqual(manifest.permissions, {required: [], optional: []});
    assert.deepEqual(manifest.origins, []);
    const app = launch({year: 2024, month: 2, day: 29, weekday: 4, synced: true});
    assert.equal(app.render()[1].columns, 7);
    assert.deepEqual(app.cells().slice(0, 7), ["日", "一", "二", "三", "四", "五", "六"]);
    assert.equal(app.cells()[7 + 4 + 28], "[29]");
    assert.equal(app.reads(), 1);
    assert.equal(app.back(), false);
});

test("month buttons and swipes cross years and leap days, today refreshes the clock", () => {
    const app = launch({year: 2023, month: 12, day: 31, synced: true});
    app.action("next");
    assert.equal(app.heading(), "2024 年 1 月");
    app.action("prev");
    assert.equal(app.heading(), "2023 年 12 月");
    app.swipe("left");
    app.swipe("left");
    assert.equal(app.heading(), "2024 年 2 月");
    assert.ok(app.cells().includes("29"));
    app.swipe("right");
    assert.equal(app.heading(), "2024 年 1 月");
    app.setDate({year: 2025, month: 2, day: 28, synced: true});
    app.action("today");
    assert.equal(app.heading(), "2025 年 2 月");
    assert.ok(app.cells().includes("[28]"));
    assert.ok(!app.cells().includes("29"));
    assert.equal(app.reads(), 2);
});

test("no fictitious date on clock errors or invalid dates, retry recovers", () => {
    for (const bad of [
        new Error("clock"), null, {synced: false},
        {year: 2100, month: 2, day: 29, synced: true},
        {year: 2024, month: 13, day: 1, synced: true},
        {year: 2024, month: 2, day: 0, synced: true},
        {year: 2024, month: 1, day: 1.5, synced: true}
    ]) {
        const app = launch(bad);
        app.swipe("right");
        assert.match(app.heading(), /未同步|无效|无法读取/);
        assert.equal(app.render()[1].id, "today");
        app.setDate({year: 2000, month: 2, day: 29, synced: true});
        app.action("today");
        assert.ok(app.cells().includes("[29]"));
    }
});

test("all 4800 months in a Gregorian cycle align with UTC, including six-week months", () => {
    const app = launch({year: 2000, month: 1, day: 1, synced: true});
    for (let year = 2000; year < 2400; year++) {
        for (let month = 1; month <= 12; month++) {
            const cells = app.cells();
            assert.equal(cells.length, 49);
            const offset = new Date(Date.UTC(year, month - 1, 1)).getUTCDay();
            const length = new Date(Date.UTC(year, month, 0)).getUTCDate();
            for (let i = 0; i < 42; i++) {
                const day = i - offset + 1;
                const expected = day > 0 && day <= length ? String(day) : "";
                assert.equal(cells[7 + i].replace(/[\[\]]/g, ""), expected);
            }
            app.action("next");
        }
    }
    assert.equal(app.heading(), "2400 年 1 月");
});
