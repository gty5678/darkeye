# 爬虫入库测试

离线用例使用临时 SQLite 数据库、回环 HTTP 服务及手写的虚构 HTML 样本。

| 优先级 | 测试类型 | 通过条件 |
| --- | --- | --- |
| P0 | 幂等 | 同一载荷提交十次，作品 ID 不变，关联和实体无重复 |
| P0 | 非破坏性更新 | 缺失、空白、空数组和无效值保留已有内容 |
| P0 | 事务 | 注入关联写入和作品更新失败，回滚本次元数据与新建实体，成功信号只在提交后发布 |
| P0 | 实体匹配 | 别名和多语言名称归到同一实体，歧义同名使本次入库失败 |
| P0 | 合并 | Chrome 和 Firefox 按来源优先级选择值，空数组回退，校验日历日期和 60 天冲突边界 |
| P1 | 故障恢复 | 启动第二个桌面测试进程恢复磁盘队列，强制中止后重启实际 Mosaic 进程，并模拟两种浏览器扩展重新启动和 SSE 重连 |
| P1 | 解析回归 | 两种扩展的 JavTxt 和 AVBase 解析器读取保存的 HTML，验证元数据、平台 ID、图片地址及回传的请求 ID |
| P1 | 并发 | 图片请求已经到达服务端时人工编辑作品，采集流程完成后保留人工备注 |
| P1 | 资源一致性 | 成功时数据库文件名指向可解码的本地 JPEG，下载或数据库封面更新失败时不留下失效引用或新增孤立文件 |
| P1 | 在线集成 | 通过运行中的 Mosaic 和新版扩展采集实际站点，检查选择的每个站点是否返回有效字段 |

## 运行离线测试

在仓库根目录执行。JavaScript 用例需要 Node.js，HTML 解析用例另外需要锁定的 DOM 测试依赖。先安装依赖再配置，CTest 才会注册对应的解析用例。

```sh
pnpm --dir apps/mosaic/tests install --frozen-lockfile
cmake --preset macos-arm64-debug-tests
cmake --build --preset macos-arm64-debug-tests --target darkeye_services_tests
ctest --preset macos-arm64-debug-tests -L crawler --output-on-failure
```

Windows 使用 `windows-msvc-debug-tests` 配置预设及 `debug-tests` 构建和测试预设。可用 `-L P0` 或 `-L P1` 单独运行相应级别。也可直接运行 `pnpm --dir apps/mosaic/tests test`。

Mosaic 使用自己的构建目录。启用 `BUILD_TESTING`，安装 Python 3 后配置并构建 Mosaic，再运行下列命令。

```sh
ctest --test-dir build/mosaic-macos-arm64-release -L crawler --output-on-failure
```

## 运行在线检查

启动 Mosaic 和一个已加载本仓库新版扩展的 Chrome 或 Firefox，选择已知存在于目标站点的作品番号。省略 `--site` 时检查 AVBase、AV男優Wiki、JavDB、JavLibrary 和 JavTxt。可重复指定 `--site`。任一所选站点无有效结果时，脚本返回非零退出码。

```sh
python3 apps/mosaic/tests/online.py --serial <已知番号> --site avbase --site javtxt
```

在线脚本只请求采集结果，不调用桌面入库接口。若要验证真实浏览器重启，可关闭整个浏览器后重新打开，再运行同一命令，确认扩展重新连接、各站返回数据。
