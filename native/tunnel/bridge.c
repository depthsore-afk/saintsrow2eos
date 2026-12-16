#include "tunnel.h"
#include "packet.h"
#include "handshake.h"
#include <mmsystem.h>
#include "eos_sdk.h"
#include "eos_connect.h"
#include "eos_p2p.h"
#include <stdio.h>

static EOS_HPlatform platform;
static EOS_HConnect connect_api;
static EOS_HP2P p2p;
static EOS_ProductUserId local, peer;
static EOS_P2P_SocketId socket_id = {EOS_P2P_SOCKETID_API_LATEST, "SR2LanV1"};
static volatile LONG stopping;
static int failed;
static ULONGLONG login_deadline;

static BOOL WINAPI on_break(DWORD event)
{
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stopping, 1);
    return TRUE;
}

static int check(const char *action, EOS_EResult result)
{
    if (result == EOS_Success) return 1;
    fprintf(stderr, "%s: %s\n", action, EOS_EResult_ToString(result));
    failed = 1;
    return 0;
}

static int retryable(EOS_EResult result)
{
    return result == EOS_NoConnection || result == EOS_TimedOut ||
           result == EOS_NetworkDisconnected || result == EOS_ServiceFailure ||
           result == EOS_TooManyRequests || result == EOS_LimitExceeded || result == EOS_OperationWillRetry;
}

static ULONGLONG auth_retry;
static unsigned attempts;
static int need_device;
static void create_device(void);

static int defer_auth(EOS_EResult result)
{
    /* EOS owns a still-pending operation and will call us again. Never
       submit a second operation or reuse a CreateUser continuance token. */
    if (failed || stopping || result == EOS_OperationWillRetry) return 1;
    if (!retryable(result) || attempts >= 4) return 0;
    auth_retry = GetTickCount64() + (2000u << attempts++);
    return 1;
}

static void finish_login(const char *action, EOS_EResult result, EOS_ProductUserId user)
{
    if (!check(action, result)) return;
    if (!user || !EOS_ProductUserId_IsValid(user) || (local && local != user)) {
        fputs("EOS Connect login: invalid or changed identity. Restart the bridge.\n", stderr);
        failed = 1;
        return;
    }
    local = user;
    login_deadline = auth_retry = 0;
    attempts = 0;
}

static void EOS_CALL created_user(const EOS_Connect_CreateUserCallbackInfo *info)
{
    if (defer_auth(info->ResultCode)) return;
    finish_login("Create product user", info->ResultCode, info->LocalUserId);
}

static void EOS_CALL logged_in(const EOS_Connect_LoginCallbackInfo *info)
{
    if (defer_auth(info->ResultCode)) return;
    if (info->ResultCode == EOS_InvalidUser && !local && info->ContinuanceToken) {
        EOS_Connect_CreateUserOptions options = {EOS_CONNECT_CREATEUSER_API_LATEST, info->ContinuanceToken};
        EOS_Connect_CreateUser(connect_api, &options, NULL, created_user);
        return;
    }
    finish_login("EOS Connect login", info->ResultCode, info->LocalUserId);
}

static void login(void)
{
    EOS_Connect_Credentials credentials = { .ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST,
        .Type = EOS_ECT_DEVICEID_ACCESS_TOKEN };
    EOS_Connect_UserLoginInfo user = { .ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST,
        .DisplayName = "SR2 Player" };
    EOS_Connect_LoginOptions options = {EOS_CONNECT_LOGIN_API_LATEST, &credentials, &user};
    if (!login_deadline) login_deadline = GetTickCount64() + 90000;
    EOS_Connect_Login(connect_api, &options, NULL, logged_in);
}

static void EOS_CALL device_ready(const EOS_Connect_CreateDeviceIdCallbackInfo *info)
{
    if (defer_auth(info->ResultCode)) return;
    if (info->ResultCode == EOS_DuplicateNotAllowed || check("Create device ID", info->ResultCode)) {
        need_device = 0;
        login();
    }
}

static void create_device(void)
{
    EOS_Connect_CreateDeviceIdOptions device = {EOS_CONNECT_CREATEDEVICEID_API_LATEST, "Windows PC"};
    EOS_Connect_CreateDeviceId(connect_api, &device, NULL, device_ready);
}

static void EOS_CALL expiring(const EOS_Connect_AuthExpirationCallbackInfo *info)
{
    if (!stopping && !failed && info->LocalUserId == local && !login_deadline) login();
}

static HANDLE ui_input;

static void tick(void)
{
    if (ui_input) {
        DWORD available;
        if (!PeekNamedPipe(ui_input, NULL, 0, NULL, &available, NULL) || available)
            InterlockedExchange(&stopping, 1);
    }
    if (stopping) return;
    EOS_Platform_Tick(platform);
    ULONGLONG now = GetTickCount64();
    if (failed || stopping) return;
    if (login_deadline && now >= login_deadline) {
        fputs("EOS authentication timed out. Check deployment and connectivity.\n", stderr);
        failed = 1;
    } else if (auth_retry && now >= auth_retry) {
        auth_retry = 0;
        if (need_device) create_device(); else login();
    }
}

/* An expired token can briefly outlive the expiration notification. Allow
 * one bounded re-login, without racing a refresh that is already in flight. */
static ULONGLONG refresh_after;
static int p2p_retryable(EOS_EResult result)
{
    if (result != EOS_InvalidAuth || failed || stopping) return retryable(result);
    if (login_deadline) return 1;
    ULONGLONG now = GetTickCount64();
    if (now < refresh_after) return 0;
    refresh_after = now + 120000;
    login();
    return 1;
}

#ifdef _WIN32
#include "rooms.h"
#endif

static int configure_relay(void)
{
    EOS_P2P_SetRelayControlOptions options = {
        .ApiVersion = EOS_P2P_SETRELAYCONTROL_API_LATEST, .RelayControl = EOS_RC_AllowRelays
    };
    return check("Configure relay policy", EOS_P2P_SetRelayControl(p2p, &options));
}

static EOS_EResult transmit(const void *packet, unsigned n, uint8_t channel)
{
    EOS_P2P_SendPacketOptions options = { .ApiVersion = EOS_P2P_SENDPACKET_API_LATEST,
        .LocalUserId = local, .RemoteUserId = peer, .SocketId = &socket_id,
        .DataLengthBytes = n, .Data = packet, .Channel = channel, .Reliability = EOS_PR_UnreliableUnordered,
        .bAllowDelayedDelivery = EOS_FALSE };
    return EOS_P2P_SendPacket(p2p, &options);
}

static EOS_EResult send_ip(const uint8_t *packet, unsigned n, uint32_t sequence)
{
    if (n <= EOS_P2P_MAX_PACKET_SIZE) return transmit(packet,n,0);
    uint8_t frame[FRAGMENT_HEADER+FRAGMENT_DATA];
    memcpy(frame+1,&sequence,sizeof sequence);
    for (unsigned part=0;part<2;++part) {
        unsigned offset=part*FRAGMENT_DATA;
        unsigned length=part ? n-offset : FRAGMENT_DATA;
        frame[0]=(uint8_t)part;
        memcpy(frame+FRAGMENT_HEADER,packet+offset,length);
        EOS_EResult r=transmit(frame,FRAGMENT_HEADER+length,1);
        if (r!=EOS_Success) return r;
    }
    return EOS_Success;
}

/* Channel 2 is independent of the heartbeat. An immediate echo avoids
 * measuring the peer's heartbeat interval. Never trust a remote timestamp. */
typedef struct {
    ULONGLONG sent, next, reply_after;
    uint32_t serial;
    int pending;
} Latency;
static ULONGLONG latency_clock(void)
{
#ifdef _WIN32
    LARGE_INTEGER ticks, frequency;
    if (QueryPerformanceFrequency(&frequency) && QueryPerformanceCounter(&ticks)) {
        return (ULONGLONG)(ticks.QuadPart / frequency.QuadPart) * 1000 +
            (ULONGLONG)(ticks.QuadPart % frequency.QuadPart) * 1000 / frequency.QuadPart;
    }
#endif
    return GetTickCount64();
}
static void probe_latency(Latency *p, ULONGLONG now)
{
    if (now < p->next) return;
    if (p->pending) puts("RTT unknown");
    uint8_t message[5] = {0};
    ++p->serial;
    memcpy(message+1, &p->serial, sizeof p->serial);
    p->sent = now;
    p->next = now + 2000;
    p->pending = transmit(message, sizeof message, 2) == EOS_Success;
    if (!p->pending) puts("RTT unknown");
}
static void latency_message(Latency *p, uint8_t *data, uint32_t size, ULONGLONG now)
{
    if (size != 5) return;
    if (!data[0] && now >= p->reply_after) {
        p->reply_after = now + 250;
        data[0] = 1;
        transmit(data, size, 2);
    } else if (data[0] == 1 && p->pending && now < p->next &&
               !memcmp(data+1, &p->serial, sizeof p->serial)) {
        p->pending = 0;
        printf("RTT %u\n", (unsigned)(now - p->sent));
    }
}

static ULONGLONG accept_at;

static int accept_friend(void)
{
    EOS_P2P_AcceptConnectionOptions options = {EOS_P2P_ACCEPTCONNECTION_API_LATEST, local, peer, &socket_id};
    EOS_EResult result = EOS_P2P_AcceptConnection(p2p, &options);
    accept_at = 0;
    if (p2p_retryable(result)) {
        accept_at = GetTickCount64() + 2000;
        return 0;
    }
    return check("Accept friend", result);
}

static void EOS_CALL requested(const EOS_P2P_OnIncomingConnectionRequestInfo *info)
{
    if (info->LocalUserId == local && info->RemoteUserId == peer && info->SocketId &&
        !strcmp(info->SocketId->SocketName, socket_id.SocketName) && accept_friend())
        puts("Accepted friend request");
}

static int peer_closed;

static void EOS_CALL closed(const EOS_P2P_OnRemoteConnectionClosedInfo *info)
{
    if (info->LocalUserId == local && info->RemoteUserId == peer) {
        peer_closed = 1;
        accept_at = GetTickCount64() + 500;
        printf("EOS peer closed: %d\n", (int)info->Reason);
    }
}

static void EOS_CALL route_changed(const EOS_P2P_OnPeerConnectionEstablishedInfo *info)
{
    if (info->LocalUserId != local || info->RemoteUserId != peer) return;
    if (info->NetworkType == EOS_NCT_DirectConnection) puts("Route: direct");
    else if (info->NetworkType == EOS_NCT_RelayedConnection) puts("Route: relay");
}

typedef struct {
    EOS_NotificationId request, closed, route;
} Listeners;

static void unlisten(Listeners *ids)
{
    if (ids->request) EOS_P2P_RemoveNotifyPeerConnectionRequest(p2p, ids->request);
    if (ids->route) EOS_P2P_RemoveNotifyPeerConnectionEstablished(p2p, ids->route);
    if (ids->closed) EOS_P2P_RemoveNotifyPeerConnectionClosed(p2p, ids->closed);
    *ids = (Listeners){0};
}

static int listen_for_peer(Listeners *ids)
{
    /* Request and establishment callbacks must be rebound after an offline interval. */
    unlisten(ids);
    EOS_P2P_AddNotifyPeerConnectionRequestOptions req = {EOS_P2P_ADDNOTIFYPEERCONNECTIONREQUEST_API_LATEST, local, &socket_id};
    EOS_P2P_AddNotifyPeerConnectionClosedOptions end = {EOS_P2P_ADDNOTIFYPEERCONNECTIONCLOSED_API_LATEST, local, &socket_id};
    EOS_P2P_AddNotifyPeerConnectionEstablishedOptions route = {EOS_P2P_ADDNOTIFYPEERCONNECTIONESTABLISHED_API_LATEST, local, &socket_id};
    ids->request = EOS_P2P_AddNotifyPeerConnectionRequest(p2p, &req, NULL, requested);
    ids->closed = EOS_P2P_AddNotifyPeerConnectionClosed(p2p, &end, NULL, closed);
    ids->route = EOS_P2P_AddNotifyPeerConnectionEstablished(p2p, &route, NULL, route_changed);
    if (ids->request && ids->closed && ids->route) return 1;
    unlisten(ids);
    return 0;
}

static int pair(Tunnel *t, unsigned side)
{
    Listeners ids = {0};
    unsigned listener_failures = 0;
    ULONGLONG bind_at = 0;
    EOS_P2P_ReceivePacketOptions receive = { .ApiVersion = EOS_P2P_RECEIVEPACKET_API_LATEST,
        .LocalUserId = local, .MaxDataSizeBytes = EOS_P2P_MAX_PACKET_SIZE };
    Handshake handshake = {.serial = (uint32_t)GetTickCount64() ^ (GetCurrentProcessId() << 16)};
    uint8_t hello[HELLO_BYTES];
    unsigned sent = 0, received = 0, dropped = 0;
    ULONGLONG next_hello = 0, next_status = 0, last_peer = 0;
    ULONGLONG retry_at = GetTickCount64() + 45000;
    EOS_P2P_CloseConnectionOptions close = {EOS_P2P_CLOSECONNECTION_API_LATEST, local, peer, &socket_id};
    int connected = 0;
    int fine_timer = 0;
    Assembly assembly = {0};
    Latency latency = {.serial = handshake.serial};
    HANDLE readable=t->read_event(t->session);
    if (!readable || readable == INVALID_HANDLE_VALUE) {
        fputs("Adapter wait event unavailable.\n", stderr);
        failed = 1;
    }
    uint32_t sequence=handshake.serial;
    while (!stopping && !failed) {
        unsigned sent_before=sent;
        int incoming=0;
        tick();
        ULONGLONG now = GetTickCount64();
        if (failed || stopping) break;
        if (peer_closed || (connected && now - last_peer > 12000)) {
            if (!peer_closed) puts("Lost peer heartbeat. Waiting for reconnection.");
            if (fine_timer) timeEndPeriod(1);
            fine_timer = connected = peer_closed = 0;
            reset_hello(&handshake);
            bind_at = next_hello = now;
            unlisten(&ids);
            retry_at = now + 45000;
            memset(&assembly, 0, sizeof assembly);
            latency.next = latency.pending = 0;
        }
#ifdef _WIN32
        if (departed(now, connected)) {
            fputs("Room expired\n", stderr);
            failed = 1;
            break;
        }
#endif
        if (!ids.request) {
            if (now < bind_at) {
                if (WaitForSingleObject(readable, 10) == WAIT_FAILED) failed = 1;
                continue;
            }
            if (!listen_for_peer(&ids)) {
                if (++listener_failures >= 5) {
                    fputs("EOS listener unavailable\n", stderr);
                    failed = 1;
                    break;
                }
                bind_at = now + 2000;
                continue;
            }
            listener_failures = 0;
            accept_friend();
        } else if (accept_at && now >= accept_at) accept_friend();
        for (int i = 0; i < 128 && !failed; ++i) {
            uint8_t packet[EOS_P2P_MAX_PACKET_SIZE], channel;
            uint32_t length;
            EOS_ProductUserId sender;
            EOS_P2P_SocketId socket_out;
            EOS_EResult r = EOS_P2P_ReceivePacket(p2p, &receive, &sender, &socket_out, &channel, packet, &length);
            if (r == EOS_NotFound || p2p_retryable(r)) break;
            if (!check("Receive packet", r)) break;
            ++incoming;
            if (sender != peer || channel > 2 || strcmp(socket_out.SocketName, socket_id.SocketName)) continue;
            if (channel == 2) {
                if (connected) latency_message(&latency, packet, length, latency_clock());
                continue;
            }
            const uint8_t *ip=packet;
            if (channel==1) {
                if (!connected) continue;
                length=(uint32_t)assemble(&assembly,packet,length,now);
                if (!length) continue;
                ip=assembly.bytes;
            }
            int first = !handshake.remote && !handshake.legacy;
            HelloResult probe = channel ? NOT_HELLO : read_hello(&handshake, side, packet, length, now);
            if (probe != NOT_HELLO) {
                if (probe == WRONG_VERSION || probe == WRONG_ROLE) {
                    fputs(probe == WRONG_ROLE ? "Choose host on one PC and join on the other.\n"
                                              : "Peer version mismatch\n", stderr);
                    failed = 1;
                    break;
                }
                if (first) next_hello = now;
                if (probe != CONFIRMED) continue;
                last_peer = now;
                if (!connected) {
                    puts("Peer connected. Open LAN co-op on both PCs.");
                    /* Limit finer scheduling to active gameplay. */
                    fine_timer = timeBeginPeriod(1) == TIMERR_NOERROR;
                    next_hello = now;
                }
                connected = 1;
            } else if (connected && bridge_packet(ip, length, 3-side, side)) {
                BYTE *target = t->allocate(t->session, length);
                if (target) { memcpy(target, ip, length); t->send(t->session, target); ++received; }
                else {
                    DWORD error = GetLastError();
                    ++dropped;
                    if (error != ERROR_BUFFER_OVERFLOW) {
                        fprintf(stderr, "Adapter write failed: %lu\n", error);
                        failed = 1;
                    }
                }
            }
        }
        if (failed || stopping) break;
        /* Give queued acknowledgements a chance before resetting a stalled route. */
        if (!connected && !login_deadline && now >= retry_at) {
            puts("Refreshing peer connection.");
            EOS_EResult r = EOS_P2P_CloseConnection(p2p, &close);
            if (!p2p_retryable(r) && !check("Close connection", r)) break;
            reset_hello(&handshake);
            unlisten(&ids);
            bind_at = next_hello = now + 500;
            retry_at = now + 45000;
        }
        if (connected) probe_latency(&latency, latency_clock());
        if (now >= next_hello) {
            unsigned size = make_hello(&handshake, side, hello);
            EOS_EResult r = transmit(hello, size, 0);
            if (r != EOS_Success && !p2p_retryable(r)) { check("Send heartbeat", r); break; }
            next_hello = now + (connected ? 2000 : 1000);
        }
        for (int i = 0; i < 128 && !failed; ++i) {
            DWORD length;
            BYTE *packet = t->receive(t->session, &length);
            if (!packet) {
                DWORD err = GetLastError();
                if (err != ERROR_NO_MORE_ITEMS) {
                    fprintf(stderr, "Adapter read failed: %lu\n", err);
                    failed = 1;
                }
                break;
            }
            if (connected && bridge_packet(packet, length, side, 3-side)) {
                EOS_EResult r = send_ip(packet, length, ++sequence);
                if (r == EOS_Success) ++sent;
                else if (p2p_retryable(r)) ++dropped;
                else check("Send LAN packet", r);
            }
            t->release(t->session, packet);
        }
        if (now >= next_status) {
            printf("%s | LAN packets sent %u, received %u, dropped %u\n",
                connected ? "Connected" : "Waiting for friend", sent, received, dropped);
            next_status = now + 2000;
        }
        /* Tick EOS immediately after enqueueing a LAN burst, before waiting for more input. */
        if (!incoming && sent == sent_before &&
            WaitForSingleObject(readable, connected ? 1 : 10) == WAIT_FAILED) {
            fprintf(stderr, "Adapter wait failed: %lu\n", GetLastError());
            failed = 1;
        }
    }
    if (fine_timer) timeEndPeriod(1);
    unlisten(&ids);
    EOS_P2P_CloseConnection(p2p, &close);
    return !failed;
}

int main(int argc, char **argv)
{
    int managed = argc > 1 && !strcmp(argv[1], "--managed");
    if (managed || (argc > 1 && !strcmp(argv[1], "--gui"))) {
        ui_input = GetStdHandle(STD_INPUT_HANDLE);
        setvbuf(stdout, NULL, _IONBF, 0);
        ++argv;
        --argc;
    }
    int id_only = argc == 2 && !strcmp(argv[1], "id");
    unsigned side = 0;
    if (argc == 3 && !strcmp(argv[1], "host")) side = 1;
    if (argc == 3 && !strcmp(argv[1], "join")) side = 2;
    int room = 0;
#ifdef _WIN32
    if (managed && argc == 4 && (!strcmp(argv[1], "create") || !strcmp(argv[1], "enter"))) {
        const char *hex = "0123456789abcdef";
        if (strlen(argv[2]) != 32 || strspn(argv[2],hex) != 32 ||
            strlen(argv[3]) != 32 || strspn(argv[3],hex) != 32) return 2;
        room = 1;
        side = !strcmp(argv[1], "create") ? 1 : 2;
        memcpy(socket_id.SocketName, argv[3], 33);
    }
#endif
    if (!id_only && !side) { puts("Usage: sr2-eos id | host FRIEND_ID | join FRIEND_ID"); return 2; }
    SetConsoleCtrlHandler(on_break, TRUE);
    const char *keys[] = {"ProductId","SandboxId","DeploymentId","ClientId","ClientSecret"};
    char values[5][258];
    for (int i = 0; i < 5; ++i) {
        if (managed) {
            if (!fgets(values[i], sizeof values[i], stdin) || !strchr(values[i], '\n')) return 2;
            values[i][strcspn(values[i], "\r\n")] = 0;
            if (!*values[i]) return 2;
            continue;
        }
        DWORD n = GetPrivateProfileStringA("EOS", keys[i], "", values[i], sizeof values[i], ".\\eos.ini");
        if (!n || n >= sizeof values[i]-1) {
            fprintf(stderr, "Missing or invalid %s in eos.ini in the current folder.\n", keys[i]); return 2;
        }
    }
    EOS_InitializeOptions init = { .ApiVersion = EOS_INITIALIZE_API_LATEST,
        .ProductName = "Ultor Relay", .ProductVersion = "1.0.0" };
    if (!check("EOS initialization", EOS_Initialize(&init))) return 1;
    EOS_Platform_Options options = { .ApiVersion = EOS_PLATFORM_OPTIONS_API_LATEST,
        .ProductId = values[0], .SandboxId = values[1], .DeploymentId = values[2],
        .ClientCredentials = {values[3], values[4]}, .Flags = EOS_PF_DISABLE_OVERLAY };
    platform = EOS_Platform_Create(&options);
    int status = 1;
    Tunnel tunnel = {0};
    EOS_NotificationId refresh = EOS_INVALID_NOTIFICATIONID;
    if (!platform) { fputs("EOS platform creation failed. Check eos.ini.\n", stderr); goto done; }
    connect_api = EOS_Platform_GetConnectInterface(platform);
    p2p = EOS_Platform_GetP2PInterface(platform);
    if (!connect_api || (!id_only && !p2p)) {
        fputs("EOS interface unavailable. Check the SDK and deployment.\n", stderr);
        goto done;
    }
    if (!id_only && !configure_relay()) goto done;
    need_device = 1;
    login_deadline = GetTickCount64() + 90000;
    create_device();
    while (!local && !failed && !stopping) { tick(); Sleep(10); }
    if (!local || failed || stopping) goto done;
    char id[EOS_PRODUCTUSERID_MAX_LENGTH+1];
    int32_t size = sizeof id;
    if (!check("Read player ID", EOS_ProductUserId_ToString(local, id, &size))) goto done;
    printf("Your player ID: %s\n", id);
    if (id_only) { status = 0; goto done; }
    if (!room) peer = EOS_ProductUserId_FromString(argv[2]);
    if (!room && (!peer || !EOS_ProductUserId_IsValid(peer) || peer == local)) {
        fputs("Enter your friend's EOS product user ID from their id command.\n", stderr); goto done;
    }
    EOS_Connect_AddNotifyAuthExpirationOptions auth = {EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST};
    refresh = EOS_Connect_AddNotifyAuthExpiration(connect_api, &auth, NULL, expiring);
    if (!refresh) { fputs("Failed to register for login refresh.\n", stderr); goto done; }
#ifdef _WIN32
    if (room && !enter_room(side, argv[2])) goto done;
#endif
    if (!start_tunnel(&tunnel, side)) {
        DWORD error = GetLastError();
        if (error == ERROR_ALREADY_EXISTS) fputs("Another SR2 bridge is already running.\n", stderr);
        else fprintf(stderr, "Virtual adapter setup failed (Windows error %lu). Check wintun.dll and administrator rights.\n", error);
        goto done;
    }
    printf("SR2 EOS adapter: 10.203.72.%u/30. Ctrl+C to stop.\n", side);
    status = pair(&tunnel, side) ? 0 : 1;
done:
    stop_tunnel(&tunnel);
#ifdef _WIN32
    if (room) end_room();
#endif
    if (refresh) EOS_Connect_RemoveNotifyAuthExpiration(connect_api, refresh);
    if (platform) EOS_Platform_Release(platform);
    EOS_Shutdown();
    return status;
}
