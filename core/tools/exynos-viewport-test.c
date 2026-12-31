#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/gpu/hakios.viewport.h"

int main(void)
{
    struct hakios_viewport v;
    assert(hakios_viewport_fit(1125, 2436, 1440, 2960, &v));
    assert(v.x == 36 && v.y == 0 && v.width == 1368 && v.height == 2960);
    assert(hakios_viewport_coordinate(0, v.x, v.width) == 0);
    assert(hakios_viewport_coordinate(36, v.x, v.width) == 0);
    assert(hakios_viewport_coordinate(1403, v.x, v.width) == 65535);
    assert(hakios_viewport_coordinate(1439, v.x, v.width) == 65535);
    uint32_t previous = 0;
    for (uint32_t x = 0; x < 1440; x++) {
        uint32_t mapped = hakios_viewport_coordinate(x, v.x, v.width);
        assert(mapped >= previous && mapped <= 65535);
        previous = mapped;
    }
    assert(hakios_viewport_fit(2436, 1125, 2960, 1440, &v));
    assert(v.x == 0 && v.y == 36 && v.width == 2960 && v.height == 1368);
    assert(hakios_viewport_fit(1440, 2960, 1440, 2960, &v));
    assert(v.x == 0 && v.y == 0 && v.width == 1440 && v.height == 2960);
    assert(!hakios_viewport_fit(0, 2436, 1440, 2960, &v));
    assert(!hakios_viewport_fit(4097, 2436, 1440, 2960, &v));
    assert(!hakios_viewport_fit(16, 4096, 4096, 16, &v));
    assert(hakios_viewport_coordinate(30, 36, 0) == 0);
    unsigned cases = 0;
    for (uint32_t sw = 16; sw <= 4096; sw += 127) {
        for (uint32_t sh = 16; sh <= 4096; sh += 131) {
            if (!hakios_viewport_fit(sw, sh, 1440, 2960, &v)) continue;
            assert(v.width >= 16 && v.height >= 16);
            assert(v.x + v.width <= 1440 && v.y + v.height <= 2960);
            assert(v.width == 1440 || v.height == 2960);
            /* Rounding to four pixels introduces at most two pixels of error. */
            double aspect_error = (double)v.width * sh / sw - v.height;
            if (v.width == 1440) assert(aspect_error > -2.1 && aspect_error < 2.1);
            double horizontal_error = (double)v.height * sw / sh - v.width;
            if (v.height == 2960) assert(horizontal_error > -2.1 && horizontal_error < 2.1);
            cases++;
        }
    }
    /* fb_aspect=2, the troika: 1125x2436 on 1080x2520, bottom-aligned, 182 black rows on top */
    assert(hakios_viewport_fit_bottom(1125, 2436, 1080, 2520, &v));
    assert(v.x == 0 && v.y == 182 && v.width == 1080 && v.height == 2338);
    assert(v.y + v.height == 2520);
    /* the same proportions at fbscale=2 fit the same */
    assert(hakios_viewport_fit_bottom(750, 1624, 1080, 2520, &v));
    assert(v.x == 0 && v.y == 182 && v.width == 1080 && v.height == 2338);
    /* display edges land on the viewport's edges, and nowhere in the band */
    assert(hakios_viewport_edge(0, 2436, v.y, v.height) == 182);
    assert(hakios_viewport_edge(2436, 2436, v.y, v.height) == 2520);
    assert(hakios_viewport_edge(0, 1125, v.x, v.width) == 0);
    assert(hakios_viewport_edge(1125, 1125, v.x, v.width) == 1080);
    assert(hakios_viewport_edge(-2436, 2436, v.y, v.height) == 182 - 2338);
    /* a wider panel splits the spare width; an exact fit has no band */
    assert(hakios_viewport_fit_bottom(1125, 2436, 1440, 2520, &v));
    assert(v.height == 2520 && v.y == 0 && v.width == 1163 && v.x == 138);
    assert(hakios_viewport_fit_bottom(1080, 2340, 1080, 2340, &v));
    assert(v.x == 0 && v.y == 0 && v.width == 1080 && v.height == 2340);
    /* landscape proportions on the portrait panel: the band stays at the physical top,
       which is the camera's edge whichever way the phone is turned */
    assert(hakios_viewport_fit_bottom(2436, 1125, 1080, 2520, &v));
    assert(v.width == 1080 && v.height == 498 && v.y == 2520 - 498);
    assert(!hakios_viewport_fit_bottom(0, 2436, 1080, 2520, &v));
    assert(!hakios_viewport_fit_bottom(1125, 2436, 1080, 0, &v));
    assert(!hakios_viewport_fit_bottom(4097, 2436, 1080, 2520, &v));
    /* the band is blackened in a buffer, the picture and the row padding untouched */
    {
        static uint32_t pixels[2520][1080 + 4];
        assert(hakios_viewport_fit_bottom(1125, 2436, 1080, 2520, &v));
        memset(pixels, 0xa5, sizeof(pixels));
        hakios_viewport_clear_bands((uint8_t *)pixels, (1080 + 4) * 4, 1080, 2520, &v);
        for (uint32_t y = 0; y < 2520; y++) {
            for (uint32_t x = 0; x < 1080; x++) {
                assert(pixels[y][x] == (y < 182 ? 0u : 0xa5a5a5a5u));
            }
            assert(pixels[y][1080] == 0xa5a5a5a5u);     /* padding is not the panel's */
        }
        /* a second buffer (the flip's other side) starts dirty and is cleaned the same */
        memset(pixels, 0x3c, sizeof(pixels));
        hakios_viewport_clear_bands((uint8_t *)pixels, (1080 + 4) * 4, 1080, 2520, &v);
        assert(pixels[0][0] == 0 && pixels[181][1079] == 0 && pixels[182][0] == 0x3c3c3c3cu);
        assert(pixels[2519][1079] == 0x3c3c3c3cu);
        /* side bands too */
        {
            static uint32_t wide[64][128];
            struct hakios_viewport side = { 10, 5, 100, 50 };
            memset(wide, 0xa5, sizeof(wide));
            hakios_viewport_clear_bands((uint8_t *)wide, 128 * 4, 128, 64, &side);
            assert(wide[0][64] == 0 && wide[63][64] == 0);
            assert(wide[5][9] == 0 && wide[5][10] == 0xa5a5a5a5u);
            assert(wide[54][109] == 0xa5a5a5a5u && wide[54][110] == 0);
            /* a viewport that does not fit changes nothing */
            side.width = 200;
            memset(wide, 0xa5, sizeof(wide));
            hakios_viewport_clear_bands((uint8_t *)wide, 128 * 4, 128, 64, &side);
            assert(wide[0][0] == 0xa5a5a5a5u);
        }
    }
    printf("Viewport geometry, edge touches, invalid sizes and %u bounded fits passed\n", cases);
}
