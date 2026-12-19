function createApp(sdk) {
    var ui = sdk.ui;
    var size = 11;
    var board = emptyBoard();
    var moves = [];
    var winner = 0;
    var dialog = "";
    var machine = false;
    var chosen = -1;
    var winning = [];
    var axes = [[0, 1], [1, 0], [1, 1], [1, -1]];
    var message = "";
    var readFailed = false;

    function emptyBoard() {
        var cells = [];
        for (var i = 0; i < size * size; i++) cells.push(0);
        return cells;
    }

    function run(x, y, dx, dy, color) {
        var count = 0;
        x += dx;
        y += dy;
        while (x >= 0 && y >= 0 && x < size && y < size &&
               board[y * size + x] === color) {
            count++;
            x += dx;
            y += dy;
        }
        return count;
    }

    function play(index) {
        if (winner || typeof index !== "number" || index % 1 !== 0 ||
            index < 0 || index >= size * size || board[index]) return false;
        var color = moves.length % 2 + 1;
        var x = index % size;
        var y = Math.floor(index / size);
        moves.push(index);
        board[index] = color;
        for (var a = 0; a < axes.length; a++) {
            var dx = axes[a][0];
            var dy = axes[a][1];
            var left = run(x, y, -dx, -dy, color);
            var right = run(x, y, dx, dy, color);
            if (left + right >= 4) {
                winner = color;
                for (var j = -left; j <= right; j++) winning.push(index + j * (dx + dy * size));
            }
        }
        return true;
    }

    function reply() {
        var best = -1;
        var score = -1;
        for (var i = 0; i < size * size; i++) {
            if (board[i]) continue;
            var x = i % size;
            var y = Math.floor(i / size);
            var value = 10 - Math.abs(x - 5) - Math.abs(y - 5);
            for (var a = 0; a < axes.length; a++) {
                var dx = axes[a][0];
                var dy = axes[a][1];
                for (var color = 1; color <= 2; color++) {
                    var n = run(x, y, dx, dy, color) + run(x, y, -dx, -dy, color);
                    if (n >= 4) value += color === 2 ? 1000000 : 100000;
                    else if (n) value += [0, 3, 30, 300][n] * (color + 1);
                }
            }
            if (value > score) {
                score = value;
                best = i;
            }
        }
        if (best >= 0) play(best);
    }

    function save() {
        try {
            sdk.store.set("moves", machine ? {moves: moves.slice(), machine: true} : moves.slice());
            message = "";
        } catch (e) {
            message = "本局尚未保存";
        }
    }

    function start() {
        readFailed = false;
        message = "";
        try {
            var saved = sdk.store.get("moves", []);
            machine = !!(saved && saved.machine === true);
            if (machine) saved = saved.moves;
            if (!Array.isArray(saved) || saved.length > size * size) throw new Error();
            for (var i = 0; i < saved.length; i++) {
                if (!play(saved[i])) throw new Error();
            }
            if (machine && !winner && moves.length % 2) reply();
        } catch (e) {
            machine = false;
            winning = [];
            board = emptyBoard();
            moves = [];
            winner = 0;
            readFailed = true;
            message = "无法恢复，请重试或重新开局";
        }
    }

    function handle(event) {
        if (event.type === "back") {
            if (dialog) dialog = "";
            else if (chosen >= 0) chosen = -1;
            else return false;
            return true;
        }
        if (event.type !== "action") return false;
        var id = event.id;
        if (dialog) {
            if (id !== "confirm" && id !== "cancel") return;
            var change = dialog === "mode";
            dialog = "";
            if (id === "cancel") return;
            if (change) machine = !machine;
            chosen = -1;
            readFailed = false;
            board = emptyBoard();
            moves = [];
            winning = [];
            winner = 0;
        } else if (id === "reset" || (id === "mode" && !readFailed)) {
            if (id === "mode" && !moves.length && chosen < 0) machine = !machine;
            else {
                dialog = id;
                return;
            }
        } else if (readFailed) {
            if (id === "reload") start();
            return;
        } else if (id === "undo" && moves.length) {
            chosen = -1;
            if (machine && moves.length % 2 === 0) board[moves.pop()] = 0;
            board[moves.pop()] = 0;
            winner = 0;
            winning = [];
        } else if (id.slice(0, 2) === "p.") {
            var pos = Number(id.slice(2));
            if (!winner && pos >= 0 && pos < size * size && pos % 1 === 0 && !board[pos]) {
                chosen = pos === chosen ? -1 : pos;
            }
            return;
        } else if (id === "place" && chosen >= 0) {
            if (!play(chosen)) return;
            chosen = -1;
            if (machine && !winner && moves.length < size * size) reply();
        } else if (id !== "retry") return;
        save();
    }

    function render() {
        var ended = winner || moves.length === size * size;
        var rows = [];
        var footer = [];
        var page = {layout: "plain", title: "五子棋 · " + (machine ? "人机" : "双人"), children: rows, footer: footer};
        if (readFailed) {
            rows.push(ui.text(message));
            footer.push(ui.button("reload", "重新读取"));
            footer.push(ui.button("reset", "重新开局"));
        } else {
            var status = moves.length % 2 ? "白方落子" : "黑方落子";
            if (ended) status = winner ? (winner === 1 ? "黑方胜" : "白方胜") : "和棋";
            var items = [];
            for (var i = 0; i < size * size; i++) {
                var cell = {
                    label: board[i] === 1 ? "●" : board[i] === 2 ? "○" : "＋",
                    selected: i === chosen, marked: i === moves[moves.length - 1],
                    win: winning.indexOf(i) !== -1
                };
                if (!board[i] && !ended) cell.id = "p." + i;
                items.push(cell);
            }
            rows.push(ui.text(status + "    已下 " + moves.length + " 手", {style: "subtitle"}));
            rows.push(ui.grid({style: "board", columns: size, items: items}));
            if (!ended) rows.push(ui.text(chosen < 0 ? "先选交叉点，再确认落子" :
                "已选 " + String.fromCharCode(65 + chosen % size) + (1 + Math.floor(chosen / size)), {style: "hint"}));
            if (message) rows.push(ui.button("retry", message + "，重试保存"));
            rows.push(ui.button("mode", machine ? "切换双人对弈" : "切换人机对弈"));
            if (moves.length) footer.push(ui.button("undo", "悔棋"));
            footer.push(ui.button("reset", "重新开局"));
            if (!ended) footer.push(ui.button("place", "确认落子", {primary: chosen >= 0, disabled: chosen < 0}));
        }
        if (dialog) page.overlay = ui.confirm({
            title: dialog === "mode" ? "切换模式" : "重新开局",
            message: "清空本局所有落子？",
            cancel: ui.button("cancel", "保留棋局"), confirm: ui.button("confirm", "重新开局")
        });
        return ui.page(page);
    }

    return {onStart: start, onEvent: handle, render: render};
}
