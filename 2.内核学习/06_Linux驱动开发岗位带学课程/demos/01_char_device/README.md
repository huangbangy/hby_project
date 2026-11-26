# 01 char device

运行：

```bash
make
sudo insmod hby_char.ko
ls -l /dev/hby_char
echo "hello driver" | sudo tee /dev/hby_char
sudo cat /dev/hby_char
dmesg | tail -n 50
sudo rmmod hby_char
make clean
```

学习目标：

```text
cdev 绑定设备号和 file_operations；
device_create 创建 /dev 节点；
copy_from_user 从用户空间拷贝数据；
mutex 保护共享缓冲区。
```

