/* Patch 0011 (4599f55): dhcp->flags must be 0 after dhcp_start allocated the struct with mem_malloc, even if the
 * heap block was dirty. Alone, in 2.2.1, the memset that follows hides the problem, so this test PASSES on the
 * unpatched tree (by design) and FAILS only when patch 0012 is applied without 0011 (leave-one-out run). */
#include "ptest.h"
int main(void)
{
    void *m; struct dhcp *dhcp;
    printf("0011 dhcp-start-clear-flags\n");
    if (pt_init()) return 2;
    m = mem_malloc(sizeof(struct dhcp));
    CHECK(m != NULL, "mem_malloc");
    memset(m, 0xFF, sizeof(struct dhcp));                  /* dirty block */
    mem_free(m);
    CHECK(dhcp_start(&pt_if) == ERR_OK, "dhcp_start");
    dhcp = netif_dhcp_data(&pt_if);
    printf("  struct dhcp at %p, dirty block was %p\n", (void *)dhcp, m);
    CHECK(dhcp != NULL && (dhcp->flags & DHCP_FLAG_EXTERNAL_MEM) == 0, "heap-allocated struct is not marked as external memory");
    dhcp_stop(&pt_if);
    dhcp_cleanup(&pt_if);
    return pt_done();
}
