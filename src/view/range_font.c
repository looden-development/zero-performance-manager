// Two punctuation glyphs missing from LVGL's built-in Montserrat subset.
#include "lvgl.h"

static const uint8_t bitmap[] = {0xff, 0xfc};
static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {
    {0},
    {.bitmap_index = 0, .adv_w = 64, .box_w = 2, .box_h = 2, .ofs_x = 1, .ofs_y = 3},
    {.bitmap_index = 1, .adv_w = 112, .box_w = 6, .box_h = 1, .ofs_y = 4}
};
static const lv_font_fmt_txt_cmap_t maps[] = {
    {.range_start = 0xb7, .range_length = 1, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},
    {.range_start = 0x2013, .range_length = 1, .glyph_id_start = 2, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}
};
static const lv_font_fmt_txt_dsc_t descriptor = {
    .glyph_bitmap = bitmap, .glyph_dsc = glyphs, .cmaps = maps, .cmap_num = 2, .bpp = 1
};
const lv_font_t zpm_range_font = {
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = 15, .base_line = 3,
    .dsc = &descriptor, .fallback = &lv_font_montserrat_12
};
