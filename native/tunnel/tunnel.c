#include "tunnel.h"
#include "packet.h"
#include <iphlpapi.h>
#include <stdio.h>

int start_tunnel(Tunnel *t, unsigned address)
{
    /* Concurrent bridges would install conflicting routes for the same /30. */
    t->instance = CreateMutexW(NULL, FALSE, L"Local\\SR2-EOS-LAN-Bridge");
    if (!t->instance || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    HMODULE dll = LoadLibraryExW(L"wintun.dll", NULL,
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return 0;
    t->library = dll;
#define LOAD(field, type, name) if (!(t->field = (type *)GetProcAddress(dll, name))) return 0
    LOAD(create, WINTUN_CREATE_ADAPTER_FUNC, "WintunCreateAdapter");
    LOAD(close, WINTUN_CLOSE_ADAPTER_FUNC, "WintunCloseAdapter");
    LOAD(luid, WINTUN_GET_ADAPTER_LUID_FUNC, "WintunGetAdapterLUID");
    LOAD(read_event, WINTUN_GET_READ_WAIT_EVENT_FUNC, "WintunGetReadWaitEvent");
    LOAD(start, WINTUN_START_SESSION_FUNC, "WintunStartSession");
    LOAD(end, WINTUN_END_SESSION_FUNC, "WintunEndSession");
    LOAD(receive, WINTUN_RECEIVE_PACKET_FUNC, "WintunReceivePacket");
    LOAD(release, WINTUN_RELEASE_RECEIVE_PACKET_FUNC, "WintunReleaseReceivePacket");
    LOAD(allocate, WINTUN_ALLOCATE_SEND_PACKET_FUNC, "WintunAllocateSendPacket");
    LOAD(send, WINTUN_SEND_PACKET_FUNC, "WintunSendPacket");
#undef LOAD
    t->adapter = t->create(L"SR2 EOS", L"SR2 EOS", NULL);
    if (!t->adapter) return 0;
    MIB_UNICASTIPADDRESS_ROW ip;
    InitializeUnicastIpAddressEntry(&ip);
    t->luid(t->adapter, &ip.InterfaceLuid);
    ip.Address.Ipv4.sin_family = AF_INET;
    ip.Address.Ipv4.sin_addr.s_addr = htonl(0x0acb4800u + address);
    ip.OnLinkPrefixLength = 30;
    ip.DadState = IpDadStatePreferred;
    DWORD error = CreateUnicastIpAddressEntry(&ip);
    if (error) { SetLastError(error); return 0; }
    MIB_IPINTERFACE_ROW iface;
    InitializeIpInterfaceEntry(&iface);
    iface.Family = AF_INET;
    iface.InterfaceLuid = ip.InterfaceLuid;
    error = GetIpInterfaceEntry(&iface);
    if (error) { SetLastError(error); return 0; }
    iface.NlMtu = BRIDGE_MTU;
    iface.SitePrefixLength = 0;
    iface.UseAutomaticMetric = FALSE;
    iface.Metric = 1;
    error = SetIpInterfaceEntry(&iface);
    if (error) { SetLastError(error); return 0; }
    t->session = t->start(t->adapter, 0x400000);
    return t->session != NULL;
}

void stop_tunnel(Tunnel *t)
{
    if (t->session) t->end(t->session);
    if (t->adapter) t->close(t->adapter);
    if (t->library) FreeLibrary(t->library);
    if (t->instance) CloseHandle(t->instance);
    *t = (Tunnel){0};
}
