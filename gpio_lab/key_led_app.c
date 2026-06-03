#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define DEV_PATH "/dev/fh_gpio_lab"

#define KEY1_MASK (1 << 0)
#define KEY2_MASK (1 << 1)

static int set_led(int fd, int gpio, int on)
{
    char cmd[32];
    int len;

    len = snprintf(cmd, sizeof(cmd), "%d %d", gpio, on ? 1 : 0);
    if (write(fd, cmd, len) != len) {
        perror("write led command failed");
        return -1;
    }

    return 0;
}

int main(void)
{
    int fd;
    int key_mask = 0;
    int last_key_mask = 0;
    int led43_on = 0;
    int led44_on = 0;

    fd = open(DEV_PATH, O_RDWR);
    if (fd < 0) {
        perror("open " DEV_PATH " failed");
        return 1;
    }

    printf("GPIO lab app started\n");
    printf("GPIO24 key toggles GPIO43 LED\n");
    printf("GPIO25 key toggles GPIO44 LED\n");
    printf("Press Ctrl+C to stop\n");

    set_led(fd, 43, 0);
    set_led(fd, 44, 0);

    while (1) {
        int ret;
        int key1_pressed;
        int key2_pressed;

        ret = read(fd, &key_mask, sizeof(key_mask));
        if (ret != sizeof(key_mask)) {
            perror("read key state failed");
            usleep(100 * 1000);
            continue;
        }

        key1_pressed = (key_mask & KEY1_MASK) && !(last_key_mask & KEY1_MASK);
        key2_pressed = (key_mask & KEY2_MASK) && !(last_key_mask & KEY2_MASK);

        if (key1_pressed) {
            led43_on = !led43_on;
            set_led(fd, 43, led43_on);
            printf("GPIO24 pressed, GPIO43 LED %s\n", led43_on ? "on" : "off");
            usleep(200 * 1000);
        }

        if (key2_pressed) {
            led44_on = !led44_on;
            set_led(fd, 44, led44_on);
            printf("GPIO25 pressed, GPIO44 LED %s\n", led44_on ? "on" : "off");
            usleep(200 * 1000);
        }

        last_key_mask = key_mask;
        usleep(50 * 1000);
    }

    close(fd);
    return 0;
}
