/* Shared display/input geometry, installed as sys/hakios.viewport.h by drivers/map. */
#ifndef HAKIOS_VIEWPORT_H
#define HAKIOS_VIEWPORT_H
#include <stdint.h>
#include <string.h>

struct hakios_viewport { uint32_t x, y, width, height; };
int hakios_scanout_viewport(struct hakios_viewport *, uint32_t *, uint32_t *);

static inline int
hakios_viewport_fit(uint32_t sw, uint32_t sh, uint32_t pw, uint32_t ph, struct hakios_viewport *v)
{
    uint32_t w = pw, h = ph;
    if (!sw || !sh || !pw || !ph || sw > 4096 || sh > 4096 || pw > 4096 || ph > 4096) return 0;
    if ((uint64_t)sw * ph < (uint64_t)sh * pw) {
        w = (uint32_t)(((uint64_t)sw * ph + 2u * sh) / (4u * sh)) * 4u;
        if (w > pw) w = pw;
    } else if ((uint64_t)sw * ph > (uint64_t)sh * pw) {
        h = (uint32_t)(((uint64_t)sh * pw + 2u * sw) / (4u * sw)) * 4u;
        if (h > ph) h = ph;
    }
    if (w < 16 || h < 16) return 0;
    *v = (struct hakios_viewport){ (pw - w) / 2, (ph - h) / 2, w, h };
    return 1;
}

/*
 * The same fit for a picture the processor draws (fb_aspect=2), anchored to the panel's
 * bottom edge instead of centred: on a panel taller than the picture's proportions the
 * whole spare height is one black band at the top (the troika: the iPhone X's 1125x2436
 * on 1080x2520 is 1080x2338 from row 182, which puts the clock below the camera hole),
 * and on a wider panel the spare width is split at the sides as in the centred fit.
 * No rounding to four pixels: that is the DPU scaler's want, not the processor's, and
 * the height is rounded down so the band is never a row short of the proportions.
 */
static inline int
hakios_viewport_fit_bottom(uint32_t sw, uint32_t sh, uint32_t pw, uint32_t ph, struct hakios_viewport *v)
{
    uint32_t w = pw, h = ph;
    if (!sw || !sh || !pw || !ph || sw > 4096 || sh > 4096 || pw > 4096 || ph > 4096) return 0;
    if ((uint64_t)sw * ph < (uint64_t)sh * pw) {
        w = (uint32_t)((uint64_t)sw * ph / sh);
    } else if ((uint64_t)sw * ph > (uint64_t)sh * pw) {
        h = (uint32_t)((uint64_t)sh * pw / sw);
    }
    if (w < 16 || h < 16 || w > pw || h > ph) return 0;
    *v = (struct hakios_viewport){ (pw - w) / 2, ph - h, w, h };
    return 1;
}

/* One edge of a rectangle in display coordinates, in panel coordinates (64-bit: the caller's numbers). */
static inline int64_t
hakios_viewport_edge(int64_t at, uint32_t display, uint32_t origin, uint32_t length)
{
    return (int64_t)origin + at * (int64_t)length / (int64_t)display;
}

static inline uint32_t
hakios_viewport_coordinate(uint32_t value, uint32_t origin, uint32_t length)
{
    if (length < 2 || value <= origin) return 0;
    if (value - origin >= length - 1) return 65535;
    return (uint32_t)((uint64_t)(value - origin) * 65535 / (length - 1));
}

/*
 * Blacken everything of a panel-sized buffer outside the viewport: the rows above and
 * below it whole, and the columns beside it in the rows it covers. Every buffer that
 * can be scanned out gets this before it is flipped to, so no frame, log line or
 * picture drawn earlier survives in the band. Pixels are 32-bit; rowbytes may pad.
 */
static inline void
hakios_viewport_clear_bands(uint8_t *base, uint32_t rowbytes, uint32_t pw, uint32_t ph,
    const struct hakios_viewport *v)
{
    uint32_t y;
    if (base == NULL || v->x + v->width > pw || v->y + v->height > ph || rowbytes < pw * 4u) return;
    for (y = 0; y < ph; y++) {
        uint8_t *row = base + (size_t)y * rowbytes;
        if (y < v->y || y >= v->y + v->height) {
            memset(row, 0, (size_t)pw * 4);
        } else {
            memset(row, 0, (size_t)v->x * 4);
            memset(row + (size_t)(v->x + v->width) * 4, 0, (size_t)(pw - v->x - v->width) * 4);
        }
    }
}
#endif
