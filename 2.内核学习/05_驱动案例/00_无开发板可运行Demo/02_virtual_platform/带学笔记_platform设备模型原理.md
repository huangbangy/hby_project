# 带学笔记：platform 设备模型原理

这一课的目标是理解真实驱动里最常见的结构：

```c
static struct platform_driver xxx_driver = {
	.probe = xxx_probe,
	.remove = xxx_remove,
	.driver = {
		.name = "xxx",
		.of_match_table = xxx_of_match,
	},
};
```

你要知道：`probe()` 不是驱动作者随便起的函数名，而是 Linux 设备模型在设备和驱动匹配成功后调用的入口。

## 1. 为什么要有设备模型

如果没有设备模型，每个驱动都要自己解决：

```text
设备什么时候出现？
驱动什么时候加载？
这个驱动能不能控制这个设备？
设备资源在哪里？
拔掉或卸载时怎么清理？
```

Linux 把这些问题抽象成三类对象：

```text
bus
device
driver
```

关系：

```text
bus 负责管理 device 和 driver
device 描述一个具体硬件
driver 描述一段能控制某类硬件的代码
```

当 device 和 driver 都注册到同一条 bus 后，bus 会尝试匹配它们：

```text
bus.match(device, driver)
```

匹配成功后调用：

```text
driver.probe(device)
```

## 2. platform 总线是什么

platform 总线主要用于描述那些不能被 PCI/USB 这类可枚举总线自动发现的片上外设。

比如 ARM SoC 里的：

```text
UART
I2C controller
SPI controller
GPIO controller
watchdog
timer
PWM
clock/reset controller
```

这些设备通常不会像 PCIe 那样自动报告自己是谁。Linux 需要从设备树或 ACPI 里知道：

```text
这里有一个设备
它的寄存器基地址是多少
它的中断号是多少
它需要哪些 clock/reset/gpio
它的 compatible 是什么
```

所以 platform 驱动经常和设备树一起出现。

## 3. 为什么 demo 里手动注册 platform_device

真实板子上，设备通常来自设备树：

```dts
serial@ff000000 {
	compatible = "vendor,my-uart";
	reg = <0xff000000 0x1000>;
	interrupts = <42>;
};
```

但你现在没有开发板，所以 demo 手动创建一个虚拟设备：

```c
static struct platform_device hby_pdev = {
	.name = HBY_PDEV_NAME,
	.id = -1,
	.num_resources = ARRAY_SIZE(hby_resources),
	.resource = hby_resources,
	.dev = {
		.release = hby_pdev_release,
	},
};
```

它的作用是模拟：

```text
系统里真的出现了一个名叫 hby-demo-device 的 platform 设备
```

驱动也在同一个模块里注册：

```c
static struct platform_driver hby_platform_driver = {
	.probe = hby_platform_probe,
	.remove = hby_platform_remove,
	.driver = {
		.name = HBY_PDEV_NAME,
	},
};
```

两边名字相同：

```text
platform_device.name        = "hby-demo-device"
platform_driver.driver.name = "hby-demo-device"
```

所以 platform 总线匹配成功，调用 `hby_platform_probe()`。

## 4. resource 是什么

demo 里定义了两个资源：

```c
static struct resource hby_resources[] = {
	{
		.name = "regs",
		.start = 0x10000000,
		.end = 0x100000ff,
		.flags = IORESOURCE_MEM,
	},
	{
		.name = "irq",
		.start = 42,
		.end = 42,
		.flags = IORESOURCE_IRQ,
	},
};
```

这表示这个虚拟设备有：

| 资源 | 含义 |
| --- | --- |
| `IORESOURCE_MEM` | 一段寄存器地址范围 |
| `IORESOURCE_IRQ` | 一个中断号 |

真实设备树里的：

```dts
reg = <0x10000000 0x100>;
interrupts = <42>;
```

进入 Linux 后就会被转换成类似 `struct resource` 的形式，供 platform 驱动获取。

## 5. probe() 里做什么

demo：

```c
static int hby_platform_probe(struct platform_device *pdev)
{
	struct resource *mem;
	int irq;

	dev_info(&pdev->dev, "probe called\n");

	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!mem)
		return -ENODEV;

	irq = platform_get_irq_optional(pdev, 0);

	dev_info(&pdev->dev, "resource mem: %pR\n", mem);
	dev_info(&pdev->dev, "resource irq: %d\n", irq);

	platform_set_drvdata(pdev, mem);
	return 0;
}
```

真实驱动的 `probe()` 通常会做：

```text
获取寄存器资源
    ↓
ioremap 映射寄存器
    ↓
获取 irq
    ↓
申请中断
    ↓
获取 clock/reset/gpio
    ↓
初始化硬件寄存器
    ↓
向上注册子系统设备，比如 tty、netdev、hwmon、iio、block
```

我们的 demo 只取资源和打印，因为没有真实硬件，不能真的 `ioremap` 和访问寄存器。

## 6. remove() 里做什么

demo：

```c
static int hby_platform_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "remove called\n");
	return 0;
}
```

真实驱动的 `remove()` 通常做 `probe()` 的反向清理：

```text
注销子系统设备
停止硬件
释放中断
取消 work/timer
关闭 clock
释放内存和映射
```

如果使用 `devm_` 系列 API，比如：

```c
devm_ioremap_resource()
devm_request_irq()
devm_kzalloc()
```

很多资源会和设备生命周期绑定，设备移除时自动释放。但这不代表 `remove()` 什么都不用管，正在运行的 work、timer、DMA、硬件状态仍然需要认真处理。

## 7. 注册顺序

模块加载：

```c
ret = platform_driver_register(&hby_platform_driver);
...
ret = platform_device_register(&hby_pdev);
```

执行过程：

```text
注册 driver
    ↓
platform bus 记住这个 driver
    ↓
注册 device
    ↓
platform bus 发现同名 driver
    ↓
match 成功
    ↓
调用 probe
```

如果反过来先注册 device，再注册 driver，也会匹配成功：

```text
注册 device
    ↓
platform bus 记住这个 device
    ↓
注册 driver
    ↓
platform bus 找到已有 device
    ↓
match 成功
    ↓
调用 probe
```

这就是设备模型的好处：设备和驱动谁先出现都可以。

## 8. 和设备树怎么对应

真实 platform 驱动常写：

```c
static const struct of_device_id xxx_of_match[] = {
	{ .compatible = "vendor,chip-a" },
	{ .compatible = "vendor,chip-b" },
	{}
};
MODULE_DEVICE_TABLE(of, xxx_of_match);

static struct platform_driver xxx_driver = {
	.probe = xxx_probe,
	.remove = xxx_remove,
	.driver = {
		.name = "xxx",
		.of_match_table = xxx_of_match,
	},
};
```

设备树：

```dts
xxx@10000000 {
	compatible = "vendor,chip-a";
	reg = <0x10000000 0x1000>;
	interrupts = <42>;
};
```

匹配逻辑：

```text
设备树节点 compatible = "vendor,chip-a"
    ↓
Linux 根据设备树创建 platform_device
    ↓
platform_device 带着 of_node
    ↓
platform_driver 提供 of_match_table
    ↓
compatible 命中
    ↓
probe()
```

如果设备树 `compatible` 写错，驱动可能根本不会进 `probe()`。

## 9. 实验步骤

编译：

```bash
make
```

加载：

```bash
sudo insmod hby_platform_pair.ko
dmesg | tail -n 40
```

你要观察：

```text
hby_platform: driver registered
hby_platform: probe called
hby_platform: resource mem: [mem 0x10000000-0x100000ff]
hby_platform: resource irq: 42
hby_platform: device registered
```

卸载：

```bash
sudo rmmod hby_platform_pair
dmesg | tail -n 40
```

观察：

```text
hby_platform: remove called
hby_platform: device release
hby_platform: module unloaded
```

## 10. 常见问题

### 10.1 probe 不进

排查顺序：

```text
driver 是否注册成功
device 是否注册成功
driver.name 和 device.name 是否一致
如果用设备树，compatible 是否一致
模块是否加载到了当前内核
dmesg 有没有报错
```

### 10.2 remove 不进

如果 `probe()` 没有成功绑定设备，卸载时也不会有对应 `remove()`。

### 10.3 resource 为空

说明设备描述里没有对应类型资源，或者 index 写错了：

```c
platform_get_resource(pdev, IORESOURCE_MEM, 0)
```

最后一个参数 `0` 表示第 0 个 MEM resource。如果设备有多段寄存器，可能要取 index 1、2。

## 11. 面试表达

可以这样说：

```text
Linux 设备模型把硬件抽象为 device，把驱动代码抽象为 driver，并通过 bus 完成匹配和生命周期管理。
platform 总线常用于 SoC 片上外设，这些设备通常不能像 PCI/USB 一样自动枚举，所以一般由设备树或 ACPI 描述。
驱动通过 platform_driver 注册 probe/remove，设备出现后由 platform bus 根据 name 或 of_match_table 匹配，匹配成功后调用 probe。
probe 中通常获取 reg、irq、clock、reset 等资源，完成寄存器映射、中断申请和硬件初始化，再向上注册到具体子系统。
```

## 12. 课后练习

1. 把 `HBY_PDEV_NAME` 改成不一致，观察 `probe()` 是否还会进入。
2. 增加第二段 `IORESOURCE_MEM`，在 `probe()` 里取 index 1。
3. 把注册顺序改成先 device 后 driver，观察是否仍会进入 `probe()`。
4. 给 demo 增加一个假的 `of_device_id` 表，熟悉真实驱动写法。
5. 阅读 `0.Code_hby/drivers/iio/adc/ti-ads1015.c` 的 `i2c_driver`，对比它和 platform driver 的相同点。

