#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Wintun supplies raw IPv4, including individual IP fragments. */
#define BRIDGE_MTU 1100
static int bridge_packet(const uint8_t *p, size_t n, unsigned source, unsigned target)
{
    if (n < 20 || n > BRIDGE_MTU || (p[0] >> 4) != 4) return 0;
    unsigned header = (p[0] & 15u) * 4;
    if (header < 20 || header > n || (size_t)(p[2] * 256u + p[3]) != n) return 0;
    if (p[9] != 17 && p[9] != 1) return 0; /* game UDP and diagnostic ICMP */
    uint8_t subnet[] = {10, 203, 72};
    if (memcmp(p + 12, subnet, 3) || p[15] != source) return 0;
    return (!memcmp(p + 16, subnet, 3) && (p[19] == target || p[19] == 3))
        || !memcmp(p + 16, "\xff\xff\xff\xff", 4);
}
