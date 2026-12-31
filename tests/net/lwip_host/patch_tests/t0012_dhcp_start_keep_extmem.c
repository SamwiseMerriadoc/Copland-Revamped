/* Patch 0012 (31d8988): dhcp_set_struct() marks a caller-owned struct; dhcp_start() cleared the mark with its
 * memset and dhcp_cleanup() then called mem_free() on static memory (lwIP assertion "legal memory"). */
#include "ptest.h"
static struct dhcp mine;
int main(void)
{
    printf("0012 dhcp-start-keep-extmem\n");
    if (pt_init()) return 2;
    dhcp_set_struct(&pt_if, &mine);
    CHECK((mine.flags & DHCP_FLAG_EXTERNAL_MEM) != 0, "mark set by dhcp_set_struct");
    CHECK(dhcp_start(&pt_if) == ERR_OK, "dhcp_start");
    CHECK((mine.flags & DHCP_FLAG_EXTERNAL_MEM) != 0, "mark still set after dhcp_start");
    dhcp_stop(&pt_if);
    dhcp_cleanup(&pt_if);                      /* unpatched: mem_free(&mine) -> assertion */
    CHECK(netif_dhcp_data(&pt_if) == NULL, "struct detached without being freed");
    return pt_done();
}
