//Copyright Paul Reiche, Fred Ford. 1992-2002

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#include "process.h"

#include "races.h"
#include "collide.h"
#include "options.h"
#include "settings.h"
#include "setup.h"
#include "sounds.h"
#include "hyper.h"
#include "element.h"
#include "battle.h"
#include "weapon.h"
#include "libs/graphics/drawable.h"
#include "libs/graphics/drawcmd.h"
#include "libs/graphics/gfx_common.h"
#include "libs/log.h"
#include "libs/misc.h"
#ifdef UQM_3DS
#	include "uqm3ds.h"
#endif


//#define DEBUG_PROCESS

COUNT DisplayFreeList;
PRIMITIVE DisplayArray[MAX_DISPLAY_PRIMS];
extern POINT SpaceOrg;

SIZE zoom_out = 1 << ZOOM_SHIFT;
static SIZE opt_max_zoom_out;

#ifdef UQM_3DS
// [3DS port] In-between frames.
//
// The game moves everything one step at a time, 24 steps a second in
// battle and HyperSpace and 30 in a solar system, and draws a picture only
// after each step. Speeds, turning and weapons are all counted in steps,
// so the steps cannot come more often without changing the game. Instead,
// until the next step is due, Tween_Wait() draws the picture again at every
// refresh of the screen, with everything between where the last two steps
// put it: everything is shown a step late, moving evenly from one place
// the game really gave it to the next. A step's own picture is drawn the
// same way, for the refresh it is drawn at, which comes up to one refresh
// after the step was due. Something new starts from where its velocity
// says it came from. (Guessing ahead instead, by velocity, made things
// shake on a console: whatever the guess got wrong, the next step put
// right with a jump back, 24 times a second.)
//
// None of this changes the game: the pictures are drawn from a copy of the
// display list, so the game's own coordinates are never touched, and the
// steps come exactly as often as before (see Tween_Wait()).

#define TWEEN_SHIFT     8
		// motion is kept in 1/256 of a pixel, and the time in 1/256 of a step
#define TWEEN_MAX_JUMP  32
		// pixels; anything that moved further than that in one step jumped
		// (wrapped around the arena, teleported) rather than moved
#define TWEEN_NEAR_SHIP 64
		// pixels; something new that starts this close to its ship (a
		// laser, a shot) moves with the ship in its first step
#define TWEEN_MAX_JOLT  12
		// pixels a step; the view scrolling that much faster or slower
		// than in the step before jumped (a ship teleported or warped in)

typedef struct
{
	DWORD step;
			// the step that last drew it
	DWORD noted;
			// the step in which it was an element's
	BOOLEAN fresh;
			// given to a new element since it was last drawn
	BOOLEAN fine;
			// fx and fy were worked out in this step
	GRAPHICS_PRIM type;
	POINT at[2];
			// where the step drew it (both ends, for a line)
	SDWORD bx[2], by[2];
			// the same, in 1/256 pixel: from the element's own position
			// where there is one, so that rounding to whole pixels comes
			// out the same in every picture
	SDWORD fx, fy;
			// the element's position in 1/256 pixel
	SDWORD vx, vy;
			// the element's velocity plus the scrolling, 1/256 pixel a step
	COUNT owner;
			// the display prim of the ship the element belongs to, if any
			// (else MAX_DISPLAY_PRIMS)
	BOOLEAN withOwner;
			// new in this step: moved in between as its ship is
	SDWORD dx[2], dy[2];
			// how it is moved in between, 1/256 pixel a step
} TWEEN_PRIM;

static TWEEN_PRIM tween[MAX_DISPLAY_PRIMS];
static PRIMITIVE tweenPrims[MAX_DISPLAY_PRIMS];
		// the copy of the display list that the pictures are drawn from
static PRIM_LINKS tweenLinks;
static DWORD tweenSerial = 1;
		// counts steps (from 2, so that a primitive no step has drawn,
		// whose "step" is 0, never looks as if the last step drew it)
static SIZE tweenZoom;
static POINT tweenScroll;
		// how far the last step scrolled the view, in world units
static SDWORD tweenScrollX, tweenScrollY;
		// the same in 1/256 pixel, from the step before
static BOOLEAN tweenCanDraw;
		// the last step can be drawn in between
static BOOLEAN tweenTimed;
		// Tween_Wait() timed the coming step
static TimeCount tweenDue;
		// when the coming step was due
static TimeCount tweenFrameTime;
		// the refresh that the coming step is drawn for
static TimeCount tweenSnapTime;
		// when the last step was due
static TimeCount tweenPeriod;
		// the time from step to step
static SDWORD tweenLateAvg;
		// how late the steps start, in 1/16 of a timer tick, averaged
static TimeCount tweenRestUntil;
		// no pictures in between until then
#define TWEEN_LATE_LIMIT  (ONE_SECOND * 19 / 1000)
		// later than that on average, steps are not getting their time:
		// with a step due somewhere between two refreshes, a step that
		// gets its time starts less than a refresh (1/60 s) late
#endif

#if 0
static inline void
CALC_ZOOM_STUFF (COUNT* idx, COUNT* sc)
{
	int i, z;

	z = 1 << ZOOM_SHIFT;
	for (i = 0; (z <<= 1) <= zoom_out; i++)
		;
	*idx = i;
	*sc = ((1 << i) << (ZOOM_SHIFT + 8)) / zoom_out;
}
#else
static inline void
CALC_ZOOM_STUFF (COUNT* idx, COUNT* sc)
{
	int i;

	if (zoom_out < 2 << ZOOM_SHIFT)
		i = 0;
	else if (zoom_out < 4 << ZOOM_SHIFT)
		i = 1;
	else
		i = 2;
	*idx = i;
	*sc = (1 << (i + ZOOM_SHIFT + 8)) / zoom_out;
}
#endif

HELEMENT
AllocElement (void)
{
	HELEMENT hElement;

	hElement = AllocLink (&disp_q);
	if (hElement)
	{
		ELEMENT *ElementPtr;

		LockElement (hElement, &ElementPtr);
		memset (ElementPtr, 0, sizeof (*ElementPtr));
		ElementPtr->PrimIndex = AllocDisplayPrim ();
		if (ElementPtr->PrimIndex == END_OF_LIST)
		{
			log_add (log_Error, "AllocElement: Out of display prims!");
			explode ();
		}
#ifdef UQM_3DS
		// [3DS port] Whatever had this primitive before, this is not it:
		// its last move says nothing about this one's.
		if (ElementPtr->PrimIndex < MAX_DISPLAY_PRIMS)
			tween[ElementPtr->PrimIndex].fresh = TRUE;
#endif
		SetPrimType (&DisplayArray[ElementPtr->PrimIndex], NO_PRIM);
		UnlockElement (hElement);
	}

	return (hElement);
}

void
FreeElement (HELEMENT hElement)
{
	if (hElement)
	{
		ELEMENT *ElementPtr;

		LockElement (hElement, &ElementPtr);
		FreeDisplayPrim (ElementPtr->PrimIndex);
		UnlockElement (hElement);

		FreeLink (&disp_q, hElement);
	}
}

void
SetUpElement (ELEMENT *ElementPtr)
{
	ElementPtr->next = ElementPtr->current;
	if (CollidingElement (ElementPtr))
	{
		InitIntersectStartPoint (ElementPtr);
		InitIntersectEndPoint (ElementPtr);
		InitIntersectFrame (ElementPtr);
	}
}

static void
PreProcess (ELEMENT *ElementPtr)
{
	ELEMENT_FLAGS state_flags;

	if (ElementPtr->life_span == 0)
	{
		if (ElementPtr->pParent) /* untarget this dead element */
			Untarget (ElementPtr);

		ElementPtr->state_flags |= DISAPPEARING;
		if (ElementPtr->death_func)
			(*ElementPtr->death_func) (ElementPtr);
	}

	state_flags = ElementPtr->state_flags;
	if (!(state_flags & DISAPPEARING))
	{
		if (state_flags & APPEARING)
		{
			SetUpElement (ElementPtr);

			if (state_flags & PLAYER_SHIP)
				state_flags &= ~APPEARING; /* want to preprocess ship */
		}

		if (ElementPtr->preprocess_func && !(state_flags & APPEARING))
		{
			(*ElementPtr->preprocess_func) (ElementPtr);

			state_flags = ElementPtr->state_flags;
			if ((state_flags & CHANGING) && CollidingElement (ElementPtr))
				InitIntersectFrame (ElementPtr);
		}

		if (!(state_flags & IGNORE_VELOCITY))
		{
			SIZE delta_x, delta_y;

			GetNextVelocityComponents (&ElementPtr->velocity,
					&delta_x, &delta_y, 1);
			if (delta_x != 0 || delta_y != 0)
			{
				state_flags |= CHANGING;
				ElementPtr->next.location.x += delta_x;
				ElementPtr->next.location.y += delta_y;
			}
		}

		if (CollidingElement (ElementPtr))
			InitIntersectEndPoint (ElementPtr);

		if (state_flags & FINITE_LIFE)
			--ElementPtr->life_span;
	}

	ElementPtr->state_flags = (state_flags & ~(POST_PROCESS | COLLISION))
			| PRE_PROCESS;
}

static void
PostProcess (ELEMENT *ElementPtr)
{
	if (ElementPtr->postprocess_func)
		(*ElementPtr->postprocess_func) (ElementPtr);
	ElementPtr->current = ElementPtr->next;

	if (CollidingElement (ElementPtr))
	{
		InitIntersectStartPoint (ElementPtr);
		InitIntersectEndPoint (ElementPtr);
	}

	ElementPtr->state_flags = (ElementPtr->state_flags
			& ~(PRE_PROCESS | CHANGING | APPEARING))
			| POST_PROCESS;
}

static COUNT
CalcReduction (SIZE dx, SIZE dy)
{
	COUNT next_reduction;

#ifdef KDEBUG
	log_add (log_Debug, "CalcReduction:");
#endif

	if (optMeleeScale == TFB_SCALE_STEP)
	{
		SIZE sdx, sdy;

		if (LOBYTE (GLOBAL (CurrentActivity)) > IN_ENCOUNTER)
			return (0);

		sdx = dx;
		sdy = dy;
		for (next_reduction = MAX_VIS_REDUCTION;
				(dx <<= REDUCTION_SHIFT) <= TRANSITION_WIDTH
				&& (dy <<= REDUCTION_SHIFT) <= TRANSITION_HEIGHT
				&& next_reduction > 0;
				next_reduction -= REDUCTION_SHIFT)
			;

				/* check for "real" zoom in */
		if (next_reduction < zoom_out
				&& zoom_out <= MAX_VIS_REDUCTION)
		{
#define HYSTERESIS_X DISPLAY_TO_WORLD(24)
#define HYSTERESIS_Y DISPLAY_TO_WORLD(20)
		if (((sdx + HYSTERESIS_X)
				<< (MAX_VIS_REDUCTION - next_reduction)) > TRANSITION_WIDTH
				|| ((sdy + HYSTERESIS_Y)
				<< (MAX_VIS_REDUCTION - next_reduction)) > TRANSITION_HEIGHT)
		   /* if we don't zoom in, we want to stay at next+1 */
		   next_reduction += REDUCTION_SHIFT;
		}

		if (next_reduction == 0
				&& LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE)
			next_reduction += REDUCTION_SHIFT;
	}
	else
	{
		if (LOBYTE (GLOBAL (CurrentActivity)) > IN_ENCOUNTER)
			return (1 << ZOOM_SHIFT);
			
		dx = (dx * MAX_ZOOM_OUT) / (LOG_SPACE_WIDTH >> 2);
		if (dx < (1 << ZOOM_SHIFT))
			dx = 1 << ZOOM_SHIFT;
		else if (dx > MAX_ZOOM_OUT)
			dx = MAX_ZOOM_OUT;
			
		dy = (dy * MAX_ZOOM_OUT) / (LOG_SPACE_HEIGHT >> 2);
		if (dy < (1 << ZOOM_SHIFT))
			dy = 1 << ZOOM_SHIFT;
		else if (dy > MAX_ZOOM_OUT)
			dy = MAX_ZOOM_OUT;
			
		if (dy > dx)
			next_reduction = dy;
		else
			next_reduction = dx;

		if (next_reduction < (2 << ZOOM_SHIFT)
				&& LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE)
			next_reduction = (2 << ZOOM_SHIFT);
	}

#ifdef KDEBUG
	log_add (log_Debug, "CalcReduction: exit");
#endif

	return (next_reduction);
}

static VIEW_STATE
CalcView (POINT *pNewScrollPt, SIZE next_reduction,
		SIZE *pdx, SIZE *pdy, COUNT ships_alive)
{
	SIZE dx, dy;
	VIEW_STATE view_state;

#ifdef KDEBUG
	log_add (log_Debug, "CalcView:");
#endif
	dx = ((COORD)(LOG_SPACE_WIDTH >> 1) - pNewScrollPt->x);
	dy = ((COORD)(LOG_SPACE_HEIGHT >> 1) - pNewScrollPt->y);
	dx = WRAP_DELTA_X (dx);
	dy = WRAP_DELTA_Y (dy);
	if (ships_alive == 1)
	{
#define ORG_JUMP_X ((SIZE)DISPLAY_ALIGN(LOG_SPACE_WIDTH / 75))
#define ORG_JUMP_Y ((SIZE)DISPLAY_ALIGN(LOG_SPACE_HEIGHT / 75))
		if (dx > ORG_JUMP_X)
			dx = ORG_JUMP_X;
		else if (dx < -ORG_JUMP_X)
			dx = -ORG_JUMP_X;
		if (dy > ORG_JUMP_Y)
			dy = ORG_JUMP_Y;
		else if (dy < -ORG_JUMP_Y)
			dy = -ORG_JUMP_Y;
	}

	if ((dx || dy) && inHQSpace ())
		MoveSIS (&dx, &dy);

	if (zoom_out == next_reduction)
		view_state = dx == 0 && dy == 0 && !inHQSpace ()
				? VIEW_STABLE : VIEW_SCROLL;
	else
	{
		if (optMeleeScale == TFB_SCALE_STEP)
		{
			SpaceOrg.x = (COORD)(LOG_SPACE_WIDTH >> 1)
					- (LOG_SPACE_WIDTH >> ((MAX_REDUCTION + 1)
					- next_reduction));
			SpaceOrg.y = (COORD)(LOG_SPACE_HEIGHT >> 1)
					- (LOG_SPACE_HEIGHT >> ((MAX_REDUCTION + 1)
					- next_reduction));
		}
		else
		{
#define ZOOM_JUMP ((1 << ZOOM_SHIFT) >> 3)
			if (ships_alive == 1
					&& zoom_out > next_reduction
					&& zoom_out <= MAX_ZOOM_OUT
					&& zoom_out - next_reduction > ZOOM_JUMP)
				next_reduction = zoom_out - ZOOM_JUMP;
				
			// Always align the origin on a whole pixel to reduce the
			// amount of object positioning jitter
			SpaceOrg.x = DISPLAY_ALIGN((int)(LOG_SPACE_WIDTH >> 1) -
					(LOG_SPACE_WIDTH * next_reduction / (MAX_ZOOM_OUT << 2)));
			SpaceOrg.y = DISPLAY_ALIGN((int)(LOG_SPACE_HEIGHT >> 1) -
					(LOG_SPACE_HEIGHT * next_reduction / (MAX_ZOOM_OUT << 2)));
		}
		zoom_out = next_reduction;
		view_state = VIEW_CHANGE;
	}

	if (LOBYTE (GLOBAL (CurrentActivity)) <= IN_HYPERSPACE)
		MoveGalaxy (view_state, dx, dy);

	*pdx = dx;
	*pdy = dy;

#ifdef KDEBUG
	log_add (log_Debug, "CalcView: exit");
#endif
	return (view_state);
}


static ELEMENT_FLAGS
ProcessCollisions (HELEMENT hSuccElement, ELEMENT *ElementPtr,
		TIME_VALUE min_time, ELEMENT_FLAGS process_flags)
{
	HELEMENT hTestElement;

	while ((hTestElement = hSuccElement) != 0)
	{
		ELEMENT *TestElementPtr;

		LockElement (hTestElement, &TestElementPtr);
		if (!(TestElementPtr->state_flags & process_flags))
			PreProcess (TestElementPtr);
		hSuccElement = GetSuccElement (TestElementPtr);

		if (TestElementPtr == ElementPtr)
		{
			UnlockElement (hTestElement);
			continue;
		}

		if (CollisionPossible (TestElementPtr, ElementPtr))
		{
			ELEMENT_FLAGS state_flags, test_state_flags;
			TIME_VALUE time_val;

			state_flags = ElementPtr->state_flags;
			test_state_flags = TestElementPtr->state_flags;
			if (((state_flags | test_state_flags) & FINITE_LIFE)
					&& (((state_flags & APPEARING)
					&& ElementPtr->life_span > 1)
					|| ((test_state_flags & APPEARING)
					&& TestElementPtr->life_span > 1)))
				time_val = 0;
			else
			{
				while ((time_val = DrawablesIntersect (&ElementPtr->IntersectControl,
						&TestElementPtr->IntersectControl, min_time)) == 1
						&& !((state_flags | test_state_flags) & FINITE_LIFE))
				{
#ifdef DEBUG_PROCESS
					log_add (log_Debug, "BAD NEWS 0x%x <--> 0x%x", ElementPtr,
							TestElementPtr);
#endif /* DEBUG_PROCESS */
					if (state_flags & COLLISION)
					{
						InitIntersectEndPoint (TestElementPtr);
						TestElementPtr->IntersectControl.IntersectStamp.origin =
								TestElementPtr->IntersectControl.EndPoint;
						time_val = DrawablesIntersect (&ElementPtr->IntersectControl,
								&TestElementPtr->IntersectControl, 1);
						InitIntersectStartPoint (TestElementPtr);
					}

					if (time_val == 1)
					{
						FRAME CurFrame, NextFrame,
								TestCurFrame, TestNextFrame;

						CurFrame = ElementPtr->current.image.frame;
						NextFrame = ElementPtr->next.image.frame;
						TestCurFrame = TestElementPtr->current.image.frame;
						TestNextFrame = TestElementPtr->next.image.frame;
						if (NextFrame == CurFrame
								&& TestNextFrame == TestCurFrame)
						{
							if (test_state_flags & APPEARING)
							{
								do_damage (TestElementPtr, TestElementPtr->hit_points);
								if (TestElementPtr->pParent) /* untarget this dead element */
									Untarget (TestElementPtr);

								TestElementPtr->state_flags |= (COLLISION | DISAPPEARING);
								if (TestElementPtr->death_func)
									(*TestElementPtr->death_func) (TestElementPtr);
							}
							if (state_flags & APPEARING)
							{
								do_damage (ElementPtr, ElementPtr->hit_points);
								if (ElementPtr->pParent) /* untarget this dead element */
									Untarget (ElementPtr);

								ElementPtr->state_flags |= (COLLISION | DISAPPEARING);
								if (ElementPtr->death_func)
									(*ElementPtr->death_func) (ElementPtr);

								UnlockElement (hTestElement);
								return (COLLISION);
							}

							time_val = 0;
						}
						else
						{
							if (GetFrameIndex (CurFrame) !=
									GetFrameIndex (NextFrame))
								ElementPtr->next.image.frame =
										SetEquFrameIndex (NextFrame,
										CurFrame);
							else if (NextFrame != CurFrame)
							{
								ElementPtr->next.image =
										ElementPtr->current.image;
								if (ElementPtr->life_span > NORMAL_LIFE)
									ElementPtr->life_span = NORMAL_LIFE;
							}

							if (GetFrameIndex (TestCurFrame) !=
									GetFrameIndex (TestNextFrame))
								TestElementPtr->next.image.frame =
										SetEquFrameIndex (TestNextFrame,
										TestCurFrame);
							else if (TestNextFrame != TestCurFrame)
							{
								TestElementPtr->next.image =
										TestElementPtr->current.image;
								if (TestElementPtr->life_span > NORMAL_LIFE)
									TestElementPtr->life_span = NORMAL_LIFE;
							}

							InitIntersectStartPoint (ElementPtr);
							InitIntersectEndPoint (ElementPtr);
							InitIntersectFrame (ElementPtr);
							if (state_flags & PLAYER_SHIP)
							{
								STARSHIP *StarShipPtr;

								GetElementStarShip (ElementPtr, &StarShipPtr);
								StarShipPtr->ShipFacing =
										GetFrameIndex (
										ElementPtr->next.image.frame);
							}

							InitIntersectStartPoint (TestElementPtr);
							InitIntersectEndPoint (TestElementPtr);
							InitIntersectFrame (TestElementPtr);
							if (test_state_flags & PLAYER_SHIP)
							{
								STARSHIP *StarShipPtr;

								GetElementStarShip (TestElementPtr, &StarShipPtr);
								StarShipPtr->ShipFacing =
										GetFrameIndex (
										TestElementPtr->next.image.frame);
							}
						}
					}

					if (time_val == 0)
					{
						InitIntersectEndPoint (ElementPtr);
						InitIntersectEndPoint (TestElementPtr);

						break;
					}
				}
			}

			if (time_val > 0)
			{
				POINT SavePt, TestSavePt;

#ifdef DEBUG_PROCESS
				log_add (log_Debug, "0x%x <--> 0x%x at %u", ElementPtr,
						TestElementPtr, time_val);
#endif /* DEBUG_PROCESS */
				SavePt = ElementPtr->IntersectControl.EndPoint;
				TestSavePt = TestElementPtr->IntersectControl.EndPoint;
				InitIntersectEndPoint (ElementPtr);
				InitIntersectEndPoint (TestElementPtr);
				if (time_val == 1
						|| (((state_flags & COLLISION)
						|| !ProcessCollisions (hSuccElement, ElementPtr,
						time_val - 1, process_flags))
						&& ((test_state_flags & COLLISION)
						|| !ProcessCollisions (
						!(TestElementPtr->state_flags & APPEARING) ?
						GetSuccElement (ElementPtr) :
						GetHeadElement (), TestElementPtr,
						time_val - 1, process_flags))))
				{
					state_flags = ElementPtr->state_flags;
					test_state_flags = TestElementPtr->state_flags;

#ifdef DEBUG_PROCESS
					log_add (log_Debug, "PROCESSING 0x%x <--> 0x%x at %u",
							ElementPtr, TestElementPtr, time_val);
#endif /* DEBUG_PROCESS */
					if (test_state_flags & PLAYER_SHIP)
					{
						(*TestElementPtr->collision_func) (
								TestElementPtr, &TestSavePt,
								ElementPtr, &SavePt
								);
						(*ElementPtr->collision_func) (
								ElementPtr, &SavePt,
								TestElementPtr, &TestSavePt
								);
					}
					else
					{
						(*ElementPtr->collision_func) (
								ElementPtr, &SavePt,
								TestElementPtr, &TestSavePt
								);
						(*TestElementPtr->collision_func) (
								TestElementPtr, &TestSavePt,
								ElementPtr, &SavePt
								);
					}

					if (TestElementPtr->state_flags & COLLISION)
					{
						if (!(test_state_flags & COLLISION))
						{
							TestElementPtr->IntersectControl.IntersectStamp.origin =
									TestSavePt;
							TestElementPtr->next.location.x =
									DISPLAY_TO_WORLD (TestSavePt.x);
							TestElementPtr->next.location.y =
									DISPLAY_TO_WORLD (TestSavePt.y);
							InitIntersectEndPoint (TestElementPtr);
						}
					}

					if (ElementPtr->state_flags & COLLISION)
					{
						if (!(state_flags & COLLISION))
						{
							ElementPtr->IntersectControl.IntersectStamp.origin =
									SavePt;
							ElementPtr->next.location.x =
									DISPLAY_TO_WORLD (SavePt.x);
							ElementPtr->next.location.y =
									DISPLAY_TO_WORLD (SavePt.y);
							InitIntersectEndPoint (ElementPtr);

							if (!(state_flags & FINITE_LIFE) &&
									!(test_state_flags & FINITE_LIFE))
							{
								collide (ElementPtr, TestElementPtr);

								ProcessCollisions (GetHeadElement (), ElementPtr,
										MAX_TIME_VALUE, process_flags);
								ProcessCollisions (GetHeadElement (), TestElementPtr,
										MAX_TIME_VALUE, process_flags);
							}
						}
						UnlockElement (hTestElement);
						return (COLLISION);
					}

					if (!CollidingElement (ElementPtr))
					{
						ElementPtr->state_flags |= COLLISION;
						UnlockElement (hTestElement);
						return (COLLISION);
					}
				}
			}
		}

		UnlockElement (hTestElement);
	}

	return (ElementPtr->state_flags & COLLISION);
}

static VIEW_STATE
PreProcessQueue (SIZE *pscroll_x, SIZE *pscroll_y)
{
	SIZE min_reduction, max_reduction;
	COUNT sides_active;
	POINT Origin;
	HELEMENT hElement;
	COUNT ships_alive;

#ifdef KDEBUG
	log_add (log_Debug, "PreProcess:");
#endif
	sides_active = (battle_counter[0] ? 1 : 0)
			+ (battle_counter[1] ? 1 : 0);

	if (optMeleeScale == TFB_SCALE_STEP)
		min_reduction = max_reduction = MAX_VIS_REDUCTION + 1;
	else
		min_reduction = max_reduction = MAX_ZOOM_OUT + (1 << ZOOM_SHIFT);

	Origin.x = (COORD)(LOG_SPACE_WIDTH >> 1);
	Origin.y = (COORD)(LOG_SPACE_HEIGHT >> 1);

	hElement = GetHeadElement ();
	ships_alive = 0;
	while (hElement != 0)
	{
		ELEMENT *ElementPtr;
		HELEMENT hNextElement;

		LockElement (hElement, &ElementPtr);

		if (!(ElementPtr->state_flags & PRE_PROCESS))
			PreProcess (ElementPtr);
		hNextElement = GetSuccElement (ElementPtr);

		if (CollidingElement (ElementPtr)
				&& !(ElementPtr->state_flags & COLLISION))
			ProcessCollisions (hNextElement, ElementPtr,
					MAX_TIME_VALUE, PRE_PROCESS);

		if (ElementPtr->state_flags & PLAYER_SHIP)
		{
			SIZE dx, dy;

			ships_alive++;
			if (max_reduction > opt_max_zoom_out
					&& min_reduction > opt_max_zoom_out)
			{
				Origin.x = DISPLAY_ALIGN (ElementPtr->next.location.x);
				Origin.y = DISPLAY_ALIGN (ElementPtr->next.location.y);
			}

			dx = DISPLAY_ALIGN (ElementPtr->next.location.x) - Origin.x;
			dx = WRAP_DELTA_X (dx);
			dy = DISPLAY_ALIGN (ElementPtr->next.location.y) - Origin.y;
			dy = WRAP_DELTA_Y (dy);

			if (sides_active <= 2 || ElementPtr->playerNr == 0)
			{
				Origin.x = DISPLAY_ALIGN (Origin.x + (dx >> 1));
				Origin.y = DISPLAY_ALIGN (Origin.y + (dy >> 1));

				if (dx < 0)
					dx = -dx;
				if (dy < 0)
					dy = -dy;
				max_reduction = CalcReduction (dx, dy);
			}
			else if (max_reduction > opt_max_zoom_out
					&& min_reduction <= opt_max_zoom_out)
			{
				Origin.x = DISPLAY_ALIGN (Origin.x + (dx >> 1));
				Origin.y = DISPLAY_ALIGN (Origin.y + (dy >> 1));

				if (dx < 0)
					dx = -dx;
				if (dy < 0)
					dy = -dy;
				min_reduction = CalcReduction (dx, dy);
			}
			else
			{
				SIZE reduction;

				if (dx < 0)
					dx = -dx;
				if (dy < 0)
					dy = -dy;
				reduction = CalcReduction (dx << 1, dy << 1);

				if (min_reduction > opt_max_zoom_out
						|| reduction < min_reduction)
					min_reduction = reduction;
			}
//			log_add (log_Debug, "dx = %d dy = %d min_red = %d max_red = %d",
//					dx, dy, min_reduction, max_reduction);
		}

		UnlockElement (hElement);
		hElement = hNextElement;
	}

	if ((min_reduction > opt_max_zoom_out || min_reduction <= max_reduction)
			&& (min_reduction = max_reduction) > opt_max_zoom_out
			&& (min_reduction = zoom_out) > opt_max_zoom_out)
	{
		if (optMeleeScale == TFB_SCALE_STEP)
			min_reduction = 0;
		else
			min_reduction = 1 << ZOOM_SHIFT;
	}

#ifdef KDEBUG
	log_add (log_Debug, "PreProcess: exit");
#endif
	return (CalcView (&Origin, min_reduction, pscroll_x, pscroll_y, ships_alive));
}

void
InsertPrim (PRIM_LINKS *pLinks, COUNT primIndex, COUNT iPI)
{
	COUNT Link;
	PRIM_LINKS PL;

	if (iPI == END_OF_LIST)
	{
		Link = GetSuccLink (*pLinks); /* get tail */
		if (Link == END_OF_LIST)
			*pLinks = MakeLinks (primIndex, primIndex);
		else
			*pLinks = MakeLinks (GetPredLink (*pLinks), primIndex);
	}
	else
	{
		PL = GetPrimLinks (&DisplayArray[iPI]);
		if (iPI != GetPredLink (*pLinks)) /* if not the head */
			Link = GetPredLink (PL);
		else
		{
			Link = END_OF_LIST;
			*pLinks = MakeLinks (primIndex, GetSuccLink (*pLinks));
		}
		SetPrimLinks (&DisplayArray[iPI], primIndex, GetSuccLink (PL));
	}

	if (Link != END_OF_LIST)
	{
		PL = GetPrimLinks (&DisplayArray[Link]);
		SetPrimLinks (&DisplayArray[Link], GetPredLink (PL), primIndex);
	}
	SetPrimLinks (&DisplayArray[primIndex], Link, iPI);
}

PRIM_LINKS DisplayLinks;

static inline COORD
CalcDisplayCoord (COORD c, COORD orgc, SIZE reduction)
{
	if (optMeleeScale == TFB_SCALE_STEP)
	{	/* old fixed-step zoom style */
		return (c - orgc) >> reduction;
	}
	else
	{	/* new continuous zoom style */
		return ((c - orgc) << ZOOM_SHIFT) / reduction;
	}
}

#ifdef UQM_3DS
// [3DS port] In-between frames, continued (see the top of this file).

// A motion in velocity units (1/32 world unit) as 1/256 pixel, at the
// present zoom.
static SDWORD
TweenToDisplay (SDWORD v)
{
	if (optMeleeScale == TFB_SCALE_STEP)
		return v * (1 << (TWEEN_SHIFT - VELOCITY_SHIFT))
				/ (1 << (zoom_out + ONE_SHIFT));
	else
		return v * (1 << (TWEEN_SHIFT + ZOOM_SHIFT - VELOCITY_SHIFT))
				/ (zoom_out << ONE_SHIFT);
}

// CalcDisplayCoord(), in 1/256 pixel.
static SDWORD
TweenFine (COORD c, COORD orgc)
{
	const SDWORD d = (SDWORD) c - (SDWORD) orgc;

	if (optMeleeScale == TFB_SCALE_STEP)
		return (d * (1 << TWEEN_SHIFT)) >> (zoom_out + ONE_SHIFT);
	else
		return d * (1 << (ZOOM_SHIFT + TWEEN_SHIFT))
				/ (zoom_out << ONE_SHIFT);
}

// Whether p is one of the battle's ships (a link of race_q). An element's
// pParent is not always one: in a solar system an NPC fleet's element
// holds its IP_GROUP there (ipdisp.c), so it must not be read as a
// STARSHIP.
static BOOLEAN
TweenIsBattleShip (const void *p)
{
	COUNT i;

	if (p == NULL)
		return FALSE;
	for (i = 0; i < NUM_PLAYERS; i++)
	{
		const QUEUE *pq = &race_q[i];
		const BYTE *start = pq->pq_tab;

		if (start != NULL && (const BYTE *) p >= start
				&& (const BYTE *) p
					< start + pq->object_size * pq->num_objects)
			return TRUE;
	}
	return FALSE;
}

// Called by PostProcessQueue() for every element that stays in play,
// after it has been placed: notes where exactly it is, and how far its
// velocity and the scrolling of the view move it in a step (for something
// new, which has no last place to come from).
static void
TweenNoteElement (ELEMENT *ElementPtr, GRAPHICS_PRIM type)
{
	TWEEN_PRIM *t;
	SIZE vx = 0;
	SIZE vy = 0;

	if (ElementPtr->PrimIndex >= MAX_DISPLAY_PRIMS)
		return;
	t = &tween[ElementPtr->PrimIndex];
	if (!(ElementPtr->state_flags & IGNORE_VELOCITY))
		GetCurrentVelocityComponents (&ElementPtr->velocity, &vx, &vy);
	t->noted = tweenSerial;
	t->owner = MAX_DISPLAY_PRIMS;
	if (!(ElementPtr->state_flags & PLAYER_SHIP))
	{	// Its ship, if it is a ship's (a shot, a laser, a fighter).
		STARSHIP *StarShipPtr;

		GetElementStarShip (ElementPtr, &StarShipPtr);
		if (TweenIsBattleShip (StarShipPtr) && StarShipPtr->hShip)
		{
			ELEMENT *ShipPtr;

			LockElement (StarShipPtr->hShip, &ShipPtr);
			if (ShipPtr != ElementPtr)
				t->owner = ShipPtr->PrimIndex;
			UnlockElement (StarShipPtr->hShip);
		}
	}
	t->vx = TweenToDisplay ((SDWORD) vx
			+ WORLD_TO_VELOCITY ((SDWORD) tweenScroll.x));
	t->vy = TweenToDisplay ((SDWORD) vy
			+ WORLD_TO_VELOCITY ((SDWORD) tweenScroll.y));
	// A line's ends come from two positions; it keeps whole pixels.
	t->fine = (type != LINE_PRIM);
	if (t->fine)
	{
		t->fx = TweenFine (ElementPtr->current.location.x, SpaceOrg.x);
		t->fy = TweenFine (ElementPtr->current.location.y, SpaceOrg.y);
	}
}

static BOOLEAN
TweenNear (POINT a, POINT b)
{
	return a.x - b.x <= TWEEN_MAX_JUMP && b.x - a.x <= TWEEN_MAX_JUMP
			&& a.y - b.y <= TWEEN_MAX_JUMP && b.y - a.y <= TWEEN_MAX_JUMP;
}

// Called by RedrawQueue() once a step has built the display list: copies
// the list, and works out how each thing in it moves in between.
static void
TweenSnapshot (VIEW_STATE view_state, BOOLEAN timed)
{
	const BOOLEAN sameZoom = (zoom_out == tweenZoom);
	COUNT p;
	COUNT n;

	const BOOLEAN galaxy = LOBYTE (GLOBAL (CurrentActivity)) <= IN_HYPERSPACE;
			// the stars of MoveGalaxy() are in the list
	const SDWORD scrollX =
			TweenToDisplay (WORLD_TO_VELOCITY ((SDWORD) tweenScroll.x));
	const SDWORD scrollY =
			TweenToDisplay (WORLD_TO_VELOCITY ((SDWORD) tweenScroll.y));
	const SDWORD joltX = scrollX - tweenScrollX;
	const SDWORD joltY = scrollY - tweenScrollY;

	tweenZoom = zoom_out;
	tweenLinks = DisplayLinks;
	tweenSnapTime = timed ? tweenDue : GetTimeCounter ();
	tweenScrollX = scrollX;
	tweenScrollY = scrollY;
	// A zoom redraws everything at a new scale: nothing to move. Nor when
	// the view jumped (a ship warped in, say): it will not go on like that.
	tweenCanDraw = optSmoothMotion && view_state != VIEW_CHANGE
			&& scrollX <= (TWEEN_MAX_JUMP << TWEEN_SHIFT)
			&& -scrollX <= (TWEEN_MAX_JUMP << TWEEN_SHIFT)
			&& scrollY <= (TWEEN_MAX_JUMP << TWEEN_SHIFT)
			&& -scrollY <= (TWEEN_MAX_JUMP << TWEEN_SHIFT)
			&& joltX <= (TWEEN_MAX_JOLT << TWEEN_SHIFT)
			&& -joltX <= (TWEEN_MAX_JOLT << TWEEN_SHIFT)
			&& joltY <= (TWEEN_MAX_JOLT << TWEEN_SHIFT)
			&& -joltY <= (TWEEN_MAX_JOLT << TWEEN_SHIFT);
	if (!optSmoothMotion)
		return;

	for (p = GetPredLink (DisplayLinks), n = 0; p != END_OF_LIST;
			p = GetSuccLink (GetPrimLinks (&DisplayArray[p])))
	{
		TWEEN_PRIM *t;
		const PRIMITIVE *prim;
		GRAPHICS_PRIM type;
		POINT a, b;
		SDWORD bx[2], by[2];
		BOOLEAN owned;

		if (p >= MAX_DISPLAY_PRIMS || ++n > MAX_DISPLAY_PRIMS)
		{	// Not a list this can follow; draw nothing in between.
			tweenCanDraw = FALSE;
			return;
		}
		t = &tween[p];
		t->withOwner = FALSE;
		prim = &DisplayArray[p];
		type = GetPrimType (prim);
		a = prim->Object.Point;
				// also a stamp's origin and the first end of a line
		b = (type == LINE_PRIM) ? prim->Object.Line.second : a;
		owned = (t->noted == tweenSerial);

		bx[0] = (SDWORD) a.x * (1 << TWEEN_SHIFT);
		by[0] = (SDWORD) a.y * (1 << TWEEN_SHIFT);
		bx[1] = (SDWORD) b.x * (1 << TWEEN_SHIFT);
		by[1] = (SDWORD) b.y * (1 << TWEEN_SHIFT);
		if (owned && t->fine && (t->fx >> TWEEN_SHIFT) == a.x
				&& (t->fy >> TWEEN_SHIFT) == a.y)
		{	// Exactly where in that pixel.
			bx[0] = bx[1] = t->fx;
			by[0] = by[1] = t->fy;
		}

		if (type > LINE_PRIM)
		{	// Text and rectangles stay put.
			t->dx[0] = t->dy[0] = t->dx[1] = t->dy[1] = 0;
		}
		else if (sameZoom && !t->fresh && t->step + 1 == tweenSerial
				&& t->type == type && TweenNear (a, t->at[0])
				&& TweenNear (b, t->at[1]))
		{	// From where the last step put it to where this one did.
			t->dx[0] = bx[0] - t->bx[0];
			t->dy[0] = by[0] - t->by[0];
			t->dx[1] = bx[1] - t->bx[1];
			t->dy[1] = by[1] - t->by[1];
		}
		else if (owned)
		{	// New (or it jumped): from where its velocity and the
			// scrolling say it came from. But a laser's "velocity" is
			// its length and direction (weapon.c): a new laser only
			// scrolls with the view, or it would be drawn a whole length
			// back, out of the back of its ship. And something a ship has
			// just made, next to it (a laser from its nose, a shot), moves
			// with the ship in this step (below): drawn a step late, the
			// ship is still on its way to where the shot starts.
			if (type == LINE_PRIM)
			{
				t->dx[0] = t->dx[1] = scrollX;
				t->dy[0] = t->dy[1] = scrollY;
			}
			else
			{
				t->dx[0] = t->dx[1] = t->vx;
				t->dy[0] = t->dy[1] = t->vy;
			}
			t->withOwner = t->fresh && t->owner < MAX_DISPLAY_PRIMS
					&& t->owner != p;
		}
		else if (galaxy)
		{	// A star, after a jump of the view: as the view scrolled.
			t->dx[0] = t->dx[1] = GalaxyStarMotion (p, tweenScroll.x);
			t->dy[0] = t->dy[1] = GalaxyStarMotion (p, tweenScroll.y);
		}
		else
		{
			t->dx[0] = t->dy[0] = t->dx[1] = t->dy[1] = 0;
		}
		t->at[0] = a;
		t->at[1] = b;
		t->bx[0] = bx[0];
		t->by[0] = by[0];
		t->bx[1] = bx[1];
		t->by[1] = by[1];
		t->type = type;
		t->step = tweenSerial;
		t->fresh = FALSE;
		t->fine = FALSE;
		tweenPrims[p] = *prim;
	}

	// The new things of ships move as their ships do in this step (their
	// ships' moves are all worked out by now).
	for (p = GetPredLink (DisplayLinks); p != END_OF_LIST;
			p = GetSuccLink (GetPrimLinks (&DisplayArray[p])))
	{
		TWEEN_PRIM *t = &tween[p];
		const TWEEN_PRIM *ship;

		if (!t->withOwner)
			continue;
		t->withOwner = FALSE;
		ship = &tween[t->owner];
		if (ship->step != tweenSerial || ship->type != STAMP_PRIM)
			continue;  // its ship is not drawn: as it is
		if (t->at[0].x - ship->at[0].x > TWEEN_NEAR_SHIP
				|| ship->at[0].x - t->at[0].x > TWEEN_NEAR_SHIP
				|| t->at[0].y - ship->at[0].y > TWEEN_NEAR_SHIP
				|| ship->at[0].y - t->at[0].y > TWEEN_NEAR_SHIP)
			continue;  // not by its ship (an explosion where a shot hit)
		t->dx[0] = t->dx[1] = ship->dx[0];
		t->dy[0] = t->dy[1] = ship->dy[0];
	}
}

// The pixel that "base" (1/256 pixel), moving "d" a step, is in "alpha"
// into the step. Rounded down, as CalcDisplayCoord() does.
static COORD
TweenPos (SDWORD base, SDWORD d, SDWORD alpha)
{
	return (COORD) ((base + ((d * alpha) >> TWEEN_SHIFT)) >> TWEEN_SHIFT);
}

// Puts the copy of the display list where things are "alpha" (in 1/256 of
// a step) after the last step.
static void
TweenPlace (SDWORD alpha)
{
	COUNT p;
	COUNT n;

	for (p = GetPredLink (tweenLinks), n = 0;
			p != END_OF_LIST && n < MAX_DISPLAY_PRIMS;
			p = GetSuccLink (GetPrimLinks (&tweenPrims[p])), ++n)
	{
		const TWEEN_PRIM *t = &tween[p];
		PRIMITIVE *prim = &tweenPrims[p];
		// A step late: at the start of a step where the last one put it,
		// at its end where this one did.
		const SDWORD a = alpha - (1 << TWEEN_SHIFT);

		prim->Object.Point.x = TweenPos (t->bx[0], t->dx[0], a);
		prim->Object.Point.y = TweenPos (t->by[0], t->dy[0], a);
		if (t->type == LINE_PRIM)
		{
			prim->Object.Line.second.x = TweenPos (t->bx[1], t->dx[1], a);
			prim->Object.Line.second.y = TweenPos (t->by[1], t->dy[1], a);
		}
	}
}

// How far it is from the last step to the time "at", in 1/256 of a step;
// at most one step.
static SDWORD
TweenAlpha (TimeCount at)
{
	SDWORD a = (SDWORD) (at - tweenSnapTime);

	if (a <= 0 || tweenPeriod == 0)
		return 0;
	a = (a << TWEEN_SHIFT) / (SDWORD) tweenPeriod;
	return a < (1 << TWEEN_SHIFT) ? a : (1 << TWEEN_SHIFT);
}

TimeCount
Tween_Wait (TimeCount due, TimeCount period, void (*background) (void))
{
	TimeCount now = GetTimeCounter ();

	tweenPeriod = period;
	if ((SDWORD) (now - due) > (SDWORD) period)
	{	// More than a step behind (after a pause or a slow step): carry
		// on from now instead of rushing through steps to catch up.
		due = now;
	}

	// Steps start at a refresh, as do the pictures in between, so that
	// every picture is drawn for the refresh it will be shown at. The
	// steps still come every "period" on average.
	for (;;)
	{
		CONTEXT oldContext;
		COUNT index, scale;
		SDWORD alpha;

		UQM3DS_WaitForVBlank ();
		now = GetTimeCounter ();
#ifdef UQM3DS_DEBUG_TOOLS
		UQM3DS_TweenTrace ('v', now, 0);
#endif
		if ((SDWORD) (now - due) >= 0
				|| (GLOBAL (CurrentActivity) & CHECK_ABORT))
			break;
		if (!tweenCanDraw || (SDWORD) (now - tweenRestUntil) < 0)
			continue;
		if (DrawCommandQueue.Size != 0)
		{	// The main thread is still drawing the last picture; do not
			// give it another (on a slow console, fewer pictures in
			// between rather than slower steps).
#ifdef UQM3DS_DEBUG_TOOLS
			++UQM3DS_tweensSkipped;
			UQM3DS_TweenTrace ('x', now, TweenAlpha (now));
#endif
			continue;
		}

		alpha = TweenAlpha (now);
		oldContext = SetContext (SpaceContext);
		BatchGraphics ();
		if (background != NULL)
			background ();
		if (optMeleeScale != TFB_SCALE_STEP)
		{
			CALC_ZOOM_STUFF (&index, &scale);
			SetGraphicScale (scale);
		}
		TweenPlace (alpha);
		DrawBatch (tweenPrims, tweenLinks, 0);
		SetGraphicScale (0);
		UnbatchGraphics ();
		SetContext (oldContext);
#ifdef UQM3DS_DEBUG_TOOLS
		++UQM3DS_tweensDrawn;
		UQM3DS_TweenTrace ('b', now, alpha);
#endif
	}

	// If the steps keep starting late, the console has no time to spare
	// for the pictures in between (this is meant for the slower Old 3DS):
	// leave them out for a while rather than slow the game down.
	tweenLateAvg += ((SDWORD) (now - due) * 16 - tweenLateAvg) / 8;
	if (tweenLateAvg > TWEEN_LATE_LIMIT * 16)
	{
		tweenRestUntil = now + 2 * ONE_SECOND;
		tweenLateAvg = 0;
#ifdef UQM3DS_DEBUG_TOOLS
		log_add (log_Debug, "[3ds] steps running late: no in-between "
				"frames for 2 seconds");
#endif
	}

	tweenDue = due;
	tweenFrameTime = now;
	tweenTimed = TRUE;
	return due;
}

void
Tween_Invalidate (void)
{
	++tweenSerial;
	tweenCanDraw = FALSE;
}
#endif

static void
PostProcessQueue (VIEW_STATE view_state, SIZE scroll_x,
		SIZE scroll_y)
{
	POINT delta;
	SIZE reduction;
	HELEMENT hElement;

#ifdef KDEBUG
	log_add (log_Debug, "PostProcess:");
#endif
	if (optMeleeScale == TFB_SCALE_STEP)
		reduction = zoom_out + ONE_SHIFT;
	else
		reduction = zoom_out << ONE_SHIFT;

	hElement = GetHeadElement ();
	while (hElement != 0)
	{
		ELEMENT_FLAGS state_flags;
		ELEMENT *ElementPtr;
		HELEMENT hNextElement;

		LockElement (hElement, &ElementPtr);

		state_flags = ElementPtr->state_flags;
		if (state_flags & PRE_PROCESS)
		{
			if (!(state_flags & COLLISION))
				ElementPtr->state_flags &= ~DEFY_PHYSICS;
			else
				ElementPtr->state_flags &= ~COLLISION;

			if (state_flags & POST_PROCESS)
			{
				delta.x = 0;
				delta.y = 0;
			}
			else
			{
				delta.x = scroll_x;
				delta.y = scroll_y;
			}
		}
		else
		{
			HELEMENT hPostElement;

			hPostElement = hElement;
			do
			{
				ELEMENT *PostElementPtr;

				LockElement (hPostElement, &PostElementPtr);
				if (!(PostElementPtr->state_flags & PRE_PROCESS))
					PreProcess (PostElementPtr);
				hNextElement = GetSuccElement (PostElementPtr);

				if (CollidingElement (PostElementPtr)
						&& !(PostElementPtr->state_flags & COLLISION))
					ProcessCollisions (GetHeadElement (), PostElementPtr,
							MAX_TIME_VALUE, PRE_PROCESS | POST_PROCESS);
				UnlockElement (hPostElement);
				hPostElement = hNextElement;
			} while (hPostElement != 0);

			scroll_x = 0;
			scroll_y = 0;
			delta.x = 0;
			delta.y = 0;
					/* because these are newly added elements that are
					 * already in adjusted coordinates */
			state_flags = ElementPtr->state_flags;
		}

		if (state_flags & DISAPPEARING)
		{
			hNextElement = GetSuccElement (ElementPtr);
			UnlockElement (hElement);
			RemoveElement (hElement);
			FreeElement (hElement);
		}
		else
		{
			GRAPHICS_PRIM ObjType;

			ObjType = GetPrimType (&DisplayArray[ElementPtr->PrimIndex]);
			if (view_state != VIEW_STABLE
					|| (state_flags & (APPEARING | CHANGING)))
			{
				POINT next;

				if (ObjType == LINE_PRIM)
				{
					SIZE dx, dy;

					dx = ElementPtr->next.location.x
							- ElementPtr->current.location.x;
					dy = ElementPtr->next.location.y
							- ElementPtr->current.location.y;

					next.x = WRAP_X (ElementPtr->current.location.x + delta.x);
					next.y = WRAP_Y (ElementPtr->current.location.y + delta.y);
					DisplayArray[ElementPtr->PrimIndex].Object.Line.first.x =
							CalcDisplayCoord (next.x, SpaceOrg.x, reduction);
					DisplayArray[ElementPtr->PrimIndex].Object.Line.first.y =
							CalcDisplayCoord (next.y, SpaceOrg.y, reduction);

					next.x += dx;
					next.y += dy;
					DisplayArray[ElementPtr->PrimIndex].Object.Line.second.x =
							CalcDisplayCoord (next.x, SpaceOrg.x, reduction);
					DisplayArray[ElementPtr->PrimIndex].Object.Line.second.y =
							CalcDisplayCoord (next.y, SpaceOrg.y, reduction);
				}
				else
				{
					next.x = WRAP_X (ElementPtr->next.location.x + delta.x);
					next.y = WRAP_Y (ElementPtr->next.location.y + delta.y);
					DisplayArray[ElementPtr->PrimIndex].Object.Point.x =
							CalcDisplayCoord (next.x, SpaceOrg.x, reduction);
					DisplayArray[ElementPtr->PrimIndex].Object.Point.y =
							CalcDisplayCoord (next.y, SpaceOrg.y, reduction);

					if (ObjType == STAMP_PRIM || ObjType == STAMPFILL_PRIM)
					{
						if (view_state == VIEW_CHANGE
								|| (state_flags & (APPEARING | CHANGING)))
						{
							COUNT index, scale = GSCALE_IDENTITY;
						
							if (optMeleeScale == TFB_SCALE_STEP)
								index = zoom_out;
							else
								CALC_ZOOM_STUFF (&index, &scale);

							ElementPtr->next.image.frame = SetEquFrameIndex (
									ElementPtr->next.image.farray[index],
									ElementPtr->next.image.frame);

							if (optMeleeScale == TFB_SCALE_TRILINEAR &&
									index < 2 && scale != GSCALE_IDENTITY)
							{
								// enqueues drawcommand to assign next
								// (smaller) zoom level image as mipmap,
								// needed for trilinear scaling

								FRAME frame = ElementPtr->next.image.frame;
								FRAME mmframe = SetEquFrameIndex (
										ElementPtr->next.image.farray[
										index + 1], frame);

								// TODO: This is currently hacky, this code
								//   really should not dereference FRAME.
								//   Perhaps make mipmap part of STAMP prim?
								if (frame && mmframe)
								{
									HOT_SPOT mmhs = GetFrameHot (mmframe);
									TFB_DrawScreen_SetMipmap (frame->image,
											mmframe->image, mmhs.x, mmhs.y);
								}
							}
						}
						DisplayArray[ElementPtr->PrimIndex].Object.Stamp.frame =
								ElementPtr->next.image.frame;
					}
				}

				ElementPtr->next.location = next;
			}

			PostProcess (ElementPtr);
#ifdef UQM_3DS
			// [3DS port] After its postprocess function, which may still
			// change its velocity.
			if (optSmoothMotion && ObjType < NUM_PRIMS)
				TweenNoteElement (ElementPtr, ObjType);
#endif

			if (ObjType < NUM_PRIMS)
				InsertPrim (&DisplayLinks, ElementPtr->PrimIndex, END_OF_LIST);

			hNextElement = GetSuccElement (ElementPtr);
			UnlockElement (hElement);
		}

		hElement = hNextElement;
	}
#ifdef KDEBUG
	log_add (log_Debug, "PostProcess: exit");
#endif
}

void
InitDisplayList (void)
{
	COUNT i;

	if (optMeleeScale == TFB_SCALE_STEP)
	{
		zoom_out = MAX_VIS_REDUCTION + 1;
		opt_max_zoom_out = MAX_VIS_REDUCTION;
	}
	else
	{
		zoom_out = MAX_ZOOM_OUT + (1 << ZOOM_SHIFT);
		opt_max_zoom_out = MAX_ZOOM_OUT;
	}

	ReinitQueue (&disp_q);
#ifdef UQM_3DS
	// [3DS port] A new display list: nothing in it has moved yet.
	Tween_Invalidate ();
#endif

	for (i = 0; i < MAX_DISPLAY_PRIMS; ++i)
		SetPrimLinks (&DisplayArray[i], END_OF_LIST, i + 1);
	SetPrimLinks (&DisplayArray[i - 1], END_OF_LIST, END_OF_LIST);
	DisplayFreeList = 0;
	DisplayLinks = MakeLinks (END_OF_LIST, END_OF_LIST);
}

UWORD nth_frame = 0;

void
RedrawQueue (BOOLEAN clear)
{
	SIZE scroll_x, scroll_y;
	VIEW_STATE view_state;
#ifdef UQM_3DS
	// [3DS port] Whether Tween_Wait() timed this step.
	const BOOLEAN timed = tweenTimed;

	tweenTimed = FALSE;
#endif
#ifdef UQM3DS_DEBUG_TOOLS
	const unsigned int stepStart = UQM3DS_Micros ();
#endif

	SetContext (StatusContext);

	view_state = PreProcessQueue (&scroll_x, &scroll_y);
#ifdef UQM_3DS
	++tweenSerial;
	tweenScroll.x = scroll_x;
	tweenScroll.y = scroll_y;
#endif
	PostProcessQueue (view_state, scroll_x, scroll_y);
#ifdef UQM_3DS
	TweenSnapshot (view_state, timed);
#endif

	if (optStereoSFX)
		UpdateSoundPositions ();

	SetContext (SpaceContext);
	if (LOBYTE (GLOBAL (CurrentActivity)) == SUPER_MELEE
		|| !(GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD)))
	{
		BYTE skip_frames;

		skip_frames = HIBYTE (nth_frame);
		if (skip_frames != (BYTE)~0
			&& (skip_frames == 0 || (--nth_frame & 0x00FF) == 0))
		{
			nth_frame += skip_frames;
			if (clear)
				ClearDrawable (); // this is for BATCH_BUILD_PAGE effect, but not scaled by SetGraphicScale

			if (optMeleeScale != TFB_SCALE_STEP)
			{
				COUNT index, scale;

				CALC_ZOOM_STUFF (&index, &scale);
				SetGraphicScale (scale);
			}

#ifdef UQM_3DS
			if (skip_frames != 0)
				tweenCanDraw = FALSE;
			if (tweenCanDraw && timed)
			{	// [3DS port] As things are at the refresh this picture
				// is drawn for, like the pictures in between.
				TweenPlace (TweenAlpha (tweenFrameTime));
				DrawBatch (tweenPrims, tweenLinks, 0);
#ifdef UQM3DS_DEBUG_TOOLS
				UQM3DS_TweenTrace ('s', tweenFrameTime,
						TweenAlpha (tweenFrameTime));
#endif
			}
			else
#endif
			DrawBatch (DisplayArray, DisplayLinks, 0);//BATCH_BUILD_PAGE);
			SetGraphicScale (0);
#ifdef UQM3DS_DEBUG_TOOLS
			++UQM3DS_stepsDrawn;
#endif
		}
#ifdef UQM_3DS
		else
			tweenCanDraw = FALSE;
#endif

		FlushSounds ();
	}
	else
	{	// sfx queue needs to be flushed when aborting
#ifdef UQM_3DS
		tweenCanDraw = FALSE;
#endif
		ProcessSound ((SOUND)~0, NULL);
		FlushSounds ();
	}

	DisplayLinks = MakeLinks (END_OF_LIST, END_OF_LIST);
#ifdef UQM3DS_DEBUG_TOOLS
	UQM3DS_stepUs += UQM3DS_Micros () - stepStart;
	++UQM3DS_steps;
#endif
}

// Set the hTarget field to 0 for all elements in the display list that
// have hTarget set to ElementPtr.
void
Untarget (ELEMENT *ElementPtr)
{
	HELEMENT hElement, hNextElement;

	for (hElement = GetHeadElement (); hElement; hElement = hNextElement)
	{
		HELEMENT hTarget;
		ELEMENT *ListPtr;

		LockElement (hElement, &ListPtr);
		hNextElement = GetSuccElement (ListPtr);

		hTarget = ListPtr->hTarget;
		if (hTarget)
		{
			ELEMENT *TargetElementPtr;

			LockElement (hTarget, &TargetElementPtr);
			if (TargetElementPtr == ElementPtr)
				ListPtr->hTarget = 0;
			UnlockElement (hTarget);
		}

		UnlockElement (hElement);
	}
}

void
RemoveElement (HLINK hLink)
{
	if (optStereoSFX)
	{
		ELEMENT *ElementPtr;

		LockElement (hLink, &ElementPtr);
		if (ElementPtr != NULL)
			RemoveSoundsForObject(ElementPtr);
		UnlockElement (hLink);
	}
	RemoveQueue (&disp_q, hLink);
}


