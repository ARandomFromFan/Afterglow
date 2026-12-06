// Game-free regression for the Insert menu's row fit: the rows shrink to fit a short window and scroll past what the
// shortest row height fits, and a click lands on the row drawn under it (vk_menu_hit.h).
#include <cstdio>

#include "../vk_menu_hit.h"

namespace {
int failures = 0;

void expect_rows(const char* name, agvk::menu_hit::Rows got, int row_h, int shown, int first) {
    if (got.row_h == row_h && got.shown == shown && got.first == first) return;
    std::fprintf(stderr, "%s: got {row_h %d, shown %d, first %d}, wanted {%d, %d, %d}\n", name, got.row_h, got.shown,
                 got.first, row_h, shown, first);
    failures++;
}

void expect_index(const char* name, int got, int want) {
    if (got == want) return;
    std::fprintf(stderr, "%s: got row %d, wanted %d\n", name, got, want);
    failures++;
}

void expect_value(const char* name, int got, int want) {
    if (got == want) return;
    std::fprintf(stderr, "%s: got %d, wanted %d\n", name, got, want);
    failures++;
}

}  // namespace

int main() {
    using namespace agvk::menu_hit;
    // 1280x720: a scale of 1, the help text measured at 51 px (the tallest of the rows' help texts)
    const int s = 1, win = 720, help = 51;
    const int chrome = chrome_px(s, help);
    if (chrome != 183) std::fprintf(stderr, "chrome: got %d, wanted 183\n", chrome), failures++;
    // the row list as it is: 13 rows shown by default, 16 with the three opt-in rows (FPS limit, resolution, reverb)
    expect_rows("13 rows", fit_rows(s, win, help, 13, 0), 28, 13, 0);
    expect_rows("16 rows", fit_rows(s, win, help, 16, 0), 28, 16, 0);
    expect_rows("16 rows, last selected", fit_rows(s, win, help, 16, 15), 28, 16, 0);
    // the room for rows is 720 - 2 * 8 - 183 = 521 px: 18 rows still fit at 28, 19 shrink to 27
    expect_rows("18 rows", fit_rows(s, win, help, 18, 0), 28, 18, 0);
    expect_rows("19 rows", fit_rows(s, win, help, 19, 0), 27, 19, 0);
    // the effects' four rows on top of the 16: 20 rows, 26 px each, all of them on the menu
    expect_rows("20 rows", fit_rows(s, win, help, 20, 0), 26, 20, 0);
    expect_rows("23 rows", fit_rows(s, win, help, 23, 0), 22, 23, 0);
    // 24 rows: the rows stop shrinking at 22 px and the list scrolls, the selected row in the middle of the shown ones
    expect_rows("24 rows, first selected", fit_rows(s, win, help, 24, 0), 22, 23, 0);
    expect_rows("24 rows, last selected", fit_rows(s, win, help, 24, 23), 22, 23, 1);
    expect_rows("30 rows, middle selected", fit_rows(s, win, help, 30, 15), 22, 23, 4);
    expect_rows("40 rows, last selected", fit_rows(s, win, help, 40, 39), 22, 23, 17);
    // 1440 high: a scale of 2, the help text 102 px, room 1440 - 32 - 366 = 1042: 20 rows shrink to 52
    expect_rows("20 rows at 1440", fit_rows(2, 1440, 102, 20, 0), 52, 20, 0);
    expect_rows("13 rows at 1440", fit_rows(2, 1440, 102, 13, 0), 56, 13, 0);
    // a window too short for even the shortest rows
    expect_rows("13 rows in 400", fit_rows(s, 400, help, 13, 0), 22, 9, 0);
    expect_rows("13 rows in 400, last selected", fit_rows(s, 400, help, 13, 12), 22, 9, 4);
    // the menu's own height never passes the window's
    for (int rows = 1; rows <= 40; rows++) {
        const Rows f = fit_rows(s, win, help, rows, rows - 1);
        const int mh = chrome + f.shown * f.row_h;
        if (mh + 2 * kMenuMargin > win) std::fprintf(stderr, "%d rows: menu %d high in %d\n", rows, mh, win), failures++;
        if (f.first + f.shown > rows || f.first < 0) std::fprintf(stderr, "%d rows: rows %d-%d\n", rows, f.first + 1, f.first + f.shown), failures++;
    }
    // a click on the menu's pixels is on the row drawn under it: the first shown row's band is index first, and a point
    // past the shown rows is on none
    const int w = kWidth * s, h = chrome + 23 * 22;
    int value_l[40] = {0};
    bool slider[40] = {false};
    for (int i = 0; i < 40; i++) value_l[i] = 400;
    const int top = rows_top(s);
    const Rows drawn{22, 23, 0};   // 24 rows, the last 23 of them shown from row 0
    const Rows scrolled{22, 23, 1};   // the same with the list scrolled one row
    expect_index("the first shown row", options(20, top + 2, s, w, h, 3, drawn, value_l, slider).index, 0);
    expect_index("the last shown row", options(20, top + 22 * 22 + 2, s, w, h, 3, drawn, value_l, slider).index, 22);
    expect_index("scrolled: the first shown row", options(20, top + 2, s, w, h, 3, scrolled, value_l, slider).index, 1);
    expect_index("past the shown rows", options(20, top + 23 * 22 + 2, s, w, h, 3, drawn, value_l, slider).index, -1);
    expect_index("the row's value, right half", options(450, top + 2, s, w, h, 3, scrolled, value_l, slider).side, 1);
    expect_index("the row's value, left half", options(410, top + 2, s, w, h, 3, scrolled, value_l, slider).side, -1);
    // (E27) the Resolution row's hi is the count of the display's modes (3 here, so four of them): a bounded row stops at
    // its ends, so Right at the last mode and Left at the first leave the value alone; a list still goes round
    expect_value("bounded: past the last mode", step_value(4, 0, 3, true), 3);
    expect_value("bounded: before the first mode", step_value(-1, 0, 3, true), 0);
    expect_value("bounded: a mode in the middle", step_value(2, 0, 3, true), 2);
    expect_value("bounded: a percentage over its end", step_value(110, 0, 100, true), 100);
    expect_value("bounded: a percentage under its start", step_value(-5, 0, 100, true), 0);
    expect_value("list: past the last", step_value(4, 0, 3, false), 0);
    expect_value("list: before the first", step_value(-1, 0, 3, false), 3);
    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::printf("menu fit: all checks passed\n");
    return 0;
}
