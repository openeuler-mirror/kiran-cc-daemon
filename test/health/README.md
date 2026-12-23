# health 插件测试说明

`health` 插件测试只有一个 CTest 入口：`health-system`。测试在私有 mount namespace 中加载真实 `libhealth.so`，通过真实 GIO、`statvfs`、libnotify 和 D-Bus 链路验证 `disk`、`memory` 两个子插件；逻辑边界同样由集成场景覆盖。

## 套件与文件

| 文件 | 作用 |
| --- | --- |
| `integration/main.cpp` | 测试入口：准备环境、清理，并按套件名或测试函数名分发 Qt Test |
| `integration/health-test-base.{h,cpp}` | 公共测试基类：套件/用例生命周期、插件加载与注入、通知查询、样本与挂载辅助 |
| `integration/test-health-memory.cpp` | memory 套件，5 个场景 |
| `integration/test-health-disk.cpp` | disk 套件，10 个场景 |
| `integration/test-health-plugin.cpp` | plugin 套件，6 个场景 |
| `integration/health-test-harness.{h,cpp}` | 测试环境与辅助接口：路径、注入时钟、QGSettings、meminfo/FUSE 状态文件、假通知 D-Bus 客户端、挂载控制 |
| `integration/fake-notifier/` | 假通知服务：记录通知与关闭事件，注入 action/closed，拒绝 `Notify` |
| `integration/fuse-fs/` | FUSE 测试文件系统：`statfs` 由状态文件驱动，不保存数据 |
| `integration/analyzer/` | 假 `mate-disk-usage-analyzer`，记录挂载路径参数 |
| `integration/health-test-setup.{h,cpp}` | 隔离环境准备与清理：mount namespace、测试 fstab、私有总线、FUSE、假通知服务、子进程回收 |

三个套件共用同一环境和插件实例；除 `testRepeatedActivateDeactivate` 循环 3 次启停外，每个场景各激活一次插件；`testPluginMetadata`、`testSchemaDefaults` 不激活插件。

## 隔离环境

- mount namespace：`unshare(CLONE_NEWNS)`，propagation 设为 private；`/etc/fstab` 绑定为测试 fstab；`/mnt` 为 tmpfs，创建 `/mnt/health-test-a`、`/mnt/health-test-b`。
- 磁盘：`kcd-test-fuse-fs` 以可写方式挂载，`statfs` 每次读取 `state-a`/`state-b` 的 `blocks bavail frsize` 三行；测试改写状态文件即可改变插件看到的剩余空间。
- 通知：私有 `dbus-daemon` 上运行 `kcd-test-notifyd`（占用 `org.freedesktop.Notifications`）；测试通过 QtDBus 查询通知与关闭记录、清空记录、拒绝 `Notify`、注入 action/closed。
- 配置：测试 schema 编译到临时目录并通过 `GSETTINGS_SCHEMA_DIR` 指向；插件与测试进程共用 `GSETTINGS_BACKEND=memory`，不写主机 dconf、不生成 keyfile。
- 内存：`IHealthTestInterface` 注入的 `MemorySampleReader` 读取临时 meminfo，`WallClock` 读取注入时钟；不读真实 `/proc/meminfo`、不制造内存压力。
- 分析器：临时 `PATH` 首位放置指向 `kcd-test-health-analyzer` 的 `mate-disk-usage-analyzer` 软链接，不启动真实分析器。
- 清理：测试入口跟踪辅助进程并设为 child subreaper，结束时回收被收养的 FUSE 子进程，`umount2` 卸载并删除临时目录。

插件只枚举 fstab 中的静态挂载点（`g_unix_mount_points_get()` → `g_unix_mount_at()`），测试 fstab 之外的宿主真实磁盘不进入检查。测试挂载的实际条目为 `kcd-test-fuse-fs /mnt/health-test-a fuse.kcd-test-fuse-fs`，不在 `kIgnoreFs`/`kIgnoreDevices` 中且 `f_blocks != 0`，按正常可写挂载参与判定；fstab 条目只用于让 GIO 枚举到该路径。

## 前置条件与运行

前置条件：root 权限、`/dev/fuse`、`fuse3-devel`、`glib-compile-schemas`、`dbus-daemon`。不满足时测试入口输出 `SKIP: 原因` 并以 77 退出。

```bash
cmake --build build --target kcd-test-health-integration
cd build
ctest --output-on-failure -L health-system
```

按套件或函数运行（需要 root）：

```bash
./test/health/integration/kcd-test-health-integration disk
./test/health/integration/kcd-test-health-integration memory testMemoryTimeline
./test/health/integration/kcd-test-health-integration plugin testRepeatedActivateDeactivate
./test/health/integration/kcd-test-health-integration testDiskActionBeforeClosed
```

`health-system` 是 health 插件唯一的 CTest 项；构建根目录的 `ctest` 还会运行其他模块的测试。

## 场景覆盖

- memory：时间线（首次提示、下降不足、间隔不足、再次提示、恢复、重新首次）；通知内容、通知被拒绝后的重试；meminfo 缺少 `MemAvailable` 时按 `MemFree+Buffers+Cached+SReclaimable` 估算、缺少 `MemTotal` 时读取失败并保留状态；512 MiB / 64 GiB 阈值（200 MiB 下限与 10% 百分比）；间隔 299/300 秒与下降 40/42 MiB 边界。
- disk：时间线（首次提示、下降不足、间隔不足、快照更新、恢复、重新首次）；多挂载点排队；只发 action 不发 closed 时队列立即推进；`analyze`、`ignore`、未知 action；卸载与重挂；`ignore-paths` 精确匹配与子路径不匹配；5% 边界与 2 GiB 绝对空间豁免；`f_blocks=0` 虚拟挂载；下降量与间隔严格边界；非法百分比配置回退。
- plugin：插件元数据；schema 键与默认值；启动时关闭；运行中启停（含磁盘停用后完整 10 秒周期观察）；插件停用；重复启停 3 轮（每轮两条通知、停用关闭两条，最后等待完整磁盘周期）。

关键约束：

- 测试中内存周期为 1 秒、磁盘周期为 10 秒；内存按 `>=` 判定下降量和间隔，磁盘按严格 `>` 判定。
- 停用后的静默观察覆盖完整周期：内存 1.5 秒；磁盘在运行中停用和重复启停用例观察 10.5 秒，插件停用由关闭通知断言和内存 1.5 秒窗口验证。
- 通知查询与控制接口异常会使测试失败；D-Bus 调用超时 1 秒，QTRY 等待 3 秒。
- 通知 action/closed 的排队转发带代次校验；代次变化时旧事件直接丢弃，避免旧 action 或旧关闭事件作用到新通知。
- 测试辅助程序不初始化 klog，诊断使用 Qt 日志（`qCritical()` / `qInfo()`）输出到 stderr；入口设置 `QT_FORCE_STDERR_LOGGING=1` 并启用 critical，保证 CTest 非终端环境下可见。

## 覆盖边界

- 不读取真实 `/proc/meminfo`、不写真实磁盘、不弹真实通知，也不向宿主挂载表挂载；宿主真实磁盘的发现与通知由真实环境功能验证覆盖。
- `kIgnoreFs`/`kIgnoreDevices` 的异常文件系统/设备过滤未构造挂载验证；测试挂载使用 FUSE 子类型。
- 以下输入细节未单独构造场景：meminfo 文件不存在、异常行、多空格/制表符解析、`MemAvailable` 大于 `MemTotal` 的截断、仅 `MemTotal` 时 `available=0`、`SwapTotal/SwapFree`、非法百分比 0/0.999、上次快照 `f_blocks=0`。
- 当前磁盘插件不忽略 FUSE 类型，只检查 fstab 声明、可写且 `f_blocks != 0` 的挂载；是否忽略 FUSE/远程挂载属于产品规则，若调整需同步更新测试夹具。

通用测试构建与运行见 [test/README.md](../README.md)。
