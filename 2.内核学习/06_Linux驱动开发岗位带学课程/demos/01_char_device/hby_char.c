#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <linux/version.h>

#define HBY_CHAR_NAME "hby_char"
#define HBY_BUF_SIZE 128

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
#define HBY_CLASS_CREATE(name) class_create(name)
#else
#define HBY_CLASS_CREATE(name) class_create(THIS_MODULE, name)
#endif

static dev_t hby_devno;
static struct cdev hby_cdev;
static struct class *hby_class;
static char hby_buf[HBY_BUF_SIZE] = "hello from hby_char\n";
static size_t hby_len = sizeof("hello from hby_char\n") - 1;
static DEFINE_MUTEX(hby_lock);

static int hby_open(struct inode *inode, struct file *file)
{
	pr_info("%s: open\n", HBY_CHAR_NAME);
	return 0;
}

static int hby_release(struct inode *inode, struct file *file)
{
	pr_info("%s: release\n", HBY_CHAR_NAME);
	return 0;
}

static ssize_t hby_read(struct file *file, char __user *buf, size_t count,
			loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&hby_lock);
	ret = simple_read_from_buffer(buf, count, ppos, hby_buf, hby_len);
	mutex_unlock(&hby_lock);

	return ret;
}

static ssize_t hby_write(struct file *file, const char __user *buf,
			 size_t count, loff_t *ppos)
{
	size_t len = min(count, (size_t)HBY_BUF_SIZE - 1);

	mutex_lock(&hby_lock);
	if (copy_from_user(hby_buf, buf, len)) {
		mutex_unlock(&hby_lock);
		return -EFAULT;
	}

	hby_buf[len] = '\0';
	hby_len = len;
	mutex_unlock(&hby_lock);

	pr_info("%s: write %zu bytes\n", HBY_CHAR_NAME, len);
	return len;
}

static const struct file_operations hby_fops = {
	.owner = THIS_MODULE,
	.open = hby_open,
	.release = hby_release,
	.read = hby_read,
	.write = hby_write,
	.llseek = no_llseek,
};

static int __init hby_char_init(void)
{
	int ret;
	struct device *dev;

	ret = alloc_chrdev_region(&hby_devno, 0, 1, HBY_CHAR_NAME);
	if (ret)
		return ret;

	cdev_init(&hby_cdev, &hby_fops);
	hby_cdev.owner = THIS_MODULE;

	ret = cdev_add(&hby_cdev, hby_devno, 1);
	if (ret)
		goto err_unregister_chrdev;

	hby_class = HBY_CLASS_CREATE(HBY_CHAR_NAME);
	if (IS_ERR(hby_class)) {
		ret = PTR_ERR(hby_class);
		goto err_del_cdev;
	}

	dev = device_create(hby_class, NULL, hby_devno, NULL, HBY_CHAR_NAME);
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		goto err_destroy_class;
	}

	pr_info("%s: loaded, major=%d minor=%d\n", HBY_CHAR_NAME,
		MAJOR(hby_devno), MINOR(hby_devno));
	return 0;

err_destroy_class:
	class_destroy(hby_class);
err_del_cdev:
	cdev_del(&hby_cdev);
err_unregister_chrdev:
	unregister_chrdev_region(hby_devno, 1);
	return ret;
}

static void __exit hby_char_exit(void)
{
	device_destroy(hby_class, hby_devno);
	class_destroy(hby_class);
	cdev_del(&hby_cdev);
	unregister_chrdev_region(hby_devno, 1);
	pr_info("%s: unloaded\n", HBY_CHAR_NAME);
}

module_init(hby_char_init);
module_exit(hby_char_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hby");
MODULE_DESCRIPTION("Simple char device demo");

