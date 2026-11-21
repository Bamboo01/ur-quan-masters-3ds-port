/* Game texts that name keys a 3DS does not have, put in 3DS terms.
 *
 * The texts come from the content package (base/gamestrings.txt for the
 * game, base/ui/setupmenu.txt for Setup). Rather than carry changed copies
 * of those files, the few words are replaced once the string tables are
 * loaded, so the .3dsx (content on the SD card) and the .cia (content in
 * its RomFS) get them alike. A text is changed only where it holds one of
 * the originals below word for word. */

#include <string.h>

#include "texts.h"
#include "libs/log.h"
#include "libs/memlib.h"
#include "libs/strings/strintrn.h"

static const struct
{
	const char *from;
	const char *to;
} replacements[] =
{
	/* Super Melee over the network (NETMELEE_STRING_BASE). The NET...
	 * buttons open the port's own network dialog (lobby.c). */
	{ "Unconnected. Press LEFT to connect.",
	  "Unconnected. Choose NET... to connect." },
	{ "Press FIRE to reconfirm.", "Press A to reconfirm." },
	{ "Press SPACE to cancel", "Press B to cancel" },
	/* The box for a mouse click, which the port does not let through. */
	{ "Use the keyboard or joystick instead.", "Use the buttons instead." },
	{ "Please press ENTER or SPACE to return.", "Please press A to return." },
	/* Setup -> Controls. */
	{ "Set up keyboard and joystick controls.", "Set up the controls." },
	{ "Edit key control sets.", "Edit control sets." },
	{ "To view or edit key controls,", "To view or edit controls," },
	{ "Press Return to edit, or Delete to remove",
	  "Press A to edit, or X to remove" },
	{ "Please press the key, button,", "Please press the button" },
	{ "or joystick direction you wish", "or direction you wish" },
};

/* Replaces every original in one entry; returns whether anything was. */
static BOOLEAN
fixEntry (STRING entry)
{
	char buf[2048];
	const BOOLEAN hasNul = entry->length > 0
			&& entry->data[entry->length - 1] == '\0';
	const size_t textLen = hasNul ? (size_t) entry->length - 1
			: (size_t) entry->length;
	BOOLEAN changed = FALSE;
	size_t i;

	if (entry->data == NULL || textLen == 0 || textLen >= sizeof buf)
		return FALSE;
	memcpy (buf, entry->data, textLen);
	buf[textLen] = '\0';

	for (i = 0; i < sizeof replacements / sizeof replacements[0]; ++i)
	{
		const size_t fromLen = strlen (replacements[i].from);
		const size_t toLen = strlen (replacements[i].to);
		char *at;

		while ((at = strstr (buf, replacements[i].from)) != NULL)
		{
			const size_t tail = strlen (at + fromLen);

			if (strlen (buf) - fromLen + toLen >= sizeof buf)
				break;
			memmove (at + toLen, at + fromLen, tail + 1);
			memcpy (at, replacements[i].to, toLen);
			changed = TRUE;
		}
	}
	if (!changed)
		return FALSE;

	{
		const size_t newLen = strlen (buf) + (hasNul ? 1 : 0);
		char *data = HMalloc (newLen + 1);

		if (data == NULL)
			return FALSE;
		memcpy (data, buf, newLen);
		data[newLen] = '\0';
		HFree (entry->data);
		entry->data = data;
		entry->length = (int) newLen;
	}
	return TRUE;
}

void
UQM3DS_FixStrings (STRING table)
{
	STRING_TABLE tab;
	int i, changed = 0;

	if (table == NULL || (tab = table->parent) == NULL)
		return;
	for (i = 0; i < tab->size; ++i)
		changed += fixEntry (&tab->strings[i]);
	log_add (log_Debug, "[3ds] %d of %d texts put in 3DS buttons", changed,
			tab->size);
}
