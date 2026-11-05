/*
 * voom_handler.h - VOOM's two RPC handlers (see voom_handler.c).
 */
#ifndef VOOM_HANDLER_H
#define VOOM_HANDLER_H

#include <stdint.h>

/* The two RPC IDs. They must be inside 64-79 and match code/app6809/VOOM/VOOM.asm. */
#define VOOM_RPC_FRAME  77   /* per frame: one VOOM frame */
#define VOOM_RPC_INIT   78   /* once per 6809 boot: level and calibration */

void voom_frame_handler(uint8_t id, volatile uint8_t *parm);
void voom_init_handler(uint8_t id, volatile uint8_t *parm);

#endif /* VOOM_HANDLER_H */
