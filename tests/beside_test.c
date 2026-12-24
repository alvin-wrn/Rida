/* The box of a conversation does not cover what it is about. */
#include "views/beside.h"

#include <stdio.h>

static int checks, failed;
#define CHECK(c) (checks++, (c) ? 0 : (failed++, printf("FAIL %d: %s\n", __LINE__, #c)))

static int apart(R a, R b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; }
static int inside(R a, R v) { return a.x >= v.x && a.y >= v.y && a.x + a.w <= v.x + v.w && a.y + a.h <= v.y + v.h; }

int main(void) {
    R wide = r_make(12, 56, 1880, 960), page = r_make(526, -300, 868, 1200), mark = r_make(867, 443, 184, 60);
    int side = -1;
    R p = beside(wide, page, mark, 360, 520, &side);
    CHECK(side == 0 && apart(p, page) && inside(p, wide)); /* the margin on the right */

    side = -1;
    p = beside(wide, r_make(900, -300, 868, 1200), r_make(1000, 443, 184, 60), 360, 520, &side);
    CHECK(side == 1 && p.x + p.w < 900); /* or on the left */

    R narrow = r_make(12, 56, 900, 700), full = r_make(0, 0, 924, 1300);
    side = -1;
    p = beside(narrow, full, r_make(300, 100, 200, 60), 360, 300, &side);
    CHECK(side == 2 && p.y >= 160 && inside(p, narrow));
    side = -1;
    p = beside(narrow, full, r_make(300, 600, 200, 60), 360, 300, &side);
    CHECK(side == 3 && p.y + p.h <= 600 && inside(p, narrow));
    side = -1;
    p = beside(narrow, full, r_make(60, 300, 200, 200), 360, 600, &side);
    CHECK(side == 4 && p.x >= 260);
    side = -1;
    p = beside(narrow, full, r_make(600, 300, 200, 200), 360, 600, &side);
    CHECK(side == 5 && p.x + p.w <= 600);

    /* it keeps its place while it fits, although the text moves */
    side = 3;
    p = beside(narrow, full, r_make(300, 390, 200, 20), 360, 300, &side);
    CHECK(side == 3 && p.y + p.h <= 390);
    p = beside(narrow, full, r_make(300, 300, 200, 20), 360, 300, &side);
    CHECK(side == 2 && p.y >= 320);

    /* nothing is free: inside anyway */
    side = -1;
    CHECK(inside(beside(narrow, full, full, 360, 300, &side), narrow));
    /* what it is about is far above, or below */
    side = -1;
    CHECK(inside(beside(narrow, full, r_make(300, -900, 200, 60), 360, 300, &side), narrow));
    side = -1;
    CHECK(inside(beside(narrow, full, r_make(300, 2900, 200, 60), 360, 300, &side), narrow));

    /* wherever the mark is, if there is a free place it is not covered */
    int bad = 0;
    for (int x = 0; x < 700; x += 20)
        for (int y = 56; y < 700; y += 20) {
            R m = r_make((float)x, (float)y, 200, 40);
            side = -1;
            p = beside(narrow, full, m, 360, 280, &side);
            bad += !inside(p, narrow) || !apart(p, m);
        }
    CHECK(bad == 0);
    printf("beside: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
