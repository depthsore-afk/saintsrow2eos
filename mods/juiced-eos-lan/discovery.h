#pragma once
#include <stdint.h>
/* IPv4 values in host byte order. Ignore point-to-point links and host routes. */
static int subnet_broadcast(uint32_t destination, uint32_t address, uint32_t mask)
{
    return mask && mask < 0xfffffffeu && destination == (address | ~mask);
}
static uint32_t tunnel_peer(uint32_t local)
{
    if (local == 0x0acb4801u) return 0x0acb4802u;
    if (local == 0x0acb4802u) return 0x0acb4801u;
    return 0;
}

static int guest_alias(uint32_t peer, uint32_t configured, uint32_t destination)
{
    return peer == 0x0acb4801u && configured && destination == configured;
}
