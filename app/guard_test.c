#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <string.h>
#define AMP_GUARD_IOC_GET_SEQ _IOR('G', 1, unsigned int)
int main(void)
{
    int fd = open("/dev/amp_guard", O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    write(fd, "25 28", 5);
    for (int i = 0; i < 5; i++) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        if (poll(&pfd, 1, 3000) > 0) {
            char buf[160];
            int n = read(fd, buf, sizeof(buf) - 1);
            if (n > 0) { buf[n] = 0; printf("read: %s", buf); }
            unsigned int seq = 0;
            ioctl(fd, AMP_GUARD_IOC_GET_SEQ, &seq);
            printf("ioctl seq=%u\n", seq);
        }
        sleep(1);
    }
    close(fd);
    return 0;
}
