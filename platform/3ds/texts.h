/* Game texts that name keys a 3DS does not have (see texts.c). */

#ifndef UQM3DS_TEXTS_H_
#define UQM3DS_TEXTS_H_

#include "libs/strlib.h"

/* Puts the texts of a string table loaded from the content in 3DS terms.
 * "table" is what CaptureStringTable() returned for it. */
void UQM3DS_FixStrings (STRING table);

#endif  /* UQM3DS_TEXTS_H_ */
