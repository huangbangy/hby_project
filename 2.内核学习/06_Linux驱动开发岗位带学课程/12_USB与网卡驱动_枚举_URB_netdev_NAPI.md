# 12 USB 与网卡驱动：枚举、URB、netdev、NAPI

## 这一课解决什么问题

岗位提到 USB 和网卡。它们都比较大，这一课先抓主线：

```text
USB 设备如何枚举；
URB 是什么；
网卡驱动如何注册 net_device；
NAPI 为什么用于高性能收包。
```

## 1. USB 枚举主线

USB 设备插入后：

```text
Hub 检测插入
    ↓
USB core 分配地址
    ↓
读取 device/config/interface/endpoint descriptor
    ↓
根据 interface 匹配 usb_driver
    ↓
调用 probe
```

USB 驱动匹配表：

```c
static const struct usb_device_id hby_usb_ids[] = {
	{ USB_DEVICE(0x1234, 0x5678) },
	{}
};
MODULE_DEVICE_TABLE(usb, hby_usb_ids);
```

## 2. URB

URB 是 USB Request Block，用来描述一次 USB 传输。

常见类型：

```text
control
bulk
interrupt
isochronous
```

流程：

```text
usb_alloc_urb
usb_fill_bulk_urb
usb_submit_urb
completion callback
usb_free_urb
```

## 3. USB 常见问题

| 现象       | 排查                                   |
| ---------- | -------------------------------------- |
| 设备不枚举 | 供电、线缆、hub、descriptor            |
| 驱动不绑定 | vid/pid、interface class、已有驱动占用 |
| 传输失败   | endpoint、方向、长度、超时             |
| 拔出崩溃   | disconnect 路径没有停止 URB            |

## 4. 网卡驱动主线

网卡驱动通常注册 `struct net_device`：

```text
alloc_etherdev
设置 netdev_ops
register_netdev
```

核心操作：

```c
static const struct net_device_ops hby_netdev_ops = {
	.ndo_open = hby_open,
	.ndo_stop = hby_stop,
	.ndo_start_xmit = hby_start_xmit,
};
```

发送路径：

```text
用户/协议栈
    ↓
dev_queue_xmit
    ↓
ndo_start_xmit
    ↓
驱动把 skb 映射 DMA
    ↓
写入发送描述符
    ↓
设备发送
    ↓
中断回收
```

接收路径：

```text
网卡收到包
    ↓
DMA 写入 RX buffer
    ↓
中断
    ↓
NAPI poll
    ↓
构造 skb
    ↓
交给协议栈
```

## 5. NAPI

NAPI 用于减少高包量下的中断开销：

```text
第一次包到来触发中断；
驱动关闭 RX 中断；
调度 napi poll；
poll 一次处理多个包；
处理完再打开中断。
```

适合高性能网卡，也常被面试问到。

## 6. 面试表达

```text
USB 驱动由 USB core 根据设备描述符和 usb_device_id 匹配，probe 中通常解析 interface 和 endpoint，再提交 URB 完成传输，disconnect 时必须停止并释放 URB。网卡驱动则注册 net_device，通过 net_device_ops 接入网络协议栈。发送走 ndo_start_xmit，接收通常由 DMA + 中断 + NAPI poll 完成，NAPI 可以降低高流量场景下的中断压力。
```

## 7. 课后任务

1. 找一个简单 USB 驱动，标注 `usb_driver` 和 `usb_device_id`。
2. 阅读一个网卡驱动的 `net_device_ops`。
3. 画出网卡收包的 DMA + 中断 + NAPI 路径。
4. 总结 USB disconnect 为什么容易出并发问题。
