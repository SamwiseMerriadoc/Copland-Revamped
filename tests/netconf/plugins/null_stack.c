/* null_stack.c -- reference plug-in that does nothing.
 *
 * It implements only the required operations and answers nothing, so every
 * script that expects a reaction must FAIL (or SKIP when it needs an optional
 * operation).  This proves the suite can fail.  Scripts that only require
 * survival of malformed input end in a liveness check and therefore fail too.
 */
#include <stdlib.h>
#include "netstack_ops.h"

static void *n_create(const ns_config *cfg) {
    (void)cfg;
    return malloc(1);
}
static void n_destroy(void *s) { free(s); }
static int n_rx(void *s, const uint8_t *f, size_t n) {
    (void)s; (void)f; (void)n;
    return 0;
}
static int n_tx(void *s, uint8_t *buf, size_t cap, size_t *len) {
    (void)s; (void)buf; (void)cap;
    *len = 0;
    return 0;
}
static void n_tick(void *s, uint32_t ms) { (void)s; (void)ms; }

static const ns_ops OPS = {
    "null_stack", NS_ABI_VERSION, n_create, n_destroy, n_rx, n_tx, n_tick,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

const ns_ops *ns_plugin_ops(void) { return &OPS; }
