# 01 环境搭建、QEMU 与源码阅读

## 这一课解决什么问题

你没有 ARM 开发板，所以学习环境要分层：

```text
Ubuntu 虚拟机：跑内核模块 demo
QEMU：练启动、串口、设备树、rootfs
Windows/WSL：写代码、看源码、整理笔记
本仓库 0.Code_hby：阅读内核关键源码
```

不要一开始就买板子。先把通用框架学会，后面上开发板时问题会少很多。

## 1. 推荐环境

### 1.1 Ubuntu 虚拟机

最推荐。原因：

- 可以编译外部模块。
- 可以 `insmod/rmmod`。
- 可以看 `dmesg`。
- 比普通 WSL 更接近真实 Linux。

安装工具：

```bash
sudo apt update
sudo apt install -y build-essential make gcc git vim linux-headers-$(uname -r)
```

验证：

```bash
uname -r
ls /lib/modules/$(uname -r)/build
```

如果第二条能看到目录，就能编译 demo。

### 1.2 QEMU

QEMU 用来练：

```text
内核启动
串口 console
rootfs
设备树 dtb
ARM64 virt 机器
```

后面学 U-Boot、设备树、ARM 时再上 QEMU，不必第一天就搞完。

### 1.3 WSL

WSL 适合：

```text
写 C 代码
看内核源码
跑 grep/rg
整理 Markdown 笔记
```

普通 WSL 不建议作为内核模块加载主环境，因为它的内核由 Windows 管理，模块加载能力和普通 Linux 不一样。

## 2. 本仓库源码怎么用

本仓库已有源码参考：

```text
0.Code_hby/drivers/pci
0.Code_hby/drivers/i2c
0.Code_hby/drivers/iio/adc/ti-ads1015.c
0.Code_hby/drivers/nvme/host
0.Code_hby/drivers/mpt3sas
0.Code_hby/drivers/hwmon
```

读源码不要从第一行看到最后一行，要按问题读：

```text
驱动注册结构体在哪里？
match table 在哪里？
probe 做了什么？
资源申请在哪里？
读写寄存器在哪里？
中断和 DMA 在哪里？
错误处理在哪里？
remove 怎么释放？
```

## 3. 常用命令

查文件：

```bash
rg --files drivers/i2c
```

查结构体：

```bash
rg -n "struct i2c_driver|module_i2c_driver|probe" drivers/i2c drivers/iio
```

看内核日志：

```bash
dmesg -w
dmesg | tail -n 80
```

看模块：

```bash
lsmod
modinfo xxx.ko
cat /proc/modules
```

看设备：

```bash
ls /sys/bus
ls /sys/class
cat /proc/devices
```

## 4. 编译外部模块的基本模型

外部模块 Makefile 通常是：

```makefile
obj-m += demo.o

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
```

核心思想：

```text
不要自己 gcc demo.c；
要借助当前内核的 build system 编译模块。
```

因为内核模块需要：

- 当前内核头文件。
- 当前内核编译参数。
- 模块符号版本。
- 内核 ABI 匹配。

## 5. 新手常见坑

### 5.1 headers 版本不匹配

现象：

```text
No such file or directory: /lib/modules/xxx/build
```

处理：

```bash
sudo apt install linux-headers-$(uname -r)
```

### 5.2 Secure Boot 阻止模块

现象：

```text
Operation not permitted
Required key not available
```

新手建议先在普通 Ubuntu 虚拟机关闭 Secure Boot 或使用不受限制的测试环境。

### 5.3 WSL 不能正常 insmod

如果你用的是普通 WSL，先不要在这上面纠结模块加载。用 Ubuntu 虚拟机更稳。

## 6. 面试表达

```text
我学习和调试 Linux 驱动时，会准备普通 Linux 虚拟机用于外部模块编译和 insmod/rmmod，准备 QEMU 用于内核启动、串口和设备树实验。源码阅读时不从头顺序读，而是先找 driver 结构体、match table、probe/remove、资源申请、中断/DMA 和错误路径，这样能快速抓住驱动主线。
```

## 7. 课后任务

1. 在 Ubuntu 虚拟机安装 `build-essential` 和 `linux-headers-$(uname -r)`。
2. 进入本课程 `demos/00_hello_module`，执行 `make`。
3. 用 `rg -n "struct pci_driver" 0.Code_hby/drivers/pci` 找 PCI 驱动注册结构。
4. 用 `rg -n "module_i2c_driver" 0.Code_hby/drivers` 找 I2C 驱动入口。

