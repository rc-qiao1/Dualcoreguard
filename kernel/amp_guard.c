#include <linux/module.h>
#include <linux/rpmsg.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/sched.h>
#include "guard_proto.h"

static struct rpmsg_device *g_rpdev;
static dev_t g_devno;
static struct cdev g_cdev;
static struct class *g_class;
static DEFINE_MUTEX(g_lock);
static DECLARE_WAIT_QUEUE_HEAD(g_wq);
static struct guard_status_payload g_status;
static int g_have_status;
static uint32_t g_status_seq;
static uint16_t g_tx_seq = 300;

static int amp_guard_cb(struct rpmsg_device *rpdev, void *data, int len, void *priv, u32 src)
{
    uint8_t type, plen;
    uint16_t seq;
    const uint8_t *pl;
    if (guard_frame_unpack(data, len, &type, &seq, &pl, &plen) != 0)
        return 0;
    if (type == GUARD_MSG_STATUS && plen >= sizeof(g_status)) {
        mutex_lock(&g_lock);
        memcpy(&g_status, pl, sizeof(g_status));
        g_have_status = 1;
        g_status_seq++;
        mutex_unlock(&g_lock);
        wake_up_interruptible(&g_wq);
    } else if (type == GUARD_MSG_ACK) {
        pr_info("amp_guard: ack received\n");
    }
    return 0;
}

static int amp_guard_open(struct inode *inode, struct file *file) { return 0; }
static int amp_guard_release(struct inode *inode, struct file *file) { return 0; }

static ssize_t amp_guard_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    char line[160];
    int n;
    if (*ppos > 0 && file->private_data == (void *)(uintptr_t)g_status_seq)
        return 0;
    if (wait_event_interruptible(g_wq, g_have_status))
        return -ERESTARTSYS;
    mutex_lock(&g_lock);
    n = scnprintf(line, sizeof(line),
        "tick=%u temp=%d.%dC hum=%u.%u%% state=%u modbus_fail=%u seq=%u\n",
        g_status.tick, g_status.temp_c_x10 / 10, g_status.temp_c_x10 % 10,
        g_status.humidity_x10 / 10, g_status.humidity_x10 % 10,
        g_status.state, g_status.modbus_fail, g_status_seq);
    mutex_unlock(&g_lock);
    if (count < n)
        n = count;
    if (copy_to_user(buf, line, n))
        return -EFAULT;
    *ppos = n;
    file->private_data = (void *)(uintptr_t)g_status_seq;
    return n;
}

static ssize_t amp_guard_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    char kbuf[64];
    unsigned int warn, fault;
    struct guard_config_payload cfg;
    uint8_t frame[GUARD_FRAME_MAX];
    int n;
    if (count >= sizeof(kbuf))
        return -EINVAL;
    if (copy_from_user(kbuf, buf, count))
        return -EFAULT;
    kbuf[count] = 0;
    if (sscanf(kbuf, "%u %u", &warn, &fault) != 2)
        return -EINVAL;
    if (!g_rpdev)
        return -ENODEV;
    cfg.warn_temp_c = warn;
    cfg.fault_temp_c = fault;
    cfg.version = g_tx_seq;
    n = guard_frame_pack(GUARD_MSG_CONFIG, g_tx_seq++, &cfg, sizeof(cfg), frame, sizeof(frame));
    if (rpmsg_send(g_rpdev->ept, frame, n) != 0)
        return -EIO;
    pr_info("amp_guard: config warn=%u fault=%u sent\n", warn, fault);
    return count;
}

static unsigned int amp_guard_poll(struct file *file, poll_table *wait)
{
    poll_wait(file, &g_wq, wait);
    return g_have_status ? (POLLIN | POLLRDNORM) : 0;
}

#define AMP_GUARD_IOC_MAGIC 'G'
#define AMP_GUARD_IOC_GET_SEQ _IOR(AMP_GUARD_IOC_MAGIC, 1, unsigned int)
static long amp_guard_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    if (cmd == AMP_GUARD_IOC_GET_SEQ) {
        unsigned int seq = g_status_seq;
        if (copy_to_user((void __user *)arg, &seq, sizeof(seq)))
            return -EFAULT;
        return 0;
    }
    return -ENOTTY;
}
static const struct file_operations amp_guard_fops = {
    .owner = THIS_MODULE,
    .open = amp_guard_open,
    .release = amp_guard_release,
    .read = amp_guard_read,
    .write = amp_guard_write,
    .poll = amp_guard_poll,
    .unlocked_ioctl = amp_guard_ioctl,
};

static int amp_guard_probe(struct rpmsg_device *rpdev)
{
    int ret;
    g_rpdev = rpdev;
    ret = alloc_chrdev_region(&g_devno, 0, 1, "amp_guard");
    if (ret) return ret;
    cdev_init(&g_cdev, &amp_guard_fops);
    ret = cdev_add(&g_cdev, g_devno, 1);
    if (ret) goto err_region;
    g_class = class_create(THIS_MODULE, "amp_guard");
    if (IS_ERR(g_class)) { ret = PTR_ERR(g_class); goto err_cdev; }
    device_create(g_class, NULL, g_devno, NULL, "amp_guard");
    pr_info("amp_guard: /dev/amp_guard ready major=%d\n", MAJOR(g_devno));
    return 0;
err_cdev:
    cdev_del(&g_cdev);
err_region:
    unregister_chrdev_region(g_devno, 1);
    return ret;
}

static void amp_guard_remove(struct rpmsg_device *rpdev)
{
    device_destroy(g_class, g_devno);
    class_destroy(g_class);
    cdev_del(&g_cdev);
    unregister_chrdev_region(g_devno, 1);
    g_rpdev = NULL;
    pr_info("amp_guard: remove\n");
}

static struct rpmsg_device_id amp_guard_id[] = { { "rpmsg-ap3-ch0" }, { } };
MODULE_DEVICE_TABLE(rpmsg, amp_guard_id);
static struct rpmsg_driver amp_guard_driver = {
    .drv.name = "amp_guard",
    .id_table = amp_guard_id,
    .probe = amp_guard_probe,
    .callback = amp_guard_cb,
    .remove = amp_guard_remove,
};
module_rpmsg_driver(amp_guard_driver);
MODULE_LICENSE("GPL");
