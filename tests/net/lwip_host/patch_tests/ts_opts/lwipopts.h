/* ts_opts/lwipopts.h -- test-only wrapper: the project's lwipopts.h with TCP timestamps switched ON.
 * Found first on the include path when the Makefile is run with TS=1; the real file is included next. */
#ifndef PT_TS_LWIPOPTS_H
#define PT_TS_LWIPOPTS_H
#include "../../../../../source/copland/net/port/lwipopts.h"
#undef  LWIP_TCP_TIMESTAMPS
#define LWIP_TCP_TIMESTAMPS 1
#endif
