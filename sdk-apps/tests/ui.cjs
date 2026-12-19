const assert = require("node:assert/strict");

function layout(page) {
    const budget = page.pager ? 808 : page.footer?.length ? 900 : 1020;
    assert.ok(["plain", "hero", "list"].includes(page.layout));
    assert.ok((page.footer || []).length <= 3);
    let height = 0;
    const actions = new Set();
    function check(node) {
        if (!node.id) return;
        assert.ok(Buffer.byteLength(node.id) <= 80 && !actions.has(node.id), "action " + node.id);
        actions.add(node.id);
    }
    for (const node of page.children) {
        check(node);
        switch (node.kind) {
        case "text": height += node.style === "frontispiece" ? 444 : node.height || 56; break;
        case "button": height += page.layout === "list" && !node.primary ? 96 : 76; break;
        case "tabs": height += 72; break;
        case "qr": height += 400; break;
        case "empty": height += 260; break;
        case "progress":
            assert.ok(node.value >= 0 && node.value <= 1);
            height += 80;
            break;
        case "list": height += node.items.length * (node.rowHeight || 96); break;
        case "grid": {
            const fallback = {image: 224, tiles: 140, board: 54, directions: 60};
            const rowHeight = node.rowHeight || fallback[node.style] || 76;
            assert.ok(node.columns >= 1 && node.columns <= 12);
            assert.ok(node.items.length <= 160);
            height += rowHeight * Math.ceil(node.items.length / node.columns);
            break;
        }
        case "touchpad": height += node.rowHeight * node.rows; break;
        default: assert.fail("unrecognized component " + node.kind);
        }
        if (node.items) node.items.forEach(check);
    }
    if (page.pager) assert.ok(page.pager.page >= 1 && page.pager.page <= page.pager.total);
    (page.footer || []).forEach(check);
    if (page.overlay?.items) {
        assert.ok(page.overlay.items.length <= 9);
        page.overlay.items.forEach(check);
    }
    assert.ok(height <= budget, page.title + " overshoots " + height + "/" + budget);
    return page;
}

module.exports = {
    page: layout,
    text: (text, options) => ({kind: "text", text, ...options}),
    button: (id, label, options) => ({kind: "button", id, label, ...options}),
    qr: qr => ({kind: "qr", qr}),
    emptyState: spec => ({kind: "empty", ...spec}),
    ...Object.fromEntries(["list","tabs","grid","progress","confirm","sheet","touchpad","pager"].map(
        kind => [kind, spec => ({kind, ...spec})]
    ))
};
