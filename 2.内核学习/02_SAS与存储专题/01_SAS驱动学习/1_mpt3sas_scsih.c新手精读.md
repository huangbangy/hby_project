# mpt3sas_scsih.c 新手精读

本文档面向刚开始学习 Linux SAS 驱动的新手，目标是带你从源码角度一步一步读懂：

`0.Code_hby/drivers/mpt3sas/mpt3sas_scsih.c`

一句话先回答你的问题：

**是的，如果从“看懂 mpt3sas 驱动整体怎么工作”的角度，`mpt3sas_scsih.c` 基本就是最重要、最适合新手作为主线阅读的文件。**

但要补一句更准确的话：

- `mpt3sas_base.c` 更像“硬件底座”：负责寄存器、队列、中断、DMA、firmware 消息框架。
- `mpt3sas_config.c` 更像“查 firmware 配置页的工具箱”：读取 SAS device page、RAID page、IO unit page 等。
- `mpt3sas_transport.c` 更像“告诉 Linux SAS transport 层拓扑结构”的桥。
- `mpt3sas_scsih.c` 更像“总调度室”：它把 PCI 设备、SCSI 中层、SAS 拓扑、IO 下发、IO 完成、热插拔、错误恢复、驱动卸载全部串起来。

所以新手学习时，不建议一开始就从 `base.c` 钻寄存器细节。先读 `mpt3sas_scsih.c`，你会先建立全局地图，再回头读底层会轻松很多。

---

# 0. 先给你一张全局地图

`mpt3sas_scsih.c` 的核心可以拆成 7 条主线：

```text
1. 模块加载主线
   module_init
      -> _mpt3sas_init
         -> scsih_init
         -> pci_register_driver

2. PCI 设备绑定主线
   发现 Broadcom/LSI SAS HBA
      -> _scsih_probe
         -> scsi_host_alloc
         -> mpt3sas_base_attach
         -> scsi_add_host
         -> scsi_scan_host

3. SCSI 扫描主线
   scsi_scan_host
      -> scsih_scan_start
         -> mpt3sas_port_enable
      -> firmware discovery 完成
      -> scsih_scan_finished
         -> _scsih_probe_devices
         -> scsi_add_device / mpt3sas_transport_port_add

4. IO 下发主线
   文件系统/块层发来读写请求
      -> SCSI 中层生成 scsi_cmnd
      -> scsih_qcmd
         -> 填 MPI SCSI IO Request
         -> build SGL
         -> put_smid_xxx 送给 firmware

5. IO 完成主线
   firmware 完成命令
      -> 中断
      -> base 层分发 callback
      -> _scsih_io_done
         -> 解析 reply
         -> 设置 scmd->result
         -> scsi_done

6. 热插拔事件主线
   盘插入/拔出/拓扑变化
      -> mpt3sas_scsih_event_callback
         -> 分配 fw_event_work
         -> 放入 workqueue
      -> _mpt3sas_fw_work
         -> _scsih_sas_topology_change_event
         -> _scsih_add_device / _scsih_device_remove_by_handle

7. 错误恢复主线
   IO 超时/设备异常
      -> scsih_abort
      -> scsih_dev_reset
      -> scsih_target_reset
      -> scsih_host_reset
      -> mpt3sas_base_hard_reset_handler
```

你读这个文件时，不要从第 1 行机械读到最后一行。新手最好的阅读顺序是：

```text
_mpt3sas_init
  -> scsih_init
  -> mpt3sas_driver
  -> _scsih_probe
  -> mpt3sas_driver_template
  -> scsih_scan_start / scsih_scan_finished
  -> scsih_target_alloc / scsih_sdev_init / scsih_sdev_configure
  -> scsih_qcmd
  -> _scsih_io_done
  -> mpt3sas_scsih_event_callback
  -> _mpt3sas_fw_work
  -> _scsih_sas_topology_change_event
  -> _scsih_add_device / _scsih_remove_device
  -> scsih_abort / scsih_dev_reset / scsih_host_reset
  -> scsih_remove / scsih_shutdown
```

---

# 1. 读这个文件前必须先认识的几个对象

## 1.1 `struct MPT3SAS_ADAPTER *ioc`

这是整份文件最重要的变量，几乎每个函数都会拿到它。

你可以把 `ioc` 理解为：

```text
一个 SAS HBA 控制器在驱动里的总对象。
```

它里面保存了：

- PCI 设备：`ioc->pdev`
- SCSI host：`ioc->shost`
- firmware 状态：`ioc->facts`
- reply/request 队列
- SAS 设备链表：`ioc->sas_device_list`
- PCIe/NVMe 设备链表：`ioc->pcie_device_list`
- RAID 设备链表：`ioc->raid_device_list`
- expander 链表：`ioc->sas_expander_list`
- workqueue：`ioc->firmware_event_thread`
- reset 状态：`ioc->shost_recovery`
- 正在卸载标志：`ioc->remove_host`
- callback index：`ioc->scsi_io_cb_idx` 等

所以你看到 `ioc` 时，脑子里要自动翻译成：

```text
当前这张 HBA 卡的一切上下文。
```

## 1.2 `struct Scsi_Host *shost`

这是 Linux SCSI 中层认识的一张“主机适配器”。

SCSI 中层不直接认识 `mpt3sas` 的私有结构，它认识的是 `Scsi_Host`。驱动通过：

```c
shost_priv(shost)
```

把 `Scsi_Host` 转回自己的 `struct MPT3SAS_ADAPTER`。

常见关系是：

```text
Scsi_Host
   |
   +-- private data
          |
          +-- struct MPT3SAS_ADAPTER ioc
```

## 1.3 `struct scsi_cmnd *scmd`

这是一次 SCSI 命令。

比如用户读磁盘：

```text
read()
  -> 文件系统
  -> block layer
  -> SCSI midlayer
  -> scsi_cmnd
  -> scsih_qcmd()
```

`scmd` 里面有：

- CDB：真正的 SCSI 命令，如 READ/WRITE/INQUIRY。
- 数据方向：读、写、无数据。
- 数据长度。
- scatter-gather list。
- 指向目标设备的 `scmd->device`。
- 完成时要设置的 `scmd->result`。

所以 `scsih_qcmd()` 的工作就是：

```text
把 Linux SCSI 命令 scmd 翻译成 HBA firmware 能理解的 MPI request。
```

## 1.4 `smid`

`smid` 是 message frame 的编号。

firmware 命令不是直接用 C 结构指针传过去的，而是从一块预先分配的 request frame 池里拿一个 frame。`smid` 就是这个 frame 的 ID。

常见过程：

```text
smid = mpt3sas_base_get_smid_scsiio(...)
mpi_request = mpt3sas_base_get_msg_frame(ioc, smid)
填 mpi_request
ioc->put_smid_xxx(ioc, smid, ...)
```

新手可以先把 `smid` 理解成：

```text
这条命令在 HBA request 队列里的座位号。
```

## 1.5 `handle`

`handle` 是 firmware 给设备分配的短 ID。

SAS 设备有 `sas_address`，那是全局地址，比较长。firmware 内部操作时常用 `handle`，比如：

```text
DevHandle = 0x0009
```

驱动大量地方用 `handle` 查设备：

- `_scsih_add_device(ioc, handle, ...)`
- `_scsih_device_remove_by_handle(ioc, handle)`
- `mpt3sas_get_sdev_by_handle(ioc, handle)`

你可以把它理解成：

```text
firmware 眼中的设备编号。
```

## 1.6 三层设备对象

这个文件里经常容易混乱，因为同一块盘会有几种“身份”。

```text
Linux SCSI 视角：
  scsi_target
  scsi_device

mpt3sas 驱动私有视角：
  struct MPT3SAS_TARGET
  struct MPT3SAS_DEVICE
  struct _sas_device
  struct _pcie_device
  struct _raid_device

SAS transport 视角：
  sas_rphy
  sas_port
  sas_phy
```

先记一个核心对应关系：

```text
_sas_device       表示驱动记录的一块 SAS/SATA 物理设备
_pcie_device      表示驱动记录的一块 PCIe/NVMe 设备
_raid_device      表示驱动记录的一个 RAID volume

MPT3SAS_TARGET    挂到 scsi_target->hostdata
MPT3SAS_DEVICE    挂到 scsi_device->hostdata
```

所以：

- `scsih_target_alloc()` 负责给 `scsi_target` 绑定 `MPT3SAS_TARGET`。
- `scsih_sdev_init()` 负责给 `scsi_device` 绑定 `MPT3SAS_DEVICE`。
- `scsih_sdev_configure()` 负责设置队列深度、能力、RAID/NVMe/SAS 特性。

---

# 2. 文件大分区

这个文件很大，读的时候先按区域切块：

| 区域                           |      大概位置 | 作用                                                    |
| ------------------------------ | ------------: | ------------------------------------------------------- |
| 全局变量和模块参数             |      80 - 360 | callback index、debug、队列深度、missing delay 等       |
| SAS/PCIe/RAID 设备链表操作     |    900 - 1550 | add/remove/find 设备对象                                |
| target/sdev 回调               |   1780 - 2760 | SCSI 中层创建设备时调用                                 |
| task management / 错误恢复     |   3180 - 3560 | abort、device reset、target reset、host reset           |
| workqueue 和设备 block/unblock |   3560 - 4300 | firmware event 队列、设备阻塞                           |
| IO 允许性检查                  |     4280 附近 | `_scsih_allow_scmd_to_device`                         |
| IO 下发                        |     5110 附近 | `scsih_qcmd`                                          |
| IO 完成                        |     5690 附近 | `_scsih_io_done`                                      |
| SAS 热插拔/拓扑事件            |   7280 - 7800 | `_scsih_add_device`、topology change                  |
| PCIe/NVMe 事件                 |   7900 - 8500 | PCIe device add/remove                                  |
| RAID 事件                      |   8900 - 9500 | RAID volume/PD 变化                                     |
| reset 后扫描/清理              | 10000 - 10600 | remove unresponding / scan after reset                  |
| firmware event 总分发          | 10690 - 10920 | `_mpt3sas_fw_work`、event callback                    |
| 卸载/关机                      | 11230 - 11380 | `scsih_remove`、`scsih_shutdown`                    |
| 初始扫描和 scan callbacks      | 11380 - 11860 | `_scsih_probe_devices`、`scsih_scan_start/finished` |
| SCSI host template             | 11900 - 11980 | 告诉 SCSI 中层有哪些回调                                |
| PCI probe/remove driver        | 12050 - 12730 | `_scsih_probe`、`pci_driver`                        |
| module init/exit               | 12820 - 12890 | 模块加载/卸载入口                                       |

---

# 3. 第一主线：模块加载入口

## 3.1 `module_init(_mpt3sas_init)`

位置：文件末尾，约 12890 行。

模块加载时，内核从这里进来。

你可以把入口想成：

```text
insmod/modprobe mpt3sas
   -> _mpt3sas_init()
```

## 3.2 `_mpt3sas_init()`

位置：约 12820 行。

这是驱动的真正加载入口。

它主要做几件事：

1. 注册 SAS transport template。
2. 注册 RAID template。
3. 调用 `scsih_init()` 注册各种 callback。
4. 调用 `mpt3sas_ctl_init()` 初始化控制接口。
5. 调用 `pci_register_driver(&mpt3sas_driver)` 把自己注册成 PCI 驱动。

用新手语言说：

```text
_mpt3sas_init()
  先告诉 Linux：我支持 SAS transport、RAID class。
  再告诉 mpt3sas base 层：这些类型的 reply 要回调给谁。
  最后告诉 PCI 子系统：以后发现匹配的 SAS HBA，就调用我的 probe。
```

这里最关键的是：

```text
pci_register_driver(&mpt3sas_driver)
```

因为它会触发后面的 `_scsih_probe()`。

## 3.3 `scsih_init()`

位置：约 12740 行。

`scsih_init()` 做的事非常关键：向 base 层注册 callback。

这个驱动里很多操作都是异步的：

- IO 完成了，要有人处理。
- task management 完成了，要有人处理。
- event 到了，要有人处理。
- config command 完成了，要有人处理。

所以它注册类似这些东西：

```text
scsi_io_cb_idx      -> _scsih_io_done
tm_cb_idx           -> task management done
scsih_cb_idx        -> internal scsih command done
```

新手要特别注意：

```text
callback index 是 mpt3sas 内部把 reply 分发给不同模块的编号。
```

`scsih_qcmd()` 下发普通 IO 时，会把 callback index 填成 `ioc->scsi_io_cb_idx`。等 firmware 完成 IO，base 层通过这个 index 知道应该调用 `_scsih_io_done()`。

这就是为什么 `scsih_init()` 和 `scsih_qcmd()` 是连着看的。

## 3.4 `mpt3sas_driver`

位置：约 12722 行。

这是一个 `struct pci_driver`。

它告诉 PCI 子系统：

```text
我支持哪些 PCI ID？
发现设备时调用哪个 probe？
移除设备时调用哪个 remove？
系统关机时调用哪个 shutdown？
PCI error 时调用哪些 err_handler？
```

你可以按这个方式理解：

```text
Linux PCI 子系统
  |
  +-- mpt3sas_driver
        |
        +-- .probe    = _scsih_probe
        +-- .remove   = scsih_remove
        +-- .shutdown = scsih_shutdown
```

---

# 4. 第二主线：PCI probe，驱动真正接管 HBA

## 4.1 `_scsih_probe()`

位置：约 12059 行。

这是全文件最重要的函数之一。

什么时候调用？

```text
PCI 子系统发现一张能被 mpt3sas 支持的 SAS HBA 时调用。
```

它的目标是：

```text
把一张 PCI SAS HBA 初始化成 Linux SCSI host。
```

它的大流程可以写成：

```text
_scsih_probe(pdev, id)
  1. 判断这张 HBA 属于 MPI2/MPI25/MPI26 哪个版本
  2. 选择 mpt2sas_driver_template 或 mpt3sas_driver_template
  3. scsi_host_alloc() 分配 Scsi_Host + ioc 私有区
  4. 初始化 ioc 里的锁、链表、状态位、callback index
  5. 设置 shost 的能力参数
  6. 创建 firmware event workqueue
  7. 调用 mpt3sas_base_attach(ioc)
  8. 调用 scsi_add_host()
  9. 调用 scsi_scan_host()
 10. 创建 debugfs
```

这几个点非常重要。

### 4.1.1 选择 driver template

文件里有两个 SCSI host template：

- `mpt2sas_driver_template`
- `mpt3sas_driver_template`

两者核心回调很像，都有：

```text
.queuecommand      = scsih_qcmd
.target_alloc      = scsih_target_alloc
.sdev_init         = scsih_sdev_init
.sdev_configure    = scsih_sdev_configure
.target_destroy    = scsih_target_destroy
.sdev_destroy      = scsih_sdev_destroy
.scan_start        = scsih_scan_start
.scan_finished     = scsih_scan_finished
.eh_abort_handler  = scsih_abort
.eh_device_reset_handler = scsih_dev_reset
.eh_target_reset_handler = scsih_target_reset
.eh_host_reset_handler   = scsih_host_reset
```

这张表本质上是：

```text
mpt3sas 驱动递给 SCSI 中层的一张函数名片。
```

SCSI 中层以后有事就按这张名片来调用 mpt3sas。

### 4.1.2 `scsi_host_alloc()`

`_scsih_probe()` 会分配 `Scsi_Host`。同时它也拿到私有数据：

```text
ioc = shost_priv(shost)
```

这个 `ioc` 之后就是这张 HBA 的总对象。

### 4.1.3 初始化各种链表

你会看到大量类似：

```text
INIT_LIST_HEAD(&ioc->sas_device_list)
INIT_LIST_HEAD(&ioc->sas_device_init_list)
INIT_LIST_HEAD(&ioc->pcie_device_list)
INIT_LIST_HEAD(&ioc->raid_device_list)
INIT_LIST_HEAD(&ioc->fw_event_list)
```

新手读到这里不要害怕，先记住：

```text
驱动要自己维护当前 HBA 后面有哪些设备。
```

这些链表对应：

- `sas_device_list`：已经活跃的 SAS/SATA 设备。
- `sas_device_init_list`：驱动加载扫描阶段临时发现的 SAS/SATA 设备。
- `pcie_device_list`：已经活跃的 PCIe/NVMe 设备。
- `pcie_device_init_list`：加载阶段临时发现的 PCIe/NVMe 设备。
- `raid_device_list`：RAID volume。
- `sas_expander_list`：SAS expander。
- `fw_event_list`：等待处理的 firmware event。

### 4.1.4 `mpt3sas_base_attach(ioc)`

这一步非常关键。

`mpt3sas_scsih.c` 是上层总调度，但真正和硬件打交道的是 base 层。

`mpt3sas_base_attach(ioc)` 会做很多底层动作，比如：

- 使能 PCI 设备。
- 映射 BAR。
- 初始化 request/reply 队列。
- 申请中断。
- 读取 IOC facts。
- 准备 firmware 交互。

新手读 `mpt3sas_scsih.c` 时，看到这里可以先不深入，只要知道：

```text
base_attach 成功以后，HBA 基本可以收发 firmware 消息了。
```

### 4.1.5 `scsi_add_host()`

这一步是把 `Scsi_Host` 注册到 SCSI 中层。

```text
mpt3sas 驱动：我这里有一张 SCSI host。
Linux SCSI 中层：好，我记录下来。
```

### 4.1.6 `scsi_scan_host()`

这一步会触发扫描设备。

因为 template 里有：

```text
.scan_start    = scsih_scan_start
.scan_finished = scsih_scan_finished
```

所以 SCSI 中层扫描时会回调：

```text
scsih_scan_start()
scsih_scan_finished()
```

这就是“系统启动后为什么能看到硬盘”的关键路径。

---

# 5. 第三主线：SCSI host template 是整份文件的目录

位置：约 11901 行和 11939 行。

`mpt2sas_driver_template` 和 `mpt3sas_driver_template` 是读这个文件的“目录页”。

你甚至可以先只看这两个结构体，因为它告诉你：

```text
SCSI 中层会在什么场景调用哪些函数。
```

核心字段解释：

| 字段                         | 函数                         | 什么时候被调用             |
| ---------------------------- | ---------------------------- | -------------------------- |
| `.queuecommand`            | `scsih_qcmd`               | 正常 IO 下发               |
| `.target_alloc`            | `scsih_target_alloc`       | 创建 scsi_target 时        |
| `.sdev_init`               | `scsih_sdev_init`          | 创建 scsi_device 初期      |
| `.sdev_configure`          | `scsih_sdev_configure`     | 配置 scsi_device 队列/能力 |
| `.target_destroy`          | `scsih_target_destroy`     | 删除 target                |
| `.sdev_destroy`            | `scsih_sdev_destroy`       | 删除 scsi_device           |
| `.scan_start`              | `scsih_scan_start`         | 开始扫描设备               |
| `.scan_finished`           | `scsih_scan_finished`      | 判断扫描是否完成           |
| `.change_queue_depth`      | `scsih_change_queue_depth` | 调整队列深度               |
| `.eh_abort_handler`        | `scsih_abort`              | 单条命令超时，尝试 abort   |
| `.eh_device_reset_handler` | `scsih_dev_reset`          | 单个 LUN reset             |
| `.eh_target_reset_handler` | `scsih_target_reset`       | 整个 target reset          |
| `.eh_host_reset_handler`   | `scsih_host_reset`         | HBA 级 reset               |
| `.bios_param`              | `scsih_bios_param`         | 获取磁盘几何参数，历史兼容 |

你可以把这个 template 理解成：

```text
Linux SCSI 中层和 mpt3sas 驱动之间的合同。
```

---

# 6. 第四主线：扫描设备，/dev/sdX 是怎么出来的

## 6.1 `scsih_scan_start()`

位置：约 11743 行。

`scsih_scan_start()` 是扫描开始时的回调。

它主要做：

```text
1. 可能打开诊断 buffer。
2. 如果 disable_discovery，直接返回。
3. 设置 ioc->start_scan = 1。
4. 调用 mpt3sas_port_enable(ioc)。
```

关键是：

```text
mpt3sas_port_enable(ioc)
```

Port enable 可以理解为：

```text
告诉 firmware：开始发现 SAS 拓扑和设备。
```

新手注意：SAS 拓扑发现主要是 firmware 做，driver 负责发起、等待、读取结果、注册到 Linux。

## 6.2 `scsih_scan_finished()`

位置：约 11791 行。

这个函数会被 SCSI 中层反复调用，直到它返回 1。

为什么反复调用？

因为 discovery 不是瞬间完成的。driver 需要等 firmware port enable 完成。

核心逻辑：

```text
如果 disable_discovery：
  认为扫描结束

如果等待超过 300 秒：
  超时，结束

如果 ioc->start_scan 还是 1：
  说明 firmware discovery 还没完成
  返回 0，SCSI 中层之后再问

如果 port enable 被 reset 中断：
  做 reset 后处理

否则：
  port enable 成功
  _scsih_complete_devices_scanning(ioc)
  返回 1
```

## 6.3 `_scsih_complete_devices_scanning()`

位置：约 11769 行。

这个函数做三件事：

```text
1. 如果还在等待 discovery 完成：
      _scsih_probe_devices(ioc)

2. 启动 watchdog：
      mpt3sas_base_start_watchdog(ioc)

3. 清除加载标志：
      ioc->is_driver_loading = 0
```

这就是驱动加载阶段从“发现设备”走到“设备正式上线”的收尾动作。

## 6.4 `_scsih_probe_devices()`

位置：约 11707 行。

这个函数按设备类型把扫描期间发现的设备注册给 Linux。

它会处理：

- boot device
- RAID volume
- SAS/SATA 设备
- PCIe/NVMe 设备

伪代码：

```text
_scsih_probe_devices(ioc)
  如果 HBA 不支持 initiator：
      return

  _scsih_probe_boot_devices(ioc)

  如果有 IR RAID firmware：
      按 volume mapping 策略决定先 probe RAID 还是先 probe SAS
  否则：
      _scsih_probe_sas(ioc)
      _scsih_probe_pcie(ioc)
```

## 6.5 `_scsih_probe_sas()`

位置：约 11564 行。

它从 `ioc->sas_device_init_list` 里取设备，然后调用：

```text
mpt3sas_transport_port_add(ioc, ...)
```

这一步很重要：

```text
mpt3sas_transport_port_add()
  -> 把 SAS 设备注册到 Linux SAS transport
  -> 进一步触发 SCSI target/device 创建
```

如果注册成功，设备会从 init list 移到 active list：

```text
sas_device_make_active()
  -> list_add_tail(&ioc->sas_device_list)
```

新手可以这样理解：

```text
sas_device_init_list 是“刚发现，还没正式交给 Linux”的设备。
sas_device_list 是“已经正式上线”的设备。
```

## 6.6 `_scsih_probe_pcie()`

位置：约 11656 行。

它处理 PCIe/NVMe 设备。

SAS HBA 后面也可能挂 NVMe 设备，驱动把它们映射成 SCSI 设备给上层使用，所以这里会调用：

```text
scsi_add_device(ioc->shost, PCIE_CHANNEL, pcie_device->id, 0)
```

## 6.7 `_scsih_probe_raid()`

位置：约 11499 行。

它处理 RAID volume：

```text
scsi_add_device(ioc->shost, RAID_CHANNEL, raid_device->id, 0)
```

这里的重点是：

```text
不同设备类型用不同 channel 区分：
  普通 SAS/SATA 设备：普通 channel
  RAID volume：RAID_CHANNEL
  PCIe/NVMe：PCIE_CHANNEL
```

---

# 7. 第五主线：SCSI target/device 回调

当设备要出现在 Linux SCSI 层时，会发生一串回调：

```text
创建 scsi_target
  -> scsih_target_alloc

创建 scsi_device
  -> scsih_sdev_init
  -> scsih_sdev_configure

删除时：
  -> scsih_sdev_destroy
  -> scsih_target_destroy
```

这些函数让 Linux SCSI 对象和 mpt3sas 私有对象绑定起来。

## 7.1 `scsih_target_alloc()`

位置：约 1867 行。

什么时候调用？

```text
SCSI 中层创建一个 scsi_target 时调用。
```

它主要做：

```text
1. kzalloc 一个 MPT3SAS_TARGET。
2. 挂到 starget->hostdata。
3. 根据 channel 判断设备类型：
     RAID_CHANNEL -> 找 _raid_device
     PCIE_CHANNEL -> 找 _pcie_device
     普通 SAS/SATA -> 找 _sas_device
4. 把 handle、sas_address、flags 等信息填到 MPT3SAS_TARGET。
5. 把 _sas_device/_pcie_device/_raid_device 反向关联到 starget。
```

新手注意：

```text
starget->hostdata 是驱动把私有 target 信息挂到 Linux target 上的地方。
```

所以之后 `scsih_qcmd()` 可以通过：

```text
scmd->device->hostdata
  -> MPT3SAS_DEVICE
     -> sas_target
        -> MPT3SAS_TARGET
           -> handle
```

找到 firmware 需要的 `handle`。

## 7.2 `scsih_sdev_init()`

位置：约 2035 行。

什么时候调用？

```text
SCSI 中层创建一个 scsi_device 时调用。
```

它主要做：

```text
1. kzalloc 一个 MPT3SAS_DEVICE。
2. 记录 lun。
3. 设置 INIT 标志。
4. 挂到 sdev->hostdata。
5. 把它和 target 私有数据关联起来。
6. 如果是 RAID component，设置 no_uld_attach，避免上层把它当普通盘用。
```

这里有一个非常重要的判断：

```text
if (sas_target_priv_data->flags & MPT_TARGET_FLAGS_RAID_COMPONENT)
    sdev->no_uld_attach = 1;
```

意思是：

```text
如果这块盘是 RAID 组里的物理成员盘，不要让普通块设备驱动直接绑定它。
```

否则用户可能同时看到 RAID volume 和底层成员盘，容易破坏数据。

## 7.3 `scsih_sdev_configure()`

位置：约 2507 行。

这是设备正式配置阶段。

它会根据设备类型设置很多参数：

- 队列深度 `qdepth`
- RAID volume 能力
- Direct IO / WarpDrive
- SATA/SAS/NVMe 特性
- TLR
- 保护信息 EEDP
- 是否启用 NCQ priority

新手不需要第一次就看完所有细节。第一次阅读抓这条主线：

```text
scsih_sdev_configure()
  判断是 RAID / PCIe / SAS/SATA
  获取设备能力
  计算合适的 qdepth
  调用 mpt3sas_scsih_change_queue_depth()
```

## 7.4 `scsih_change_queue_depth()`

位置：约 1788 行。

队列深度就是：

```text
这个设备最多允许同时挂多少条未完成命令。
```

比如：

- SAS 盘通常可以更高。
- SATA 盘常被限制到 32。
- 不支持 tagged command 的设备只能 1。
- Gen3.5 IOC 或 `enable_sdev_max_qd` 会有特殊处理。

这和性能直接相关。

## 7.5 `scsih_sdev_destroy()` 和 `scsih_target_destroy()`

位置：

- `scsih_sdev_destroy()`：约 2114 行。
- `scsih_target_destroy()`：约 1957 行。

它们是创建的反过程：

```text
scsih_sdev_destroy()
  -> 释放 sdev->hostdata
  -> 清理设备和 target 的关联

scsih_target_destroy()
  -> 释放 starget->hostdata
  -> 清理 _sas_device/_pcie_device/_raid_device 上的 starget 指针
```

这部分重点不是复杂逻辑，而是引用计数和链表安全。

---

# 8. 第六主线：IO 下发 `scsih_qcmd()`

位置：约 5114 行。

这是全文件最重要的函数之一。

什么时候调用？

```text
每当 Linux SCSI 中层要向设备发一条 SCSI 命令时调用。
```

比如：

- `INQUIRY`
- `READ CAPACITY`
- `READ(10)`
- `WRITE(10)`
- `SYNCHRONIZE CACHE`
- `TEST UNIT READY`

都会走这里。

## 8.1 `scsih_qcmd()` 的一句话职责

```text
把 scsi_cmnd 翻译成 MPI SCSI IO Request，然后交给 firmware。
```

## 8.2 主流程

可以把 `scsih_qcmd()` 简化成：

```text
scsih_qcmd(scmd)
  1. 从 scmd->device->hostdata 拿 MPT3SAS_DEVICE。
  2. 从 MPT3SAS_DEVICE 拿 MPT3SAS_TARGET。
  3. 检查设备是否存在、是否 deleted、是否 blocked、是否 reset 中。
  4. 根据数据方向设置 mpi_control。
  5. 申请一个 smid。
  6. 获取 mpi_request frame。
  7. 填 request：
       Function
       DevHandle
       DataLength
       Control
       CDB
       LUN
       Sense buffer
       SGL
  8. 根据设备能力选择 fast path 或普通路径。
  9. put_smid_xxx 交给 firmware。
```

## 8.3 第一步：找到设备私有信息

`scmd` 是 SCSI 中层给你的命令，但 firmware 不认识 `scmd`。所以驱动要先找目标设备。

逻辑大概是：

```text
sas_device_priv_data = scmd->device->hostdata
sas_target_priv_data = sas_device_priv_data->sas_target
handle = sas_target_priv_data->handle
```

这里对应前面讲的：

```text
scsih_sdev_init()   给 sdev->hostdata 挂 MPT3SAS_DEVICE
scsih_target_alloc() 给 starget->hostdata 挂 MPT3SAS_TARGET
```

所以这些初始化回调是为 `scsih_qcmd()` 服务的。

## 8.4 第二步：判断这条命令能不能发

你会看到很多保护判断，例如：

- 设备私有数据不存在。
- target 不存在。
- device marked deleted。
- HBA 正在恢复。
- target 正在 task management。
- device 被 block。
- SATL pending。

典型含义：

```text
如果设备已经拔了，不能继续发 IO。
如果 HBA 正在 reset，不能继续发普通 IO。
如果这个 target 正在做 reset/abort，先别发新 IO。
```

这里有一个辅助函数：

```text
_scsih_allow_scmd_to_device()
```

位置：约 4291 行。

它判断命令是否允许发给设备。

## 8.5 第三步：申请 `smid`

核心调用：

```text
smid = mpt3sas_base_get_smid_scsiio(ioc, ioc->scsi_io_cb_idx, scmd)
```

这里有两个关键点：

1. `smid` 是 request frame 编号。
2. `ioc->scsi_io_cb_idx` 指定这条命令完成后走 `_scsih_io_done()`。

这就是 IO 下发和 IO 完成之间的桥。

你可以画成：

```text
scsih_qcmd()
  -> get_smid_scsiio(..., scsi_io_cb_idx, scmd)
  -> firmware
  -> completion reply
  -> base 层根据 cb_idx 调用 _scsih_io_done()
```

## 8.6 第四步：填 MPI request

`mpi_request` 是 firmware 能理解的命令格式。

常见字段：

```text
Function          = MPI2_FUNCTION_SCSI_IO_REQUEST
DevHandle         = target handle
DataLength        = scsi_bufflen(scmd)
Control           = 读/写/简单队列/优先级等
IoFlags           = CDB 长度
MsgFlags          = 额外消息标志
SenseBufferLength = sense buffer 长度
SenseBufferLowAddress = sense buffer DMA 地址
LUN               = SCSI LUN
CDB               = scmd->cmnd
SGL               = 数据 buffer 的 scatter-gather list
```

你不用背字段，但要知道：

```text
这一步就是把 Linux 的 scmd 翻译成 firmware 的 MPI request。
```

## 8.7 第五步：构建 SGL

如果这条命令有数据传输，驱动要告诉 HBA 数据 buffer 在内存哪里。

这就是 SGL：

```text
Scatter-Gather List
```

它描述：

```text
第 1 段内存：地址 + 长度
第 2 段内存：地址 + 长度
...
```

`scsih_qcmd()` 会调用：

```text
ioc->build_sg_scmd(ioc, scmd, smid)
```

如果没有数据长度，就填一个 zero-length SGE。

## 8.8 第六步：fast path 还是普通 path

这个驱动有 fast path 支持。

大意：

```text
如果设备和命令满足条件，可以走更快的发送路径。
否则走普通 SCSI IO path。
```

你会看到类似：

```text
ioc->put_smid_fast_path(...)
ioc->put_smid_scsi_io(...)
ioc->put_smid_default(...)
```

第一次读只要知道：

```text
put_smid_xxx 是真正把命令交给 HBA/firmware 的动作。
```

## 8.9 `scsih_qcmd()` 的新手版伪代码

```text
scsih_qcmd(scmd)
{
    dev_priv = scmd->device->hostdata;
    target = dev_priv->sas_target;

    if (!dev_priv || !target)
        完成命令，返回 DID_NO_CONNECT;

    if (!允许向设备发命令)
        完成命令，返回对应错误;

    handle = target->handle;
    smid = 申请一个 SCSI IO request frame;
    if (!smid)
        返回 SCSI_MLQUEUE_HOST_BUSY;

    mpi_request = 根据 smid 找到 request frame;
    清空并填充 mpi_request;
    填 CDB、LUN、DevHandle、DataLength、SenseBuffer;
    构建 SGL;

    if (能走 fast path)
        put_smid_fast_path;
    else
        put_smid_scsi_io;

    return 0;
}
```

---

# 9. 第七主线：IO 完成 `_scsih_io_done()`

位置：约 5695 行。

这是 `scsih_qcmd()` 的另一半。

## 9.1 它什么时候调用？

当 firmware 完成一条 SCSI IO 时：

```text
HBA 产生中断
  -> base interrupt handler
  -> 根据 callback index 找到 scsi_io_cb_idx
  -> 调用 _scsih_io_done()
```

## 9.2 一句话职责

```text
把 firmware 的 reply 翻译回 Linux SCSI 中层能理解的 scmd->result，然后调用 scsi_done()。
```

## 9.3 主流程

```text
_scsih_io_done(ioc, smid, msix_index, reply)
  1. 根据 reply 地址取 mpi_reply。
  2. 根据 smid 找回 scmd。
  3. 如果没有 reply，说明成功完成。
  4. 解析 IOCStatus、SCSIStatus、transfer count、sense data。
  5. 设置 scmd->result。
  6. DMA unmap。
  7. 释放 smid。
  8. scsi_done(scmd) 通知 SCSI 中层。
```

## 9.4 `mpi_reply` 是什么

`scsih_qcmd()` 发出去的是 `mpi_request`。

firmware 完成以后返回的是 `mpi_reply`。

常见字段：

```text
IOCStatus
SCSIStatus
SCSIState
TransferCount
SenseCount
ResponseInfo
```

## 9.5 `scmd->result` 是什么

Linux SCSI 中层用 `scmd->result` 判断命令结果。

里面通常包含几类状态：

```text
host byte
driver byte
message byte
SCSI status
```

比如：

- 成功：`DID_OK`
- 设备不存在：`DID_NO_CONNECT`
- 总线忙：`DID_BUS_BUSY`
- 需要重试：`DID_SOFT_ERROR`
- 命令被 reset：`DID_RESET`

所以 `_scsih_io_done()` 的核心价值是：

```text
把 firmware 的错误码翻译成 Linux SCSI 的错误码。
```

## 9.6 sense data

如果设备返回 check condition，通常会有 sense data。

`_scsih_io_done()` 会把 firmware sense buffer 中的数据拷贝回：

```text
scmd->sense_buffer
```

上层工具例如 `smartctl`、内核日志、SCSI 错误处理就能看到具体 ASC/ASCQ。

## 9.7 为什么最后一定要 `scsi_done(scmd)`

`scsi_done()` 是通知 SCSI 中层：

```text
这条命令结束了，你可以继续后续处理了。
```

如果忘了调用，IO 就会一直卡住，最终超时。

所以 IO 生命周期是：

```text
scsih_qcmd()
  -> 命令交给 firmware
  -> _scsih_io_done()
  -> scsi_done()
```

---

# 10. 第八主线：设备发现和热插拔

SAS 驱动难点之一是设备不是固定的：

- 盘可以插入。
- 盘可以拔出。
- expander 可以变化。
- 链路速率可以变化。
- RAID volume 可以创建/删除。
- NVMe 设备也可能出现/消失。

这些变化通常由 firmware event 通知驱动。

## 10.1 为什么 event 要用 workqueue

事件最开始来自中断上下文：

```text
mpt3sas_scsih_event_callback()
```

中断上下文不能睡眠，也不适合做复杂操作，比如：

- 读取 config page。
- 分配内存。
- 调用 SCSI/SAS transport 注册设备。
- 删除设备。

所以驱动会：

```text
中断上下文只复制 event 数据
然后丢到 workqueue
真正处理在进程上下文完成
```

流程：

```text
firmware event
  -> interrupt
  -> mpt3sas_scsih_event_callback()
      -> alloc_fw_event_work()
      -> _scsih_fw_event_add()
          -> queue_work()
  -> _firmware_event_work()
      -> _mpt3sas_fw_work()
```

## 10.2 `struct fw_event_work`

位置：约 190 行附近。

这个结构体代表一个等待处理的 firmware event。

核心字段：

```text
struct fw_event_work {
    struct work_struct work;
    struct list_head list;
    struct MPT3SAS_ADAPTER *ioc;
    u16 event;
    u8 ignore;
    u8 event_data[];
}
```

新手理解：

```text
fw_event_work = 一个被延后处理的 firmware 事件包。
```

## 10.3 `_scsih_fw_event_add()`

位置：约 3540 行。

它做两件事：

```text
1. 把 fw_event 挂到 ioc->fw_event_list。
2. INIT_WORK + queue_work，把它放到 firmware_event_thread 执行。
```

为什么还要放链表？

因为 reset、卸载、清理时需要找到所有未处理的 event，把它们取消或标记 ignore。

## 10.4 `mpt3sas_scsih_event_callback()`

位置：约 10832 行。

这是 firmware event 的入口。

它在中断上下文执行，所以它不能干太重的活。

核心步骤：

```text
1. 根据 reply 地址取出 EventNotificationReply。
2. 取 event 类型。
3. 对部分 event 做一点快速检查。
4. 分配 fw_event_work。
5. 复制 event_data。
6. 放入 workqueue。
7. 返回 1，让 base interrupt 释放 message frame。
```

它会处理的 event 包括：

- `MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST`
- `MPI2_EVENT_SAS_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_SAS_DISCOVERY`
- `MPI2_EVENT_SAS_DEVICE_DISCOVERY_ERROR`
- `MPI2_EVENT_SAS_BROADCAST_PRIMITIVE`
- `MPI2_EVENT_SAS_ENCL_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_IR_CONFIGURATION_CHANGE_LIST`
- `MPI2_EVENT_IR_VOLUME`
- `MPI2_EVENT_IR_PHYSICAL_DISK`
- `MPI2_EVENT_PCIE_DEVICE_STATUS_CHANGE`
- `MPI2_EVENT_PCIE_ENUMERATION`
- `MPI2_EVENT_PCIE_TOPOLOGY_CHANGE_LIST`

第一次阅读时，优先看：

```text
MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
```

因为这和插拔盘最直接相关。

## 10.5 `_mpt3sas_fw_work()`

位置：约 10691 行。

这是 event 的总分发器。

它拿到 `fw_event->event` 后 switch：

```text
switch (fw_event->event) {
case MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST:
    _scsih_sas_topology_change_event(ioc, fw_event);
    break;

case MPI2_EVENT_SAS_DISCOVERY:
    _scsih_sas_discovery_event(ioc, fw_event);
    break;

case MPI2_EVENT_IR_CONFIGURATION_CHANGE_LIST:
    _scsih_sas_ir_config_change_event(ioc, fw_event);
    break;

case MPI2_EVENT_PCIE_TOPOLOGY_CHANGE_LIST:
    _scsih_pcie_topology_change_event(ioc, fw_event);
    break;

...
}
```

你可以把它理解成：

```text
firmware event 的路由器。
```

## 10.6 `_scsih_sas_topology_change_event()`

位置：约 7566 行。

这是插拔盘和拓扑变化的重点函数。

它处理：

- expander added
- expander removed
- target added
- target not responding
- phy link rate changed

大概流程：

```text
_scsih_sas_topology_change_event(ioc, fw_event)
  1. 如果正在 reset/remove/pci error，直接返回。
  2. 确保 SAS host 已经 add/refresh。
  3. 如果 expander added，调用 _scsih_expander_add。
  4. 找 parent expander 或 HBA 自身。
  5. 遍历 event_data->PHY[]。
  6. 根据 reason_code 处理：
       PHY_CHANGED:
         更新 link
         检查设备
       TARG_ADDED:
         更新 link
         _scsih_add_device
       TARG_NOT_RESPONDING:
         _scsih_device_remove_by_handle
  7. 如果 expander not responding，移除 expander。
```

## 10.7 reason code 怎么看

几个常见 reason：

```text
MPI2_EVENT_SAS_TOPO_RC_TARG_ADDED
  发现新 target，也就是设备加入。

MPI2_EVENT_SAS_TOPO_RC_TARG_NOT_RESPONDING
  target 不响应，通常表示设备拔出或链路丢失。

MPI2_EVENT_SAS_TOPO_RC_PHY_CHANGED
  PHY 状态变化，比如链路速率变化。
```

所以插入一块盘时，典型路径是：

```text
SAS topology event
  -> _scsih_sas_topology_change_event
     -> reason = TARG_ADDED
        -> _scsih_add_device
```

拔出一块盘时，典型路径是：

```text
SAS topology event
  -> _scsih_sas_topology_change_event
     -> reason = TARG_NOT_RESPONDING
        -> _scsih_device_remove_by_handle
```

---

# 11. 第九主线：添加 SAS/SATA 设备

## 11.1 `_scsih_add_device()`

位置：约 7290 行。

这是添加 SAS/SATA 设备的核心函数。

什么时候调用？

```text
SAS topology event 发现新 target 时。
```

它的职责：

```text
根据 firmware handle 读取 SAS Device Page 0，
创建 _sas_device 对象，
然后注册到驱动链表和 Linux SAS/SCSI 层。
```

## 11.2 主流程

```text
_scsih_add_device(ioc, handle, phy_num, is_pd)
  1. mpt3sas_config_get_sas_device_pg0(... handle ...)
  2. 检查 IOCStatus。
  3. 检查是不是 end device。
  4. 设置 pend_os_device_add bit。
  5. 检查 DEVICE_PRESENT。
  6. 检查 AccessStatus。
  7. 根据 SAS address 判断是否已存在。
  8. 分配 struct _sas_device。
  9. 填 handle、sas_address、parent address、phy、slot、enclosure、device_info 等。
 10. 如果驱动正在加载且要等 discovery 完成：
        _scsih_sas_device_init_add()
     否则：
        _scsih_sas_device_add()
 11. put 引用。
```

## 11.3 什么是 SAS Device Page 0

`mpt3sas_config_get_sas_device_pg0()` 会向 firmware 查询某个 SAS 设备的信息。

里面有：

- SASAddress
- DevHandle
- ParentDevHandle
- DeviceInfo
- PhyNum
- PhysicalPort
- EnclosureHandle
- Slot
- Flags
- AccessStatus

新手理解：

```text
firmware 已经知道设备的信息，driver 通过 config page 把这些信息读出来。
```

## 11.4 为什么要检查 end device

SAS 拓扑里不只有硬盘，还有 expander。

`_scsih_add_device()` 只处理最终设备：

```text
end device = 真正的目标设备，比如 SAS/SATA 硬盘。
```

如果不是 end device，它会返回。

## 11.5 `_scsih_sas_device_add()`

位置：约 1020 行。

这个函数做两类动作：

```text
1. 把 _sas_device 放到 ioc->sas_device_list。
2. 调用 mpt3sas_transport_port_add() 把它交给 SAS transport。
```

流程：

```text
_scsih_sas_device_add(ioc, sas_device)
  -> list_add_tail(&ioc->sas_device_list)
  -> 如果 hide_drives，直接返回
  -> mpt3sas_transport_port_add(...)
       成功后会进一步创建 target/device
```

这里是“驱动内部设备对象”进入“Linux 可见设备”的关键点。

## 11.6 `_scsih_sas_device_init_add()`

位置：约 1070 附近。

驱动加载时，设备发现可能还没有完全结束，先放到：

```text
ioc->sas_device_init_list
```

等 discovery 完成后，再通过 `_scsih_probe_sas()` 正式注册。

这就是为什么有两个链表：

```text
加载扫描阶段：
  sas_device_init_list

正式上线：
  sas_device_list
```

---

# 12. 第十主线：移除 SAS/SATA 设备

## 12.1 `_scsih_device_remove_by_handle()`

位置：约 958 行。

拔盘时常走这个函数。

它做：

```text
1. 根据 handle 在 sas_device_list/init_list 找 _sas_device。
2. 从链表删除。
3. 调用 _scsih_remove_device()。
4. put 引用。
```

## 12.2 `_scsih_remove_device()`

位置：约 7434 行。

它处理真正的移除动作：

```text
1. 如果 PFA LED 开着，关闭。
2. 标记 sas_target_priv_data->deleted = 1。
3. unblock 设备，避免卡在 blocked 状态。
4. 把 handle 设置成 MPT3SAS_INVALID_DEVICE_HANDLE。
5. 调用 mpt3sas_transport_port_remove() 从 SAS transport 移除。
6. 打印移除日志。
```

这几个细节很重要。

### 12.2.1 为什么要 `deleted = 1`

因为拔盘和 IO 可能并发。

一边正在发 IO，一边设备被移除。设置 `deleted` 后，后续 `scsih_qcmd()` 就知道：

```text
这个 target 已经失效，不要再发新 IO。
```

### 12.2.2 为什么要把 handle 设置成 invalid

`handle` 是 firmware 分配的设备编号。设备拔出后，这个编号不能再用。

所以驱动把它设置为：

```text
MPT3SAS_INVALID_DEVICE_HANDLE
```

避免后续误发命令到旧 handle。

### 12.2.3 为什么调用 transport remove

SAS transport 层维护了 Linux 看到的 SAS 拓扑。

设备拔出后，需要告诉它：

```text
这个 SAS port/rphy 不存在了。
```

随后 SCSI target/device 也会被移除。

---

# 13. 第十一主线：PCIe/NVMe 设备

这个文件也支持通过 SAS HBA 暴露的 PCIe/NVMe 设备。

常见函数：

- `_scsih_pcie_device_add()`，约 1340 行。
- `_scsih_pcie_device_remove()`，约 1247 行。
- `_scsih_pcie_device_remove_from_sml()`，约 7915 行。
- `_scsih_pcie_topology_change_event()`，约 8300 附近。
- `_scsih_probe_pcie()`，约 11656 行。

新手先抓住一点：

```text
PCIe/NVMe 设备在这个驱动里也会注册成 SCSI 设备，
但它们走 PCIE_CHANNEL，与 SAS/SATA 和 RAID volume 区分。
```

添加时核心动作：

```text
scsi_add_device(ioc->shost, PCIE_CHANNEL, pcie_device->id, 0)
```

移除时核心动作：

```text
scsi_remove_target(...)
```

---

# 14. 第十二主线：RAID volume

如果 HBA firmware 支持 IR RAID，驱动会处理 RAID volume 和物理成员盘。

常见函数：

- `_scsih_raid_device_add()`，约 1507 行。
- `_scsih_raid_device_remove()`，约 1529 行。
- `_scsih_probe_raid()`，约 11499 行。
- `_scsih_sas_ir_config_change_event()`，约 8900 附近。
- `_scsih_sas_ir_volume_event()`，约 9400 附近。

新手先记：

```text
RAID volume 使用 RAID_CHANNEL。
底层成员盘可能被标记为 RAID_COMPONENT，避免上层直接使用。
```

在 `scsih_sdev_init()` 里你会看到：

```text
if (sas_target_priv_data->flags & MPT_TARGET_FLAGS_RAID_COMPONENT)
    sdev->no_uld_attach = 1;
```

这就是防止成员盘被普通块设备驱动绑定。

---

# 15. 第十三主线：错误恢复 EH handlers

SCSI 中层有错误恢复机制，驱动要提供一组回调。

位置大概：

- `scsih_abort()`：约 3284 行。
- `scsih_dev_reset()`：约 3358 行。
- `scsih_target_reset()`：约 3439 行。
- `scsih_host_reset()`：约 3518 行。

这些函数是理解驱动可靠性的关键。

## 15.1 错误恢复从哪里来

比如一条 IO 超时：

```text
SCSI command timeout
  -> SCSI EH thread
  -> 调用驱动的 eh_abort_handler
```

如果 abort 不行，可能升级：

```text
abort
  -> device reset
  -> target reset
  -> host reset
```

这是逐级加重的。

## 15.2 `scsih_abort()`

它尝试 abort 单条命令。

大致流程：

```text
scsih_abort(scmd)
  1. 打印 timeout 命令信息。
  2. 检查命令是否已经完成。
  3. 找到设备 handle。
  4. 发 task management：ABORT_TASK。
  5. 检查命令是否被清掉。
  6. 返回 SUCCESS 或 FAILED。
```

重点：

```text
abort 是最小粒度，只针对一条命令。
```

## 15.3 `scsih_dev_reset()`

它 reset 一个 LUN。

大致：

```text
发 LOGICAL_UNIT_RESET task management。
```

这个比 abort 更重，会影响该 LUN 上的命令。

## 15.4 `scsih_target_reset()`

它 reset 整个 target。

如果一个 target 有多个 LUN，影响范围比 device reset 大。

## 15.5 `scsih_host_reset()`

这是最重的错误恢复。

它会调用：

```text
mpt3sas_base_hard_reset_handler(ioc, FORCE_BIG_HAMMER)
```

新手理解：

```text
host reset 是对整张 HBA 做大重置。
```

## 15.6 `mpt3sas_scsih_issue_locked_tm()`

位置：约 3181 行。

task management 命令需要串行化，所以它会在 mutex 下调用：

```text
mpt3sas_scsih_issue_tm()
```

TM 就是 Task Management，例如：

- abort task
- logical unit reset
- target reset

---

# 16. 第十四主线：设备 block/unblock

位置：约 3600 - 4200 行。

你会看到：

- `_scsih_internal_device_block()`
- `_scsih_internal_device_unblock()`
- `_scsih_block_io_all_device()`
- `_scsih_ublock_io_all_device()`
- `_scsih_ublock_io_device()`

这些和 reset、拔盘有关。

新手理解：

```text
block = 临时阻止 SCSI 中层继续向设备派发命令。
unblock = 恢复派发命令。
```

为什么需要？

因为 reset 或拓扑变化期间，如果继续让新 IO 进来，会和设备状态变化打架。

典型场景：

```text
HBA 正在恢复
  -> block 所有设备
  -> reset / rediscovery
  -> remove 不响应设备
  -> unblock 还存在的设备
```

---

# 17. 第十五主线：驱动卸载和系统关机

## 17.1 `scsih_remove()`

位置：约 11233 行。

什么时候调用？

```text
rmmod mpt3sas
或 PCI 设备被移除
```

它要做的是：

```text
把 _scsih_probe() 做过的事反过来清掉。
```

大致流程：

```text
scsih_remove(pdev)
  1. 找到 shost 和 ioc。
  2. 设置 ioc->remove_host = 1。
  3. 如果设备已不存在，暂停 polling 并 flush running cmds。
  4. 清理 fw_event workqueue。
  5. 销毁 firmware_event_thread。
  6. 关闭 RAID/IR。
  7. 删除 debugfs。
  8. sas_remove_host。
  9. 移除 raid_device_list。
 10. 移除 pcie_device_list。
 11. 移除 sas_hba 上的 port/expander/device。
 12. 释放 port_table_list。
 13. 释放 sas_hba phy。
 14. mpt3sas_base_detach(ioc)。
 15. mpt3sas_ctl_release(ioc)。
 16. 从全局 ioc list 删除。
 17. scsi_host_put(shost)。
```

这里最关键的标志：

```text
ioc->remove_host = 1
```

很多异步路径看到这个标志就会退出，避免卸载时继续处理事件。

## 17.2 `scsih_shutdown()`

位置：约 11337 行。

系统关机时调用。

它和 remove 类似，但目标不是完全释放所有内存，而是让硬件安全停止。

关键动作：

- 清理 event queue。
- IR shutdown。
- NVMe shutdown。
- mask interrupts。
- stop watchdog。
- soft reset make IOC ready。
- free irq。
- disable msix。

特别注意：

```text
_scsih_nvme_shutdown()
```

如果 HBA 后面挂了 NVMe 设备，需要通知 IOC 让 NVMe 做 shutdown。

---

# 18. 函数优先级阅读表

如果你是新手，不要一上来读所有函数。按下面顺序读。

## 第一优先级：必须读

| 顺序 | 函数                                              | 为什么重要                  |
| ---: | ------------------------------------------------- | --------------------------- |
|    1 | `_mpt3sas_init`                                 | 模块加载入口                |
|    2 | `scsih_init`                                    | 注册 callback，决定完成路径 |
|    3 | `mpt3sas_driver`                                | PCI 驱动入口表              |
|    4 | `_scsih_probe`                                  | 驱动绑定 HBA 的核心         |
|    5 | `mpt3sas_driver_template`                       | SCSI 中层回调总表           |
|    6 | `scsih_scan_start`                              | 发起 firmware discovery     |
|    7 | `scsih_scan_finished`                           | 等待扫描结束并注册设备      |
|    8 | `_scsih_probe_devices`                          | 把发现的设备交给 Linux      |
|    9 | `scsih_target_alloc`                            | target 私有数据绑定         |
|   10 | `scsih_sdev_init`                               | scsi_device 私有数据绑定    |
|   11 | `scsih_sdev_configure`                          | 设备能力和队列深度配置      |
|   12 | `scsih_qcmd`                                    | IO 下发核心                 |
|   13 | `_scsih_io_done`                                | IO 完成核心                 |
|   14 | `mpt3sas_scsih_event_callback`                  | firmware event 入口         |
|   15 | `_mpt3sas_fw_work`                              | event 分发核心              |
|   16 | `_scsih_sas_topology_change_event`              | SAS 热插拔核心              |
|   17 | `_scsih_add_device`                             | SAS 设备添加核心            |
|   18 | `_scsih_remove_device`                          | SAS 设备移除核心            |
|   19 | `scsih_abort/dev_reset/target_reset/host_reset` | 错误恢复核心                |
|   20 | `scsih_remove`                                  | 驱动卸载清理                |

## 第二优先级：读主线时顺便读

| 函数                                     | 作用                                |
| ---------------------------------------- | ----------------------------------- |
| `_scsih_sas_device_add`                | 把 SAS 设备加入链表并注册 transport |
| `_scsih_sas_device_init_add`           | 加载阶段先暂存设备                  |
| `_scsih_device_remove_by_handle`       | 按 handle 移除 SAS 设备             |
| `mpt3sas_device_remove_by_sas_address` | 按 SAS address 移除设备             |
| `_scsih_pcie_device_add`               | 添加 PCIe/NVMe 设备                 |
| `_scsih_pcie_device_remove`            | 移除 PCIe/NVMe 设备                 |
| `_scsih_raid_device_add`               | 添加 RAID volume                    |
| `_scsih_raid_device_remove`            | 移除 RAID volume                    |
| `_scsih_fw_event_add`                  | event 入队                          |
| `_scsih_fw_event_cleanup_queue`        | reset/remove 时清理 event           |
| `_scsih_internal_device_block/unblock` | reset 期间控制 IO 流                |

## 第三优先级：以后再细读

| 内容                            | 为什么可以晚点读     |
| ------------------------------- | -------------------- |
| 详细 RAID resync/state/sysfs    | 和主 IO 路径关系较远 |
| enclosure/chassis/slot 信息打印 | 主要用于定位硬盘槽位 |
| WarpDrive/direct IO 细节        | 特定硬件特性         |
| EEDP/protection information     | 存储保护信息专题     |
| debugfs/diagnostic trigger      | 调试设施             |
| NVMe shutdown latency           | 关机优化细节         |

---

# 19. 用一条读 IO 的故事串起来

假设用户执行：

```bash
dd if=/dev/sda of=/dev/null bs=1M count=1
```

驱动里大致发生：

```text
用户态 read
  -> VFS
  -> block layer
  -> sd driver
  -> SCSI midlayer
  -> scsih_qcmd(scmd)
       找到 MPT3SAS_DEVICE
       找到 MPT3SAS_TARGET
       拿到 handle
       申请 smid
       填 MPI SCSI IO request
       build SGL
       put_smid_scsi_io
  -> HBA firmware 执行读盘
  -> HBA 中断
  -> base interrupt handler
  -> _scsih_io_done(ioc, smid, ...)
       找回 scmd
       解析 reply
       设置 scmd->result
       scsi_done(scmd)
  -> SCSI midlayer
  -> block layer 完成 bio
  -> read 返回用户态
```

这条路径中最重要的两个函数：

```text
scsih_qcmd
_scsih_io_done
```

如果你只想先理解 IO，就抓这两个。

---

# 20. 用一块盘插入的故事串起来

假设你插入一块 SAS/SATA 盘。

大致路径：

```text
硬件链路变化
  -> HBA firmware discovery
  -> firmware 产生 SAS topology event
  -> mpt3sas_scsih_event_callback()
       复制 event_data
       queue_work
  -> _firmware_event_work()
  -> _mpt3sas_fw_work()
       switch(event)
       MPI2_EVENT_SAS_TOPOLOGY_CHANGE_LIST
  -> _scsih_sas_topology_change_event()
       reason = TARG_ADDED
       mpt3sas_transport_update_links
       _scsih_add_device(ioc, handle, phy, 0)
  -> _scsih_add_device()
       读 SAS Device Page 0
       创建 _sas_device
       _scsih_sas_device_add()
  -> _scsih_sas_device_add()
       加入 sas_device_list
       mpt3sas_transport_port_add()
  -> SAS transport/SCSI midlayer
       scsih_target_alloc()
       scsih_sdev_init()
       scsih_sdev_configure()
  -> 用户看到新设备
       /dev/sdX
```

这条路径中最重要的函数：

```text
mpt3sas_scsih_event_callback
_mpt3sas_fw_work
_scsih_sas_topology_change_event
_scsih_add_device
_scsih_sas_device_add
scsih_target_alloc
scsih_sdev_init
scsih_sdev_configure
```

---

# 21. 用一块盘拔出的故事串起来

假设你拔出一块盘。

大致路径：

```text
硬件链路断开
  -> firmware 产生 SAS topology event
  -> mpt3sas_scsih_event_callback()
  -> _mpt3sas_fw_work()
  -> _scsih_sas_topology_change_event()
       reason = TARG_NOT_RESPONDING
       _scsih_device_remove_by_handle(ioc, handle)
  -> _scsih_device_remove_by_handle()
       从 sas_device_list 删除
       _scsih_remove_device()
  -> _scsih_remove_device()
       sas_target_priv_data->deleted = 1
       handle = INVALID
       mpt3sas_transport_port_remove()
  -> SCSI/SAS transport 删除 target/device
  -> scsih_sdev_destroy()
  -> scsih_target_destroy()
```

拔盘路径最关键的是并发安全：

```text
拔盘时可能仍有 IO 正在飞。
```

所以要：

- 设置 `deleted`。
- invalid handle。
- block/unblock。
- 引用计数保护对象生命周期。

---

# 22. 用一次 IO 超时的故事串起来

假设某条 IO 超时。

```text
SCSI midlayer 检测到 timeout
  -> EH thread
  -> scsih_abort(scmd)
       发 ABORT_TASK
       如果成功，结束
       如果失败，升级
  -> scsih_dev_reset(scmd)
       发 LOGICAL_UNIT_RESET
       如果成功，结束
       如果失败，升级
  -> scsih_target_reset(scmd)
       发 TARGET_RESET
       如果成功，结束
       如果失败，升级
  -> scsih_host_reset(scmd)
       mpt3sas_base_hard_reset_handler()
       整张 HBA reset
```

新手先记这句话：

```text
错误恢复是从小范围到大范围逐级升级。
```

---

# 23. 常见变量速查表

| 变量                     | 新手解释                                      |
| ------------------------ | --------------------------------------------- |
| `ioc`                  | 当前 HBA 控制器对象                           |
| `pdev`                 | PCI 设备对象                                  |
| `shost`                | Linux SCSI host                               |
| `scmd`                 | 一条 SCSI 命令                                |
| `sdev`                 | Linux SCSI device，通常对应一个 LUN           |
| `starget`              | Linux SCSI target                             |
| `sas_device`           | mpt3sas 私有 SAS/SATA 设备对象                |
| `pcie_device`          | mpt3sas 私有 PCIe/NVMe 设备对象               |
| `raid_device`          | mpt3sas 私有 RAID volume 对象                 |
| `sas_target_priv_data` | 挂在 `starget->hostdata` 的私有 target 数据 |
| `sas_device_priv_data` | 挂在 `sdev->hostdata` 的私有 device 数据    |
| `handle`               | firmware 给设备分配的短 ID                    |
| `sas_address`          | SAS 设备全球唯一地址                          |
| `smid`                 | request message frame 编号                    |
| `mpi_request`          | 发给 firmware 的 MPI request                  |
| `mpi_reply`            | firmware 返回的 MPI reply                     |
| `fw_event`             | 一个延迟处理的 firmware event                 |
| `ioc_status`           | firmware/MPI 返回状态                         |
| `scsi_status`          | 设备返回的 SCSI status                        |
| `qdepth`               | 队列深度                                      |
| `port`                 | HBA port 表示                                 |
| `phy`                  | SAS 物理链路                                  |

---

# 24. 常见标志速查表

| 标志                                    | 含义                                    |
| --------------------------------------- | --------------------------------------- |
| `ioc->is_driver_loading`              | 驱动正在加载                            |
| `ioc->remove_host`                    | 驱动正在卸载或 host 正在移除            |
| `ioc->shost_recovery`                 | SCSI host 正在恢复/reset                |
| `ioc->pci_error_recovery`             | PCI 错误恢复中                          |
| `ioc->start_scan`                     | firmware discovery/port enable 仍在进行 |
| `ioc->wait_for_discovery_to_complete` | 等 discovery 完成后再注册设备           |
| `fw_event->ignore`                    | 这个 event 已经过时，应忽略             |
| `sas_target_priv_data->deleted`       | target 已被删除，不应继续发 IO          |
| `sas_target_priv_data->tm_busy`       | target 正在 task management             |
| `sas_device_priv_data->block`         | device 被 block，暂不派发 IO            |
| `MPT_TARGET_FLAGS_VOLUME`             | 这是 RAID volume                        |
| `MPT_TARGET_FLAGS_RAID_COMPONENT`     | 这是 RAID 成员盘                        |
| `MPT_TARGET_FLAGS_PCIE_DEVICE`        | 这是 PCIe/NVMe 设备                     |
| `MPT_TARGET_FASTPATH_IO`              | 设备支持 fast path                      |

---

# 25. 这份源码里最容易卡住的点

## 25.1 为什么函数这么多以下划线开头

内核 C 代码常用约定：

```text
_xxx()
  表示文件内部 helper，通常是 static。

mpt3sas_xxx()
  可能是给其他文件调用的接口。
```

所以：

- `_scsih_add_device()` 多数是本文件内部调用。
- `mpt3sas_device_remove_by_sas_address()` 可能给其他 mpt3sas 文件调用。

## 25.2 为什么同一个设备有很多对象

因为它同时存在于不同层：

```text
firmware 层：
  handle / config page

mpt3sas 驱动层：
  _sas_device / _pcie_device / _raid_device

SAS transport 层：
  sas_rphy / sas_port / sas_phy

SCSI 中层：
  scsi_target / scsi_device

块层：
  request_queue / gendisk / /dev/sdX
```

驱动就是负责把这些层接起来。

## 25.3 为什么很多地方要 spin_lock

因为这些链表可能被多个上下文访问：

- IO 路径。
- 中断回调。
- workqueue。
- reset 路径。
- remove 路径。

所以访问共享链表时要加锁，比如：

- `ioc->sas_device_lock`
- `ioc->pcie_device_lock`
- `ioc->raid_device_lock`
- `ioc->fw_event_lock`
- `ioc->sas_node_lock`

## 25.4 为什么很多地方要引用计数

因为设备对象可能一边被查找使用，一边被热拔移除。

典型模式：

```text
查到对象时 get
用完 put
最后一个引用释放对象
```

比如：

- `sas_device_get()`
- `sas_device_put()`
- `pcie_device_get()`
- `pcie_device_put()`
- `fw_event_work_get()`
- `fw_event_work_put()`

新手第一遍不用深究每个 get/put 是否配平，但要知道：

```text
这是为了避免对象被提前释放。
```

## 25.5 为什么 event 要复制数据

因为 event reply frame 由 base 层管理，中断处理结束后可能被释放或复用。

所以 `mpt3sas_scsih_event_callback()` 会：

```text
memcpy(fw_event->event_data, mpi_reply->EventData, sz)
```

复制一份，后面 workqueue 慢慢处理。

---

# 26. 你应该怎么实际阅读这个文件

## 第 1 遍：只看主线，不看细节

目标：

```text
知道函数之间怎么连起来。
```

阅读顺序：

```text
_mpt3sas_init
scsih_init
mpt3sas_driver
_scsih_probe
mpt3sas_driver_template
scsih_scan_start
scsih_scan_finished
scsih_qcmd
_scsih_io_done
mpt3sas_scsih_event_callback
_mpt3sas_fw_work
_scsih_sas_topology_change_event
_scsih_add_device
_scsih_remove_device
scsih_remove
```

第一遍不要纠结：

- EEDP
- WarpDrive
- RAID resync
- enclosure slot
- debugfs
- 特定芯片 ID

## 第 2 遍：看数据结构如何绑定

目标：

```text
理解 scsi_target/scsi_device 和 mpt3sas 私有对象的关系。
```

读：

```text
scsih_target_alloc
scsih_sdev_init
scsih_sdev_configure
scsih_sdev_destroy
scsih_target_destroy
```

重点看：

```text
starget->hostdata
sdev->hostdata
sas_target_priv_data->handle
sas_device_priv_data->sas_target
```

## 第 3 遍：看 IO

目标：

```text
从 scmd 到 mpi_request，再从 mpi_reply 回到 scmd。
```

读：

```text
scsih_qcmd
_scsih_io_done
_scsih_allow_scmd_to_device
_scsih_scsi_ioc_info
_scsih_normalize_sense
```

重点看：

```text
smid
mpi_request
mpi_reply
SGL
scmd->result
scsi_done
```

## 第 4 遍：看热插拔

目标：

```text
理解插盘/拔盘如何从 firmware event 变成 Linux 设备变化。
```

读：

```text
mpt3sas_scsih_event_callback
_scsih_fw_event_add
_firmware_event_work
_mpt3sas_fw_work
_scsih_sas_topology_change_event
_scsih_add_device
_scsih_sas_device_add
_scsih_device_remove_by_handle
_scsih_remove_device
```

## 第 5 遍：看错误恢复

目标：

```text
理解 IO 超时后驱动如何救场。
```

读：

```text
scsih_abort
scsih_dev_reset
scsih_target_reset
scsih_host_reset
mpt3sas_scsih_issue_locked_tm
_scsih_fw_event_cleanup_queue
_scsih_remove_unresponding_devices
_scsih_scan_for_devices_after_reset
```

---

# 27. 可以边读边问自己的问题

读 `_scsih_probe()` 时问：

```text
这一步是在初始化 Linux SCSI host，还是初始化 HBA 硬件？
哪些工作交给了 base 层？
哪些工作是 scsih 自己做？
```

读 `scsih_qcmd()` 时问：

```text
这条 scmd 属于哪个设备？
设备 handle 从哪里来？
smid 从哪里来？
CDB 被复制到哪里？
SGL 是什么时候构建的？
最后哪一行真正把命令交给 firmware？
```

读 `_scsih_io_done()` 时问：

```text
怎么通过 smid 找回 scmd？
没有 reply 时为什么可能表示成功？
IOCStatus 和 SCSIStatus 有什么区别？
sense data 在哪里处理？
哪一行通知 SCSI 中层命令完成？
```

读 topology event 时问：

```text
event 是中断上下文还是 workqueue 上下文？
为什么要复制 event_data？
TARG_ADDED 会走到哪个添加函数？
TARG_NOT_RESPONDING 会走到哪个删除函数？
设备最终是怎么注册成 /dev/sdX 的？
```

读 EH 时问：

```text
abort、device reset、target reset、host reset 影响范围分别多大？
什么时候需要升级到 host reset？
task management 命令如何下发？
reset 期间为什么要 block 设备？
```

---

# 28. 从日志反查源码

学习驱动时非常推荐“看到日志，回源码定位”。

下面是一些日志关键词和函数位置。

| 日志关键词                       | 可能函数                                                     |
| -------------------------------- | ------------------------------------------------------------ |
| `port enable: SUCCESS`         | `scsih_scan_finished()`                                    |
| `port enable: FAILED`          | `scsih_scan_start()` / `scsih_scan_finished()`           |
| `sas topology change`          | `_scsih_sas_topology_change_event_debug()`                 |
| `target add`                   | `_scsih_sas_topology_change_event_debug()`                 |
| `target remove`                | `_scsih_sas_topology_change_event_debug()`                 |
| `handle(...) sas_address(...)` | `_scsih_add_device()`                                      |
| `removing handle`              | `_scsih_remove_device()` / `_scsih_pcie_device_remove()` |
| `qdepth`                       | `scsih_change_queue_depth()`                               |
| `device_block`                 | `_scsih_internal_device_block()`                           |
| `device_unblock`               | `_scsih_internal_device_unblock()`                         |
| `attempting task abort`        | `scsih_abort()`                                            |
| `attempting device reset`      | `scsih_dev_reset()`                                        |
| `attempting target reset`      | `scsih_target_reset()`                                     |
| `attempting host reset`        | `scsih_host_reset()`                                       |
| `scsi task abort`              | task management 相关函数                                     |
| `IOCStatus` / `scsi_status`  | `_scsih_scsi_ioc_info()` / `_scsih_io_done()`            |

---

# 29. 和其他文件的关系

`mpt3sas_scsih.c` 不是孤立工作的。

## 29.1 和 `mpt3sas_base.c`

`mpt3sas_scsih.c` 调用 base 层做硬件相关动作：

- `mpt3sas_base_attach()`
- `mpt3sas_base_detach()`
- `mpt3sas_base_get_smid_scsiio()`
- `mpt3sas_base_get_msg_frame()`
- `mpt3sas_base_get_reply_virt_addr()`
- `mpt3sas_base_hard_reset_handler()`
- `mpt3sas_base_make_ioc_ready()`
- `mpt3sas_base_mask_interrupts()`

理解关系：

```text
scsih.c 决定“要做什么”。
base.c 负责“怎么和硬件说”。
```

## 29.2 和 `mpt3sas_config.c`

`scsih.c` 通过 config 层读取 firmware 配置页：

- `mpt3sas_config_get_sas_device_pg0()`
- `mpt3sas_config_get_raid_volume_pg0()`
- `mpt3sas_config_get_pcie_device_pg0()`
- `mpt3sas_config_get_ioc_pg8()`

理解关系：

```text
config.c 是读取 firmware 数据表的工具箱。
```

## 29.3 和 `mpt3sas_transport.c`

`scsih.c` 发现 SAS 设备后，会调用 transport 层：

- `mpt3sas_transport_port_add()`
- `mpt3sas_transport_port_remove()`
- `mpt3sas_transport_update_links()`

理解关系：

```text
transport.c 负责把 SAS 拓扑告诉 Linux SAS transport。
```

## 29.4 和 `mpt3sas_ctl.c`

控制接口、用户态工具、ioctl、debug 能力更多在 ctl 里。

`scsih.c` 在 init/remove 时会调用：

- `mpt3sas_ctl_init()`
- `mpt3sas_ctl_exit()`
- `mpt3sas_ctl_release()`

---

# 30. 新手最小知识补丁

如果你读这个文件卡住，通常不是 C 语法问题，而是 Linux 存储栈概念不熟。

你需要补的知识按优先级：

## 30.1 Linux SCSI 中层

重点概念：

- `Scsi_Host`
- `scsi_target`
- `scsi_device`
- `scsi_cmnd`
- `scsi_host_template`
- `queuecommand`
- `scsi_done`
- SCSI EH

## 30.2 Linux block layer

先知道：

```text
用户 IO 最终会变成 request，然后由 SCSI/block 驱动处理。
```

不需要一开始就深挖 blk-mq，但要知道：

- queue depth
- request queue
- completion
- tag

## 30.3 SAS 基础

重点概念：

- HBA
- PHY
- port
- expander
- end device
- SAS address
- SMP/SSP/STP
- topology event

## 30.4 MPI2/MPI3 message 思想

mpt3sas 使用 firmware message interface。

核心思想：

```text
driver 填 request frame
firmware 执行
firmware 返回 reply frame
driver 解析 reply
```

你不需要马上背所有 MPI 结构体，但要知道这个通信模型。

---

# 31. 一周学习安排

## 第 1 天：只看入口和 probe

读：

```text
_mpt3sas_init
scsih_init
mpt3sas_driver
_scsih_probe
```

目标：

```text
知道驱动怎么加载，怎么绑定 PCI HBA。
```

## 第 2 天：看 SCSI host template

读：

```text
mpt2sas_driver_template
mpt3sas_driver_template
```

目标：

```text
背下来哪些场景会调用哪些函数。
```

## 第 3 天：看扫描和设备注册

读：

```text
scsih_scan_start
scsih_scan_finished
_scsih_complete_devices_scanning
_scsih_probe_devices
_scsih_probe_sas
_scsih_probe_pcie
_scsih_probe_raid
```

目标：

```text
知道 /dev/sdX 怎么来的。
```

## 第 4 天：看 target/device 绑定

读：

```text
scsih_target_alloc
scsih_sdev_init
scsih_sdev_configure
scsih_sdev_destroy
scsih_target_destroy
```

目标：

```text
知道 hostdata 里挂了什么。
```

## 第 5 天：看 IO 下发和完成

读：

```text
scsih_qcmd
_scsih_io_done
```

目标：

```text
能讲清楚一条读写命令怎么出去、怎么回来。
```

## 第 6 天：看热插拔

读：

```text
mpt3sas_scsih_event_callback
_scsih_fw_event_add
_mpt3sas_fw_work
_scsih_sas_topology_change_event
_scsih_add_device
_scsih_remove_device
```

目标：

```text
能讲清楚插盘/拔盘路径。
```

## 第 7 天：看错误恢复和卸载

读：

```text
scsih_abort
scsih_dev_reset
scsih_target_reset
scsih_host_reset
scsih_remove
scsih_shutdown
```

目标：

```text
知道驱动异常时怎么恢复，退出时怎么清理。
```

---

# 32. 推荐你在源码旁边做的标注

读源码时，可以在笔记里给每个函数写三句话：

```text
谁调用它？
它操作哪个核心对象？
它最后把流程交给谁？
```

例如：

## `scsih_qcmd`

```text
谁调用它？
  SCSI 中层发命令时调用。

它操作哪个核心对象？
  scsi_cmnd、MPT3SAS_DEVICE、MPT3SAS_TARGET、MPI request、smid。

它最后把流程交给谁？
  ioc->put_smid_scsi_io 或 fast path，把命令交给 firmware。
```

## `_scsih_io_done`

```text
谁调用它？
  base interrupt/completion 分发逻辑。

它操作哪个核心对象？
  smid、mpi_reply、scmd、sense buffer、scmd->result。

它最后把流程交给谁？
  scsi_done(scmd)，还给 SCSI 中层。
```

## `_scsih_add_device`

```text
谁调用它？
  SAS topology event 发现 target added 时调用。

它操作哪个核心对象？
  handle、SAS Device Page 0、_sas_device、sas_device_list。

它最后把流程交给谁？
  _scsih_sas_device_add 或 _scsih_sas_device_init_add。
```

---

# 33. 最后给你的新手结论

如果你只记 5 句话，就记这 5 句：

1. `mpt3sas_scsih.c` 是 mpt3sas 驱动的 SCSI/SAS 总调度文件，非常适合作为学习主入口。
2. `_scsih_probe()` 负责把 PCI HBA 变成 Linux `Scsi_Host`。
3. `scsih_qcmd()` 负责把 Linux `scsi_cmnd` 翻译成 firmware `MPI SCSI IO Request`。
4. `_scsih_io_done()` 负责把 firmware reply 翻译回 Linux SCSI 完成结果。
5. `mpt3sas_scsih_event_callback()` 加 `_mpt3sas_fw_work()` 加 `_scsih_sas_topology_change_event()` 负责处理插拔盘和拓扑变化。

读完这个文件，你应该能画出三张图：

```text
驱动加载图：
  module_init -> pci_register_driver -> _scsih_probe -> scsi_scan_host

IO 图：
  scsih_qcmd -> firmware -> _scsih_io_done -> scsi_done

热插拔图：
  event_callback -> fw_work -> topology_event -> add/remove device
```

这三张图画清楚了，`mpt3sas_scsih.c` 就已经被你抓住主干了。
