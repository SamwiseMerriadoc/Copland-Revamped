/* nobl_opts/lwipopts.h -- test-only wrapper: the project's lwipopts.h with TCP_LISTEN_BACKLOG switched OFF (0).
 * Found first on the include path when the Makefile is run with NOBL=1 (shows what lwIP does without the option). */
#ifndef PT_NOBL_LWIPOPTS_H
#define PT_NOBL_LWIPOPTS_H
#include "../../../../../source/copland/net/port/lwipopts.h"
#undef  TCP_LISTEN_BACKLOG
#define TCP_LISTEN_BACKLOG 0
#endif
