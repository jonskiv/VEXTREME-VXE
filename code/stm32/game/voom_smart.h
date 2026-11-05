/*
 * voom_smart.h - VOOM's output stage (see voom_smart.c).
 * Copyright (C) 2026 Caelotronics.
 */
#ifndef VOOM_SMART_H
#define VOOM_SMART_H

#include <stdint.h>

/* Run one VOOM frame: apply `keys` (VOOM_KEY_* bits from VOOM.h), run the
 * renderer, and write the frame's SmartList at VXT_SMART_OFFSET. No file access:
 * the 6809 waits while this runs, so a slow call here blanks the screen. */
void voomSmartFrame(int keys);

/* Once per 6809 boot (the init RPC): bind the arena, load this console's calibration
 * from the card, and start the level over. */
void voomSmartInit(void);

/* Frame-time meter, drawn along the bottom of the next frame when `on`. Both times
 * are STM32 cycles (120 MHz): `compute` is the STM32's time for one frame,
 * `period` the time from one frame RPC to the next. */
void voomSmartSetMeter(int on, uint32_t compute, uint32_t period);

#endif /* VOOM_SMART_H */
