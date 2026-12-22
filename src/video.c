#include "video.h"

#define PLANE_W 64
#define SPR_HIDDEN_Y (-64)
/* Sprites hang on their middle, so a mirrored one stays on its spot. */
#define SIZE_W(s) ((((s) >> 2) + 1) * 8)
#define SIZE_H(s) ((((s) & 3) + 1) * 8)

uint8_t cave_map[CAVE_ROWS][MAP_COLS] __attribute__((aligned(4)));

/* cave_map as plane cells, for the DMA. A stale row was written behind
 * cave_set_cell()'s back and is made again; a dirty row goes to VRAM. */
static u16 cave_cells[CAVE_ROWS][MAP_COLS];
static u32 cave_stale_rows, cave_dirty_rows;
static u16 ui_cells[FULL_ROWS][MAP_COLS];
static u32 ui_dirty_rows;
static bool spr_dirty;
static u16 text_attr; /* what a glyph's number is added to */
static u8 cur_depth_pal;
static u16 row_buf[MAP_COLS];

#define CAVE_ATTR TILE_ATTR_FULL(PAL1, FALSE, FALSE, FALSE, VT_CAVE)
#define UI_ATTR   TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, VT_UI)

static uint8_t char_to_tile(char c)
{
    if (c >= 'a' && c <= 'z')
        c = (char)(c - ('a' - 'A'));
    if (c >= 32 && c <= 95)
        return (uint8_t)(c - 32);
    return 0;
}

void video_init(void)
{
    VDP_setScreenWidth320();
    VDP_setPlaneSize(PLANE_W, 32, TRUE);
    VDP_setBackgroundColor(0);
    PAL_setColors(0, palette_black, 64, CPU);
    VDP_loadTileData(cave_tiles, VT_CAVE, CAVE_TILES_N, DMA);
    VDP_loadTileData(ui_tiles, VT_UI, UI_TILES_N, DMA);
    VDP_loadTileData(font_tiles, VT_FONT, FONT_TILES_N, DMA);
    VDP_loadTileData(spr_tiles, VT_SPR, SPR_TILES_N, DMA);
    VDP_clearPlane(BG_A, TRUE);
    VDP_clearPlane(BG_B, TRUE);
    PAL_setPalette(PAL0, pal_ui, DMA);
    PAL_setPalette(PAL1, pal_cave, DMA);
    PAL_setPalette(PAL2, pal_friend, DMA);
    PAL_setPalette(PAL3, pal_foe, DMA);
    cur_depth_pal = 0;
    memset(cave_map, 0, sizeof(cave_map));
    for (u16 i = 0; i < CAVE_ROWS * MAP_COLS; i++)
        ((u16 *)cave_cells)[i] = CAVE_ATTR;
    cave_stale_rows = cave_dirty_rows = ui_dirty_rows = 0;
    ui_color(UI_WHITE);

    for (u8 i = 0; i < SPR_TOTAL_COUNT; i++)
        VDP_setSpriteFull(i, 0, SPR_HIDDEN_Y, SPRITE_SIZE(1, 1), 0, (u8)(i < SPR_TOTAL_COUNT - 1 ? i + 1 : 0));
    spr_dirty = TRUE;
}

void video_set_cave_depth(uint8_t row_depth)
{
    u8 pal = (row_depth <= 2u) ? 0u : ((row_depth <= 5u) ? 1u : 2u);
    if (pal != cur_depth_pal) {
        cur_depth_pal = pal;
        PAL_setPalette(PAL1, &pal_cave[pal * 16], DMA_QUEUE);
    }
}

void video_animate(uint8_t frame)
{
    /* RPS's four steps of PAL_CAVE_*'s colours 8-10, in 9-bit colour. */
    static const u16 wave[4][3] = {
        {0xA62, 0xEA2, 0xEEA}, {0xC82, 0xEC2, 0xEEC}, {0xE82, 0xEE4, 0xEEE}, {0xC82, 0xEC2, 0xEEC},
    };
    if ((frame & 7u) == 0)
        PAL_setColors(16 + 8, wave[(frame >> 3) & 3u], 3, DMA_QUEUE);
}

void video_forget_depth(void)
{
    cur_depth_pal = 0xFFu;
}

void video_animate_title(uint8_t frame)
{
    /* RPS's eight steps up and down, on the phosphor greens (PAL1's 3-5) that
     * the logo and the ring share here. */
    static const u16 pulse[5][3] = {
        {0x460, 0x6C2, 0xAEA}, {0x482, 0x6E4, 0xCEA}, {0x482, 0x8E4, 0xCEC}, {0x4A2, 0x8E6, 0xEEE}, {0x6A2, 0xAE8, 0xEEE},
    };
    if ((frame & 7u) == 0) {
        u8 k = (frame >> 3) & 7u;
        PAL_setColors(16 + 3, pulse[k <= 4u ? k : 8u - k], 3, DMA_QUEUE);
    }
}

void cave_mark_row(uint8_t row)
{
    if (row < CAVE_ROWS)
        cave_stale_rows |= 1UL << row;
}

void cave_mark_all(void)
{
    cave_stale_rows = (1UL << CAVE_ROWS) - 1UL;
}

void cave_put(uint16_t at, uint8_t cy, uint8_t code)
{
    ((uint8_t *)cave_map)[at] = code;
    ((u16 *)cave_cells)[at] = (u16)(CAVE_ATTR + code);
    cave_dirty_rows |= 1UL << cy;
}

void cave_set_cell(uint8_t cx, uint8_t cy, uint8_t code)
{
    if (cx < MAP_COLS && cy < CAVE_ROWS && cave_map[cy][cx] != code) {
        cave_map[cy][cx] = code;
        cave_cells[cy][cx] = (u16)(CAVE_ATTR + code);
        cave_dirty_rows |= 1UL << cy;
    }
}

_Static_assert((VT_CAVE & 0xFF) == 0 && VT_UI + UI_TILES_N <= VT_CAVE, "cells_from_map() needs VT_CAVE's low byte 0");
/* A row of cave_map into its cells' low bytes, four at a time: movep writes a
 * long to every other byte. The high bytes never change (video_init). A new
 * screen makes all 23 rows in one frame, and this saves some 50 lines on it. */
static inline void cells_from_map(u16 *cells, const u8 *map)
{
    __asm__ volatile(
        ".set off, 1\n"
        ".rept 10\n"
        "move.l (%0)+, %%d0\n"
        "movep.l %%d0, off(%1)\n"
        ".set off, off + 8\n"
        ".endr"
        : "+a"(map) : "a"(cells) : "d0", "memory");
}

void video_commit(void)
{
    u32 stale = cave_stale_rows, dirty = cave_dirty_rows | stale;
    cave_stale_rows = cave_dirty_rows = 0;
    for (u8 r = 0; dirty; r++, stale >>= 1, dirty >>= 1) {
        if (stale & 1u)
            cells_from_map(cave_cells[r], cave_map[r]);
        if (dirty & 1u)
            DMA_queueDmaFast(DMA_VRAM, cave_cells[r], (u16)(VDP_BG_B + (r + PLAY_ROW) * PLANE_W * 2), MAP_COLS, 2);
    }
    dirty = ui_dirty_rows;
    ui_dirty_rows = 0;
    for (u8 r = 0; dirty; r++, dirty >>= 1)
        if (dirty & 1u)
            DMA_queueDmaFast(DMA_VRAM, ui_cells[r], (u16)(VDP_BG_A + r * PLANE_W * 2), MAP_COLS, 2);
    if (spr_dirty) {
        VDP_updateSprites(SPR_TOTAL_COUNT, DMA_QUEUE);
        spr_dirty = FALSE;
    }
}

/* ------------------------------------------------------------------ */
/* Sprites                                                            */
/* ------------------------------------------------------------------ */

void spr_place(uint8_t idx, uint16_t attr, uint8_t size, int16_t x, int16_t y)
{
    x = (s16)(x - (SIZE_W(size) >> 1));
    y = (s16)(y - (SIZE_H(size) >> 1));
    /* An x of -128 is the VDP's masking sprite: keep well clear of it. */
    if (x <= -32 || x >= SCREEN_W || y <= -32 || y >= SCREEN_H) {
        spr_hide(idx);
        return;
    }
    VDPSprite *s = &vdpSpriteCache[idx];
    s->x = (s16)(x + 0x80);
    s->y = (s16)(y + 0x80);
    s->size = size;
    s->attribut = attr;
    spr_dirty = TRUE;
}

void spr_hide(uint8_t idx)
{
    VDPSprite *s = &vdpSpriteCache[idx];
    if (s->y != SPR_HIDDEN_Y + 0x80) {
        s->y = SPR_HIDDEN_Y + 0x80;
        spr_dirty = TRUE;
    }
}

void spr_hide_all(void)
{
    for (u8 i = 0; i < SPR_TOTAL_COUNT; i++)
        spr_hide(i);
}

/* ------------------------------------------------------------------ */
/* Text and icons                                                     */
/* ------------------------------------------------------------------ */

void ui_color(ui_color_t c)
{
    text_attr = (u16)(c == UI_WHITE ? UI_ATTR : UI_ATTR + (VT_FONT - VT_UI) + (c - 1) * 64);
}

void ui_clear(void)
{
    memset(ui_cells, 0, sizeof(ui_cells));
    ui_dirty_rows = (1UL << FULL_ROWS) - 1UL;
}

void ui_clear_row(uint8_t row)
{
    if (row >= FULL_ROWS)
        return;
    memset(ui_cells[row], 0, sizeof(ui_cells[row]));
    ui_dirty_rows |= 1UL << row;
}

static void ui_put(u8 col, u8 row, u16 cell)
{
    if (col < MAP_COLS && row < FULL_ROWS) {
        ui_cells[row][col] = cell;
        ui_dirty_rows |= 1UL << row;
    }
}

void ui_tile(uint8_t col, uint8_t row, uint8_t tile)
{
    ui_put(col, row, (u16)(UI_ATTR + tile));
}

void ui_char(uint8_t col, uint8_t row, char ch)
{
    ui_put(col, row, (u16)(text_attr + char_to_tile(ch)));
}

void ui_str(uint8_t col, uint8_t row, const char *s)
{
    if (row >= FULL_ROWS || col >= MAP_COLS)
        return;
    u16 *out = &ui_cells[row][col];
    while (*s && col++ < MAP_COLS)
        *out++ = (u16)(text_attr + char_to_tile(*s++));
    ui_dirty_rows |= 1UL << row;
}

void ui_center(uint8_t row, const char *s)
{
    u8 len = (u8)strlen(s);
    u8 col = (len < MAP_COLS) ? (u8)((MAP_COLS - len) >> 1) : 0;
    ui_clear_row(row);
    ui_str(col, row, s);
}

void ui_num(uint8_t col, uint8_t row, uint16_t val, uint8_t width, bool zero_pad)
{
    char buf[8];
    if (width > 7)
        width = 7;
    buf[width] = '\0';
    for (s8 i = (s8)(width - 1); i >= 0; i--) {
        if (val > 0 || i == (s8)(width - 1) || zero_pad) {
            buf[i] = (char)('0' + (u16)(val % 10u));
            val /= 10u;
        } else {
            buf[i] = ' ';
        }
    }
    ui_str(col, row, buf);
}

void ui_draw_air_bar(uint8_t col, uint8_t row, uint8_t cells, uint8_t air, uint8_t air_max, bool low_blink)
{
    u16 steps = (u16)((u16)(air * cells * 4u) / (air_max ? air_max : 1u));
    if (air > 0 && steps == 0)
        steps = 1;
    u8 base = (air < 40u) ? UI_BAR_RED_1 : ((air < 100u) ? UI_BAR_GOLD_1 : UI_BAR_CYAN_1);
    for (u8 i = 0; i < cells; i++) {
        u8 t = UI_BAR_EMPTY;
        if (air < 40u && low_blink) {
            t = UI_BAR_EMPTY;
        } else if (steps >= 4u) {
            t = (u8)(base + 3u);
            steps = (u16)(steps - 4u);
        } else if (steps > 0) {
            t = (u8)(base + steps - 1u);
            steps = 0;
        }
        ui_tile((u8)(col + i), row, t);
    }
}

void ui_draw_logo(uint8_t col0, uint8_t row0)
{
    for (u8 r = 0; r < LOGO_ROWS; r++)
        for (u8 c = 0; c < LOGO_COLS; c++)
            if (sonar_logo_map[r][c])
                ui_put((u8)(col0 + c), (u8)(row0 + r),
                       (u16)(TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, VT_UI) + sonar_logo_map[r][c]));
}

void ui_line(uint8_t col, uint8_t row, uint8_t n)
{
    while (n--)
        ui_tile(col++, row, UI_SCAN_LINE);
}

/* ------------------------------------------------------------------ */
/* Backdrops                                                          */
/* ------------------------------------------------------------------ */

volatile uint8_t hud_style;

/* n cells from col on: one tile, but for the two at the ends. */
static void bg_row(u8 row, u8 col, u8 n, u8 left, u8 mid, u8 right)
{
    for (u8 c = 0; c < n; c++)
        row_buf[c] = (u16)(UI_ATTR + mid);
    row_buf[0] = (u16)(UI_ATTR + left);
    row_buf[n - 1] = (u16)(UI_ATTR + right);
    VDP_setTileMapDataRow(BG_B, row_buf, row, col, n, CPU);
}

/* RPS's icons are drawn on the well's navy (colour 12): black in style 0. */
static void well_color(void)
{
    PAL_setColor(12, hud_style ? pal_ui[12] : 0);
}

void hud_bg_init_game(void)
{
    u8 mid = hud_style ? UI_WELL : UI_BLACK;
    u8 top = hud_style ? UI_EDGE : UI_LINE;
    well_color();
    bg_row(0, 0, MAP_COLS, UI_BLACK, UI_BLACK, UI_BLACK);
    bg_row(1, 0, MAP_COLS, UI_BLACK, UI_BLACK, UI_BLACK);
    bg_row(ROW_INST - 1, 0, MAP_COLS, top, top, top);
    bg_row(ROW_INST, 0, MAP_COLS, mid, mid, mid);
    bg_row(ROW_INST + 1, 0, MAP_COLS, mid, mid, mid);
}

void hud_bg_init_chart(void)
{
    well_color();
    for (u8 r = 0; r < FULL_ROWS; r++)
        bg_row(r, 0, MAP_COLS, UI_WELL, UI_WELL, UI_WELL);
}

void hud_bg_init_quit(void)
{
    const u8 c = 3, n = MAP_COLS - 6;
    bg_row(QUIT_ROW, c, n, UI_CORNER_TL, UI_TOP_RIM, UI_CORNER_TR);
    for (u8 r = QUIT_ROW + 1; r < QUIT_ROW + 10; r++)
        bg_row(r, c, n, UI_WELL_L, UI_WELL, UI_WELL_R);
    bg_row(QUIT_ROW + 10, c, n, UI_CORNER_BL, UI_BOT_RIM, UI_CORNER_BR);
}

void scope_bg_fill(void)
{
    /* Deep-ocean dark sonar scope radar graticule centered at (20, 13) */
    for (u8 r = 0; r < FULL_ROWS; r++) {
        for (u8 c = 0; c < MAP_COLS; c++) {
            s16 dx = (s16)(c - 20), dy = (s16)(r - 13);
            s16 d2 = (s16)(dx * dx + dy * dy);
            u8 t = 0; /* void */
            if (r == 13 && c == 20)
                t = 3; /* crosshair center */
            else if (r == 13)
                t = ((c & 3u) == 0) ? 5 : 1;
            else if (c == 20)
                t = ((r & 3u) == 0) ? 6 : 2;
            else if ((d2 >= 22 && d2 <= 28) || (d2 >= 76 && d2 <= 86) || (d2 >= 162 && d2 <= 176))
                t = 4; /* concentric sonar range ring dot */
            else if (((r & 3u) == 0) && ((c & 3u) == 0))
                t = 7; /* faint scope grid dot */
            row_buf[c] = (u16)(CAVE_ATTR + CAVE_SCOPE_BASE + t);
        }
        VDP_setTileMapDataRow(BG_B, row_buf, r, 0, MAP_COLS, CPU);
    }
}
