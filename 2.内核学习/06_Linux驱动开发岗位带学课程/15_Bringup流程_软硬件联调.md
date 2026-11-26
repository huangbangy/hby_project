# 15 整机 Bringup 流程与软硬件联调

## 这一课解决什么问题

Bringup 是岗位核心。它不是单纯写代码，而是让一块新板子从不能启动到稳定运行。

## 1. 标准 Bringup 顺序

```text
上电和电源轨
    ↓
时钟源
    ↓
复位
    ↓
串口输出
    ↓
DDR
    ↓
U-Boot
    ↓
kernel 启动
    ↓
设备树
    ↓
基础外设
    ↓
高速外设 PCIe/SAS/网卡
    ↓
压力测试
```

## 2. 驱动视角排查链

一个外设不工作时：

```text
电源是否正常
clock 是否打开
reset 是否释放
pinmux 是否正确
设备树是否正确
probe 是否进入
寄存器能否读写
中断是否进来
DMA 是否正确
协议初始化是否成功
压力下是否稳定
```

这条链要背熟。

## 3. probe 不进怎么排

```text
模块是否加载；
驱动是否注册；
设备树节点是否存在；
status 是否 okay；
compatible 是否匹配；
总线控制器是否启用；
设备是否被别的驱动绑定；
dmesg 是否有 deferred probe。
```

命令：

```bash
dmesg | grep -i probe
find /sys/bus -name "*设备名*"
find /proc/device-tree -name compatible
```

## 4. 寄存器读写异常怎么排

现象：

```text
读全 0
读全 1
读时报错
写了不生效
```

排查：

```text
地址是否正确；
资源大小是否正确；
ioremap 是否成功；
clock 是否打开；
reset 是否释放；
电源是否正常；
总线权限/IOMMU/防火墙是否限制；
寄存器是否需要特殊 unlock。
```

## 5. 中断不来怎么排

```text
设备侧中断是否使能；
中断状态位是否置位；
设备树 interrupts 是否正确；
request_irq 是否成功；
/proc/interrupts 计数是否增加；
触发类型是否正确；
handler 是否清中断。
```

## 6. DMA 错误怎么排

```text
DMA mask 是否正确；
buffer 是否通过 DMA API 映射；
方向是否正确；
设备写入地址是否正确；
cache 同步是否正确；
IOMMU 是否报错；
buffer 生命周期是否足够。
```

## 7. Bringup 记录模板

每次 Bringup 要留记录：

```text
板卡版本：
软件版本：
内核版本：
设备树版本：
现象：
复现步骤：
当前卡在哪一步：
已确认正常项：
异常日志：
寄存器值：
下一步动作：
结论：
```

## 8. 面试表达

```text
Bringup 我会按硬件到软件、底层到上层的顺序排查。先确认电源、时钟、复位、pinmux，再确认设备树资源和驱动 probe，随后验证寄存器访问、中断、DMA 和协议初始化。对复杂问题我会保留日志、寄存器 dump、版本信息和复现步骤，把问题定位到硬件、设备树、驱动逻辑或上层配置中的具体环节。
```

## 9. 课后任务

1. 用这份模板模拟写一份“PCIe 设备 lspci 看不到”的排查记录。
2. 写一份“I2C 传感器 probe 不进”的排查记录。
3. 写一份“DMA 数据偶发错误”的排查记录。

