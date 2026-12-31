/* port_sys.c -- the one function lwIP needs from the platform when NO_SYS=1 (lwip/sys.h). */
#include "lwip/sys.h"
#include "net_port.h"

u32_t sys_now(void)
{
    return net_port_millis();
}
