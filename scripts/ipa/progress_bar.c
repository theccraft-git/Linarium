/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "progress_bar.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* 8x8 glyphs, bit 7 on the left. Only the characters the status line uses. */
static const char font_index[] = " 0123456789%ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const uint8_t font[][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00},
    {0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00},
    {0x3C, 0x66, 0x06, 0x0C, 0x18, 0x30, 0x7E, 0x00},
    {0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00},
    {0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x0C, 0x00},
    {0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00},
    {0x1C, 0x30, 0x60, 0x7C, 0x66, 0x66, 0x3C, 0x00},
    {0x7E, 0x06, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00},
    {0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00},
    {0x3C, 0x66, 0x66, 0x3E, 0x06, 0x0C, 0x38, 0x00},
    {0x62, 0x66, 0x0C, 0x18, 0x30, 0x66, 0x46, 0x00},
    {0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00},
    {0x7C, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00},
    {0x3C, 0x66, 0x60, 0x60, 0x60, 0x66, 0x3C, 0x00},
    {0x78, 0x6C, 0x66, 0x66, 0x66, 0x6C, 0x78, 0x00},
    {0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x7E, 0x00},
    {0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x00},
    {0x3C, 0x66, 0x60, 0x6E, 0x66, 0x66, 0x3C, 0x00},
    {0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00},
    {0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00},
    {0x1E, 0x0C, 0x0C, 0x0C, 0x6C, 0x6C, 0x38, 0x00},
    {0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x00},
    {0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7E, 0x00},
    {0x63, 0x77, 0x7F, 0x6B, 0x63, 0x63, 0x63, 0x00},
    {0x66, 0x76, 0x7E, 0x7E, 0x6E, 0x66, 0x66, 0x00},
    {0x3C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00},
    {0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00},
    {0x3C, 0x66, 0x66, 0x66, 0x6A, 0x6C, 0x36, 0x00},
    {0x7C, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x00},
    {0x3C, 0x66, 0x60, 0x3C, 0x06, 0x66, 0x3C, 0x00},
    {0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00},
    {0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00},
    {0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x00},
    {0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00},
    {0x66, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x66, 0x00},
    {0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00},
    {0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00},
};

static int fd = -1;
static uint8_t *fb;
static size_t fb_bytes;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int last_pct = -1;
static char last_label[64];
static struct timespec last_draw;

static int glyph(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    const char *at = strchr(font_index, c);
    if (!at) return 0;
    return (int)(at - font_index);
}

static uint32_t color(uint8_t r, uint8_t g, uint8_t b) {
    uint32_t p = ((uint32_t)r << var.red.offset) | ((uint32_t)g << var.green.offset) |
                 ((uint32_t)b << var.blue.offset);
    if (var.transp.length) p |= 0xFFu << var.transp.offset;
    return p;
}

static void pixel(int x, int y, uint32_t p) {
    if (x < 0 || y < 0 || x >= (int)var.xres || y >= (int)var.yres) return;
    uint8_t *d = fb + (size_t)y * fix.line_length + (size_t)x * 4;
    memcpy(d, &p, 4);
}

static void fill(int x, int y, int w, int h, uint32_t p) {
    for (int row = 0; row < h; row++)
        for (int col = 0; col < w; col++) pixel(x + col, y + row, p);
}

static void text(int x, int y, const char *s, uint32_t fg, int scale) {
    for (int i = 0; s[i]; i++) {
        const uint8_t *g = font[glyph(s[i])];
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                if (g[row] & (0x80 >> col))
                    fill(x + col * scale, y + row * scale, scale, scale, fg);
        x += 8 * scale;
    }
}

static int text_width(const char *s, int scale) {
    return (int)strlen(s) * 8 * scale;
}

static int open_fb(void) {
    if (fb) return 0;
    fd = open("/dev/fb0", O_RDWR);
    if (fd < 0) return -1;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 ||
        var.bits_per_pixel != 32 || var.xres == 0 || var.yres == 0) {
        close(fd);
        fd = -1;
        return -1;
    }
    fb_bytes = fix.smem_len;
    if (fb_bytes < (size_t)fix.line_length * 8) {
        close(fd);
        fd = -1;
        return -1;
    }
    if (var.yres > fb_bytes / fix.line_length) var.yres = (uint32_t)(fb_bytes / fix.line_length);
    fb = mmap(0, fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fb == MAP_FAILED) {
        fb = 0;
        close(fd);
        fd = -1;
        return -1;
    }
    return 0;
}

static void paint(const char *label, double fraction) {
    if (open_fb() != 0) return;
    if (fraction < 0) fraction = 0;
    if (fraction > 1) fraction = 1;
    uint32_t bg = color(14, 16, 24);
    uint32_t track = color(42, 46, 58);
    uint32_t fillc = color(62, 207, 184);
    uint32_t fg = color(236, 238, 242);
    fill(0, 0, (int)var.xres, (int)var.yres, bg);
    int scale = var.yres >= 800 ? 3 : 2;
    char pct[8];
    snprintf(pct, sizeof pct, "%d%%", (int)(fraction * 100 + 0.5));
    int tw = text_width(label, scale);
    int pw = text_width(pct, scale);
    int bar_w = (int)var.xres * 2 / 3;
    if (bar_w < tw) bar_w = tw;
    if (bar_w > (int)var.xres - 40) bar_w = (int)var.xres - 40;
    int bar_h = 18 * scale;
    int x = ((int)var.xres - bar_w) / 2;
    int y = ((int)var.yres - bar_h) / 2;
    text(x, y - 16 * scale, label, fg, scale);
    fill(x, y, bar_w, bar_h, track);
    fill(x, y, (int)(bar_w * fraction), bar_h, fillc);
    text(x + (bar_w - pw) / 2, y + bar_h + 6 * scale, pct, fg, scale);
    /* A stripe along the bottom stays visible when a panel covers the middle. */
    int stripe = bar_h;
    if (stripe < 24) stripe = 24;
    if (stripe > (int)var.yres) stripe = (int)var.yres;
    fill(0, (int)var.yres - stripe, (int)(var.xres * fraction), stripe, fillc);
    msync(fb, fb_bytes, MS_SYNC);
    ioctl(fd, FBIOPAN_DISPLAY, &var);
}

static void report(const char *label, double fraction) {
    char line[128];
    int n = snprintf(line, sizeof line, "LINARIUM_PROGRESS %.4f %s\n", fraction, label);
    if (n < 0) return;
    if (n >= (int)sizeof line) n = (int)sizeof line - 1;
    /* stderr, the console, and UML's serial line. The host reads ssl0,
     * which is ttyS0, and may not be the same device as stderr. */
    static const char *const ports[] = {"/dev/ttyS0", "/dev/console", "/dev/tty0"};
    fputs(line, stderr);
    for (size_t i = 0; i < sizeof ports / sizeof ports[0]; i++) {
        int fd = open(ports[i], O_WRONLY | O_NOCTTY | O_NONBLOCK);
        if (fd < 0) continue;
        if (write(fd, line, (size_t)n) < 0) {}
        close(fd);
    }
}

void linarium_show(const char *label, double fraction) {
    if (!label) label = "";
    if (fraction < 0) fraction = 0;
    if (fraction > 1) fraction = 1;
    int pct = (int)(fraction * 100 + 0.5);
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long elapsed = (now.tv_sec - last_draw.tv_sec) * 1000 + (now.tv_nsec - last_draw.tv_nsec) / 1000000;
    int same = pct == last_pct && strcmp(label, last_label) == 0;
    if (same && elapsed < 200 && last_pct >= 0) return;
    last_pct = pct;
    snprintf(last_label, sizeof last_label, "%s", label);
    last_draw = now;
    paint(label, fraction);
    report(label, fraction);
}
