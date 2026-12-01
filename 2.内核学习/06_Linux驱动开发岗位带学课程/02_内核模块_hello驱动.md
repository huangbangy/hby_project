# 02 内核模块与 hello 驱动

## 这一课解决什么问题

这一课让你知道：

```text
.ko 是什么；
insmod/rmmod 做了什么；
module_init/module_exit 为什么不是普通 main；
模块加载失败时怎么排。
```

对应 demo：

- `demos/00_hello_module`

## 1. 原理

用户态程序从 `main()` 开始执行，内核模块没有 `main()`。内核模块是被内核加载的一段代码，它的入口由宏声明：

```c
module_init(hby_hello_init);
module_exit(hby_hello_exit);
```

含义：

```text
加载模块时，内核调用 hby_hello_init；
卸载模块时，内核调用 hby_hello_exit。
```

`insmod hello_drv.ko` 的过程：

```text
insmod
    ↓
系统调用进入内核
    ↓
内核解析 .ko
    ↓
检查符号和版本
    ↓
加载到内核地址空间
    ↓
调用 module_init 指定的函数
```

`rmmod hello_drv` 的过程：

```text
检查模块引用计数
    ↓
调用 module_exit 指定的函数
    ↓
释放模块内存
```

## 2. 最小代码

```c
#include <linux/init.h>
#include <linux/module.h>

static int __init hby_hello_init(void)
{
	pr_info("hby_hello: module loaded\n");
	return 0;
}

static void __exit hby_hello_exit(void)
{
	pr_info("hby_hello: module unloaded\n");
}

module_init(hby_hello_init);
module_exit(hby_hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hby");
MODULE_DESCRIPTION("Minimal Linux kernel module demo");
```

## 3. 关键点

### 3.1 `return 0`

初始化函数返回 `0` 表示成功。如果返回负数，模块加载失败：

```c
return -EINVAL;
```

可以用这个练习观察 `insmod` 失败时的日志。

### 3.2 `pr_info`

`pr_info()` 写到内核日志缓冲区，不是普通终端输出。查看：

```bash
dmesg | tail -n 20
```

### 3.3 `MODULE_LICENSE("GPL")`

不写 license，内核可能提示模块污染，也可能无法使用某些 GPL-only 符号。真实项目里要认真处理 license。

## 4. 实验

```bash
cd demos/00_hello_module
make
sudo insmod hello_drv.ko
dmesg | tail -n 20
lsmod | grep hello
sudo rmmod hello_drv
dmesg | tail -n 20
make clean
```

观察：

```text
hby_hello: module loaded
hby_hello: module unloaded
```

## 5. 常见错误

| 现象                        | 原因                     | 处理                               |
| --------------------------- | ------------------------ | ---------------------------------- |
| `build: No such file`     | 没有内核 headers         | 安装 `linux-headers-$(uname -r)` |
| `Operation not permitted` | 权限或 Secure Boot       | 用 sudo，或换普通测试虚拟机        |
| `Invalid module format`   | 模块和当前内核版本不匹配 | 在目标机器重新编译                 |

## 6. 面试表达

```text
Linux 驱动可以编成内核模块，以 .ko 文件形式在运行时加载。模块通过 module_init 和 module_exit 声明加载、卸载入口。加载时内核解析模块、完成符号重定位并调用初始化函数；卸载时检查引用计数，再调用退出函数释放资源。模块化方式适合驱动开发阶段快速编译、加载和调试。
```

## 7. 课后练习

1. 修改日志内容，重新编译加载。
2. 把 init 返回值改成 `-EINVAL`，观察 `insmod` 报错。
3. 执行 `modinfo hello_drv.ko`，记录输出。
