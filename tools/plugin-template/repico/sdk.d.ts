/** Repico SDK 1. 仅提供类型。运行时由宿主向入口函数传入 sdk。 */
export type Json = string | number | boolean | null | Json[] | { [key: string]: Json }
declare const result: unique symbol
/** 会话内的任务编号。用 isResult(event, id) 获取对应结果。 */
export type Task<T = unknown> = number & { readonly [result]: T }
export type ErrorCode =
  | "UNSUPPORTED" | "DENIED" | "OFFLINE" | "TIMEOUT" | "HTTP" | "AUTH_REQUIRED"
  | "STALE" | "INVALID" | "LIMIT" | "BUSY" | "NO_SPACE" | "MEDIA_GONE" | "IO"
  | "NOT_FOUND" | "CANCELLED"
export interface SDKError {
  code: ErrorCode
  retryable: boolean
  status?: number
  serviceCode?: number
}
export type Result<T> = { type: "result"; taskId: Task<T> } & (
  | { ok: true; value: T }
  | { ok: false; error: SDKError }
)
export type Event =
  | { type: "action"; id: string }
  | { type: "back" }
  | { type: "swipe"; direction: "left" | "right" | "up" | "down" }
  | { type: "progress"; taskId: Task; completed: number; total: number | null }
  | Result<unknown>
export interface App {
  /** 会话创建时调用一次。当前宿主传入空对象。 */
  onStart?(context: Readonly<Record<string, never>>): void
  /** 侧键或屏幕返回时，返回 true 表示已由插件处理。 */
  onEvent?(event: Event): boolean | void
  /** 只读状态，返回页面。请勿在此提交任务或写入存储。 */
  render(): Page
  /** 仅正常退出保证调用。重要数据应随操作保存。 */
  onStop?(reason: "exit"): void
}
export type CreateApp = (sdk: SDK) => App

declare const resource: unique symbol
/** 句柄只在当前会话有效。书目 ID、文件名不可当作操作句柄。 */
export type Handle<K extends string> = string & { readonly [resource]: K }
export type BookHandle = Handle<"book">
export type Stream = Handle<"stream">
export type ImageHandle = Handle<"image">
export type FontHandle = Handle<"font">
export type Account = Handle<"account">
export type Transaction = Handle<"tx">
export type Checkpoint = Handle<"checkpoint">
export type Cursor = Handle<"cursor">

/** 请通过 sdk.ui 构造节点。 */
export type Node<K extends string> = { readonly kind: K }
export type Button = Node<"button">
export type Content = Node<"text" | "button" | "grid" | "qr" | "image" | "list" | "tabs"
  | "progress" | "switch" | "empty">
export type Overlay = Node<"dialog" | "sheet">
export type Page = Node<"page">
export interface PageOptions {
  title: string
  layout?: "plain" | "hero" | "list"
  /** 从上至下布局。可用高度 1020，有页脚时 900，有分页时 808。 */
  children: Content[]
  /** 一至三个等宽按钮。 */
  footer?: Button[]
  pager?: Node<"pager">
  overlay?: Overlay
}
export type ListItem = ({ title: string; label?: never } | { label: string; title?: never }) &
  { id?: string; detail?: string; disabled?: boolean; current?: boolean; image?: ImageHandle; progress?: number }
export interface GridItem {
  detail?: string
  /** books 样式展示的阅读百分比，整数 0 至 100。 */
  progress?: number
  id?: string
  label?: string | number
  image?: ImageHandle
  selected?: boolean
  marked?: boolean
  win?: boolean
  disabled?: boolean
  /** palette 模式下的灰度，0 至 15。 */
  shade?: number
}
export interface GridOptions {
  /** 1 至 12 列，最多 160 格。 */
  columns: number
  items: GridItem[]
  style?: "plain" | "books" | "image" | "tiles" | "board" | "directions" | "palette" | "touchpad"
  rowHeight?: number
  imageRows?: boolean
}
export interface UI {
  /** 竖屏 684 × 1216。标题栏由宿主处理，每页最多 160 个节点。 */
  page(options: PageOptions): Page
  /** 默认高 56，可设 50 至 500。单行显示。 */
  text(value: string | number, options?: {
    style?: "frontispiece" | "hint" | "title" | "subtitle" | "metric"; height?: number
  }): Node<"text">
  /** 点按触发 action，id 最多 80 个 UTF-8 字节。 */
  button(id: string, label: string, options?: { primary?: boolean; disabled?: boolean }): Button
  /** 可点选网格。图片行至少 112 像素。 */
  grid(options: GridOptions): Node<"grid">
  /** 二维码内容 1 至 512 个 UTF-8 字节。 */
  qr(text: string): Node<"qr">
  /** 显示 assets.preview 返回的缩略图。 */
  image(handle: ImageHandle): Node<"image">
  /** 行高 64 至 160，默认 96。没有 id 的行不可点。 */
  list(options: { style?: "books" | "feature" | "chapters"; items: ListItem[]; rowHeight?: number }): Node<"list">
  /** 1 至 5 个选项。selected 为当前项 id。 */
  tabs(options: { style?: "compact"; title?: string; items: { id: string; label: string; disabled?: boolean }[]; selected: string }): Node<"tabs">
  /** 仅放在 page.pager。页码从 1 开始，应用自行切页。 */
  pager(options: { page: number; total: number; prev: string; next: string }): Node<"pager">
  /** value 为 0 至 1 的比例。 */
  progress(options: { value: number; label?: string }): Node<"progress">
  /** 点击后由插件修改 checked 状态。 */
  switch(options: { id: string; label: string; checked: boolean; disabled?: boolean }): Node<"switch">
  /** 居中空状态，高 260。 */
  emptyState(options: { title: string; detail?: string }): Node<"empty">
  /** 居中弹窗，包含一或两个按钮。 */
  dialog(options: { title: string; message?: string; buttons: [Button] | [Button, Button] }): Node<"dialog">
  /** 左取消，右确认。返回键需在 onEvent 中处理。 */
  confirm(options: { title: string; message?: string; cancel: Button; confirm: Button }): Node<"dialog">
  /** 1 至 9 行的底部面板。 */
  sheet(options: { title: string; items: ListItem[] }): Node<"sheet">
  /** 触摸测试网格，默认操作 id 为 touch. 加从零开始的序号。 */
  touchpad(options: {
    rows: number; columns: number; marked?: number[]; prefix?: string; rowHeight?: number
  }): Node<"grid">
}

export interface LocalTime {
  year: number; month: number; day: number; hour: number; minute: number; second: number
  /** 周日为 0。 */
  weekday: number
  /** 毫秒时间戳。 */
  timestamp: number
  /** 仅说明年份达到 2020。 */
  synced: boolean
}
export interface Book {
  bookId: string; title: string; author: string; hasCover: boolean; book?: BookHandle
}
export interface Font {
  fontId: FontHandle; name: string; bytes: number; reading: boolean; system: boolean; removable: boolean
}
export interface DeviceInfo {
  battery: number; charging: boolean; wifi: boolean; bluetooth: boolean
  sdTotal: number; sdFree: number; flashTotal: number; flashFree: number
  bookCount: number; fontCount: number; appCount: number; heapFree: number | null; uptimeMs: number
}
export interface Login {
  authenticated: boolean; persisted: boolean; accountId: string
}
export type RequestOptions = { url: string } & (
  | { method: "PROPFIND"; response: "text"; body?: never; referer?: never; account?: never }
  | ({ referer?: string; account?: Account } &
    ({ method?: "GET"; body?: never } | { method: "POST"; body: Json[] | { [key: string]: Json } }) &
    ({ response: "text" | "json" | "stream" }
      | { response: "field"; account: Account; field: string }
      | { response: "auth"; account: Account; auth: {
          idCookie: string; secretCookie: string; idField: string; secretField: string
        } }))
)
export interface Responses {
  text: string; json: Json; stream: Stream; field: number | string; auth: Login
}
export type ImportSource = {
  account: Account; origin: string; workId: string; revision: string; title: string; author?: string
} & ({ format: "txt"; count: number } | { format: "epub"; count: 1 })
export interface PendingImport {
  checkpoint: Checkpoint; workId: string; revision: string; title: string; nextIndex: number; count: number
}
export interface Excerpt {
  count: number; text?: string; title?: string; chapter?: number; day?: number
}

export interface SDK {
  ui: UI
  clock: {
    /** UTC+8 本地时间，月份从 1 起。 */
    now(): LocalTime
    /** 单调毫秒计时，不受校时影响。 */
    monotonic(): number
  }
  store: {
    /** 私有 JSON 存储。键不存在时返回 fallback。 */
    get(key: string, fallback: number): number
    get(key: string, fallback: boolean): boolean
    get(key: string, fallback: string): string
    get<T extends Json>(key: string, fallback: T): T
    get(key: string): Json | undefined
    /** 同步保存，所有键合计最多 64 KiB。不要保存凭证。 */
    set(key: string, value: Json): void
  }
  tasks: {
    /** 1 至 600000 毫秒的单次延时，最多同时一个。 */
    delay(ms: number): Task<null>
    /** 取消申请已受理时返回 true，实际结果仍以终态事件为准。 */
    cancel(id: Task): boolean
  }
  library: {
    /** 唤起系统选书，不需要访问整库。 */
    pick(): Task<Book & { book: BookHandle }>
    /** library.read · 默认 10 本，最多 20 本。翻页后上一页句柄失效。 */
    list(query: { cursor?: Cursor | null; limit?: number; missingCover?: boolean }):
      Task<{ items: Book[]; nextCursor: Cursor | null }>
  }
  net: {
    /** network · 打开系统联网面板。 */
    connect(): Task<true>
    /** network · 仅声明的 HTTPS 来源。response 决定结果类型，流上限 32 MiB。 */
    request<R extends RequestOptions>(options: R): Task<Responses[R["response"]]>
  }
  assets: {
    /** 解码下载流，宽高各不超过 256。 */
    preview(stream: Stream, size: { width: number; height: number }): Task<ImageHandle>
    /** cover.write · 宿主要求逐本确认。 */
    applyCover(book: BookHandle, image: ImageHandle): Task<true>
    /** font.install · 安装 TTF，返回文件名。管理需重新列举。 */
    installFont(stream: Stream): Task<{ fontId: string }>
  }
  accounts: {
    /** account · 打开同源会话，凭证由宿主管理。 */
    open(options: { origin: string }): Task<{ account: Account; authenticated: boolean; accountId: string }>
    /** account · 明确注销。不要在退出插件时调用。 */
    clear(account: Account): Task<true>
  }
  imports: {
    /** book.import · 用户确认后整本导入，name 仅接受 TXT 或 EPUB 文件名。 */
    file(stream: Stream, options: { name: string }): Task<{ bookId: string }>
    /** book.import · 开始或恢复事务。已完成时直接取得 bookId。 */
    begin(source: ImportSource): Task<{ tx: Transaction; nextIndex: number } | { bookId: string }>
    /** book.import · index 从 0 开始，收到确认后再提交下一章。TXT 事务可直接传 UTF-8 text。 */
    append(tx: Transaction, chapter: { index: number; uid: string; title: string } & (
      { content: Stream; text?: never } | { text: string; content?: never }
    )): Task<{ nextIndex: number }>
    /** book.import · 校验并正式入库。 */
    commit(tx: Transaction): Task<{ bookId: string }>
    /** book.import · 当前账号最多 64 条断点。 */
    list(query: { origin: string; account: Account }): Task<{ items: PendingImport[] }>
    /** book.import · 用户确认后丢弃指定断点。 */
    discard(checkpoint: Checkpoint): Task<true>
  }
  fonts: {
    /** font.install · 取得当前会话的字体句柄。 */
    list(): Task<{ items: Font[] }>
    /** font.install · 宿主显示试排。 */
    preview(fontId: FontHandle): Task<true>
    /** font.manage · 确认后应用到阅读或系统。 */
    apply(fontId: FontHandle, target: "reading" | "system"): Task<true>
    /** font.manage · 移走未使用的存储卡字体。 */
    remove(fontId: FontHandle): Task<true>
  }
  device: {
    /** 电量、连接与存储状态。容量单位为字节。 */
    info(): Task<DeviceInfo>
    /** 请求电子纸全刷。 */
    refresh(): Task<true>
  }
  reading: {
    /** reading.read · 从今天起逆序 93 天，单位为秒。 */
    days(): Task<{ today: number; streak: number; seconds: number[] }>
    /** reading.read · 索引 0 至 19999。记录不存在时只返回 count。 */
    excerpts(index: number): Task<Excerpt>
  }
  dictionary: {
    /** dictionary.read · 查询本机词典，未找到时返回 NOT_FOUND。 */
    lookup(word: string): Task<string>
  }
  standby: {
    /** standby.write · 选择内置模板，false 表示仍需解锁。 */
    apply(index: 0 | 1 | 2): Task<boolean>
  }
}
