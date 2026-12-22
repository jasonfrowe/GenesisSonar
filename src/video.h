#ifndef VIDEO_H
#define VIDEO_H
#include <genesis.h>
#include "gen/art.h"

/*
 * RPS's video.h, for the VDP. Plane B holds the cave (rows 2-24) and, in the
 * rows around it, the HUD's backdrop; plane A holds the text. Backdrop and
 * text are high priority and the sprites low, so the opaque backdrop hides any
 * sprite that strays out of the cave (RPS clipped them by scanline).
 */

/* The cave keeps RPS's 23 rows. This screen has 16 lines less (224, not 240),
 * so the HUD is its own: a line of instruments below, as on the 7800, and
 * above a line that stays empty until there is something to say. */
#define SCREEN_W   320
#define SCREEN_H   224
#define PLAY_ROW   2
#define PLAY_Y0    (PLAY_ROW * 8)
#define PLAY_H     184
#define MAP_COLS   40
#define CAVE_ROWS  23
#define FULL_ROWS  28

#define ROW_MSG    1
#define ROW_INST   26

/* Tiles in VRAM: all of them stay resident. The cave's start at a multiple of
 * 256: the low byte of a cell is then its code in cave_map (cells_from_map()). */
#define VT_UI      TILE_USER_INDEX
#define VT_CAVE    256
#define VT_FONT    (VT_CAVE + CAVE_TILES_N) /* the font again in each colour of ui_color_t */
#define VT_SPR     (VT_FONT + FONT_TILES_N)

typedef enum { UI_WHITE, UI_CYAN, UI_GOLD, UI_RED, UI_GREEN } ui_color_t;

/* Sprite slots, front first (RPS's, in main.c). */
#define SPR_SUB        0u
#define SPR_HUNTER     1u
#define SPR_GEM_BASE   2u  /* 4 slots: 2..5 */
#define SPR_DEC_BASE   6u  /* 3 slots: 6..8 */
#define SPR_BEAR_BASE  9u  /* 4 slots: 9..12 */
#define SPR_BOOM      13u  /* 1 slot */
#define SPR_BUB_BASE  14u  /* 6 slots: 14..19 */
#define SPR_RING_BASE 20u  /* 24 slots: last, so a crowded line loses sparks first */
#define SPR_TOTAL_COUNT 44u

extern uint8_t cave_map[CAVE_ROWS][MAP_COLS];

/* How late the frame is: the line, counted from the start of the vblank (262
 * a frame, 313 on PAL). The VDP's counter runs 224-234, jumps back to 229,
 * then wraps to 0 for the display (NTSC). On PAL it runs 224-258 (its low
 * byte), jumps back to 202, then wraps: 224-255 come twice, 57 lines apart,
 * and count as the first time, so part of a PAL vblank looks earlier than it
 * is (and its lines 32-34 later). The display's lines are right. */
#define PAL_SLACK (IS_PAL_SYSTEM ? 50u : 0u) /* the lines PAL has more */
static inline u16 video_line(void)
{
    u8 v = (u8)GET_VCOUNTER;
    if (v >= 224)
        return (u16)(v - 224);
    if (IS_PAL_SYSTEM)
        return (v >= 202 && GET_VDP_STATUS(VDP_VBLANK_FLAG)) ? (u16)(v - 167) : (u16)(v + 89);
    return (u16)(v + 38);
}

void video_init(void);
void video_set_cave_depth(uint8_t row_depth);
/* The next video_set_cave_depth() loads its palette, whatever was there. */
void video_forget_depth(void);
/* The shimmer of the surface, while the game is played; the logo's pulse. */
void video_animate(uint8_t frame);
void video_animate_title(uint8_t frame);
/* Queues what changed for the next vblank. */
void video_commit(void);

/* The cave: cave_map holds a tile code (shape * 4 + brightness) per cell.
 * cave_set_cell() changes one; after writing cave_map itself, mark the row. */
void cave_mark_row(uint8_t row);
void cave_mark_all(void);
void cave_set_cell(uint8_t cx, uint8_t cy, uint8_t code);
/* The same, unchecked, for the ping: `at` is cy * MAP_COLS + cx. */
void cave_put(uint16_t at, uint8_t cy, uint8_t code);

/* Place a frame of a sheet of gen/art.h (SPR(SUB, frame, hflip)) with its
 * middle at (x, y). */
#define SPR_ATTR(sheet, frame, hflip) \
    TILE_ATTR_FULL(sheet##_PAL, FALSE, FALSE, hflip, VT_SPR + sheet##_TILE + (frame) * sheet##_STEP)
#define SPR(sheet, frame, hflip) SPR_ATTR(sheet, frame, hflip), sheet##_SIZE
void spr_place(uint8_t idx, uint16_t attr, uint8_t size, int16_t x, int16_t y);
void spr_hide(uint8_t idx);
void spr_hide_all(void);

/* Text and icons on plane A. They are drawn into RAM and go to VRAM with
 * video_commit(), so a row can be cleared and drawn again without a flicker. */
void ui_color(ui_color_t c); /* of the text that follows */
void ui_clear(void);
void ui_clear_row(uint8_t row);
void ui_tile(uint8_t col, uint8_t row, uint8_t tile);
void ui_char(uint8_t col, uint8_t row, char ch);
void ui_str(uint8_t col, uint8_t row, const char *s);
void ui_center(uint8_t row, const char *s);
void ui_num(uint8_t col, uint8_t row, uint16_t val, uint8_t width, bool zero_pad);
void ui_draw_air_bar(uint8_t col, uint8_t row, uint8_t cells, uint8_t air, uint8_t air_max, bool low_blink);

void ui_draw_logo(uint8_t col0, uint8_t row0);
void ui_line(uint8_t col, uint8_t row, uint8_t n); /* a dashed green rule */

/* Backdrops on plane B. */
void hud_bg_init_game(void);
void hud_bg_init_chart(void);
#define QUIT_ROW 8 /* the quit box: 11 rows */
void hud_bg_init_quit(void);
void scope_bg_fill(void);

#endif
