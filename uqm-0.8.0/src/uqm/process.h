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
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef UQM_PROCESS_H_INCL_
#define UQM_PROCESS_H_INCL_

#include "libs/compiler.h"
#include "libs/gfxlib.h"
#include "element.h"
#ifdef UQM_3DS
#	include "libs/timelib.h"
#endif

#if defined(__cplusplus)
extern "C" {
#endif

extern void RedrawQueue (BOOLEAN clear);
extern void InitDisplayList (void);
extern void SetUpElement (ELEMENT *ElementPtr);
extern void InsertPrim (PRIM_LINKS *pLinks, COUNT primIndex, COUNT iPI);

#ifdef UQM_3DS
// [3DS port] In-between frames (see process.c). Instead of sleeping until
// the next step is due at "due", the battle and solar system loops call
// Tween_Wait(), which draws the last step's picture again, moved on, at
// every screen refresh until then; "background" draws what is under the
// display list (in SpaceContext). Returns when the step is taken to be
// due: "due", or the present if that is more than a step behind.
extern TimeCount Tween_Wait (TimeCount due, TimeCount period,
		void (*background) (void));
// After a step that jumped the view (a solar system zoom or a transition)
// there is nothing to draw in between until the next step.
extern void Tween_Invalidate (void);
#endif

#if defined(__cplusplus)
}
#endif

#endif  /* UQM_PROCESS_H_INCL_ */
