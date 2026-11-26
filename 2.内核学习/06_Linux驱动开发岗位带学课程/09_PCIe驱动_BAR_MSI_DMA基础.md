# 09 PCIe 驱动、BAR、MSI 与 DMA

## 这一课解决什么问题

岗位职责里 PCIe 是重点，存储平台也高度依赖 PCIe。你要掌握：

```text
PCIe 设备如何枚举；
vendor/device id 如何匹配驱动；
BAR 是什么；
MSI/MSI-X 是什么；
PCIe 驱动 probe 主线；
为什么 PCIe 常和 DMA 绑定。
```

参考源码：

- `0.Code_hby/drivers/pci/probe.c`
- `0.Code_hby/drivers/pci/pci-driver.c`
- `0.Code_hby/drivers/nvme/host/pci.c`

## 1. PCIe 设备怎么被发现

PCIe 是可枚举总线。启动时内核会扫描总线，读取配置空间：

```text
bus/device/function
vendor id
device id
class code
BAR
capability list
MSI/MSI-X capability
```

驱动通过 id table 匹配：

```c
static const struct pci_device_id hby_pci_ids[] = {
	{ PCI_DEVICE(0x1234, 0x5678) },
	{ 0, }
};
MODULE_DEVICE_TABLE(pci, hby_pci_ids);
```

## 2. pci_driver 骨架

```c
static int hby_pci_probe(struct pci_dev *pdev,
			 const struct pci_device_id *id)
{
	int ret;

	ret = pci_enable_device(pdev);
	if (ret)
		return ret;

	ret = pci_request_regions(pdev, "hby-pci");
	if (ret)
		goto err_disable;

	pci_set_master(pdev);

	/* ioremap BAR, request irq, init dma, init device */
	return 0;

err_disable:
	pci_disable_device(pdev);
	return ret;
}

static void hby_pci_remove(struct pci_dev *pdev)
{
	pci_release_regions(pdev);
	pci_disable_device(pdev);
}

static struct pci_driver hby_pci_driver = {
	.name = "hby-pci",
	.id_table = hby_pci_ids,
	.probe = hby_pci_probe,
	.remove = hby_pci_remove,
};
module_pci_driver(hby_pci_driver);
```

## 3. BAR

BAR 是 Base Address Register，用来告诉系统设备需要的 MMIO 或 I/O 空间。

驱动常见流程：

```c
ret = pci_request_regions(pdev, "hby-pci");
base = pci_iomap(pdev, 0, 0);
val = ioread32(base + REG_STATUS);
iowrite32(cmd, base + REG_CMD);
```

理解：

```text
BAR 里是设备寄存器窗口；
pci_iomap 后驱动才能访问；
访问寄存器要用 ioread/iowrite，不是普通指针随便读写。
```

## 4. MSI/MSI-X

传统中断线共享多，不适合高性能设备。PCIe 常用 MSI/MSI-X：

```text
设备通过写内存消息触发中断；
MSI-X 支持多个向量；
NVMe、网卡、SAS HBA 常用多队列 + 多中断向量提升并发。
```

常见 API：

```c
ret = pci_alloc_irq_vectors(pdev, min_vecs, max_vecs,
			    PCI_IRQ_MSIX | PCI_IRQ_MSI);
irq = pci_irq_vector(pdev, i);
ret = request_irq(irq, handler, 0, name, data);
```

## 5. DMA

PCIe 高速设备通常不靠 CPU 一字节一字节搬数据，而是：

```text
驱动准备内存 buffer
    ↓
DMA API 映射成设备可访问地址
    ↓
把 DMA 地址写给设备寄存器/队列
    ↓
设备通过 PCIe 读写内存
    ↓
中断通知完成
```

NVMe 的 submission queue、completion queue、PRP/SGL 都和 DMA 有关。

## 6. NVMe PCI 阅读主线

阅读 `drivers/nvme/host/pci.c`：

```text
nvme_driver
    ↓
nvme_probe
    ↓
nvme_dev_map
    ↓
nvme_setup_io_queues
    ↓
nvme_alloc_queue
    ↓
nvme_irq
    ↓
nvme_process_cq
```

不要一开始陷进所有协议细节，先抓住：

```text
PCIe probe
BAR 映射
队列分配
DMA 地址
中断处理
错误恢复
```

## 7. 常见问题

| 现象 | 排查 |
| --- | --- |
| lspci 看不到设备 | 硬件链路、供电、复位、BIOS/RC |
| 驱动不绑定 | vendor/device id、模块别名、已有驱动占用 |
| BAR 访问异常 | region 未申请、ioremap 失败、设备未 enable |
| 中断不来 | MSI enable、vector、设备侧中断使能 |
| DMA 错误 | mask、mapping、cache、IOMMU、buffer 生命周期 |

## 8. 面试表达

```text
PCIe 是可枚举总线，内核通过配置空间发现设备，并根据 vendor/device id 与 pci_driver 的 id_table 匹配。probe 中通常先 pci_enable_device，再 request regions，映射 BAR，设置 bus master，申请 MSI/MSI-X 中断，初始化 DMA buffer 和设备队列。BAR 是设备寄存器窗口，MSI/MSI-X 用于高性能中断，DMA 用于设备和内存之间直接搬运数据。
```

## 9. 课后任务

1. 阅读 `nvme/host/pci.c`，找 `struct pci_driver`。
2. 找 `pci_enable_device`、`pci_iomap`、`pci_alloc_irq_vectors`。
3. 画出 NVMe probe 的大流程。
4. 整理 `lspci -vv` 中 BAR、MSI-X 信息怎么看。

