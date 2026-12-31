/* Patch 0013 (e83337d): netif_find() with a name shorter than 3 characters read name[2] behind the string.
 * Exact heap blocks "" (1 byte) and "t" (2 bytes) + ASan. */
#include "ptest.h"
int main(void)
{
    char *e, *one;
    printf("0013 netif-find-short-name\n");
    if (pt_init()) return 2;
    e = pt_alloc_exact("", 1); one = pt_alloc_exact("t", 2);
    CHECK(netif_find(e) == NULL, "empty name: NULL");
    CHECK(netif_find(one) == NULL, "one-character name: NULL");
    CHECK(netif_find("tt") == NULL, "two-character name: NULL");
    CHECK(netif_find("tt0") == &pt_if, "tt0 still found");
    CHECK(netif_find(NULL) == NULL, "NULL: NULL");
    pt_free_all();
    return pt_done();
}
