function createApp(sdk) {
    var ui = sdk.ui, tab = "timer", error = "", blocked = false;
    var labels = ["读完本章", "整理摘录", "复习生词", "写读后感"];
    var state = {score:[0,0], notes:0, minutes:25}, timer = 0, end = 0, left = 0;
    function start() {
        try {
            var data = sdk.store.get("desk", state);
            if ([5,15,25,45].indexOf(data.minutes) < 0 || !Array.isArray(data.score) ||
                data.score.length !== 2 || !valid(data.score[0],999) || !valid(data.score[1],999) ||
                !valid(data.notes,15)) throw Error();
            state = data;
            left = state.minutes * 60000;
        } catch (e) { blocked = true; }
    }
    function valid(v, max) { return typeof v === "number" && v >= 0 && v <= max && v % 1 === 0; }
    function save(score, notes, minutes) {
        var next = {score:score, notes:notes, minutes:minutes};
        try { sdk.store.set("desk", next); state = next; return true; }
        catch (e) { error = "无法保存，已保留原记录"; return false; }
    }
    function schedule() {
        left = Math.max(0, end - sdk.clock.monotonic());
        if (!left) return;
        try { timer = sdk.tasks.delay((left - 1) % 60000 + 1); }
        catch (e) { timer = 0; error = "暂时无法计时，请重试"; }
    }
    function pause() {
        if (!timer) return;
        left = Math.max(0, end - sdk.clock.monotonic());
        try { sdk.tasks.cancel(timer); } catch (e) {}
        timer = 0;
    }
    function event(e) {
        if (blocked) return false;
        if (e.type === "result" && timer && e.taskId === timer) {
            timer = 0;
            if (e.ok) schedule();
            else error = "计时已中断";
            return true;
        }
        if (e.type === "back" && tab === "clear") { tab = "score"; return true; }
        if (e.type !== "action") return false;
        error = "";
        var id = e.id;
        if (tab === "clear") {
            if (id === "yes" && save([0,0], state.notes, state.minutes)) tab = "score";
            else if (id === "no") tab = "score";
        } else if (id === "timer" || id === "score" || id === "notes") tab = id;
        else if (tab === "timer") {
            if (id === "pause") pause();
            else if (id === "reset") { pause(); left = state.minutes * 60000; }
            else if (!timer && id === "start") {
                end = sdk.clock.monotonic() + (left || state.minutes * 60000);
                schedule();
            } else if (!timer && /^m(5|15|25|45)$/.test(id)) {
                if (save(state.score, state.notes, Number(id.slice(1)))) left = state.minutes * 60000;
            }
        } else if (tab === "score") {
            if (id === "clear") tab = "clear";
            else if (/^[01][+-]$/.test(id)) {
                var s = state.score.slice(), k = Number(id.charAt(0));
                s[k] = Math.min(999, Math.max(0, s[k] + (id.charAt(1) === "+" ? 1 : -1)));
                if (s[k] !== state.score[k]) save(s, state.notes, state.minutes);
            }
        } else if (/^n[0-3]$/.test(id)) save(state.score, state.notes ^ (1 << Number(id.slice(1))), state.minutes);
        return true;
    }
    function render() {
        var a = [];
        if (blocked) return ui.page({title:"桌面工具",children:[ui.text("读取失败，原记录已保留")]});
        if (tab !== "clear") a.push(ui.grid({columns:3,items:[
            {id:"timer",label:"专注"},{id:"score",label:"计分"},{id:"notes",label:"便签"}
        ]}));
        if (tab === "timer") {
            a.push(ui.text(left ? "剩余  " + Math.ceil(left / 60000) + "  分钟" : "本次专注已完成"));
            if (!timer) a.push(ui.grid({columns:4,items:[
                {id:"m5",label:"5 分"},{id:"m15",label:"15 分"},
                {id:"m25",label:"25 分"},{id:"m45",label:"45 分"}
            ]}));
            a.push(timer ? ui.button("pause","暂停") : ui.button("start",left && left < state.minutes * 60000 ? "继续" : "开始"));
            a.push(ui.button("reset","重置"));
            a.push(ui.text("仅在前台计时，退出即结束"));
        } else if (tab === "score") {
            a.push(ui.grid({columns:2,items:[
                {label:"甲   " + state.score[0]}, {label:"乙   " + state.score[1]},
                {id:"0+",label:"甲 +1"},{id:"1+",label:"乙 +1"},
                {id:"0-",label:"甲 -1"},{id:"1-",label:"乙 -1"}
            ]}));
            a.push(ui.button("clear","清零"));
        } else if (tab === "clear") {
            a.push(ui.text("清除双方得分？"), ui.button("yes","确认清零"), ui.button("no","取消"));
        } else {
            for (var i = 0; i < labels.length; i++)
                a.push(ui.button("n" + i, (state.notes & (1 << i) ? "完成   " : "待办   ") + labels[i]));
        }
        if (tab !== "timer" && !left) a.push(ui.text("本次专注已完成"));
        if (error) a.push(ui.text(error));
        return ui.page({title:"桌面工具",children:a});
    }
    return {onStart:start,onEvent:event,render:render};
}
