function createApp(sdk) {
    var ui = sdk.ui;
    var fonts = [
        {name: "霞鹜文楷 TC", category: 1, path: "lxgwwenkaitc/LXGWWenKaiTC-Regular.ttf", mb: "13.1"},
        {name: "马善政楷书", category: 1, path: "mashanzheng/MaShanZheng-Regular.ttf", mb: "5.9"},
        {name: "站酷小薇", category: 2, path: "zcoolxiaowei/ZCOOLXiaoWei-Regular.ttf", mb: "6.3"},
        {name: "站酷庆科黄油体", category: 2, path: "zcoolqingkehuangyou/ZCOOLQingKeHuangYou-Regular.ttf", mb: "8.3"},
        {name: "站酷快乐体", category: 2, path: "zcoolkuaile/ZCOOLKuaiLe-Regular.ttf", mb: "1.5"},
        {name: "龙藏体", category: 3, path: "longcang/LongCang-Regular.ttf", mb: "5.2"},
        {name: "志莽行书", category: 3, path: "zhimangxing/ZhiMangXing-Regular.ttf", mb: "4.1"},
        {name: "刘建毛草", category: 3, path: "liujianmaocao/LiuJianMaoCao-Regular.ttf", mb: "5.0"}
    ];
    var categories = ["全部", "楷书", "美术", "行草"];
    var category = 0;
    var screen = "catalog";
    var installed = [];
    var task = null;
    var step = "";
    var status = "";
    var selected = null;
    var cancelling = false;
    var fraction = null;
    var page = 0;
    var size = 6;

    function failed(error) {
        task = null;
        step = "";
        cancelling = false;
        var messages = {
            NO_SPACE: "存储空间不足", IO: "保存失败", OFFLINE: "请连接网络",
            MEDIA_GONE: "存储卡已移除", DENIED: "未获授权", BUSY: "设备忙",
            INVALID: "字体校验失败", UNSUPPORTED: "设备暂不支持",
            TIMEOUT: "请求超时", LIMIT: "字体超过设备限制", CANCELLED: "已取消",
            STALE: "字体已变化，请刷新列表"
        };
        status = messages[error.code] || "操作失败";
        if (error.code === "HTTP") status = "下载失败 " + (error.status || "HTTP");
    }

    function run(next, input) {
        step = next;
        fraction = null;
        try {
            if (step === "connect") {
                status = "正在联网";
                task = sdk.net.connect();
            } else if (step === "download") {
                status = "正在下载";
                task = sdk.net.request({
                    url: "https://raw.githubusercontent.com/google/fonts/main/ofl/" + selected.path,
                    method: "GET", response: "stream"
                });
            } else if (step === "install") {
                status = "等待确认安装";
                task = sdk.assets.installFont(input);
            } else if (step === "list") {
                status = "读取本地字体";
                screen = "local";
                installed = [];
                page = 0;
                task = sdk.fonts.list();
            } else if (step === "preview") {
                status = "准备试排";
                task = sdk.fonts.preview(selected.fontId);
            } else if (step === "remove") {
                status = "等待确认删除";
                task = sdk.fonts.remove(selected.fontId);
            } else {
                status = "等待确认应用";
                task = sdk.fonts.apply(selected.fontId, step);
            }
        } catch (e) { failed(e); }
    }

    function finish(event) {
        task = null;
        if (!event.ok) return failed(event.error);
        if (cancelling && (step === "connect" || step === "download")) return failed({code: "CANCELLED"});
        cancelling = false;
        if (step === "connect") return run("download");
        if (step === "download") return run("install", event.value);
        if (step === "list") {
            if (!event.value || !Array.isArray(event.value.items)) return failed({code: "INVALID"});
            installed = event.value.items;
            status = installed.length ? "" : "暂无本地字体";
        } else if (step === "install") status = "已安装 " + selected.name;
        else if (step === "remove") return run("list");
        else if (step === "preview") status = "";
        else {
            for (var i = 0; i < installed.length; i++) installed[i][step] = installed[i] === selected;
            selected.removable = false;
            status = step === "system" ? "已设为系统字体" : "已设为阅读字体";
        }
        step = "";
    }

    function entries() {
        var rows = [];
        var i;
        if (screen === "local") {
            for (i = 0; i < installed.length; i++) {
                var font = installed[i];
                var usage = (font.reading ? "阅读字体  " : "") + (font.system ? "系统字体" : "");
                rows.push({id: "local." + i, title: font.name, detail: usage || "点按预览或管理"});
            }
        } else {
            for (i = 0; i < fonts.length; i++) {
                var item = fonts[i];
                if (!category || item.category === category) rows.push({
                    id: "font." + i, title: item.name, detail: categories[item.category] + "   " + item.mb + " MB"
                });
            }
        }
        return rows;
    }

    function handle(event) {
        if (task !== null) {
            if (event.type === "back" || (event.type === "action" && event.id === "cancel")) {
                if (!cancelling) {
                    cancelling = true;
                    status = "正在取消";
                    try { sdk.tasks.cancel(task); } catch (e) {}
                }
                return true;
            }
            if (event.taskId !== task) return;
            if (event.type === "progress" && step === "download" && !cancelling) {
                status = "已下载 " + Math.floor(event.completed / 1024) + " KB";
                if (event.total > 0) fraction = Math.min(1, event.completed / event.total);
            }
            if (event.type === "result") finish(event);
            return;
        }
        var id = event.type === "action" ? event.id : "";
        if (event.type === "back" || id === "back") {
            if (screen === "catalog") return false;
            if (screen === "local") page = 0;
            screen = screen === "detail" ? "local" : "catalog";
            status = "";
            return true;
        }
        if (screen === "detail") {
            if (id === "preview" || id === "system" || id === "reading" ||
                (id === "remove" && selected.removable)) run(id);
            return;
        }
        var list = entries();
        if (event.type === "swipe") {
            if (event.direction === "right") id = "prev";
            if (event.direction === "left") id = "next";
        }
        if (id === "prev" && page > 0) page--;
        if (id === "next" && (page + 1) * size < list.length) page++;
        if (id === "manage") return run("list");
        var i;
        if (screen === "catalog") {
            for (i = 0; i < categories.length; i++) {
                if (id === "cat." + i) {
                    category = i;
                    page = 0;
                    status = "";
                    return;
                }
            }
        }
        for (i = page * size; i < list.length && i < (page + 1) * size; i++) {
            if (list[i].id !== id) continue;
            if (screen === "local") {
                selected = installed[i];
                screen = "detail";
                status = "";
            } else {
                selected = fonts[Number(id.slice(5))];
                run("connect");
            }
            return;
        }
    }

    function render() {
        var rows = [];
        var footer = [];
        var spec = {layout: "list", title: "字体下载", children: rows, footer: footer};
        if (task !== null) {
            if (selected && step !== "list") rows.push(ui.text(selected.name, {style: "title", height: 112}));
            if (fraction !== null) rows.push(ui.progress({value: fraction, label: "文件下载"}));
            if (!cancelling) footer.push(ui.button("cancel", "取消"));
        } else if (screen === "detail") {
            spec.title = "管理字体";
            rows.push(ui.text(selected.name, {style: "title", height: 104}));
            rows.push(ui.button("preview", "预览排版"));
            rows.push(ui.button("reading", selected.reading ? "当前阅读字体" : "设为阅读字体"));
            rows.push(ui.button("system", selected.system ? "当前系统字体" : "设为系统字体"));
            if (selected.removable) rows.push(ui.button("remove", "删除字体"));
            footer.push(ui.button("back", "返回列表"));
        } else {
            if (screen === "catalog") {
                var tabs = [];
                for (var i = 0; i < categories.length; i++) tabs.push({id: "cat." + i, label: categories[i]});
                rows.push(ui.tabs({items: tabs, selected: "cat." + category}));
                rows.push(ui.text("Google Fonts · SIL OFL · 点按下载", {style: "hint"}));
                footer.push(ui.button("manage", "管理本地字体"));
            } else {
                spec.title = "本地字体";
                footer.push(ui.button("back", "返回下载"));
                footer.push(ui.button("manage", "刷新列表"));
            }
            var items = entries();
            if (items.length) rows.push(ui.list({items: items.slice(page * size, (page + 1) * size), rowHeight: 94}));
            if (items.length > size) spec.pager = ui.pager({
                page: page + 1, total: Math.ceil(items.length / size), prev: "prev", next: "next"
            });
        }
        if (status) rows.push(ui.text(status, {style: "hint"}));
        return ui.page(spec);
    }

    return {onEvent: handle, render: render};
}
