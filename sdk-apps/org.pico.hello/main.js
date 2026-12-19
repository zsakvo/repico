function createApp(sdk) {
    var ui = sdk.ui;
    var screen = "home";
    var count = 0;
    var loaded = false;
    var message = "";
    var task = null;
    var info = null;
    var touched = [];
    var keys = 0;
    var tests = [];
    var reset = false;

    function load() {
        try {
            var saved = sdk.store.get("count", 0);
            if (typeof saved !== "number" || saved < 0 || saved % 1 !== 0) {
                message = "计数记录异常";
                return;
            }
            count = saved;
            loaded = true;
            message = "";
        } catch (e) {
            message = "读取失败，请检查存储卡";
        }
    }

    function counter(next) {
        try {
            sdk.store.set("count", next);
            count = next;
            message = "";
        } catch (e) {
            message = "保存失败，计数未变";
        }
    }

    function start(test) {
        try {
            task = test === "refresh" ? sdk.device.refresh() : sdk.device.info();
            message = test === "refresh" ? "正在请求刷新" : "正在读取设备信息";
        } catch (e) {
            message = "设备服务不可用";
        }
    }

    function selfTest() {
        tests = [];
        try {
            var t = sdk.clock.now();
            tests.push({title: "系统时钟", detail: t.synced ? "已同步" : "未同步"});
        } catch (e) { tests.push({title: "系统时钟", detail: "读取失败"}); }
        try {
            var n = sdk.store.get("probe", 0) === 1 ? 2 : 1;
            sdk.store.set("probe", n);
            tests.push({title: "私有存储写入与回读", detail: sdk.store.get("probe", 0) === n ? "通过" : "不一致"});
        } catch (storeError) { tests.push({title: "私有存储", detail: "读写失败"}); }
        start("info");
    }

    function home() {
        if (task !== null) {
            try { sdk.tasks.cancel(task); } catch (e) {}
            task = null;
        }
        screen = "home";
        message = "";
    }

    function handle(event) {
        if (event.type === "result" && task !== null && event.taskId === task) {
            task = null;
            if (!event.ok) {
                message = "请求失败，请重试";
                return;
            }
            if (screen === "gray") message = "已请求刷新，请观察屏幕";
            else {
                info = event.value;
                message = "";
                if (screen === "self") {
                    tests.push({title: "设备信息", detail: info ? "读取成功" : "不可用"});
                    tests.push({title: "存储卡", detail: info && info.sdTotal > 0 ? "已挂载" : "未检测到容量"});
                }
            }
            return;
        }
        if (reset) {
            if (event.id === "confirm") counter(0);
            if (event.id === "confirm" || event.id === "cancel" || event.type === "back") reset = false;
            return true;
        }
        if (event.type === "back" && screen === "keys") {
            keys++;
            return true;
        }
        if (event.type === "back" || (event.type === "action" && event.id === "home")) {
            if (screen === "home") return false;
            home();
            return true;
        }
        if (event.type !== "action" || task !== null) return false;
        var id = event.id;
        if (screen === "home") {
            message = "";
            if (id === "hello" && loaded) counter(count + 1);
            else if (id === "reset" && loaded && count) reset = true;
            else if (id === "retry") load();
            else if (["info", "gray", "touch", "keys", "self"].indexOf(id) >= 0) {
                screen = id;
                if (screen === "info") start("info");
                if (screen === "self") selfTest();
            }
        } else if (screen === "touch") {
            if (id === "clear") touched = [];
            else if (id.slice(0, 6) === "touch.") {
                var i = Number(id.slice(6));
                if (i >= 0 && i < 30 && i % 1 === 0 && touched.indexOf(i) < 0) touched.push(i);
            }
        } else if (screen === "keys" && id === "clear") keys = 0;
        else if (id === "again") {
            if (screen === "self") selfTest();
            if (screen === "info") start("info");
            if (screen === "gray") start("refresh");
        }
    }

    function size(n) {
        return typeof n === "number" && n >= 0 ? Math.floor(n / 1048576) + " MB" : "未知";
    }

    function state(flag) {
        if (typeof flag !== "boolean") return "未知";
        return flag ? "开启" : "关闭";
    }

    function render() {
        var rows = [];
        var footer = [];
        var title = "设备诊断";
        var page = {layout: "plain", title: title, children: rows, footer: footer};
        if (screen === "home") {
            rows.push(ui.list({items: [
                {id: "info", title: "设备信息", detail: "电量、网络、存储与运行时间"},
                {id: "gray", title: "灰阶显示", detail: "检查从黑到白的 16 级灰阶"},
                {id: "touch", title: "触控测试", detail: "逐格点亮屏幕中的测试区域"},
                {id: "keys", title: "返回键测试", detail: "检查系统传递的返回事件"},
                {id: "hello", title: "点按计数", detail: "轻点此行，测试存储与回读"}
            ]}));
            if (loaded) {
                rows.push(ui.text("已点按 " + count + " 次", {style: "hint"}));
                if (count) footer.push(ui.button("reset", "计数清零"));
            } else footer.push(ui.button("retry", "重新读取"));
            footer.push(ui.button("self", "运行自测", {primary: true}));
            if (reset) page.overlay = ui.confirm({
                title: "清零", message: "清空点按计数？",
                cancel: ui.button("cancel", "取消"), confirm: ui.button("confirm", "确定")
            });
        } else {
            footer.push(ui.button("home", "返回"));
            if (screen === "gray") {
                page.title = "灰阶显示";
                var items = [];
                for (var i = 0; i < 16; i++) items.push({label: String(i), shade: i});
                rows.push(ui.grid({style: "palette", columns: 4, rowHeight: 152, items: items}));
                rows.push(ui.text("请目视确认各级可区分，无明显残影", {style: "hint"}));
            } else if (screen === "touch") {
                page.title = "触控测试";
                rows.push(ui.text("已触及 " + touched.length + " / 30 个区域", {style: "subtitle"}));
                rows.push(ui.touchpad({columns: 5, rows: 6, rowHeight: 110, prefix: "touch.", marked: touched.slice()}));
            } else if (screen === "keys") {
                page.title = "返回键测试";
                rows.push(ui.text(String(keys), {style: "metric", height: 280}));
                rows.push(ui.text("按任一侧键，观察返回次数"));
                rows.push(ui.text("应用无法区分左右键，中键会回到桌面", {style: "hint"}));
                rows.push(ui.text("点下方返回按钮结束测试", {style: "hint"}));
            } else if (screen === "info") {
                page.title = "设备信息";
                if (info) {
                    var percent = typeof info.battery === "number" && info.battery >= 0 ? info.battery + "%" : "未知";
                    rows.push(ui.list({items: [
                        {title: "电量", detail: percent + (info.charging ? "   充电中" : "")},
                        {title: "无线连接", detail: "Wi-Fi " + state(info.wifi) + "   蓝牙 " + state(info.bluetooth)},
                        {title: "存储卡可用 / 总计", detail: size(info.sdFree) + " / " + size(info.sdTotal)},
                        {title: "内置存储可用 / 总计", detail: size(info.flashFree) + " / " + size(info.flashTotal)},
                        {title: "资源", detail: "图书 " + info.bookCount + "   字体 " + info.fontCount + "   应用 " + info.appCount},
                        {title: "剩余堆内存", detail: size(info.heapFree)},
                        {title: "已运行", detail: Math.floor(info.uptimeMs / 60000) + " 分钟"}
                    ]}));
                }
            } else {
                page.title = "自测结果";
                rows.push(ui.list({items: tests}));
                rows.push(ui.text("灰阶与触控需要人工检查", {style: "hint"}));
            }
            if (screen === "touch" || screen === "keys") footer.push(ui.button("clear", "重新测试"));
            else if (task === null) footer.push(ui.button("again", screen === "self" ? "重新测试" : "刷新"));
        }
        if (message) rows.push(ui.text(message, {style: "hint"}));
        return ui.page(page);
    }

    return {onStart: load, onEvent: handle, render: render};
}
