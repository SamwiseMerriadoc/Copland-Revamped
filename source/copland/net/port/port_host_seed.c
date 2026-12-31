/* port_host_seed.c -- host-only: fixed, reproducible seed for tests. */
#include "net_port.h"

void net_port_host_seed_fixed(uint32_t value)
{
    uint8_t b[4];
    b[0] = (uint8_t)value; b[1] = (uint8_t)(value >> 8); b[2] = (uint8_t)(value >> 16); b[3] = (uint8_t)(value >> 24);
    net_port_rand_reset();
    net_port_entropy_mix_credit(b, 4, NET_PORT_ENTROPY_MAX_BITS);
}
