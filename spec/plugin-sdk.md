# 小纸 Pico 插件 SDK

SDK 1 · 2026-12-19 · 开发预览版

本页与[宿主服务详解](plugin-sdk-services.md)共同说明小纸 Pico 的公开插件接口。所有应用使用同一个包格式、入口、对象模型、权限和错误约定。系统附带的应用可以由外部开发者用相同工具、相同公开接口重建。平台内部的驱动、JS 引擎、存储格式和服务分派方式均不构成插件协议。

## 1. 第一个应用

推荐从 [TypeScript 脚手架](../docs/plugin-development.md) 开始。类型声明、清单提示和打包器随项目提供。以下展示设备实际加载的 JavaScript 入口。

将包放在 TF 卡的 `/pico-apps/org.example.hello/`。清单文件为 `manifest.json`，入口固定为 `main.js`，可选字段 `icon` 为内置符号名（例如 `apps`），`detail` 为应用简介。当前包由清单和脚本两个文件组成。

```json
{
  "id": "org.example.hello",
  "name": "你好",
  "version": "1.0.0",
  "sdk": 1,
  "permissions": {
    "required": [],
    "optional": []
  },
  "origins": []
}
```

```js
function createApp(sdk) {
  var count = 0;
  return {
    onStart: function () {
      count = sdk.store.get("count", 0);
    },
    onEvent: function (event) {
      if (event.type === "action" && event.id === "hello") {
        count += 1;
        sdk.store.set("count", count);
      }
    },
    render: function () {
      return sdk.ui.page({
        title: "你好",
        children: [
          sdk.ui.text("已点击 " + count + " 次"),
          sdk.ui.button("hello", "点一下")
        ]
      });
    },
    onStop: function () {}
  };
}
```

脚本使用 ES5 语法，唯一宿主注入点是 `createApp(sdk)` 的参数。引擎标准语言对象可用。没有第二套全局 API、原生命令透传、旧包转译模式或仅供随附应用使用的扩展对象。

## 2. 安装、版本和授权

宿主从卡上的 `/pico-apps/` 目录发现插件。应用目录的名称与 `id` 一致。使用小写反向域名，最多 48 字节，每段以字母开头，可以包含数字和连字符。版本为三段十进制整数，主版本字段固定为 `"sdk": 1`。名称、简介、符号名分别最多 95、63、31 个 UTF-8 字节。两个权限数组和来源数组均为必填项。重复键、未知字段、无效来源和旧清单会被跳过，原文件保留。

在 `pico-next` 目录可单独构建[月历示例](../sdk-examples/org.example.calendar/main.js)。输出为 `build/org.example.calendar.zip`。解压到 TF 卡根目录后重新扫描。单包构建不改动固件种子或其他应用。仅在设备解除用卡或 USB 交由电脑独占时更新，保留原目录备份。

```sh
python3 tools/bundle_apps.py --package sdk-examples/org.example.calendar
```

- 基础界面、时间、私有存储和前台事件无需授权。选书只返回用户选定的图书。必需权限不可满足时阻止启动。可选权限首次默认关闭。确认启动后，设备记住该应用包的选择，包括关闭的可选项。相同内容重开或重启后无需再确认。在「全部应用 → 存储卡」长按应用可更改或撤销授权。返回键不改变授权。
- 联网必须声明 `network` 和 1 至 24 个完整小写 HTTPS 来源。每项最多 95 字节，可显式指定端口，无路径和通配符。每次跳转检查目标。普通请求不发凭证。仅允许通过账号句柄发起同源认证请求，不能自定义任意请求头。
- 启动器每次检查完整清单和入口脚本的组合摘要，匹配已保存记录才签发本次启动凭据，加载时再次核对。修改文件内容（包括来源或权限）后需重新确认。记录存放在设备 NVS 或网页模拟器的独立虚拟存储中。记录缺失、无效或存储失败时不自动授权。原样重装同一个包仍可复用授权，卸载前可先撤销。随附应用与第三方应用规则相同。
- 当前没有发布者签名验证。应用存储按目录和包内容隔离。同版本、同内容重开会保留数据，改动脚本或清单会进入新的空存储，旧数据留在原目录。普通存储不能保存密钥。尚无跨版本迁移和独立升级自动回退保证。

## 3. 生命周期和返回

| 时机 | 插件回调 | 宿主保证 |
|---|---|---|
| 创建 | `onStart(context)` | 一次会话调用一次。只传经授权的启动上下文 |
| 首屏或状态变化 | `render()` | 返回一个视图树。宿主比较新旧视图并合并刷新 |
| 触摸、返回、进度、完成 | `onEvent(event)` | 串行分发。每批事件后重绘一次，无并发重入 |
| 正常退出 | `onStop(reason)` | 先停止事件投递，再释放资源。异常、断电时不保证调用 |

`render` 只读状态，不得发请求、写文件或消费事件。点按产生 `{type:"action", id:"…"}`。底部两侧键发送 `{type:"back"}`，插件退一层并返回 `true` 表示已处理，否则宿主退出。中键由系统直接回桌面。左右和上下滑动产生 `{type:"swipe", direction:"left"}`，方向还可为 `right`、`up`、`down`。锁屏、USB 用卡、休眠和强制退出由宿主裁决。需持久化的状态在操作发生时保存。

## 4. 所有方法共用的结果模型

同一设备和 SDK 版本对所有发布者公开同一组方法。同步方法直接返回值，失败抛出含 `code` 与 `retryable` 的错误。异步方法受理后返回会话内唯一的 `taskId`，未受理则同步抛错，不产生事件。所有已受理的任务复用以下事件。

```js
{type:"progress", taskId:7, completed:3, total:12}
{type:"result", taskId:7, ok:true, value:{bookId:"b17"}}
{type:"result", taskId:8, ok:false, error:{code:"OFFLINE", retryable:true}}
```

进度可合并，未知总量为 `null`。每个任务在宿主有且只有一个终态。仍在运行的所属会话收到一次结果。会话销毁后不投递，不能向新会话补发旧结果。插件用任务 ID 丢弃已换来源或页面的响应。

| 错误码 | 建议操作 |
|---|---|
| `UNSUPPORTED`、`DENIED` | 设备缺能力或用户未授权。隐藏相应动作或解释授权入口 |
| `OFFLINE`、`TIMEOUT`、`HTTP` | 提供联网或重试。HTTP 错误带状态码，限流时遵守服务端等待时间 |
| `AUTH_REQUIRED`、`STALE` | 重新登录或重新选择资源，禁止盲目续写 |
| `INVALID`、`LIMIT`、`BUSY` | 修正输入、降低批量或等待资源释放 |
| `NO_SPACE`、`MEDIA_GONE`、`IO` | 清理空间、恢复挂载或检查介质后重新查询状态 |
| `NOT_FOUND` | 未查到词条，提示换词或检查词典 |
| `CANCELLED` | 停止当前操作，保留已确认的断点 |

`retryable` 指同一输入是否适合再次提交。用户拒绝、账号过期、版本冲突和介质变化均不得自动循环重试。取消和提交竞争时只允许一个结果，已完成提交不能报告为已取消。


## 5. 能力表

所有方法都在同一 `sdk` 对象中。前台同时允许一个宿主服务任务和一个延时任务。对应任务位被占用时返回 `BUSY`。

| 成员 | 返回方式与权限 | 用途 |
|---|---|---|
| `sdk.ui.page(spec)`、`text(value)`、`button(id, label)`、`grid(spec)`、`image(handle)` | 同步，基础 | 生成节点。网格项携带操作 ID，宿主计算触摸区域与局刷范围 |
| `sdk.ui.list`、`tabs`、`pager`、`progress`、`switch`、`emptyState` | 同步，基础 | 列表、标签、分页、进度、开关与空状态 |
| `sdk.ui.dialog`、`confirm`、`sheet`、`touchpad` | 同步，基础 | 对话框、确认、底部选单与触摸测试格 |
| `sdk.ui.qr(text)` | 同步，基础 | 生成高 400 像素的二维码节点，内容最多 512 个 UTF-8 字节 |
| `sdk.tasks.delay(ms)` | 异步，基础 | 1 至 600000 毫秒的一次性延时，接受取消，退出后不再投递 |
| `sdk.clock.now()`、`monotonic()` | 同步，基础 | 本地日期与校时状态、单调毫秒数。计时不依赖逐秒刷新 |
| `sdk.store.get(key, fallback)`、`set(key, value)` | 同步，基础 | 小型 JSON 值。限额内单键原子替换，写入失败保留旧值 |
| `sdk.tasks.cancel(taskId)` | 同步，基础 | 返回是否已接收取消请求，任务真实结果看终态事件 |
| `sdk.library.pick()` | 异步，用户选取 | 系统选书，返回所选书的 ID、标题及当前操作句柄 |
| `sdk.net.connect()`、`request(options)` | 异步，`network` | 唤起系统联网面板，按获准源请求有限 JSON、文本或流句柄 |
| `sdk.assets.preview(stream, size)` | 异步，基础 | 限像素解码并返回缩略图句柄，超限返回 LIMIT |
| `sdk.assets.applyCover(book, image)` | 异步，`cover.write` | 用户确认后从对应原图生成目标封面。拒绝时原封面不变 |
| `sdk.library.list(query)` | 异步，`library.read` | 分页摘要，返回 `items` 和 `nextCursor`。索引变化返回 STALE，重新查询 |
| `sdk.assets.installFont(stream)` | 异步，`font.install` | 宿主校验并请求确认安装，返回字体标识 |
| `sdk.accounts.open(options)`、`clear(account)` | 异步，`account` | 打开来源绑定的账号会话或明确注销。返回的会话句柄仅供宿主认证请求使用 |
| `sdk.imports.begin(source)`、`append(tx, chapter)`、`commit(tx)` | 异步，`book.import` | 开始或继续事务、提交一章、完成成书。事务绑定来源及版本 |
| `sdk.imports.list(query)`、`discard(checkpoint)` | 异步，`book.import` | 本应用当前账号的断点摘要。插件应先向用户确认再删除指定断点，不能删除成书 |
| `sdk.imports.file(stream, options)` | 异步，`book.import` | 逐本确认后导入公开下载的 TXT 或 EPUB |
| `sdk.fonts.list()`、`preview(fontId)` | 异步，`font.install` | 字体目录与宿主试排 |
| `sdk.fonts.apply(fontId,target)`、`remove(fontId)` | 异步，`font.manage` | 设为阅读或系统字体，或将未使用的卡上字体移入回收站 |
| `sdk.device.info()`、`refresh()` | 异步，基础 | 状态与存储信息、请求纸屏全刷 |
| `sdk.reading.days()`、`excerpts(index)` | 异步，`reading.read` | 近 93 天的阅读秒数、按索引取摘录 |
| `sdk.dictionary.lookup(word)` | 异步，`dictionary.read` | 查询本机词典 |
| `sdk.standby.apply(index)` | 异步，`standby.write` | 选择内置锁屏模板 |

[宿主服务详解](plugin-sdk-services.md)中列出了各项结果字段、句柄失效条件和网络书库的打包示例。

### 实际参数与资源上限

- 每屏除页面标题外最多 160 个绘制节点，字符串合计 32 KiB。分页、底部按钮和弹层也占用节点。操作 ID、标签、说明、图片句柄分别最多 80、1024、1024、128 个 UTF-8 字节。
- `sdk.clock.now()` 返回 `year,month,day,hour,minute,second,weekday,timestamp,synced`。UTC+8，月份从 1 起，周日为 0，时间戳单位毫秒。`synced` 只判断年份达到 2020，不能据此认定已通过网络校时。
- `sdk.library.pick()` 返回 `{bookId,title,author,hasCover,book}`。`sdk.library.list({limit:10, missingCover:true, cursor:null})` 默认每页 10 本，最多 20 本。只接受上一页返回的游标。摘要含 `bookId,title,author,hasCover`，可操作的卡上图书另附当页有效的 `book`。两种入口均须用 `book`、单独的 `cover.write` 权限与用户逐本确认来修改封面。
- 支持 HTTPS GET、POST 及匿名 WebDAV 目录查询 `PROPFIND`。POST 的 `body` 为 JSON 对象或数组。匿名文本、普通 JSON 和流分别限制为 160 KiB、96 KiB 和 32 MiB。带账号的 JSON 与文本上限是 768 KiB，字段扫描上限是 4 MiB。解析和回调仍受内存及时间限制。`referer` 须在清单内，跨源仅允许匿名 GET 指定来源根页。流进度以字节计，未知总量为 `null`。同时保留最近四个流及关联预览。图片不超过 8 MiB 和 1,048,576 像素，`preview` 第二参数为 `{width:256,height:256}`，每边最大 256。字体安装支持 TTF。
- 清单 8 KiB，脚本 192 KiB。堆预算为普通包 512 KiB、联网包 1536 KiB、账号包 2560 KiB。启动预算 2 秒，普通 JS 回调 400 毫秒。异步任务事件每 256 字节额外分配 1 毫秒解析时间，单次回调合计最多 2 秒。私有 JSON 总计 64 KiB，键长为 1 至 80 个 JS 码元。文件操作和任务提交不能放在 `render()` 中。
- 流和图像句柄只在所属会话与挂载期间有效。会话切换或拔卡后重新选择资源。退出时宿主停止投递并回收资源。

### 插件界面规范

宿主在 684 × 1216 的纸屏上绘制状态、圆形返回键与标题栏。正文左右各留 40 像素。点左上角返回与底部侧键发送同一返回事件。插件通过操作 ID 响应点击，不需要自己测量触摸区域。标题和正文使用常规字重。

`sdk.ui.page` 接受 `title`、`children`、`layout`、`footer`、`pager` 和 `overlay`。布局可选 `"plain"`、`"hero"`、`"list"`，省略时按普通布局处理。列表用独立的 `label` 和 `detail` 字段。下例可放入 `render()`。

```js
var ui = sdk.ui;
return ui.page({
  title:"我的书单", layout:"list",
  children:[
    ui.tabs({selected:"all",items:[{id:"all",label:"全部"},{id:"new",label:"未读"}]}),
    ui.list({items:[{id:"book.0",label:"第一本书",detail:"尚未开始"}]})
  ],
  pager:ui.pager({page:1,total:2,prev:"prev",next:"next"}),
  footer:[ui.button("reload","刷新")]
});
```

正文高度预算在无页脚时为 1020 像素，有底部按钮时为 900 像素，有分页时为 808 像素。超限会导致渲染失败。列表和网格需在插件内分页。

| 节点 | 用法和高度 |
|---|---|
| `ui.text(value,{style:"hint",height:56})` | 样式可选 `hint`、`subtitle`、`title`、`metric`。高度 50 至 500，默认 56。简介布局首个无样式文本默认 420 |
| `ui.button(id,label,{primary:true,disabled:false})` | 正文按钮 76，列表布局中 96。页脚 `footer` 最多放三个等宽按钮 |
| `ui.list({items:rows,rowHeight:96})` | 每行可用 `id,label,detail,disabled`，高 64 至 160。无 ID 或禁用时不可点 |
| `ui.tabs({items:tabs,selected:id})` | 1 至 5 个标签，按 ID 选中，高 72 |
| `ui.pager({page:1,total:3,prev:"prev",next:"next"})` | 仅放在页面的 `pager`，页码从 1 开始。首尾自动禁用越界按钮 |
| `ui.progress({value:0.5,label:"下载中"})` | 数值从 0 到 1，高 80 |
| `ui.switch({id:"opt",label:"启用",checked:true})` | 高 80。收到操作后由插件更新布尔值 |
| `ui.emptyState({title:"暂无图书",detail:"可先导入"})` | 高 260 |
| `ui.image(handle)`、`ui.qr(text)` | 单图高 224，二维码高 400 |
| `ui.grid({columns:2,items:cells,imageRows:true})` | 1 至 12 列。格子可带 `id,label,image,selected,marked,disabled`。普通行默认高 76，超过六列时 54，图片行 224 |
| `ui.touchpad({columns:4,rows:6,marked:[0]})` | 最多 12 列、20 行、160 格，仍受正文高度限制。操作 ID 默认为 `touch.` 加从 0 开始的序号 |

网格可选 `style` 值为 `plain,image,tiles,board,directions,palette,touchpad`，色阶格的 `shade` 为 0 至 15。自定义 `rowHeight` 范围为 50 至 400，图片行至少 112。候选封面可用两列网格并在下载前设置 `imageRows:true` 预留四个位置。

将 `ui.dialog({title,message,buttons})`、`ui.confirm({title,message,cancel,confirm})` 或 `ui.sheet({title,items})` 放在 `overlay`。这里列出的是参数字段，ES5 脚本需写明各字段的值。对话框接受一至两个按钮，确认框的取消和确认字段各传一个按钮。底部选单支持 1 至 9 项。插件在处理操作或返回事件后清除弹层状态。插件自绘确认框不能替代宿主权限确认。

## 6. 封面、账号与图书入库示例

以下调用均相对于工厂参数 `sdk`，例如 `library.pick()` 的完整写法为 `sdk.library.pick()`。

### 搜索与更换封面

清单必需权限为 `network` 和 `cover.write`，`origins` 列出用户选用的检索与图片来源。无需整库读权。调用 `library.pick()` 后即展示候选网格。按需 `net.connect()`，再以 `net.request({url: url, method: "GET", response: "json"})` 获得搜索结果。插件提取候选并用 `response: "stream"` 取图，交给 `assets.preview`。用户选择后调用 `assets.applyCover`。

插件保存当前来源、查询代次和任务 ID。切源时取消旧任务，旧响应即使先于取消完成，也不能覆盖新候选。图片句柄绑定下载源、会话和原图暂存，选择时复核身份，避免将缩略图当原图保存。批量筛选缺图书籍才需要 `library.read`。

### 账号与扫码

清单声明 `network`、`account` 和 HTTPS 来源。用 `accounts.open({origin: origin})` 取得 `{account,accountId,authenticated}`。未登录时 `accountId` 为空字符串，首次登录由插件展示 `ui.qr(url)`，用 `tasks.delay(3000)` 触发下一次查询。登录响应交给宿主处理，以下为一次请求的参数示例。

```js
sdk.net.request({
  url: statusUrl, account: handle, response: "auth",
  auth: {idCookie:"session_id", secretCookie:"session_key",
         idField:"userId", secretField:"sessionKey"}
})
```

宿主读取指定 Cookie 或 JSON 字段。返回 `{authenticated,persisted,accountId}`。登录成功且未持久化时必须提示用户仅本次有效。正常退出仅释放句柄，再打开同一包时可复用设备 NVS 中的会话。清单、脚本或来源变化均不能继承。注销用 `accounts.clear(account)`。认证请求遇到 HTTP 401 需重新登录。

已登录请求传入 `account`，目标须与账号同源。用 `response:"field", field:"name"` 可从较大响应里提取一个带引号的标量或十进制整数。字段名仅接受字母、数字和下划线，最长 48 字节。设备端对 `field` 响应分块扫描，最多读取 4 MiB，保留 16 KiB 窗口，标量内容上限 128 字节。不要用它解析重复字段或嵌套对象。完整交互见[微信读书示例](../sdk-apps/org.pico.weread/main.js)。源包可附带 `library.js`，打包时合入入口，卡上仍只有一份脚本。

### 分章导入与恢复

公开目录整本下载见[网络书库与整文件导入](plugin-sdk-services.md#网络书库与整文件导入)。以下账号事务额外声明 `book.import`。宿主保管文件和路径，只接受同一登录会话发起的流。示例中每一步都等待上一步的成功事件。

1. 调用 `imports.begin({account:handle,origin:origin,workId:id,revision:rev,title:name,author:author,count:n,format:"txt"})`（`author` 可选，TXT 事务首章前写入书名与作者）。返回 `{tx,nextIndex}`，索引从 0 开始。已完成的作品可能直接返回 `bookId`。TXT 支持 1 至 65535 章，总量受 128 MiB 上限约束。整本 EPUB 使用 `format:"epub",count:1`。新建的 EPUB 事务在校验通过、准备写入文件时才保存断点，下载失败和格式错误不会新增空记录。
2. 用 `net.request({url:url,account:handle,response:"stream"})` 获取流句柄，或用 `response:"text"` 在插件内解码章节正文。调用 `imports.append(tx,{index:i,uid:uid,title:title,content:stream})`（或 TXT 模式传 `text:utf8Text`，单次请求参数上限 768 KiB，与 `content` 二选一）。收到确认再推进。只允许原样重放最近一次提交，乱序或内容冲突返回 `STALE`。TXT 每章为 UTF-8，EPUB 需通过容器和书目结构检查。
3. 调用 `imports.commit(tx)`，成功后取得 `bookId`。成书位于卡上 `/books/PicoNext/`。同一事务重复提交先校验成书，不覆盖不同内容的文件。
4. 用 `imports.list({origin:origin,account:handle})` 取回 `items`，最多 64 条。每项含 `checkpoint,workId,revision,title,nextIndex,count`。用户确认后可用 `imports.discard(checkpoint)` 删除暂存。续传从已确认章节开始，半个文件需重新请求。账号、包或目录版本变化时不可沿用原事务。

## 7. 契约如何维护

- [统一异步方法表](../runtime/sdk_tasks.def)已同时用于解释器注册与宿主权限分派。正式发布前将稳定的清单字段、方法、参数、权限、事件和错误集中到一份机器可读描述。从同一来源生成公开手册、宿主绑定校验、模拟器桩和一致性测试。届时本页只保留生成的接口表和使用案例。
- 发布测试用不同发布者重建同一示例。相同授权下验证相同行为，拒绝时验证相同错误。对未知主版本、非法清单、过期句柄、撤权、任务竞争、拔卡和中断升级运行同一组测试。
- 新增功能先说明插件完成不了的具体操作、最小所需授权、预算和失败语义。变更必须对所有作者有文档和示例。服务商适配、业务重试和页面布局留在插件包中。
- 后续待验证部分包括包身份验证、认证响应映射与真机资源上限。未经真机验证，不作为已支持能力发布。
