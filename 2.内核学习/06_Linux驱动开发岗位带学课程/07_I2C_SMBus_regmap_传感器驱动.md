# 07 I2C、SMBus 与 regmap

## 这一课解决什么问题

岗位要求熟悉 SMBus/I2C。你要掌握：

```text
I2C adapter/client/driver 是什么；
设备树里的 reg 为什么是 I2C 地址；
i2c_driver 怎么匹配；
regmap 为什么常用于寄存器访问；
hwmon/IIO 这类上层子系统怎么接。
```

参考源码：

- `0.Code_hby/drivers/iio/adc/ti-ads1015.c`
- `0.Code_hby/drivers/hwmon/lm75.c`
- `0.Code_hby/drivers/i2c/i2c-core-base.c`

## 1. I2C 模型

```text
I2C adapter：控制器，比如 SoC 的 I2C0
I2C client：挂在总线上的具体设备，比如地址 0x48 的 ADC
I2C driver：能驱动某类 client 的驱动
```

设备树：

```dts
i2c0 {
	status = "okay";

	adc@48 {
		compatible = "ti,ads1015";
		reg = <0x48>;
	};
};
```

这里 `reg = <0x48>` 不是内存地址，而是 I2C 从设备地址。

## 2. i2c_driver 骨架

```c
static const struct of_device_id hby_adc_of_match[] = {
	{ .compatible = "hby,adc-demo" },
	{}
};
MODULE_DEVICE_TABLE(of, hby_adc_of_match);

static int hby_adc_probe(struct i2c_client *client)
{
	dev_info(&client->dev, "addr=0x%02x\n", client->addr);
	return 0;
}

static void hby_adc_remove(struct i2c_client *client)
{
}

static struct i2c_driver hby_adc_driver = {
	.driver = {
		.name = "hby-adc",
		.of_match_table = hby_adc_of_match,
	},
	.probe = hby_adc_probe,
	.remove = hby_adc_remove,
};
module_i2c_driver(hby_adc_driver);
```

## 3. regmap

很多 I2C/SPI 芯片本质上是寄存器设备：

```text
寄存器 0x00：状态
寄存器 0x01：配置
寄存器 0x02：数据
```

不用 regmap 时，驱动要手写 I2C 读写细节。用 regmap 后：

```c
regmap_read(map, REG_STATUS, &val);
regmap_write(map, REG_CONFIG, cfg);
regmap_update_bits(map, REG_CONFIG, MASK, value);
```

好处：

- 统一 I2C/SPI 寄存器访问。
- 支持缓存。
- 支持 bit 更新。
- 方便 debugfs 调试。
- 让驱动更关注芯片逻辑。

## 4. ti-ads1015 阅读主线

阅读顺序：

```text
module_i2c_driver
    ↓
struct i2c_driver ads1015_driver
    ↓
ads1015_of_match
    ↓
ads1015_probe
    ↓
devm_regmap_init_i2c
    ↓
iio_info/read_raw
    ↓
ads1015_get_adc_result
```

它的核心链路：

```text
用户读 sysfs
    ↓
IIO framework
    ↓
ads1015_read_raw()
    ↓
配置 MUX/PGA/DR
    ↓
regmap_read conversion register
    ↓
返回 ADC 数值
```

## 5. SMBus

SMBus 可以理解为基于 I2C 的系统管理总线，常用于：

```text
电源监控
温度传感器
EEPROM
电池管理
PMBus
```

Linux 里常见 API：

```c
i2c_smbus_read_byte_data()
i2c_smbus_write_byte_data()
i2c_smbus_read_word_data()
i2c_smbus_write_word_data()
```

## 6. 常见问题

| 现象                | 排查                                    |
| ------------------- | --------------------------------------- |
| probe 不进          | compatible、I2C 控制器 status、设备地址 |
| 读写失败 `-ENXIO` | 设备地址错、硬件未上电、SCL/SDA 问题    |
| 数据不对            | endian、寄存器宽度、量程配置、转换延时  |
| 偶发 timeout        | 总线被拉低、时钟过快、硬件干扰          |

## 7. 面试表达

```text
I2C 驱动里 adapter 表示控制器，client 表示某个从设备，driver 表示能匹配该设备的驱动。设备树中 I2C 子节点的 reg 通常表示从设备地址，compatible 用于匹配 i2c_driver。对于寄存器型 I2C/SPI 芯片，我倾向使用 regmap 封装寄存器访问，这样驱动代码可以聚焦芯片配置、数据转换和上层子系统注册。
```

## 8. 课后任务

1. 阅读 `ti-ads1015.c`，找出 `i2c_driver`、`probe`、`regmap`。
2. 画出 `cat in_voltage0_raw` 到 I2C 寄存器读取的路径。
3. 阅读一个 hwmon I2C 驱动，比如 `lm75.c`。
4. 整理 I2C 设备 probe 不进的排查清单。
