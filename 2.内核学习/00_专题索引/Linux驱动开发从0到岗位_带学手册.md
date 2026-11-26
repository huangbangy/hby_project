# Linux 驱动开发从 0 到岗位：带学手册

这份手册不是单纯路线图，而是后续学习时的主线讲义。每一课都按下面顺序推进：

更新后的完整独立课程已整理到：[Linux 驱动开发岗位带学课程](../06_Linux驱动开发岗位带学课程/README.md)。后续建议以该目录为主入口，本文件作为早期带学草稿保留。

```text
为什么要学
    ↓
核心原理
    ↓
源码 demo
    ↓
运行现象
    ↓
常见错误
    ↓
面试表达
    ↓
课后练习
```

你现在没有 ARM 开发板，这不是问题。Linux 驱动开发的前半段能力，本质是理解内核模块、设备模型、总线框架、用户态接口、资源管理、并发和调试。它们可以先在 Ubuntu 虚拟机、QEMU 和可加载内核模块里练起来。

## 1. 先把岗位翻译成学习任务

原岗位写法看起来很重：

```text
负责 Linux 内核驱动整体方案设计、架构规划，完成 PCIe/SAS/SPI/I2C/USB/网卡等核心外设驱动开发、移植、重构与长期稳定性优化。
```

拆成人能学的任务，其实是：

| 岗位词 | 新手要先学什么 | 最终要能做到什么 |
| --- | --- | --- |
| Linux 内核驱动 | 模块、字符设备、设备模型 | 能写、加载、调试一个驱动 |
| PCIe/I2C/SPI/USB | 总线、设备、驱动匹配 | 能看懂不同总线的 `probe()` 主线 |
| SAS/存储 | 块设备、SCSI、队列、中断 | 能读懂存储驱动错误恢复和性能路径 |
| Bringup | 电源、时钟、复位、pinmux、设备树 | 能从“不工作”定位到具体硬件或驱动环节 |
| 故障攻关 | 日志、调用栈、锁、内存、中断 | 能写出根因分析和闭环方案 |
| U-Boot 与 Linux 协同 | 启动链路、dtb、bootargs | 能判断问题发生在 bootloader、内核还是驱动 |
| ARM/MMU/DMA/中断 | CPU 架构、地址映射、cache、一致性 | 能解释寄存器访问、DMA buffer、中断处理为什么这样写 |

所以我们的学习顺序是：

```text
模块入口
    ↓
字符设备
    ↓
设备模型和 platform
    ↓
设备树
    ↓
I2C/SPI/regmap
    ↓
PCIe/BAR/MSI/DMA
    ↓
块设备/NVMe/SAS
    ↓
U-Boot/ARM/Bringup
    ↓
调试、稳定性、故障复盘
```

## 2. 学驱动时要形成的 4 条主线

### 2.1 用户空间怎么进入内核

字符设备、块设备、网卡设备，本质上都要回答这个问题：

```text
用户程序做了一个动作
    ↓
Linux 内核收到系统调用或网络/块层请求
    ↓
内核框架找到对应驱动
    ↓
驱动访问硬件或返回数据
```

字符设备最直观：

```text
cat /dev/hby_char
    ↓
read() 系统调用
    ↓
VFS
    ↓
file_operations.read
    ↓
驱动 hby_read()
```

后面学 NVMe、网卡时也一样，只是入口从 `file_operations` 换成了 block layer 或 netdev。

### 2.2 内核框架怎么找到驱动

真实驱动不是自己在 `module_init()` 里把所有硬件初始化完。更常见的模式是：

```text
驱动注册到某条总线
    ↓
设备也出现在这条总线上
    ↓
总线框架做 match
    ↓
匹配成功后调用驱动 probe()
```

不同总线只是结构体不同：

| 总线 | 驱动结构体 | 入口函数 |
| --- | --- | --- |
| platform | `struct platform_driver` | `probe/remove` |
| I2C | `struct i2c_driver` | `probe/remove` |
| SPI | `struct spi_driver` | `probe/remove` |
| PCI | `struct pci_driver` | `probe/remove` |
| USB | `struct usb_driver` | `probe/disconnect` |

学会 platform 以后，再看 I2C/SPI/PCIe 会轻松很多。

### 2.3 驱动怎么管理硬件资源

硬件资源通常包括：

```text
寄存器地址
中断号
DMA 能力
时钟
复位
GPIO
pinmux
电源域
```

在代码里会变成：

```text
platform_get_resource()
devm_ioremap_resource()
platform_get_irq()
devm_request_irq()
devm_clk_get()
devm_reset_control_get()
dma_alloc_coherent()
```

没有开发板时，我们先用虚拟 platform demo 理解 `resource` 和 `probe()`，等原理通了，再把 fake resource 换成设备树里真实描述的资源。

### 2.4 驱动怎么保证稳定

岗位里写“长期稳定性优化”“重大故障攻关”，其实是在问：

- 资源失败时有没有按相反顺序释放？
- 中断上下文里有没有睡眠？
- 多线程访问共享数据有没有锁？
- DMA buffer 和 cache 一致性有没有处理？
- remove 时有没有和正在运行的 work、timer、irq 并发？
- 出错日志能不能支撑定位？
- 压测和异常路径有没有覆盖？

所以从第一个字符设备 demo 开始，我们就要养成习惯：不只追求能跑，还要看错误路径、锁、生命周期。

## 3. 第一课：内核模块

对应代码：

- `2.内核学习/05_驱动案例/00_无开发板可运行Demo/00_hello_module/hello_drv.c`
- 详细笔记：`2.内核学习/05_驱动案例/00_无开发板可运行Demo/00_hello_module/带学笔记_内核模块原理.md`

这一课解决 3 个问题：

1. `.ko` 是什么？
2. `insmod` 和 `rmmod` 到底触发了什么？
3. 为什么内核模块必须写 `MODULE_LICENSE("GPL")` 这类元信息？

最小代码：

```c
static int __init hby_hello_init(void)
{
	pr_info("hby_hello: module loaded\n");
	return 0;
}

static void __exit hby_hello_exit(void)
{
	pr_info("hby_hello: module unloaded\n");
}

module_init(hby_hello_init);
module_exit(hby_hello_exit);
```

你要先形成这个认识：

```text
module_init() 不是普通 main()
它是在告诉内核：模块加载成功后，请调用这个初始化函数。
```

用户态程序有 `main()`，内核模块没有 `main()`。内核模块是被内核加载的插件，所以入口由内核模块框架决定。

## 4. 第二课：字符设备

对应代码：

- `2.内核学习/05_驱动案例/00_无开发板可运行Demo/01_char_device/hby_char.c`
- 详细笔记：`2.内核学习/05_驱动案例/00_无开发板可运行Demo/01_char_device/带学笔记_字符设备原理.md`

这一课是新手最重要的一课。因为它把用户空间和内核驱动接起来了。

你要掌握这条链：

```text
echo "hello" > /dev/hby_char
    ↓
shell 打开 /dev/hby_char
    ↓
write() 系统调用进入内核
    ↓
VFS 找到 struct file
    ↓
struct file 指向 file_operations
    ↓
调用 hby_write()
    ↓
copy_from_user() 把用户数据拷进内核缓冲区
```

字符设备的核心结构体：

```c
static const struct file_operations hby_fops = {
	.owner = THIS_MODULE,
	.open = hby_open,
	.release = hby_release,
	.read = hby_read,
	.write = hby_write,
	.llseek = no_llseek,
};
```

这段代码是在告诉内核：

```text
有人 open 这个设备，就调用 hby_open
有人 read 这个设备，就调用 hby_read
有人 write 这个设备，就调用 hby_write
有人 close 这个设备，就调用 hby_release
```

这就是“把文件操作映射到驱动函数”。

## 5. 第三课：设备模型和 platform

对应代码：

- `2.内核学习/05_驱动案例/00_无开发板可运行Demo/02_virtual_platform/hby_platform_pair.c`
- 详细笔记：`2.内核学习/05_驱动案例/00_无开发板可运行Demo/02_virtual_platform/带学笔记_platform设备模型原理.md`

这一课解决“为什么真实驱动都在写 `probe()`”。

核心模型：

```text
bus
    管理一类设备和驱动，比如 platform、i2c、pci

device
    描述一个具体硬件，比如 i2c-0 上地址 0x48 的 ADC

driver
    描述一段能驱动某类硬件的代码
```

匹配成功后：

```text
bus.match(device, driver) == true
    ↓
driver.probe(device)
```

我们 demo 里故意把 `platform_device` 和 `platform_driver` 写在同一个 `.ko` 里，是为了不依赖真实设备树或开发板。真实项目中，设备一般来自设备树：

```dts
adc@48 {
	compatible = "ti,ads1015";
	reg = <0x48>;
};
```

驱动里写：

```c
static const struct of_device_id ads1015_of_match[] = {
	{ .compatible = "ti,ads1015" },
	{}
};
```

这就是设备树和驱动匹配的核心思想。

## 6. 后续课程安排

### 第四课：设备树

要学：

- 设备树是硬件描述，不是驱动代码。
- `compatible` 用来匹配驱动。
- `reg` 描述地址或总线地址。
- `interrupts` 描述中断。
- `clocks/resets/gpios` 描述外设依赖资源。

最终要能说清：

```text
Linux 驱动为什么不能把硬件地址写死？
为什么同一个驱动可以适配多个板子？
设备树写错时，probe 为什么可能根本不进？
```

### 第五课：I2C 和 regmap

要学：

- I2C adapter、client、driver。
- `i2c_driver` 和 `of_match_table`。
- `regmap` 为什么能简化寄存器读写。
- 以 `ti-ads1015.c` 为例看 IIO 驱动。

最终要能说清：

```text
用户读 sysfs
    ↓
IIO framework
    ↓
ads1015_read_raw()
    ↓
regmap_read()
    ↓
I2C transfer
```

### 第六课：中断

要学：

- 中断号从哪里来。
- `request_irq()` 和 `devm_request_threaded_irq()`。
- hardirq 和 threaded irq 的区别。
- 中断上下文为什么不能睡眠。
- 中断里为什么经常只做“快处理”，再丢给 workqueue。

最终要能说清：

```text
硬件事件
    ↓
GIC/APIC 中断控制器
    ↓
Linux IRQ core
    ↓
驱动 irq handler
```

### 第七课：DMA

要学：

- CPU 地址、物理地址、DMA 地址不是一回事。
- streaming DMA 和 coherent DMA。
- cache 一致性为什么会导致“CPU 看不到设备写入的数据”。
- `dma_alloc_coherent()`、`dma_map_single()`、`dma_unmap_single()`。

最终要能说清：

```text
设备不是直接认识用户态虚拟地址。
驱动必须通过 DMA API 把 buffer 映射成设备能访问的 DMA 地址。
```

### 第八课：PCIe

要学：

- 配置空间、Vendor ID、Device ID。
- BAR 是什么，为什么要 ioremap。
- MSI/MSI-X 是什么。
- `pci_enable_device()`、`pci_request_regions()`、`pci_iomap()`。
- NVMe 为什么依赖 doorbell、中断、队列。

最终要能说清：

```text
PCIe 枚举发现设备
    ↓
根据 vendor/device id 匹配 pci_driver
    ↓
probe 里 enable device
    ↓
映射 BAR
    ↓
申请 IRQ/DMA
    ↓
初始化设备队列
```

### 第九课：Bringup 和故障定位

要学：

- `probe()` 不进怎么办。
- 寄存器读全是 `0xffffffff` 怎么排。
- 中断不来怎么排。
- DMA 数据错怎么排。
- 压力测试偶发死机怎么排。

标准定位顺序：

```text
硬件供电
    ↓
时钟复位
    ↓
pinmux
    ↓
设备树
    ↓
总线枚举
    ↓
寄存器访问
    ↓
中断
    ↓
DMA
    ↓
并发和压力
```

## 7. 每课学习后必须留下 3 个产物

### 7.1 一张调用链

例如字符设备：

```text
tee
    ↓
write()
    ↓
VFS
    ↓
hby_write()
    ↓
copy_from_user()
```

### 7.2 一段面试表达

例如：

```text
字符设备通过 file_operations 把用户态的 open/read/write 映射到驱动函数。
驱动初始化时申请设备号，注册 cdev，再通过 class_create 和 device_create 创建 /dev 节点。
用户态访问 /dev 节点时，VFS 根据 inode 和 file 找到对应的 file_operations，然后进入驱动。
```

### 7.3 一个可重复实验

例如：

```bash
make
sudo insmod hby_char.ko
echo "abc" | sudo tee /dev/hby_char
sudo cat /dev/hby_char
sudo rmmod hby_char
```

会跑、会讲、会定位问题，这三件事同时做到，才算真正学会。

