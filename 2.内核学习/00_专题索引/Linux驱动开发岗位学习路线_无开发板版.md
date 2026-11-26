# Linux 驱动开发岗位学习路线：无 ARM 开发板版

目标岗位关键词：

```text
Linux 内核驱动、PCIe/SAS/SPI/I2C/USB/网卡、整机 Bringup、U-Boot、
设备树、ARM32/ARM64、MMU、寄存器、时钟、DMA、中断、稳定性优化
```

这条路线不要求一开始就有 ARM 开发板。前期用 x86 Linux 虚拟机、QEMU、可加载内核模块和内核源码阅读，把驱动开发的共同骨架练熟；后期再补 ARM/U-Boot/设备树/时钟/复位这些 SoC 相关能力。

完整课程主入口见：[Linux 驱动开发岗位带学课程](../06_Linux驱动开发岗位带学课程/README.md)。路线图负责回答“学什么、先后顺序是什么”，带学课程负责回答“每个知识点的原理是什么、代码怎么读、实验怎么跑、面试怎么讲”。

## 0. 环境路线

推荐顺序：

1. **Ubuntu 虚拟机**：最适合新手实际加载 `.ko` 模块，比普通 WSL 更接近真实 Linux。
2. **QEMU 虚拟机**：适合练内核启动、串口日志、根文件系统、设备树。
3. **WSL**：适合看源码、写代码、练 C 和 Linux 命令；普通 WSL 不适合作为主要内核模块加载环境。
4. **以后再买开发板**：建议等字符设备、platform、I2C、PCIe 基础跑通后再买，不要一开始就被硬件问题劝退。

Ubuntu 虚拟机里准备：

```bash
sudo apt update
sudo apt install -y build-essential make gcc linux-headers-$(uname -r) git vim
```

验证：

```bash
uname -r
ls /lib/modules/$(uname -r)/build
```

能看到内核头文件目录，说明可以编译外部模块。

## 1. 岗位能力拆解

### 1.1 基础驱动能力

岗位要求里的字符、块、总线设备模型，本质是在问：

```text
用户空间怎么进入驱动？
内核框架怎么找到驱动？
驱动怎么管理设备资源？
出错时怎么释放资源？
```

必须掌握：

- 模块入口：`module_init()`、`module_exit()`。
- 字符设备：`open/read/write/ioctl/poll/mmap`。
- 设备号：`dev_t`、`alloc_chrdev_region()`、`cdev_add()`。
- 自动创建设备节点：`class_create()`、`device_create()`。
- Linux 设备模型：`bus/device/driver`、`probe/remove`。
- platform 驱动：理解设备树、ACPI、板级设备注册的共同模型。

对应 demo：

- `05_驱动案例/00_无开发板可运行Demo/00_hello_module`
- `05_驱动案例/00_无开发板可运行Demo/01_char_device`
- `05_驱动案例/00_无开发板可运行Demo/02_virtual_platform`

### 1.2 总线与外设驱动

岗位列了 PCIe/SAS/SMBus/I2C/SPI/USB/网卡。新手不要一口吃完，按抽象层次拆：

```text
总线 core 负责枚举和匹配
    ↓
具体驱动 probe()
    ↓
申请资源：BAR / IRQ / DMA / clock / reset / GPIO
    ↓
初始化芯片寄存器
    ↓
向上注册成某个子系统设备
```

学习顺序：

1. **platform**：最简单，先懂 `probe/remove`。
2. **I2C/SMBus**：练 `i2c_driver`、`regmap`、设备树 `compatible/reg`。
3. **SPI**：和 I2C 类似，但有片选、模式、速率。
4. **PCIe**：练 `pci_driver`、BAR、MSI/MSI-X、DMA。
5. **存储链路**：看 NVMe、AHCI、mpt3sas，重点不是硬背协议，而是理解队列、中断、错误恢复。
6. **USB/网卡**：重点是枚举、urb/netdev/NAPI 思想。

### 1.3 Bringup 能力

Bringup 不是“写一个驱动”那么窄，它更像排查链路：

```text
电源是否起来
时钟是否打开
复位是否释放
pinmux 是否正确
设备树地址/中断是否正确
总线是否能枚举
寄存器读写是否正常
驱动 probe 是否进入
中断/DMA 是否工作
压力测试是否稳定
```

没有开发板时，可以先练这种思维：

- 用虚拟 platform 设备模拟 `probe/remove`。
- 用 fake resource 理解 `IORESOURCE_MEM/IRQ`。
- 用 QEMU 串口日志练启动问题定位。
- 用内核源码阅读练“从日志反推代码路径”。

### 1.4 U-Boot、设备树、ARM

这部分没有开发板也能先学概念和文件结构：

- U-Boot 的作用：初始化最小硬件、加载 kernel、传递 dtb、传递 bootargs。
- 设备树的作用：描述硬件，而不是写业务逻辑。
- Linux 驱动用 `of_match_table` 匹配 `compatible`。
- ARM 必学：异常级别、MMU 页表、cache、barrier、中断控制器 GIC、设备内存属性。

后续推荐用 QEMU `virt` 机器练：

```text
qemu-system-aarch64
    + ARM64 kernel
    + initramfs/rootfs
    + virt.dtb
    + 串口 console
```

## 2. 分阶段学习计划

### 第一阶段：Linux/C/内核模块入门

目标：能编译、加载、卸载自己的 `.ko`，能读 `dmesg`。

要学：

- C 指针、结构体、函数指针、位运算。
- Linux 用户态文件操作：`open/read/write/ioctl`。
- 内核模块框架。
- `printk/pr_info/dev_info`。
- `dmesg -w` 看实时日志。

产出：

- 一个 hello 模块。
- 一篇笔记：模块加载和卸载时内核发生了什么。

### 第二阶段：字符设备

目标：用户空间能通过 `/dev/xxx` 访问你的驱动。

要学：

- `struct file_operations`。
- `copy_to_user/copy_from_user`。
- 设备号、`cdev`、`udev`。
- 锁：`mutex`、`spinlock` 的适用场景。
- 错误处理和资源释放。

产出：

- 一个可读写的 `/dev/hby_char`。
- 一篇笔记：`echo > /dev/hby_char` 到驱动 `write()` 的完整路径。

### 第三阶段：设备模型与 platform

目标：理解为什么真实驱动大多不是自己在 `init()` 里干完所有事，而是等框架调用 `probe()`。

要学：

- `device/driver/bus` 三者关系。
- `probe/remove` 生命周期。
- `platform_device/platform_driver`。
- `resource`、`platform_get_resource()`、`platform_get_irq()`。
- 设备树和 platform 的关系。

产出：

- 一个虚拟 platform 设备和驱动。
- 一张图：`driver_register -> device_register -> match -> probe`。

### 第四阶段：I2C/SPI/regmap

目标：能看懂常见传感器、电源监控、EEPROM 驱动。

要学：

- I2C 地址、adapter、client、driver。
- 设备树节点：`compatible`、`reg`。
- `regmap_read/write/update_bits`。
- sysfs、hwmon、IIO 子系统。

练习源码：

- `0.Code_hby/drivers/iio/adc/ti-ads1015.c`
- `0.Code_hby/drivers/hwmon/lm75.c`
- `0.Code_hby/drivers/hwmon/pmbus/pmbus_core.c`

### 第五阶段：PCIe 与存储

目标：能讲清楚 PCIe 设备从枚举到驱动绑定、BAR 映射、中断、DMA 的主线。

要学：

- 配置空间、Vendor ID、Device ID。
- BAR、`pci_iomap()`、`ioread/iowrite`。
- MSI/MSI-X。
- DMA coherent/streaming mapping。
- NVMe queue、completion、doorbell。
- SAS/mpt3sas 的 host、target、device、error handling。

练习源码：

- `0.Code_hby/drivers/pci/probe.c`
- `0.Code_hby/drivers/pci/pci-driver.c`
- `0.Code_hby/drivers/nvme/host/pci.c`
- `0.Code_hby/drivers/mpt3sas/mpt3sas_base.c`

### 第六阶段：调试、稳定性与故障闭环

目标：接近岗位描述里的“重大故障攻关”。

要学：

- `dmesg`、动态调试、ftrace、trace-cmd、perf。
- crash/kdump 基础。
- hung task、soft lockup、panic、oops。
- 内存越界、use-after-free、竞态、死锁。
- 压力测试和异常注入。
- 故障复盘文档写法：现象、影响、定位路径、根因、修复、回归、防复发。

## 3. 每个驱动都按这 8 个问题学习

看任何驱动源码时，不要从第一行啃到最后一行。先回答：

1. 它挂在哪个总线或子系统上？
2. 驱动注册入口是什么？
3. 用什么表匹配设备？
4. `probe()` 做了哪些资源申请？
5. 对硬件寄存器的读写在哪里？
6. 向用户空间暴露了什么接口？
7. 中断、DMA、工作队列、定时器在哪里？
8. 出错和卸载时怎么释放资源？

这 8 个问题能覆盖大部分面试追问。

## 4. 我们后续学习节奏

建议每次只推进一个小主题：

```text
讲概念 10 分钟
看 demo 20 分钟
跑命令 10 分钟
画调用链 10 分钟
总结成面试表达 5 分钟
```

第一课建议从字符设备开始，因为它最容易把“用户态系统调用”和“内核驱动函数”连起来。

