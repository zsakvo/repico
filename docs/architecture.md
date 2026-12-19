# 代码与数据流

## 找到改动入口

| 目标 | 起点 | 验证 |
| --- | --- | --- |
| 启动、巡检和任务调度 | [main/boot.c](../main/boot.c)、[设备状态](../platform/device.c) | `tests/device.py` |
| 实体键和触摸 | [采样](../main/touch.c)、[手势](../platform/io.c) | `tests/device_touch.py` |
| 页面布局和电子纸输出 | [ui/](../ui/)、[栅格化](../platform/raster.c)、[面板](../main/board.c) | `tests/device_panel.py` |
| TXT、EPUB、CSS 和分页 | [阅读核心](../reader/README.md) | `tests/reader_layout.py`、`tests/reader_links.py` |
| 选字、搜索、查词与摘录 | [阅读操作](../platform/study.c)、[本地数据](../platform/notebook.c) | `tests/study.py` |
| 插件控件与能力 | [运行时](../runtime/README.md)、[任务表](../runtime/sdk_tasks.def) | `runtime/tests/run.py`、`tests/sdk_services.py` |
| 应用包与安装 | [发布列表](../sdk-apps/release.json)、[打包](../tools/bundle_apps.py)、[安装](../platform/app_install.c) | `tests/sdk_launcher.py` |
| 无线和整卡共享 | [无线适配](../main/wireless.c)、[USB](../usb/components/usb_sd/) | `tests/device_network.py`、`tests/device_usb.py` |
| 编译配置 | [lumi/](../lumi/)、[main/CMakeLists.txt](../main/CMakeLists.txt)、[原厂组件](../factory/components/) | `make firmware`、`make inspect` |

## 阅读与显示

触摸和按键先转成共享事件。设备层处理锁屏、插件、阅读工具和应用导航，界面层使用同一套几何数据完成绘制与命中测试。阅读核心管理章节、字节偏移、书签和每本书的排版设置。空闲时预排下一页，正文位置、样式或方向不匹配时重新排版。

屏幕提交经过灰阶缓冲区、帧差检测、原厂面板驱动。页面的实际显示时刻晚于 UI 状态改变。刷新期间不能将先前的触点直接交给新页面。具体输入时序和电源约束见[设备说明](../spec/device.md)。

## 插件边界

设备驱动、系统级输入、渲染、账号凭据、文件提交与权限确认由宿主管理。应用处理书目展示、在线服务适配和交互流程。插件只通过 `createApp(sdk)` 接收[公开 SDK](../spec/plugin-sdk.md)。

新增能力时，先检查现有服务能否组合实现。新增宿主方法需要定义参数、权限、失败和取消行为，并同步更新桥、宿主、测试及文档。私有存储按包摘要区分。升级同名应用后，旧摘要下的数据不会自动继承。

## 数据与测试

书籍、字体和应用存放在 TF 卡。阅读记录与设置写入卡上的 `.pico-next/`。USB 整卡共享期间由电脑接管存储介质。测试使用临时目录和合成图书，避免将真实用户资料放进回归样本。

主机测试验证状态、排版、事件与渲染输出。硬件交付还要单独记录设备型号、分区、刷新方式、操作步骤和观察到的结果。
