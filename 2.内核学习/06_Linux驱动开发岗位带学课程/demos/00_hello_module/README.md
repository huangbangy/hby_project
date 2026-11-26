# 00 hello module

运行：

```bash
make
sudo insmod hello_drv.ko
dmesg | tail -n 20
sudo rmmod hello_drv
dmesg | tail -n 20
make clean
```

学习目标：

```text
module_init 指定加载入口；
module_exit 指定卸载入口；
pr_info 输出到 dmesg。
```

