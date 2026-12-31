/* port_host_diag.c -- host-only diagnostics: print to stderr, abort on assertion. The Copland
 * target will route the same two functions to its debug printf later. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "net_port.h"

void net_port_diag(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void net_port_assert(const char *message, const char *file, int line)
{
    fprintf(stderr, "lwIP assertion \"%s\" failed at line %d in %s\n", message, line, file);
    fflush(NULL);
    abort();
}
