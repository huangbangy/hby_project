# 13 块设备、SCSI、SAS 与 NVMe 存储链路

## 这一课解决什么问题

这个岗位是“存储硬件平台”方向，必须理解存储链路：

```text
用户读写文件如何变成块 I/O；
SCSI/SAS/NVMe 在 Linux 里处于什么层；
队列、中断、DMA、错误恢复为什么重要。
```

参考源码：

- `0.Code_hby/drivers/nvme/host/core.c`
- `0.Code_hby/drivers/nvme/host/pci.c`
- `0.Code_hby/drivers/mpt3sas/mpt3sas_base.c`
- `0.Code_hby/drivers/mpt3sas/mpt3sas_scsih.c`

## 1. 块 I/O 主线

```text
应用 read/write
    ↓
文件系统
    ↓
block layer
    ↓
I/O scheduler / blk-mq
    ↓
具体块设备驱动
    ↓
DMA/队列/中断
    ↓
存储硬件
```

现代高性能块设备通常使用 blk-mq，多队列并发。

## 2. SCSI/SAS

SCSI 是命令模型，SAS 是物理/传输相关技术之一。Linux 中常见：

```text
SCSI midlayer
    ↓
HBA driver，比如 mpt3sas
    ↓
SAS expander / target / disk
```

驱动要处理：

```text
命令提交
完成中断
错误恢复
设备发现
热插拔
链路变化
超时
reset
```

## 3. NVMe

NVMe 是面向 PCIe SSD 的高性能协议。

核心概念：

```text
submission queue：提交队列
completion queue：完成队列
doorbell：通知设备队列更新的寄存器
PRP/SGL：描述数据 buffer
MSI-X：多队列中断
```

路径：

```text
block request
    ↓
nvme_queue_rq
    ↓
写 submission queue
    ↓
写 doorbell
    ↓
设备 DMA 读命令和数据
    ↓
设备写 completion queue
    ↓
MSI-X 中断
    ↓
驱动处理 completion
    ↓
block layer 完成请求
```

## 4. 存储驱动为什么难

难点在：

```text
并发高；
队列深；
中断多；
DMA 多；
错误恢复复杂；
热插拔和 reset 复杂；
数据一致性要求高；
性能和稳定性都重要。
```

## 5. 常见故障

| 现象 | 可能方向 |
| --- | --- |
| I/O timeout | 中断丢失、设备 hang、队列卡住、链路异常 |
| 磁盘掉盘 | SAS 链路、供电、reset、固件 |
| 性能下降 | 队列深度、中断亲和性、NUMA、CPU 占用 |
| panic | use-after-free、并发、错误恢复路径 |
| 数据错误 | DMA、cache、设备固件、内存问题 |

## 6. 阅读 mpt3sas 主线

先不要啃全部：

```text
mpt3sas_base_attach
    ↓
中断向量申请
    ↓
reply queue 初始化
    ↓
scsi host 注册
    ↓
设备发现
    ↓
I/O 提交和完成
    ↓
错误恢复
```

## 7. 面试表达

```text
存储驱动通常处在 block layer、SCSI midlayer 或 NVMe host 与具体硬件之间。以 NVMe 为例，block request 会进入 nvme_queue_rq，驱动构造命令写入 submission queue，并通过 doorbell 通知设备；设备通过 DMA 访问数据，完成后写 completion queue 并触发 MSI-X 中断，驱动处理中断后通知 block layer 完成请求。SAS/HBA 驱动则更多通过 SCSI midlayer 管理 target、device、错误恢复和链路变化。
```

## 8. 课后任务

1. 阅读 `nvme/host/pci.c`，找 `nvme_queue_rq`。
2. 画 NVMe request 到 completion 的路径。
3. 阅读 `mpt3sas_scsih.c`，找 SCSI host 注册相关代码。
4. 整理 I/O timeout 的排查清单。

