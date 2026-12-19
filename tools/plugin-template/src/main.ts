import type { CreateApp } from "repico"
import { caption, target } from "./counter"

const createApp: CreateApp = sdk => {
  const ui = sdk.ui
  let count = 0
  let confirming = false

  function save(next: number) {
    sdk.store.set("count", next)
    count = next
  }

  return {
    onStart() {
      count = sdk.store.get("count", 0)
    },
    onEvent(event) {
      if (event.type === "back" && confirming) {
        confirming = false
        return true
      }
      if (event.type !== "action") return
      switch (event.id) {
        case "add": save(count + 1); break
        case "reset": confirming = true; break
        case "clear": save(0); confirming = false; break
        case "cancel": confirming = false; break
      }
    },
    render() {
      return ui.page({
        title: "随手计数",
        children: [
          ui.text("累计次数", { style: "subtitle" }),
          ui.text(String(count), { style: "metric", height: 120 }),
          ui.progress({ value: Math.min(count / target, 1), label: caption(count) })
        ],
        footer: [
          ui.button("reset", "清零", { disabled: count === 0 }),
          ui.button("add", "记一次", { primary: true })
        ],
        overlay: confirming ? ui.confirm({
          title: "清空记录？",
          message: "当前计数将归零",
          cancel: ui.button("cancel", "取消"),
          confirm: ui.button("clear", "清零", { primary: true })
        }) : undefined
      })
    }
  }
}

export default createApp
