#include "discovery.h"
#include <assert.h>

int main(void)
{
    assert(tunnel_name(L"SR2 EOS"));
    assert(tunnel_name(L"SR2 EOS 2"));
    assert(tunnel_name(L"SR2 EOS 123"));
    assert(!tunnel_name(L"SR2 EOS "));
    assert(!tunnel_name(L"SR2 EOS 2abc"));
    assert(!tunnel_name(L"VPN"));
    const uint32_t host = 0x0acb4801u, guest = 0x0acb4802u, alias = 0x1ad32f20u;
    assert(tunnel_peer(0) == 0);
    assert(tunnel_peer(host) == guest && tunnel_peer(guest) == host);
    assert(!tunnel_peer(host + 2));
    assert(!guest_alias(0, alias, alias));
    assert(guest_alias(host, alias, alias));
    assert(!guest_alias(guest, alias, alias));
    assert(!guest_alias(host, 0, 0));
    assert(!guest_alias(host, alias, alias + 1));
    assert(subnet_broadcast(host + 2, host, 0xfffffffcu));
    assert(subnet_broadcast(0xc0a801ff, 0xc0a80103, 0xffffff00));
    assert(!subnet_broadcast(0xc0a80103, 0xc0a80103, 0xffffff00));
    assert(!subnet_broadcast(0xc0a80103, 0xc0a80103, 0xffffffff));
    assert(!subnet_broadcast(0xc0a80103, 0xc0a80102, 0xfffffffe));
}
