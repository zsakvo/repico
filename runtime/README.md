# 固件内插件运行时

开发插件请参阅[小纸 Pico 插件 SDK](../spec/plugin-sdk.md)。以下说明用于维护固件。

`generate.py` 从第三方 Micro QuickJS 标准库表移除命令行程序的全局函数。宿主只把封闭的 C 函数传给固件内的 `bridge.js`。每个函数固定对应一个方法。启动程序返回的事件分派函数由 C 端持有，应用通过 `createApp(sdk)` 接收公开对象。每次启动都复核清单与脚本摘要，完整匹配时从设备端记录恢复选择，启动凭据仍只消费一次。存储卡上的入口始终以限长源文本解析。

一次回调完成后，宿主将视图复制到有界的原生缓冲区，比较前后两棵树并标出变化矩形。绘制和命中测试共用同一份节点数据。文字绘制前应将 `script_region()` 传给字体渲染器做像素裁剪。系统选择页在屏幕成功提交后由 `script_shown()` 启用点按。异常退出或介质移除用 `script_abandon()`，跳过可能写盘的 `onStop`。

## 生成和验证

在项目根目录运行以下命令。生成器需要小端 64 位主机、C 编译器和 Python 3。只有改动标准库表或引擎时才需要执行第一条命令。

```sh
python3 -B runtime/generate.py
python3 runtime/precompile.py
python3 runtime/precompile.py --check
python3 runtime/tests/run.py
python3 tools/bundle_apps.py
python3 runtime/tests/apps.py build/sdk-card/pico-apps
python3 runtime/tests/startup.py
```

`precompile.py` 对同一份源码重复编译并比较结果，输出文本回退 `bridge.inc` 和含有 32 位、64 位两个分支的 `bytecode.inc`。字节码加载器不会验证输入，只允许接收固件内常量。每个上下文在堆配额内保留可重定位副本。编译时加 `-DSCRIPT_TEXT_BRIDGE` 可直接运行源文本作对照。

二维码节点限制为 1 到 512 个 UTF-8 字节，不能包含零字节。二维码模块按整数像素对齐，四周至少留四个空白模块。macOS 配有 Swift 时，测试会用 Core Image 从画布像素独立解码。前台定时任务用单调时钟计时，与服务任务共享 ID。每会话同时最多一个定时任务，退出时随会话销毁。系统弹窗期间暂停投递，关闭弹窗后处理到期任务。

打包应用测试通过本地数据回放覆盖登录页、扫码等待与取消、书架、目录和下载任务序列。回放只检查应用、运行时和事件传递，不测试真实服务器、账号及存储卡入库操作。

主机测试链接生产版引擎、授权检查、私有存储和视图渲染，异步服务使用确定性测试替身。测试依赖随项目安装的 cJSON，非 macOS 主机还需 libcrypto。手工测试时先用 `runtime/tests/build.sh /tmp/script-cli` 生成命令行工具，再执行 `/tmp/script-cli 临时应用目录 tap:120,200 key:1`。设置 `TEST_GRANT=1` 可在测试工具内明确授予清单权限。应用可能在临时目录内保存私有设置。

激活 ESP-IDF 6.1 后可运行 `python3 runtime/tests/bridge32.py /path/to/qemu-system-xtensa`。它在临时 ESP32-S3 QEMU 项目中使用 8 MiB 模拟 PSRAM 和 128 KiB JS 预算反复启动预编译桥、强制垃圾回收、点按和局刷。此测试仅检查运行时和回调生命周期。启动基准每轮重建上下文，保留主机文件系统缓存，耗时仅供同一环境比较。
