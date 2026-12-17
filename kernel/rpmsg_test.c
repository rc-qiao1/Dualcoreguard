#include <linux/module.h>
#include <linux/rpmsg.h>
static struct rpmsg_device *g_rpdev;
static int rpmsg_test_cb(struct rpmsg_device *rpdev, void *data, int len, void *priv, u32 src)
{
    pr_info("rpmsg_test: rx len=%d src=0x%x data=%.*s\n", len, src, len, (char *)data);
    return 0;
}
static int rpmsg_test_probe(struct rpmsg_device *rpdev)
{
    int ret;
    g_rpdev = rpdev;
    pr_info("rpmsg_test: probe dst=0x%x src=0x%x\n", rpdev->dst, rpdev->src);
    ret = rpmsg_send(rpdev->ept, "hello-hal", 9);
    pr_info("rpmsg_test: send ret=%d\n", ret);
    return 0;
}
static void rpmsg_test_remove(struct rpmsg_device *rpdev) { pr_info("rpmsg_test: remove\n"); }
static struct rpmsg_device_id rpmsg_test_id[] = { { "rpmsg-ap3-ch0" }, { } };
MODULE_DEVICE_TABLE(rpmsg, rpmsg_test_id);
static struct rpmsg_driver rpmsg_test_driver = {
    .drv.name = "rpmsg_test",
    .id_table = rpmsg_test_id,
    .probe = rpmsg_test_probe,
    .callback = rpmsg_test_cb,
    .remove = rpmsg_test_remove,
};
module_rpmsg_driver(rpmsg_test_driver);
MODULE_LICENSE("GPL");
