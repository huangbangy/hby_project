# 14 ARM 架构、MMU、寄存器、时钟与复位

## 这一课解决什么问题

岗位要求：

```text
精通 ARM32/ARM64 架构、汇编基础、MMU、寄存器调试、时钟树、DMA、中断控制器。
```

“精通”不是一天完成，但你要先建立底层地图。

## 1. ARM 启动与异常

ARM64 常见异常级别：

```text
EL3：安全监控/固件
EL2：虚拟化 hypervisor
EL1：内核
EL0：用户态
```

Linux 内核运行在 EL1，用户程序运行在 EL0。系统调用、中断、异常都会发生异常级别切换或异常入口处理。

## 2. MMU 和地址空间

MMU 负责虚拟地址到物理地址转换。

驱动常见地址：

```text
用户虚拟地址：用户进程看到的地址
内核虚拟地址：内核代码访问的地址
物理地址：内存或寄存器实际地址
I/O 虚拟地址：ioremap 后访问设备寄存器的地址
DMA 地址：设备访问内存用的地址
```

驱动不能随便把物理地址当指针访问，需要：

```c
base = ioremap(phys, size);
val = readl(base + offset);
writel(val, base + offset);
```

## 3. 寄存器调试

设备寄存器通常分成：

```text
控制寄存器
状态寄存器
中断状态寄存器
中断使能寄存器
DMA 地址寄存器
复位/时钟相关寄存器
```

调试原则：

```text
先读 ID/status；
再确认 clock/reset；
再写配置；
再使能中断/DMA；
每次写完关键寄存器都读回确认。
```

## 4. 时钟树 clk

很多外设不工作，原因不是驱动逻辑，而是 clock 没开。

驱动常见 API：

```c
clk = devm_clk_get(dev, NULL);
ret = clk_prepare_enable(clk);
...
clk_disable_unprepare(clk);
```

时钟相关问题：

```text
clock 没开，寄存器读写无效；
clock 频率错，通信时序错；
父时钟没配，对应外设无法工作。
```

## 5. reset

外设复位没释放，也会导致设备不响应。

常见 API：

```c
rst = devm_reset_control_get(dev, NULL);
reset_control_deassert(rst);
...
reset_control_assert(rst);
```

Bringup 时常常要确认：

```text
reset 是否由 U-Boot 释放；
Linux probe 是否重新 assert/deassert；
设备手册要求的 reset 延时是否满足。
```

## 6. 中断控制器

ARM SoC 常用 GIC。设备树里中断描述要匹配 GIC 的格式。

排查中断：

```bash
cat /proc/interrupts
cat /proc/irq/<irq>/smp_affinity
```

## 7. 面试表达

```text
ARM 平台驱动调试需要理解 MMU、I/O 映射、时钟、复位和中断控制器。设备寄存器物理地址不能直接作为普通指针访问，驱动需要通过 ioremap 或 devm_ioremap_resource 映射，再用 readl/writel 访问。外设访问异常时，我会先确认电源、时钟、复位和 pinmux，再看设备树资源和寄存器状态。DMA 场景还要区分 CPU 虚拟地址、DMA 地址以及 cache 一致性。
```

## 8. 课后任务

1. 画出用户虚拟地址、内核虚拟地址、物理地址、DMA 地址的关系。
2. 整理 `ioremap/readl/writel` 的使用场景。
3. 找一个使用 `clk_prepare_enable` 的真实驱动。
4. 找一个使用 `reset_control_deassert` 的真实驱动。

