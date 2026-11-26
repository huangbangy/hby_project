# 00 hello module

这是第一个 Linux 内核模块 demo，只做两件事：

- `insmod hello_drv.ko` 时打印加载日志。
- `rmmod hello_drv` 时打印卸载日志。

详细原理讲解见：[带学笔记_内核模块原理.md](带学笔记_内核模块原理.md)。

## 运行

```bash
make
sudo insmod hello_drv.ko
dmesg | tail -n 20
sudo rmmod hello_drv
dmesg | tail -n 20
```

## 你需要看懂

```c
module_init(hby_hello_init);
module_exit(hby_hello_exit);
```

`module_init()` 指定模块加载入口，`module_exit()` 指定模块卸载入口。

