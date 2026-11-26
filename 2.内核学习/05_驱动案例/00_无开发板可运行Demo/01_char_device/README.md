# 01 char device

这个 demo 创建一个 `/dev/hby_char` 字符设备。用户空间写入什么，后续读取就返回什么。

详细原理讲解见：[带学笔记_字符设备原理.md](带学笔记_字符设备原理.md)。

## 运行

```bash
make
sudo insmod hby_char.ko
dmesg | tail -n 30
ls -l /dev/hby_char
echo "hello driver" | sudo tee /dev/hby_char
sudo cat /dev/hby_char
sudo rmmod hby_char
make clean
```

## 调用链

写入路径：

```text
echo/tee
    ↓
write() 系统调用
    ↓
VFS
    ↓
hby_fops.write
    ↓
hby_write()
    ↓
copy_from_user()
```

读取路径：

```text
cat
    ↓
read() 系统调用
    ↓
VFS
    ↓
hby_fops.read
    ↓
hby_read()
    ↓
simple_read_from_buffer()
```

## 面试表达

字符设备的核心是把用户空间的文件操作映射到驱动的 `file_operations`。驱动通常在初始化时申请设备号、初始化 `cdev`、注册到内核，再通过 `class_create/device_create` 让 udev 自动生成 `/dev` 节点。

