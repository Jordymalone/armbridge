#include <linux/module.h>
#include <linux/printk.h>

static int armbridge_smoke_init(void)
{
	pr_info("armbridge_smoke: Load success!\n");

	return 0;
}

static void armbridge_smoke_exit(void)
{
	pr_info("armbridge_smoke: Unload success!\n");
}

module_init(armbridge_smoke_init);
module_exit(armbridge_smoke_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ArmBridge module lifecycle smoke check");