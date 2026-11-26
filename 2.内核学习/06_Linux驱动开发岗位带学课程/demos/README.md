# 课程 demo

这个目录放本课程配套 demo。当前 demo 都不依赖 ARM 开发板，建议在 Ubuntu 虚拟机里运行。

环境：

```bash
sudo apt update
sudo apt install -y build-essential make gcc linux-headers-$(uname -r)
```

顺序：

1. `00_hello_module`：理解 `.ko`、`module_init`、`module_exit`。
2. `01_char_device`：理解 `/dev`、`cdev`、`file_operations`。
3. `02_virtual_platform`：理解 `device/driver/bus/probe/remove`。

通用命令：

```bash
make
sudo insmod xxx.ko
dmesg | tail -n 50
sudo rmmod xxx
make clean
```

