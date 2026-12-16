#pragma once
#include "wintun.h"
typedef struct {
    HMODULE library;
    HANDLE instance;
    WINTUN_ADAPTER_HANDLE adapter;
    WINTUN_SESSION_HANDLE session;
    WINTUN_CREATE_ADAPTER_FUNC *create;
    WINTUN_CLOSE_ADAPTER_FUNC *close;
    WINTUN_GET_ADAPTER_LUID_FUNC *luid;
    WINTUN_GET_READ_WAIT_EVENT_FUNC *read_event;
    WINTUN_START_SESSION_FUNC *start;
    WINTUN_END_SESSION_FUNC *end;
    WINTUN_RECEIVE_PACKET_FUNC *receive;
    WINTUN_RELEASE_RECEIVE_PACKET_FUNC *release;
    WINTUN_ALLOCATE_SEND_PACKET_FUNC *allocate;
    WINTUN_SEND_PACKET_FUNC *send;
} Tunnel;
int start_tunnel(Tunnel *t, unsigned address);
void stop_tunnel(Tunnel *t);
