/*
 * port_host_time.c -- virtual clock for host tests. Time moves only when a test says so, so every
 * run is deterministic. Never built for the PowerPC target (that is port_copland_time.c).
 */
#include "net_port.h"

static uint64_t g_us;

void net_port_host_time_set_us(uint64_t us) { g_us = us; }
void net_port_host_time_advance_us(uint32_t us) { g_us += us; }
void net_port_host_time_advance_ms(uint32_t ms) { g_us += (uint64_t)ms * 1000u; }

uint64_t net_port_micros64(void) { return g_us; }
uint32_t net_port_micros(void)   { return (uint32_t)g_us; }
uint32_t net_port_millis(void)   { return (uint32_t)(g_us / 1000u); }
