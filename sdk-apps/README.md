# SDK 应用

每个 `org.pico.*` 目录是一份独立包，入口为 `createApp(sdk)`。应用代码只调用公开 SDK。测试目录不随包安装。

| 目录后缀 | 交互和存储 |
| --- | --- |
| hello | 设备信息、灰阶、触控、返回键测试和本地自测。侧键均产生返回事件，应用无法区分左右。中键由系统处理 |
| tiles | 四向滑动或点按方向。可撤销一步，保存步数、棋盘和得分，达到 2048 后可继续挑战 |
| go | 11 × 11 双人或人机五子棋。黑先，无禁手，五连或以上获胜。先选点再确认，人机模式悔棋撤回一轮 |
| covers | 支持单本选择和缺封面筛选。可直接切换来源，逐本点图后由系统确认 |
| fonts | 按类别下载字体。安装后可在本地字体列表预览、分别设置阅读或系统字体、删除闲置外部字体 |
| weread | 扫码登录，查看书架与章节。记住列表或封面偏好，云端在读章节显示墨线。书封缺失时使用本地绘制的灰阶封面。支持按章解码并下载为本地 TXT 图书，断点续传与管理未完成记录 |
| reading | 近 93 天阅读时间、连续阅读天数、原文摘录 |
| standby | 月历、每周阅读时间、恢复系统锁屏 |
| dictionary | StarDict 本机纯文本词典，英文键盘与最近查询 |
| library | 古登堡计划 OPDS，亦可自行配置匿名 HTTPS WebDAV |

最后四个应用的源码在 `sdk-examples/`，均列入 [release.json](release.json) 随本轮固件安装。解压后目录为 `/pico-apps/<id>/`。

## 网络边界

获取封面会将所选书名发往界面标明的来源。中文、英文维基百科采用 [MediaWiki PageImages](https://www.mediawiki.org/wiki/API:Page_info_in_search_results)，词条配图可能与书封无关。其他来源为起点、刺猬猫和豆瓣读书，网页结构及可用性可能变化。豆瓣检索和中图请求均标明豆瓣图书首页作为来源页。主机对照中，三张中图在缺少来源页时均返回 HTTP 418，补上后均返回 JPEG。用户可切换来源。应用不会绕过拒绝或向其他来源自动重试。

[Open Library](https://openlibrary.org/dev/docs/api/search) 使用书名查询和封面编号取图。图片服务器可能重定向到未授权的 Archive.org 子域，设备将拒绝访问。主机检查优书网时收到 HTTP 403，番茄搜索接口返回空正文，这两个来源的在线成功路径尚未验证。

字体来自 Google Fonts，包含 [霞鹜文楷 TC](https://github.com/google/fonts/tree/main/ofl/lxgwwenkaitc)、[马善政楷书](https://github.com/google/fonts/tree/main/ofl/mashanzheng) 、[站酷小薇](https://github.com/google/fonts/tree/main/ofl/zcoolxiaowei) 等八款。下载的是远端主分支的 TTF，显示大小为估算值，包内不内置字体。

微信读书认证请求仅发送至 weread.qq.com。书封来自清单许可的 HTTPS 站点，下载时不附带账号。应用启动时通过宿主检查账号，已登录时自动同步书架。未登录时点“扫码登录”，用微信扫码并确认，二维码最长等待两分钟。认证凭据由宿主保管，脚本只接收账号句柄和登录状态。点“账号”可清除书架缓存，或确认退出登录。书架按宿主签发的账号标识核对缓存，最多保留前 72 本的书目信息。仅展示服务返回的云进度和对应章节，不上传本地阅读进度。

微信读书的下载功能依赖打包时加入的协议库。缺少协议库时只能查看目录。选择图书后可点“下载到本地”，参考 [Glint 的下载与存储流程](https://github.com/xiixiixixi/glint-reader/blob/main/components/weread/include/wr_store.h) 通过阅读页获取 `psvts` 票据，按章请求 `/web/book/chapter/e_0`（出版书续取 `e_1`、`e_3` 并解码分片与 XHTML 转纯文本；TXT 书解析 `content` 或续取 `t_0`、`t_1` 分片并规范化换行），对空对象或 HTTP 403 自动刷新票据重试一次，无法获取的章节写入占位行后继续。每章按本地阅读器目录规则生成标题并去重首行重复标题，通过 `imports.begin` / `imports.append` / `imports.commit` 逐章写入 UTF-8 TXT 并保存断点，中途停止或断网后可从已完成章节续传。目录版本由章节编号和字数生成，无法识别编号和字数均未变的正文替换。

## 外部词典示例

`../sdk-examples/org.pico.dictionary` 使用 `dictionary.read` 权限查询本机 StarDict 词库。英文键盘支持空格、连字符和撇号。最近 16 个查询成功的词条保存在私有存储中。中文请从阅读正文选词后调用系统查词。

## 验证

在本目录运行 `node --test tests/*.test.js`。测试使用独立内存存储和可控任务事件，覆盖存档、棋局、异步顺序、来源切换、取消竞争和权限失败。每次事件后检查主要页面的高度预算和操作 ID。此测试无法验证设备上的网络、图片解码、字体安装、触摸或刷屏。

在同目录可另用主机引擎验证脚本加载和落子恢复。测试副本与源码分开，避免在应用目录生成存档。

```sh
work="$(mktemp -d)"
cp -R org.pico.* "$work/"
../runtime/tests/build.sh "$work/appcli"
TEST_GRANT=1 "$work/appcli" "$work/org.pico.go" tap:342,526 tap:542,1122 tap:342,581 tap:542,1122
TEST_GRANT=1 "$work/appcli" "$work/org.pico.go"
```

第二次启动应能看到“已下 2 手”。主机工具中的服务桩无法验证真实安装或换封面成功。

## 独立安装的插件

在工程根目录执行 `python3 tools/bundle_apps.py --package sdk-examples/org.pico.readlist`，可把最后一个目录换成下表任一个目录。生成的单包在 `build/` 中，解压至卡根目录，退出 USB 共享并重新扫描。这些包不占用固件种子，均无需联网或书架批量读取权限。

| 目录 | 用法 |
| --- | --- |
| org.example.calendar | 静态月历，翻月与回到今天 |
| org.pico.readlist | 系统选书，最多 100 项，支持换序、已读标记与确认移出。只保存标题快照和 ID，不改变全局进度。移走原书后可手动清理 |
| org.pico.desk | 5、15、25、45 分钟专注，双人计分与四张预设阅读待办。计时仅在前台进行，每分钟更新，退出后保留时长选择、得分与待办 |
