/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LINARIUM_H
#define LINARIUM_H

#include <stddef.h>
#include <stdint.h>

/* Andarium's loader flavour is 1 (Android). Linarium's is a Linux kernel. */
#define LINARIUM_FLAVOR_ANDROID 1u
#define LINARIUM_FLAVOR_LINUX 2u

typedef struct LinariumPlan {
    const char* kernel_path;
    const char* initrd_path;
    const char* command_line;
    uint32_t memory_mib;
    uint32_t processor_count;
} LinariumPlan;

/*
 * 0 the plan can boot, 1 it can boot and err explains a limit, -1 rejected.
 * err may be NULL. A Linux plan has a kernel, an initrd and init=, and it is
 * not an Android boot.
 */
int linarium_plan_validate(const LinariumPlan* plan, char* err, size_t err_cap);

/* Same, and the guest is iVM: ivm-init, a scanout, a framebuffer, a refresh rate. */
int ivm_guest_validate(const LinariumPlan* plan, char* err, size_t err_cap);

/* The command line iVM boots. 0 written, -1 if it does not fit. */
int ivm_default_command_line(char* buf, size_t cap, const char* home, const char* scanout, const char* framebuffer,
                             unsigned refresh_hz);

#endif
