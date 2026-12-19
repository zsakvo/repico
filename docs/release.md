# 发布检查表

## 源码

- [ ] 从待发布提交做一次全新检出，记录提交号、ESP-IDF 版本、目标芯片、分区表和测试环境。
- [ ] 运行 `python3 tools/check_repo.py` 和 `make test`。核对 Git 历史、子目录许可、资源来源和 Git 作者信息。检查器仅覆盖当前跟踪文件的部分风险。
- [ ] 运行 `make firmware`、`make inspect`、`make test-full` 和 `python3 -B tests/maintenance.py`。构建后确认 `git status --short` 没有意外变化。
- [ ] 需要另行提供源码 ZIP 时用 `git archive --format=zip --prefix=pico-next/ -o ../pico-next-source.zip HEAD`。不要打包整个工作区。

## 固件与应用包

- [ ] 从干净的公开配置构建，确认 `PICO_LOCAL_ICONS=OFF`。只选择核对过的应用镜像和插件 ZIP，排除启动器、分区表、整片镜像、设备备份、日志和编译缓存。
- [ ] 依照[第三方清单](../THIRD_PARTY.md)复核本次实际编入的组件。准备许可证及版权声明、对应源码、构建配置、工具链版本和必要的重新链接材料。未完成核对前先只发布源码。
- [ ] 用测试卡和匹配分区的开发设备验证备份、写入、回读、启动、回退及存储卡重挂载。逐项测试阅读、开关机、触控、无线、插件权限、异常恢复和 USB 弹出。
- [ ] 记录实测与模拟的区别、已知限制、数据格式变化、目标分区和回退步骤。联网成功需要设备端真实响应，模拟回放仅作为自动化回归。
- [ ] 为最终交付物生成 SHA-256，核对下载后文件。以 macOS 为例，在仓库根目录运行以下命令。

```sh
shasum -a 256 build-lumi/pico_next_lumi.bin build/pico-sd-apps.zip
```

## 请勿公开

设备唯一标识、备份、账号令牌、无线配置、私人图书、真实卡目录、自用图标包与未获再分发许可的素材。截图和问题样本使用自制内容。
