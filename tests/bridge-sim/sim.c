/* Exercise the production callbacks and packet loop with deterministic time and no real network. */
#define main winmain
#include "../../native/tunnel/bridge.c"
#undef main
static int devices, logins, users, received_ip, sent_ip, pending, ip_return, accepts, closes, callbacks;
static uint64_t t0;
static uint8_t reply[HELLO_BYTES];
static Handshake other;
static EOS_ProductUserId me = (EOS_ProductUserId)1, them = (EOS_ProductUserId)2;
static BYTE tx[28] = {0x45, 0, 0, 28, 0, 0, 0, 0, 64, 17, 0, 0, 10, 203, 72, 1, 10, 203, 72, 2};
static BYTE rx[28];
static BYTE large[BRIDGE_MTU];
static Assembly assembled;
static unsigned expected_size;
static unsigned frame_count;
void EOS_Connect_Login(EOS_HConnect h, const EOS_Connect_LoginOptions *opt, void *ctx,
                       EOS_Connect_OnLoginCallback cb) {
    ++logins;
    assert(opt->Credentials->Type == EOS_ECT_DEVICEID_ACCESS_TOKEN);
}
void EOS_Connect_CreateDeviceId(EOS_HConnect h, const EOS_Connect_CreateDeviceIdOptions *opt, void *ctx,
                                EOS_Connect_OnCreateDeviceIdCallback cb) {
    ++devices;
}
void EOS_Connect_CreateUser(EOS_HConnect h, const EOS_Connect_CreateUserOptions *opt, void *ctx,
                            EOS_Connect_OnCreateUserCallback cb) {
    ++users;
}
EOS_Bool EOS_ProductUserId_IsValid(EOS_ProductUserId u) { return u == me || u == them; }
const char *EOS_EResult_ToString(EOS_EResult r) { return "simulated failure"; }
EOS_NotificationId
EOS_P2P_AddNotifyPeerConnectionRequest(EOS_HP2P h, const EOS_P2P_AddNotifyPeerConnectionRequestOptions *o,
                                       void *c, EOS_P2P_OnIncomingConnectionRequestCallback cb) {
    return ++callbacks;
}
EOS_NotificationId
EOS_P2P_AddNotifyPeerConnectionClosed(EOS_HP2P h, const EOS_P2P_AddNotifyPeerConnectionClosedOptions *o,
                                      void *c, EOS_P2P_OnRemoteConnectionClosedCallback cb) {
    return ++callbacks;
}
EOS_NotificationId
EOS_P2P_AddNotifyPeerConnectionEstablished(EOS_HP2P h,
                                           const EOS_P2P_AddNotifyPeerConnectionEstablishedOptions *o,
                                           void *c, EOS_P2P_OnPeerConnectionEstablishedCallback cb) {
    return ++callbacks;
}
void EOS_P2P_RemoveNotifyPeerConnectionRequest(EOS_HP2P h, EOS_NotificationId id) { --callbacks; }
void EOS_P2P_RemoveNotifyPeerConnectionClosed(EOS_HP2P h, EOS_NotificationId id) { --callbacks; }
void EOS_P2P_RemoveNotifyPeerConnectionEstablished(EOS_HP2P h, EOS_NotificationId id) { --callbacks; }
EOS_EResult EOS_P2P_AcceptConnection(EOS_HP2P h, const EOS_P2P_AcceptConnectionOptions *opt) {
    return ++accepts == 1 ? EOS_NoConnection : EOS_Success;
}
EOS_EResult EOS_P2P_CloseConnection(EOS_HP2P h, const EOS_P2P_CloseConnectionOptions *opt) {
    ++closes;
    return EOS_Success;
}
void EOS_Platform_Tick(EOS_HPlatform h) {
    if (!t0)
        return;
    if (now_ms - t0 >= 80000)
        stopping = 1;
}
static unsigned probes;
static uint8_t pong[5];
static int have_pong;
EOS_EResult EOS_P2P_SetRelayControl(EOS_HP2P h, const EOS_P2P_SetRelayControlOptions *o) {
    assert(o->RelayControl == EOS_RC_AllowRelays);
    return EOS_Success;
}
EOS_EResult EOS_P2P_SendPacket(EOS_HP2P h, const EOS_P2P_SendPacketOptions *o) {
    assert(o->RemoteUserId == them && o->LocalUserId == me && !o->bAllowDelayedDelivery);
    assert(o->Reliability == EOS_PR_UnreliableUnordered);
    if (o->Channel == 2) {
        assert(o->DataLengthBytes == 5);
        memcpy(pong, o->Data, sizeof pong);
        assert(!pong[0]);
        pong[0] = have_pong = 1;
        ++probes;
        return EOS_Success;
    }
    if (expected_size) {
        ++frame_count;
        assert(o->DataLengthBytes <= EOS_P2P_MAX_PACKET_SIZE);
        if (expected_size <= EOS_P2P_MAX_PACKET_SIZE) {
            assert(o->Channel == 0 && o->Reliability == EOS_PR_UnreliableUnordered);
            assert(o->DataLengthBytes == expected_size && !memcmp(o->Data, large, expected_size));
        } else {
            assert(o->Channel == 1);
            size_t n = assemble(&assembled, o->Data, o->DataLengthBytes, now_ms);
            if (frame_count == 1)
                assert(n == 0 && !assembled.bytes);
            else
                assert(n == expected_size && !memcmp(assembled.bytes, large, n));
        }
        return EOS_Success;
    }
    if (o->DataLengthBytes == 28) {
        ++sent_ip;
        ip_return = 1;
        return EOS_Success;
    }
    assert(o->DataLengthBytes == HELLO_BYTES);
    if (now_ms - t0 < 47000 || (now_ms - t0 >= 53000 && now_ms - t0 < 69000))
        return EOS_NoConnection;
    read_hello(&other, 2, o->Data, o->DataLengthBytes, now_ms);
    make_hello(&other, 2, reply);
    pending = 1;
    return EOS_Success;
}
EOS_EResult EOS_P2P_ReceivePacket(EOS_HP2P h, const EOS_P2P_ReceivePacketOptions *o,
                                  EOS_ProductUserId *sender, EOS_P2P_SocketId *sid, uint8_t *chan, void *buf,
                                  uint32_t *len) {
    *sender = them;
    *sid = socket_id;
    if (have_pong) {
        have_pong = 0;
        *chan = 2;
        *len = sizeof pong;
        now_ms += 37;
        memcpy(buf, pong, sizeof pong);
        return EOS_Success;
    }
    *chan = 0;
    if (pending) {
        pending = 0;
        memcpy(buf, reply, HELLO_BYTES);
        *len = HELLO_BYTES;
        return EOS_Success;
    }
    if (ip_return) {
        ip_return = 0;
        memcpy(buf, tx, 28);
        ((BYTE *)buf)[15] = 2;
        ((BYTE *)buf)[19] = 1;
        *len = 28;
        return EOS_Success;
    }
    return EOS_NotFound;
}
static HANDLE get_event(HANDLE h) { return (HANDLE)3; }
static BYTE *receive_packet(HANDLE h, DWORD *size) {
    if (up_count > sent_ip && up_count > down_count) {
        *size = 28;
        return tx;
    }
    return NULL;
}
static void release_packet(HANDLE h, BYTE *p) { assert(p == tx); }
static BYTE *allocate_packet(HANDLE h, DWORD len) {
    assert(len == 28);
    return rx;
}
static void send_packet(HANDLE h, BYTE *p) {
    assert(p == rx && p[15] == 2 && p[19] == 1);
    ++received_ip;
}
int main(void) {
    login_deadline = 90000;
    need_device = 1;
    create_device();
    device_ready(&(EOS_Connect_CreateDeviceIdCallbackInfo){.ResultCode = EOS_NoConnection});
    now_ms = 1999;
    tick();
    assert(devices == 1);
    ++now_ms;
    tick();
    assert(devices == 2);
    device_ready(&(EOS_Connect_CreateDeviceIdCallbackInfo){.ResultCode = EOS_DuplicateNotAllowed});
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_OperationWillRetry});
    now_ms += 5000;
    tick();
    assert(logins == 1 && !failed && !need_device);
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_InvalidUser,
                                               .ContinuanceToken = (EOS_ContinuanceToken)4});
    created_user(&(EOS_Connect_CreateUserCallbackInfo){.ResultCode = EOS_TimedOut});
    now_ms += 5000;
    tick();
    assert(logins == 2 && users == 1);
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_Success, .LocalUserId = me});
    assert(local == me && !failed && !login_deadline);
    expiring(&(EOS_Connect_AuthExpirationCallbackInfo){.LocalUserId = me});
    expiring(&(EOS_Connect_AuthExpirationCallbackInfo){.LocalUserId = me});
    assert(logins == 3);
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_ServiceFailure});
    now_ms += 2100;
    tick();
    assert(logins == 4);
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_Success, .LocalUserId = me});
    peer = them;
    for (unsigned i = 0; i < BRIDGE_MTU; i++)
        large[i] = (uint8_t)(i * 13);
    for (expected_size = EOS_P2P_MAX_PACKET_SIZE; expected_size <= BRIDGE_MTU; ++expected_size) {
        frame_count = 0;
        assert(send_ip(large, expected_size, expected_size) == EOS_Success);
        assert(frame_count == (expected_size == EOS_P2P_MAX_PACKET_SIZE ? 1 : 2));
    }
    expected_size = 0;
    t0 = now_ms;
    Tunnel t = {.read_event = get_event,
                .receive = receive_packet,
                .release = release_packet,
                .allocate = allocate_packet,
                .send = send_packet};
    Latency sample = {.sent=100,.next=2100,.serial=7,.pending=1};
    uint8_t echo[5] = {1,6};
    latency_message(&sample,echo,5,129);
    assert(sample.pending);
    memcpy(echo+1,&sample.serial,4);
    latency_message(&sample,echo,4,130);
    assert(sample.pending);
    latency_message(&sample,echo,5,2100);
    assert(sample.pending);
    sample.next=2200;
    latency_message(&sample,echo,5,137);
    assert(!sample.pending);
    assert(configure_relay());
    assert(pair(&t, 1));
    assert(probes >= 2);
    assert(sent_ip == 2 && received_ip == 2 && up_count == 2 && down_count == 2 && closes == 2 &&
           callbacks == 0 && accepts >= 3);
    stopping = 0;
    t0 = 0;
    assert(p2p_retryable(EOS_InvalidAuth));
    assert(p2p_retryable(EOS_InvalidAuth));
    assert(logins == 5);
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_Success, .LocalUserId = me});
    assert(!p2p_retryable(EOS_InvalidAuth));
    login();
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_Success, .LocalUserId = them});
    assert(failed && local == me);
    failed = 0;
    now_ms = login_deadline;
    tick();
    assert(failed);
    failed = 0;
    login_deadline = 0;
    login();
    logged_in(&(EOS_Connect_LoginCallbackInfo){.ResultCode = EOS_Success, .LocalUserId = NULL});
    assert(failed && local == me);
    puts("Simulated login, refresh, stalled connection, loss, rejoin, LAN round trips and teardown passed");
}
