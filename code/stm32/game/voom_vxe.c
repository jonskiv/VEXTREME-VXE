/*
 * voom_vxe.c - VOOM's one entry point for the VXE loader: register the RPCs.
 * Built with vxe/vxe_redirect.h, like every payload file.
 */
#include "voom_handler.h"
#include "../vxe/vxe_game.h"
#include "../vxt/vxt_rpc.h"

void vxe_game_init(void)
{
    vxtRpcRegister(VOOM_RPC_FRAME, voom_frame_handler);
    vxtRpcRegister(VOOM_RPC_INIT,  voom_init_handler);
}
