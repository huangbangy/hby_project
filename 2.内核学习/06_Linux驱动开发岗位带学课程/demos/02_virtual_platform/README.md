# 02 virtual platform

运行：

```bash
make
sudo insmod hby_platform_pair.ko
dmesg | tail -n 50
sudo rmmod hby_platform_pair
dmesg | tail -n 50
make clean
```

学习目标：

```text
platform_device 描述设备；
platform_driver 描述驱动；
名字匹配后 bus 调用 probe；
resource 模拟 reg 和 irq。
```

