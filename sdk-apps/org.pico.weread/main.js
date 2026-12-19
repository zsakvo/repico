function createApp(sdk) {
    var origin = "https://weread.qq.com";
    var ui = sdk.ui;
    var account = null;
    var accountId = "";
    var cached = false;
    var cacheIssue = false;
    var covers = false;
    var images = {};
    var loadingImage = false;
    var confirmLogout = false;
    var confirmDelete = false;
    var screen = "login";
    var task = null;
    var afterCancel = null;
    var status = "";
    var temporary = false;
    var uid = "";
    var deadline = 0;
    var attempts = 0;
    var books = [];
    var page = 0;
    var selected = null;
    var chapters = [];
    var chapterPage = 0;
    var pageSize = 7;
    var plan = null;
    var transfer = null;
    var checkpoints = [];
    var checkpointPage = 0;
    var checkpoint = null;

    function message(error) {
        var code = error && error.code;
        var messages = {
            UNSUPPORTED: "设备暂不支持此操作", DENIED: "未获授权",
            OFFLINE: "请检查网络后重试", TIMEOUT: "网络超时，请重试",
            AUTH_REQUIRED: "登录已失效，请重新登录", STALE: "内容已变化，请重新获取",
            BUSY: "设备忙，请稍后重试", LIMIT: "数据超过设备限制",
            NO_SPACE: "存储空间不足", IO: "读写失败，请检查存储卡",
            MEDIA_GONE: "存储卡已移除", CANCELLED: "已取消",
            INVALID: "无法识别服务返回的数据"
        };
        if (code === "HTTP") return "请求失败 " + (error.status || "HTTP");
        return messages[code] || "操作失败，请重试";
    }

    function clearCache() {
        if (!accountId || !sdk.store) return;
        try { sdk.store.set("shelf", null); }
        catch (e) { cacheIssue = true; }
    }

    function forget() {
        clearCache();
        accountId = "";
        cached = false;
        covers = false;
        images = {};
        loadingImage = false;
        confirmLogout = false;
        confirmDelete = false;
        page = 0;
        account = null;
        temporary = false;
        books = [];
        selected = null;
        chapters = [];
        plan = null;
        checkpoints = [];
        checkpoint = null;
        transfer = null;
        uid = "";
        screen = "login";
    }

    function expired() {
        var old = account;
        forget();
        run("正在清理过期登录", function () {
            return sdk.accounts.clear(old);
        }, function () {
            status = "登录已失效，请重新登录";
        });
    }

    function failed(error) {
        if (loadingImage) {
            loadingImage = false;
            status = "封面加载失败，仍可查看书目";
            return;
        }
        if (account && error && Number(error.serviceCode) === -2012) return expired();
        if (screen === "download") {
            screen = "book";
            transfer = null;
            if (error && error.code === "INVALID") {
                status = "未取得支持离线保存的完整 EPUB";
                return;
            }
        }
        if (error && error.code === "AUTH_REQUIRED") forget();
        if (screen === "qr") {
            uid = "";
            screen = "login";
        }
        status = message(error);
    }

    function run(stage, submit, done) {
        if (task) return;
        status = stage;
        try {
            task = {id: submit(), done: done};
        } catch (e) {
            failed(e);
        }
    }

    function cancel(next) {
        if (!task) return next();
        if (afterCancel) return;
        afterCancel = next;
        status = "正在取消";
        try { sdk.tasks.cancel(task.id); } catch (e) {}
    }

    function result(event) {
        if (!task || task.id !== event.taskId) return;
        var done = task.done;
        var next = afterCancel;
        task = null;
        afterCancel = null;
        status = "";
        if (next) {
            // A finished authentication may beat cancellation and already be stored.
            if (screen === "qr" && event.ok && event.value && event.value.authenticated === true) {
                uid = "";
                screen = "signout";
                return signOut();
            }
            if (!event.ok && event.error && (event.error.code === "AUTH_REQUIRED" ||
                Number(event.error.serviceCode) === -2012)) return failed(event.error);
            return next();
        }
        if (!event.ok) return failed(event.error);
        done(event.value);
    }

    function request(stage, options, done) {
        run(stage, function () { return sdk.net.request(options); }, function (value) {
            if (options.response === "json" && value) {
                var code = value.errCode || value.errcode || value.errorCode;
                if (Number(code) === -2012) return expired();
                if (code && Number(code) !== 0) return failed({code: "DENIED"});
            }
            done(value);
        });
    }

    function connect(done) {
        run("正在联网", function () { return sdk.net.connect(); }, done);
    }

    function openSession() {
        forget();
        run("正在检查登录状态", function () {
            return sdk.accounts.open({origin: origin});
        }, function (session) {
            if (!session || !session.account) return failed({code: "INVALID"});
            account = session.account;
            if (session.authenticated === true) {
                accountId = session.accountId || "";
                restoreCache();
                sync();
            }
        });
    }

    function signOut() {
        run("正在退出登录", function () { return sdk.accounts.clear(account); }, function () {
            forget();
            status = "已退出登录";
        });
    }

    function expire() {
        uid = "";
        screen = "login";
        status = "二维码已过期，请重新扫码";
    }

    function waitForScan() {
        if (attempts >= 40 || sdk.clock.monotonic() >= deadline) return expire();
        run("请用微信扫码并确认", function () {
            return sdk.tasks.delay(3000);
        }, function () {
            if (sdk.clock.monotonic() > deadline) return expire();
            attempts++;
            request("正在检查登录状态", {
                url: origin + "/api/auth/getLoginInfo?uid=" + uid + "&otp=",
                method: "GET", response: "auth", account: account,
                auth: {
                    idCookie: "wr_vid", secretCookie: "wr_skey",
                    idField: "webLoginVid", secretField: "accessToken"
                }
            }, function (auth) {
                if (!auth || typeof auth.authenticated !== "boolean") return failed({code: "INVALID"});
                if (!auth.authenticated) return waitForScan();
                temporary = auth.persisted === false;
                accountId = auth.accountId || "";
                uid = "";
                sync();
            });
        });
    }

    function login() {
        screen = "qr";
        uid = "";
        connect(function () {
            request("正在获取二维码", {
                url: origin + "/api/auth/getLoginUid", method: "GET", response: "json"
            }, function (data) {
                var value = data && (data.uid || (data.data && data.data.uid));
                if (typeof value !== "string" || !/^[a-zA-Z0-9._~=-]+$/.test(value) || value.length > 200) {
                    return failed({code: "INVALID"});
                }
                uid = value;
                attempts = 0;
                deadline = sdk.clock.monotonic() + 120000;
                waitForScan();
            });
        });
    }

    // Only follow book records of the selected work. Do not retain the response tree.
    function visit(value, depth, fn) {
        if (!value || typeof value !== "object" || depth > 12) return;
        if (fn(value) === false) return;
        var keys = Object.keys(value);
        for (var i = 0; i < keys.length; i++) {
            visit(value[keys[i]], depth + 1, fn);
        }
    }

    function key(id) {
        if (typeof id !== "string" && typeof id !== "number") return "";
        id = String(id);
        return id.length <= 96 && /^[a-zA-Z0-9._-]+$/.test(id) ? id : "";
    }

    function label(value) {
        if (typeof value !== "string") return "";
        var text = value.replace(/[\x00-\x1f]/g, " ");
        if (text.length <= 30) return text;
        var n = text.charCodeAt(29);
        return text.slice(0, n >= 55296 && n <= 56319 ? 29 : 30) + "…";
    }

    function art(url) {
        if (typeof url !== "string" || url.length > 512) return "";
        var allowed = /^https:\/\/(weread-1258476243\.file\.myqcloud\.com|cdn\.weread\.qq\.com|rescdn\.qqmail\.com|weread\.qq\.com)\/[a-zA-Z0-9_./~%+-]+$/;
        return allowed.test(url) ? url : "";
    }

    function restoreCache() {
        if (!accountId || !sdk.store) return;
        try {
            var saved = sdk.store.get("shelf", null);
            if (!saved || saved.owner !== accountId || !Array.isArray(saved.items)) return;
            var valid = [];
            for (var i = 0; i < saved.items.length; i++) {
                var item = saved.items[i];
                if (!item || !key(item.id) || !label(item.title)) continue;
                valid.push({id: key(item.id), title: label(item.title), author: label(item.author),
                    cover: art(item.cover), progress: label(item.progress), position: key(item.position)});
            }
            books = valid;
            cached = !!books.length;
        } catch (e) { cacheIssue = true; }
    }

    function saveCache() {
        if (!accountId || temporary || !sdk.store) return;
        // Titles and non-secret artwork paths only. Session handles never enter storage.
        try {
            sdk.store.set("shelf", {owner: accountId, items: books.slice(0, 72)});
            cacheIssue = false;
        } catch (e) { cacheIssue = true; }
    }

    function cloud(book) {
        var data = book.progress && typeof book.progress === "object" ? book.progress : book;
        var percent = data.progress;
        if (typeof percent === "number" && percent >= 0 && percent <= 100) {
            return "云端 " + Math.floor(percent) + "%";
        }
        return data.chapterUid ? "云端有章节记录" : "";
    }

    function loadImages(index) {
        var end = Math.min(books.length, (page + 1) * 4);
        while (index < end && !books[index].cover) index++;
        if (index >= end) {
            loadingImage = false;
            status = "";
            return;
        }
        loadingImage = true;
        request("正在加载书封", {
            url: books[index].cover, method: "GET", response: "stream"
        }, function (stream) {
            run("正在生成缩略图", function () {
                return sdk.assets.preview(stream, {width: 192, height: 256});
            }, function (image) {
                images["b" + index] = image;
                loadImages(index + 1);
            });
        });
    }

    function showCovers() {
        images = {};
        if (covers) loadImages(page * 4);
    }

    function sync() {
        screen = "shelf";
        connect(function () {
            request("正在同步书架", {
                url: origin + "/web/shelf/sync", method: "GET", response: "json", account: account
            }, function (data) {
                var found = false;
                var seen = {};
                var records = [];
                visit(data, 0, function (node) {
                    if (!Array.isArray(node.books)) return;
                    found = true;
                    for (var i = 0; i < node.books.length; i++) {
                        var book = node.books[i];
                        var id = book && key(book.bookId);
                        if (!id || seen["b" + id] || !label(book.title)) continue;
                        seen["b" + id] = true;
                        var position = key(book.chapterUid || (book.progress && book.progress.chapterUid));
                        records.push({id: id, title: label(book.title), author: label(book.author),
                            cover: art(book.cover), progress: cloud(book), position: position});
                    }
                });
                if (!found) return failed({code: "INVALID"});
                books = records;
                page = 0;
                cached = false;
                saveCache();
                if (!books.length) status = "书架中没有可显示的图书";
                else showCovers();
            });
        });
    }

    function loadBook(book) {
        selected = book;
        chapters = [];
        plan = null;
        chapterPage = 0;
        screen = "book";
        request("正在获取章节", {
            url: origin + "/web/book/chapterInfos", method: "POST", response: "json",
            account: account, body: {bookIds: [book.id]}
        }, function (data) {
            var seen = {};
            visit(data, 0, function (node) {
                if (node.bookId !== undefined && key(node.bookId) !== book.id) return false;
                var id = key(node.chapterUid);
                if (!id || seen["c" + id] || !label(node.title)) return;
                seen["c" + id] = true;
                chapters.push({uid: id, title: label(node.title), wordCount: node.wordCount});
            });
            for (var i = 0; i < chapters.length; i++) {
                if (book.position === chapters[i].uid) chapterPage = Math.floor(i / pageSize);
            }
            if (!chapters.length) status = "未取得目录，请重试";
            else {
                plan = planDownload(book);
                if (!plan) status = "本书暂不支持离线下载";
            }
        });
    }

    function planDownload(book) {
        if (typeof transport === "undefined" || !transport || !transport.md5 ||
            !transport.encodeId || !transport.contentBody) return null;
        var parts = [];
        for (var i = 0; i < chapters.length; i++) {
            var chapter = chapters[i];
            if (typeof chapter.wordCount !== "number" || chapter.wordCount < 0 ||
                chapter.wordCount % 1 !== 0) return null;
            parts.push(chapter.uid + ":" + chapter.wordCount);
        }
        try {
            var chapterId = chapters[0].uid;
            var reader = origin + "/web/reader/" + transport.encodeId(book.id) +
                "k" + transport.encodeId(chapterId);
            var revision = transport.md5(parts.join("|"));
            if (!revision) return null;
            return {reader: reader, chapterId: chapterId, revision: revision};
        } catch (e) {
            return null;
        }
    }

    function finishImport(bookId) {
        transfer = null;
        screen = "book";
        if (!bookId) return failed({code: "INVALID"});
        status = "已下载至本地书架";
    }

    function commit() {
        transfer.committing = true;
        run("正在保存到本地书架", function () {
            return sdk.imports.commit(transfer.tx);
        }, function (result) {
            finishImport(result && result.bookId);
        });
    }

    function importFile(stream) {
        run("正在校验 EPUB", function () {
            return sdk.imports.append(transfer.tx, {
                index: 0, uid: plan.chapterId, title: selected.title, content: stream
            });
        }, function (result) {
            if (!result || result.nextIndex !== 1) return failed({code: "INVALID"});
            commit();
        });
    }

    function fetchFile() {
        request("正在获取阅读页", {
            url: plan.reader, method: "GET", response: "field", field: "psvts", account: account
        }, function (value) {
            var body;
            try {
                if (!(typeof value === "number" || (typeof value === "string" && value.length))) {
                    return failed({code: "INVALID"});
                }
                var now = sdk.clock.now();
                if (!now.synced || !now.timestamp) {
                    transfer = null;
                    screen = "book";
                    status = "请先校准系统时间";
                    return;
                }
                body = JSON.parse(transport.contentBody(selected.id, plan.chapterId, value, now.timestamp));
            } catch (e) {
                return failed({code: "INVALID"});
            }
            request("正在请求完整 EPUB", {
                url: origin + "/web/book/chapter/e_0", referer: plan.reader,
                method: "POST", response: "stream", body: body, account: account
            }, importFile);
        });
    }

    function download() {
        screen = "download";
        transfer = {committing: false};
        run("正在检查本地记录", function () {
            return sdk.imports.begin({
                account: account, origin: origin, workId: selected.id, title: selected.title,
                revision: plan.revision, count: 1, format: "epub"
            });
        }, function (result) {
            if (result && result.bookId) return finishImport(result.bookId);
            if (!result || !result.tx || (result.nextIndex !== 0 && result.nextIndex !== 1)) {
                return failed({code: "INVALID"});
            }
            transfer.tx = result.tx;
            if (result.nextIndex === 1) commit();
            else fetchFile();
        });
    }

    function stopDownload() {
        if (transfer && !transfer.committing) {
            cancel(function () {
                transfer = null;
                screen = "book";
                status = "已停止下载";
            });
        }
    }

    function listLocal() {
        confirmDelete = false;
        screen = "local";
        checkpointPage = 0;
        checkpoints = [];
        run("正在读取下载记录", function () {
            return sdk.imports.list({origin: origin, account: account});
        }, function (data) {
            if (!data || !Array.isArray(data.items)) return failed({code: "INVALID"});
            checkpoints = data.items;
            if (!checkpoints.length) status = "没有未完成的下载";
        });
    }

    function removeLocal() {
        run("正在删除断点", function () {
            return sdk.imports.discard(checkpoint.checkpoint);
        }, listLocal);
    }

    function goShelf() {
        screen = "shelf";
        selected = null;
        chapters = [];
        plan = null;
        checkpoints = [];
        checkpoint = null;
        status = "";
    }

    function leaveLogin() {
        screen = "login";
        uid = "";
        status = "";
    }

    function back() {
        if (confirmLogout) confirmLogout = false;
        else if (confirmDelete) confirmDelete = false;
        else if (screen === "account") goShelf();
        else if (screen === "download") stopDownload();
        else if (screen === "qr") cancel(leaveLogin);
        else if (screen === "book" || screen === "local") cancel(goShelf);
        else if (screen === "signout" && !task) goShelf();
        else if (screen === "discard" && !task) {
            screen = "local";
            status = "";
        } else if (screen === "shelf" || screen === "login") return false;
        return true;
    }

    function changePage(delta) {
        function clamp(current, count) {
            return Math.max(0, Math.min(current + delta, Math.ceil(count / pageSize) - 1));
        }
        if (screen === "shelf") {
            var old = page;
            page = Math.max(0, Math.min(page + delta, Math.ceil(books.length / (covers ? 4 : pageSize)) - 1));
            if (old !== page) showCovers();
        }
        if (screen === "book") chapterPage = clamp(chapterPage, chapters.length);
        if (screen === "local") checkpointPage = clamp(checkpointPage, checkpoints.length);
    }

    function handle(event) {
        if (event.type === "result") return result(event);
        if (event.type === "progress" && task && event.taskId === task.id && !afterCancel &&
            screen === "download" && !transfer.committing) {
            status = "已下载 " + Math.floor(event.completed / 1024) + " KB";
            if (event.total > 0) status += " / " + Math.ceil(event.total / 1024) + " KB";
            return;
        }
        if (event.type === "back") return back();
        if (event.type === "action" && event.id === "back") return back();
        if (loadingImage && task && (event.type === "action" || event.type === "swipe")) {
            cancel(function () {
                loadingImage = false;
                handle(event);
            });
            return;
        }
        if (task) return;
        if (confirmLogout || confirmDelete) {
            if (event.type === "action" && event.id === "confirm") {
                if (confirmLogout) {
                    confirmLogout = false;
                    signOut();
                } else {
                    confirmDelete = false;
                    removeLocal();
                }
            }
            return;
        }
        if (event.type === "swipe") {
            if (event.direction === "left") changePage(1);
            if (event.direction === "right") changePage(-1);
            return;
        }
        if (event.type !== "action") return false;
        var id = event.id;
        if (id === "prev") return changePage(-1);
        if (id === "next") return changePage(1);
        var i;
        if (screen === "login") {
            if (id === "session" && !account) openSession();
            if (id === "login" && account) login();
        } else if (screen === "shelf") {
            if (id === "sync") return sync();
            if (id === "local") return listLocal();
            if (id === "account") {
                screen = "account";
                status = "";
                return;
            }
            if (id === "rows" || id === "covers") {
                var first = page * (covers ? 4 : pageSize);
                covers = id === "covers";
                page = Math.floor(first / (covers ? 4 : pageSize));
                return showCovers();
            }
            var size = covers ? 4 : pageSize;
            for (i = page * size; i < books.length && i < (page + 1) * size; i++) {
                if (id === "book." + i) return loadBook(books[i]);
            }
        } else if (screen === "account") {
            if (id === "signout") confirmLogout = true;
            if (id === "clearCache") {
                cacheIssue = false;
                clearCache();
                if (cached) {
                    books = [];
                    cached = false;
                    page = 0;
                }
                status = cacheIssue ? "缓存清除失败" : "已清除书架缓存";
            }
        } else if (screen === "book") {
            if (id === "reload") return loadBook(selected);
            if (id === "download" && plan) return download();
        } else if (screen === "signout" && id === "confirm") signOut();
        else if (screen === "local") {
            if (id === "refresh") return listLocal();
            for (i = checkpointPage * pageSize; i < checkpoints.length && i < (checkpointPage + 1) * pageSize; i++) {
                if (id === "item." + i) {
                    checkpoint = checkpoints[i];
                    screen = "discard";
                    status = "";
                    return;
                }
            }
        } else if (screen === "discard") {
            if (id === "discard") confirmDelete = true;
            if (id === "resume") {
                for (i = 0; i < books.length; i++) {
                    if (books[i].id === String(checkpoint.workId)) return loadBook(books[i]);
                }
                status = "请先同步包含该书的书架";
            }
        }
    }

    function pagination(spec, current, count, size) {
        if (count > size) spec.pager = ui.pager({
            page: current + 1, total: Math.ceil(count / size), prev: "prev", next: "next"
        });
    }

    function render() {
        var rows = [];
        var footer = [];
        var spec = {title: "微信读书", layout: "plain", children: rows, footer: footer};
        var items = [];
        var i;
        if (screen === "login") {
            if (!task) {
                rows.push(ui.emptyState({title: "登录后查看微信读书书架", detail: "账号授权由设备管理"}));
                footer.push(account ? ui.button("login", "扫码登录", {primary: true}) :
                    ui.button("session", "重新检查账号"));
            }
        } else if (screen === "qr") {
            if (uid) {
                rows.push(ui.qr(origin + "/web/confirm?uid=" + uid));
                rows.push(ui.text("二维码两分钟内有效", {style: "hint"}));
            }
            if (!afterCancel) footer.push(ui.button("back", "取消登录"));
        } else if (screen === "shelf") {
            spec.title = "微信读书 · 书架";
            var size = covers ? 4 : pageSize;
            if (temporary) rows.push(ui.text("登录未保存，仅本次有效", {style: "hint"}));
            if (cached) rows.push(ui.text("上次同步的书目，最多 72 本", {style: "hint"}));
            if (cacheIssue && !cached) rows.push(ui.text("书架缓存读写失败", {style: "hint"}));
            if (!task || loadingImage || cached) {
                rows.push(ui.tabs({selected: covers ? "covers" : "rows", items: [
                    {id: "rows", label: "列表"}, {id: "covers", label: "封面"}
                ]}));
                for (i = page * size; i < books.length && i < (page + 1) * size; i++) {
                    var book = books[i];
                    if (covers) {
                        var tile = {id: "book." + i, label: book.title};
                        if (images["b" + i]) tile.image = images["b" + i];
                        items.push(tile);
                    } else items.push({
                        id: "book." + i, title: book.title, detail: book.author + "   " + book.progress
                    });
                }
                if (items.length) {
                    rows.push(covers ? ui.grid({style: "image", columns: 2, items: items, rowHeight: 280}) :
                        ui.list({items: items, rowHeight: 80}));
                    pagination(spec, page, books.length, size);
                }
                if (!task || loadingImage) {
                    footer.push(ui.button("account", "账号"));
                    footer.push(ui.button("local", "下载记录"));
                    footer.push(ui.button("sync", "同步书架", {primary: true}));
                }
            }
        } else if (screen === "account") {
            spec.title = "账号管理";
            rows.push(ui.text(temporary ? "仅本次登录" : "已登录微信读书", {style: "title", height: 112}));
            rows.push(ui.text("当前书架 " + books.length + " 本，云端进度只读", {style: "hint"}));
            if (!task) {
                rows.push(ui.button("clearCache", "清除书架缓存"));
                rows.push(ui.button("signout", "退出登录或更换账号"));
                footer.push(ui.button("back", "返回书架"));
            }
        } else if (screen === "signout") {
            if (!task) footer.push(ui.button("confirm", "重试退出登录"));
        } else if (screen === "book") {
            spec.title = "章节目录";
            rows.push(ui.text(selected.title, {style: "subtitle"}));
            rows.push(ui.text(selected.progress || "暂无云端阅读进度", {style: "hint"}));
            if (!task) {
                for (i = chapterPage * pageSize; i < chapters.length && i < (chapterPage + 1) * pageSize; i++) {
                    var chapter = chapters[i];
                    var words = chapter.wordCount;
                    var detail = typeof words === "number" && words > 0 ? words + " 字" : "";
                    if (selected.position === chapter.uid) detail = "云端在读    " + detail;
                    items.push({title: (i + 1) + "  " + chapter.title, detail: detail});
                }
                if (items.length) rows.push(ui.list({items: items, rowHeight: 86}));
                pagination(spec, chapterPage, chapters.length, pageSize);
                footer.push(ui.button("reload", "重新获取目录"));
                if (plan) footer.push(ui.button("download", "下载到本地", {primary: true}));
            }
        } else if (screen === "download") {
            spec.title = "下载到本地";
            rows.push(ui.text(selected.title, {style: "title", height: 112}));
            rows.push(ui.text("仅保存服务授权提供的完整 EPUB", {style: "hint"}));
            if (!transfer.committing && !afterCancel) footer.push(ui.button("back", "停止下载"));
        } else if (screen === "local") {
            spec.title = "未完成下载";
            if (!task) {
                for (i = checkpointPage * pageSize; i < checkpoints.length && i < (checkpointPage + 1) * pageSize; i++) {
                    var item = checkpoints[i];
                    items.push({id: "item." + i, title: label(item.title), detail: item.nextIndex + " / " + item.count});
                }
                if (items.length) rows.push(ui.list({items: items, rowHeight: 92}));
                pagination(spec, checkpointPage, checkpoints.length, pageSize);
                footer.push(ui.button("back", "返回书架"));
                footer.push(ui.button("refresh", "刷新记录"));
            }
        } else if (screen === "discard") {
            spec.title = "下载记录";
            rows.push(ui.text(label(checkpoint.title), {style: "title", height: 112}));
            if (checkpoint.count > 0) rows.push(ui.progress({
                value: Math.min(1, Math.max(0, checkpoint.nextIndex / checkpoint.count)),
                label: checkpoint.nextIndex + " / " + checkpoint.count
            }));
            if (!task) {
                footer.push(ui.button("discard", "删除断点"));
                footer.push(ui.button("resume", "返回书目", {primary: true}));
            }
        }
        if (status) rows.push(ui.text(status, {style: "hint"}));
        if (confirmLogout || confirmDelete) spec.overlay = ui.confirm({
            title: confirmLogout ? "退出登录" : "删除断点",
            message: confirmLogout ? "清除此设备上的登录信息和缓存？" : "删除断点后需要重新下载",
            cancel: ui.button("back", "取消"), confirm: ui.button("confirm", "确定")
        });
        return ui.page(spec);
    }

    return {onStart: openSession, onEvent: handle, render: render};
}
