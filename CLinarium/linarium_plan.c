/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "linarium.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char* err, size_t cap, const char* msg) {
    if (!err || cap == 0) return;
    snprintf(err, cap, "%s", msg);
}

static int bad(char* err, size_t cap, const char* msg) {
    set_err(err, cap, msg);
    return -1;
}

int linarium_plan_validate(const LinariumPlan* plan, char* err, size_t err_cap) {
    int warning = 0;
    if (err && err_cap) err[0] = 0;
    if (!plan) return bad(err, err_cap, "missing plan");
    if (!plan->kernel_path || !plan->kernel_path[0]) return bad(err, err_cap, "missing kernel");
    if (!plan->initrd_path || !plan->initrd_path[0]) return bad(err, err_cap, "missing initrd");
    if (!plan->command_line || !plan->command_line[0]) return bad(err, err_cap, "missing command line");
    if (strstr(plan->command_line, "androidboot.")) return bad(err, err_cap, "Android boot command");
    if (!strstr(plan->command_line, "init=")) return bad(err, err_cap, "command line has no init=");
    if (plan->memory_mib < 1024 || plan->memory_mib > 32768)
        return bad(err, err_cap, "guest memory must be 1024..32768 MiB");
    if (plan->processor_count < 1 || plan->processor_count > 32)
        return bad(err, err_cap, "processor count must be 1..32");
    if (plan->memory_mib < 4096) {
        set_err(err, err_cap, "guest memory is under 4096 MiB; iOS needs more than a small Linux guest");
        warning = 1;
    }
    return warning;
}

static int refresh_ok(const char* command) {
    const char* p = strstr(command, "ivm.refresh=");
    char* end = NULL;
    long hz;
    if (!p) return 0;
    p += strlen("ivm.refresh=");
    hz = strtol(p, &end, 10);
    return end != p && hz >= 10 && hz <= 240;
}

int ivm_guest_validate(const LinariumPlan* plan, char* err, size_t err_cap) {
    char local[512];
    int rc = linarium_plan_validate(plan, local, sizeof local);
    if (rc < 0) {
        set_err(err, err_cap, local);
        return -1;
    }
    if (!strstr(plan->command_line, "init=/sbin/ivm-init"))
        return bad(err, err_cap, "iVM boots init=/sbin/ivm-init");
    if (!strstr(plan->command_line, "ivm.scanout=")) return bad(err, err_cap, "missing ivm.scanout=");
    if (!strstr(plan->command_line, "ivm.fb=")) return bad(err, err_cap, "missing ivm.fb=");
    if (!refresh_ok(plan->command_line)) return bad(err, err_cap, "ivm.refresh must be 10..240");
    if (rc > 0) set_err(err, err_cap, local);
    else if (err && err_cap) err[0] = 0;
    return rc;
}

int ivm_default_command_line(char* buf, size_t cap, const char* home, const char* scanout, const char* framebuffer,
                             unsigned refresh_hz) {
    int n;
    if (!buf || cap == 0) return -1;
    if (!home || !home[0]) home = "/var/ivm";
    if (!scanout || !scanout[0]) scanout = "/run/ivm/scanout";
    if (!framebuffer || !framebuffer[0]) framebuffer = "/dev/fb0";
    if (strchr(home, ' ') || strchr(scanout, ' ') || strchr(framebuffer, ' ')) return -1;
    if (refresh_hz < 10 || refresh_hz > 240) refresh_hz = 120;
    n = snprintf(buf, cap, "quiet loglevel=3 console=hvc0 init=/sbin/ivm-init ivm.home=%s ivm.scanout=%s ivm.fb=%s ivm.refresh=%u",
                 home, scanout, framebuffer, refresh_hz);
    if (n < 0 || (size_t)n >= cap) {
        buf[0] = 0;
        return -1;
    }
    return 0;
}
