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

#include "master.h"

#include "build.h"
#include "resinst.h"
#include "displist.h"
#include "supermelee/melee.h"
#ifdef UQM_3DS
#	include "meleeflag.h"
#endif


QUEUE master_q;

void
LoadMasterShipList (void (* YieldProcessing)(void))
{
	COUNT num_entries;
	SPECIES_ID s_id = ARILOU_ID;
	num_entries = LAST_MELEE_ID - ARILOU_ID + 1;
#ifdef UQM_3DS
	// [3DS port] One more for the flagship, added at the end below.
	InitQueue (&master_q, num_entries + 1, sizeof (MASTER_SHIP_INFO));
#else
	InitQueue (&master_q, num_entries, sizeof (MASTER_SHIP_INFO));
#endif
	while (num_entries--)
	{
		HMASTERSHIP hBuiltShip;
		char *builtName;
		HMASTERSHIP hStarShip, hNextShip;
		MASTER_SHIP_INFO *BuiltPtr;
		RACE_DESC *RDPtr;

		hBuiltShip = AllocLink (&master_q);
		if (!hBuiltShip)
			continue;

		// Allow other things to run
		//  supposedly, loading ship packages and data takes some time
		if (YieldProcessing)
			YieldProcessing ();

		BuiltPtr = LockMasterShip (&master_q, hBuiltShip);
		BuiltPtr->SpeciesID = s_id++;
		RDPtr = load_ship (BuiltPtr->SpeciesID, FALSE);
		if (!RDPtr)
		{
			UnlockMasterShip (&master_q, hBuiltShip);
			continue;
		}

		// Grab a copy of loaded icons, strings and info
		// XXX: SHIP_INFO implicitly referenced here
		BuiltPtr->ShipInfo = RDPtr->ship_info;
		BuiltPtr->Fleet = RDPtr->fleet;
#ifdef UQM_3DS
		BuiltPtr->Characteristics = RDPtr->characteristics;
#endif
		free_ship (RDPtr, FALSE, FALSE);

		builtName = GetStringAddress (SetAbsStringTableIndex (
				BuiltPtr->ShipInfo.race_strings, 2));
		UnlockMasterShip (&master_q, hBuiltShip);

		// Insert the ship in the master queue in the right location
		// to keep the list sorted on the name of the race.
		for (hStarShip = GetHeadLink (&master_q);
				hStarShip; hStarShip = hNextShip)
		{
			char *curName;
			MASTER_SHIP_INFO *MasterPtr;

			MasterPtr = LockMasterShip (&master_q, hStarShip);
			hNextShip = _GetSuccLink (MasterPtr);
			curName = GetStringAddress (SetAbsStringTableIndex (
					MasterPtr->ShipInfo.race_strings, 2));
			UnlockMasterShip (&master_q, hStarShip);

			if (strcmp (builtName, curName) < 0)
				break;
		}
		InsertQueue (&master_q, hBuiltShip, hStarShip);
	}

#ifdef UQM_3DS
	// [3DS port] The flagship, as Super Melee ship MELEE_FLAGSHIP: after
	// the sorted list, so that every other ship keeps its index. It has
	// no race strings (its name comes from the design, see shipstat.c)
	// and no ready-made melee icons.
	MeleeFlagship_load ();
	{
		HMASTERSHIP hBuiltShip = AllocLink (&master_q);
		RACE_DESC *RDPtr = hBuiltShip ?
				load_ship (SIS_SHIP_ID, FALSE) : NULL;
		if (RDPtr)
		{
			MASTER_SHIP_INFO *BuiltPtr =
					LockMasterShip (&master_q, hBuiltShip);
			BuiltPtr->SpeciesID = SIS_SHIP_ID;
			BuiltPtr->ShipInfo = RDPtr->ship_info;
			BuiltPtr->Fleet = RDPtr->fleet;
			BuiltPtr->Characteristics = RDPtr->characteristics;
			free_ship (RDPtr, FALSE, FALSE);

			DestroyDrawable (ReleaseDrawable (BuiltPtr->ShipInfo.icons));
			BuiltPtr->ShipInfo.icons = MeleeFlagship_makeIcons ();
			BuiltPtr->ShipInfo.melee_icon = MeleeFlagship_makeMeleeIcons ();
			BuiltPtr->ShipInfo.race_strings = 0;
			BuiltPtr->ShipInfo.ship_cost =
					MeleeFlagship_value (MeleeFlagship_getOwn ());
			UnlockMasterShip (&master_q, hBuiltShip);
			InsertQueue (&master_q, hBuiltShip, 0);
		}
		else if (hBuiltShip)
		{
			FreeLink (&master_q, hBuiltShip);
		}
	}
#endif
}

void
FreeMasterShipList (void)
{
	HMASTERSHIP hStarShip, hNextShip;

	for (hStarShip = GetHeadLink (&master_q);
			hStarShip != 0; hStarShip = hNextShip)
	{
		MASTER_SHIP_INFO *MasterPtr;

		MasterPtr = LockMasterShip (&master_q, hStarShip);
		hNextShip = _GetSuccLink (MasterPtr);

		DestroyDrawable (ReleaseDrawable (MasterPtr->ShipInfo.melee_icon));
		DestroyDrawable (ReleaseDrawable (MasterPtr->ShipInfo.icons));
		DestroyStringTable (ReleaseStringTable (
				MasterPtr->ShipInfo.race_strings));

		UnlockMasterShip (&master_q, hStarShip);
	}

	UninitQueue (&master_q);
}

HMASTERSHIP
FindMasterShip (SPECIES_ID ship_ref)
{
	HMASTERSHIP hStarShip, hNextShip;
	
	for (hStarShip = GetHeadLink (&master_q); hStarShip; hStarShip = hNextShip)
	{
		SPECIES_ID ref;
		MASTER_SHIP_INFO *MasterPtr;

		MasterPtr = LockMasterShip (&master_q, hStarShip);
		hNextShip = _GetSuccLink (MasterPtr);
		ref = MasterPtr->SpeciesID;
		UnlockMasterShip (&master_q, hStarShip);

		if (ref == ship_ref)
			break;
	}

	return (hStarShip);
}

int
FindMasterShipIndex (SPECIES_ID ship_ref)
{
	HMASTERSHIP hStarShip, hNextShip;
	int index;
	
	for (index = 0, hStarShip = GetHeadLink (&master_q); hStarShip;
			++index, hStarShip = hNextShip)
	{
		SPECIES_ID ref;
		MASTER_SHIP_INFO *MasterPtr;

		MasterPtr = LockMasterShip (&master_q, hStarShip);
		hNextShip = _GetSuccLink (MasterPtr);
		ref = MasterPtr->SpeciesID;
		UnlockMasterShip (&master_q, hStarShip);

		if (ref == ship_ref)
			break;
	}

	return hStarShip ? index : -1;
}

#ifdef UQM_3DS
// [3DS port] See meleeflag.h.
void
Master3DS_setFlagshipCost (COUNT cost)
{
	HMASTERSHIP hShip, hNext;

	for (hShip = GetHeadLink (&master_q); hShip; hShip = hNext)
	{
		MASTER_SHIP_INFO *MasterPtr = LockMasterShip (&master_q, hShip);
		hNext = _GetSuccLink (MasterPtr);
		if (MasterPtr->SpeciesID == SIS_SHIP_ID)
			MasterPtr->ShipInfo.ship_cost = cost;
		UnlockMasterShip (&master_q, hShip);
	}
}
#endif

COUNT
GetShipCostFromIndex (unsigned Index)
{
	HMASTERSHIP hMasterShip;
	MASTER_SHIP_INFO *MasterPtr;
	COUNT val;

	hMasterShip = GetStarShipFromIndex (&master_q, Index);
	if (!hMasterShip)
		return 0;

	MasterPtr = LockMasterShip (&master_q, hMasterShip);
	val = MasterPtr->ShipInfo.ship_cost;
	UnlockMasterShip (&master_q, hMasterShip);

	return val;
}

FRAME
GetShipIconsFromIndex (unsigned Index)
{
	HMASTERSHIP hMasterShip;
	MASTER_SHIP_INFO *MasterPtr;
	FRAME val;

	hMasterShip = GetStarShipFromIndex (&master_q, Index);
	if (!hMasterShip)
		return 0;

	MasterPtr = LockMasterShip (&master_q, hMasterShip);
	val = MasterPtr->ShipInfo.icons;
	UnlockMasterShip (&master_q, hMasterShip);

	return val;
}

FRAME
GetShipMeleeIconsFromIndex (unsigned Index)
{
	HMASTERSHIP hMasterShip;
	MASTER_SHIP_INFO *MasterPtr;
	FRAME val;

	hMasterShip = GetStarShipFromIndex (&master_q, Index);
	if (!hMasterShip)
		return 0;

	MasterPtr = LockMasterShip (&master_q, hMasterShip);
	val = MasterPtr->ShipInfo.melee_icon;
	UnlockMasterShip (&master_q, hMasterShip);

	return val;
}


