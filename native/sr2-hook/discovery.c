#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>
#include "discovery.h"

typedef int (WSAAPI *GameSend)(SOCKET,const char *,int,int,const struct sockaddr *,int);
static GameSend game_send;
static DWORD peer_ip;
static MIB_IPADDRTABLE *interfaces;
static SRWLOCK route_lock = SRWLOCK_INIT;
static ULONGLONG refresh_at;
static LONG initialized;

/* Only categories and Winsock result codes are written. No payloads or addresses. */
static HANDLE report=INVALID_HANDLE_VALUE;
static DWORD advertised_host;
static LONG seen[5][2];

static void note(const char *text)
{
    DWORD written;
    if (report!=INVALID_HANDLE_VALUE) WriteFile(report,text,(DWORD)strlen(text),&written,NULL);
}

static void open_report(void)
{
    wchar_t path[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,MAX_PATH);
    const wchar_t suffix[]=L"\\SR2-EOS-join.log";
    if (!n || n+sizeof suffix/sizeof *suffix>MAX_PATH) return;
    wcscat(path,suffix);
    report=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    note("plugin started\r\n");
}

static int is_broadcast(DWORD dest)
{
    if (dest == INADDR_BROADCAST || dest == 0x0acb4803u) return 1;
    if (!(dest & 1) || !interfaces) return 0;
    for (DWORD i=0;i<interfaces->dwNumEntries;++i) {
        const MIB_IPADDRROW *ip=&interfaces->table[i];
        if (subnet_broadcast(dest,ntohl(ip->dwAddr),ntohl(ip->dwMask))) return 1;
    }
    return 0;
}

static DWORD find_peer(void)
{
    MIB_UNICASTIPADDRESS_TABLE *ips;
    if (GetUnicastIpAddressTable(AF_INET,&ips)) return 0;
    DWORD target = 0;
    for (ULONG i=0;i<ips->NumEntries;++i) {
        MIB_UNICASTIPADDRESS_ROW *ip=&ips->Table[i];
        if (ip->OnLinkPrefixLength != 30 || ip->DadState != IpDadStatePreferred) continue;
        DWORD candidate = tunnel_peer(ntohl(ip->Address.Ipv4.sin_addr.s_addr));
        if (!candidate) continue;
        wchar_t alias[IF_MAX_STRING_SIZE + 1];
        if (ConvertInterfaceLuidToAlias(&ip->InterfaceLuid, alias, IF_MAX_STRING_SIZE + 1)
            || !tunnel_name(alias)) continue;
        if (target) { target = 0; break; } /* Ambiguous route. */
        target = candidate;
    }
    FreeMibTable(ips);
    return target;
}

/* Refresh lazily. Ordinary traffic to the tunnel peer needs no adapter lookup. */
static DWORD discovery_target(DWORD address, int *alias)
{
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&route_lock);
    if (now >= refresh_at) {
        ReleaseSRWLockShared(&route_lock);
        AcquireSRWLockExclusive(&route_lock);
        if (now >= refresh_at) {
            DWORD target = find_peer();
            if (target != peer_ip || !refresh_at)
                note(target ? "tunnel ready\r\n" : "waiting for SR2 EOS adapter\r\n");
            peer_ip = target;
            refresh_at = now + 1000;
            ULONG bytes = 0;
            if (GetIpAddrTable(NULL,&bytes,FALSE) == ERROR_INSUFFICIENT_BUFFER) {
                MIB_IPADDRTABLE *table = HeapAlloc(GetProcessHeap(),0,bytes);
                if (table && GetIpAddrTable(table,&bytes,FALSE) == NO_ERROR) {
                    if (interfaces) HeapFree(GetProcessHeap(),0,interfaces);
                    interfaces = table;
                } else if (table) HeapFree(GetProcessHeap(),0,table);
            }
        }
        ReleaseSRWLockExclusive(&route_lock);
        AcquireSRWLockShared(&route_lock);
    }
    *alias = guest_alias(peer_ip, advertised_host, address);
    DWORD result = (*alias || is_broadcast(address)) ? peer_ip : 0;
    ReleaseSRWLockShared(&route_lock);
    return result;
}

static int WSAAPI lan_send(SOCKET s,const char *buf,int len,int flags,const struct sockaddr *to,int size)
{
    int entry_error=WSAGetLastError();
    struct sockaddr_in dst;
    enum { OTHER, PEER, DISCOVERY, PRIVATE_LAN, ADVERTISED } kind=OTHER;
    if (to && size == sizeof dst && to->sa_family == AF_INET) {
        dst=*(const struct sockaddr_in *)to;
        DWORD address=ntohl(dst.sin_addr.s_addr);
        int alias = 0;
        DWORD target = 0;
        if (tunnel_peer(address)) kind=PEER;
        else if (((address & 1) || address == advertised_host) &&
                 (target = discovery_target(address, &alias)) != 0) {
            int type, optlen=sizeof type;
            if (getsockopt(s,SOL_SOCKET,SO_TYPE,(char *)&type,&optlen)==0 && type==SOCK_DGRAM) {
                dst.sin_addr.s_addr=htonl(target);
                to=(const struct sockaddr *)&dst;
                kind=alias ? ADVERTISED : DISCOVERY;
            }
        } else if ((address>>24)==10 || (address>>20)==0xac1 || (address>>16)==0xc0a8)
            kind=PRIVATE_LAN;
    }
    WSASetLastError(entry_error);
    int result=game_send(s,buf,len,flags,to,size);
    int error=WSAGetLastError();
    if (InterlockedCompareExchange(&seen[kind][result==SOCKET_ERROR],1,0)==0) {
        const char *names[]={"other","tunnel peer","discovery to peer","other private LAN","configured host to peer"};
        char msg[100];
        snprintf(msg,sizeof msg,"sendto: %s; Winsock result=%d\r\n",names[kind],result==SOCKET_ERROR?error:0);
        note(msg);
    }
    WSASetLastError(error);
    return result;
}

__declspec(dllexport) void InitializeASI(void)
{
    wchar_t exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL,exe,MAX_PATH);
    if (!length || length>=MAX_PATH) return;
    wchar_t *base_name = wcsrchr(exe,L'\\');
    if (!base_name || _wcsicmp(base_name+1,L"sr2_pc.exe")) return;
    if (InterlockedCompareExchange(&initialized,1,0)) return;
    open_report();
    /* Optional alias on the joining PC, beside the game executable. */
    {
        const wchar_t filename[]=L"SR2-EOS-LAN.ini";
        if ((size_t)(base_name+1-exe)+sizeof filename/sizeof *filename<=MAX_PATH) {
            wcscpy(base_name+1,filename);
            wchar_t value[32];
            IN_ADDR parsed;
            if (GetPrivateProfileStringW(L"LAN",L"ServerAddress",L"",value,32,exe) &&
                InetPtonW(AF_INET,value,&parsed)==1) {
                DWORD ip=ntohl(parsed.s_addr);
                if (ip && (ip>>24)!=127 && (ip>>24)<224 && !tunnel_peer(ip)) {
                    advertised_host=ip;
                    note("server alias configured for guest\r\n");
                }
            }
        }
    }

    BYTE *base=(BYTE *)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt=(IMAGE_NT_HEADERS *)(base+dos->e_lfanew);
    DWORD imports=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!imports) return;
    for (IMAGE_IMPORT_DESCRIPTOR *lib=(IMAGE_IMPORT_DESCRIPTOR *)(base+imports);lib->Name;++lib) {
        const char *name=(const char *)(base+lib->Name);
        if (_stricmp(name,"ws2_32.dll") && _stricmp(name,"wsock32.dll")) continue;
        HMODULE winsock=GetModuleHandleA(name);
        GameSend original=winsock?(GameSend)GetProcAddress(winsock,"sendto"):NULL;
        if (!original) continue;
        for (IMAGE_THUNK_DATA *slot=(IMAGE_THUNK_DATA *)(base+lib->FirstThunk);slot->u1.Function;++slot) {
            if (slot->u1.Function!=(ULONG_PTR)original) continue;
            DWORD protection;
            HMODULE pinned;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                    (LPCWSTR)lan_send,&pinned)) return;
            if (!VirtualProtect(slot,sizeof *slot,PAGE_READWRITE,&protection)) return;
            game_send=original;
            void *previous=InterlockedCompareExchangePointer((void * volatile *)&slot->u1.Function,(void *)lan_send,(void *)original);
            VirtualProtect(slot,sizeof *slot,protection,&protection);
            note(previous==(void *)original?"game sendto attached\r\n":"game sendto already changed\r\n");
            return;
        }
    }
    note("game sendto import missing\r\n");
}
