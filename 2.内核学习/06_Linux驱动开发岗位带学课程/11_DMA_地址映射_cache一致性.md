# 11 DMA、地址映射与 cache 一致性

## 这一课解决什么问题

岗位要求 DMA。你要掌握：

```text
CPU 虚拟地址、物理地址、DMA 地址不是一回事；
设备不能直接使用用户态指针；
DMA API 为什么必须用；
coherent DMA 和 streaming DMA 区别；
cache 一致性为什么会导致数据错。
```

## 1. DMA 是什么

DMA 是 Direct Memory Access，设备直接访问内存，减少 CPU 搬运数据。

典型路径：

```text
驱动分配 buffer
    ↓
DMA API 生成设备可访问地址
    ↓
驱动把 DMA 地址写给设备
    ↓
设备读写内存
    ↓
中断通知完成
    ↓
驱动处理结果
```

## 2. 三种地址

| 地址         | 谁用             | 说明                                   |
| ------------ | ---------------- | -------------------------------------- |
| CPU 虚拟地址 | 内核代码         | 普通指针访问                           |
| 物理地址     | CPU/MMU/内存系统 | 实际内存地址概念                       |
| DMA 地址     | 设备             | 设备通过总线看到的地址，可能经过 IOMMU |

所以不能直接把内核指针写给设备。

## 3. coherent DMA

适合长期共享的描述符环、队列：

```c
void *cpu_addr;
dma_addr_t dma_addr;

cpu_addr = dma_alloc_coherent(dev, size, &dma_addr, GFP_KERNEL);
if (!cpu_addr)
	return -ENOMEM;
```

特点：

```text
CPU 和设备看到的数据保持一致；
适合 descriptor ring、completion queue；
通常成本较高，不适合所有大数据场景。
```

释放：

```c
dma_free_coherent(dev, size, cpu_addr, dma_addr);
```

## 4. streaming DMA

适合一次性或短期传输 buffer：

```c
dma_addr = dma_map_single(dev, buf, len, DMA_TO_DEVICE);
if (dma_mapping_error(dev, dma_addr))
	return -EIO;

/* tell device dma_addr */

dma_unmap_single(dev, dma_addr, len, DMA_TO_DEVICE);
```

方向：

| 方向                  | 含义                       |
| --------------------- | -------------------------- |
| `DMA_TO_DEVICE`     | CPU 准备数据，设备读取     |
| `DMA_FROM_DEVICE`   | 设备写入数据，CPU 之后读取 |
| `DMA_BIDIRECTIONAL` | 双向                       |

## 5. cache 一致性

如果 CPU cache 和设备访问内存不一致，可能出现：

```text
CPU 写了数据，但还在 cache，设备读到旧数据；
设备写了数据，但 CPU cache 里还有旧副本，CPU 读不到新数据。
```

DMA API 会根据平台处理 cache 同步和 IOMMU 映射。不要绕过 DMA API。

## 6. DMA mask

设备不一定能访问全部地址空间：

```c
ret = dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));
if (ret)
	ret = dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(32));
```

如果 mask 设置错，可能高地址内存设备访问不了。

## 7. 常见问题

| 现象              | 排查                                  |
| ----------------- | ------------------------------------- |
| DMA 数据错        | 方向错、没 unmap、cache 同步问题      |
| 设备读不到 buffer | DMA 地址没写对、mask 错、IOMMU 问题   |
| 压测偶发错误      | buffer 生命周期不足、并发复用         |
| 性能差            | buffer 太小、中断太频繁、队列深度不足 |

## 8. 面试表达

```text
DMA 是设备直接访问内存的机制。驱动不能把普通虚拟地址直接交给设备，而要通过 DMA API 获取设备可访问的 DMA 地址。coherent DMA 适合描述符环等长期共享结构，streaming DMA 适合一次性数据传输。DMA API 同时处理 cache 一致性和 IOMMU 映射问题，方向、生命周期和 mask 设置错误都会导致数据错误或设备访问失败。
```

## 9. 课后任务

1. 阅读 NVMe PCI 驱动中队列分配相关代码。
2. 找 `dma_alloc_coherent` 和 `dma_map_*`。
3. 画出“驱动提交 DMA 请求 -> 设备完成 -> 中断通知”的路径。
4. 总结 DMA 方向写错会有什么表现。
