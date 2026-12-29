/*
 * viewer_name.h: the name of the program, in one place. The owner decided it: "Viewer".
 * To change it: change VIEWER_NAME, then "make pef", copy build/.../Viewer.pef over config/pef/canonical/ and set
 * its new SHA-256 in tools/host/goldenpatch/stage4b.c (VW_PEF_SHA256) and config/pef/canonical/README.md.
 * The name is used by the program (menu, About, messages) and by goldenpatch (file name, "Desktop" entry, 'vers').
 * The creator code stays 'CpVw' whatever the name; the file names Viewer.pef and viewer*.c are internal.
 * Printable ASCII (the 'cfrg' resource takes no other), 1 to 31 characters; no ':' and none of the menu signs ; ^ ! < / (
 */
#ifndef COPLAND_VIEWER_NAME_H
#define COPLAND_VIEWER_NAME_H

#define VIEWER_NAME "Viewer"

/* A file name holds 31 characters. */
typedef char viewer_name_fits[sizeof VIEWER_NAME >= 2 && sizeof VIEWER_NAME <= 32 ? 1 : -1];

/* A Pascal string object made from a literal of at most 255 characters; (const uint8_t *)&name is the string. */
#define VIEWER_PSTR(name, text)                                                                                    \
    static const struct { uint8_t n; char s[sizeof(text)]; } name = { (uint8_t)(sizeof(text) - 1), text }

#endif
