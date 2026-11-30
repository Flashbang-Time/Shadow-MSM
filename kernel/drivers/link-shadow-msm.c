// SPDX-License-Identifier: GPL-3.0-only
/* Exclusive command-only Pico transport. No MMC probing, DMA, DAT pins or NAND. */
#include "shadow_link_uapi.h"
#include <linux/bitops.h>
#include <linux/build_bug.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/shadow_msm_trace.h>
#include <linux/uaccess.h>
#define SDCC 0x50000000U
#define CLK 0x80000000U
#define POWER 0x00
#define CLOCK 0x04
#define ARG 0x08
#define CMD 0x0c
#define RESP 0x14
#define STATUS 0x34
#define CLEAR 0x38
#define TIMEOUT BIT(2)
#define CRCFAIL BIT(0)
/* Exact AMSS table entry 0 at file 0x00d9e4d8, rate label 144. Same
 * selector 0 as entry 1 (label 400). Wire rate still needs measurement.
 * SHA256 a57b673025a47c0f7181ce4b20db251849f3774e328d35e061b5a4d927fa33d2. */
#define IDENT_MD 0x0001ff7aU
#define IDENT_NS 0xff7b0100U
static void __iomem *base, *clock;
static DEFINE_MUTEX(link_mutex);
static bool opened, ready, saved;
static u32 saved_md, saved_ns, saved_gate;
/* Preserve the failing transaction before CLEAR/stop_link destroys evidence. */
static u32 last_op, last_arg, last_status, last_body;
static const char *last_failure_stage;
static u32 reported_op, reported_arg, reported_status, reported_body;
static int reported_error;
static void report_failure(const char *stage, int error)
{
    if (stage == last_failure_stage && error == reported_error &&
        last_op == reported_op && last_arg == reported_arg &&
        last_status == reported_status && last_body == reported_body)
        return;
    pr_warn_ratelimited("shadow-link: %s failed err=%d CMD%u arg=%08x status=%08x resp=%08x\n",
            stage, error, last_op, last_arg, last_status, last_body);
    last_failure_stage = stage;
    reported_error = error;
    reported_op = last_op;
    reported_arg = last_arg;
    reported_status = last_status;
    reported_body = last_body;
}
static u32 rd(u32 reg) { return readl(base + reg); }
static void wr(u32 reg, u32 value)
{
    writel(value, base + reg);
    wmb(); /* ARM926 write-buffer drain before the elapsed settling interval. */
    /* Hardware-tested conservative settling, not only an ARM MMIO barrier. */
    udelay(100);
    shadow_msm_watchdog_service();
}
static void gate(u32 value)
{
    u32 g = readl(clock + 4);
    writel((g & ~BIT(8)) | (value & BIT(8)), clock + 4);
    wmb();
}
static void stop_link(void)
{
    ready = false;
    wr(CMD, 0);
    wr(0x2c, 0);
    wr(CLEAR, 0x7ff);
    wr(CLOCK, 0);
    wr(POWER, 0);
    if (saved) {
        gate(BIT(8));
        writel(saved_md, clock + 0xf4);
        writel(saved_ns, clock + 0xf8);
        gate(saved_gate);
        saved = false;
    }
}
static int command(u32 op, u32 arg, bool response, bool crc, u32 *body)
{
    unsigned long end = jiffies + msecs_to_jiffies(50);
    u32 status, terminal = response ? BIT(6) : BIT(7), polls = 0;
    wr(CMD, 0);
    wr(0x2c, 0);
    wr(CLEAR, 0x7ff);
    wr(ARG, arg);
    wr(CMD, op | BIT(10) | (response ? BIT(6) : 0));
    do {
        status = rd(STATUS);
        if (status & TIMEOUT)
            break;
        if (status & (terminal | CRCFAIL))
            break;
        shadow_msm_watchdog_service();
        cpu_relax();
    } while (!time_after(jiffies, end) && ++polls < 1000000U);
    last_op = op;
    last_arg = arg;
    last_status = status;
    last_body = rd(RESP);
    if (body)
        *body = last_body;
    wr(CLEAR, status & 0x7ff);
    wr(CMD, 0);
    if (status & TIMEOUT)
        return -ETIMEDOUT;
    if (crc && (status & CRCFAIL))
        return -EILSEQ;
    if (!(status & (terminal | (!crc && response ? CRCFAIL : 0))))
        return -ETIMEDOUT;
    return 0;
}
static int byte_access(u32 address, bool write, u8 *value)
{
    u32 body = 0, arg = (write ? BIT(31) : 0) | (address << 9) | (write ? *value : 0);
    int ret = command(52, arg, true, true, &body);
    if (ret)
        return ret;
    if (body & 0xcb00U)
        return -EIO; /* Defined R5 error bits; state bits excluded. */
    if (write && (u8)body != *value)
        return -EIO;
    *value = (u8)body;
    return 0;
}
static int initialize(void)
{
    static const u8 pins[] = {31, 30, 32, 99, 100, 101};
    static const u8 funcs[] = {3, 3, 3, 1, 1, 1};
    static const u32 offs[] = {0xab8, 0xabc, 0xadc};
    static const u32 masks[] = {0xff000000, 0xf, 0xfff000};
    static const u32 vals[] = {0x17000000, 7, 0x777000};
    static const u32 ops[] = {0, 5, 5, 3, 7};
    static const u32 args[] = {0, 0, 0x00300000, 0, 0x00010000};
    static const u32 expected[] = {0, 0x10300000, 0x90300000, 0x00010700, 0x00000900};
    u32 body;
    int ret;
    unsigned int i;
    u8 value;
    const char *stage = "clock source readback";
    if (saved)
        stop_link();
    saved_md = readl(clock + 0xf4);
    saved_ns = readl(clock + 0xf8);
    saved_gate = readl(clock + 4);
    saved = true;
    for (i = 0; i < ARRAY_SIZE(pins); i++) {
        writel(pins[i], clock + 0x920);
        wmb();
        writel(funcs[i] << 2, clock + 0x924);
        wmb();
    }
    for (i = 0; i < ARRAY_SIZE(offs); i++)
        writel((readl(clock + offs[i]) & ~masks[i]) | vals[i], clock + offs[i]);
    /* Follow the successful native probe's complete initial power sequence,
     * including its original source, before applying the recovered slow entry. */
    writel(0x0002fff0, clock + 0xf4);
    writel(0xfff20114, clock + 0xf8);
    writel(readl(clock + 4) & ~(BIT(7) | BIT(8)), clock + 4);
    wmb();
    wr(CMD, 0);
    wr(0x2c, 0);
    wr(CLEAR, 0x7ff);
    wr(0x3c, 0);
    wr(0x40, 0);
    wr(POWER, 0);
    wr(CLOCK, 0);
    wr(CLOCK, 0x9113);
    stage = "initialization";
    wr(POWER, 2);
    msleep(2);
    wr(POWER, 3);
    msleep(2);
    /* Gate source 8 only; preserve interface gate 7 and unrelated clock bits. */
    wr(CLOCK, 0);
    gate(BIT(8));
    udelay(125);
    writel(IDENT_MD, clock + 0xf4);
    writel(IDENT_NS, clock + 0xf8);
    gate(0);
    udelay(125);
    if (readl(clock + 0xf4) != IDENT_MD || readl(clock + 0xf8) != IDENT_NS) {
        ret = -EIO;
        goto fail;
    }
    wr(CLOCK, 0x9113);
    for (i = 0; i < ARRAY_SIZE(ops); i++) {
        ret = command(ops[i], args[i], i != 0, i >= 3, &body);
        if (ret || (i && body != expected[i])) {
            if (!ret)
                ret = -EPROTO;
            goto fail;
        }
    }
    stage = "identity";
    for (i = 0; i < 3; i++) {
        static const u8 hello[] = {'S', 'M', 1};
        value = 0;
        ret = byte_access(0xf0 + i, false, &value);
        if (ret || value != hello[i]) {
            if (!ret)
                ret = -EPROTO;
            goto fail;
        }
    }
    ready = true;
    if (last_failure_stage) {
        pr_info("shadow-link: recovered; CMD52 identity SM/v1 verified\n");
        last_failure_stage = NULL;
    }
    return 0;
fail:
    report_failure(stage, ret);
    stop_link();
    return ret;
}
static int link_open(struct inode *inode, struct file *file)
{
    int ret = 0;
    mutex_lock(&link_mutex);
    if (opened)
        ret = -EBUSY;
    else
        opened = true;
    mutex_unlock(&link_mutex);
    return ret;
}
static int link_release(struct inode *inode, struct file *file)
{
    mutex_lock(&link_mutex);
    if (saved)
        stop_link();
    opened = false;
    mutex_unlock(&link_mutex);
    return 0;
}
static long link_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct shadow_reg_xfer x;
    int ret = 0;
    if (cmd != SHADOW_LINK_RESET_IOCTL && cmd != SHADOW_LINK_XFER_IOCTL)
        return -ENOTTY;
    if (cmd == SHADOW_LINK_XFER_IOCTL) {
        if (copy_from_user(&x, (void __user *)arg, sizeof(x)))
            return -EFAULT;
        if (!x.count || x.count > SHADOW_XFER_MAX || (x.flags & ~3U) || x.address < 0xf0 ||
            x.address > 0x11f || ((x.flags & 2U) && x.count > 0x120 - x.address))
            return -EINVAL;
        x.completed = 0;
    }
    if (mutex_lock_interruptible(&link_mutex))
        return -ERESTARTSYS;
    if (cmd == SHADOW_LINK_RESET_IOCTL)
        ret = initialize();
    else if (!ready)
        ret = -ENODEV;
    else
        for (; x.completed < x.count; x.completed++) {
            ret = byte_access(x.address + ((x.flags & 2U) ? x.completed : 0), x.flags & 1U,
                              &x.data[x.completed]);
            if (ret) {
                report_failure("register transfer", ret);
                ready = false;
                break;
            }
            cond_resched();
        }
    mutex_unlock(&link_mutex);
    if (cmd == SHADOW_LINK_XFER_IOCTL && copy_to_user((void __user *)arg, &x, sizeof(x)))
        return -EFAULT;
    return ret;
}
static const struct file_operations link_fops = {.owner = THIS_MODULE,
                                                 .open = link_open,
                                                 .release = link_release,
                                                 .unlocked_ioctl = link_ioctl,
                                                 .llseek = no_llseek};
static struct miscdevice link_device = {
    .minor = MISC_DYNAMIC_MINOR, .name = "shadow-link", .fops = &link_fops, .mode = 0600};
static int __init shadow_link_init(void)
{
    int ret;
    BUILD_BUG_ON(sizeof(struct shadow_reg_xfer) != 112);
    base = ioremap(SDCC, 0x1000);
    clock = ioremap(CLK, 0x1000);
    if (!base || !clock) {
        ret = -ENOMEM;
        goto fail;
    }
    ret = misc_register(&link_device);
    if (!ret) {
        pr_info("shadow-link: exclusive CMD52 transport at /dev/shadow-link; OEM144 source (wire rate unmeasured)\n");
        return 0;
    }
fail:
    if (base)
        iounmap(base);
    if (clock)
        iounmap(clock);
    return ret;
}
device_initcall(shadow_link_init);
MODULE_LICENSE("GPL");
