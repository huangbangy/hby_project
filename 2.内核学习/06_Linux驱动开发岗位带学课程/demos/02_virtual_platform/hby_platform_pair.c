#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#define HBY_PDEV_NAME "hby-demo-device"

static struct resource hby_resources[] = {
	{
		.name = "regs",
		.start = 0x10000000,
		.end = 0x100000ff,
		.flags = IORESOURCE_MEM,
	},
	{
		.name = "irq",
		.start = 42,
		.end = 42,
		.flags = IORESOURCE_IRQ,
	},
};

static void hby_pdev_release(struct device *dev)
{
	pr_info("hby_platform: device release\n");
}

static struct platform_device hby_pdev = {
	.name = HBY_PDEV_NAME,
	.id = -1,
	.num_resources = ARRAY_SIZE(hby_resources),
	.resource = hby_resources,
	.dev = {
		.release = hby_pdev_release,
	},
};

static int hby_platform_probe(struct platform_device *pdev)
{
	struct resource *mem;
	int irq;

	dev_info(&pdev->dev, "probe called\n");

	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!mem)
		return -ENODEV;

	irq = platform_get_irq_optional(pdev, 0);

	dev_info(&pdev->dev, "resource mem: %pR\n", mem);
	dev_info(&pdev->dev, "resource irq: %d\n", irq);

	platform_set_drvdata(pdev, mem);
	return 0;
}

static int hby_platform_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "remove called\n");
	return 0;
}

static struct platform_driver hby_platform_driver = {
	.probe = hby_platform_probe,
	.remove = hby_platform_remove,
	.driver = {
		.name = HBY_PDEV_NAME,
	},
};

static int __init hby_platform_init(void)
{
	int ret;

	ret = platform_driver_register(&hby_platform_driver);
	if (ret)
		return ret;

	pr_info("hby_platform: driver registered\n");

	ret = platform_device_register(&hby_pdev);
	if (ret)
		goto err_unregister_driver;

	pr_info("hby_platform: device registered\n");
	return 0;

err_unregister_driver:
	platform_driver_unregister(&hby_platform_driver);
	return ret;
}

static void __exit hby_platform_exit(void)
{
	platform_device_unregister(&hby_pdev);
	platform_driver_unregister(&hby_platform_driver);
	pr_info("hby_platform: module unloaded\n");
}

module_init(hby_platform_init);
module_exit(hby_platform_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hby");
MODULE_DESCRIPTION("Virtual platform device and driver demo");

