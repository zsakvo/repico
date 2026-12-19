const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");
const dir = path.join(__dirname, "../../sdk-examples/org.pico.dictionary");
const factory = vm.runInNewContext(fs.readFileSync(path.join(dir, "main.js"), "utf8") + "\ncreateApp");

function open(db = {}) {
    const calls = [];
    const cancelled = [];
    const sdk = {
        ui: require("./ui.cjs"),
        dictionary: {lookup: word => calls.push(word)},
        tasks: {cancel: id => cancelled.push(id)},
        store: {
            get: (key, fallback) => structuredClone(db[key] ?? fallback),
            set: (key, value) => { db[key] = structuredClone(value); }
        }
    };
    const app = factory(sdk);
    app.onStart({});
    const send = event => {
        const answer = app.onEvent(event);
        app.render();
        return answer;
    };
    const tap = id => send({type: "action", id});
    const type = word => {
        for (const letter of word) {
            if (letter === " ") tap("space");
            else tap(app.render().children[1].items.find(item => item.label === letter).id);
        }
    };
    const result = (value, code, taskId = calls.length) =>
        send({type: "result", taskId, value, ok: !code, error: {code}});
    const text = () => JSON.stringify(app.render());
    return {calls, cancelled, tap, send, type, result, text, sdk, view: app.render};
}

test("StarDict uses local lookup only and English keyboard edits are bounded", () => {
    const manifest = JSON.parse(fs.readFileSync(path.join(dir, "manifest.json")));
    assert.deepEqual(manifest.origins, []);
    assert.deepEqual(manifest.permissions.required, ["dictionary.read"]);
    const d = open();
    d.tap("find");
    assert.equal(d.calls.length, 0);
    assert.match(d.text(), /正文/);
    d.type("a".repeat(52));
    d.tap("find");
    assert.equal(d.calls[0].length, 32);
    d.result(null, "NOT_FOUND");
    assert.match(d.text(), /未找到词条/);
    d.tap("clear");
    d.type("don't  give-upx");
    d.tap("erase");
    d.tap("find");
    assert.equal(d.calls[1], "don't give-up");
    d.result("继续努力");
    assert.match(d.text(), /继续努力/);
});

test("dictionary history is ordered, unique, paginated and cleared only on confirmation", () => {
    const db = {};
    const d = open(db);
    for (const word of "abcdefghijklmnopqr") {
        d.type(word);
        d.tap("find");
        d.result("entry");
        d.tap("new");
    }
    assert.equal(db.history.length, 16);
    const restored = open(db);
    restored.tap("history");
    assert.equal(restored.view().pager.total, 2);
    restored.tap("next");
    restored.tap("recent.8");
    assert.equal(restored.calls[0], "j");
    restored.result("definition");
    assert.equal(db.history[0], "j");
    assert.equal(db.history.length, 16);
    restored.tap("new");
    restored.tap("history");
    restored.tap("forget");
    restored.tap("recent.0");
    assert.equal(restored.calls.length, 1);
    restored.send({type: "back"});
    assert.equal(db.history.length, 16);
    restored.tap("forget");
    restored.tap("confirm");
    assert.deepEqual(db.history, []);
});

test("cancelled lookup ignores late definitions, invalid data and IO never add history", () => {
    const db = {};
    const d = open(db);
    d.type("water");
    d.tap("find");
    assert.equal(d.send({type: "back"}), true);
    assert.deepEqual(d.cancelled, [1]);
    d.tap("find");
    d.result("stale", null, 1);
    assert.doesNotMatch(d.text(), /stale/);
    d.result(null, "IO");
    assert.match(d.text(), /词库读取失败/);
    assert.equal(db.history, undefined);
    d.tap("find");
    d.result(null, "INVALID");
    assert.equal(db.history, undefined);
});

test("definition paging preserves surrogate pairs and failed storage leaves definitions visible", () => {
    const d = open();
    d.sdk.store.set = () => { throw new Error("IO"); };
    d.type("example");
    d.tap("find");
    const value = ("山水之间𠮷" + "a".repeat(15)).repeat(25);
    d.result(value);
    assert.match(d.text(), /历史记录保存失败/);
    let rebuilt = "";
    for (let i = 0; i < d.view().pager.total; i++) {
        for (const row of d.view().children) {
            if (row.height === 72) {
                assert.ok(row.text.isWellFormed());
                rebuilt += row.text;
            }
        }
        d.send({type: "swipe", direction: "left"});
    }
    assert.equal(rebuilt, value);
});
