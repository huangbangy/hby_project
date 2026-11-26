# 08 SPI 驱动、控制器、设备、片选与模式

## 这一课解决什么问题

岗位要求熟悉 SPI。你要知道：

```text
SPI controller 和 SPI device 的关系；
片选 CS 是什么；
mode 0/1/2/3 是什么；
spi_driver 怎么写；
SPI 和 I2C 驱动有什么相同与不同。
```

## 1. SPI 基础

SPI 常见信号：

```text
SCLK：时钟
MOSI：主发从收
MISO：主收从发
CS：片选
```

一个 SPI controller 可以挂多个 device，通过不同 CS 选择。

常见配置：

```text
mode：CPOL/CPHA
max-frequency：最大时钟频率
bits-per-word：每个 word 的位数
cs-gpios：片选 GPIO
```

## 2. 设备树

```dts
spi0 {
	status = "okay";

	flash@0 {
		compatible = "jedec,spi-nor";
		reg = <0>;
		spi-max-frequency = <50000000>;
	};

	adc@1 {
		compatible = "hby,spi-adc";
		reg = <1>;
		spi-max-frequency = <1000000>;
		spi-cpol;
		spi-cpha;
	};
};
```

这里 `reg = <0>` 表示片选号，不是内存地址。

## 3. spi_driver 骨架

```c
static const struct of_device_id hby_spi_of_match[] = {
	{ .compatible = "hby,spi-adc" },
	{}
};
MODULE_DEVICE_TABLE(of, hby_spi_of_match);

static int hby_spi_probe(struct spi_device *spi)
{
	spi->mode = SPI_MODE_0;
	spi->bits_per_word = 8;
	return spi_setup(spi);
}

static void hby_spi_remove(struct spi_device *spi)
{
}

static struct spi_driver hby_spi_driver = {
	.driver = {
		.name = "hby-spi-adc",
		.of_match_table = hby_spi_of_match,
	},
	.probe = hby_spi_probe,
	.remove = hby_spi_remove,
};
module_spi_driver(hby_spi_driver);
```

## 4. SPI 传输

简单传输：

```c
u8 tx[2] = { 0x80, 0x00 };
u8 rx[2];

ret = spi_write_then_read(spi, tx, sizeof(tx), rx, sizeof(rx));
```

复杂传输用：

```c
struct spi_message msg;
struct spi_transfer xfers[2];

spi_message_init(&msg);
spi_message_add_tail(&xfers[0], &msg);
spi_message_add_tail(&xfers[1], &msg);
ret = spi_sync(spi, &msg);
```

## 5. SPI 与 I2C 对比

| 项目 | I2C | SPI |
| --- | --- | --- |
| 线数 | SCL/SDA | SCLK/MOSI/MISO/CS |
| 地址 | 从设备地址 | 片选 CS |
| 速度 | 通常较低 | 通常更高 |
| 通信 | 半双工常见 | 全双工常见 |
| 设备树 reg | I2C 地址 | CS 编号 |

## 6. 常见问题

| 现象 | 排查 |
| --- | --- |
| probe 不进 | compatible、SPI 控制器 status、CS 编号 |
| 数据全错 | mode 错、bit order 错、频率过高 |
| 偶发错误 | 走线、时序、CS 保持时间 |
| 读写长度不对 | transfer 配置、协议帧格式 |

## 7. 面试表达

```text
SPI 总线由 controller 驱动和 device 驱动组成，controller 负责实际时钟和数据收发，device 驱动描述具体片选下的外设。设备树中 SPI 子节点的 reg 通常表示片选号，spi-max-frequency、spi-cpol、spi-cpha 等属性描述时序参数。驱动通过 spi_driver 注册，probe 中可设置 mode、bits_per_word，再通过 spi_sync 或 spi_write_then_read 完成传输。
```

## 8. 课后任务

1. 找一个 `module_spi_driver` 的真实驱动。
2. 对比它和 I2C 驱动的 probe 参数差异。
3. 画出一次 SPI 读寄存器的 tx/rx 数据帧。
4. 整理 mode 0/1/2/3 的 CPOL/CPHA 表。

