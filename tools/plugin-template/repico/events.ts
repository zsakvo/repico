import type { Event, Result, Task } from "repico"

/** 匹配任务终态，之后用 event.ok 区分成功值与错误。 */
export function isResult<T>(event: Event, task: Task<T> | undefined): event is Result<T> {
  return event.type === "result" && event.taskId === task
}
