/* mem_16conn.h -- measurement profile only: the default profile with room for 16 TCP connections (default is 8).
 * Use: make mem-be MEM_DEFS="-DNET_LWIPOPTS_PROFILE='\"mem_16conn.h\"' -DMT_CONNS=16" (the file is found via -Itests dir). */
#ifndef MEM_16CONN_H
#define MEM_16CONN_H
#define MEMP_NUM_TCP_PCB           16
#endif
