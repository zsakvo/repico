function createApp(sdk) {
    var ui = sdk.ui;
    var sources = ["中文维基", "起点", "刺猬猫", "豆瓣读书", "英文维基", "Open Library", "优书网", "番茄小说"];
    var source = 0;
    var choosing = false;
    var missing = false;
    var list = [];
    var cursor = null;
    var batch = -1;
    var applied = false;
    var book = null;
    var task = null;
    var phase = "";
    var pending = null;
    var generation = 0;
    var candidates = [];
    var index = 0;
    var status = "";
    var lastError = "";

    // The SDK engine does not implement encodeURIComponent.
    function encode(title) {
        var hex = "0123456789ABCDEF";
        var out = "";
        function byte(n) {
            out += "%" + hex.charAt(n >> 4) + hex.charAt(n & 15);
        }
        for (var i = 0; i < title.length; i++) {
            var n = title.charCodeAt(i);
            if (n >= 55296 && n <= 56319) {
                var low = title.charCodeAt(i + 1);
                if (low >= 56320 && low <= 57343) {
                    n = 65536 + (n - 55296) * 1024 + low - 56320;
                    i++;
                } else n = 65533;
            } else if (n >= 56320 && n <= 57343) n = 65533;
            if (n < 128) {
                if ((n >= 48 && n <= 57) || (n >= 65 && n <= 90) ||
                    (n >= 97 && n <= 122)) out += title.charAt(i);
                else byte(n);
            } else {
                if (n < 2048) byte(192 + (n >> 6));
                else {
                    if (n < 65536) byte(224 + (n >> 12));
                    else {
                        byte(240 + (n >> 18));
                        byte(128 + ((n >> 12) & 63));
                    }
                    byte(128 + ((n >> 6) & 63));
                }
                byte(128 + (n & 63));
            }
        }
        return out;
    }

    function search() {
        var term = encode(book.title);
        var url;
        var response = "json";
        if (source === 1) {
            url = "https://m.qidian.com/soushu/" + term + ".html";
            response = "text";
        } else if (source === 2) {
            url = "https://www.ciweimao.com/get-search-book-list/0-0-0-0-0-0/0/" + term + "/1";
            response = "text";
        } else if (source === 3) {
            url = "https://book.douban.com/j/subject_suggest?q=" + term;
        } else if (source === 5) {
            url = "https://openlibrary.org/search.json?title=" + term + "&fields=title,cover_i&limit=8";
        } else if (source === 6) {
            url = "https://www.youshu.me/name/" + term;
            response = "text";
        } else if (source === 7) {
            url = "https://fanqienovel.com/api/author/search/search_book/v1/?keyword=" + term + "&offset=0&limit=4";
        } else {
            url = "https://" + (source === 0 ? "zh" : "en") + ".wikipedia.org/w/api.php" +
                "?action=query&format=json&formatversion=2&generator=search&gsrlimit=8&gsrsearch=" +
                term + "&prop=pageimages&piprop=thumbnail&pithumbsize=480&pilicense=any";
        }
        var options = {url: url, method: "GET", response: response};
        if (source === 3) options.referer = "https://book.douban.com/";
        return sdk.net.request(options);
    }

    function add(url, title) {
        if (candidates.length >= 4 || url.length > 768) return;
        for (var i = 0; i < candidates.length; i++) {
            if (candidates[i].url === url) return;
        }
        var label = typeof title === "string" && title ? title : "候选 " + (candidates.length + 1);
        candidates.push({url: url, label: label});
    }

    function parse(data) {
        var match;
        var i;
        if (source === 1 || source === 2) {
            if (typeof data !== "string") throw new Error();
            var pattern = source === 1 ?
                /bookcover\.yuewen\.com\/qdbimg\/349573\/([0-9]+)\/180/g :
                /https:\/\/e1\.kuangxiangit\.com\/uploads\/allimg\/[a-zA-Z0-9_\/-]+\.jpg/g;
            while (candidates.length < 4 && (match = pattern.exec(data))) {
                add(source === 1 ? "https://" + match[0] : match[0]);
            }
        } else if (source === 3) {
            if (!Array.isArray(data)) throw new Error();
            for (i = 0; i < data.length && candidates.length < 4; i++) {
                var row = data[i];
                if (row && typeof row.pic === "string" &&
                    /^https:\/\/img[1239]\.doubanio\.com\/view\/subject\/[sml]\/public\/[a-zA-Z0-9_-]+\.jpg$/.test(row.pic)) {
                    add(row.pic.replace(/\/subject\/[sml]\//, "/subject/m/"), row.title);
                }
            }
        } else if (source === 5) {
            if (!data || !Array.isArray(data.docs)) throw new Error();
            for (i = 0; i < data.docs.length && candidates.length < 4; i++) {
                var doc = data.docs[i];
                if (doc && typeof doc.cover_i === "number" && doc.cover_i > 0 && doc.cover_i % 1 === 0) {
                    add("https://covers.openlibrary.org/b/id/" + doc.cover_i + "-M.jpg?default=false", doc.title);
                }
            }
        } else if (source === 6 || source === 7) {
            // Accept only known HTTPS image origins, even when a site returns an HTML challenge.
            var body = source === 6 ? data : JSON.stringify(data);
            var img = source === 7 ?
                /https:\/\/p[369]-novel-sign\.byteimg\.com\/novel-pic\/[a-zA-Z0-9._~:%&?=+-]+/g :
                /https:\/\/bookcover\.yuewen\.com\/qdbimg\/349573\/[0-9]+\/180/g;
            while (candidates.length < 4 && (match = img.exec(body))) add(match[0]);
        } else {
            if (!data || data.error) throw new Error();
            var pages = data.query && data.query.pages;
            if (!Array.isArray(pages)) return;
            pages.sort(function (a, b) { return a.index - b.index; });
            for (i = 0; i < pages.length && candidates.length < 4; i++) {
                var thumb = pages[i].thumbnail;
                if (thumb && typeof thumb.source === "string" &&
                    /^https:\/\/upload\.wikimedia\.org\/wikipedia\/[^?]+\.(jpg|jpeg|png)(\?|$)/i.test(thumb.source)) {
                    add(thumb.source, pages[i].title);
                }
            }
        }
    }

    function describe(error) {
        var code = error && error.code;
        var messages = {
            OFFLINE: "网络未连接", TIMEOUT: "请求超时", DENIED: "未获授权",
            NO_SPACE: "存储空间不足", STALE: "请重新选书", MEDIA_GONE: "存储卡已移除",
            CANCELLED: "已取消", LIMIT: "内容超过限制", UNSUPPORTED: "设备暂不支持",
            BUSY: "设备忙", IO: "读写失败", HTTP: "网站返回错误"
        };
        if (code === "HTTP" && error.status) return "网站返回 " + error.status;
        return messages[code] || "无法处理此来源";
    }

    function next() {
        if (index < candidates.length) {
            run("image");
        } else {
            status = lastError || (candidates.length ? "点按图片，确认更换封面" : "没有可用图片，请切换来源");
        }
    }

    function failed(step, error) {
        task = null;
        phase = "";
        status = describe(error);
        if (source === 5 && error && error.code === "DENIED") status = "图片重定向未获授权，请切换来源";
        if (source === 7 && error && error.code === "INVALID") status = "番茄未返回可用数据，请切换来源";
        var code = error && error.code;
        if ((step === "image" || step === "preview") &&
            (code === "INVALID" || code === "LIMIT" || (code === "HTTP" && error.status === 404))) {
            candidates[index].error = status;
            lastError = status + "，可选择其他图片";
            index++;
            next();
        }
    }

    function run(step, input) {
        phase = step;
        try {
            if (step === "missing") {
                status = "读取缺少封面的图书";
                task = sdk.library.list({limit: 6, missingCover: true, cursor: cursor});
            } else if (step === "pick") {
                status = "正在选书";
                task = sdk.library.pick();
            } else if (step === "connect") {
                status = "正在联网";
                task = sdk.net.connect();
            } else if (step === "search") {
                status = "搜索中";
                task = search();
            } else if (step === "image") {
                status = "加载图片 " + (index + 1) + " / " + candidates.length;
                var options = {url: candidates[index].url, method: "GET", response: "stream"};
                if (source === 3) options.referer = "https://book.douban.com/";
                task = sdk.net.request(options);
            } else if (step === "preview") {
                task = sdk.assets.preview(input, {width: 256, height: 256});
            } else if (step === "apply") {
                status = "等待确认更换";
                task = sdk.assets.applyCover(book.book, input);
            }
        } catch (e) {
            failed(step, e);
        }
    }

    function replace(step, image) {
        if (step !== "apply") {
            generation++;
            applied = false;
            candidates = [];
            index = 0;
            lastError = "";
        }
        if (step === "pick" || step === "home") {
            book = null;
            batch = -1;
            missing = false;
            list = [];
            cursor = null;
        }
        if (task !== null) {
            // Only one foreground request can run. Wait even if cancellation races a result.
            pending = {step: step, image: image};
            status = "正在停止加载";
            try { sdk.tasks.cancel(task); } catch (e) {}
        } else if (step === "home") status = "";
        else run(step, image);
    }

    function finish(event) {
        if (task === null || task !== event.taskId) return;
        var step = phase;
        phase = "";
        task = null;
        if (pending) {
            var request = pending;
            pending = null;
            if (request.step === "home") status = "";
            else run(request.step, request.image);
            return;
        }
        if (!event.ok) {
            failed(step, event.error);
            return;
        }
        var value = event.value;
        if (step === "missing") {
            if (!value || !Array.isArray(value.items)) return failed(step, {code: "INVALID"});
            cursor = value.nextCursor || null;
            list = [];
            for (var i = 0; i < value.items.length; i++) {
                var item = value.items[i];
                if (item && item.book && item.title) list.push(item);
            }
            status = list.length ? "点选一本，或逐本确认本页图书" : "未发现缺少封面的图书";
        } else if (step === "pick") {
            if (!value || !value.book || typeof value.title !== "string" || !value.title) {
                status = "此书没有可用书名或句柄";
                return;
            }
            book = value;
            replace("connect");
        } else if (step === "connect") run("search");
        else if (step === "search") {
            try { parse(value); }
            catch (e) { status = "来源格式已变化，请切换来源"; return; }
            next();
        } else if (step === "image") run("preview", value);
        else if (step === "preview") {
            candidates[index++].image = value;
            next();
        } else if (step === "apply") {
            applied = true;
            status = "封面已更换";
        }
    }

    function startList(reset) {
        if (reset) cursor = null;
        missing = true;
        book = null;
        batch = -1;
        list = [];
        replace("missing");
    }

    function advance() {
        if (batch + 1 >= list.length) return startList(true);
        batch++;
        book = list[batch];
        replace("connect");
    }

    function handle(event) {
        if (event.type === "result") return finish(event);
        if (phase === "apply" || (pending && pending.step === "apply")) return true;
        var id = event.type === "action" ? event.id : "";
        var i;
        if (choosing) {
            if (event.type === "back") choosing = false;
            for (i = 0; i < sources.length; i++) {
                if (id !== "src." + i) continue;
                choosing = false;
                source = i;
                if (book) replace("connect");
                else if (!missing) status = "";
            }
            return true;
        }
        if (event.type === "back") {
            if (!book && task === null && !missing) return false;
            if (book && missing) startList(true);
            else replace("home");
            return true;
        }
        if (pending || !id) return;
        if (id === "source") {
            choosing = true;
            return;
        }
        if (id === "pick" && !missing) return replace("pick");
        if (!book) {
            if (task !== null) return;
            if (id === "missing") return startList(true);
            if (id === "more" && cursor) return startList(false);
            if (id === "batch" && list.length) return advance();
            for (i = 0; i < list.length; i++) {
                if (id === "book." + generation + "." + i) {
                    book = list[i];
                    return replace("connect");
                }
            }
            return;
        }
        if (id === "advance" && batch >= 0) return advance();
        if (id === "list" && missing) return startList(true);
        if (id === "retry") return replace("connect");
        if (applied) return;
        for (i = 0; i < candidates.length; i++) {
            if (id === "pick." + generation + "." + i && candidates[i].image) {
                return replace("apply", candidates[i].image);
            }
        }
    }

    function render() {
        var children = [];
        var footer = [];
        var page = {layout: "plain", title: "获取封面", children: children, footer: footer};
        var locked = phase === "apply" || !!pending;
        var i;
        if (book) {
            children.push(ui.text((batch < 0 ? "" : (batch + 1) + " / " + list.length + "    ") +
                book.title, {style: "subtitle", height: 64}));
            children.push(ui.button("source", "来源    " + sources[source] + "    更换", {disabled: locked}));
            var items = [];
            for (i = 0; i < 4; i++) {
                var candidate = candidates[i];
                if (candidate && candidate.image) {
                    items.push({id: "pick." + generation + "." + i, label: candidate.label,
                        image: candidate.image, disabled: locked || applied});
                } else {
                    var loading = task !== null && (!candidates.length || candidate);
                    items.push({label: candidate && candidate.error || (loading ? "加载中" : "暂无图片")});
                }
            }
            children.push(ui.grid({columns: 2, style: "image", rowHeight: 286, items: items}));
            if (!locked) {
                footer.push(ui.button("retry", "重新搜索"));
                if (batch >= 0) footer.push(ui.button("advance",
                    batch + 1 === list.length ? "返回列表" : applied ? "下一本" : "跳过本书", {primary: applied}));
                else footer.push(missing ? ui.button("list", "返回列表") : ui.button("pick", "另选一本"));
            }
        } else if (missing) {
            page.title = "缺少封面的图书";
            if (!task) {
                children.push(ui.button("source", "来源    " + sources[source] + "    更换"));
                var books = [];
                for (i = 0; i < list.length; i++) books.push({
                    id: "book." + generation + "." + i, title: list[i].title, detail: list[i].author || ""
                });
                if (books.length) children.push(ui.list({items: books}));
                footer.push(ui.button("missing", "刷新"));
                if (cursor) footer.push(ui.button("more", "下一页"));
                if (books.length) footer.push(ui.button("batch", "逐本选择", {primary: true}));
            }
        } else if (!task) {
            children.push(ui.text("按书名查找封面", {style: "title", height: 112}));
            children.push(ui.text("仅将所选书名发往当前来源，确认后替换", {style: "hint"}));
            children.push(ui.list({items: [
                {id: "source", title: "图片来源", detail: sources[source]},
                {id: "missing", title: "查找缺少封面的图书", detail: "按页筛选，逐本确认"}
            ]}));
            footer.push(ui.button("pick", "选择图书", {primary: true}));
        }
        if (status) children.push(ui.text(status, {style: "hint"}));
        if (choosing) {
            var options = [];
            var details = ["中文词条配图", "网络小说", "网络小说", "图书封面", "英文词条配图",
                "部分图片跳转可能被拒绝", "网站可能拒绝访问", "来源可能无响应"];
            for (i = 0; i < sources.length; i++) options.push({
                id: "src." + i, title: sources[i], detail: (i === source ? "当前  " : "") + details[i]
            });
            page.overlay = ui.sheet({title: "选择图片来源", items: options});
        }
        return ui.page(page);
    }

    return {onEvent: handle, render: render};
}
