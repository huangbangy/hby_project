# 10 中断 IRQ、threaded irq 与 workqueue

## 这一课解决什么问题

外设不会一直等 CPU 轮询。真实驱动大量依赖中断：

```text
数据收到了
DMA 完成了
队列完成了
设备报错了
热插拔发生了
```

你要掌握：

```text
中断号从哪里来；
request_irq 怎么用；
hardirq 和 threaded irq 区别；
为什么中断上下文不能睡眠；
为什么常把耗时工作丢给 workqueue。
```

## 1. 中断路径

大致路径：

```text
硬件拉中断
    ↓
中断控制器 GIC/APIC
    ↓
CPU 进入异常/中断入口
    ↓
Linux IRQ core
    ↓
驱动注册的 irq handler
```

ARM 上常见 GIC，x86 上常见 APIC/MSI/MSI-X。

## 2. 申请中断

普通中断：

```c
ret = devm_request_irq(&pdev->dev, irq, hby_irq_handler,
		       0, dev_name(&pdev->dev), data);
```

线程化中断：

```c
ret = devm_request_threaded_irq(&pdev->dev, irq,
				hby_irq_top,
				hby_irq_thread,
				IRQF_ONESHOT,
				dev_name(&pdev->dev),
				data);
```

其中：

```text
hby_irq_top：硬中断上半部，越快越好
hby_irq_thread：线程化下半部，可以睡眠
IRQF_ONESHOT：线程处理期间屏蔽该中断，避免重入
```

## 3. hardirq 里不能做什么

hardirq 上下文不能睡眠，所以不能：

```text
mutex_lock 可能睡眠
kmalloc GFP_KERNEL
copy_to_user/copy_from_user
msleep
I2C/SPI 慢速访问通常也不适合
```

可以做：

```text
读少量状态寄存器
清中断
记录状态
唤醒 waitqueue
调度 workqueue/tasklet/threaded irq
```

## 4. threaded irq

适合：

```text
需要访问 I2C/SPI；
需要 mutex；
处理时间较长；
逻辑较复杂；
希望减少硬中断停留时间。
```

典型结构：

```c
static irqreturn_t hby_irq_top(int irq, void *dev_id)
{
	return IRQ_WAKE_THREAD;
}

static irqreturn_t hby_irq_thread(int irq, void *dev_id)
{
	/* can sleep */
	return IRQ_HANDLED;
}
```

## 5. workqueue

如果中断里只想快速标记事件：

```c
schedule_work(&data->work);
```

workqueue 运行在进程上下文，可以睡眠，适合做耗时处理。

注意：

```text
remove 时必须 cancel_work_sync；
否则模块卸载后 work 还在跑，会导致 use-after-free。
```

## 6. 常见问题

| 现象 | 排查 |
| --- | --- |
| 中断不来 | 设备侧中断未使能、irq 描述错、handler 未注册 |
| 中断风暴 | 没有清中断、触发类型错、硬件一直保持中断 |
| 偶发死锁 | 中断上下文用了 mutex 或锁顺序错 |
| 卸载崩溃 | work/timer/irq 没有同步停止 |

## 7. 面试表达

```text
中断用于让设备异步通知 CPU 事件。驱动通过 request_irq 或 request_threaded_irq 注册处理函数。hardirq 上下文要求快速完成，不能睡眠，通常只读状态、清中断并唤醒下半部；复杂或可能睡眠的处理可以放到 threaded irq 或 workqueue。remove 路径中需要同步释放中断并取消 work/timer，避免卸载后仍访问已释放数据。
```

## 8. 课后任务

1. 找一个 `devm_request_threaded_irq` 的真实驱动。
2. 标注它的 top half 和 thread function。
3. 总结它在哪里清中断。
4. 思考如果忘记清中断，会发生什么。

