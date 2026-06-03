#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/uaccess.h>

#define DEVICE_NAME "fh_gpio_lab"
#define GPIO_LAB_MAJOR 246
#define GPIO_LAB_MINOR 0

/*
 * 课堂资料里的对应关系：
 * 按键输入：GPIO24、GPIO25
 * LED输出：GPIO43、GPIO44、GPIO52、GPIO53
 */
#define KEY1_GPIO 24
#define KEY2_GPIO 25

static int key_gpios[] = {24, 25};
static int led_gpios[] = {43, 44, 52, 53};

/*
 * 多数开发板按键是低电平有效：没按=1，按下=0。
 * 如果你测试发现相反，加载模块时可以加 active_low_key=0。
 */
static int active_low_key = 1;
module_param(active_low_key, int, 0644);
MODULE_PARM_DESC(active_low_key, "1 means key pressed is low level");

/*
 * LED可能高电平亮，也可能低电平亮。
 * 默认先按高电平亮处理；如果发现反了，重新insmod时加 led_active_low=1。
 */
static int led_active_low = 0;
module_param(led_active_low, int, 0644);
MODULE_PARM_DESC(led_active_low, "1 means led on is low level");

static dev_t devno;
static struct cdev gpio_cdev;

struct pinmux_item {
    int gpio;
    unsigned long reg;
};

/*
 * 这些寄存器来自FH8862 PINMUX资料。
 * 对这些脚来说，把BITS[27:24]配置为1，就切到GPIO功能。
 */
static struct pinmux_item pinmux_items[] = {
    {24, 0x04020134},
    {25, 0x04020138},
    {43, 0x04020068},
    {44, 0x0402006c},
    {52, 0x04020098},
    {53, 0x0402009c},
};

static void set_pinmux_to_gpio(unsigned long reg, int gpio)
{
    void __iomem *addr;
    unsigned int val;

    addr = ioremap(reg, 4);
    if (!addr) {
        printk(KERN_ERR "fh_gpio_lab: ioremap GPIO%d reg 0x%lx failed\n",
               gpio, reg);
        return;
    }

    val = readl(addr);
    val &= ~(0xf << 24);
    val |= (0x1 << 24);
    writel(val, addr);

    printk(KERN_INFO "fh_gpio_lab: GPIO%d pinmux reg=0x%lx val=0x%x\n",
           gpio, reg, val);

    iounmap(addr);
}

static int led_level_from_logic(int on)
{
    if (led_active_low)
        return on ? 0 : 1;

    return on ? 1 : 0;
}

static int is_known_led_gpio(int gpio)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(led_gpios); i++) {
        if (led_gpios[i] == gpio)
            return 1;
    }

    return 0;
}

static void set_led_logic(int gpio, int on)
{
    gpio_set_value(gpio, led_level_from_logic(on));
}

static int gpio_lab_open(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "fh_gpio_lab: open\n");
    return 0;
}

static int gpio_lab_release(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "fh_gpio_lab: release\n");
    return 0;
}

/*
 * 应用层read()会读到一个int位图：
 * bit0 = GPIO24按键，1表示按下
 * bit1 = GPIO25按键，1表示按下
 */
static ssize_t gpio_lab_read(struct file *file,
                             char __user *buf,
                             size_t count,
                             loff_t *ppos)
{
    int i;
    int mask = 0;

    if (count < sizeof(mask))
        return -EINVAL;

    msleep(10);

    for (i = 0; i < ARRAY_SIZE(key_gpios); i++) {
        int raw = gpio_get_value(key_gpios[i]);
        int pressed = active_low_key ? !raw : !!raw;

        if (pressed)
            mask |= (1 << i);
    }

    if (copy_to_user(buf, &mask, sizeof(mask)))
        return -EFAULT;

    return sizeof(mask);
}

/*
 * 为了方便新手调试，这里用write字符串控制LED：
 *   echo "43 1" > /dev/fh_gpio_lab   点亮GPIO43对应LED
 *   echo "43 0" > /dev/fh_gpio_lab   熄灭GPIO43对应LED
 */
static ssize_t gpio_lab_write(struct file *file,
                              const char __user *buf,
                              size_t count,
                              loff_t *ppos)
{
    char kbuf[32];
    int gpio;
    int on;

    if (count >= sizeof(kbuf))
        return -EINVAL;

    if (copy_from_user(kbuf, buf, count))
        return -EFAULT;

    kbuf[count] = '\0';

    if (sscanf(kbuf, "%d %d", &gpio, &on) != 2)
        return -EINVAL;

    if (!is_known_led_gpio(gpio)) {
        printk(KERN_ERR "fh_gpio_lab: GPIO%d is not a lab LED gpio\n", gpio);
        return -EINVAL;
    }

    set_led_logic(gpio, !!on);
    printk(KERN_INFO "fh_gpio_lab: set GPIO%d led %s\n",
           gpio, on ? "on" : "off");

    return count;
}

static struct file_operations gpio_lab_fops = {
    .owner = THIS_MODULE,
    .open = gpio_lab_open,
    .read = gpio_lab_read,
    .write = gpio_lab_write,
    .release = gpio_lab_release,
};

static int request_key_gpios(void)
{
    int i;
    int ret;

    for (i = 0; i < ARRAY_SIZE(key_gpios); i++) {
        ret = gpio_request(key_gpios[i], "fh_lab_key");
        if (ret < 0) {
            printk(KERN_ERR "fh_gpio_lab: request key GPIO%d failed: %d\n",
                   key_gpios[i], ret);
            return ret;
        }

        ret = gpio_direction_input(key_gpios[i]);
        if (ret < 0) {
            printk(KERN_ERR "fh_gpio_lab: set key GPIO%d input failed: %d\n",
                   key_gpios[i], ret);
            return ret;
        }
    }

    return 0;
}

static int request_led_gpios(void)
{
    int i;
    int ret;

    for (i = 0; i < ARRAY_SIZE(led_gpios); i++) {
        ret = gpio_request(led_gpios[i], "fh_lab_led");
        if (ret < 0) {
            printk(KERN_ERR "fh_gpio_lab: request led GPIO%d failed: %d\n",
                   led_gpios[i], ret);
            return ret;
        }

        ret = gpio_direction_output(led_gpios[i], led_level_from_logic(0));
        if (ret < 0) {
            printk(KERN_ERR "fh_gpio_lab: set led GPIO%d output failed: %d\n",
                   led_gpios[i], ret);
            return ret;
        }
    }

    return 0;
}

static void free_all_gpios(void)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(led_gpios); i++) {
        set_led_logic(led_gpios[i], 0);
        gpio_free(led_gpios[i]);
    }

    for (i = 0; i < ARRAY_SIZE(key_gpios); i++)
        gpio_free(key_gpios[i]);
}

static int __init gpio_lab_init(void)
{
    int i;
    int ret;

    printk(KERN_INFO "fh_gpio_lab: init\n");

    for (i = 0; i < ARRAY_SIZE(pinmux_items); i++)
        set_pinmux_to_gpio(pinmux_items[i].reg, pinmux_items[i].gpio);

    devno = MKDEV(GPIO_LAB_MAJOR, GPIO_LAB_MINOR);
    ret = register_chrdev_region(devno, 1, DEVICE_NAME);
    if (ret < 0) {
        printk(KERN_ERR "fh_gpio_lab: register chrdev failed: %d\n", ret);
        return ret;
    }

    cdev_init(&gpio_cdev, &gpio_lab_fops);
    gpio_cdev.owner = THIS_MODULE;

    ret = cdev_add(&gpio_cdev, devno, 1);
    if (ret < 0) {
        unregister_chrdev_region(devno, 1);
        return ret;
    }

    ret = request_key_gpios();
    if (ret < 0)
        goto err;

    ret = request_led_gpios();
    if (ret < 0)
        goto err;

    printk(KERN_INFO "fh_gpio_lab: loaded. mknod /dev/%s c %d %d\n",
           DEVICE_NAME, GPIO_LAB_MAJOR, GPIO_LAB_MINOR);
    return 0;

err:
    free_all_gpios();
    cdev_del(&gpio_cdev);
    unregister_chrdev_region(devno, 1);
    return ret;
}

static void __exit gpio_lab_exit(void)
{
    printk(KERN_INFO "fh_gpio_lab: exit\n");
    free_all_gpios();
    cdev_del(&gpio_cdev);
    unregister_chrdev_region(devno, 1);
}

module_init(gpio_lab_init);
module_exit(gpio_lab_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("student");
MODULE_DESCRIPTION("FH8862 GPIO key and LED lab driver");
