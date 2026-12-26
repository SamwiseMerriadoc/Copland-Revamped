/* ---------------------------------------------------------------------------------------------------
 * internet_config.h: the project's "InternetConfig" library: one set of Internet settings that programs
 * share, kept in "Internet Preferences" in the Preferences folder (source/copland/system/
 * internet_config.c; records as record_file.h lays them out).
 *
 * The project's own code and header. The names of the calls, of the keys and the error numbers follow
 * the public Internet Config interface so that a program's source can be ported; they were written from
 * memory of it (HYPOTHESIS for each spelling and number), and no text of it was copied. Programs that
 * carry their own Internet Config glue read its file format, which this library does not claim to write.
 *
 * Passwords are not stored until there is a Keychain: a key with "password" in its name is refused.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_INTERNET_CONFIG_H
#define COPLAND_INTERNET_CONFIG_H

#include <stdint.h>

typedef struct ICOpaqueInstance *ICInstance;
typedef int32_t ICError; /* noErr, a File Manager or Memory Manager error, or one of the below */

enum {
    icPrefNotFoundErr = -666,
    icPermErr = -667,      /* locked, read only, or a password */
    icPrefDataErr = -668,  /* a value or the whole set is too big, or the file is from a newer version */
    icInternalErr = -669,
    icTruncatedErr = -670, /* the buffer was too small; *size is the whole size */
    icNoMoreWritersErr = -671
};

enum { icReadOnlyPerm = 1, icReadWritePerm = 2 };

enum { kICAttrNoChange = -1, kICAttrLockedMask = 1 };

enum {
    kICMaxKey = 63,      /* bytes of a key */
    kICMaxValue = 1024,  /* bytes of one value */
    kICMaxFile = 4096,   /* bytes of the whole set as stored */
    kICCreator = 0x4370494E /* 'CpIN': the Internet panel, and its files */
};

ICError ICStart(ICInstance *inst, uint32_t creator);
ICError ICStop(ICInstance inst);
ICError ICGetVersion(ICInstance inst, int32_t which, uint32_t *version);
ICError ICFindConfigFile(ICInstance inst, int16_t count, const void *folders);
ICError ICGetConfigName(ICInstance inst, uint8_t longName, uint8_t *name);
ICError ICGetSeed(ICInstance inst, int32_t *seed);
ICError ICBegin(ICInstance inst, int32_t perm);
ICError ICEnd(ICInstance inst);
ICError ICGetPref(ICInstance inst, const uint8_t *key, int32_t *attr, void *buf, int32_t *size);
ICError ICSetPref(ICInstance inst, const uint8_t *key, int32_t attr, const void *buf, int32_t size);
ICError ICDeletePref(ICInstance inst, const uint8_t *key);
ICError ICCountPref(ICInstance inst, int32_t *count);
ICError ICGetIndPref(ICInstance inst, int32_t index, uint8_t *key);
ICError ICGetPrefHandle(ICInstance inst, const uint8_t *key, int32_t *attr, char ***handle);
ICError ICSetPrefHandle(ICInstance inst, const uint8_t *key, int32_t attr, char **handle);
ICError ICEditPreferences(ICInstance inst, const uint8_t *key);

#endif /* COPLAND_INTERNET_CONFIG_H */
