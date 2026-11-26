# Linux 驱动开发岗位带学课程

这个目录是一套独立课程，用来对齐下面这个岗位：

```text
存储硬件平台 Linux 内核驱动、PCIe/SAS/SPI/I2C/USB/网卡、
整机单板 Bringup、U-Boot、设备树、ARM32/ARM64、MMU、寄存器、
时钟、DMA、中断、长期稳定性优化、售后重大故障攻关。
```

学习原则：

```text
先能跑，再懂原理；
先抓主线，再补细节；
先学共同骨架，再学具体总线；
先会定位，再谈优化。
```

## 课程顺序

| 课号 | 课程 | 你要学会什么 |
| --- | --- | --- |
| 00 | [岗位拆解与学习地图](00_岗位拆解与学习地图.md) | 把招聘 JD 翻译成具体学习任务 |
| 01 | [环境搭建、QEMU 与源码阅读](01_环境搭建_虚拟机_QEMU_源码阅读.md) | 没有 ARM 板也能搭学习环境 |
| 02 | [内核模块与 hello 驱动](02_内核模块_hello驱动.md) | 理解 `.ko`、`insmod`、`module_init` |
| 03 | [字符设备、VFS 与 file_operations](03_字符设备_VFS_file_operations.md) | 用户态如何进入驱动 |
| 04 | [Linux 设备模型与 platform](04_Linux设备模型_platform_probe_remove.md) | `bus/device/driver/probe/remove` 主线 |
| 05 | [设备树、compatible、reg 与 irq](05_设备树_资源描述_compatible_reg_irq.md) | 硬件信息如何传给 Linux 驱动 |
| 06 | [U-Boot、启动链路与 Linux 协同](06_U-Boot启动链路_内核_dt反射.md) | 从上电到内核驱动加载的链路 |
| 07 | [I2C、SMBus 与 regmap](07_I2C_SMBus_regmap_传感器驱动.md) | 常见板级低速外设驱动 |
| 08 | [SPI 驱动](08_SPI驱动_控制器_设备_片选模式.md) | SPI 控制器、设备、片选和模式 |
| 09 | [PCIe 驱动、BAR、MSI 与 DMA](09_PCIe驱动_BAR_MSI_DMA基础.md) | 存储平台核心高速外设入口 |
| 10 | [中断 IRQ、threaded irq 与 workqueue](10_中断_IRQ_tophalf_threaded_workqueue.md) | 外设事件如何进入驱动 |
| 11 | [DMA、地址映射与 cache 一致性](11_DMA_地址映射_cache一致性.md) | 设备如何直接读写内存 |
| 12 | [USB 与网卡驱动](12_USB与网卡驱动_枚举_URB_netdev_NAPI.md) | USB 枚举、URB、netdev、NAPI |
| 13 | [块设备、SCSI、SAS 与 NVMe](13_块设备_SCSI_SAS_NVMe存储链路.md) | 存储驱动主线和错误恢复 |
| 14 | [ARM、MMU、寄存器、时钟与复位](14_ARM架构_MMU_寄存器_时钟复位.md) | Bringup 需要的硬件底层基础 |
| 15 | [整机 Bringup 流程](15_Bringup流程_软硬件联调.md) | 单板从不能启动到稳定运行怎么排 |
| 16 | [内核调试、稳定性与故障复盘](16_内核调试_稳定性_故障复盘.md) | 从日志到根因到闭环 |
| 17 | [项目化练习、简历与面试输出](17_项目化练习_简历面试输出.md) | 把学习成果变成面试可讲项目 |

## Demo 目录

可运行 demo 放在：

- [demos](demos/README.md)

当前先放 3 个不依赖开发板的 demo：

```text
demos/00_hello_module
demos/01_char_device
demos/02_virtual_platform
```

后续学到 I2C、SPI、PCIe、DMA 时，会继续补对应 skeleton 和阅读型 demo。

## 每课学习方法

每节课都按这个节奏：

```text
1. 先读“这一课解决什么问题”
2. 看“核心原理”
3. 看最小代码骨架
4. 跑 demo 或做源码阅读实验
5. 自己画调用链
6. 背一段面试表达
7. 完成课后练习
```

判断学会的标准不是“看过”，而是能做到：

```text
会跑命令
会解释日志
会画调用链
会改一点代码
会说出常见问题怎么排
```

