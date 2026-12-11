/* SPDX-License-Identifier: GPL-2.0-or-later */
/* PID 1 for the Linux guest. Starts iLinux and keeps the kernel up if it exits. */
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void) {
    for (;;) {
        pid_t pid = fork();
        if (pid == 0) {
            char *argv[] = {
                "ilinux", "boot",
                "--home", "/var/ivm",
                "--fb", "/dev/fb0",
                "--input", "auto",
                0
            };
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
