/*
 * voom_level_data.S - VOOM's e1l1 (Doom E1M1) level lumps, linked into flash
 * as read-only data.
 *
 * The lumps are 28,364 bytes. In flash, VOOM.c indexes them directly like the
 * original does, they use no RAM, and nothing reads the SD card during a frame.
 * An earlier version streamed them from the card through small LRU caches. A
 * BSP walk visits each node once per frame, so the caches never hit (217 file
 * reads per frame, measured on the host) and the screen went blank.
 *
 * `.incbin` uses the files in code/stm32/e1l1/ as they are. They are
 * preprocessed for VEXTREME, not raw WAD lumps: SIDEDEFS is 1,296 bytes rather
 * than the WAD's 19,440, because VOOM's DoomSide keeps only the 2-byte sector
 * index. A raw WAD lump will not work.
 *
 * Only the VOOM payload links this file (games/voom.mk). Sizes come from the
 * _end symbols below.
 */

	.section .rodata.voom_level_data, "a"

	.balign 4
	.global voom_lump_vertexes
voom_lump_vertexes:
	.incbin "e1l1/VERTEXES"
	.global voom_lump_vertexes_end
voom_lump_vertexes_end:

	.balign 4
	.global voom_lump_linedefs
voom_lump_linedefs:
	.incbin "e1l1/LINEDEFS"
	.global voom_lump_linedefs_end
voom_lump_linedefs_end:

	.balign 4
	.global voom_lump_sectors
voom_lump_sectors:
	.incbin "e1l1/SECTORS"
	.global voom_lump_sectors_end
voom_lump_sectors_end:

	.balign 4
	.global voom_lump_ssectors
voom_lump_ssectors:
	.incbin "e1l1/SSECTORS"
	.global voom_lump_ssectors_end
voom_lump_ssectors_end:

	.balign 4
	.global voom_lump_segs
voom_lump_segs:
	.incbin "e1l1/SEGS"
	.global voom_lump_segs_end
voom_lump_segs_end:

	.balign 4
	.global voom_lump_sidedefs
voom_lump_sidedefs:
	.incbin "e1l1/SIDEDEFS"
	.global voom_lump_sidedefs_end
voom_lump_sidedefs_end:

	.balign 4
	.global voom_lump_nodes
voom_lump_nodes:
	.incbin "e1l1/NODES"
	.global voom_lump_nodes_end
voom_lump_nodes_end:

	.balign 4
