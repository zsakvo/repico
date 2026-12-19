export const target = 10

export function caption(count: number): string {
  return count >= target ? "目标已完成" : "离目标还差 " + (target - count) + " 次"
}
