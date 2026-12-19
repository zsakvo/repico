function createApp(sdk) {
    var ui = sdk.ui;
    var letters = "abcdefghijklmnopqrstuvwxyz-'";
    var word = "";
    var screen = "input";
    var history = [];
    var lines = [];
    var page = 0;
    var task = null;
    var message = "";
    var confirming = false;
    var readable = true;
    var rowsPerPage = 8;

    function start() {
        try {
            var saved = sdk.store.get("history", []);
            if (!Array.isArray(saved)) throw new Error();
            for (var i = 0; i < saved.length && history.length < 16; i++) {
                if (typeof saved[i] === "string" && /^[a-z '-]+$/.test(saved[i]) &&
                    saved[i].length <= 32 && history.indexOf(saved[i]) < 0) history.push(saved[i]);
            }
        } catch (e) {
            readable = false;
            message = "历史记录无法读取，本次不保存";
        }
    }

    function save(list) {
        if (!readable) return;
        try {
            sdk.store.set("history", list);
            history = list;
        } catch (e) { message = "历史记录保存失败"; }
    }

    function lookup() {
        word = word.replace(/^ +| +$/g, "");
        if (!/[a-z]/.test(word)) {
            message = "请先输入英文单词";
            return;
        }
        screen = "input";
        message = "正在查词";
        try { task = sdk.dictionary.lookup(word); }
        catch (e) { fail(e); }
    }

    function fail(error) {
        var errors = {
            NOT_FOUND: "未找到词条，请检查拼写和本地词库",
            INVALID: "请输入有效的英文单词", IO: "词库读取失败，请检查存储卡",
            DENIED: "未获词典读取授权", UNSUPPORTED: "设备暂不支持查词",
            LIMIT: "词条超出设备限制"
        };
        message = errors[error.code] || "查词失败，请重试";
    }

    function split(text) {
        var line = "";
        var width = 0;
        var rows = [];
        for (var i = 0; i < text.length; i++) {
            var c = text.charAt(i);
            var n = text.charCodeAt(i);
            if (n >= 55296 && n <= 56319 && i + 1 < text.length) c += text.charAt(++i);
            var w = n < 128 ? 1 : 2;
            if (c === "\r") continue;
            if (c === "\n" || width + w > 32) {
                if (line) rows.push(line);
                line = "";
                width = 0;
                if (c === "\n") continue;
            }
            line += c === "\t" ? " " : c;
            width += w;
        }
        if (line) rows.push(line);
        return rows;
    }

    function result(event) {
        if (task === null || event.taskId !== task) return;
        task = null;
        if (!event.ok) return fail(event.error);
        lines = typeof event.value === "string" ? split(event.value) : [];
        if (!lines.length) return fail({code: "NOT_FOUND"});
        screen = "definition";
        page = 0;
        message = "";
        var recent = [word];
        for (var i = 0; i < history.length && recent.length < 16; i++) {
            if (history[i] !== word) recent.push(history[i]);
        }
        save(recent);
    }

    function handle(event) {
        if (event.type === "result") return result(event);
        var id = event.type === "action" ? event.id : "";
        if (event.type === "back" || id === "back") {
            if (confirming) confirming = false;
            else if (task !== null) {
                try { sdk.tasks.cancel(task); } catch (e) {}
                task = null;
                message = "";
            } else if (screen !== "input") {
                screen = "input";
                message = "";
                page = 0;
            } else return false;
            return true;
        }
        if (task !== null) return;
        if (confirming) {
            if (id === "confirm") {
                confirming = false;
                save([]);
                if (!history.length) screen = "input";
            }
            return;
        }
        if (event.type === "swipe") {
            if (event.direction === "left") id = "next";
            if (event.direction === "right") id = "prev";
        }
        var i;
        if (screen === "input") {
            if (id === "find") return lookup();
            if (id === "history" && history.length) {
                screen = "history";
                page = 0;
            } else if (id === "clear") word = "";
            else if (id === "erase") word = word.slice(0, -1);
            else if (id === "space" && word.length < 32 && word && !/ $/.test(word)) word += " ";
            else if (word.length < 32) {
                for (i = 0; i < letters.length; i++) if (id === "k." + i) word += letters.charAt(i);
            }
            message = "";
            return;
        }
        var count = screen === "history" ? history.length : lines.length;
        if (id === "next" && (page + 1) * rowsPerPage < count) page++;
        if (id === "prev" && page > 0) page--;
        if (screen === "history") {
            if (id === "forget") confirming = true;
            for (i = page * rowsPerPage; i < count && i < (page + 1) * rowsPerPage; i++) {
                if (id === "recent." + i) {
                    word = history[i];
                    return lookup();
                }
            }
        } else if (id === "new") {
            word = "";
            page = 0;
            screen = "input";
            message = "";
        }
    }

    function render() {
        var rows = [];
        var footer = [];
        var spec = {title: "离线词典", layout: "plain", children: rows, footer: footer};
        var items = [];
        var i;
        if (screen === "input") {
            rows.push(ui.text(word || "输入英文单词", {style: "title", height: 96}));
            if (task === null) {
                for (i = 0; i < letters.length; i++) items.push({id: "k." + i, label: letters.charAt(i)});
                rows.push(ui.grid({columns: 7, rowHeight: 96, items: items}));
                rows.push(ui.grid({columns: 3, items: [
                    {id: "clear", label: "清空"}, {id: "space", label: "空格"}, {id: "erase", label: "退格"}
                ]}));
                rows.push(ui.text("查中文词语，请在阅读正文中选字查词", {style: "hint"}));
                if (history.length) footer.push(ui.button("history", "查词历史"));
                footer.push(ui.button("find", "查词", {primary: true}));
            } else footer.push(ui.button("back", "取消"));
        } else {
            var recent = screen === "history";
            var count = recent ? history.length : lines.length;
            spec.title = recent ? "查词历史" : word;
            for (i = page * rowsPerPage; i < count && i < (page + 1) * rowsPerPage; i++) {
                if (recent) items.push({id: "recent." + i, title: history[i]});
                else rows.push(ui.text(lines[i], {height: 72}));
            }
            if (recent) rows.push(ui.list({items: items, rowHeight: 86}));
            if (count > rowsPerPage) spec.pager = ui.pager({
                page: page + 1, total: Math.ceil(count / rowsPerPage), prev: "prev", next: "next"
            });
            footer.push(ui.button("back", "返回"));
            footer.push(recent ? ui.button("forget", "清空历史") : ui.button("new", "继续查词"));
            if (confirming) spec.overlay = ui.confirm({
                title: "清空查词历史", message: "删除全部查词历史？",
                cancel: ui.button("back", "取消"), confirm: ui.button("confirm", "清空")
            });
        }
        if (message) rows.push(ui.text(message, {style: "hint"}));
        return ui.page(spec);
    }

    return {onStart: start, onEvent: handle, render: render};
}
