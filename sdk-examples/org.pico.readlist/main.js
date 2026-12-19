function createApp(sdk) {
    var ui = sdk.ui, rows = [], page = 0, selected = -1, task = 0;
    var message = "", confirm = false, blocked = false;
    function start() {
        try {
            var saved = sdk.store.get("list", []);
            if (!Array.isArray(saved) || saved.length > 100) throw Error();
            for (var i = 0; i < saved.length; i++) {
                var row = saved[i];
                if (!row || typeof row.id !== "string" || typeof row.title !== "string" ||
                    row.title.length > 80 || typeof row.done !== "boolean") throw Error();
            }
            rows = saved;
        } catch (e) { blocked = true; }
    }
    function save(next, index) {
        try { sdk.store.set("list", next); }
        catch (e) { message = "保存失败，已保留原清单"; return; }
        rows = next;
        message = "";
        confirm = false;
        selected = index;
        page = index < 0 ? Math.min(page, Math.floor(Math.max(0, rows.length - 1) / 7)) : Math.floor(index / 7);
    }
    function add(book) {
        if (!book || !book.bookId || typeof book.title !== "string") {
            message = "选书失败，请重试"; return;
        }
        for (var i = 0; i < rows.length; i++) {
            if (rows[i].id === book.bookId) {
                selected = i; page = Math.floor(i / 7); message = "已在清单中"; return;
            }
        }
        if (rows.length >= 100) { message = "清单已满，请移除已读书目"; return; }
        var title = book.title.replace(/[\r\n]/g, " ").slice(0, 80);
        if (/[\uD800-\uDBFF]$/.test(title)) title = title.slice(0, -1);
        save([{id:book.bookId, title:title || "未命名", done:false}].concat(rows), -1);
        if (!message) page = 0;
    }
    function event(e) {
        if (blocked) return false;
        if (task) {
            if (e.type === "result" && e.taskId === task) {
                task = 0;
                if (e.ok) add(e.value);
                else if (!e.error || e.error.code !== "CANCELLED") message = "无法选书，请重试";
            }
            return true;
        }
        if (e.type === "back" || (e.type === "action" && e.id === "back")) {
            message = "";
            if (confirm) confirm = false;
            else if (selected >= 0) selected = -1;
            else return false;
            return true;
        }
        var id = e.id;
        if (e.type === "swipe" && selected < 0) {
            id = e.direction === "left" ? "next" : e.direction === "right" ? "prev" : "";
        } else if (e.type !== "action") return false;
        message = "";
        if (selected < 0) {
            if (id === "add") {
                try { task = sdk.library.pick(); } catch (err) { message = "暂时无法选书"; }
            } else if (id === "next" && (page + 1) * 7 < rows.length) page++;
            else if (id === "prev" && page > 0) page--;
            else if (/^item[0-9]+$/.test(id)) {
                var index = Number(id.slice(4));
                if (index < rows.length && Math.floor(index / 7) === page) selected = index;
            }
            return true;
        }
        var next = rows.slice(), row = rows[selected];
        if (confirm) {
            if (id === "remove") { next.splice(selected, 1); save(next, -1); }
        } else if (id === "ask") confirm = true;
        else if (id === "toggle") {
            next[selected] = {id:row.id, title:row.title, done:!row.done};
            save(next, -1);
        } else if (id === "up" || id === "down") {
            var to = selected + (id === "up" ? -1 : 1);
            if (to >= 0 && to < rows.length) {
                next[selected] = rows[to]; next[to] = row; save(next, to);
            }
        }
        return true;
    }
    function render() {
        var a = [], i;
        if (blocked) a.push(ui.text("清单读取失败，原数据已保留"));
        else if (task) a.push(ui.text("正在选书"));
        else if (selected < 0) {
            var done = 0;
            for (i = 0; i < rows.length; i++) if (rows[i].done) done++;
            a.push(ui.text("待读 " + (rows.length - done) + "     已读 " + done));
            for (i = page * 7; i < rows.length && i < page * 7 + 7; i++)
                a.push(ui.button("item" + i, (rows[i].done ? "已读   " : "待读   ") + rows[i].title));
            if (rows.length > 7) a.push(ui.grid({columns:3, items:[
                page ? {id:"prev",label:"上一页"} : {},
                {label:(page + 1) + " / " + Math.ceil(rows.length / 7)},
                page * 7 + 7 < rows.length ? {id:"next",label:"下一页"} : {}
            ]}));
            a.push(ui.button("add", "从书架添加"));
        } else {
            a.push(ui.text(rows[selected].title));
            if (confirm) {
                a.push(ui.text("只移出清单，原书保留"));
                a.push(ui.button("remove", "确认移出"));
            } else {
                a.push(ui.button("toggle", rows[selected].done ? "标为待读" : "标为已读"));
                if (selected) a.push(ui.button("up", "上移一位"));
                if (selected + 1 < rows.length) a.push(ui.button("down", "下移一位"));
                a.push(ui.button("ask", "移出清单"));
            }
            a.push(ui.button("back", confirm ? "取消" : "返回清单"));
        }
        if (message) a.push(ui.text(message));
        return ui.page({title:"阅读清单",children:a});
    }
    return {onStart:start,onEvent:event,render:render};
}
