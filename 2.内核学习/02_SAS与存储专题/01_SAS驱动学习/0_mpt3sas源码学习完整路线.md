# mpt3sas SAS 驱动源码学习完整路线

适用对象：Linux 驱动新手，已经知道一点 C 语言，但还不熟悉 SCSI/SAS/PCIe/DMA/中断。

源码入口：`0.Code_hby/drivers/mpt3sas`

文档目标：

1. 先让你知道这个驱动整体在 Linux 存储栈中的位置。
2. 再告诉你每个源码文件负责什么。
3. 然后按真实运行流程读代码：加载 -> probe -> 初始化 HBA -> 发现硬盘 -> 下发 IO -> 中断完成 -> 错误恢复 -> 卸载。
4. 最后给你一套可执行的学习计划、调试命令、练习题和排查方法。

---

## 0. 先回答 mpt35sas 是什么

你提到的 `mpt35sas` 很容易让人误会成另一个独立驱动。就当前本地源码来看，没有独立的 `mpt35sas` 目录或 `mpt35sas.c` 文件。

真正的情况更像这样：

```text
mpt3sas
  -> 同一个 Linux 驱动模块
  -> 支持 SAS2、SAS3、SAS3.5、部分 Tri-Mode/PCIe NVMe 控制器
  -> 通过不同 PCI Device ID、MPI 版本、功能位区分硬件代际
```

源码里可以看到这些证据：

- `mpt3sas_ctl.h:160` 定义了 `MPT3_IOCTL_INTERFACE_SAS35`。
- `mpt3sas_base.h:987` 附近有 `SAS3.5 support` 的结构定义。
- `mpt3sas_scsih.c:12650` 附近把 `SAS3508/SAS3516/SAS3408/SAS3416` 放进 PCI 设备表。
- `mpt3sas_scsih.c:12020` 附近把一批 `MPI26_MFGPAGE_DEVID_*` 控制器归到 `MPI26_VERSION`。

所以，新手学习时不要先找 `mpt35sas`。正确路线是读 `mpt3sas`，并在里面关注 SAS3.5 相关分支。

如果后续要拉一份 Linux 主线代码做对比，建议拉主线的 `drivers/scsi/mpt3sas`，不要另建成 `mpt35sas`，否则容易把自己绕晕。

参考拉取方式：

```bash
git clone --depth 1 --filter=blob:none --sparse https://github.com/torvalds/linux.git linux-mpt3sas-upstream
cd linux-mpt3sas-upstream
git sparse-checkout set drivers/scsi/mpt3sas
```

---

## 1. 你要先建立的总心智模型

先把 mpt3sas 想成一个翻译官。

Linux 上层想说的是：

```text
我要读 /dev/sdb 的某些扇区。
```

SCSI 中层把它翻译成：

```text
这是一个 struct scsi_cmnd，里面有 READ/WRITE/INQUIRY/TEST UNIT READY 等 SCSI CDB。
```

mpt3sas 再把它翻译成：

```text
这是一个 MPI SCSI IO Request，里面有 CDB、目标 handle、数据长度、DMA SGL、sense buffer 地址。
```

HBA 固件真正看懂的是：

```text
请求描述符 + 消息帧 + DMA 地址 + 队列位置。
```

硬件执行完以后，方向反过来：

```text
硬盘完成
  -> HBA 写 reply descriptor
  -> MSI-X 中断
  -> mpt3sas 找到对应 scsi_cmnd
  -> 填 result/sense/resid
  -> scsi_done()
  -> SCSI 中层/块层结束这个请求
```

这就是你后面读所有函数时的主线。

---

## 2. Linux 存储栈中的位置

mpt3sas 是 SCSI lower-level driver，也就是 SCSI 底层驱动。

它位于这条链路的下半段：

```text
用户进程
  -> 文件系统
  -> 块层 block layer
  -> SCSI 磁盘驱动 sd
  -> SCSI 中层 scsi_mod
  -> mpt3sas 底层驱动
  -> PCIe HBA 控制器
  -> SAS expander / SAS disk / SATA disk / 部分 PCIe NVMe 设备
```

它不负责：

- 文件系统语义。
- `/dev/sdX` 的块设备注册细节。
- bio 如何合并、调度、拆分。
- 磁盘分区表解析。

它负责：

- PCI 设备 probe/remove。
- HBA 控制器初始化。
- 和固件通过 MPI 协议通信。
- 把 `struct scsi_cmnd` 转成硬件请求。
- 管理 DMA 内存池、请求帧、reply 队列、MSI-X 中断。
- 处理 SAS 拓扑、设备上下线、expander、enclosure、RAID volume。
- 对接 Linux SCSI error handling。

---

## 3. 学习前必须认识的对象

### 3.1 HBA

HBA 是 Host Bus Adapter，也就是主机总线适配器。你可以把它理解成一张 SAS 控制卡。

一张 HBA 对应 Linux 里的一个 `struct Scsi_Host`，也对应 mpt3sas 里的一个 `struct MPT3SAS_ADAPTER`。

### 3.2 IOC

源码里大量使用 `ioc`，它通常指一块控制器实例，类型是：

```c
struct MPT3SAS_ADAPTER *ioc
```

IOC 可以理解为 HBA 控制器加固件的运行实体。代码里所有寄存器、队列、DMA 池、设备链表、状态标志都挂在 `ioc` 上。

读这个驱动时，看到 `ioc->xxx`，你要马上想：

```text
这是这一张 HBA 卡自己的状态。
```

### 3.3 MPI

MPI 是 Message Passing Interface，不是并行计算那个 MPI，而是 Broadcom/LSI MPT Fusion 固件协议。

驱动和固件之间不是直接说“读盘”，而是发送各种 MPI message：

- `MPI2_FUNCTION_IOC_INIT`：初始化 IOC。
- `MPI2_FUNCTION_SCSI_IO_REQUEST`：普通 SCSI IO。
- `MPI2_FUNCTION_SCSI_TASK_MGMT`：abort/reset 等任务管理。
- `MPI2_FUNCTION_CONFIG`：读写固件配置页。
- `MPI2_FUNCTION_PORT_ENABLE`：让固件开始发现 SAS 拓扑。
- `MPI2_FUNCTION_EVENT_NOTIFICATION`：订阅固件事件。

相关定义在：

- `mpi/mpi2.h`
- `mpi/mpi2_ioc.h`
- `mpi/mpi2_init.h`
- `mpi/mpi2_cnfg.h`
- `mpi/mpi2_sas.h`
- `mpi/mpi2_raid.h`
- `mpi/mpi2_pci.h`

### 3.4 SMID

SMID 是 System Message ID。你可以把它看成一次请求的编号。

流程是：

```text
从 free list 拿一个 smid
  -> smid 对应一块 request frame
  -> request frame 填 MPI 请求
  -> 投递给硬件
  -> 硬件完成时 reply descriptor 带回 smid
  -> 驱动用 smid 找回原来的 scsi_cmnd
  -> 释放 smid
```

关键函数：

- `mpt3sas_base_get_smid()`：`mpt3sas_base.c:3927`
- `mpt3sas_base_get_smid_scsiio()`：`mpt3sas_base.c:3958`
- `mpt3sas_base_free_smid()`：`mpt3sas_base.c:4048`

### 3.5 handle

`handle` 是固件给设备分配的短编号，通常是 `u16`。

同一块盘可能有：

- SAS address：全局地址，像 MAC 地址。
- handle：固件内部临时编号。
- H:C:T:L：Linux SCSI 中层编号。

新手最常混淆这三个。

建议这样记：

```text
SAS address: 设备身份证，比较稳定
handle: 固件内部门牌号，可能随拓扑变化
Host:Channel:Target:LUN: Linux SCSI 中层展示给系统的路径
```

### 3.6 phy / port / rphy

SAS 是拓扑网络，不只是“一根线接一块盘”。

- phy：物理链路口。
- port：一个或多个 phy 组成的逻辑端口。
- rphy：remote phy，Linux SAS transport 用来表示远端设备。
- expander：扩展器，类似 SAS 网络交换设备。
- enclosure：磁盘框或背板，常和 SES 设备相关。

mpt3sas 通过 `mpt3sas_transport.c` 把这些对象上报给 Linux SAS transport 层。

---

## 4. 源码文件地图

当前目录：

```text
0.Code_hby/drivers/mpt3sas
  Kconfig
  Makefile
  mpt3sas_base.c
  mpt3sas_base.h
  mpt3sas_config.c
  mpt3sas_ctl.c
  mpt3sas_ctl.h
  mpt3sas_debug.h
  mpt3sas_debugfs.c
  mpt3sas_scsih.c
  mpt3sas_transport.c
  mpt3sas_trigger_diag.c
  mpt3sas_trigger_diag.h
  mpt3sas_trigger_pages.h
  mpt3sas_warpdrive.c
  mpi/
```

### 4.1 `mpt3sas_scsih.c`

这是最适合新手作为入口的文件。名字里的 `scsih` 可以理解为 SCSI host。

它负责：

- 模块入口和出口。
- PCI driver 注册。
- PCI ID 表。
- probe/remove/shutdown/suspend/resume。
- `scsi_host_template`。
- `queuecommand`。
- SCSI error handling 回调。
- 设备发现、设备上下线。
- 固件事件处理。
- SAS/PCIe/RAID 设备对象管理。

关键位置：

- `MODULE_*`：`mpt3sas_scsih.c:86`
- 模块参数：`mpt3sas_scsih.c:110`
- `scsi_host_template`：`mpt3sas_scsih.c:11901`、`mpt3sas_scsih.c:11939`
- `pci_device_id` 表：`mpt3sas_scsih.c:12568`
- `pci_driver`：`mpt3sas_scsih.c:12722`
- `_mpt3sas_init()`：`mpt3sas_scsih.c:12820`
- `_scsih_probe()`：`mpt3sas_scsih.c:12059`
- `scsih_qcmd()`：`mpt3sas_scsih.c:5114`
- `_scsih_io_done()`：`mpt3sas_scsih.c:5689`
- `scsih_abort()`：`mpt3sas_scsih.c:3284`
- `scsih_dev_reset()`：`mpt3sas_scsih.c:3358`
- `scsih_target_reset()`：`mpt3sas_scsih.c:3439`
- `scsih_host_reset()`：`mpt3sas_scsih.c:3518`

### 4.2 `mpt3sas_base.c`

这是硬件和固件通信底座。

它负责：

- PCI BAR 映射。
- DMA mask 设置。
- request/reply/sense/chain buffer 内存池。
- MSI-X 中断申请。
- reply queue 处理。
- request descriptor 投递。
- IOC facts、port facts、IOC init。
- controller reset。
- callback handler 注册和分发。

关键位置：

- 模块参数：`mpt3sas_base.c:76`
- `_base_interrupt()`：`mpt3sas_base.c:1897`
- `_base_process_reply_queue()`：`mpt3sas_base.c:1692`
- `mpt3sas_base_register_callback_handler()`：`mpt3sas_base.c:2058`
- `_base_build_sg_scmd()`：`mpt3sas_base.c:2710`
- `_base_request_irq()`：`mpt3sas_base.c:3152`
- `mpt3sas_base_get_smid()`：`mpt3sas_base.c:3927`
- `_base_put_smid_scsi_io()`：`mpt3sas_base.c:4196`
- `_base_put_smid_default()`：`mpt3sas_base.c:4304`
- `_base_allocate_memory_pools()`：`mpt3sas_base.c:6284`
- `mpt3sas_base_get_iocstate()`：`mpt3sas_base.c:6719`
- `_base_send_ioc_init()`：`mpt3sas_base.c:7529`
- `mpt3sas_base_make_ioc_ready()`：`mpt3sas_base.c:8112`
- `mpt3sas_base_attach()`：`mpt3sas_base.c:8405`
- `mpt3sas_base_detach()`：`mpt3sas_base.c:8722`
- `mpt3sas_base_hard_reset_handler()`：`mpt3sas_base.c:8941`

### 4.3 `mpt3sas_config.c`

这是配置页读写层。

固件有很多 config page，驱动通过它们获取：

- 控制器能力。
- SAS 设备信息。
- SAS expander 信息。
- enclosure 信息。
- phy 信息。
- RAID volume 信息。
- PCIe/NVMe 设备信息。

典型模式：

```text
先发 PAGE_HEADER
  -> 得到页大小和版本
  -> 分配 buffer
  -> 再发 PAGE_READ_CURRENT 或 PAGE_WRITE_CURRENT
```

关键函数：

- `_config_request()`：`mpt3sas_config.c:296`
- `mpt3sas_config_get_sas_device_pg0()`：`mpt3sas_config.c:1149`
- `mpt3sas_config_get_pcie_device_pg0()`：`mpt3sas_config.c:1190`
- `mpt3sas_config_get_sas_iounit_pg0()`：`mpt3sas_config.c:1356`
- `mpt3sas_config_get_expander_pg0()`：`mpt3sas_config.c:1480`
- `mpt3sas_config_get_enclosure_pg0()`：`mpt3sas_config.c:1563`
- `mpt3sas_config_get_phy_pg0()`：`mpt3sas_config.c:1602`
- `mpt3sas_config_get_raid_volume_pg0()`：`mpt3sas_config.c:1773`

### 4.4 `mpt3sas_transport.c`

这是 Linux SAS transport 对接层。

它负责把 HBA/phy/port/rphy 暴露到 Linux 的 SAS transport class。

你在系统上看到的这些路径，很多都来自这里：

```text
/sys/class/sas_host/
/sys/class/sas_phy/
/sys/class/sas_port/
/sys/class/sas_device/
/sys/class/sas_expander/
```

关键函数：

- `mpt3sas_transport_port_add()`：`mpt3sas_transport.c:679`
- `mpt3sas_transport_port_remove()`：`mpt3sas_transport.c:886`
- `mpt3sas_transport_add_host_phy()`：`mpt3sas_transport.c:1018`
- `mpt3sas_transport_update_links()`：`mpt3sas_transport.c:1159`
- `mpt3sas_transport_functions`：`mpt3sas_transport.c:2183`

### 4.5 `mpt3sas_ctl.c`

这是用户态控制接口。通常和 ioctl、诊断、工具交互有关。

你可以先不深入它。等主流程读顺以后，再看：

- 用户态工具如何查询 adapter 信息。
- 如何发 passthrough。
- 如何处理 diag buffer。
- 如何查询 driver version、firmware version、adapter type。

SAS3.5 的 ioctl 类型判断也在这里：

- `MPT3_IOCTL_INTERFACE_SAS35` 使用位置：`mpt3sas_ctl.c:1257`

### 4.6 `mpt3sas_debugfs.c`

debugfs 支持。新手可后读。

### 4.7 `mpt3sas_trigger_diag.c`

诊断触发器。用于固件/驱动诊断，和问题定位有关。主流程读顺后再看。

### 4.8 `mpt3sas_warpdrive.c`

老的 WarpDrive/特殊硬件支持。不是入门主线。

### 4.9 `mpi/`

这是协议头文件，不是普通业务逻辑。

读法：

- 不要从头到尾背。
- 遇到 `MPI2_FUNCTION_*`、`MPI2_EVENT_*`、`Mpi2SCSIIORequest_t` 时再跳进去查字段。

常用文件：

- `mpi2.h`：函数号、IOC status、descriptor、寄存器偏移。
- `mpi2_ioc.h`：IOC init、events。
- `mpi2_init.h`：SCSI IO 请求和 reply。
- `mpi2_cnfg.h`：config page。
- `mpi2_sas.h`：SAS 协议相关。
- `mpi2_raid.h`：RAID 相关。
- `mpi2_pci.h`：PCIe/NVMe 相关。

---

## 5. Kconfig 和 Makefile 怎么读

### 5.1 Kconfig

`Kconfig` 里最重要的是：

```text
config SCSI_MPT3SAS
    tristate "LSI MPT Fusion SAS 3.0 & SAS 2.0 Device Driver"
    depends on PCI && SCSI
    select SCSI_SAS_ATTRS
    select RAID_ATTRS
    select IRQ_POLL
```

这说明：

- 这个驱动依赖 PCI，因为 HBA 是 PCIe 设备。
- 这个驱动依赖 SCSI，因为它注册为 SCSI host。
- 它使用 SAS transport 属性。
- 它支持 RAID 属性。
- 它可能使用 irq poll 机制。

还有两个 SGE 配置：

- `SCSI_MPT2SAS_MAX_SGE`
- `SCSI_MPT3SAS_MAX_SGE`

SGE 是 scatter-gather entry，和 DMA 分散聚集传输有关。

### 5.2 Makefile

`Makefile` 告诉你最后只生成一个模块：

```makefile
obj-$(CONFIG_SCSI_MPT3SAS) += mpt3sas.o
```

但是这个模块由多个 `.o` 组成：

```makefile
mpt3sas-y += mpt3sas_base.o
mpt3sas-y += mpt3sas_config.o
mpt3sas-y += mpt3sas_scsih.o
mpt3sas-y += mpt3sas_transport.o
mpt3sas-y += mpt3sas_ctl.o
mpt3sas-y += mpt3sas_trigger_diag.o
mpt3sas-y += mpt3sas_warpdrive.o
mpt3sas-y += mpt3sas_debugfs.o
```

所以系统里看到的是一个 `mpt3sas.ko`，但源码按职责拆成多个文件。

---

## 6. 加载驱动时发生了什么

主线：

```text
module_init(_mpt3sas_init)
  -> sas_attach_transport()
  -> mpt3sas_base_initialize_callback_handler()
  -> 注册各种 completion callback
  -> pci_register_driver(&mpt3sas_driver)
```

位置：

- `_mpt3sas_init()`：`mpt3sas_scsih.c:12820`
- `module_init(_mpt3sas_init)`：`mpt3sas_scsih.c:12890`
- `sas_attach_transport()`：`mpt3sas_scsih.c:12828`
- callback 注册：`mpt3sas_scsih.c:12746`

### 6.1 `sas_attach_transport()`

它把驱动接入 Linux SAS transport 层。

相关模板：

```c
struct sas_function_template mpt3sas_transport_functions
```

位置：`mpt3sas_transport.c:2183`

你可以理解为：

```text
SCSI 中层负责 SCSI 设备对象
SAS transport 负责 SAS 拓扑对象
mpt3sas 同时要接入两边
```

### 6.2 callback handler 机制

mpt3sas 有一个全局回调数组：

```c
static MPT_CALLBACK mpt_callbacks[MPT_MAX_CALLBACKS];
```

不同类型的请求注册不同 callback：

- 普通 SCSI IO：`_scsih_io_done`
- task management：`_scsih_tm_done`
- base 内部命令：`mpt3sas_base_done`
- port enable：`mpt3sas_port_enable_done`
- config page：`mpt3sas_config_done`
- ioctl：`mpt3sas_ctl_done`

完成中断来了以后，驱动根据 `smid` 找出 `cb_idx`，再调用对应 callback。

这套设计非常重要。读懂它，后面 IO 完成、config 完成、reset 完成都容易理解。

---

## 7. PCI probe 总流程

当系统发现 PCI 设备匹配 `mpt3sas_pci_table`，会调用：

```text
_scsih_probe()
```

位置：`mpt3sas_scsih.c:12059`

主流程可以简化成：

```text
_scsih_probe(pdev, id)
  -> 判断 HBA 属于 MPI2/MPI25/MPI26 哪个版本
  -> 分配 Scsi_Host
  -> 初始化 MPT3SAS_ADAPTER ioc
  -> 初始化链表、锁、workqueue、各种参数
  -> mpt3sas_base_attach(ioc)
  -> scsi_add_host(shost, &pdev->dev)
  -> scsi_scan_host(shost)
```

### 7.1 为什么先分配 `Scsi_Host`

Linux SCSI 中层要求底层驱动先给它一个 host 对象。

一个 `Scsi_Host` 代表一张控制器卡。

`Scsi_Host` 里可以放驱动私有数据，mpt3sas 把 `struct MPT3SAS_ADAPTER` 放进去，这样 SCSI 中层回调时能找回自己的 `ioc`。

### 7.2 `scsi_host_template`

`scsi_host_template` 是底层驱动交给 SCSI 中层的一张函数表。

关键字段：

```text
.queuecommand
.target_alloc
.target_destroy
.scan_start
.scan_finished
.eh_abort_handler
.eh_device_reset_handler
.eh_target_reset_handler
.eh_host_reset_handler
```

位置：

- `mpt2sas_driver_template`：`mpt3sas_scsih.c:11901`
- `mpt3sas_driver_template`：`mpt3sas_scsih.c:11939`

新手可以把它理解为：

```text
SCSI 中层问：你这个底层驱动怎么发命令？
mpt3sas 答：调用我的 scsih_qcmd。

SCSI 中层问：命令超时怎么办？
mpt3sas 答：先调用我的 scsih_abort，再 device reset，再 target reset，再 host reset。

SCSI 中层问：扫描什么时候开始和结束？
mpt3sas 答：调用我的 scsih_scan_start/scsih_scan_finished。
```

---

## 8. `mpt3sas_base_attach()` 做了什么

位置：`mpt3sas_base.c:8405`

这是控制器真正初始化的核心。

简化流程：

```text
mpt3sas_base_attach(ioc)
  -> pci_enable_device / DMA mask / BAR map
  -> 判断硬件能力、选择 SG 格式
  -> 选择 request descriptor 投递函数
  -> mpt3sas_base_make_ioc_ready()
  -> 获取 IOC facts / port facts
  -> 分配 request/reply/sense/chain 等 DMA 内存池
  -> 初始化 reply queue
  -> 申请 MSI-X/IRQ
  -> 发送 IOC Init
  -> 发送 Port Enable
  -> 开 watchdog
```

### 8.1 PCI 资源和寄存器映射

HBA 是 PCIe 设备。驱动需要：

- 使能 PCI 设备。
- 设置 DMA mask。
- 映射 BAR。
- 找到消息单元寄存器。

映射后，驱动才能读写这些寄存器：

- Doorbell。
- Host Interrupt Status。
- Host Interrupt Mask。
- Request Descriptor Post。
- Reply Post Host Index。

寄存器偏移定义在 `mpi/mpi2.h`。

### 8.2 DMA mask

源码中可以看到 SAS3/SAS35 控制器设置 63 bit DMA mask 的注释。

位置：`mpt3sas_base.c:3035`

DMA mask 决定硬件能访问多大的物理地址范围。存储驱动里这很关键，因为请求数据缓冲区通常通过 DMA 传输。

### 8.3 内存池

`_base_allocate_memory_pools()` 在 `mpt3sas_base.c:6284`。

它会分配：

- request frame pool：给主机填 MPI request。
- reply free pool：给固件放普通 reply。
- reply post queue：给固件写完成描述符。
- sense buffer pool：SCSI CHECK CONDITION 时放 sense data。
- chain buffer pool：SGL 太长时串起来。
- internal command buffer：内部命令用。

这里的学习重点不是每个大小怎么算，而是知道这些池分别服务什么。

建议你画一张图：

```text
scsi_cmnd
  -> request_tracker
  -> smid
  -> request frame
  -> SGL / chain buffer
  -> sense buffer
  -> reply descriptor
```

### 8.4 IOC Init

`_base_send_ioc_init()` 在 `mpt3sas_base.c:7529`。

它填的是 `Mpi2IOCInitRequest_t`。

大概内容包括：

- MPI 版本。
- System Request Frame Size。
- Reply Free Queue 地址。
- Reply Descriptor Post Queue 地址。
- Sense Buffer 地址。
- MSI-X vector 数。

这一步相当于告诉固件：

```text
驱动准备好了，队列在这些 DMA 地址，后面你按这个格式和我通信。
```

---

## 9. 启动发现设备的流程

驱动初始化后，不是自己一块盘一块盘扫线缆，而是让固件去发现拓扑。

关键命令：

```text
Port Enable
```

关键函数：

- `mpt3sas_port_enable()`：`mpt3sas_base.c:7746`
- `mpt3sas_port_enable_done()`：`mpt3sas_base.c:7637`

简化流程：

```text
驱动发送 Port Enable
  -> 固件开始 SAS discovery
  -> 固件通过 event 上报拓扑变化
  -> mpt3sas_scsih_event_callback 在中断上下文接收事件
  -> 复制 event data
  -> 丢到 firmware_event_thread workqueue
  -> _mpt3sas_fw_work 在进程上下文处理
  -> 根据事件类型调用对应函数
```

关键位置：

- `mpt3sas_scsih_event_callback()`：`mpt3sas_scsih.c:10832`
- `_scsih_fw_event_add()`：`mpt3sas_scsih.c:3551`
- `_mpt3sas_fw_work()`：`mpt3sas_scsih.c:10691`

### 9.1 为什么事件要放到 workqueue

因为中断上下文不能睡眠，不能做太复杂的事情。

设备发现可能会：

- 读 config page。
- 分配内存。
- 调用 SCSI/SAS transport 层。
- 等设备 ready。
- 打印大量日志。

这些都不适合直接在中断里做，所以中断里只快速保存事件，真正处理放到 workqueue。

### 9.2 常见事件

定义在 `mpi/mpi2_ioc.h`：

- `MPI2_EVENT_SAS_DISCOVERY`
- `MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST`
- `MPI2_EVENT_SAS_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_SAS_ENCL_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_IR_CONFIGURATION_CHANGE_LIST`
- `MPI2_EVENT_IR_VOLUME`
- `MPI2_EVENT_IR_PHYSICAL_DISK`
- `MPI2_EVENT_PCIE_TOPOLOGY_CHANGE_LIST`
- `MPI2_EVENT_PCIE_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_PCIE_ENUMERATION`

处理分发在 `_mpt3sas_fw_work()`：

```text
MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> _scsih_sas_topology_change_event()

MPI2_EVENT_SAS_DEVICE_STATUS_CHANGE
  -> _scsih_sas_device_status_change_event()

MPI2_EVENT_PCIE_TOPOLOGY_CHANGE_LIST
  -> _scsih_pcie_topology_change_event()

MPI2_EVENT_IR_CONFIGURATION_CHANGE_LIST
  -> _scsih_sas_ir_config_change_event()
```

位置：`mpt3sas_scsih.c:10703`

---

## 10. SAS 设备上线流程

一块 SAS/SATA 盘插入后，大致路线：

```text
固件发现拓扑变化
  -> MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> _scsih_sas_topology_change_event()
  -> 判断 reason code
  -> 读取 SAS Device Page 0
  -> 创建/更新 _sas_device
  -> mpt3sas_transport_port_add()
  -> SAS transport 创建 port/rphy
  -> SCSI 中层扫描 target/lun
  -> sd 驱动注册 /dev/sdX
```

关键函数：

- `_scsih_sas_topology_change_event()`：`mpt3sas_scsih.c:7566`
- `_scsih_check_device()`：可用 `rg "_scsih_check_device"` 定位。
- `_scsih_add_device()`：可用 `rg "_scsih_add_device"` 定位。
- `_scsih_sas_device_add()`：可用 `rg "_scsih_sas_device_add"` 定位。
- `mpt3sas_transport_port_add()`：`mpt3sas_transport.c:679`

### 10.1 读懂 reason code

拓扑变化事件不是直接告诉你“新增一块盘”这么简单，而是通过 reason code 和 phy status 表达：

- 目标新增。
- 目标不响应。
- phy 变化。
- 无变化。
- delay not responding。

对应定义在 `mpi/mpi2_ioc.h`：

- `MPI2_EVENT_SAS_TOPO_RC_TARG_ADDED`
- `MPI2_EVENT_SAS_TOPO_RC_TARG_NOT_RESPONDING`
- `MPI2_EVENT_SAS_TOPO_RC_PHY_CHANGED`
- `MPI2_EVENT_SAS_TOPO_RC_DELAY_NOT_RESPONDING`

### 10.2 `_sas_device` 是什么

`struct _sas_device` 在 `mpt3sas_base.h:556`。

它是驱动内部对一块 SAS/SATA 设备的记录，常见字段包括：

- `handle`
- `sas_address`
- `device_info`
- `phy`
- `enclosure_handle`
- `slot`
- `volume_handle`
- `starget`
- `rphy`

它不是 Linux 的 `struct scsi_device`。

可以这样理解：

```text
_sas_device:
  mpt3sas 自己记录一块盘

scsi_target / scsi_device:
  SCSI 中层记录一块 target 和一个 LUN

sas_rphy / sas_port:
  SAS transport 记录拓扑对象
```

这三个层次经常互相引用，但不是同一个东西。

---

## 11. SCSI 对象关系

你之前笔记里已经记录过这几个对象，这里从 mpt3sas 角度再串一次。

```text
scsi_host_template
  -> 驱动能力模板，静态函数表

Scsi_Host
  -> 一张 HBA 卡，一个控制器实例

scsi_target
  -> 一个远端目标

scsi_device
  -> 目标里的某个 LUN，普通硬盘通常是 LUN 0

gendisk / /dev/sdX
  -> sd 驱动把 scsi_device 暴露给块层
```

对应关系：

```text
mpt3sas_driver_template
  -> scsi_host_alloc()
  -> Scsi_Host
  -> ioc = shost_priv(shost)
  -> scsi_add_host()
  -> scsi_scan_host()
  -> scsi_target
  -> scsi_device
  -> sd_probe()
  -> /dev/sdX
```

SAS transport 另有一套拓扑对象：

```text
sas_host
  -> sas_phy
  -> sas_port
  -> sas_rphy
```

这两套对象互相配合：

- SCSI 对象负责“可以发 SCSI 命令”。
- SAS transport 对象负责“它在 SAS 拓扑中的位置”。

---

## 12. 普通 IO 下发流程

这是最重要的一条线。

从块层来的读写请求，最后会进入：

```text
scsih_qcmd()
```

位置：`mpt3sas_scsih.c:5114`

简化流程：

```text
scsih_qcmd(shost, scmd)
  -> 根据 scmd 找 starget/sdev/ioc
  -> 检查设备是否 blocked/deleted/recovery
  -> 获取 sas_device / pcie_device / raid_device
  -> mpt3sas_base_get_smid_scsiio()
  -> mpi_request = mpt3sas_base_get_msg_frame(ioc, smid)
  -> 填 Mpi2SCSIIORequest_t
  -> 复制 scmd->cmnd 到 mpi_request->CDB
  -> 设置 DevHandle
  -> 设置 DataLength
  -> 设置 SenseBufferLowAddress
  -> build SGL
  -> 选择普通路径或 fast path
  -> ioc->put_smid_scsi_io() 或 ioc->put_smid_fast_path()
```

### 12.1 `struct scsi_cmnd`

SCSI 中层交给驱动的是 `struct scsi_cmnd`。

你先关注这些字段：

- `scmd->cmnd`：SCSI CDB，比如 READ(10)、WRITE(10)、INQUIRY。
- `scmd->cmd_len`：CDB 长度。
- `scsi_bufflen(scmd)`：数据长度。
- `scsi_sglist(scmd)`：scatter-gather list。
- `scmd->device`：对应 `struct scsi_device`。
- `scmd->sense_buffer`：sense 数据放这里。
- `scmd->result`：完成状态。

### 12.2 `Mpi2SCSIIORequest_t`

定义在 `mpi/mpi2_init.h:94`。

驱动把 `scsi_cmnd` 翻译成 `Mpi2SCSIIORequest_t`。

重点字段：

- `Function`：通常是 `MPI2_FUNCTION_SCSI_IO_REQUEST`。
- `DevHandle`：固件识别目标设备用。
- `CDB`：SCSI 命令。
- `DataLength`：传输长度。
- `SenseBufferLowAddress`：sense buffer DMA 地址。
- `SGLOffset0`：SGL 起始位置。
- `SGLFlags` / `IoFlags` / `Control`：控制位。

### 12.3 SGL 是什么

SGL 是 scatter-gather list。

上层给驱动的数据 buffer 可能不是连续物理内存，所以需要一组 DMA 段描述：

```text
段 0: DMA 地址 A，长度 4K
段 1: DMA 地址 B，长度 8K
段 2: DMA 地址 C，长度 4K
```

mpt3sas 要把 Linux 的 `struct scatterlist` 翻译成 MPI SGE。

关键函数：

- `_base_build_sg_scmd()`：`mpt3sas_base.c:2710`
- `_base_build_sg_scmd_ieee()`：`mpt3sas_base.c:2851`

SGL 太长时会用 chain buffer。

### 12.4 投递到硬件

填好 request frame 后，驱动调用：

```text
ioc->put_smid_scsi_io(ioc, smid, handle)
```

底层实现可能是：

- `_base_put_smid_scsi_io()`：普通写 request descriptor。
- `_base_put_smid_mpi_ep_scsi_io()`：MPI endpoint 场景。
- `_base_put_smid_scsi_io_atomic()`：atomic descriptor 场景。
- `_base_put_smid_fast_path()`：fast path。

普通投递核心是写硬件 request descriptor post 寄存器。

位置：

- `_base_put_smid_scsi_io()`：`mpt3sas_base.c:4196`
- `_base_put_smid_fast_path()`：`mpt3sas_base.c:4218`
- `_base_put_smid_default()`：`mpt3sas_base.c:4304`

---

## 13. IO 完成和中断流程

硬件完成一个 IO 后，会写 reply descriptor，然后触发中断。

主流程：

```text
MSI-X interrupt
  -> _base_interrupt()
  -> _base_process_reply_queue()
  -> 取 reply descriptor
  -> 得到 smid
  -> _base_get_cb_idx(ioc, smid)
  -> mpt_callbacks[cb_idx]()
  -> _scsih_io_done()
  -> 填 scmd->result
  -> scsi_done(scmd)
```

关键位置：

- `_base_interrupt()`：`mpt3sas_base.c:1897`
- `_base_process_reply_queue()`：`mpt3sas_base.c:1692`
- `_base_get_cb_idx()`：`mpt3sas_base.c:1556`
- `_scsih_io_done()`：`mpt3sas_scsih.c:5689`
- `scsi_done(scmd)`：`mpt3sas_scsih.c:5917`

### 13.1 reply descriptor

reply descriptor 有几种类型：

- SCSI IO success reply。
- Address reply。
- Target assist success。
- PCIe encapsulated success。
- unused。

如果是普通成功路径，可能不需要完整 reply frame，只靠 descriptor 就能知道成功。

如果有错误、sense、loginfo 等，就需要通过 reply address 找完整 reply。

### 13.2 `_scsih_io_done()` 重点看什么

重点看这几个动作：

1. 根据 `smid` 找回 `scsi_cmnd`。
2. 读取 `Mpi2SCSIIOReply_t`。
3. 解析 `IOCStatus`、`SCSIState`、`SCSIStatus`、`TransferCount`。
4. 如有 sense data，复制到 `scmd->sense_buffer`。
5. 设置 `scmd->result`。
6. 调用 `scsi_done(scmd)`。

常见状态映射：

```text
MPI2_IOCSTATUS_SUCCESS
  -> DID_OK

MPI2_IOCSTATUS_SCSI_DEVICE_NOT_THERE
  -> DID_NO_CONNECT

MPI2_IOCSTATUS_SCSI_IOC_TERMINATED
  -> DID_RESET / DID_TRANSPORT_DISRUPTED / DID_NO_CONNECT

MPI2_IOCSTATUS_BUSY
  -> SAM_STAT_BUSY

CHECK CONDITION
  -> sense_buffer 里有详细原因
```

---

## 14. 设备下线流程

设备拔出、链路断开、expander 不响应时，固件会上报 topology/device status event。

常见路线：

```text
MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> _scsih_sas_topology_change_event()
  -> reason code = TARG_NOT_RESPONDING / DELAY_NOT_RESPONDING
  -> _scsih_device_remove_by_handle()
  -> _scsih_remove_device()
  -> mpt3sas_transport_port_remove()
  -> scsi_remove_target()
  -> 清理 _sas_device
```

关键函数：

- `_scsih_device_remove_by_handle()`：`mpt3sas_scsih.c:958`
- `mpt3sas_device_remove_by_sas_address()`：`mpt3sas_scsih.c:989`
- `_scsih_remove_device()`：`mpt3sas_scsih.c:7434`
- `mpt3sas_transport_port_remove()`：`mpt3sas_transport.c:886`

设备下线比上线更容易出 bug，因为要处理：

- 还有 IO 未完成。
- SCSI 中层可能正在扫描。
- 用户态还打开着磁盘。
- 设备可能很快又插回。
- expander 级联下可能一次影响很多盘。
- remove 和 reset 并发。

所以你在读 remove 代码时，重点看这些标志：

- `ioc->remove_host`
- `ioc->shost_recovery`
- `ioc->pci_error_recovery`
- `ioc->device_remove_in_progress`
- `sas_device->starget`
- `sas_device->rphy`
- `sas_device->pend_sas_rphy_add`

---

## 15. SCSI 错误恢复流程

SCSI 中层在命令超时后，会按阶梯调用底层驱动的 EH 回调。

mpt3sas 注册的回调在 `scsi_host_template` 里：

```text
eh_abort_handler        -> scsih_abort()
eh_device_reset_handler -> scsih_dev_reset()
eh_target_reset_handler -> scsih_target_reset()
eh_host_reset_handler   -> scsih_host_reset()
```

位置：

- `scsih_abort()`：`mpt3sas_scsih.c:3284`
- `scsih_dev_reset()`：`mpt3sas_scsih.c:3358`
- `scsih_target_reset()`：`mpt3sas_scsih.c:3439`
- `scsih_host_reset()`：`mpt3sas_scsih.c:3518`

### 15.1 错误恢复阶梯

```text
单条命令超时
  -> abort command
  -> device reset
  -> target reset
  -> host reset
```

### 15.2 mpt3sas 里 EH 最核心的问题

EH 本质上是在问：

```text
这条卡住的命令还能不能救？
这个目标设备还能不能救？
这个控制器是不是需要整体重置？
```

mpt3sas 通常会发 MPI task management 请求给固件：

- abort task。
- logical unit reset。
- target reset。
- protocol level reset。

如果控制器本身不正常，就会走：

```text
mpt3sas_base_hard_reset_handler()
```

位置：`mpt3sas_base.c:8941`

### 15.3 host reset 的危险性

host reset 会影响整张 HBA 下的所有设备。

读 host reset 时，重点关注：

- 是否先阻塞 IO。
- 是否清理 outstanding command。
- 是否 mask interrupt。
- 是否重新初始化 IOC。
- 是否重新扫描设备。
- reset 前后 callback 如何处理。

---

## 16. 固件事件和 workqueue

固件事件处理是 mpt3sas 的另一条主线。

对象：

```c
struct fw_event_work
```

位置：`mpt3sas_scsih.c:213`

它包含：

- event 类型。
- event data。
- ioc。
- work_struct。
- list 节点。
- refcount。

流程：

```text
中断上下文
  -> mpt3sas_scsih_event_callback()
  -> alloc_fw_event_work()
  -> _scsih_fw_event_add()
  -> queue_work()

进程上下文
  -> _firmware_event_work()
  -> _mpt3sas_fw_work()
  -> switch(event)
```

读这条线时要注意：

- event list 的锁是 `ioc->fw_event_lock`。
- remove/shutdown/reset 时要 cleanup queue。
- 有些事件可能被合并或 ignore。
- discovery 和 scan_start/scan_finished 有同步关系。

---

## 17. Config Page 学习方法

`mpt3sas_config.c` 不适合从头到尾硬读。建议按用途查。

### 17.1 常见 config page

| 页面 | 大概用途 |
| --- | --- |
| Manufacturing Page | 厂商、板卡、OEM、NVRAM 信息 |
| BIOS Page | BIOS/启动相关配置 |
| IOC Page | 控制器全局配置 |
| IO Unit Page | IO unit、phy、delay、链路相关 |
| SAS Device Page | SAS/SATA 设备信息 |
| SAS Expander Page | expander 信息 |
| SAS Phy Page | phy 链路信息 |
| Enclosure Page | 背板/槽位信息 |
| RAID Volume Page | IR RAID 逻辑卷 |
| RAID Physical Disk Page | RAID 物理盘 |
| PCIe Device Page | Tri-Mode/NVMe 设备 |

### 17.2 一次 config request 的套路

伪代码：

```text
准备 Mpi2ConfigRequest_t
设置 Action = PAGE_HEADER
设置 PageType / ExtPageType / PageNumber / PageAddress
发送请求
根据 Header 算 size
分配 DMA buffer
设置 Action = PAGE_READ_CURRENT
再次发送请求
拷贝结果
释放 DMA buffer
```

关键函数：

```text
_config_request()
```

位置：`mpt3sas_config.c:296`

### 17.3 新手优先读哪些 page

第一阶段只读：

- `mpt3sas_config_get_sas_device_pg0()`
- `mpt3sas_config_get_expander_pg0()`
- `mpt3sas_config_get_enclosure_pg0()`
- `mpt3sas_config_get_phy_pg0()`

因为它们和磁盘上线、拓扑、槽位最相关。

第二阶段再读：

- `mpt3sas_config_get_ioc_pg8()`
- `mpt3sas_config_get_iounit_pg1()`
- `mpt3sas_config_get_raid_volume_pg0()`
- `mpt3sas_config_get_pcie_device_pg0()`

---

## 18. 关键数据结构索引

### 18.1 `struct MPT3SAS_ADAPTER`

位置：`mpt3sas_base.h:1330`

这是全驱动最重要的结构体。

建议分组看字段：

```text
身份信息:
  id / name / driver_name / pdev / shost

寄存器和 PCI:
  chip / bars / mask_interrupts / reply_post_host_index

队列和 DMA:
  request / reply / reply_free / reply_post / sense / chain

callback:
  scsi_io_cb_idx / tm_cb_idx / base_cb_idx / config_cb_idx / ctl_cb_idx

设备链表:
  sas_device_list / pcie_device_list / raid_device_list / sas_expander_list

状态标志:
  remove_host / shost_recovery / pci_error_recovery / fw_events_cleanup

参数和能力:
  hba_mpi_version_belonged / facts / bios_pg2 / iounit_pg1

工作队列:
  firmware_event_thread / fw_event_list / fault_reset_work
```

新手读 `MPT3SAS_ADAPTER` 不要一次读完。每读一条流程，就回来补一组字段。

### 18.2 `struct MPT3SAS_TARGET`

位置：`mpt3sas_base.h:439`

它挂在 `scsi_target` 私有数据上，用来记录 target 级信息。

关注：

- SAS address。
- handle。
- flags。
- deleted。
- fast path。

### 18.3 `struct MPT3SAS_DEVICE`

位置：`mpt3sas_base.h:477`

它挂在 `scsi_device` 私有数据上，用来记录 LUN 级信息。

关注：

- configured_lun。
- block/unblock。
- queue depth。
- device handle。

### 18.4 `struct _sas_device`

位置：`mpt3sas_base.h:556`

驱动内部 SAS/SATA 物理设备对象。

这是设备发现和上下线流程的核心对象。

### 18.5 `struct _pcie_device`

位置：`mpt3sas_base.h:625`

Tri-Mode/NVMe 设备对象。SAS 驱动里出现 PCIe/NVMe 分支时，不要惊讶，因为新一代控制器可能同时管理 SAS/SATA/NVMe。

### 18.6 `struct _raid_device`

位置：`mpt3sas_base.h:713`

IR RAID 逻辑卷对象。

### 18.7 `struct _sas_node`

位置：`mpt3sas_base.h:809`

代表 HBA 或 expander 节点，包含多个 phy。

### 18.8 `struct request_tracker`

位置：`mpt3sas_base.h:896`

它把 `smid`、`scsi_cmnd`、callback index 等关联起来。

读 IO 完成流程时一定会遇到它。

### 18.9 `struct adapter_reply_queue`

位置：`mpt3sas_base.h:949`

它代表一个 reply queue，和 MSI-X vector 关系密切。

读中断时要看它。

### 18.10 `struct fw_event_work`

位置：`mpt3sas_scsih.c:213`

固件事件 workqueue 的载体。

读热插拔和拓扑变化时要看它。

---

## 19. 模块参数

### 19.1 `mpt3sas_base.c` 里的参数

位置从 `mpt3sas_base.c:76` 开始。

常见参数：

- `max_queue_depth`：控制器最大队列深度。
- `max_sgl_entries`：最大 SGL entry 数。
- `msix_disable`：禁用 MSI-X。
- `smp_affinity_enable`：中断亲和性。
- `max_msix_vectors`：最大 MSI-X vector 数。
- `irqpoll_weight`：irq poll 权重。
- `mpt3sas_fwfault_debug`：固件 fault debug。
- `perf_mode`：Aero/Sea 代际性能模式。
- `poll_queues`：io_uring poll queue 数。

### 19.2 `mpt3sas_scsih.c` 里的参数

位置从 `mpt3sas_scsih.c:110` 开始。

常见参数：

- `logging_level`：日志级别。
- `max_sectors`：单请求最大扇区。
- `missing_delay`：设备 missing delay。
- `max_lun`：最大 LUN。
- `hbas_to_enumerate`：枚举哪些 HBA 代际。
- `diag_buffer_enable`：诊断 buffer。
- `disable_discovery`：禁用发现。
- `prot_mask`：保护信息能力。
- `enable_sdev_max_qd`：是否启用设备最大队列深度。
- `multipath_on_hba`：HBA 上 multipath。
- `host_tagset_enable`：host tagset。

查看当前系统模块参数：

```bash
modinfo mpt3sas
ls /sys/module/mpt3sas/parameters/
cat /sys/module/mpt3sas/parameters/logging_level
```

---

## 20. 日志和调试命令

### 20.1 基础设备观察

```bash
lspci -nn | grep -i -E "sas|lsi|broadcom|avago"
lspci -vvv -s <bus:dev.func>
lsmod | grep mpt3sas
modinfo mpt3sas
dmesg -T | grep -i mpt3sas
```

### 20.2 SCSI 设备

```bash
lsscsi
lsscsi -g
lsscsi -t
lsblk -o NAME,HCTL,SIZE,TYPE,TRAN,ROTA,SCHED,MODEL
cat /proc/scsi/scsi
```

### 20.3 SAS transport

```bash
ls /sys/class/sas_host/
ls /sys/class/sas_phy/
ls /sys/class/sas_port/
ls /sys/class/sas_device/
ls /sys/class/sas_expander/
```

查看某个 SAS 地址、phy、linkrate：

```bash
find /sys/class/sas_device -maxdepth 2 -type f -name sas_address -print -exec cat {} \;
find /sys/class/sas_phy -maxdepth 2 -type f -name negotiated_linkrate -print -exec cat {} \;
```

### 20.4 SES/enclosure

```bash
lsscsi -g | grep -i encl
sg_ses --page=0x01 /dev/sgX
sg_ses --page=0x02 /dev/sgX
sg_ses --page=0x0a /dev/sgX
```

### 20.5 smartctl

```bash
smartctl -a /dev/sdX
smartctl -x /dev/sdX
```

如果是 behind RAID/HBA，需要根据控制器模式加参数，例如：

```bash
smartctl -a -d sat /dev/sdX
smartctl -a -d scsi /dev/sdX
```

### 20.6 中断

```bash
cat /proc/interrupts | grep mpt3sas
grep mpt3sas /proc/interrupts
cat /proc/irq/<irq>/smp_affinity
cat /proc/irq/<irq>/smp_affinity_list
```

### 20.7 IO 压力和性能

```bash
fio --name=seqread --filename=/dev/sdX --direct=1 --rw=read \
    --bs=1M --iodepth=32 --numjobs=1 --runtime=30 \
    --time_based --group_reporting

fio --name=randread --filename=/dev/sdX --direct=1 --rw=randread \
    --bs=4k --iodepth=32 --numjobs=4 --runtime=30 \
    --time_based --group_reporting

iostat -x 1
iotop -o
```

### 20.8 动态调试

如果内核支持 dynamic debug：

```bash
mount -t debugfs none /sys/kernel/debug
cat /sys/kernel/debug/dynamic_debug/control | grep mpt3sas
echo 'file drivers/scsi/mpt3sas/* +p' > /sys/kernel/debug/dynamic_debug/control
```

具体生产环境要谨慎打开，日志量可能很大。

---

## 21. 新手推荐阅读顺序

不要从 `mpt3sas_base.c` 第一行读到最后一行。会很痛苦。

推荐路线：

### 第一轮：只读骨架

目标：知道驱动怎么被加载、怎么匹配 PCI、怎么注册到 SCSI 中层。

读：

1. `Kconfig`
2. `Makefile`
3. `mpt3sas_base.h:70` 附近版本和宏。
4. `mpt3sas_scsih.c:12568` PCI ID 表。
5. `mpt3sas_scsih.c:12722` `pci_driver`。
6. `mpt3sas_scsih.c:12820` `_mpt3sas_init()`。
7. `mpt3sas_scsih.c:12059` `_scsih_probe()`。
8. `mpt3sas_scsih.c:11939` `mpt3sas_driver_template`。

第一轮只要能画出：

```text
module_init -> pci_register_driver -> probe -> scsi_add_host -> scsi_scan_host
```

就合格。

### 第二轮：读控制器初始化

目标：知道 HBA 如何 ready。

读：

1. `mpt3sas_base.c:8405` `mpt3sas_base_attach()`
2. `mpt3sas_base.c:8112` `mpt3sas_base_make_ioc_ready()`
3. `mpt3sas_base.c:6284` `_base_allocate_memory_pools()`
4. `mpt3sas_base.c:3152` `_base_request_irq()`
5. `mpt3sas_base.c:7529` `_base_send_ioc_init()`
6. `mpt3sas_base.c:7746` `mpt3sas_port_enable()`

第二轮能画出：

```text
map PCI resources -> allocate queues -> request IRQ -> IOC Init -> Port Enable
```

就合格。

### 第三轮：读普通 IO

目标：知道一个 read/write 怎么下去、怎么回来。

读：

1. `mpt3sas_scsih.c:5114` `scsih_qcmd()`
2. `mpt3sas_base.c:3958` `mpt3sas_base_get_smid_scsiio()`
3. `mpt3sas_base.c:2710` `_base_build_sg_scmd()`
4. `mpt3sas_base.c:4196` `_base_put_smid_scsi_io()`
5. `mpt3sas_base.c:1897` `_base_interrupt()`
6. `mpt3sas_base.c:1692` `_base_process_reply_queue()`
7. `mpt3sas_scsih.c:5689` `_scsih_io_done()`

第三轮能画出：

```text
scsi_cmnd -> MPI SCSI IO Request -> SGL -> request descriptor -> reply descriptor -> scsi_done
```

就合格。

### 第四轮：读设备发现和热插拔

目标：知道插盘、拔盘、expander 事件怎么处理。

读：

1. `mpt3sas_scsih.c:10832` `mpt3sas_scsih_event_callback()`
2. `mpt3sas_scsih.c:3551` `_scsih_fw_event_add()`
3. `mpt3sas_scsih.c:10691` `_mpt3sas_fw_work()`
4. `mpt3sas_scsih.c:7566` `_scsih_sas_topology_change_event()`
5. `mpt3sas_transport.c:679` `mpt3sas_transport_port_add()`
6. `mpt3sas_transport.c:886` `mpt3sas_transport_port_remove()`

第四轮能画出：

```text
firmware event -> workqueue -> topology event -> add/remove sas_device -> SAS transport -> SCSI scan/remove
```

就合格。

### 第五轮：读错误恢复

目标：知道 IO 超时后如何 abort/reset。

读：

1. `mpt3sas_scsih.c:3284` `scsih_abort()`
2. `mpt3sas_scsih.c:3358` `scsih_dev_reset()`
3. `mpt3sas_scsih.c:3439` `scsih_target_reset()`
4. `mpt3sas_scsih.c:3518` `scsih_host_reset()`
5. `mpt3sas_base.c:8941` `mpt3sas_base_hard_reset_handler()`

第五轮能说清楚：

```text
abort 和 reset 的区别
device reset 和 target reset 的区别
host reset 为什么影响最大
```

就合格。

---

## 22. 建议你亲手画的 7 张图

这 7 张图比背代码更重要。

1. Linux 存储栈层次图。
2. `Scsi_Host`、`scsi_target`、`scsi_device`、`sas_port`、`sas_rphy` 关系图。
3. `MPT3SAS_ADAPTER` 字段分组图。
4. probe 初始化时序图。
5. IO 下发和完成时序图。
6. firmware event 到 hotplug 的时序图。
7. SCSI EH 错误恢复阶梯图。

推荐每张图都标源码函数名。

---

## 23. 一条 IO 的完整源码路径

这里给你一条可以反复背、反复走的主线。

```text
块层/sd 驱动
  -> SCSI 中层
  -> mpt3sas_driver_template.queuecommand = scsih_qcmd
  -> scsih_qcmd()
  -> mpt3sas_base_get_smid_scsiio()
  -> mpt3sas_base_get_msg_frame()
  -> 填 Mpi2SCSIIORequest_t
  -> ioc->build_sg_scmd()
  -> ioc->put_smid_scsi_io()
  -> 写 request descriptor post 寄存器
  -> HBA 固件处理
  -> 磁盘处理
  -> HBA 写 reply descriptor
  -> MSI-X 中断
  -> _base_interrupt()
  -> _base_process_reply_queue()
  -> 根据 smid 找 cb_idx
  -> _scsih_io_done()
  -> 解析 IOCStatus/SCSIState/SCSIStatus
  -> scmd->result = ...
  -> scsi_done(scmd)
  -> SCSI 中层/块层完成请求
```

这条线是学习 mpt3sas 的主干。其他分支都可以挂到这条主干上。

---

## 24. 一块盘插入的完整源码路径

```text
物理插盘
  -> HBA 固件发现链路变化
  -> 发送 MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> _base_process_reply_queue()
  -> _base_async_event()
  -> mpt3sas_scsih_event_callback()
  -> alloc_fw_event_work()
  -> _scsih_fw_event_add()
  -> firmware_event_thread
  -> _mpt3sas_fw_work()
  -> _scsih_sas_topology_change_event()
  -> 读取 SAS Device Page 0
  -> _scsih_add_device()
  -> _scsih_sas_device_add()
  -> mpt3sas_transport_port_add()
  -> sas_port_alloc_num()
  -> sas_port_add()
  -> sas_rphy_add()
  -> SCSI 中层发现 target/lun
  -> sd 驱动注册块设备
  -> /dev/sdX 出现
```

如果你看上电日志，遇到这些关键词：

```text
sas discovery event
sas topology change
detecting: handle
START_UNIT
REPORT_LUNS
TEST_UNIT_READY
_scsih_sas_device_add
enclosure logical id
Attached scsi generic
```

就可以沿这条线回到源码。

---

## 25. 一块盘拔出的完整源码路径

```text
物理拔盘或链路断开
  -> HBA 固件发现 target not responding
  -> MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> mpt3sas_scsih_event_callback()
  -> _mpt3sas_fw_work()
  -> _scsih_sas_topology_change_event()
  -> _scsih_device_remove_by_handle()
  -> _scsih_remove_device()
  -> scsi_remove_target()
  -> mpt3sas_transport_port_remove()
  -> sas_port_delete()
  -> 清理 _sas_device
```

拔盘问题排查时重点看：

- 是否还有 outstanding IO。
- 是否走到了 `target not responding`。
- 是否调用了 `scsi_remove_target()`。
- `mpt3sas_transport_port_remove()` 有没有执行。
- `device_remove_in_progress` 是否被正确清理。
- SCSI 中层是否仍有 sdev 引用。

---

## 26. RAID / IR 路径怎么理解

mpt3sas 支持 IR，也就是 Integrated RAID。

同一个 HBA 下可能出现：

- 物理盘。
- RAID volume。
- volume 下面的 physical disk component。

相关对象：

- `struct _raid_device`
- `MPT_TARGET_FLAGS_VOLUME`
- `MPT_TARGET_FLAGS_RAID_COMPONENT`

相关事件：

- `MPI2_EVENT_IR_CONFIGURATION_CHANGE_LIST`
- `MPI2_EVENT_IR_VOLUME`
- `MPI2_EVENT_IR_PHYSICAL_DISK`
- `MPI2_EVENT_IR_OPERATION_STATUS`

新手先不要一开始钻 RAID。建议先把普通 SAS disk 路线读顺，再回头看 RAID。

---

## 27. PCIe/NVMe/Tri-Mode 路径怎么理解

新版本 mpt3sas 不只处理 SAS/SATA，也处理部分 PCIe/NVMe 设备。

这和 Broadcom Tri-Mode 控制器有关。

源码证据：

- `struct _pcie_device`：`mpt3sas_base.h:625`
- `MPI2_EVENT_PCIE_TOPOLOGY_CHANGE_LIST`
- `MPI2_EVENT_PCIE_DEVICE_STATUS_CHANGE`
- `mpt3sas_config_get_pcie_device_pg0()`
- `mpt3sas_base_put_smid_nvme_encap()`

新手读到 `pcie_device`、`NVMe`、`MPI26` 时不要惊讶。它们不是跑题，而是新硬件支持范围扩大了。

建议顺序：

1. 先读 SAS/SATA 普通路径。
2. 再读 RAID。
3. 最后读 PCIe/NVMe。

---

## 28. 常见状态字段怎么读

### 28.1 IOCStatus

定义在 `mpi/mpi2.h`，常见值：

- `MPI2_IOCSTATUS_SUCCESS`
- `MPI2_IOCSTATUS_BUSY`
- `MPI2_IOCSTATUS_SCSI_DEVICE_NOT_THERE`
- `MPI2_IOCSTATUS_SCSI_DATA_UNDERRUN`
- `MPI2_IOCSTATUS_SCSI_IOC_TERMINATED`
- `MPI2_IOCSTATUS_SCSI_TASK_TERMINATED`
- `MPI2_IOCSTATUS_SCSI_PROTOCOL_ERROR`

驱动一般会先：

```c
ioc_status = le16_to_cpu(mpi_reply->IOCStatus) & MPI2_IOCSTATUS_MASK;
```

因为高位可能带 `MPI2_IOCSTATUS_FLAG_LOG_INFO_AVAILABLE`。

### 28.2 SCSIStatus

这是目标设备返回的 SCSI status，例如：

- `SAM_STAT_GOOD`
- `SAM_STAT_CHECK_CONDITION`
- `SAM_STAT_BUSY`

### 28.3 SCSIState

这是固件告诉驱动的 SCSI IO 状态位，例如：

- autosense valid。
- autosense failed。
- no scsi status。
- terminated。

### 28.4 sense data

如果 SCSI status 是 `CHECK CONDITION`，要看 sense。

常见三元组：

```text
sense_key / asc / ascq
```

例如：

```text
UNIT_ATTENTION / 0x29 / 0x01
NOT_READY / 0x04 / 0x01
MEDIUM_ERROR / ... / ...
HARDWARE_ERROR / ... / ...
```

mpt3sas 里会把 sense data 从 sense buffer 复制到 `scmd->sense_buffer`。

关键函数：

- `_scsih_normalize_sense()`：`mpt3sas_scsih.c:5283`
- `_scsih_io_done()`：`mpt3sas_scsih.c:5689`

---

## 29. 如何从 dmesg 反推源码

看到日志时，按这几个关键词搜源码。

### 29.1 `sas discovery event`

可能在：

```text
_scsih_sas_discovery_event()
```

用：

```bash
rg -n "sas discovery event|_scsih_sas_discovery_event" 0.Code_hby/drivers/mpt3sas
```

### 29.2 `sas topology change`

可能在：

```text
_scsih_sas_topology_change_event_debug()
_scsih_sas_topology_change_event()
```

用：

```bash
rg -n "sas topology change|_scsih_sas_topology_change_event" 0.Code_hby/drivers/mpt3sas
```

### 29.3 `ioc_status`

可能在 IO done 或内部命令完成里。

用：

```bash
rg -n "ioc_status|IOCStatus|SCSIStatus|SCSIState" 0.Code_hby/drivers/mpt3sas/mpt3sas_scsih.c
```

### 29.4 `host reset`

用：

```bash
rg -n "host reset|scsih_host_reset|hard_reset" 0.Code_hby/drivers/mpt3sas
```

### 29.5 `device not ready`

用：

```bash
rg -n "device not ready|START_UNIT|TEST_UNIT_READY|REPORT_LUNS" 0.Code_hby/drivers/mpt3sas
```

---

## 30. 学习计划：4 周入门版

### 第 1 周：基础概念和源码地图

目标：

- 搞清楚 SCSI/SAS/PCIe/DMA/中断基础。
- 能说出每个源码文件负责什么。

任务：

1. 读本文件第 1 到 5 章。
2. 读 `Kconfig`、`Makefile`。
3. 读 `mpt3sas_base.h` 的版本、宏、核心结构体开头。
4. 用 `rg` 找这些符号：
   - `_mpt3sas_init`
   - `_scsih_probe`
   - `scsih_qcmd`
   - `_scsih_io_done`
   - `_base_interrupt`
   - `_mpt3sas_fw_work`
5. 画 Linux 存储栈层次图。

验收：

你能用自己的话解释：

```text
为什么 mpt3sas 是 SCSI lower-level driver？
为什么它同时有 SCSI host template 和 SAS transport template？
```

### 第 2 周：probe 和初始化

目标：

- 读懂驱动加载和控制器初始化。

任务：

1. 读 `_mpt3sas_init()`。
2. 读 `mpt3sas_pci_table`。
3. 读 `_scsih_probe()`。
4. 读 `mpt3sas_base_attach()`。
5. 读 `_base_send_ioc_init()`。
6. 画 probe 时序图。

验收：

你能说清楚：

```text
probe 里为什么先分配 Scsi_Host？
mpt3sas_base_attach 里为什么要先分配 DMA 队列再发 IOC Init？
```

### 第 3 周：普通 IO

目标：

- 读懂读写请求怎么下发和完成。

任务：

1. 读 `scsih_qcmd()`。
2. 读 `_base_build_sg_scmd()`。
3. 读 `_base_put_smid_scsi_io()`。
4. 读 `_base_interrupt()`。
5. 读 `_base_process_reply_queue()`。
6. 读 `_scsih_io_done()`。
7. 画 IO 下发和完成图。

验收：

你能说清楚：

```text
scsi_cmnd 和 Mpi2SCSIIORequest_t 是什么关系？
smid 怎么把下发和完成关联起来？
为什么成功 IO 可以只靠 reply descriptor？
```

### 第 4 周：设备发现和错误恢复

目标：

- 读懂插拔盘和 IO 超时。

任务：

1. 读 `mpt3sas_scsih_event_callback()`。
2. 读 `_mpt3sas_fw_work()`。
3. 读 `_scsih_sas_topology_change_event()`。
4. 读 `mpt3sas_transport_port_add()`。
5. 读 `mpt3sas_transport_port_remove()`。
6. 读 `scsih_abort()`、`scsih_dev_reset()`、`scsih_target_reset()`、`scsih_host_reset()`。

验收：

你能说清楚：

```text
插盘时固件事件如何变成 /dev/sdX？
拔盘时 mpt3sas 如何通知 SCSI/SAS transport？
SCSI EH 为什么是逐级升级？
```

---

## 31. 学习计划：8 周加强版

如果你想学扎实，按 8 周来。

| 周 | 主题 | 结果 |
| --- | --- | --- |
| 第 1 周 | Linux 存储栈、SCSI/SAS 基础 | 能画存储栈 |
| 第 2 周 | Kconfig/Makefile/module/pci_driver | 能讲驱动加载 |
| 第 3 周 | probe/base_attach/IOC Init | 能讲 HBA 初始化 |
| 第 4 周 | IO 下发、SGL、SMID | 能讲 queuecommand |
| 第 5 周 | 中断、reply queue、io_done | 能讲完成路径 |
| 第 6 周 | SAS discovery、topology event | 能讲插拔盘 |
| 第 7 周 | SCSI EH、reset、fault recovery | 能讲错误恢复 |
| 第 8 周 | config page、ioctl、debugfs、问题单 | 能定位实际问题 |

---

## 32. 推荐 `rg` 命令清单

### 32.1 找入口

```bash
rg -n "module_init|module_exit|pci_driver|pci_device_id" 0.Code_hby/drivers/mpt3sas
```

### 32.2 找 SCSI 模板

```bash
rg -n "scsi_host_template|queuecommand|eh_.*handler|scan_start|scan_finished" 0.Code_hby/drivers/mpt3sas
```

### 32.3 找 IO 主线

```bash
rg -n "scsih_qcmd|_scsih_io_done|mpt3sas_base_get_smid|put_smid|build_sg" 0.Code_hby/drivers/mpt3sas
```

### 32.4 找事件主线

```bash
rg -n "fw_event|mpt3sas_scsih_event_callback|_mpt3sas_fw_work|TOPOLOGY_CHANGE" 0.Code_hby/drivers/mpt3sas
```

### 32.5 找设备对象

```bash
rg -n "struct _sas_device|struct _pcie_device|struct _raid_device|struct MPT3SAS_ADAPTER" 0.Code_hby/drivers/mpt3sas
```

### 32.6 找 SAS3.5 支持

```bash
rg -n "SAS35|SAS3.5|SAS3508|SAS3516|SAS3408|SAS3416|MPI26" 0.Code_hby/drivers/mpt3sas
```

---

## 33. 新手常见误区

### 误区 1：从 `mpt3sas_base.c` 第一行硬读

不要这样。这个文件太大，而且很多内容要有上下文才看得懂。

正确做法：

```text
先从 _mpt3sas_init / _scsih_probe / scsih_qcmd / _scsih_io_done 几个主流程切入。
```

### 误区 2：把 `handle` 当成 SAS address

`handle` 是固件内部编号，`sas_address` 是设备地址。排查热插拔问题时一定要分清。

### 误区 3：看到 NVMe 就以为跑题

mpt3sas 支持一些 Tri-Mode 控制器，所以会有 PCIe/NVMe 分支。

### 误区 4：以为 SCSI 中层会替底层驱动处理一切

SCSI 中层负责框架和错误恢复调度，但真正 abort/reset、投递请求、解析固件状态，都要底层驱动完成。

### 误区 5：只看成功路径

存储驱动最难的是异常路径：

- IO timeout。
- 设备拔出。
- 固件 fault。
- reset 并发。
- scan 和 remove 并发。
- 中断丢失。
- DMA 映射失败。

读源码时一定要把失败路径也看一遍。

---

## 34. 排查问题时的通用方法

### 34.1 先看第一现场

先找 dmesg 里最早的异常，不要被后面的雪崩日志带偏。

```bash
dmesg -T | less
dmesg -T | grep -i -E "mpt3sas|scsi|sas|reset|fault|timeout|abort|not responding"
```

### 34.2 再判断问题类型

按问题分流：

```text
盘不上线:
  discovery / topology / config page / ready check / transport add

IO 慢:
  queue depth / MSI-X / SGL / device busy / link rate / error retry

IO 超时:
  qcmd 下发 / reply 中断 / firmware fault / EH reset

拔盘异常:
  topology remove / scsi_remove_target / outstanding IO / device_remove_in_progress

系统重启或 panic:
  call trace / 空指针 / use-after-free / reset 并发 / workqueue flush
```

### 34.3 用函数名回搜

如果 call trace 里有：

```text
scsih_shutdown
mpt3sas_base_clear_st
mpt3sas_scsih_flush_running_cmds
mpt3sas_base_hard_reset_handler
```

直接：

```bash
rg -n "函数名" 0.Code_hby/drivers/mpt3sas
```

### 34.4 用地址定位源码

如果有 `function+0x偏移/0x长度`，在有 vmlinux 和 debuginfo 的环境下：

```bash
faddr2line vmlinux function+0x偏移
```

或者：

```bash
addr2line -e vmlinux <地址>
```

---

## 35. 可以练手的源码问题

### 练习 1：驱动加载路线

问题：

```text
从 module_init 到 pci_register_driver，中间注册了哪些 callback？
```

提示：

```bash
rg -n "register_callback_handler|module_init|pci_register_driver" 0.Code_hby/drivers/mpt3sas
```

### 练习 2：一张卡 probe 后 ioc 怎么建立

问题：

```text
_scsih_probe() 里 ioc 的哪些字段被初始化？
```

提示：

```bash
rg -n "ioc->" 0.Code_hby/drivers/mpt3sas/mpt3sas_scsih.c
```

只看 `_scsih_probe()` 函数范围。

### 练习 3：普通 READ 命令怎么下发

问题：

```text
scsih_qcmd() 里哪些代码把 scsi_cmnd 转成 Mpi2SCSIIORequest_t？
```

重点找：

- `mpi_request->Function`
- `mpi_request->DevHandle`
- `mpi_request->CDB`
- `mpi_request->DataLength`
- `SenseBufferLowAddress`

### 练习 4：一次完成中断如何找到 scsi_cmnd

问题：

```text
reply descriptor 里只有 smid，驱动如何找回原来的 scsi_cmnd？
```

提示：

- `request_tracker`
- `mpt3sas_base_get_scmd()`
- `_base_get_cb_idx()`
- `_scsih_io_done()`

### 练习 5：插盘事件如何上报到 SCSI 中层

问题：

```text
从 MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST 到 scsi_device 出现，中间经过哪些函数？
```

### 练习 6：拔盘事件如何清理 transport 对象

问题：

```text
mpt3sas_transport_port_remove() 里删除了哪些 SAS transport 对象？
```

### 练习 7：host reset 会清理哪些资源

问题：

```text
mpt3sas_base_hard_reset_handler() reset 前后分别调用了哪些模块的 pre/reset done handler？
```

---

## 36. 面试/工作中常问的问题

### 36.1 mpt3sas 是块设备驱动吗？

严格说不是。它是 SCSI lower-level driver。

块设备 `/dev/sdX` 通常由 `sd` 驱动注册，mpt3sas 提供底层传输能力。

### 36.2 `queuecommand` 是同步还是异步？

异步。

`queuecommand` 只是把命令投给硬件，然后返回。真正完成时由中断路径调用 `scsi_done()`。

### 36.3 为什么需要 sense buffer？

SCSI 设备遇到 CHECK CONDITION 时，需要返回详细错误。sense buffer 就是用来保存这些错误详情的 DMA buffer。

### 36.4 为什么需要 SMID？

硬件完成时不会直接给你 `scsi_cmnd *`，它只会返回某种请求编号。SMID 就是驱动和固件之间关联请求的编号。

### 36.5 为什么设备发现要通过 workqueue？

固件事件通常在中断路径进入，不能睡眠。设备发现需要读 config page、分配内存、调用中层接口，必须放到进程上下文。

### 36.6 为什么 host reset 风险大？

因为它重置整张 HBA，影响该控制器下所有设备，可能导致大量 IO 失败、设备重新扫描、路径变化。

### 36.7 SAS expander 是什么？

可以把它理解成 SAS 拓扑里的扩展交换设备。一张 HBA 通过 expander 可以接很多盘。

### 36.8 H:C:T:L 怎么理解？

```text
Host    第几个 SCSI host，通常对应 HBA
Channel 通道
Target  目标设备
LUN     逻辑单元
```

例子：

```text
7:0:15:0
```

含义：

```text
host 7，channel 0，target 15，lun 0
```

---

## 37. 建议保留的个人笔记模板

以后每读一个函数，可以按这个模板记。

```text
函数名：
文件位置：
所属流程：probe / IO / completion / event / reset / remove
调用者：
被调用者：
输入：
输出：
关键锁：
关键状态位：
失败路径：
对应日志：
我自己的理解：
疑问：
```

举例：

```text
函数名：scsih_qcmd
文件位置：mpt3sas_scsih.c:5114
所属流程：IO 下发
调用者：SCSI 中层 queuecommand
被调用者：mpt3sas_base_get_smid_scsiio、build_sg_scmd、put_smid_scsi_io
输入：struct scsi_cmnd
输出：投递 MPI SCSI IO Request
关键状态位：remove_host、shost_recovery、device deleted/blocked
失败路径：无 smid、设备不存在、控制器 recovery
对应日志：ioc_status、DID_NO_CONNECT、DID_RESET
理解：把 SCSI 中层命令翻译成固件请求
```

---

## 38. 当前源码版本信息

从 `mpt3sas_base.h` 可见：

```text
MPT3SAS_DRIVER_NAME    "mpt3sas"
MPT3SAS_DESCRIPTION    "LSI MPT Fusion SAS 3.0 Device Driver"
MPT3SAS_DRIVER_VERSION "52.100.00.00"

MPT2SAS_DRIVER_NAME    "mpt2sas"
MPT2SAS_DRIVER_VERSION "20.102.00.00"
```

说明这份代码虽然模块名是 `mpt3sas`，但仍兼容 `mpt2sas` 别名和 SAS2 设备。

---

## 39. 你读源码时的最小闭环

每次读源码，都尽量闭环到这四个问题：

```text
1. 这个函数属于哪条流程？
   probe / IO / completion / event / reset / remove

2. 它处理哪个对象？
   ioc / scsi_cmnd / sas_device / pcie_device / raid_device / fw_event_work

3. 它和固件交互了吗？
   如果交互，发的是哪个 MPI function？

4. 它完成后谁会继续接手？
   SCSI 中层 / SAS transport / callback / workqueue / 固件
```

只要你坚持按这四个问题读，mpt3sas 这种大驱动就会慢慢变得可控。

---

## 40. 最后给新手的一句话

mpt3sas 很大，但它不是一团乱麻。它其实就是几条主线反复交织：

```text
PCI probe 初始化控制器
SCSI queuecommand 下发 IO
MSI-X interrupt 完成 IO
Firmware event 处理拓扑
SCSI EH 处理异常
SAS transport 暴露拓扑
Config page 查询固件状态
```

你不用一次懂所有细节。先把这几条主线画出来，再一段一段补字段、补状态、补异常路径。读存储驱动最稳的方法，就是永远沿着“请求从哪里来、发到哪里去、完成后通知谁”这条线走。
