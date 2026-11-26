# 05 设备树、compatible、reg 与 irq

## 这一课解决什么问题

岗位要求里写“设备树驱动架构”。你要理解：

```text
设备树不是驱动代码；
设备树是硬件描述；
Linux 根据设备树创建设备；
驱动根据 compatible 匹配设备；
probe 里从设备树拿资源。
```

## 1. 为什么需要设备树

同一个 SoC 可以做成很多不同板子：

```text
寄存器地址可能一样；
外设是否启用不同；
GPIO 接法不同；
中断号不同；
I2C 上挂的芯片不同；
时钟和复位连接不同。
```

如果把这些全部写死在驱动里，驱动就无法复用。所以 Linux 用设备树描述硬件。

## 2. 一个最小设备树节点

```dts
hby_demo@10000000 {
	compatible = "hby,demo-device";
	reg = <0x10000000 0x1000>;
	interrupts = <42>;
	status = "okay";
};
```

字段含义：

| 字段 | 含义 |
| --- | --- |
| `hby_demo@10000000` | 节点名，通常包含设备名和基地址 |
| `compatible` | 用来匹配驱动 |
| `reg` | 寄存器地址和长度 |
| `interrupts` | 中断描述 |
| `status` | 是否启用，`okay` 表示启用 |

## 3. 驱动里的匹配表

```c
static const struct of_device_id hby_of_match[] = {
	{ .compatible = "hby,demo-device" },
	{}
};
MODULE_DEVICE_TABLE(of, hby_of_match);

static struct platform_driver hby_driver = {
	.probe = hby_probe,
	.remove = hby_remove,
	.driver = {
		.name = "hby-demo",
		.of_match_table = hby_of_match,
	},
};
```

匹配逻辑：

```text
设备树节点 compatible = "hby,demo-device"
    ↓
Linux 创建 platform_device
    ↓
platform_device 带着 of_node
    ↓
platform_driver 提供 of_match_table
    ↓
compatible 命中
    ↓
probe()
```

## 4. reg 如何变成资源

设备树：

```dts
reg = <0x10000000 0x1000>;
```

驱动：

```c
res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
base = devm_ioremap_resource(&pdev->dev, res);
```

含义：

```text
platform_get_resource 获取寄存器物理地址范围；
devm_ioremap_resource 映射成内核虚拟地址；
驱动才能用 readl/writel 访问寄存器。
```

## 5. interrupts 如何变成 irq

设备树：

```dts
interrupts = <42>;
```

驱动：

```c
irq = platform_get_irq(pdev, 0);
ret = devm_request_threaded_irq(&pdev->dev, irq, NULL, hby_irq_thread,
				IRQF_ONESHOT, dev_name(&pdev->dev), data);
```

真实 ARM 平台上，`interrupts` 的格式和 interrupt-controller 有关，不一定只有一个数字。

## 6. clocks/resets/gpios

真实节点常见：

```dts
clocks = <&clk 3>;
resets = <&rst 5>;
reset-gpios = <&gpio1 7 GPIO_ACTIVE_LOW>;
```

驱动获取：

```c
clk = devm_clk_get(&pdev->dev, NULL);
rst = devm_reset_control_get(&pdev->dev, NULL);
gpio = devm_gpiod_get(&pdev->dev, "reset", GPIOD_OUT_HIGH);
```

Bringup 时常见问题就是这些描述错了。

## 7. 设备树常见问题

| 现象 | 可能原因 |
| --- | --- |
| probe 根本不进 | `compatible` 不匹配、`status = "disabled"` |
| probe 进了但资源为空 | `reg/interrupts` 写错或父节点地址格式错 |
| 寄存器读全 0 或全 1 | 地址错、时钟没开、复位没放、电源没上 |
| 中断不来 | interrupt-parent/interrupts 写错、硬件没触发、handler 没申请 |

## 8. 面试表达

```text
设备树用于描述板级硬件资源，驱动不应该把板级地址、中断、GPIO 等写死。Linux 启动时解析设备树，根据节点创建 platform_device，并通过 compatible 与驱动的 of_match_table 匹配。驱动 probe 中通过 platform_get_resource、platform_get_irq、devm_clk_get、reset_control 等接口获取资源，再完成硬件初始化。
```

## 9. 课后任务

1. 找一个真实 dts 文件，定位一个 I2C 控制器节点。
2. 找一个挂在 I2C 下的传感器节点，标注 `compatible` 和 `reg`。
3. 阅读 `ti-ads1015.c` 的 `of_match_table`。
4. 写一个伪设备树节点，描述一个带 reg 和 irq 的虚拟设备。

