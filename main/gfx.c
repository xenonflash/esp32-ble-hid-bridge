#include "gfx.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#include "lcd.h"
#include "font8x8.h"

#define STRIP_ROWS 24
#define CX_F 120.0f
#define CY_F 120.0f
#define DEG2RAD 0.01745329252f

// One strip of pixels in panel byte order; also the max height of a single text/icon blit.
static uint16_t s_strip[LCD_W * STRIP_ROWS];

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

void gfx_fill(int x, int y, int w, int h, uint16_t color)
{
    int x0 = imax(x, 0);
    int y0 = imax(y, 0);
    int x1 = imin(x + w, LCD_W);
    int y1 = imin(y + h, LCD_H);
    int wc = x1 - x0;
    int hc = y1 - y0;
    if (wc <= 0 || hc <= 0) {
        return;
    }
    for (int row = 0; row < hc; row += STRIP_ROWS) {
        int rows = imin(STRIP_ROWS, hc - row);
        int n = wc * rows;
        for (int i = 0; i < n; i++) {
            s_strip[i] = color;
        }
        lcd_blit(x0, y0 + row, wc, rows, s_strip);
    }
}

void gfx_clear(uint16_t color)
{
    gfx_fill(0, 0, LCD_W, LCD_H, color);
}

void gfx_frame(int x, int y, int w, int h, int t, uint16_t color)
{
    gfx_fill(x, y, w, t, color);
    gfx_fill(x, y + h - t, w, t, color);
    gfx_fill(x, y, t, h, color);
    gfx_fill(x + w - t, y, t, h, color);
}

static const uint8_t *glyph_for(char c)
{
    unsigned char u = (unsigned char)c;
    if (u < 0x20 || u > 0x7E) {
        u = '?';
    }
    return s_font8x8[u - 0x20];
}

void gfx_text(int x, int y, const char *s, int n, uint16_t fg, uint16_t bg, int scale)
{
    if (n < 0) {
        n = (int)strlen(s);
    }
    if (n <= 0 || scale < 1 || scale > 3) {
        return;
    }
    int cw = 8 * scale;
    int h = 8 * scale;
    int total_w = n * cw;
    int x0 = imax(x, 0);
    int x1 = imin(x + total_w, LCD_W);
    int y0 = imax(y, 0);
    int y1 = imin(y + h, LCD_H);
    int wc = x1 - x0;
    int hc = y1 - y0;
    if (wc <= 0 || hc <= 0) {
        return;
    }

    int count = wc * hc;
    for (int i = 0; i < count; i++) {
        s_strip[i] = bg;
    }
    for (int i = 0; i < n; i++) {
        const uint8_t *g = glyph_for(s[i]);
        int gx = x + i * cw;
        for (int r = 0; r < 8; r++) {
            uint8_t bits = g[r];
            if (!bits) {
                continue;
            }
            for (int c = 0; c < 8; c++) {
                if (!(bits & (0x80 >> c))) {
                    continue;
                }
                for (int sy = 0; sy < scale; sy++) {
                    int py = r * scale + sy;
                    if (py < 0 || py >= hc) {
                        continue;
                    }
                    for (int sx = 0; sx < scale; sx++) {
                        int px = gx + c * scale + sx;
                        if (px < x0 || px >= x1) {
                            continue;
                        }
                        s_strip[py * wc + (px - x0)] = fg;
                    }
                }
            }
        }
    }
    lcd_blit(x0, y0, wc, hc, s_strip);
}

void gfx_text_center(int cx, int y, const char *s, int n, uint16_t fg, uint16_t bg, int scale)
{
    if (n < 0) {
        n = (int)strlen(s);
    }
    gfx_text(cx - (n * 8 * scale) / 2, y, s, n, fg, bg, scale);
}

void gfx_text_left(int x, int y, const char *s, int max_chars, uint16_t fg, uint16_t bg, int scale)
{
    int len = (int)strlen(s);
    int n = imin(len, max_chars);
    int cw = 8 * scale;
    if (x + n * cw > LCD_W) {
        n = (LCD_W - x) / cw;
    }
    if (n <= 0) {
        return;
    }
    gfx_text(x, y, s, n, fg, bg, scale);
}

void gfx_icon(int x, int y, const uint8_t icon[32], uint16_t fg, uint16_t bg)
{
    int x0 = imax(x, 0);
    int y0 = imax(y, 0);
    int x1 = imin(x + 16, LCD_W);
    int y1 = imin(y + 16, LCD_H);
    int wc = x1 - x0;
    int hc = y1 - y0;
    if (wc <= 0 || hc <= 0) {
        return;
    }
    for (int r = 0; r < hc; r++) {
        uint16_t bits = (uint16_t)((icon[(y0 - y + r) * 2] << 8) | icon[(y0 - y + r) * 2 + 1]);
        for (int c = 0; c < wc; c++) {
            int sx = x0 - x + c;
            s_strip[r * wc + c] = (bits & (0x8000 >> sx)) ? fg : bg;
        }
    }
    lcd_blit(x0, y0, wc, hc, s_strip);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Collects per-row pixel intervals in [xmin..xmax] and blits the band with COL_BG padding. */
typedef struct {
    int lo[STRIP_ROWS * 2];
    int hi[STRIP_ROWS * 2];
    int n[STRIP_ROWS];
} band_spans_t;

static void band_commit(int xmin, int xmax, int yb, int rows, const band_spans_t *sp, uint16_t color)
{
    if (xmax < xmin) {
        return;
    }
    int w = xmax - xmin + 1;
    int count = w * rows;
    for (int i = 0; i < count; i++) {
        s_strip[i] = COL_BG;
    }
    for (int r = 0; r < rows; r++) {
        for (int k = 0; k < sp->n[r]; k++) {
            int a = clampi(sp->lo[r * 2 + k], xmin, xmax);
            int b = clampi(sp->hi[r * 2 + k], xmin, xmax);
            for (int x = a; x <= b; x++) {
                s_strip[r * w + (x - xmin)] = color;
            }
        }
    }
    lcd_blit(xmin, yb, w, rows, s_strip);
}

void gfx_fill_arc_top(float r_in, float r_out, float a0_deg, float a1_deg, uint16_t color)
{
    float t0 = tanf(a0_deg * DEG2RAD);
    float t1 = tanf(a1_deg * DEG2RAD);
    int y_first = clampi((int)ceilf(CY_F - r_out), 0, LCD_H - 1);
    /* The slice reaches down to r_in at its outermost angle |a|. */
    float a_max = fmaxf(fabsf(a0_deg), fabsf(a1_deg));
    int y_last = clampi((int)floorf(CY_F - r_in * cosf(a_max * DEG2RAD)), 0, LCD_H - 1);
    for (int yb = y_first; yb <= y_last; yb += STRIP_ROWS) {
        int rows = y_last - yb + 1;
        if (rows > STRIP_ROWS) {
            rows = STRIP_ROWS;
        }
        band_spans_t sp;
        int xmin = LCD_W, xmax = -1;
        for (int r = 0; r < rows; r++) {
            sp.n[r] = 0;
            float d = CY_F - (float)(yb + r);
            float dxo2 = r_out * r_out - d * d;
            if (dxo2 <= 0.0f) {
                continue;
            }
            float dxo = sqrtf(dxo2);
            float lo = fmaxf(-dxo, d * t0);
            float hi = fminf(dxo, d * t1);
            if (hi < lo) {
                continue;
            }
            bool hole = d * d < r_in * r_in;
            float dxi = hole ? sqrtf(r_in * r_in - d * d) : 0.0f;
            float ls[2] = {lo, hole ? fmaxf(lo, dxi) : 0.0f};
            float hs[2] = {hole ? fminf(hi, -dxi) : hi, hi};
            int nint = hole ? 2 : 1; /* without the inner hole the slice is a single interval */
            for (int k = 0; k < nint; k++) {
                if (hs[k] < ls[k]) {
                    continue;
                }
                int xa = clampi((int)ceilf(CX_F + ls[k]), 0, LCD_W - 1);
                int xb = clampi((int)floorf(CX_F + hs[k]), 0, LCD_W - 1);
                if (xa > xb) {
                    continue;
                }
                int idx = r * 2 + sp.n[r];
                sp.lo[idx] = xa;
                sp.hi[idx] = xb;
                sp.n[r]++;
                if (xa < xmin) xmin = xa;
                if (xb > xmax) xmax = xb;
            }
        }
        band_commit(xmin, xmax, yb, rows, &sp, color);
    }
}

void gfx_fill_arc_bottom(float r_in, float r_out, float half_angle_deg, uint16_t color)
{
    float t = tanf(half_angle_deg * DEG2RAD);
    float c = cosf(half_angle_deg * DEG2RAD);
    int y_first = clampi((int)floorf(CY_F + r_in * c), 0, LCD_H - 1);
    int y_last = clampi((int)floorf(CY_F + r_out), 0, LCD_H - 1);
    for (int yb = y_first; yb <= y_last; yb += STRIP_ROWS) {
        int rows = y_last - yb + 1;
        if (rows > STRIP_ROWS) {
            rows = STRIP_ROWS;
        }
        band_spans_t sp;
        int xmin = LCD_W, xmax = -1;
        for (int r = 0; r < rows; r++) {
            sp.n[r] = 0;
            float d = (float)(yb + r) - CY_F;
            if (d <= 0.0f) {
                continue;
            }
            float dxo2 = r_out * r_out - d * d;
            if (dxo2 <= 0.0f) {
                continue;
            }
            float maxdx = fminf(d * t, sqrtf(dxo2));
            float mindx = (d * d < r_in * r_in) ? sqrtf(r_in * r_in - d * d) : 0.0f;
            if (mindx > maxdx) {
                continue;
            }
            int a1 = clampi((int)ceilf(CX_F - maxdx), 0, LCD_W - 1);
            int b1 = clampi((int)floorf(CX_F - mindx), 0, LCD_W - 1);
            int a2 = clampi((int)ceilf(CX_F + mindx), 0, LCD_W - 1);
            int b2 = clampi((int)floorf(CX_F + maxdx), 0, LCD_W - 1);
            if (a1 <= b1) {
                int idx = r * 2 + sp.n[r];
                sp.lo[idx] = a1;
                sp.hi[idx] = b1;
                sp.n[r]++;
                if (a1 < xmin) xmin = a1;
                if (b1 > xmax) xmax = b1;
            }
            if (a2 <= b2) {
                int idx = r * 2 + sp.n[r];
                sp.lo[idx] = a2;
                sp.hi[idx] = b2;
                sp.n[r]++;
                if (a2 < xmin) xmin = a2;
                if (b2 > xmax) xmax = b2;
            }
        }
        band_commit(xmin, xmax, yb, rows, &sp, color);
    }
}
