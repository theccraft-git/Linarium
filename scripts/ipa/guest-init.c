/* SPDX-License-Identifier: GPL-2.0-or-later */
/* PID 1. Fetches the iOS root from Apple when it is missing, then keeps iLinux running. */
#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <net/route.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "progress_bar.h"

static void say(const char *line) {
    fprintf(stderr, "Linarium: %s\n", line);
}

static int run(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        execv(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

static int ifup(const char *name, const char *addr, const char *mask) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", name);
    if (ioctl(fd, SIOCGIFFLAGS, &ifr) < 0) {
        close(fd);
        return -1;
    }
    ifr.ifr_flags |= IFF_UP | IFF_RUNNING;
    if (ioctl(fd, SIOCSIFFLAGS, &ifr) < 0) {
        close(fd);
        return -1;
    }
    struct sockaddr_in *in = (struct sockaddr_in *)&ifr.ifr_addr;
    memset(in, 0, sizeof *in);
    in->sin_family = AF_INET;
    if (addr) {
        inet_pton(AF_INET, addr, &in->sin_addr);
        if (ioctl(fd, SIOCSIFADDR, &ifr) < 0) {
            close(fd);
            return -1;
        }
    }
    if (mask) {
        inet_pton(AF_INET, mask, &in->sin_addr);
        if (ioctl(fd, SIOCSIFNETMASK, &ifr) < 0) {
            close(fd);
            return -1;
        }
    }
    close(fd);
    return 0;
}

static int default_route(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    struct rtentry rt;
    memset(&rt, 0, sizeof rt);
    struct sockaddr_in *dst = (struct sockaddr_in *)&rt.rt_dst;
    struct sockaddr_in *gw = (struct sockaddr_in *)&rt.rt_gateway;
    struct sockaddr_in *gen = (struct sockaddr_in *)&rt.rt_genmask;
    dst->sin_family = AF_INET;
    gw->sin_family = AF_INET;
    gen->sin_family = AF_INET;
    inet_pton(AF_INET, "10.0.2.2", &gw->sin_addr);
    rt.rt_flags = RTF_UP | RTF_GATEWAY;
    rt.rt_dev = "eth0";
    int rc = ioctl(fd, SIOCADDRT, &rt);
    int err = errno;
    close(fd);
    if (rc < 0 && err != EEXIST) return -1;
    return 0;
}

static void network(void) {
    mkdir("/etc", 0755);
    FILE *resolv = fopen("/etc/resolv.conf", "w");
    if (resolv) {
        fputs("nameserver 10.0.2.3\n", resolv);
        fclose(resolv);
    }
    for (int i = 0; i < 30; i++) {
        ifup("lo", "127.0.0.1", "255.0.0.0");
        if (ifup("eth0", "10.0.2.15", "255.255.255.0") == 0 && default_route() == 0) return;
        sleep(1);
    }
    say("the guest network did not come up");
}

static double install_fraction(const char *step, long long a, long long b, int have_progress) {
    double base = 0, span = 0;
    if (!strcmp(step, "system")) {
        base = 0;
        span = 0.45;
        if (have_progress) return base + span * (a / 8388608000.0);
    } else if (!strcmp(step, "cryptex")) {
        base = 0.45;
        span = 0.30;
        if (have_progress) return base + span * (a / 2415919104.0);
    } else if (!strcmp(step, "cache")) {
        base = 0.75;
        span = 0.15;
    } else if (!strcmp(step, "registry")) {
        base = 0.90;
        span = 0.04;
    } else if (!strcmp(step, "data")) {
        base = 0.94;
        span = 0.05;
    } else if (!strcmp(step, "done")) {
        return 1;
    } else {
        return -1;
    }
    if (have_progress && b > 0) return base + span * ((double)a / (double)b);
    return base;
}

static int install_root(void) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        close(fds[0]);
        close(fds[1]);
        char *argv[] = {
            "/usr/bin/fwprep", "install",
            "-firmware", "/var/ivm/firmware",
            "-root", "/var/ivm/root",
            "-ikernel", "/usr/bin/ikernel",
            "-device", "iPhone14,7",
            0
        };
        execv(argv[0], argv);
        _exit(127);
    }
    close(fds[1]);
    FILE *in = fdopen(fds[0], "r");
    char line[256];
    char step[32] = "system";
    linarium_show("Installing iOS", 0);
    if (in) {
        while (fgets(line, sizeof line, in)) {
            fputs(line, stderr);
            if (!strncmp(line, "step ", 5)) {
                snprintf(step, sizeof step, "%s", line + 5);
                char *nl = strchr(step, '\n');
                if (nl) *nl = 0;
                double fraction = install_fraction(step, 0, 0, 0);
                if (fraction >= 0) linarium_show("Installing iOS", fraction);
            } else if (!strncmp(line, "progress ", 9)) {
                long long a = 0, b = 0;
                if (sscanf(line + 9, "%lld %lld", &a, &b) >= 1) {
                    double fraction = install_fraction(step, a, b, 1);
                    if (fraction >= 0) linarium_show("Installing iOS", fraction);
                }
            }
        }
        fclose(in);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        linarium_show("Installing iOS", 1);
        return 0;
    }
    return -1;
}

static void install_ios(void) {
    if (access("/var/ivm/root/sbin/launchd", F_OK) == 0) return;
    say("iOS is not installed yet; downloading it from Apple");
    linarium_show("Downloading iOS", 0);
    network();
    for (;;) {
        if (access("/var/ivm/root/sbin/launchd", F_OK) == 0) return;
        char *fetch[] = {"/usr/bin/fetch-firmware", "/var/ivm/firmware", 0};
        if (run(fetch) != 0) {
            say("the Apple download failed; retrying");
            linarium_show("Downloading iOS", 0);
            sleep(15);
            continue;
        }
        if (install_root() != 0) {
            say("preparing the iOS root failed; retrying");
            linarium_show("Installing iOS", 0);
            sleep(15);
            continue;
        }
    }
}

int main(void) {
    setvbuf(stderr, NULL, _IONBF, 0);
    install_ios();
    say("starting iLinux");
    for (;;) {
        char *argv[] = {
            "ilinux", "boot",
            "--home", "/var/ivm",
            "--fb", "/dev/fb0",
            "--input", "auto",
            0
        };
        pid_t pid = fork();
        if (pid == 0) {
            execv("/usr/bin/ilinux", argv);
            _exit(127);
        }
        if (pid > 0) {
            int status = 0;
            waitpid(pid, &status, 0);
        }
        sleep(2);
    }
}
