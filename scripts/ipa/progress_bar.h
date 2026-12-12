/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LINARIUM_PROGRESS_BAR_H
#define LINARIUM_PROGRESS_BAR_H

/* Draws a bar on the guest framebuffer and reports the same fraction on the
 * console, as "LINARIUM_PROGRESS <fraction> <label>". */
void linarium_show(const char *label, double fraction);

#endif
