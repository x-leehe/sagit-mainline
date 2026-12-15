// Minimal input probe for the Mi 6 mainline chapter-1 PoC (static binary).
// Lists /dev/input/event* devices, flags multitouch-capable ones, and with
// "-w SECS" watches and prints touch events.
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MAX_DEVS 32
#define BITS_PER_LONG (8 * sizeof(unsigned long))

static int test_bit(const unsigned long *bits, int bit)
{
    return (bits[bit / BITS_PER_LONG] >> (bit % BITS_PER_LONG)) & 1UL;
}

static const char *ev_name(int type, int code)
{
    if (type == EV_ABS) {
        switch (code) {
        case ABS_MT_POSITION_X: return "ABS_MT_X";
        case ABS_MT_POSITION_Y: return "ABS_MT_Y";
        case ABS_MT_TRACKING_ID: return "ABS_MT_ID";
        case ABS_MT_PRESSURE: return "ABS_MT_PRESSURE";
        case ABS_X: return "ABS_X";
        case ABS_Y: return "ABS_Y";
        default: return "ABS";
        }
    }
    if (type == EV_KEY) {
        switch (code) {
        case BTN_TOUCH: return "BTN_TOUCH";
        case KEY_BACK: return "KEY_BACK";
        case KEY_MENU: return "KEY_MENU";
        case KEY_HOME: return "KEY_HOME";
        case KEY_POWER: return "KEY_POWER";
        case KEY_VOLUMEUP: return "KEY_VOLUMEUP";
        case KEY_VOLUMEDOWN: return "KEY_VOLUMEDOWN";
        default: return "KEY";
        }
    }
    return "EV";
}

int main(int argc, char **argv)
{
    int wait_sec = 0;
    if (argc > 2 && strcmp(argv[1], "-w") == 0)
        wait_sec = atoi(argv[2]);
    if (argc > 1 && argv[1][0] == '-') {
        if (argc <= 2)
            wait_sec = 15;
        else if (wait_sec <= 0)
            wait_sec = 15;
    }

    int fds[MAX_DEVS];
    char names[MAX_DEVS][128];
    int nfds = 0;
    for (int i = 0; i < 40 && nfds < MAX_DEVS; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0)
            continue;
        char name[128] = "?";
        char phys[128] = "";
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys);
        unsigned long absbits[(ABS_CNT / BITS_PER_LONG) + 2];
        memset(absbits, 0, sizeof(absbits));
        int mt = 0;
        if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbits)), absbits) >= 0)
            mt = test_bit(absbits, ABS_MT_POSITION_X) &&
                 test_bit(absbits, ABS_MT_POSITION_Y);
        printf("%s: name=\"%s\" phys=\"%s\"%s\n", path, name, phys,
               mt ? " [TOUCH-MT]" : "");
        if (wait_sec <= 0) {
            close(fd);
            continue;
        }
        fds[nfds] = fd;
        strncpy(names[nfds], name, sizeof(names[nfds]) - 1);
        names[nfds][sizeof(names[nfds]) - 1] = '\0';
        nfds++;
    }
    if (wait_sec <= 0) {
        printf("usage: evprobe [-w SECS]\n");
        return 0;
    }
    if (nfds == 0) {
        printf("no input devices\n");
        return 1;
    }
    printf("watching input for %d s...\n", wait_sec);
    fflush(stdout);

    for (int tick = 0; tick < wait_sec * 10; tick++) {
        struct pollfd pfds[MAX_DEVS];
        for (int i = 0; i < nfds; i++) {
            pfds[i].fd = fds[i];
            pfds[i].events = POLLIN;
        }
        int r = poll(pfds, nfds, 100);
        if (r <= 0)
            continue;
        for (int i = 0; i < nfds; i++) {
            if (!(pfds[i].revents & POLLIN))
                continue;
            struct input_event ev;
            while (read(fds[i], &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
                if (ev.type == EV_ABS || ev.type == EV_KEY) {
                    const char *n = ev_name(ev.type, ev.code);
                    if (ev.type == EV_KEY && strcmp(n, "KEY") == 0)
                        printf("[%s] KEY_%u=%d\n", names[i], ev.code, ev.value);
                    else
                        printf("[%s] %s=%d\n", names[i], n, ev.value);
                    fflush(stdout);
                }
            }
        }
    }
    for (int i = 0; i < nfds; i++)
        close(fds[i]);
    return 0;
}
