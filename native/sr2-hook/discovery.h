#pragma once
#include <stdint.h>
#include <wchar.h>

/* Wintun can append a numeric suffix if Windows retained the previous name. */
static int tunnel_name(const wchar_t *alias)
{
    const wchar_t prefix[] = L"SR2 EOS";
    size_t n = sizeof prefix / sizeof *prefix - 1;
    if (wcsncmp(alias, prefix, n)) return 0;
    alias += n;
    if (!*alias) return 1;
    if (*alias++ != L' ' || !*alias) return 0;
    while (*alias) {
        if (*alias < L'0' || *alias > L'9') return 0;
        ++alias;
    }
    return 1;
}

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
