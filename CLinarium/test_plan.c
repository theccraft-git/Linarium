/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "linarium.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void expect(int cond, const char* what) {
    if (!cond) {
        fprintf(stderr, "fail: %s\n", what);
        failures++;
    }
}

int main(void) {
    char cmd[512];
    char err[512];
    LinariumPlan plan;
    LinariumPlan linux_only;

    expect(ivm_default_command_line(cmd, sizeof cmd, NULL, NULL, NULL, 120) == 0, "default line");
    expect(strstr(cmd, "init=/sbin/ivm-init") != NULL, "init");
    expect(strstr(cmd, "androidboot.") == NULL, "not android");

    memset(&plan, 0, sizeof plan);
    plan.kernel_path = "Image";
    plan.initrd_path = "ivm.cpio";
    plan.command_line = cmd;
    plan.memory_mib = 6144;
    plan.processor_count = 4;
    expect(ivm_guest_validate(&plan, err, sizeof err) == 0, "ivm plan");
    expect(linarium_plan_validate(&plan, err, sizeof err) == 0, "linux plan");

    plan.memory_mib = 2048;
    expect(ivm_guest_validate(&plan, err, sizeof err) == 1, "low memory warns");
    expect(strstr(err, "4096") != NULL, "warning text");

    plan.memory_mib = 6144;
    plan.command_line = "androidboot.hardware=qcom init=/init";
    expect(linarium_plan_validate(&plan, err, sizeof err) == -1, "reject android");
    expect(ivm_guest_validate(&plan, err, sizeof err) == -1, "ivm rejects android");

    linux_only = plan;
    linux_only.command_line = "quiet init=/sbin/init";
    linux_only.memory_mib = 2048;
    linux_only.processor_count = 2;
    expect(linarium_plan_validate(&linux_only, err, sizeof err) == 1, "plain linux warns");
    expect(ivm_guest_validate(&linux_only, err, sizeof err) == -1, "plain linux is not iVM");

    plan.command_line = "init=/sbin/ivm-init ivm.fb=/dev/fb0 ivm.refresh=120";
    expect(ivm_guest_validate(&plan, err, sizeof err) == -1, "scanout required");

    plan.command_line = cmd;
    plan.processor_count = 0;
    expect(linarium_plan_validate(&plan, err, sizeof err) == -1, "cores");

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    puts("ok");
    return 0;
}
