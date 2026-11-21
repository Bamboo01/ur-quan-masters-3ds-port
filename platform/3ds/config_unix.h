/* Compile-time configuration for the Nintendo 3DS build.
 *
 * Upstream generates config_unix.h from src/config_unix.h.in via build.sh.
 * The 3DS build does not use build.sh; this hand-written file is found
 * first on the include path (-I platform/3ds) instead.
 *
 * Paths have no "sdmc:" prefix on purpose: libctru makes sdmc the default
 * device, and UQM's path code only treats paths starting with '/' as
 * absolute.
 */

#ifndef CONFIG_UNIX_H_
#define CONFIG_UNIX_H_

/* Directory where the UQM game data is located.
 * Expected layout on the SD card:
 *   /3ds/uqm/content/version
 *   /3ds/uqm/content/packages/uqm-0.8.0-content.uqm
 */
#define CONTENTDIR "/3ds/uqm/content"

/* Directory where game data will be stored */
#define USERDIR "/3ds/uqm/userdata/"

/* Directory where config files will be stored */
#define CONFIGDIR USERDIR

/* Directory where supermelee teams will be stored */
#define MELEEDIR "${UQM_CONFIG_DIR}/teams/"

/* Directory where save games will be stored */
#define SAVEDIR "${UQM_CONFIG_DIR}/save/"

/* The 3DS ARM11 is little-endian. */
#undef WORDS_BIGENDIAN

/* newlib (devkitARM) provides all of these. */
#define HAVE_READDIR_R
#define HAVE_SETENV
#define HAVE_STRUPR
#define HAVE_STRCASECMP_UQM
		// Not using "HAVE_STRCASECMP" as that conflicts with SDL.
#undef HAVE_STRICMP
#define HAVE_GETOPT_LONG
#define HAVE_ISWGRAPH
#define HAVE_WCHAR_T
#define HAVE_WINT_T
#define HAVE__BOOL

#endif  /* CONFIG_UNIX_H_ */
