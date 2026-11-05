# games/voom.mk - registers the game "voom" (Sprite_tm's Doom E1M1 wireframe renderer) with the VXE build.
# All paths are relative to code/stm32. The level lumps are in e1l1/ and are linked in from game/voom_level_data.S.
GAME_TITLE     := VOOM       # the bundle is named <GAME_TITLE>.vxe
GAME_OBJS      := game/VOOM.o game/voom_smart.o game/voom_level_data.o game/voom_handler.o game/voom_vxe.o
GAME_CFLAGS    :=
GAME_6809_DIR  := VOOM       # code/app6809/<dir>/<asm>.asm
GAME_6809_ASM  := VOOM
