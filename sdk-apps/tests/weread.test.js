const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");
const dir = path.join(__dirname, "../org.pico.weread");
const source = fs.readFileSync(path.join(dir, "main.js"), "utf8");
const manifest = JSON.parse(fs.readFileSync(path.join(dir, "manifest.json")));
const origin = "https://weread.qq.com";
const account = {ref: 1};

function launch(withTransport = true, db = {}) {
    const calls = [];
    const cancelled = [];
    let elapsed = 0;
    const transport = {
        encodeId: id => "id" + id,
        md5: text => "revision" + text.length,
        contentBody: (book, chapter, field, time) => JSON.stringify({book, chapter, field, time})
    };
    const factory = vm.runInNewContext(source + "\ncreateApp", {transport: withTransport ? transport : undefined});
    const submit = method => (...args) => {
        const id = calls.length + 1;
        if (method === "request") {
            assert.ok(manifest.origins.includes(new URL(args[0].url).origin));
            assert.equal(args[0].account, (args[0].url.endsWith("getLoginUid") || new URL(args[0].url).origin !== origin) ? undefined : account);
        }
        calls.push({method, id, args});
        return id;
    };
    const sdk = {
        ui: require("./ui.cjs"),
        assets: {preview: submit("preview")},
        store: {
            get: (key, fallback) => structuredClone(db[key] ?? fallback),
            set: (key, value) => { db[key] = structuredClone(value); }
        },
        clock: {monotonic: () => elapsed, now: () => ({timestamp: 1000, synced: true})},
        tasks: {delay: submit("delay"), cancel: id => { cancelled.push(id); return true; }},
        accounts: {open: submit("open"), clear: submit("clear")},
        net: {connect: submit("connect"), request: submit("request")},
        imports: {
            begin: submit("begin"), append: submit("append"), commit: submit("commit"),
            list: submit("list"), discard: submit("discard")
        }
    };
    const app = factory(sdk);
    app.onStart({});
    const send = event => {
        const result = app.onEvent(event);
        app.render();
        return result;
    };
    const last = () => calls.at(-1);
    const arg = () => last().args[0];
    const resolve = (value, error, taskId = last().id) => {
        if (last().method === "delay") elapsed += arg();
        send({type: "result", taskId, ok: !error, error, value});
    };
    const tap = id => send({type: "action", id});
    const back = () => send({type: "back"});
    const view = () => JSON.stringify(app.render());
    return {sdk, calls, last, arg, send, resolve, tap, back, view, cancelled};
}

function showQR() {
    const app = launch();
    app.resolve({account, authenticated: false});
    app.tap("login");
    assert.equal(app.last().method, "connect");
    app.resolve(true);
    assert.equal(app.arg().url, origin + "/api/auth/getLoginUid");
    app.resolve({data: {uid: "sample-uid_2"}});
    assert.match(app.view(), /web\/confirm\?uid=sample-uid_2/);
    assert.equal(app.last().method, "delay");
    assert.equal(app.arg(), 3000);
    return app;
}

function shelf(withTransport = true) {
    const app = launch(withTransport);
    app.resolve({account, authenticated: true});
    assert.equal(app.last().method, "connect");
    app.resolve(true);
    assert.equal(app.arg().url, origin + "/web/shelf/sync");
    const books = Array.from({length: 8}, (_, i) => ({bookId: 50 + i, title: "Title " + i, author: "Author"}));
    app.resolve({data: {group: {books}, extra: {books: [books[0]]}}});
    return app;
}

function book(withTransport = true) {
    const app = shelf(withTransport);
    app.tap("book.0");
    assert.equal(app.arg().url, origin + "/web/book/chapterInfos");
    assert.equal(app.arg().body.bookIds[0], "50");
    app.resolve({data: [
        {bookId: 99, chapters: [{chapterUid: 1, title: "Wrong book", wordCount: 10}]},
        {bookId: "50", sections: [{chapters: [
            {chapterUid: 7, title: "Start", wordCount: 33},
            {chapterUid: "8", title: "End", wordCount: 101}
        ]}]}
    ]});
    assert.match(app.view(), /Start/);
    assert.match(app.view(), /End/);
    assert.doesNotMatch(app.view(), /Wrong book/);
    return app;
}

test("WeRead restricts login to its HTTPS origin and opens a scoped account on startup", () => {
    assert.equal(manifest.id, "org.pico.weread");
    assert.ok(manifest.origins.includes(origin));
    assert.deepEqual(manifest.permissions.required, ["network", "account", "book.import"]);
    const a = launch();
    assert.equal(a.last().method, "open");
    assert.equal(a.arg().origin, origin);
    a.resolve(null, {code: "UNSUPPORTED"});
    assert.match(a.view(), /设备暂不支持/);
    assert.equal(a.calls.length, 1);
    assert.equal(a.back(), false);
});

test("QR sign-in polls only via filtered authentication and then syncs the shelf", () => {
    const a = showQR();
    a.resolve(null);
    assert.equal(a.arg().url, origin + "/api/auth/getLoginInfo?uid=sample-uid_2&otp=");
    assert.equal(a.arg().response, "auth");
    assert.equal(a.arg().auth.secretCookie, "wr_skey");
    a.resolve({authenticated: false});
    assert.equal(a.last().method, "delay");
    a.resolve(null);
    a.resolve({authenticated: true, persisted: false});
    assert.doesNotMatch(a.view(), /sample-uid_2/);
    assert.match(a.view(), /仅本次有效/);
    a.resolve(true);
    assert.equal(a.arg().url, origin + "/web/shelf/sync");
    a.resolve({books: []});
    assert.match(a.view(), /没有可显示/);
});

test("QR polling expires at two minutes, cancellation ignores late events", () => {
    const a = showQR();
    for (let i = 0; i < 40; i++) {
        a.resolve(null);
        a.resolve({authenticated: false});
    }
    assert.equal(a.calls.filter(c => c.method === "delay").length, 40);
    assert.match(a.view(), /二维码已过期/);
    const b = showQR();
    const old = b.last().id;
    assert.equal(b.back(), true);
    assert.deepEqual(b.cancelled, [old]);
    b.resolve(null, {code: "CANCELLED"});
    b.resolve(null, undefined, old);
    assert.match(b.view(), /扫码登录/);
    assert.equal(b.last().id, old);
});

test("existing session skips QR, supports pages, and requires confirmation before logout", () => {
    const a = shelf();
    assert.match(a.view(), /Title 0/);
    assert.doesNotMatch(a.view(), /Title 7/);
    a.send({type: "swipe", direction: "left"});
    assert.match(a.view(), /Title 7/);
    assert.doesNotMatch(a.view(), /Title 0/);
    a.tap("account");
    a.tap("signout");
    assert.equal(a.back(), true);
    assert.equal(a.back(), true);
    assert.match(a.view(), /Title 7/);
    a.tap("account");
    a.tap("signout");
    a.tap("confirm");
    assert.equal(a.last().method, "clear");
    a.resolve(true);
    assert.doesNotMatch(a.view(), /Title 7/);
});

test("expired credentials are cleared once, failures never prompt a reconnect loop", () => {
    for (const code of ["errcode", "errCode", "errorCode"]) {
        const a = launch();
        a.resolve({account, authenticated: true});
        a.resolve(true);
        a.resolve({[code]: -2012});
        assert.equal(a.last().method, "clear");
        a.resolve(true);
        assert.match(a.view(), /已失效/);
        assert.equal(a.calls.length, 4);
    }
    const b = shelf();
    b.tap("book.0");
    b.resolve(null, {code: "AUTH_REQUIRED"});
    assert.match(b.view(), /已失效/);
    assert.doesNotMatch(b.view(), /Title/);
});

test("EPUB import saves only a validated stream and requires a successful commit", () => {
    const a = book();
    a.tap("download");
    assert.equal(a.arg().format, "epub");
    assert.equal(a.arg().count, 1);
    assert.equal(a.arg().workId, "50");
    a.resolve({tx: "transaction", nextIndex: 0});
    assert.equal(a.arg().field, "psvts");
    const reader = a.arg().url;
    a.resolve("field");
    assert.equal(a.arg().response, "stream");
    assert.equal(a.arg().referer, reader);
    assert.equal(a.arg().body.field, "field");
    a.send({type: "progress", taskId: a.last().id, completed: 2048, total: null});
    assert.match(a.view(), /2 KB/);
    a.resolve("opaque-stream");
    assert.equal(a.last().method, "append");
    assert.equal(a.last().args[1].content, "opaque-stream");
    assert.equal(a.last().args[1].index, 0);
    a.resolve({nextIndex: 1});
    assert.equal(a.last().method, "commit");
    assert.doesNotMatch(a.view(), /已下载至/);
    a.resolve({bookId: "local"});
    assert.match(a.view(), /已下载至本地书架/);
});

test("unsupported transport, invalid content and expired streams never become local books", () => {
    const disabled = book(false);
    assert.doesNotMatch(disabled.view(), /下载到本地/);
    disabled.tap("download");
    assert.equal(disabled.last().method, "request");
    const a = book();
    a.tap("download");
    a.resolve({tx: "tx", nextIndex: 0});
    a.resolve(42);
    a.resolve("stream");
    a.resolve(null, {code: "INVALID"});
    assert.match(a.view(), /未取得/);
    assert.equal(a.last().method, "append");
    a.tap("download");
    a.resolve({tx: "tx", nextIndex: 0});
    a.resolve(null, {code: "HTTP", serviceCode: -2012});
    assert.equal(a.last().method, "clear");
});

test("confirmed checkpoints skip downloads, cancellation never commits a pending append", () => {
    const a = book();
    a.tap("download");
    a.resolve({tx: "tx", nextIndex: 1});
    assert.equal(a.last().method, "commit");
    a.resolve(null, {code: "NO_SPACE"});
    assert.match(a.view(), /空间不足/);
    const b = book();
    b.tap("download");
    b.resolve({tx: "tx", nextIndex: 0});
    b.resolve("field");
    b.resolve("stream");
    b.back();
    b.resolve({nextIndex: 1});
    assert.equal(b.last().method, "append");
    assert.match(b.view(), /已停止/);
});

test("checkpoint listing and removal require an explicit action on the chosen item", () => {
    const a = shelf();
    a.tap("local");
    assert.equal(a.last().method, "list");
    a.resolve({items: [{checkpoint: 17, workId: "50", title: "Unfinished", count: 1, nextIndex: 0}]});
    a.tap("item.0");
    assert.equal(a.last().method, "list");
    a.tap("discard");
    a.tap("confirm");
    assert.equal(a.arg(), 17);
    a.resolve(true);
    assert.equal(a.last().method, "list");
});

test("a successful authentication racing a cancelled scan releases the new credential", () => {
    const a = showQR();
    a.resolve(null);
    assert.equal(a.arg().response, "auth");
    a.back();
    a.resolve({authenticated: true, persisted: true});
    assert.equal(a.last().method, "clear");
    a.resolve(true);
    assert.match(a.view(), /已退出登录/);
    assert.ok(!a.calls.some(c => c.method === "request" && c.args[0].url.endsWith("/shelf/sync")));
});

test("account-scoped shelf cache preserves offline titles but never another account's records", () => {
    const db = {};
    const first = launch(true, db);
    first.resolve({account, authenticated: true, accountId: "A"});
    first.resolve(true);
    first.resolve({books: [{bookId: 11, title: "Private title", cover: origin + "/cover?a=token", progress: 37}]});
    assert.match(first.view(), /云端 37%/);
    assert.doesNotMatch(JSON.stringify(db), /token|ref/);
    const same = launch(true, db);
    same.resolve({account, authenticated: true, accountId: "A"});
    same.resolve(null, {code: "OFFLINE"});
    assert.match(same.view(), /Private title/);
    const other = launch(true, db);
    other.resolve({account, authenticated: true, accountId: "B"});
    other.resolve(null, {code: "OFFLINE"});
    assert.doesNotMatch(other.view(), /Private title/);
    same.tap("account");
    same.tap("clearCache");
    assert.equal(db.shelf, null);
});

test("WeRead artwork omits account credentials, page changes cancel old loads, chapter progress is read-only", () => {
    const a = launch();
    a.resolve({account, authenticated: true, accountId: "A"});
    a.resolve(true);
    a.resolve({books: Array.from({length: 9}, (_, i) => ({
        bookId: i + 1, title: "Book " + i, progress: {progress: 12, chapterUid: 9},
        cover: "https://cdn.weread.qq.com/" + i + ".png"
    }))});
    a.tap("covers");
    assert.equal(a.arg().account, undefined);
    assert.match(a.arg().url, /0.png/);
    const old = a.last().id;
    a.tap("next");
    assert.deepEqual(a.cancelled, [old]);
    a.resolve(null, {code: "CANCELLED"});
    assert.match(a.arg().url, /4.png/);
    a.resolve("stream");
    a.resolve("image");
    assert.match(a.view(), /image/);
    a.tap("book.4");
    a.resolve(null, {code: "CANCELLED"});
    assert.match(a.arg().url, /chapterInfos/);
    a.resolve({chapters: Array.from({length: 14}, (_, i) => ({
        chapterUid: i + 1, title: "Chapter " + (i + 1), wordCount: 100
    }))});
    assert.match(a.view(), /云端在读/);
    assert.match(a.view(), /Chapter 9/);
    assert.match(a.view(), /云端 12%/);
});
