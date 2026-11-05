/*
 * voom_handler.c - the STM32 side of VOOM: one RPC per frame and one at 6809 boot.
 *
 * The renderer is game/VOOM.c (Sprite_tm's Doom E1M1 wireframe renderer, unchanged)
 * and game/voom_smart.c (the SmartList output stage). This file turns the joystick
 * into VOOM's key bits and calls them.
 *
 * Input: vxt_input reports the stick axes as signed bytes. VOOM's own mapping is
 * +X = right and +Y = up. If left/right or up/down feels reversed on the console,
 * flip the sign tests below.
 */

#include <stdint.h>
#include <libopencm3/cm3/dwt.h>   /* dwt_read_cycle_counter() */
#include "../vxt/vxt_input.h"
#include "VOOM.h"
#include "voom_smart.h"
#include "voom_handler.h"

static int voom_keys(volatile uint8_t *parm)
{
    int8_t jx = vxtInJoyX(parm);
    int8_t jy = vxtInJoyY(parm);
    int keys = 0;

    if (jx > 0)      keys |= VOOM_KEY_RIGHT;
    else if (jx < 0) keys |= VOOM_KEY_LEFT;

    if (jy > 0)      keys |= VOOM_KEY_UP;
    else if (jy < 0) keys |= VOOM_KEY_DOWN;

    return keys;
}

/* Frame-time meter, toggled by button 4 (see voomMeterDraw() in voom_smart.c). The
 * STM32 time shown is the previous frame's, since this frame's is not known until
 * its list is built. */
static int      voom_meter_on;
static uint32_t voom_last_entry, voom_last_compute;

/* Per frame: one VOOM frame -> SmartList at VXT_SMART_OFFSET. No file access here. */
void voom_frame_handler(uint8_t id, volatile uint8_t *parm)
{
    uint32_t entry = dwt_read_cycle_counter();
    uint32_t period = entry - voom_last_entry;
    (void)id;

    voom_last_entry = entry;
    if (vxtInBtn4(parm)) voom_meter_on = !voom_meter_on;
    voomSmartSetMeter(voom_meter_on, voom_last_compute, period);

    voomSmartFrame(voom_keys(parm));

    voom_last_compute = dwt_read_cycle_counter() - entry;
}

/* Once per 6809 boot: set the level up and read the calibration from the card. */
void voom_init_handler(uint8_t id, volatile uint8_t *parm)
{
    (void)id; (void)parm;
    voomSmartInit();
}
