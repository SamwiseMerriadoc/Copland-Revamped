/*
 * pcv_types.h: Mac type and creator for a PC file, by its extension. Text, web pages, pictures, sounds and
 * movies get creator 'CpVw', the small viewer of our own that the owner approved on 2026-12-25 (working name
 * "Viewer"; op viewer_install). SimpleText and the QuickTime player are not on users' disks. An extension that
 * is not listed, among them .png and .bmp, gets '????' / '????' and so the plain document icon.
 */
#ifndef COPLAND_PCV_TYPES_H
#define COPLAND_PCV_TYPES_H

#include <stdint.h>

typedef struct {
    char ext[5]; /* lower case, without the dot */
    char type[5];
    char creator[5];
} pcv_type_row;

static const pcv_type_row pcv_type_table[] = {
    { "txt",  "TEXT", "CpVw" },
    { "htm",  "TEXT", "CpVw" },
    { "html", "TEXT", "CpVw" },
    { "gif",  "GIFf", "CpVw" },
    { "jpg",  "JPEG", "CpVw" },
    { "jpeg", "JPEG", "CpVw" },
    { "pict", "PICT", "CpVw" },
    { "pct",  "PICT", "CpVw" },
    { "wav",  "WAVE", "CpVw" },
    { "aif",  "AIFF", "CpVw" },
    { "aiff", "AIFF", "CpVw" },
    { "mov",  "MooV", "CpVw" },
    { "avi",  "VfW ", "CpVw" }
};

#endif /* COPLAND_PCV_TYPES_H */
