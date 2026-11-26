# 04 Linux 设备模型与 platform

## 这一课解决什么问题

真实驱动里经常看到：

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

这一课让你理解：

```text
probe 为什么会被调用；
device、driver、bus 三者是什么关系；
platform 驱动为什么常和设备树一起出现。
```

对应 demo：

- `demos/02_virtual_platform`

## 1. 三个核心对象

```text
bus：总线，负责管理设备和驱动，并执行匹配
device：具体硬件设备的抽象
driver：能控制某类设备的代码
```

匹配流程：

```text
device 注册到 bus
driver 注册到 bus
bus 尝试 match
match 成功后调用 probe
```

设备和驱动谁先出现都可以。

## 2. platform 总线

platform 总线常用于 SoC 内部外设：

```text
UART
I2C controller
SPI controller
GPIO
watchdog
timer
PWM
clock/reset controller
```

这些设备不能像 PCIe/USB 那样自动枚举，通常由设备树告诉内核：

```text
这里有一个设备；
寄存器地址是多少；
中断号是多少；
compatible 是什么；
需要哪些 clock/reset/gpio。
```

## 3. demo 为什么手动注册 device

没有开发板和设备树时，我们手动注册一个虚拟 `platform_device`：

```c
static struct platform_device hby_pdev = {
	.name = "hby-demo-device",
	.id = -1,
	.num_resources = ARRAY_SIZE(hby_resources),
	.resource = hby_resources,
};
```

驱动：

```c
static struct platform_driver hby_platform_driver = {
	.probe = hby_platform_probe,
	.remove = hby_platform_remove,
	.driver = {
		.name = "hby-demo-device",
	},
};
```

名字一致，所以匹配成功：

```text
platform_device.name == platform_driver.driver.name
    ↓
probe()
```

## 4. resource

demo 中的 resource：

```c
IORESOURCE_MEM：寄存器地址范围
IORESOURCE_IRQ：中断号
```

真实设备树里的：

```dts
reg = <0x10000000 0x1000>;
interrupts = <42>;
```

进入内核后也会变成驱动可获取的资源。

获取：

```c
mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
irq = platform_get_irq_optional(pdev, 0);
```

## 5. probe 里通常做什么

真实驱动的 `probe()` 常见流程：

```text
读取设备私有数据
获取寄存器资源
ioremap 寄存器
获取 irq
申请中断
获取 clock/reset/gpio
初始化硬件寄存器
注册上层子系统设备
```

例如 UART 会注册 tty，网卡会注册 netdev，传感器可能注册 hwmon 或 IIO。

## 6. remove 里通常做什么

```text
停止硬件
注销上层设备
释放中断
取消 work/timer
关闭 clock
释放资源
```

即使用了 `devm_` 自动资源管理，也不能忽视 remove，因为 work、timer、DMA、硬件状态仍可能需要手动停止。

## 7. 实验

```bash
cd demos/02_virtual_platform
make
sudo insmod hby_platform_pair.ko
dmesg | tail -n 50
sudo rmmod hby_platform_pair
dmesg | tail -n 50
make clean
```

观察：

```text
driver registered
probe called
resource mem ...
resource irq ...
remove called
device release
```

## 8. 面试表达

```text
Linux 设备模型把硬件抽象为 device，把驱动抽象为 driver，由 bus 负责匹配和生命周期管理。platform 总线常用于 SoC 片上外设，这些设备通常由设备树或 ACPI 描述。platform_driver 注册 probe/remove 后，当 platform_device 与驱动 name 或 of_match_table 匹配成功，platform bus 会调用 probe。probe 中通常获取 reg、irq、clock、reset 等资源，完成硬件初始化并注册上层子系统。
```

## 9. 课后练习

1. 把 device name 和 driver name 改成不一致，观察 probe 是否进入。
2. 先注册 device 再注册 driver，观察是否仍然匹配。
3. 增加第二段 MEM resource，并在 probe 中打印。
4. 阅读 `0.Code_hby/drivers/base/dd.c`，查找 `really_probe`。

