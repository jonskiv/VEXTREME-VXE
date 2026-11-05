/*
 * VOOM.h - VOOM's interface. Based on Sprite_tm's voom.h and voom.c,
 * Copyright (C) 2015 Jeroen Domburg <jeroen at spritesmods.com>, under the
 * GNU Lesser General Public License v3 or later (see VOOM.c).
 */
#ifndef VOOM_H
#define VOOM_H

#include <stdint.h>

#define SIZEX 256
#define SIZEY 256
#define FOV (M_PI/2)
#define FARPT 250
#define NEARPT 1
#define PLHEIGHT 34
#define PLMAXJUMP 24
#define PLWIDTH 17

#define VOOM_KEY_UP 1
#define VOOM_KEY_DOWN 2
#define VOOM_KEY_LEFT 4
#define VOOM_KEY_RIGHT 8

/* Doom level-data record layouts, as stored in the lumps. DoomSec/DoomSsec/
 * DoomSide are private to VOOM.c. */
typedef struct __attribute__((packed)) {
	int16_t x;
	int16_t y;
} DoomVertex;

typedef struct __attribute__((packed)) {
	int16_t vFrom;	//start vertex
	int16_t vTo;	//end vertex
	int16_t flags;
	int16_t types;
	int16_t tag;
	int16_t sdRight;	//right side sidedef index
	int16_t sdLeft;		//left side sidedef index
} DoomLine;

typedef struct __attribute__((packed)) {
	int16_t vStart;	//vertex start
	int16_t vEnd;	//vertex end
	int16_t angle;
	int16_t linedef; //linedef index
	int16_t dir;
	int16_t offset;
} DoomSeg;

typedef struct __attribute__((packed)) {
	int16_t yhi;
	int16_t ylo;
	int16_t xlo;
	int16_t xhi;
} DoomBbox;

typedef struct __attribute__((packed)) {
	DoomVertex lineStart;
	DoomVertex lineD;
	DoomBbox bbRight;
	DoomBbox bbLeft;
	int16_t rChild;
	int16_t lChild;
} DoomNode;

/* VOOM's z-buffer (SIZEX*SIZEY/32 words = 8,192 bytes) and its 256-byte
 * full-column row, in memory the caller supplies. voom_smart.c places them in
 * the part of the running cart's image the 6809 does not read.
 *
 * Call this before voomInit()/voomDraw(). The pointers are NULL until then, and
 * nothing checks. */
void voomBindArena(unsigned int *zbmBuf, char *zbmxBuf);

void voomHandleKeys(int keys);
void voomInit(char** lvlData, int *chunkSz);
void voomDraw();



#endif
