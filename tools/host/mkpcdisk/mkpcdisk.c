/*
 * mkpcdisk KIND OUT: writes one 8 MB disk image with a PC partition table (pcdisk.h). OUT must not exist
 * (never written over). Kinds: fat mix four loop self beyond wrap overlap gpt bootfat hybrid hfsbare empty
 * badlogical
 * mac long deep.
 */
#include <stdio.h>
#include <stdlib.h>

#include "coplandhost/buf.h"
#include "pcdisk.h"

int main(int argc, char **argv)
{
    int k;
    uint8_t *img;
    ch_buf there;

    ch_set_progname("mkpcdisk");
    if (argc != 3) {
        fprintf(stderr, "usage: mkpcdisk KIND OUT\n");
        return 2;
    }
    for (k = 0; k < PCD_KINDS && strcmp(argv[1], pcd_names[k]) != 0; k++)
        ;
    if (k == PCD_KINDS)
        ch_die("unknown kind %s", argv[1]);
    ch_buf_init(&there);
    if (ch_read_file(argv[2], &there) == 0)
        ch_die("%s exists; not written over", argv[2]);
    img = (uint8_t *)ch_xmalloc((size_t)PCD_SECTORS * PCD_SECTOR);
    pcd_build(img, (enum PcdKind)k);
    if (ch_write_file(argv[2], img, (size_t)PCD_SECTORS * PCD_SECTOR) != 0)
        ch_die("cannot write %s", argv[2]);
    free(img);
    ch_buf_free(&there);
    return 0;
}
