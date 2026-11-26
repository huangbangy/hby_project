#include <linux/init.h>
#include <linux/module.h>

static int __init hby_hello_init(void)
{
	pr_info("hby_hello: module loaded\n");
	return 0;
}

static void __exit hby_hello_exit(void)
{
	pr_info("hby_hello: module unloaded\n");
}

module_init(hby_hello_init);
module_exit(hby_hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hby");
MODULE_DESCRIPTION("Minimal Linux kernel module demo");

