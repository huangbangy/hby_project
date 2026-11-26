# 02 virtual platform

这个 demo 在同一个模块里注册一个虚拟 `platform_device` 和一个 `platform_driver`，用来观察 Linux 设备模型的匹配过程。

真实板子上，`platform_device` 通常来自设备树或 ACPI；这里为了不依赖硬件，手动创建一个虚拟设备。

详细原理讲解见：[带学笔记_platform设备模型原理.md](带学笔记_platform设备模型原理.md)。

## 运行

```bash
make
sudo insmod hby_platform_pair.ko
dmesg | tail -n 40
sudo rmmod hby_platform_pair
dmesg | tail -n 40
make clean
```

## 你会看到

```text
hby_platform: driver registered
hby_platform: probe called
hby_platform: resource mem ...
hby_platform: device registered
```

卸载时会看到：

```text
hby_platform: remove called
hby_platform: device release
hby_platform: module unloaded
```

## 核心关系

```text
platform_driver.driver.name = "hby-demo-device"
platform_device.name        = "hby-demo-device"
```

名字匹配后，platform 总线调用驱动的 `probe()`。

真实设备树匹配时，常见结构是：

```c
static const struct of_device_id xxx_of_match[] = {
	{ .compatible = "vendor,chip" },
	{}
};
MODULE_DEVICE_TABLE(of, xxx_of_match);
```

设备树里写：

```dts
xxx@10000000 {
	compatible = "vendor,chip";
	reg = <0x10000000 0x100>;
	interrupts = <42>;
};
```

思想是一样的：设备描述先进入内核，驱动注册后由总线框架完成匹配，再调用 `probe()`。

