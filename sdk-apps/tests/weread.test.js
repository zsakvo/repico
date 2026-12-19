const assert = require("node:assert/strict");
const crypto = require("node:crypto");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");
const dir = path.join(__dirname, "../org.pico.weread");
const librarySource = fs.readFileSync(path.join(dir, "library.js"), "utf8");
const source = fs.readFileSync(path.join(dir, "main.js"), "utf8");
const manifest = JSON.parse(fs.readFileSync(path.join(dir, "manifest.json")));
const origin = "https://weread.qq.com";
const account = {ref: 1};

const realTransport = vm.runInNewContext(librarySource + "\ntransport");

function encodeShards(plain, parts = 3) {
    const raw = Buffer.from(plain, "utf8");
    const b64 = raw.toString("base64").replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
    const buf = Buffer.from(b64, "ascii");
    const n = buf.length;
    if (n >= 11) {
        const tailLen = Math.min(4, Math.floor((n + 9) / 10));
        const pos = realTransport.swapPositions(n, buf, n - tailLen, tailLen);
        assert.ok(pos && pos.length > 0 && pos.length % 2 === 0);
        for (let pair = 2; pair <= pos.length; pair += 2) {
            for (let delta = 0; delta <= 1; delta++) {
                const a = pos[pair - 1] + delta;
                const b = pos[pair - 2] + delta;
                if (a < n && b < n) {
                    const tmp = buf[a];
                    buf[a] = buf[b];
                    buf[b] = tmp;
                }
            }
        }
    } else if (n >= 4) {
        [buf[0], buf[2]] = [buf[2], buf[0]];
        [buf[1], buf[3]] = [buf[3], buf[1]];
    }
    const joined = Buffer.concat([Buffer.from("X", "ascii"), buf]);
    const total = joined.length;
    const shards = [];
    for (let i = 0; i < parts; i++) {
        const start = Math.floor(i * total / parts);
        const end = Math.floor((i + 1) * total / parts);
        const slice = joined.subarray(start, end);
        const md5 = crypto.createHash("md5").update(slice).digest("hex").toUpperCase();
        shards.push(md5 + slice.toString("ascii"));
    }
    return shards;
}

function launch(withTransport = true, db = {}) {
    const calls = [];
    const cancelled = [];
    let elapsed = 0;
    const factory = vm.runInNewContext(
        (withTransport ? librarySource + "\n" : "") + source + "\ncreateApp",
        {}
    );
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
        clock: {monotonic: () => elapsed, now: () => ({timestamp: 1609459200000, synced: true})},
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
            {chapterUid: 7, chapterIdx: 1, title: "Start", wordCount: 33},
            {chapterUid: "8", chapterIdx: 2, title: "End", wordCount: 101}
        ]}]}
    ]});
    assert.match(app.view(), /Start/);
    assert.match(app.view(), /End/);
    assert.doesNotMatch(app.view(), /Wrong book/);
    return app;
}

test("Glint protocol vectors: encodeId, contentBody, swapPositions, decodeShards, xhtmlToText, normalizeTxt, headings", () => {
    assert.equal(realTransport.encodeId("31415926"), "e993277071df5e76e99867f");
    assert.equal(realTransport.encodeId("FAKE_DOC_ID"), "70542891646414b455f444f435f4944d5a");
    assert.equal(realTransport.encodeId("MP_WXS_abc"), "6f542c8144d505f5758535f616263229");
    assert.equal(
        realTransport.contentBody("31415926", "7", "fixture-ticket-a", 1609459200000, () => 123 / 10000),
        '{"b":"e993277071df5e76e99867f","c":"8f132430178f14e45fce0f7","r":15129,"ct":1609459200,' +
        '"ps":"fixture-ticket-a","pc":"0a3329307997d700g010146","sc":1,"prevChapter":"false","st":0,"s":"78808fd0"}'
    );
    const tail = Buffer.from("Test", "ascii");
    assert.deepEqual(Array.from(realTransport.swapPositions(8192, tail, 0, 4)), [5392, 3925, 5381, 3815, 5137, 1374]);
    assert.deepEqual(Array.from(realTransport.swapPositions(10, null, 0, 0)), [0, 2]);
    assert.equal(realTransport.swapPositions(3, null, 0, 0), null);

    // 2-part and 3-part shard round-trips and tamper detection.
    for (const sample of ["abc", "Hello, 世界!", "中文段落".repeat(400)]) {
        for (const parts of [2, 3]) {
            const shards = encodeShards(sample, parts);
            assert.equal(realTransport.decodeShards(shards), sample);
            const bad = shards.slice();
            bad[0] = bad[0].slice(0, -1) + (bad[0].endsWith("A") ? "B" : "A");
            assert.equal(realTransport.decodeShards(bad), null);
        }
    }

    // Exact wr_xhtml_to_text vector from glint-reader/components/weread/host/test_core.c.
    const xhtml =
        '<?xml version="1.0" encoding="utf-8"?><!DOCTYPE html><html xmlns="x"><head><title>书名</title>' +
        '<style>p{}</style></head><body>\n  <h2 id="t">标题一</h2>\n\n  <p class="zw">第一段<em>强调</em>文字&amp;符号&lt;t&gt;' +
        '&#20013;&#x6587;&nbsp;&hellip;&unknown; 结束</p>\n  <ul><li>条目一</li><li>条目<b>二</b></li></ul>\n' +
        '  <p>行一<br/>行二</p>\n  <p><img src="a.png"/>图后</p>\n  <p><ruby>汉<rt>hàn</rt></ruby>字<script>bad()' +
        '</script></p>\n  <div class="qqreader-footnote">注1内容</div>\n  <!-- 注释 -->\n</body></html>';
    const expectedXhtml =
        "标题一\n" +
        "　　第一段强调文字&符号<t>中文…&unknown; 结束\n" +
        "　　· 条目一\n" +
        "　　· 条目二\n" +
        "　　行一\n" +
        "行二\n" +
        "　　［图片］图后\n" +
        "　　汉字\n" +
        "　　注1内容\n";
    assert.equal(realTransport.xhtmlToText(xhtml), expectedXhtml);

    // Exact wr_txt_normalize vector.
    assert.equal(
        realTransport.normalizeTxt("\ufeff第一行\r\n\r\n　　第二行  \n\n第三行\r第四行\n   \n"),
        "第一行\n　　第二行\n第三行\n第四行\n"
    );

    // Chapter heading rules and repeated-title deduplication.
    assert.equal(realTransport.makeHeading("楔子", 1, 1), "楔子");
    assert.equal(realTransport.makeHeading("第一回 甄士隐", 1, 1), "第一回 甄士隐");
    assert.equal(realTransport.makeHeading("甄士隐梦幻识通灵", 1, 1), "第1章 甄士隐梦幻识通灵");
    assert.equal(realTransport.stripRepeatedTitle("甄士隐梦幻识通灵", "甄士隐梦幻识通灵\n　　正文\n"), "　　正文\n");
    assert.equal(realTransport.stripRepeatedTitle("其他标题", "　　正文\n"), "　　正文\n");
});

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

test("chapter TXT import decodes published e_0/e_1/e_3 shards, handles {} refresh, TXT meta and t_0/t_1 fallback", () => {
    const a = book();
    a.tap("download");
    assert.equal(a.arg().format, "txt");
    assert.equal(a.arg().count, 2);
    assert.equal(a.arg().workId, "50");
    assert.equal(a.arg().author, "Author");
    a.resolve({tx: "transaction", nextIndex: 0});
    assert.equal(a.arg().field, "psvts");
    a.resolve("ticket_one");

    // Chapter 0: e_0 returns {}, triggering a single psvts refresh, then e_0/e_1/e_3 XHTML shards.
    assert.match(a.arg().url, /\/chapter\/e_0$/);
    assert.equal(a.arg().response, "text");
    a.resolve("{}");
    assert.equal(a.arg().field, "psvts");
    a.resolve("ticket_two");
    const [e0, e1, e3] = encodeShards("<html><body><h2>Start</h2><p>第一段正文。</p></body></html>", 3);
    assert.match(a.arg().url, /\/chapter\/e_0$/);
    a.resolve(e0);
    assert.match(a.arg().url, /\/chapter\/e_1$/);
    a.resolve(e1);
    assert.match(a.arg().url, /\/chapter\/e_3$/);
    a.resolve(e3);
    assert.equal(a.last().method, "append");
    assert.equal(a.last().args[1].index, 0);
    assert.equal(a.last().args[1].title, "第1章 Start");
    assert.equal(a.last().args[1].text, "　　第一段正文。");
    a.resolve({nextIndex: 1});

    // Chapter 1: e_0 returns TXT meta with empty content -> falls back to t_0/t_1 shards.
    // Use a >8 KB chapter to exercise the stepped sdk.tasks.delay(1) decode path.
    assert.match(a.arg().url, /\/chapter\/e_0$/);
    a.resolve(JSON.stringify({bookId: "50", content: ""}));
    const bigLine = "　　第二章长段落测试文本，验证分段解码与零卡顿。\r\n";
    const [t0, t1] = encodeShards("\ufeffEnd\r\n" + bigLine.repeat(120), 2);
    assert.match(a.arg().url, /\/chapter\/t_0$/);
    a.resolve(t0);
    while (a.last().method === "delay") a.resolve(null);
    assert.match(a.arg().url, /\/chapter\/t_1$/);
    a.resolve(t1);
    let yields = 0;
    while (a.last().method === "delay") {
        yields++;
        a.resolve(null);
    }
    assert.ok(yields >= 2);
    assert.equal(a.last().method, "append");
    assert.equal(a.last().args[1].index, 1);
    assert.equal(a.last().args[1].title, "第2章 End");
    assert.equal(a.last().args[1].text.split("\n").length, 120);
    a.resolve({nextIndex: 2});

    assert.equal(a.last().method, "commit");
    assert.doesNotMatch(a.view(), /已下载至/);
    a.resolve({bookId: "local"});
    assert.match(a.view(), /已下载至本地书架/);
});

test("unavailable chapters (403 after refresh) get a placeholder, -2012 clears session, and disabled transport hides download", () => {
    const disabled = book(false);
    assert.doesNotMatch(disabled.view(), /下载到本地/);
    disabled.tap("download");
    assert.equal(disabled.last().method, "request");

    const a = book();
    a.tap("download");
    a.resolve({tx: "tx", nextIndex: 0});
    a.resolve("ticket1");
    // Chapter 0 gets HTTP 403 -> refreshes ticket -> gets 403 again -> placeholder written.
    a.resolve(null, {code: "DENIED", status: 403});
    assert.equal(a.arg().field, "psvts");
    a.resolve("ticket2");
    a.resolve(null, {code: "DENIED", status: 403});
    assert.equal(a.last().method, "append");
    assert.equal(a.last().args[1].text, "（本章暂无内容）");
    a.resolve({nextIndex: 1});
    // Chapter 1 gets TXT meta directly.
    a.resolve(JSON.stringify({bookId: "50", content: "正文内容\r\n"}));
    assert.equal(a.last().method, "append");
    assert.equal(a.last().args[1].text, "正文内容");
    a.resolve({nextIndex: 2});
    assert.equal(a.last().method, "commit");
    a.resolve({bookId: "local"});
    assert.match(a.view(), /已下载至本地书架（1 章暂无内容）/);

    // Session expiry during shard fetch clears account.
    const b = book();
    b.tap("download");
    b.resolve({tx: "tx", nextIndex: 0});
    b.resolve("ticket1");
    b.resolve(JSON.stringify({errCode: -2012}));
    assert.equal(b.last().method, "clear");
});

test("confirmed checkpoints resume or commit directly, cancellation never commits a pending append", () => {
    const a = book();
    a.tap("download");
    a.resolve({tx: "tx", nextIndex: 2});
    assert.equal(a.last().method, "commit");
    a.resolve(null, {code: "NO_SPACE"});
    assert.match(a.view(), /空间不足/);

    const b = book();
    b.tap("download");
    b.resolve({tx: "tx", nextIndex: 1});
    assert.equal(b.arg().field, "psvts");
    b.resolve("ticket");
    b.resolve(JSON.stringify({bookId: "50", content: "续传章节"}));
    assert.equal(b.last().method, "append");
    assert.equal(b.last().args[1].index, 1);
    b.back();
    b.resolve({nextIndex: 2});
    assert.equal(b.last().method, "append");
    assert.match(b.view(), /已停止/);
});

test("checkpoint listing and removal require an explicit action on the chosen item", () => {
    const a = shelf();
    a.tap("local");
    assert.equal(a.last().method, "list");
    a.resolve({items: [{checkpoint: 17, workId: "50", title: "Unfinished", count: 2, nextIndex: 1}]});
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

test("account-scoped shelf cache preserves offline titles and matches bookProgress array", () => {
    const db = {};
    const first = launch(true, db);
    first.resolve({account, authenticated: true, accountId: "A"});
    first.resolve(true);
    first.resolve({
        books: [{bookId: 11, title: "Private title", cover: origin + "/cover?a=token"}],
        bookProgress: [{bookId: "11", progress: 37, chapterUid: 4}]
    });
    assert.equal(JSON.parse(first.view()).children[1].items[0].progress, 37);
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
    assert.equal(JSON.parse(a.view()).children[0].items[0].progress, 12);
});

test("cover failure skips one image, keeps the chosen view, and still fits a full page", () => {
    const db = {};
    const books = Array.from({length: 13}, (_, i) => ({
        bookId: i + 1, title: "长书名".repeat(20), author: "作者", progress: i * 7,
        cover: "https://cdn.weread.qq.com/" + i + ".png"
    }));
    const a = launch(true, db);
    a.resolve({account, authenticated: true, accountId: "A"});
    a.resolve(true);
    a.resolve({books});
    assert.equal(JSON.parse(a.view()).children[1].items.length, 6);
    a.tap("covers");
    a.resolve(null, {code: "HTTP", status: 404});
    assert.match(a.arg().url, /1\.png$/);
    for (let i = 1; i < 4; i++) {
        a.resolve("stream" + i);
        a.resolve("image" + i);
    }
    const grid = JSON.parse(a.view()).children[1];
    assert.equal(grid.items.length, 4);
    assert.equal(grid.items[0].image, undefined);
    assert.equal(grid.items[3].image, "image3");
    const b = launch(true, db);
    b.resolve({account, authenticated: true, accountId: "A"});
    b.resolve(true);
    b.resolve({books});
    assert.equal(JSON.parse(b.view()).children[0].selected, "covers");
    b.tap("rows");
    b.resolve(null, {code: "CANCELLED"});
    assert.equal(JSON.parse(b.view()).children[0].selected, "rows");
});

test("chapter list retains pagination and supports chapters without wordCount", () => {
    const a = shelf();
    a.tap("book.0");
    a.resolve({chapters: Array.from({length: 16}, (_, i) => ({
        chapterUid: i + 1, title: "一段很长的章节标题".repeat(4)
    }))});
    const detail = JSON.parse(a.view());
    assert.equal(detail.pager.total, 3);
    assert.equal(detail.children.find(x => x.style === "chapters").items.length, 7);
    assert.match(a.view(), /下载到本地/);
});
