/*
 * voom_smart.c - VOOM's output stage. Turns the 2D lines VOOM.c finds each
 * frame into a SmartList (vxt_smart) for the 6809 to draw.
 *
 * Based on voom-vectrex.c from Sprite_tm's VOOM:
 *  Copyright (C) 2015 Jeroen Domburg <jeroen at spritesmods.com>
 * Changes:
 *  Copyright (C) 2026 Caelotronics.
 *
 * This library is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this library.  If not, see <http://www.gnu.org/licenses/>.
 *
 * veLineAdd() and the line walk in linesDraw() come from Sprite_tm's original.
 * The record output, calibration, corner welding and the frame-time meter are
 * new.
 *
 * Units. VOOM's screen is 256 x 256 raw units, and each raw unit is VOOM_UNIT
 * (96) beam units. That is the scale x rate product the original vxt_draw
 * output used, and it puts the half-width at 12,288, which fills the screen.
 *
 * Records. A line or a blanked move is one record where the hardware can reach
 * it (vxtSmartDrawHuge / vxtSmartMoveHuge). Those routines wait on Timer 1, so
 * they are correct at any scale. Each one starts from the smallest scale that
 * reaches the target in one record and searches upward for the scale whose
 * rounding lands closest, as gb_dispatch_huge() does in gamelib_beam.c. The
 * search costs STM32 time, not 6809 records.
 *
 * Sign convention: y-arg = -dy, x-arg = dx, as in VOOM's original output.
 *
 * The level lumps are in flash (game/voom_level_data.S), so nothing on the
 * frame path reads the SD card.
 *
 * Working RAM. The z-buffer, line list and weld scratch (about 13 KB) are kept
 * out of the payload's RAM, in the part of the running cart's 64 KB image that
 * the 6809 never reads (VOOM_ARENA_OFFSET below). They must not go in menuData:
 * holding the Vectrex reset button serves menuData again, and with the z-buffer
 * there the BIOS fails its copyright check and boots Mine Storm instead of the
 * menu.
 */

#include "VOOM.h"
#include "voom_smart.h"
#include "../vxt/vxt_smart.h"
#include "../gamelib/gamelib_beam.h"   /* gamelibRoundToScale() only - the
                                        * pure rounding helper, not gamelib's
                                        * run-mode/gain state machine */
#include "../vxt/vxt_cal_load.h"       /* this unit's own draw gain/offset */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* Beam units per raw VOOM unit (see the header). Changing it makes the whole
 * picture larger or smaller; nothing else here depends on it. */
#define VOOM_UNIT 96

/* Scale for the MoveBig fallback in voomMoveTo(). SM_startMoveBig_d's nop
 * padding is set for 32, so this has to change with it. */
#define VOOM_POS_SCALE 32

/* Largest rate in one record, and how far past the smallest workable scale to
 * search. Same values as GB_MAX_RATE and GB_SCALE_SEARCH_SPAN in
 * gamelib_beam.c. */
#define VOOM_MAX_RATE          100
#define VOOM_SCALE_SEARCH_SPAN  32
/* VIA_t1_cnt_lo is one byte. A VOOM delta needs at most 246 (24,576 / 100), so
 * this is only a guard. */
#define VOOM_MAX_SCALE 255

/* VOOM has no sound, so it uses the whole $0800-$1FFF SmartList window. */
#define VOOM_REGION_OFFSET VXT_SMART_OFFSET
#define VOOM_REGION_RECORDS ((0x2000 - VXT_SMART_OFFSET) / 4)

/* Line brightness, 0-127. */
#define VOOM_INTENSITY 100

/* ---------------------------------------------------------------------
 * Level lumps in flash (game/voom_level_data.S). Sizes come from the _end
 * symbols the linker sets.
 * --------------------------------------------------------------------- */
extern const char voom_lump_vertexes[], voom_lump_vertexes_end[];
extern const char voom_lump_linedefs[], voom_lump_linedefs_end[];
extern const char voom_lump_sectors[],  voom_lump_sectors_end[];
extern const char voom_lump_ssectors[], voom_lump_ssectors_end[];
extern const char voom_lump_segs[],     voom_lump_segs_end[];
extern const char voom_lump_sidedefs[], voom_lump_sidedefs_end[];
extern const char voom_lump_nodes[],    voom_lump_nodes_end[];

/* ---------------------------------------------------------------------
 * Working RAM, in the running cart's image. `extern char *cartData` has to
 * match main.c's definition, a pointer to the 64 KB image. Declared as an
 * array it still compiles, but writes go to the wrong place.
 *
 * VOOM's 6809 side uses only $0000-$1FFF: the cart code, then the SmartList
 * window. The 6809 does not read $4000 up to parmRam at $7F00 and the loader
 * does not write there (main.c's hw_ver stamp is at $7FFC), so the arena goes
 * there. It is not mirrored into the upper bank because nothing reads it. The
 * next cart load overwrites the whole buffer.
 * --------------------------------------------------------------------- */
extern char *cartData;
#define VOOM_ARENA_OFFSET 0x4000
#define VOOM_ARENA_LIMIT  0x7F00

typedef struct {
	int x;
	int y;
} Vertex;

typedef struct {
	Vertex p[2];
} Line2d;

#define LINEMAX 150

typedef struct {
	unsigned int zbm[SIZEX*SIZEY/32];   /* 8192 - VOOM.c's z-buffer      */
	char         zbmx[SIZEX];           /*  256 - full-column shortcut   */
	Line2d       lines[LINEMAX];        /* 2400 - this frame's 2D lines  */
	Vertex       anchor[LINEMAX*2];     /* 2400 - voomWeld()'s scratch   */
} VoomArena;

/* +4 for the alignment round-up in voomArena() below. If this fails, the arena
 * has grown into parmRam's window: shrink LINEMAX. */
_Static_assert(sizeof(VoomArena) + 4 <= VOOM_ARENA_LIMIT - VOOM_ARENA_OFFSET,
	"VOOM's cart-image overlay no longer fits below 0x7F00 - shrink LINEMAX");

/* cartData is a plain char array, so nothing guarantees the 4-byte
 * alignment VoomArena's `unsigned int zbm[]` needs. Round up rather than
 * depend on it. */
static VoomArena *voomArena(void)
{
	uintptr_t base = ((uintptr_t)(cartData + VOOM_ARENA_OFFSET) + 3u) & ~(uintptr_t)3u;
	return (VoomArena *)base;
}

static int lineIdx;
static int voomInited;

void veLineAdd(int xs, int ys, int xe, int ye) {
	Line2d *lines = voomArena()->lines;
	int t;
	if (lineIdx==LINEMAX) return;
	if (xs>xe) {
		t=xs; xs=xe; xe=t;
		t=ys; ys=ye; ye=t;
	}

	if (xs<0 || xs>SIZEX) return;
	if (ys<0 || ys>SIZEX) return;
	if (xe<0 || xe>SIZEX) return;
	if (ye<0 || ye>SIZEX) return;

	if (xs==xe && ys==ye) return;

	lines[lineIdx].p[0].x=xs;
	lines[lineIdx].p[0].y=ys;
	lines[lineIdx].p[1].x=xe;
	lines[lineIdx].p[1].y=ye;
	lineIdx++;
}

/* ---------------------------------------------------------------------
 * Output. Everything below is in beam units relative to screen center. The
 * beam position kept here is where the last record landed after rounding, not
 * where it was aimed, so rounding does not add up from one line to the next.
 * --------------------------------------------------------------------- */
static int32_t voomBeamY, voomBeamX;   /* landed position, 0 = center */
static int     voomCurScale;           /* last scale byte emitted; 0 = none  */

static int32_t voomPhysX(int rawX) { return ((int32_t)rawX - SIZEX/2) * VOOM_UNIT; }
static int32_t voomPhysY(int rawY) { return -(((int32_t)rawY - SIZEY/2) * VOOM_UNIT); }

static int32_t voomAbs32(int32_t v) { return (v < 0) ? -v : v; }

/* ---------------------------------------------------------------------
 * Calibration. VOOM writes its own records instead of using gamelib's draw
 * helpers, so gamelibBeamSetDrawGain()/SetOffset() do not reach it. The same
 * two corrections are applied here:
 *
 *   - Draw gain scales each delta as it is written (a line comes out shorter
 *     than asked by a fixed fraction). The landing is tracked in un-gained
 *     units, so the next delta starts from where the beam is. Tracking the
 *     gained value would turn the correction into drift.
 *   - Center offset moves the origin to the tube's real center. After a
 *     recenter the beam is at DAC zero, which is (-offY,-offX) in these units,
 *     so the next move includes the offset.
 *
 * Both are read from /calmeas.csv once per 6809 boot, by voomSmartInit() (the
 * init RPC), and not during frames. Missing or unusable data leaves them at
 * identity.
 * --------------------------------------------------------------------- */
static int16_t voomGain = 1000;        /* per thousand, 1000 = identity */
static int16_t voomOffY, voomOffX;

static int32_t voomGainApply(int32_t v) {
	if (voomGain == 1000) return v;
	return (v >= 0) ? ( (v * (int32_t)voomGain + 500) / 1000)
	                : (-((-v * (int32_t)voomGain + 500) / 1000));
}

static int32_t voomGainUnapply(int32_t v) {
	if (voomGain == 1000) return v;
	return (v >= 0) ? ( (v * 1000 + voomGain / 2) / (int32_t)voomGain)
	                : (-((-v * 1000 + voomGain / 2) / (int32_t)voomGain));
}

static void voomCalLoad(void) {
	int16_t g, oy, ox;
	/* Named explicitly: the previous cart may have left the loaders
	 * pointed at its own file. */
	vxtCalLoadSetSource(VXT_CAL_RIG_FILE, VXT_CAL_RIG_TMP, VXT_CAL_RIG_CHORD_PAD);
	if (vxtCalLoadDrawGain(&g)) voomGain = g;
	if (vxtCalLoadOffset(&oy, &ox)) { voomOffY = oy; voomOffX = ox; }
}

static void voomSetScale(int s) {
	if (s == voomCurScale) return;
	voomCurScale = s;
	vxtSmartScale((uint8_t)s);
}

/* A recenter has to follow a startMove-family record, whether or not a draw
 * run is open. Without it there is a visible artifact, which is why
 * gamelibRepositionAbs() also starts with vxtSmartMove(0, 0).
 *
 * vxtSmartMove() goes through SM_startMove_d, whose nop padding is only right
 * at scale 12 (VXT_SM_SCALE), and the scale here is whatever the last line
 * used. So the scale is set to 12 first. The move has zero length, so this
 * costs nothing. */
#define VOOM_CLOSE_SCALE 12

static void voomRecenter(void) {
	voomSetScale(VOOM_CLOSE_SCALE);
	vxtSmartMove(0, 0);
	vxtSmartRecenter();
	voomBeamY = -(int32_t)voomOffY;   /* DAC zero, in nominal units */
	voomBeamX = -(int32_t)voomOffX;
}

/* Draw (lit) or blanked move to an absolute point, in one record where the
 * hardware can reach it, using the scale search described in the header.
 *
 * Draws and moves use the same routine pair (SM_startMoveHuge_d is
 * SM_startDrawHuge_d with the beam off), the same gain and the same search.
 * Any length error is then the same for both, which only scales the picture
 * about the recenter point, so a corner lands in the same place whether the
 * beam drew into it or moved to it. When moves were chained scale-32 MoveBig
 * records without the gain, the two could disagree, and which corners opened
 * changed as the walk order changed. */
static void voomEmitTo(int32_t py, int32_t px, int lit) {
	int32_t dy = voomGainApply(py - voomBeamY);   /* delta as written */
	int32_t dx = voomGainApply(px - voomBeamX);
	int32_t maxAbs, s, need, bestS, bestErr;

	if (dy == 0 && dx == 0) return;

	maxAbs = voomAbs32(dy);
	if (voomAbs32(dx) > maxAbs) maxAbs = voomAbs32(dx);

	need = (maxAbs + VOOM_MAX_RATE - 1) / VOOM_MAX_RATE;
	if (need < 1) need = 1;
	if (need > VOOM_MAX_SCALE) need = VOOM_MAX_SCALE;   /* guard - see above */

	bestS = need;
	bestErr = -1;
	for (s = need; s <= need + VOOM_SCALE_SEARCH_SPAN && s <= VOOM_MAX_SCALE; s++) {
		int32_t ey = gamelibRoundToScale(dy, s) - dy;
		int32_t ex = gamelibRoundToScale(dx, s) - dx;
		int32_t err = voomAbs32(ey) + voomAbs32(ex);
		if (bestErr < 0 || err < bestErr) { bestErr = err; bestS = s; }
	}

	voomSetScale((int)bestS);
	if (lit) vxtSmartDrawHuge(dy, dx, (uint8_t)bestS);
	else     vxtSmartMoveHuge(dy, dx, (uint8_t)bestS);
	voomBeamY += voomGainUnapply(gamelibRoundToScale(dy, bestS));
	voomBeamX += voomGainUnapply(gamelibRoundToScale(dx, bestS));
}

static void voomDrawTo(int32_t py, int32_t px) { voomEmitTo(py, px, 1); }

/* Blanked move. Uses a scale-32 MoveBig chain only if the 6809 side did not
 * publish SM_startMoveHuge_d (VOOM.asm does). */
static void voomMoveTo(int32_t py, int32_t px) {
	int32_t dy, dx;
	if (vxtSmartHasMoveHuge()) { voomEmitTo(py, px, 0); return; }
	dy = py - voomBeamY;
	dx = px - voomBeamX;
	if (dy == 0 && dx == 0) return;
	voomSetScale(VOOM_POS_SCALE);
	vxtSmartMoveBig(dy, dx, VOOM_POS_SCALE);
	voomBeamY += gamelibRoundToScale(dy, VOOM_POS_SCALE);
	voomBeamX += gamelibRoundToScale(dx, VOOM_POS_SCALE);
}

/* ---------------------------------------------------------------------
 * Frame-time meter (button 4). Two bars along the bottom, both on one scale:
 * 600 units per ms, starting at the left edge, so the mark at screen center is
 * 20 ms (one 50 Hz refresh) and the side marks are 10 and 30 ms.
 *   upper bar: STM32 time for the previous frame
 *   lower bar: time from one frame RPC to the next (the whole frame)
 * The lower bar reaching past center means the frame ran under 50 Hz.
 * --------------------------------------------------------------------- */
#define VOOM_METER_LEFT    (-12000)
#define VOOM_METER_CYC_PER_UNIT 200   /* 120,000 cycles per ms / 600 units per ms */
#define VOOM_METER_MAX     24000      /* 40 ms */

static int      voomMeterOn;
static uint32_t voomMeterCompute, voomMeterPeriod;

void voomSmartSetMeter(int on, uint32_t compute, uint32_t period) {
	voomMeterOn = on;
	voomMeterCompute = compute;
	voomMeterPeriod = period;
}

static int32_t voomMeterLen(uint32_t cycles) {
	uint32_t u = cycles / VOOM_METER_CYC_PER_UNIT;
	return (u > VOOM_METER_MAX) ? VOOM_METER_MAX : (int32_t)u;
}

static void voomMeterDraw(void) {
	int i;
	voomRecenter();
	voomMoveTo(-11000, VOOM_METER_LEFT);
	voomDrawTo(-11000, VOOM_METER_LEFT + voomMeterLen(voomMeterCompute));
	voomMoveTo(-11800, VOOM_METER_LEFT);
	voomDrawTo(-11800, VOOM_METER_LEFT + voomMeterLen(voomMeterPeriod));
	for (i = 1; i <= 3; i++) {   /* 10, 20, 30 ms */
		int32_t x = VOOM_METER_LEFT + i * 6000;
		voomMoveTo(i == 2 ? -10400 : -10700, x);
		voomDrawTo(-12200, x);
	}
}

/* ---------------------------------------------------------------------
 * Corner welding. VOOM.c finds visible lines by scanning pixels, so lines that
 * meet at a corner often end one pixel apart: a vertical wall edge stops one
 * short of the top or bottom line (its run end is exclusive), and runs on
 * either side of a corner end and start on neighbouring pixels. Over 12,000
 * host frames, 8.8 endpoints per frame (of about 12 lines) were one pixel from
 * another endpoint with no exact match. One pixel is 96 beam units, which shows
 * as a gap, and the walk below only continues without a move when two points
 * are equal, so most lines needed a blanked move.
 *
 * Before the walk, each endpoint within one pixel of an earlier one is moved
 * onto it. Non-vertical lines go first, so a short vertical edge snaps onto the
 * corner the top or bottom line ends at. A line's two ends are not welded to
 * the same point. Points only snap to an anchor that stays put, not along a
 * chain of neighbours, so nothing moves more than one pixel.
 *
 * Host results (12,000 frames): lines that continue from the previous one went
 * from 16% to 44%, blanked moves from 10.4 to 6.9 per frame, records from 64 to
 * 55. The welded lines need at least 6.2 strokes per frame, so the walk is
 * close to that. A 2-pixel radius gives 47% and 6.5 moves, but can join points
 * that are meant to be separate.
 * --------------------------------------------------------------------- */
#define VOOM_WELD_DIST 1   /* pixels (raw VOOM units) */

static void voomWeldPass(Line2d *lines, Vertex *anchor, int *nAnchor, int vertical) {
	int i, k, a;
	for (i=0; i<lineIdx; i++) {
		if ((lines[i].p[0].x == lines[i].p[1].x) != vertical) continue;
		for (k=0; k<2; k++) {
			Vertex *p = &lines[i].p[k];
			Vertex *other = &lines[i].p[k^1];
			int best = -1, bestD = VOOM_WELD_DIST + 1;
			for (a=0; a<*nAnchor; a++) {
				int dx = abs(anchor[a].x - p->x), dy = abs(anchor[a].y - p->y);
				int d = (dx > dy) ? dx : dy;
				if (d >= bestD) continue;
				if (anchor[a].x == other->x && anchor[a].y == other->y) continue;
				bestD = d; best = a;
				if (d == 0) break;
			}
			if (best >= 0) *p = anchor[best];
			else anchor[(*nAnchor)++] = *p;
		}
	}
}

static void voomWeld(Line2d *lines) {
	Vertex *anchor = voomArena()->anchor;
	int nAnchor = 0;
	voomWeldPass(lines, anchor, &nAnchor, 0);
	voomWeldPass(lines, anchor, &nAnchor, 1);
}

/* Sprite_tm's nearest-neighbour walk from the original output code. Changes:
 * the frame is a SmartList, the endpoints are welded first, and it recenters
 * only where the chain breaks (see below). The walk keeps (x, y) in raw units,
 * and voomMoveTo()/voomDrawTo() turn each target into absolute beam units, so
 * rounding in a landing cannot put the two out of step. */
static void linesDraw(void) {
	Line2d *lines = voomArena()->lines;
	int i, j, k, d, dx, dy;
	int cd, ci, inv;
	int x=SIZEX/2,y=SIZEY/2;
	int nwr=0;

	vxtSmartBegin(VOOM_REGION_OFFSET, VOOM_REGION_RECORDS);
	voomCurScale = 0;
	voomBeamY = 0;
	voomBeamX = 0;
	vxtSmartIntensity(VOOM_INTENSITY);
	/* The frame opens with the beam at DAC zero - same as after a recenter. */
	voomBeamY = -(int32_t)voomOffY;
	voomBeamX = -(int32_t)voomOffX;

	voomWeld(lines);

	for (i=0; i<lineIdx; i++) {
		nwr++;
		//Find closest line
		cd=99999; ci=0; inv=0;
		for (j=0; j<lineIdx; j++) {
			if (lines[j].p[0].x!=-1) {
				for (k=0; k<2; k++) {
					dx=abs(lines[j].p[k].x-x);
					dy=abs(lines[j].p[k].y-y);
					if (dx>dy) d=dx; else d=dy;
					if (d<cd) {
						cd=d;
						ci=j;
						inv=k;
					}
				}
			}
		}

		dx=lines[ci].p[inv].x-x;
		dy=lines[ci].p[inv].y-y;
		//Only recenter where the chain breaks and a blanked move is needed
		//anyway. The original also recentered in the middle of a continuous
		//chain once nwr>3, so the next line started from a long move from
		//center instead of from the corner the beam was already on.
		if (dx!=0 || dy!=0) {
			if (dx>SIZEX/2 || dy>SIZEY/2 || nwr>3) {
				//Zero integrators.
				nwr=0;
				x=(SIZEX/2);
				y=(SIZEY/2);
				dx=lines[ci].p[inv].x-x;
				dy=lines[ci].p[inv].y-y;
				voomRecenter();
			}
			voomMoveTo(voomPhysY(y+dy), voomPhysX(x+dx));
			x+=dx;
			y+=dy;
		}

		dx=lines[ci].p[inv^1].x-x;
		dy=lines[ci].p[inv^1].y-y;
		voomDrawTo(voomPhysY(y+dy), voomPhysX(x+dx));
		x+=dx;
		y+=dy;

		//Poison line
		lines[ci].p[0].x=-1;
	}

	if (voomMeterOn) voomMeterDraw();
	vxtSmartEnd();
}

/* Binds the arena, reads the calibration and starts the level. The only file
 * read is in voomCalLoad(); the lumps are in flash. */
static void doInitVoom(void) {
	char *dptr[7];
	int chunkSz[7];
	VoomArena *a = voomArena();

	dptr[0]=(char *)voom_lump_vertexes;
	dptr[1]=(char *)voom_lump_linedefs;
	dptr[2]=(char *)voom_lump_sectors;
	dptr[3]=(char *)voom_lump_ssectors;
	dptr[4]=(char *)voom_lump_segs;
	dptr[5]=(char *)voom_lump_sidedefs;
	dptr[6]=(char *)voom_lump_nodes;

	chunkSz[0]=(int)(voom_lump_vertexes_end - voom_lump_vertexes);
	chunkSz[1]=(int)(voom_lump_linedefs_end - voom_lump_linedefs);
	chunkSz[2]=(int)(voom_lump_sectors_end  - voom_lump_sectors);
	chunkSz[3]=(int)(voom_lump_ssectors_end - voom_lump_ssectors);
	chunkSz[4]=(int)(voom_lump_segs_end     - voom_lump_segs);
	chunkSz[5]=(int)(voom_lump_sidedefs_end - voom_lump_sidedefs);
	chunkSz[6]=(int)(voom_lump_nodes_end    - voom_lump_nodes);

	/* Bind first - see voomBindArena() in VOOM.h. */
	voomBindArena(a->zbm, a->zbmx);
	voomCalLoad();   /* reads /calmeas.csv - see the calibration notes above */
	voomInit(dptr, chunkSz);
	voomInited=1;
}

/* Once per 6809 boot. A 6809 reset does not reset the STM32, so the level and the
 * calibration are set up again here, and the file read for the calibration happens
 * outside the frame path. */
void voomSmartInit(void) {
	voomInited=0;
	doInitVoom();
}

void voomSmartFrame(int keys) {
	if (!voomInited) doInitVoom();
	voomHandleKeys(keys);
	lineIdx=0;
	voomDraw();
	linesDraw();
}
