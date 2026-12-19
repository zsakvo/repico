const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

function file(name, fileName) {
    return fs.readFileSync(path.join(__dirname, "..", "org.pico." + name, fileName), "utf8");
}

function launch(name, db = {}) {
    const calls = [];
    const cancellations = [];
    const manifest = JSON.parse(file(name, "manifest.json"));
    let sequence = 0;
    function request(method) {
        return (...params) => {
            if (method === "request") {
                assert.equal(params[0].method, "GET");
                assert.ok(manifest.origins.includes(new URL(params[0].url).origin));
            }
            calls.push({method, params, id: ++sequence});
            return sequence;
        };
    }
    const sdk = {
        ui: require("./ui.cjs"),
        device: {info: request("info"), refresh: request("refresh")},
        fonts: {list: request("fontList"), preview: request("fontPreview"), apply: request("fontApply"), remove: request("fontRemove")},
        clock: {now: () => ({synced: true})},
        store: {
            get: (key, fallback) => structuredClone(key in db ? db[key] : fallback),
            set: (key, value) => { db[key] = structuredClone(value); }
        },
        tasks: {cancel: id => { cancellations.push(id); return true; }},
        library: {pick: request("pick"), list: request("missing")},
        net: {connect: request("connect"), request: request("request")},
        assets: {preview: request("preview"), applyCover: request("apply"), installFont: request("install")}
    };
    const factory = vm.runInNewContext(file(name, "main.js") + "\ncreateApp", {encodeURIComponent: undefined});
    const app = factory(sdk);
    if (app.onStart) app.onStart({});
    const view = () => app.render().children;
    const labels = () => JSON.stringify(app.render());
    const send = event => {
        const result = app.onEvent(event);
        app.render();
        return result;
    };
    const tap = id => send({type: "action", id});
    const back = () => send({type: "back"});
    const latest = () => calls.at(-1);
    function resolve(value, error, taskId = latest().id) {
        send({type: "result", ok: !error, taskId, value, error});
    }
    return {sdk, db, view, labels, send, tap, back, calls, latest, resolve, cancellations};
}

test("five non-account manifests and initial renders", () => {
    for (const name of ["hello", "go", "tiles", "covers", "fonts"]) {
        const manifest = JSON.parse(file(name, "manifest.json"));
        assert.equal(manifest.id, "org.pico." + name);
        assert.equal(manifest.sdk, 1);
        const app = launch(name);
        const before = structuredClone(app.db);
        assert.equal(app.labels(), app.labels());
        assert.deepEqual(before, app.db);
        assert.equal(app.calls.length, 0);
        assert.equal(app.back(), false);
    }
});

test("hello retains the last committed count on write failure", () => {
    const app = launch("hello");
    app.tap("hello");
    app.sdk.store.set = () => { throw {code: "IO"}; };
    app.tap("hello");
    assert.match(app.labels(), /保存失败/);
    assert.match(launch("hello", app.db).labels(), /1 次/);
});

test("2048 merges each pair once, only spawns after a move, restores scores", () => {
    for (const [direction, line] of Object.entries({
        left: [0, 1, 2, 3], right: [3, 2, 1, 0], up: [0, 4, 8, 12], down: [12, 8, 4, 0]
    })) {
        const cells = Array(16).fill(0);
        line.forEach(i => { cells[i] = 2; });
        const db = {game: {cells, score: 0, best: 0}};
        const app = launch("tiles", db);
        app.tap(direction);
        assert.equal(db.game.score, 8);
        assert.equal(db.game.cells[line[0]], 4);
        assert.equal(db.game.cells[line[1]], 4);
        assert.equal(db.game.cells.filter(Boolean).length, 3);
        app.tap("reset");
        assert.equal(app.back(), true);
        const reloaded = launch("tiles", db);
        assert.match(reloaded.labels(), /得分 8/);
        reloaded.tap("reset");
        reloaded.tap("confirm");
        assert.equal(db.game.score, 0);
        assert.equal(db.game.best, 8);
    }
    const board = [2,4].concat(Array(14).fill(0));
    const app = launch("tiles", {game: {cells: board, score: 0, best: 0}});
    app.tap("left");
    assert.deepEqual(app.db.game.cells, board);
});

test("2048 detects game over, winning tiles, malformed storage and failed writes", () => {
    const game = {cells: [2,4,2,4,4,2,4,2,2,4,2,4,4,2,4,2], score: 0, best: 0};
    assert.match(launch("tiles", {game}).labels(), /本局结束/);
    game.cells[0] = game.cells[1] = 1024;
    const app = launch("tiles", {game});
    app.sdk.store.set = () => { throw {code: "NO_SPACE"}; };
    app.tap("left");
    assert.match(app.labels(), /已达成 2048/);
    assert.match(app.labels(), /尚未保存/);
    assert.equal(game.score, 0);
    game.cells[0] = 3;
    assert.match(launch("tiles", {game}).labels(), /存档异常/);
});

test("gomoku recognizes horizontal, vertical and both diagonals, supports undo after reload", () => {
    for (const line of [[0,1,3,4,2], [0,11,22,33,44], [0,12,24,36,48], [4,14,24,34,44]]) {
        const app = launch("go");
        line.forEach((i, k) => {
            app.tap("p." + i);
            app.tap("place");
            app.tap("p." + (110 + k));
            app.tap("place");
        });
        assert.equal(app.db.moves.length, 9);
        assert.match(app.labels(), /黑方胜/);
        const loaded = launch("go", app.db);
        assert.match(loaded.labels(), /黑方胜/);
        loaded.tap("undo");
        assert.match(loaded.labels(), /黑方落子/);
        loaded.tap("reset");
        assert.equal(loaded.back(), true);
        assert.equal(app.db.moves.length, 8);
        loaded.tap("reset");
        loaded.tap("confirm");
        assert.deepEqual(app.db.moves, []);
    }
});

test("gomoku does not wrap edges and detects white wins", () => {
    const app = launch("go", {moves: [8,100,9,101,10,102,11,103,12]});
    assert.match(app.labels(), /白方落子/);
    app.tap("p.104");
    app.tap("place");
    assert.match(app.labels(), /白方胜/);
});

function pick() {
    const app = launch("covers");
    app.tap("pick");
    assert.equal(app.latest().method, "pick");
    app.resolve({book: "book", title: "三体 A&𠮷"});
    assert.equal(app.view()[2].items.length, 4);
    assert.equal(app.latest().method, "connect");
    app.resolve(true);
    assert.ok(app.latest().params[0].url.includes(encodeURIComponent("三体 A&𠮷")));
    return app;
}

function wiki(count) {
    const pages = Array.from({length: count}, (_, index) => ({
        index, title: "Title " + index,
        thumbnail: {source: "https://upload.wikimedia.org/wikipedia/zh/" + index + ".jpg"}
    }));
    pages.reverse();
    return {query: {pages}};
}

test("cover retrieval is serialized, bounded to four and waits for approval", () => {
    const app = pick();
    app.resolve(wiki(8));
    for (let i = 0; i < 4; i++) {
        assert.equal(app.latest().params[0].response, "stream");
        app.resolve("stream" + i);
        assert.equal(app.latest().method, "preview");
        assert.equal(app.latest().params[0], "stream" + i);
        app.resolve("img" + i);
    }
    const cells = app.view()[2].items;
    assert.equal(cells[3].label, "Title 3");
    app.tap(cells[2].id);
    assert.equal(app.latest().method, "apply");
    assert.deepEqual(app.latest().params, ["book", "img2"]);
    assert.doesNotMatch(app.labels(), /已更换/);
    app.resolve(null, {code: "DENIED"});
    assert.match(app.labels(), /未获授权/);
    app.tap(cells[2].id);
    app.resolve(true);
    assert.match(app.labels(), /封面已更换/);
    assert.equal(app.back(), true);
    assert.equal(app.back(), false);
});

test("switching discards racing responses and stale button ids", () => {
    const app = pick();
    app.resolve(wiki(2));
    app.resolve("stream");
    app.resolve("image");
    const stale = app.view()[2].items[0].id;
    const taskId = app.latest().id;
    app.tap("source");
    app.tap("src.1");
    assert.deepEqual(app.cancellations, [taskId]);
    app.resolve("late stream");
    assert.equal(app.latest().method, "connect");
    app.resolve(true);
    assert.equal(app.latest().params[0].response, "text");
    app.resolve('<img data-src="//bookcover.yuewen.com/qdbimg/349573/123/180">');
    app.resolve("new stream");
    app.resolve("new image");
    app.resolve("late stream", null, taskId);
    app.tap(stale);
    assert.equal(app.latest().method, "preview");
    assert.equal(app.view()[2].items[0].image, "new image");
});

test("cover searches reject unknown hosts and handle synchronous failures", () => {
    const app = pick();
    app.resolve({query: {pages: [{thumbnail: {source: "https://example.com/fake.jpg"}}]}});
    assert.match(app.labels(), /没有可用/);
    app.tap("source");
    app.tap("src.1");
    app.resolve(null, {code: "TIMEOUT"});
    app.tap("source");
    app.tap("src.2");
    app.resolve(true);
    app.resolve('<img src="https://e1.kuangxiangit.com/uploads/allimg/c000000/abc-123.jpg">');
    assert.equal(app.latest().params[0].response, "stream");
    app.resolve(null, {code: "LIMIT"});
    app.tap("source");
    app.tap("src.3");
    app.resolve(true);
    assert.equal(app.latest().params[0].referer,"https://book.douban.com/");
    app.resolve([{pic: "https://img3.doubanio.com/view/subject/s/public/s2768378.jpg"}]);
    assert.match(app.latest().params[0].url, /subject\/m\/public/);
    assert.equal(app.latest().params[0].referer,"https://book.douban.com/");
    app.resolve(null, {code: "HTTP", status: 418});
    assert.match(app.labels(), /418/);
    app.sdk.net.connect = () => { throw {code: "UNSUPPORTED"}; };
    app.tap("retry");
    assert.match(app.labels(), /暂不支持/);
});

test("choosing an early preview stops the next download before applying", () => {
    const app = pick();
    app.resolve(wiki(4));
    app.resolve("stream");
    app.resolve("img");
    app.tap(app.view()[2].items[0].id);
    app.resolve(null, {code: "CANCELLED"});
    assert.equal(app.latest().method, "apply");
    assert.equal(app.back(), true);
    app.resolve(true);
    assert.match(app.labels(), /已更换/);
});

test("font installation uses only opaque streams and reports true task outcomes", () => {
    const app = launch("fonts");
    app.tap("font.0");
    app.resolve(true);
    assert.equal(app.latest().params[0].response, "stream");
    assert.match(app.latest().params[0].url, /\.ttf$/);
    app.send({type: "progress", taskId: app.latest().id, completed: 4096, total: null});
    assert.match(app.labels(), /4 KB/);
    app.tap("cancel");
    app.resolve("stream");
    assert.equal(app.latest().method, "request");
    app.tap("font.1");
    app.resolve(true);
    app.resolve("stream2");
    assert.equal(app.latest().method, "install");
    assert.equal(app.latest().params[0], "stream2");
    app.resolve(null, {code: "DENIED"});
    assert.match(app.labels(), /未获授权/);
    app.tap("font.2");
    app.resolve(true);
    app.resolve("stream3");
    app.tap("cancel");
    app.resolve({fontId: "abc"});
    assert.match(app.labels(), /已安装/);
});

test("swipes move tiles and cannot dismiss or pass through the reset dialog", () => {
    for (const direction of ["left", "right", "up", "down"]) {
        const db = {game: {cells: Array(16).fill(2), score: 0, best: 0}};
        const app = launch("tiles", db);
        app.tap("reset");
        app.send({type: "swipe", direction});
        assert.equal(db.game.score, 0);
        assert.equal(app.back(), true);
        app.send({type: "swipe", direction});
        assert.equal(db.game.score, 32);
    }
});

test("gomoku protects unreadable history until a reset is confirmed", () => {
    const db = {moves: [1, 1]};
    const app = launch("go", db);
    assert.match(app.labels(), /无法恢复/);
    app.tap("p.4");
    app.tap("reset");
    app.back();
    assert.deepEqual(db.moves, [1, 1]);
    db.moves = [0, 5];
    app.tap("reload");
    assert.match(app.labels(), /已下 2 手/);
});

test("gomoku requires a separate placement at all 121 intersections, including double taps", () => {
    const a = launch("go");
    for (let i = 0; i < 121; i++) {
        a.tap("p." + i);
        assert.equal(a.view()[1].items[i].selected, true);
        a.tap("p." + i);
        a.tap("place");
        assert.equal(a.db.moves, undefined);
    }
    a.tap("p.60");
    assert.equal(a.back(), true);
    a.tap("place");
    assert.equal(a.db.moves, undefined);
    a.tap("p.60");
    a.tap("place");
    assert.equal(a.view()[1].items[60].marked, true);
    a.tap("mode");
    a.tap("p.61");
    a.tap("place");
    assert.deepEqual(a.db.moves, [60]);
    a.tap("confirm");
    a.tap("p.60");
    a.tap("place");
    assert.equal(a.db.moves.machine, true);
    assert.equal(a.db.moves.moves.length, 2);
    assert.ok(a.db.moves.moves[1] !== 60);
    a.tap("undo");
    assert.equal(a.db.moves.moves.length, 0);
});

test("gomoku highlights the whole winning line and machine blocks a four", () => {
    const a = launch("go", {moves: [0, 11, 1, 12, 2, 13, 3, 14, 4]});
    assert.equal(a.view()[1].items.filter(cell => cell.win).length, 5);
    a.tap("undo");
    assert.equal(a.view()[1].items.filter(cell => cell.win).length, 0);
    const b = launch("go", {moves: {machine: true, moves: [0, 64, 1, 79, 2, 94]}});
    b.tap("p.3");
    b.tap("place");
    assert.equal(b.db.moves.moves.at(-1), 4);
});

test("2048 persists undo, step count and the 2048 milestone without losing the high score", () => {
    const cells = [1024, 1024].concat(Array(14).fill(0));
    const db = {game: {cells, best: 0, score: 0}};
    const a = launch("tiles", db);
    a.tap("left");
    assert.equal(db.game.steps, 1);
    const snapshot = structuredClone(db.game);
    for (const direction of ["left", "up", "right", "down"]) a.send({type: "swipe", direction});
    assert.deepEqual(db.game, snapshot);
    a.tap("continue");
    assert.equal(db.game.continued, true);
    const b = launch("tiles", db);
    b.tap("undo");
    assert.deepEqual(db.game.cells, cells);
    assert.equal(db.game.steps, 0);
    assert.equal(db.game.best, 2048);
    assert.equal(db.game.score, 0);
});

test("device diagnostics counts only distinct touch regions and leaves physical back test by button", () => {
    const a = launch("hello");
    a.tap("touch");
    for (let i = 0; i < 30; i++) {
        a.tap("touch." + i);
        a.tap("touch." + i);
    }
    a.tap("touch.30");
    assert.match(a.labels(), /30 \/ 30/);
    a.back();
    a.tap("keys");
    a.back();
    assert.match(a.labels(), /返回键测试/);
    a.tap("home");
    a.tap("gray");
    assert.deepEqual(Array.from(a.view()[0].items, item => item.shade), Array.from({length: 16}, (_, i) => i));
    a.tap("again");
    assert.equal(a.latest().method, "refresh");
    a.back();
    a.resolve(true);
    assert.doesNotMatch(a.labels(), /已请求刷新/);
    a.tap("self");
    a.resolve({sdTotal: 0});
    assert.match(a.labels(), /未检测到容量/);
    assert.match(a.labels(), /私有存储写入与回读/);
    a.back();
    a.tap("info");
    a.resolve({battery: 80, charging: true, uptimeMs: 60000, appCount: 6, fontCount: 3, bookCount: 1, heapFree: null});
    assert.match(a.labels(), /80%/);
});

test("font catalog categories, pages, protected fonts and explicit system or reading assignment", () => {
    const a = launch("fonts");
    a.tap("next");
    assert.match(a.labels(), /刘建毛草/);
    a.tap("cat.2");
    assert.doesNotMatch(a.labels(), /霞鹜文楷/);
    a.tap("manage");
    assert.equal(a.latest().method, "fontList");
    a.resolve({items: [
        {name: "默认", fontId: "a", reading: true, removable: false},
        {name: "宋体", fontId: "b", removable: true}
    ]});
    a.tap("local.0");
    a.tap("remove");
    assert.equal(a.latest().method, "fontList");
    a.back();
    a.tap("local.1");
    a.tap("preview");
    assert.equal(a.latest().method, "fontPreview");
    a.resolve(true);
    a.tap("system");
    assert.deepEqual(a.latest().params, ["b", "system"]);
    a.resolve(true);
    a.tap("reading");
    assert.deepEqual(a.latest().params, ["b", "reading"]);
    a.resolve(true);
    a.tap("remove");
    assert.equal(a.latest().method, "fontApply");
    a.back();
    a.tap("manage");
    a.resolve({items: [{name: "闲置", fontId: "z", removable: true}]});
    a.tap("local.0");
    a.tap("remove");
    assert.equal(a.latest().method, "fontRemove");
    a.resolve(null, {code: "DENIED"});
    assert.match(a.labels(), /未获授权/);
});

test("missing-cover batches never apply to the next book without a new choice", () => {
    const a = launch("covers");
    a.tap("missing");
    assert.equal(a.latest().params[0].missingCover, true);
    a.resolve({items: [{book: "a", title: "A"}, {book: "b", title: "B"}], nextCursor: "n"});
    a.tap("batch");
    a.resolve(true);
    a.resolve(wiki(1));
    a.resolve("streamA");
    a.resolve("imageA");
    const old = a.view()[2].items[0].id;
    a.tap(old);
    assert.deepEqual(a.latest().params, ["a", "imageA"]);
    a.tap("advance");
    assert.equal(a.latest().method, "apply");
    a.resolve(true);
    a.tap(old);
    assert.equal(a.calls.filter(x => x.method === "apply").length, 1);
    a.tap("advance");
    a.resolve(true);
    a.resolve(wiki(1));
    a.resolve("streamB");
    a.resolve("imageB");
    a.tap(old);
    assert.equal(a.latest().method, "preview");
    a.tap(a.view()[2].items[0].id);
    assert.deepEqual(a.latest().params, ["b", "imageB"]);
});

test("all source actions are isolated from underlying clicks and Open Library accepts only cover IDs", () => {
    const a = launch("covers");
    a.tap("source");
    a.tap("pick");
    assert.equal(a.calls.length, 0);
    a.tap("src.5");
    a.tap("pick");
    a.resolve({book: "b", title: "book"});
    a.resolve(true);
    assert.equal(new URL(a.latest().params[0].url).hostname, "openlibrary.org");
    a.resolve({docs: [{cover_i: "abc"}, {cover_i: 9157544, title: "title"}]});
    assert.equal(a.latest().params[0].url, "https://covers.openlibrary.org/b/id/9157544-M.jpg?default=false");
    a.resolve(null, {code: "DENIED"});
    assert.match(a.labels(), /重定向未获授权/);
});
