#include "save.h"
#include "gen/world_data.h"

/* In battery RAM: the mark, g_save, and the sum of its bytes (a cartridge's
 * first power-on finds noise there, or 0xFF). */
static const u8 mark[4] = {'S', 'O', 'N', 'R'};
sonar_save_t g_save;

static u8 sum(void)
{
    const u8 *b = (const u8 *)&g_save;
    u8 s = 0x5A;
    for (u8 i = 0; i < sizeof(g_save); i++)
        s = (u8)(s + b[i]);
    return s;
}

void save_load(void)
{
    u8 *b = (u8 *)&g_save;
    bool ok = TRUE;
    SRAM_enableRO();
    for (u8 i = 0; i < sizeof(mark); i++)
        ok &= SRAM_readByte(i) == mark[i];
    for (u8 i = 0; i < sizeof(g_save); i++)
        b[i] = SRAM_readByte(sizeof(mark) + i);
    ok &= SRAM_readByte(sizeof(mark) + sizeof(g_save)) == sum();
    SRAM_disable();
    ok &= g_save.best_dive <= NPRIZES;
    for (u8 i = 0; i < 4; i++)
        ok &= g_save.last_seed[i] <= 9;
    if (!ok) {
        static const sonar_save_t fresh = {0, 0, {0, 4, 2, 7}};
        g_save = fresh;
    }
}

void save_store(void)
{
    const u8 *b = (const u8 *)&g_save;
    SRAM_enable();
    for (u8 i = 0; i < sizeof(mark); i++)
        SRAM_writeByte(i, mark[i]);
    for (u8 i = 0; i < sizeof(g_save); i++)
        SRAM_writeByte(sizeof(mark) + i, b[i]);
    SRAM_writeByte(sizeof(mark) + sizeof(g_save), sum());
    SRAM_disable();
}
