# 06 U-Boot、启动链路与 Linux 协同

## 这一课解决什么问题

岗位要求写：

```text
熟悉 U-Boot 驱动模型、设备树配置、时钟/复位管理，可完成 U-Boot 与 Linux 驱动协同调试。
```

你要先理解整个启动链路：

```text
上电
    ↓
BootROM
    ↓
SPL/TPL
    ↓
U-Boot
    ↓
加载 kernel、dtb、initramfs/rootfs
    ↓
Linux 解压启动
    ↓
解析设备树
    ↓
驱动 probe
```

## 1. U-Boot 做什么

U-Boot 常见职责：

```text
初始化 DDR；
初始化串口；
初始化存储介质；
加载 Linux kernel；
加载 dtb；
设置 bootargs；
跳转到内核入口。
```

U-Boot 不负责跑完整 Linux 驱动，但它要把硬件初始化到 Linux 能接手的状态。

## 2. U-Boot 和 Linux 的交接物

核心交接物：

```text
kernel image
dtb
bootargs
initramfs/rootfs
```

常见 U-Boot 命令：

```bash
printenv
setenv bootargs "console=ttyS0,115200 root=/dev/mmcblk0p2 rw"
load mmc 0:1 ${kernel_addr_r} Image
load mmc 0:1 ${fdt_addr_r} board.dtb
booti ${kernel_addr_r} - ${fdt_addr_r}
```

## 3. bootargs 为什么重要

Linux 启动参数能影响：

```text
console 输出到哪里；
rootfs 从哪里挂载；
日志级别；
内存保留；
驱动参数；
调试功能。
```

查看：

```bash
cat /proc/cmdline
```

Bringup 时，如果串口无输出，先确认：

```text
U-Boot console 是否正常；
bootargs console 是否正确；
Linux 串口驱动是否启用；
设备树 stdout-path 是否正确。
```

## 4. U-Boot 设备树与 Linux 设备树

很多平台 U-Boot 和 Linux 都用设备树，但关注点不同：

| 阶段 | 关注 |
| --- | --- |
| U-Boot | 启动必须的串口、存储、网络、DDR、时钟 |
| Linux | 完整外设、驱动匹配、电源管理、运行时资源 |

可能出现的问题：

```text
U-Boot 能访问设备，Linux 不能；
U-Boot 修改了 dtb，Linux 实际拿到的不是你以为的 dtb；
U-Boot 初始化过的硬件状态影响 Linux 驱动；
Linux 重新 reset 外设导致状态变化。
```

## 5. U-Boot 驱动模型

U-Boot 也有 device model，常见概念：

```text
uclass
udevice
driver
of_match
probe
```

和 Linux 类似，但 API 和目标不同。U-Boot 更关注启动阶段可用，Linux 更关注完整运行时管理。

## 6. 协同调试思路

如果 Linux 驱动不工作：

```text
1. U-Boot 下能不能看到设备？
2. U-Boot 是否加载了正确 dtb？
3. Linux /proc/device-tree 是否有对应节点？
4. Linux dmesg 是否进入 probe？
5. clock/reset/pinctrl 是否一致？
6. U-Boot 是否留下了影响 Linux 的硬件状态？
```

查看 Linux 实际设备树：

```bash
ls /proc/device-tree
strings /proc/device-tree/model
find /proc/device-tree -name compatible
```

## 7. 面试表达

```text
U-Boot 和 Linux 的协同重点在启动交接。U-Boot 完成早期硬件初始化，加载 kernel 和 dtb，并通过 bootargs 传递控制台、rootfs 等参数。Linux 启动后解析 dtb 创建设备，再匹配驱动进入 probe。调试时我会确认 U-Boot 是否加载正确 dtb，Linux /proc/device-tree 是否符合预期，bootargs 是否正确，以及 clock/reset/pinctrl 等硬件状态是否从 U-Boot 平滑交接到 Linux。
```

## 8. 课后任务

1. 学会查看 `/proc/cmdline`。
2. 学会查看 `/proc/device-tree/model`。
3. 整理一次从上电到 `probe()` 的启动链路图。
4. 后续 QEMU 课里练一次 ARM64 kernel + dtb 启动。

