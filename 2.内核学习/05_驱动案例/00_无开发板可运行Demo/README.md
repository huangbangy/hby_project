# 无开发板可运行 Demo

这个目录放不依赖 ARM 开发板的 Linux 驱动 demo。建议在 Ubuntu 虚拟机里运行，普通 WSL 更适合写代码和看源码，不建议作为主要模块加载环境。

## 环境准备

```bash
sudo apt update
sudo apt install -y build-essential make gcc linux-headers-$(uname -r)
```

验证内核构建目录：

```bash
ls /lib/modules/$(uname -r)/build
```

## Demo 顺序

1. `00_hello_module`：最小内核模块，理解 `init/exit`。配套笔记见 `00_hello_module/带学笔记_内核模块原理.md`。
2. `01_char_device`：字符设备，理解 `/dev`、`file_operations`、用户态读写。配套笔记见 `01_char_device/带学笔记_字符设备原理.md`。
3. `02_virtual_platform`：虚拟 platform 设备，理解 `device/driver/bus/probe/remove`。配套笔记见 `02_virtual_platform/带学笔记_platform设备模型原理.md`。

## 通用操作

进入某个 demo 目录：

```bash
make
sudo insmod xxx.ko
dmesg | tail -n 30
sudo rmmod xxx
make clean
```

如果 `insmod` 报权限问题或 Secure Boot 相关问题，先在普通 Ubuntu 虚拟机里练，不要一开始就折腾复杂签名流程。

## 学习重点

跑通不是目的，跑通后要回答：

- 模块加载时执行了哪个函数？
- 用户空间怎么触发驱动函数？
- 内核框架怎么找到 `probe()`？
- 出错时资源按什么顺序释放？
- 日志里能不能看出完整生命周期？

