# SDK 1 宿主服务

本页补充[插件 SDK](plugin-sdk.md) 的参数、权限和失败处理。以下方法均返回任务 ID，示例中的结果指 `result` 事件的 `value`。等待本次终态再发起下一次服务调用。一次调用的参数数组序列化后最多 64 KiB。

## 选书与封面

- `sdk.library.pick()` 打开系统选书，用户选定一本后得到 `bookId`、`title`、`author`、`hasCover` 和 `book`。不需要全库权限。
- 有 `library.read` 授权时可用 `sdk.library.list({cursor:null,limit:10,missingCover:true})`。省略筛选条件时包含有封面的书。默认每页 10 本，最多 20 本。结果为 `{items,nextCursor}`。续页传回最近一次的游标并保持筛选条件，末页游标为 `null`。每项均含上述摘要，只有可操作的卡上图书另带 `book` 句柄。再次列举会替换这一页的句柄，单独选取的句柄独立保留。
- `bookId` 只用于识别图书。持有 `book` 仍须获准 `cover.write`，才能调用 `sdk.assets.applyCover(book,image)`。第二参数来自 `sdk.assets.preview(stream,{width:256,height:256})`。宿主针对这一本书展示封面并要求确认，不能一次授权多本。资源失效时重新选书或取图。

## 字体与设备

| 方法 | 权限 | 结果和限制 |
|---|---|---|
| `sdk.fonts.list()` | `font.install` | 返回 `{items}`，每项含 `fontId,name,bytes,reading,system,removable` |
| `sdk.fonts.preview(fontId)` | `font.install` | 宿主显示试排页，完成后返回 `true` |
| `sdk.fonts.apply(fontId,target)` | `font.manage` | `target` 取 `"reading"` 或 `"system"`，确认后仅应用到指定位置 |
| `sdk.fonts.remove(fontId)` | `font.manage` | 仅可将当前未使用的卡上字体移入回收站，内置字体受保护 |
| `sdk.device.info()` | 基础 | 读取电量、连接、存储、数量和运行时间 |
| `sdk.device.refresh()` | 基础 | 请求纸屏全刷以清除残影 |

`sdk.assets.installFont(stream)` 需要 `font.install`。安装结果中的 `fontId` 是文件名。管理和试排请从 `fonts.list()` 重新取得会话句柄，所以管理插件还需要 `font.install`。应用或移除后重新列举以更新状态。

设备结果字段为 `battery,charging,wifi,bluetooth,sdTotal,sdFree,flashTotal,flashFree,bookCount,fontCount,appCount,heapFree,uptimeMs`。容量和可用内存以字节计，桌面端的 `heapFree` 为 `null`。

## 阅读、词典和锁屏

| 方法 | 权限 | 返回值 |
|---|---|---|
| `sdk.reading.days()` | `reading.read` | `{today,streak,seconds}`，从今天起逆序 93 天的阅读秒数。日期未知时 `today` 为 0 |
| `sdk.reading.excerpts(index)` | `reading.read` | 索引从 0 到 19999。返回 `{count,text,title,chapter,day}`，没有对应记录时只含总数 |
| `sdk.dictionary.lookup(word)` | `dictionary.read` | 返回本机词典释义字符串，未命中为 `NOT_FOUND` |
| `sdk.standby.apply(index)` | `standby.write` | 选择内置模板 0、1 或 2。返回 `false` 表示设备仍需解锁 |

## 账号与断点

`sdk.accounts.open({origin:origin})` 和登录响应均含 `accountId`，未登录时为空字符串。它只用于在当前包和来源内区分账户缓存。请求仍需传 `account` 会话句柄。包内容变化后不继承旧登录和断点。扫码、同源认证、分章提交与断点恢复见[账号和入库](plugin-sdk.md#6-封面账号与图书入库示例)。

## 网络书库与整文件导入

普通 OPDS 目录使用 `sdk.net.request({url:url,response:"text"})`。WebDAV 目录使用 `sdk.net.request({url:url,method:"PROPFIND",response:"text"})`。两者都需要 `network` 和清单声明的 HTTPS 来源。WebDAV 仅支持匿名访问，固定 `Depth: 1`，查询名称、资源类型、内容类型与长度。不能指定请求体、账号、Referer 或自定义头，也不跟随重定向。目录响应上限 160 KiB。

取得目录后从已授权来源下载原文件，使用 `response:"stream"`。结果为临时流句柄，最大 32 MiB。收到成功事件后调用 `sdk.imports.file(stream,{name:"示例.epub"})`，需 `book.import`。宿主逐本确认，检查 UTF-8 TXT 或 EPUB 容器和书目结构，再移入卡上 `/books/PicoNext/`。文件名最多 150 个 UTF-8 字节，仅接受单一文件名，不能以点或空格开头，不能包含路径分隔符、控制字符或文件系统保留字符。已有同名文件时返回 `STALE`，不会覆盖。成功得到 `{bookId}`，退出后更新书架。整文件导入不需要账号，也不支持中途续传。

[网络书库示例](../sdk-examples/org.pico.library/main.js) 使用 Project Gutenberg 的 OPDS 目录。仅处理同源书目链接，每次最多展示 100 条匹配项，每屏 7 条。WebDAV 默认未配置。要使用自有目录，将源码中的 `var dav = "";` 改为如 `var dav = "https://books.example.org/dav/";`，并将 `https://books.example.org` 加入同目录清单的 `origins`。站点须有设备可验证的 HTTPS 证书。不要在 URL 或脚本中放入密钥。

```sh
python3 tools/bundle_apps.py --package sdk-examples/org.pico.library
python3 tests/sdk_library.py
python3 tests/sdk_services.py
```

在 `pico-next` 下运行。将 `build/org.pico.library.zip` 解压到卡根目录，检查最终路径为 `/pico-apps/org.pico.library/main.js`。测试使用主机回放，不验证目标站点的连通性。
