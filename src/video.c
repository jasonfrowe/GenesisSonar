#include "video.h"

#define PLANE_W 64
#define SPR_HIDDEN_Y (-64)
/* Sprites hang on their middle, so a mirrored one stays on its spot. */
#define SIZE_W(s) ((((s) >> 2) + 1) * 8)
#define SIZE_H(s) ((((s) & 3) + 1) * 8)

uint8_t cave_map[CAVE_ROWS][MAP_COLS];

/* cave_map as plane cells, for the DMA. A stale row was written behind
 * cave_set_cell()'s back and is made again; a dirty row goes to VRAM. */
static u16 cave_cells[CAVE_ROWS][MAP_COLS];
static u32 cave_stale_rows, cave_dirty_rows;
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
    cave_stale_rows = cave_dirty_rows = 0;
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

void cave_mark_row(uint8_t row)
{
    if (row < CAVE_ROWS)
        cave_stale_rows |= 1UL << row;
}

void cave_mark_all(void)
{
    cave_stale_rows = (1UL << CAVE_ROWS) - 1UL;
}

void cave_set_cell(uint8_t cx, uint8_t cy, uint8_t code)
{
    if (cx < MAP_COLS && cy < CAVE_ROWS && cave_map[cy][cx] != code) {
        cave_map[cy][cx] = code;
        cave_cells[cy][cx] = (u16)(CAVE_ATTR + code);
        cave_dirty_rows |= 1UL << cy;
    }
}

void video_commit(void)
{
    u32 stale = cave_stale_rows, dirty = cave_dirty_rows | stale;
    cave_stale_rows = cave_dirty_rows = 0;
    for (u8 r = 0; dirty; r++, stale >>= 1, dirty >>= 1) {
        if (stale & 1u) {
            const u8 *in = cave_map[r];
            u16 *out = cave_cells[r];
            for (u8 c = 0; c < MAP_COLS; c++)
                *out++ = (u16)(CAVE_ATTR + *in++);
        }
        if (dirty & 1u)
            DMA_queueDmaFast(DMA_VRAM, cave_cells[r], (u16)(VDP_BG_B + (r + PLAY_ROW) * PLANE_W * 2), MAP_COLS, 2);
    }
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

static void put_row(VDPPlane plane, u8 col, u8 row, u8 n)
{
    VDP_setTileMapDataRow(plane, row_buf, row, col, n, CPU);
}

void ui_color(ui_color_t c)
{
    text_attr = (u16)(c == UI_WHITE ? UI_ATTR : UI_ATTR + (VT_FONT - VT_UI) + (c - 1) * 64);
}

void ui_clear(void)
{
    VDP_clearPlane(BG_A, TRUE);
}

void ui_clear_row(uint8_t row)
{
    memset(row_buf, 0, sizeof(row_buf));
    put_row(BG_A, 0, row, MAP_COLS);
}

void ui_tile(uint8_t col, uint8_t row, uint8_t tile)
{
    if (col < MAP_COLS && row < FULL_ROWS)
        VDP_setTileMapXY(BG_A, (u16)(UI_ATTR + tile), col, row);
}

void ui_char(uint8_t col, uint8_t row, char ch)
{
    if (col < MAP_COLS && row < FULL_ROWS)
        VDP_setTileMapXY(BG_A, (u16)(text_attr + char_to_tile(ch)), col, row);
}

void ui_str(uint8_t col, uint8_t row, const char *s)
{
    if (row >= FULL_ROWS || col >= MAP_COLS)
        return;
    u8 n = 0;
    while (*s && col + n < MAP_COLS)
        row_buf[n++] = (u16)(text_attr + char_to_tile(*s++));
    if (n)
        put_row(BG_A, col, row, n);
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

/* ------------------------------------------------------------------ */
/* The console                                                        */
/* ------------------------------------------------------------------ */

static void bg_row(u8 row, u8 left, u8 mid, u8 right)
{
    for (u8 c = 1; c < MAP_COLS - 1; c++)
        row_buf[c] = (u16)(UI_ATTR + mid);
    row_buf[0] = (u16)(UI_ATTR + left);
    row_buf[MAP_COLS - 1] = (u16)(UI_ATTR + right);
    if (mid == UI_WELL) {
        row_buf[1] = UI_ATTR + UI_WELL_L;
        row_buf[MAP_COLS - 2] = UI_ATTR + UI_WELL_R;
    }
    put_row(BG_B, 0, row, MAP_COLS);
}

static void bg_dividers(u8 row, const u8 *cols, u8 n)
{
    while (n--)
        VDP_setTileMapXY(BG_B, UI_ATTR + UI_DIV, *cols++, row);
}

void hud_bg_init_game(void)
{
    static const u8 top[] = {10, 22, 31}, inst[] = {7, 16, 21, 27};
    bg_row(0, UI_CORNER_TL, UI_TOP_RIM, UI_CORNER_TR);
    bg_row(ROW_TOP, UI_PANEL, UI_WELL, UI_PANEL);
    bg_dividers(ROW_TOP, top, sizeof(top));
    bg_row(ROW_INST, UI_PANEL, UI_WELL, UI_PANEL);
    bg_dividers(ROW_INST, inst, sizeof(inst));
    bg_row(ROW_TICK, UI_PANEL, UI_WELL, UI_PANEL);
    bg_row(FULL_ROWS - 1, UI_CORNER_BL, UI_BOT_RIM, UI_CORNER_BR);
}
