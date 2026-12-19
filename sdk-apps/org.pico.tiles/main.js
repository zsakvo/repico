function createApp(sdk) {
    var ui = sdk.ui;
    var state;
    var confirmReset = false;
    var warning = "";
    var directions = {
        left: [0, 4, 1],
        right: [3, 4, -1],
        up: [0, 1, 4],
        down: [12, 1, -4]
    };

    function place(board) {
        var empty = [];
        for (var i = 0; i < 16; i++) {
            if (!board[i]) empty.push(i);
        }
        if (empty.length) {
            var index = empty[Math.floor(Math.random() * empty.length)];
            board[index] = Math.random() < 0.9 ? 2 : 4;
        }
    }

    function save() {
        try {
            sdk.store.set("game", state);
            warning = "";
        } catch (e) {
            warning = "进度尚未保存";
        }
    }

    function reset(best) {
        state = {cells: [], score: 0, best: best, steps: 0, continued: false};
        for (var i = 0; i < 16; i++) state.cells.push(0);
        place(state.cells);
        place(state.cells);
        save();
    }

    function valid(game) {
        if (!game || !Array.isArray(game.cells) || game.cells.length !== 16 ||
            typeof game.score !== "number" || game.score % 1 !== 0 || game.score < 0 ||
            typeof game.best !== "number" || game.best % 1 !== 0 || game.best < game.score) return false;
        var occupied = 0;
        for (var i = 0; i < 16; i++) {
            var n = game.cells[i];
            if (n === 0) continue;
            if (typeof n !== "number" || n % 1 !== 0 || n < 2 || n > 131072 || (n & (n - 1))) return false;
            occupied++;
        }
        if (game.steps === undefined) game.steps = 0;
        return occupied >= 2 && typeof game.steps === "number" && game.steps >= 0 && game.steps % 1 === 0;
    }

    function start() {
        try {
            var saved = sdk.store.get("game", null);
            if (saved === null) reset(0);
            else if (valid(saved)) {
                state = saved;
                if (!valid(state.previous) || state.previous.steps !== state.steps - 1) state.previous = null;
            }
            else warning = "存档异常，请重试或重新开局";
        } catch (e) {
            warning = "无法读取存档，请检查存储卡";
        }
    }

    function waiting() {
        if (state.continued) return false;
        for (var i = 0; i < 16; i++) if (state.cells[i] >= 2048) return true;
        return false;
    }

    function move(direction) {
        if (waiting() || !canMove()) return;
        var snapshot = {
            cells: state.cells.slice(), score: state.score, best: state.best,
            steps: state.steps, continued: !!state.continued
        };
        var rule = directions[direction];
        var changed = false;
        // Read each line from its leading edge, then merge adjacent pairs once.
        for (var line = 0; line < 4; line++) {
            var base = rule[0] + line * rule[1];
            var input = [];
            var i;
            for (i = 0; i < 4; i++) {
                var n = state.cells[base + i * rule[2]];
                if (n) input.push(n);
            }
            var cursor = 0;
            for (i = 0; i < 4; i++) {
                var index = base + i * rule[2];
                var value = input[cursor++] || 0;
                if (value && value === input[cursor]) {
                    value *= 2;
                    state.score += value;
                    cursor++;
                }
                if (state.cells[index] !== value) changed = true;
                state.cells[index] = value;
            }
        }
        if (changed) {
            state.previous = snapshot;
            state.steps++;
            place(state.cells);
            state.best = Math.max(state.score, state.best);
            save();
        }
    }

    function canMove() {
        var cells = state.cells;
        for (var i = 0; i < 16; i++) {
            if (!cells[i] || (i % 4 && cells[i] === cells[i - 1]) ||
                (i >= 4 && cells[i] === cells[i - 4])) return true;
        }
        return false;
    }

    function handle(event) {
        if (event.type === "back" && confirmReset) {
            confirmReset = false;
            return true;
        }
        if (event.type === "swipe") {
            if (state && !confirmReset && directions.hasOwnProperty(event.direction)) {
                move(event.direction);
            }
            return true;
        }
        if (event.type !== "action") return false;
        var id = event.id;
        if (confirmReset) {
            confirmReset = false;
            if (id === "confirm") reset(state ? state.best : 0);
        } else if (id === "reset") {
            confirmReset = true;
        } else if (id === "undo" && state && state.previous) {
            var high = state.best;
            state = state.previous;
            state.previous = null;
            state.best = high;
            save();
        } else if (id === "continue" && state && waiting()) {
            state.continued = true;
            save();
        } else if (id === "retry") {
            if (state) save();
            else start();
        } else if (state && directions.hasOwnProperty(id)) {
            move(id);
        }
    }

    function render() {
        var children = [];
        var footer = [];
        var page = {layout: "plain", title: "2048", children: children, footer: footer};
        if (state) {
            var items = [];
            for (var i = 0; i < 16; i++) {
                var value = state.cells[i];
                var level = 0;
                for (var n = value; n > 1; n /= 2) level++;
                items.push({label: value ? String(value) : "", shade: Math.max(1, 15 - level)});
            }
            children.push(ui.text("得分 " + state.score + "    最高 " + state.best + "    " + state.steps + " 步",
                {style: "subtitle", height: 64}));
            children.push(ui.grid({style: "tiles", columns: 4, rowHeight: 126, items: items}));
            if (waiting()) {
                children.push(ui.text("已达成 2048！", {style: "title", height: 80}));
                if (canMove()) children.push(ui.button("continue", "继续挑战", {primary: true}));
                else children.push(ui.text("本局结束"));
            } else if (canMove()) {
                children.push(ui.text("滑动或点按方向，合并相同数字", {style: "hint"}));
                children.push(ui.grid({style: "directions", columns: 3, items: [
                    {label: ""}, {id: "up", label: "上"}, {label: ""},
                    {id: "left", label: "左"}, {label: ""}, {id: "right", label: "右"},
                    {label: ""}, {id: "down", label: "下"}, {label: ""}
                ]}));
            } else children.push(ui.text("无可用移动，本局结束"));
            if (state.previous) footer.push(ui.button("undo", "撤销一步"));
        }
        if (warning) {
            children.push(ui.text(warning, {style: "hint"}));
            footer.push(ui.button("retry", state ? "重试保存" : "重新读取"));
        }
        footer.push(ui.button("reset", "重新开局"));
        if (confirmReset) page.overlay = ui.confirm({
            title: "重新开局", message: "放弃本局，保留最高分？",
            cancel: ui.button("cancel", "取消"), confirm: ui.button("confirm", "重新开局")
        });
        return ui.page(page);
    }

    return {onStart: start, onEvent: handle, render: render};
}
