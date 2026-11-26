# 03 字符设备、VFS 与 file_operations

## 这一课解决什么问题

这一课回答：

```text
为什么 echo/cat 一个 /dev 节点会进入驱动？
设备号有什么用？
cdev 是什么？
file_operations 是什么？
copy_from_user/copy_to_user 为什么必要？
```

对应 demo：

- `demos/01_char_device`

## 1. 字符设备的核心思想

Linux 把很多设备做成文件：

```text
/dev/ttyS0
/dev/null
/dev/input/event0
/dev/hby_char
```

用户态通过文件接口访问：

```c
open()
read()
write()
ioctl()
close()
```

驱动通过 `struct file_operations` 提供实现：

```c
static const struct file_operations hby_fops = {
	.owner = THIS_MODULE,
	.open = hby_open,
	.release = hby_release,
	.read = hby_read,
	.write = hby_write,
	.llseek = no_llseek,
};
```

## 2. 写路径调用链

执行：

```bash
echo "hello driver" | sudo tee /dev/hby_char
```

路径：

```text
tee 进程
    ↓
open("/dev/hby_char")
    ↓
VFS 找到 inode
    ↓
inode 记录主设备号和次设备号
    ↓
内核根据设备号找到 cdev
    ↓
cdev 找到 file_operations
    ↓
hby_open()
    ↓
write()
    ↓
hby_write()
    ↓
copy_from_user()
    ↓
close()
    ↓
hby_release()
```

这条链一定要能画出来。

## 3. 设备号

```c
static dev_t hby_devno;
ret = alloc_chrdev_region(&hby_devno, 0, 1, HBY_CHAR_NAME);
```

`dev_t` 包含：

```text
major：主设备号，表示一类驱动
minor：次设备号，表示同一驱动下的具体设备
```

例子：

```text
ttyS0 和 ttyS1 可以 major 相同，minor 不同。
```

## 4. cdev

```c
cdev_init(&hby_cdev, &hby_fops);
cdev_add(&hby_cdev, hby_devno, 1);
```

含义：

```text
把设备号 hby_devno 和操作表 hby_fops 绑定起来。
以后用户访问这个设备号，就能进入这些函数。
```

## 5. /dev 节点

```c
hby_class = class_create(...);
device_create(hby_class, NULL, hby_devno, NULL, HBY_CHAR_NAME);
```

这会在 sysfs 里创建设备信息，udev 根据事件自动生成：

```text
/dev/hby_char
```

如果没有 udev，也可以手工：

```bash
sudo mknod /dev/hby_char c <major> <minor>
```

## 6. 用户指针

驱动里的：

```c
const char __user *buf
```

是用户空间地址，内核不能直接解引用。要用：

```c
copy_from_user()
copy_to_user()
```

原因：

```text
用户地址可能无效；
用户页面可能不在内存；
直接访问可能导致内核异常；
必须检查访问权限。
```

## 7. 锁

demo 里有全局缓冲区：

```c
static char hby_buf[HBY_BUF_SIZE];
static size_t hby_len;
static DEFINE_MUTEX(hby_lock);
```

读写都用 mutex 保护，防止多个进程并发访问时数据不一致。

为什么不用 spinlock？

```text
copy_from_user/copy_to_user 可能睡眠；
持有 spinlock 时不能睡眠；
所以这里用 mutex。
```

## 8. 资源释放

初始化顺序：

```text
alloc_chrdev_region
cdev_add
class_create
device_create
```

释放顺序：

```text
device_destroy
class_destroy
cdev_del
unregister_chrdev_region
```

驱动开发中，释放通常按申请的反方向进行。

## 9. 实验

```bash
cd demos/01_char_device
make
sudo insmod hby_char.ko
ls -l /dev/hby_char
echo "hello driver" | sudo tee /dev/hby_char
sudo cat /dev/hby_char
dmesg | tail -n 50
sudo rmmod hby_char
make clean
```

## 10. 面试表达

```text
字符设备通过 cdev 和 file_operations 暴露给用户空间。驱动初始化时申请设备号，初始化 cdev 并绑定 file_operations，再通过 class_create/device_create 让 udev 生成 /dev 节点。用户态 open/read/write 时，VFS 根据设备节点中的主次设备号找到 cdev，再调用对应的 file_operations。用户空间指针不能直接在内核解引用，需要通过 copy_from_user 或 copy_to_user 安全拷贝。
```

## 11. 课后练习

1. 把缓冲区改成 1024 字节。
2. 增加一个 `clear` ioctl，清空缓冲区。
3. 同时开两个终端，一个循环写，一个循环读。
4. 删除 mutex，思考会出现什么问题。

