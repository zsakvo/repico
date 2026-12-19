function createApp(sdk) {
    var ui = sdk.ui;
    var today = null;
    var year;
    var month;
    var message = "";
    var weekdays = ["日", "一", "二", "三", "四", "五", "六"];

    function daysInMonth(y, m) {
        var leap = y % 4 === 0 && (y % 100 !== 0 || y % 400 === 0);
        return [31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][m - 1];
    }

    function valid(n, max) {
        return typeof n === "number" && n % 1 === 0 && n >= 1 && n <= max;
    }

    function goToday() {
        today = null;
        var date;
        try {
            date = sdk.clock.now();
        } catch (e) {
            message = "无法读取系统日期，请稍后重试";
            return;
        }
        if (!date || !date.synced) {
            message = "系统时间未同步，请先校时";
            return;
        }
        if (!valid(date.year, 9999) || !valid(date.month, 12) ||
            !valid(date.day, daysInMonth(date.year, date.month))) {
            message = "系统日期无效，请检查时间设置";
            return;
        }
        today = date;
        year = date.year;
        month = date.month;
        message = "";
    }

    function shift(delta) {
        if (!today) return;
        var next = (year - 1) * 12 + month - 1 + delta;
        if (next < 0 || next >= 9999 * 12) return;
        year = Math.floor(next / 12) + 1;
        month = next % 12 + 1;
    }

    // Gregorian 0001-01-01 was Monday. Sunday occupies column zero.
    function firstColumn() {
        var y = year - 1;
        var days = 365 * y + Math.floor(y / 4) - Math.floor(y / 100) + Math.floor(y / 400);
        for (var m = 1; m < month; m++) days += daysInMonth(year, m);
        return (days + 1) % 7;
    }

    function handle(event) {
        if (event.type === "swipe") {
            if (event.direction === "left") shift(1);
            else if (event.direction === "right") shift(-1);
            else return false;
            return true;
        }
        if (event.type !== "action") return false;
        if (event.id === "today") goToday();
        else if (event.id === "prev") shift(-1);
        else if (event.id === "next") shift(1);
    }

    function render() {
        if (!today) {
            return ui.page({title: "月历", children: [
                ui.text(message), ui.button("today", "重新读取日期")
            ]});
        }
        var offset = firstColumn();
        var length = daysInMonth(year, month);
        var current = today.year === year && today.month === month;
        var items = [];
        var i;
        for (i = 0; i < 7; i++) items.push({label: weekdays[i]});
        for (i = 0; i < 42; i++) {
            var day = i + 1 - offset;
            var label = day < 1 || day > length ? "" : String(day);
            if (current && day === today.day) label = "[" + label + "]";
            items.push({label: label});
        }
        return ui.page({title: "月历", children: [
            ui.text(year + " 年 " + month + " 月"),
            ui.grid({columns: 7, items: items}),
            ui.text("今天  " + today.year + " 年 " + today.month + " 月 " + today.day + " 日"),
            ui.grid({columns: 2, items: [
                {id: "prev", label: "上个月"}, {id: "next", label: "下个月"}
            ]}),
            ui.button("today", "回到今天")
        ]});
    }

    return {onStart: goToday, onEvent: handle, render: render};
}
