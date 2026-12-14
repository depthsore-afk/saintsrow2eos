#include "tunnel.h"
#include "packet.h"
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

static void EOS_CALL created_user(const EOS_Connect_CreateUserCallbackInfo *info)
{
    if (check("Create product user", info->ResultCode)) local = info->LocalUserId;
    login_deadline = 0;
}

static void EOS_CALL logged_in(const EOS_Connect_LoginCallbackInfo *info)
{
    if (info->ResultCode == EOS_InvalidUser && !local && info->ContinuanceToken) {
        EOS_Connect_CreateUserOptions options = {EOS_CONNECT_CREATEUSER_API_LATEST, info->ContinuanceToken};
        EOS_Connect_CreateUser(connect_api, &options, NULL, created_user);
        return;
    }
    if (check("EOS Connect login", info->ResultCode)) {
        if (local && local != info->LocalUserId) {
            fputs("Refresh returned a different identity. Restart the bridge.\n", stderr);
            failed = 1;
        }
        local = info->LocalUserId;
    }
    login_deadline = 0;
}

static void login(void)
{
    EOS_Connect_Credentials credentials = { .ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST,
        .Type = EOS_ECT_DEVICEID_ACCESS_TOKEN };
    EOS_Connect_UserLoginInfo user = { .ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST,
        .DisplayName = "SR2 Player" };
    EOS_Connect_LoginOptions options = {EOS_CONNECT_LOGIN_API_LATEST, &credentials, &user};
    login_deadline = GetTickCount64() + 90000;
    EOS_Connect_Login(connect_api, &options, NULL, logged_in);
}

static void EOS_CALL device_ready(const EOS_Connect_CreateDeviceIdCallbackInfo *info)
{
    if (info->ResultCode == EOS_DuplicateNotAllowed || check("Create device ID", info->ResultCode))
        login();
}

static void EOS_CALL expiring(const EOS_Connect_AuthExpirationCallbackInfo *info)
{
    if (info->LocalUserId == local && !login_deadline) login();
}

static HANDLE ui_input;

static void tick(void)
{
    if (ui_input) {
        DWORD available;
        if (!PeekNamedPipe(ui_input, NULL, 0, NULL, &available, NULL) || available)
            InterlockedExchange(&stopping, 1);
    }
    EOS_Platform_Tick(platform);
    if (login_deadline && GetTickCount64() > login_deadline) {
        fputs("EOS authentication timed out. Check deployment and connectivity.\n", stderr);
        failed = 1;
    }
}

static EOS_EResult transmit(const void *packet, unsigned n, int heartbeat, uint8_t channel)
{
    EOS_P2P_SendPacketOptions options = { .ApiVersion = EOS_P2P_SENDPACKET_API_LATEST,
        .LocalUserId = local, .RemoteUserId = peer, .SocketId = &socket_id,
        .DataLengthBytes = n, .Data = packet, .Channel = channel, .Reliability = channel ? EOS_PR_ReliableOrdered : EOS_PR_UnreliableUnordered,
        .bAllowDelayedDelivery = heartbeat };
    return EOS_P2P_SendPacket(p2p, &options);
}

static EOS_EResult send_ip(const uint8_t *packet, unsigned n, uint32_t sequence)
{
    if (n <= EOS_P2P_MAX_PACKET_SIZE) return transmit(packet,n,0,0);
    uint8_t frame[FRAGMENT_HEADER+FRAGMENT_DATA];
    memcpy(frame+1,&sequence,sizeof sequence);
    for (unsigned part=0;part<2;++part) {
        unsigned offset=part*FRAGMENT_DATA;
        unsigned length=part ? n-offset : FRAGMENT_DATA;
        frame[0]=(uint8_t)part;
        memcpy(frame+FRAGMENT_HEADER,packet+offset,length);
        EOS_EResult r=transmit(frame,FRAGMENT_HEADER+length,0,1);
        if (r!=EOS_Success) return r;
    }
    return EOS_Success;
}

static int retryable(EOS_EResult result)
{
    return result == EOS_NoConnection || result == EOS_TimedOut ||
           result == EOS_LimitExceeded || result == EOS_OperationWillRetry;
}

static int accept_friend(void)
{
    EOS_P2P_AcceptConnectionOptions options = {EOS_P2P_ACCEPTCONNECTION_API_LATEST, local, peer, &socket_id};
    EOS_EResult result = EOS_P2P_AcceptConnection(p2p, &options);
    if (retryable(result)) return 0;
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
        printf("EOS peer closed: %d\n", (int)info->Reason);
    }
}

static void EOS_CALL route_changed(const EOS_P2P_OnPeerConnectionEstablishedInfo *info)
{
    if (info->LocalUserId != local || info->RemoteUserId != peer) return;
    if (info->NetworkType == EOS_NCT_DirectConnection) puts("Route: direct");
    else if (info->NetworkType == EOS_NCT_RelayedConnection) puts("Route: relay");
}

static int pair(Tunnel *t, unsigned side)
{
    EOS_P2P_AddNotifyPeerConnectionRequestOptions req = {EOS_P2P_ADDNOTIFYPEERCONNECTIONREQUEST_API_LATEST, local, &socket_id};
    EOS_P2P_AddNotifyPeerConnectionClosedOptions end = {EOS_P2P_ADDNOTIFYPEERCONNECTIONCLOSED_API_LATEST, local, &socket_id};
    EOS_NotificationId req_id = EOS_P2P_AddNotifyPeerConnectionRequest(p2p, &req, NULL, requested);
    EOS_NotificationId end_id = EOS_P2P_AddNotifyPeerConnectionClosed(p2p, &end, NULL, closed);
    EOS_P2P_AddNotifyPeerConnectionEstablishedOptions route = {EOS_P2P_ADDNOTIFYPEERCONNECTIONESTABLISHED_API_LATEST, local, &socket_id};
    EOS_NotificationId route_id = EOS_P2P_AddNotifyPeerConnectionEstablished(p2p,&route,NULL,route_changed);
    if (!req_id || !end_id) {
        fputs("EOS listener unavailable\n", stderr);
        failed = 1;
    }
    if (!failed) accept_friend();
    EOS_P2P_ReceivePacketOptions receive = { .ApiVersion = EOS_P2P_RECEIVEPACKET_API_LATEST,
        .LocalUserId = local, .MaxDataSizeBytes = EOS_P2P_MAX_PACKET_SIZE };
    uint8_t hello[] = {'S','R','2',2,(uint8_t)side};
    unsigned sent = 0, received = 0, dropped = 0;
    ULONGLONG next_hello = 0, next_status = 0, last_peer = 0;
    ULONGLONG retry_at = GetTickCount64() + 45000;
    EOS_P2P_CloseConnectionOptions close = {EOS_P2P_CLOSECONNECTION_API_LATEST, local, peer, &socket_id};
    int connected = 0;
    int fine_timer = 0;
    Assembly assembly = {0};
    HANDLE readable=t->read_event(t->session);
    uint32_t sequence=0;
    while (!stopping && !failed) {
        unsigned sent_before=sent;
        int incoming=0;
        tick();
        ULONGLONG now = GetTickCount64();
        /* Reset before draining packets so a rapid reconnect emits a fresh ready event. */
        if (connected && (peer_closed || now - last_peer > 12000)) {
            if (!peer_closed) puts("Lost peer heartbeat. Waiting for reconnection.");
            if (fine_timer) timeEndPeriod(1);
            fine_timer = 0;
            connected = 0;
            next_hello = now;
            retry_at = now + 45000;
            assembly.pending=0;
        }
        peer_closed = 0;
        if (!connected && now >= retry_at) {
            puts("Refreshing peer connection.");
            EOS_P2P_CloseConnection(p2p, &close);
            accept_friend();
            retry_at = now + 45000;
            next_hello = now + 1000;
        }
        if (now >= next_hello) {
            EOS_EResult r = transmit(hello, sizeof hello, 1, 0);
            if (r != EOS_Success && !retryable(r)) { check("Send heartbeat", r); break; }
            next_hello = now + (connected ? 2000 : 1000);
        }
        for (int i = 0; i < 128; ++i) {
            uint8_t packet[EOS_P2P_MAX_PACKET_SIZE], channel;
            uint32_t length;
            EOS_ProductUserId sender;
            EOS_P2P_SocketId socket_out;
            EOS_EResult r = EOS_P2P_ReceivePacket(p2p, &receive, &sender, &socket_out, &channel, packet, &length);
            if (r == EOS_NotFound || retryable(r)) break;
            if (!check("Receive packet", r)) break;
            ++incoming;
            if (sender != peer || channel > 1 || strcmp(socket_out.SocketName, socket_id.SocketName)) continue;
            const uint8_t *ip=packet;
            if (channel==1) {
                if (!connected) continue;
                length=(uint32_t)assemble(&assembly,packet,length);
                if (!length) continue;
                ip=assembly.bytes;
            }
            if (!channel && length == sizeof hello && !memcmp(packet, hello, 3)) {
                if (packet[3]!=hello[3]) {
                    fputs("Peer version mismatch\n",stderr);
                    failed=1;
                    break;
                }
                if (packet[4] != 3 - side) {
                    fputs("Choose host on one PC and join on the other.\n", stderr);
                    failed = 1;
                    break;
                }
                last_peer = now;
                if (!connected) {
                    puts("Peer connected. Open LAN co-op on both PCs.");
                    /* Limit finer scheduling to active gameplay. */
                    fine_timer = timeBeginPeriod(1) == TIMERR_NOERROR;
                    next_hello = now;
                }
                connected = 1;
            } else if (connected && bridge_packet(ip, length, 3-side, side)) {
                last_peer=now;
                BYTE *target = t->allocate(t->session, length);
                if (target) { memcpy(target, ip, length); t->send(t->session, target); ++received; }
                else ++dropped;
            }
        }
        for (int i = 0; i < 128; ++i) {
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
                if (send_ip(packet, length, ++sequence) == EOS_Success) ++sent;
                else ++dropped;
            }
            t->release(t->session, packet);
        }
        if (now >= next_status) {
            printf("%s | LAN packets sent %u, received %u, dropped %u\n",
                connected ? "Connected" : "Waiting for friend", sent, received, dropped);
            next_status = now + 10000;
        }
        /* Tick EOS immediately after enqueueing a LAN burst, before waiting for more input. */
        if (incoming<128 && sent==sent_before) WaitForSingleObject(readable,connected?1:10);
    }
    if (fine_timer) timeEndPeriod(1);
    if (req_id) EOS_P2P_RemoveNotifyPeerConnectionRequest(p2p, req_id);
    if (route_id) EOS_P2P_RemoveNotifyPeerConnectionEstablished(p2p,route_id);
    if (end_id) EOS_P2P_RemoveNotifyPeerConnectionClosed(p2p, end_id);
    EOS_P2P_CloseConnection(p2p, &close);
    return !failed;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--gui")) {
        ui_input = GetStdHandle(STD_INPUT_HANDLE);
        setvbuf(stdout, NULL, _IONBF, 0);
        ++argv;
        --argc;
    }
    int id_only = argc == 2 && !strcmp(argv[1], "id");
    unsigned side = 0;
    if (argc == 3 && !strcmp(argv[1], "host")) side = 1;
    if (argc == 3 && !strcmp(argv[1], "join")) side = 2;
    if (!id_only && !side) { puts("Usage: sr2-eos id | host FRIEND_ID | join FRIEND_ID"); return 2; }
    SetConsoleCtrlHandler(on_break, TRUE);
    const char *keys[] = {"ProductId","SandboxId","DeploymentId","ClientId","ClientSecret"};
    char values[5][256];
    for (int i = 0; i < 5; ++i) {
        DWORD n = GetPrivateProfileStringA("EOS", keys[i], "", values[i], sizeof values[i], ".\\eos.ini");
        if (!n || n >= sizeof values[i]-1) {
            fprintf(stderr, "Missing or invalid %s in eos.ini in the current folder.\n", keys[i]); return 2;
        }
    }
    EOS_InitializeOptions init = { .ApiVersion = EOS_INITIALIZE_API_LATEST,
        .ProductName = "SR2 LAN Companion", .ProductVersion = "0.1" };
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
    EOS_Connect_CreateDeviceIdOptions device = {EOS_CONNECT_CREATEDEVICEID_API_LATEST, "Windows PC"};
    login_deadline = GetTickCount64() + 90000;
    EOS_Connect_CreateDeviceId(connect_api, &device, NULL, device_ready);
    while (!local && !failed && !stopping) { tick(); Sleep(10); }
    if (!local || failed || stopping) goto done;
    char id[EOS_PRODUCTUSERID_MAX_LENGTH+1];
    int32_t size = sizeof id;
    if (!check("Read player ID", EOS_ProductUserId_ToString(local, id, &size))) goto done;
    printf("Your player ID: %s\n", id);
    if (id_only) { status = 0; goto done; }
    peer = EOS_ProductUserId_FromString(argv[2]);
    if (!peer || !EOS_ProductUserId_IsValid(peer) || peer == local) {
        fputs("Enter your friend's EOS product user ID from their id command.\n", stderr); goto done;
    }
    EOS_Connect_AddNotifyAuthExpirationOptions auth = {EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST};
    refresh = EOS_Connect_AddNotifyAuthExpiration(connect_api, &auth, NULL, expiring);
    if (!refresh) { fputs("Failed to register for login refresh.\n", stderr); goto done; }
    if (!start_tunnel(&tunnel, side)) {
        fprintf(stderr, "Virtual adapter setup failed (Windows error %lu). Check wintun.dll and administrator rights.\n", GetLastError());
        goto done;
    }
    printf("SR2 EOS adapter: 10.203.72.%u/30. Ctrl+C to stop.\n", side);
    status = pair(&tunnel, side) ? 0 : 1;
done:
    stop_tunnel(&tunnel);
    if (refresh) EOS_Connect_RemoveNotifyAuthExpiration(connect_api, refresh);
    if (platform) EOS_Platform_Release(platform);
    EOS_Shutdown();
    return status;
}
