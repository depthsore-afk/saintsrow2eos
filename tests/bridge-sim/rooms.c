/* Run the production room state machine with a deterministic lobby service. */
#include "wintun.h"
#include "eos_sdk.h"
#include <stdio.h>
#include <string.h>
static EOS_HPlatform platform;
static EOS_ProductUserId local, peer;
static int failed, stopping;
static void tick(void) {}
static int check(const char *step, EOS_EResult result) { return result == EOS_Success; }
#include "../../native/tunnel/rooms.h"

static const char *id = "0123456789abcdef0123456789abcdef";
static EOS_ProductUserId other = (EOS_ProductUserId)2;
static int misses, invalid_owner, absent, destroyed, left, handles, skip_callback;
EOS_Bool EOS_ProductUserId_IsValid(EOS_ProductUserId u) { return u == local || u == other; }
void EOS_Platform_Tick(EOS_HPlatform h) {}
EOS_HLobby EOS_Platform_GetLobbyInterface(EOS_HPlatform h) { return (EOS_HLobby)1; }
void EOS_Lobby_CreateLobby(EOS_HLobby h, const EOS_Lobby_CreateLobbyOptions *o, void *ctx, EOS_Lobby_OnCreateLobbyCallback cb) {
    assert(o->LocalUserId == local && o->MaxLobbyMembers == 2 && o->bDisableHostMigration);
    assert(!strcmp(o->LobbyId, id) && !o->bEnableJoinById);
    if (!skip_callback) cb(&(EOS_Lobby_CreateLobbyCallbackInfo){.ResultCode=EOS_Success,.LobbyId=id});
}
void EOS_Lobby_DestroyLobby(EOS_HLobby h, const EOS_Lobby_DestroyLobbyOptions *o, void *ctx, EOS_Lobby_OnDestroyLobbyCallback cb) {
    ++destroyed;
    cb(&(EOS_Lobby_DestroyLobbyCallbackInfo){.ResultCode=EOS_Success});
}
void EOS_Lobby_LeaveLobby(EOS_HLobby h, const EOS_Lobby_LeaveLobbyOptions *o, void *ctx, EOS_Lobby_OnLeaveLobbyCallback cb) {
    ++left;
    cb(&(EOS_Lobby_LeaveLobbyCallbackInfo){.ResultCode=EOS_Success});
}
EOS_EResult EOS_Lobby_CreateLobbySearch(EOS_HLobby h, const EOS_Lobby_CreateLobbySearchOptions *o, EOS_HLobbySearch *out) {
    *out=(EOS_HLobbySearch)1;
    ++handles;
    return EOS_Success;
}
EOS_EResult EOS_LobbySearch_SetLobbyId(EOS_HLobbySearch h,const EOS_LobbySearch_SetLobbyIdOptions *o) {
    assert(!strcmp(o->LobbyId,id));
    return EOS_Success;
}
void EOS_LobbySearch_Find(EOS_HLobbySearch h, const EOS_LobbySearch_FindOptions *o, void *ctx, EOS_LobbySearch_OnFindCallback cb) {
    cb(&(EOS_LobbySearch_FindCallbackInfo){.ResultCode=EOS_Success});
}
EOS_EResult EOS_LobbySearch_CopySearchResultByIndex(EOS_HLobbySearch h, const EOS_LobbySearch_CopySearchResultByIndexOptions *o, EOS_HLobbyDetails *out) {
    if (misses>0) { --misses; return EOS_NotFound; }
    *out=(EOS_HLobbyDetails)1;
    ++handles;
    return EOS_Success;
}
void EOS_Lobby_JoinLobby(EOS_HLobby h, const EOS_Lobby_JoinLobbyOptions *o, void *ctx, EOS_Lobby_OnJoinLobbyCallback cb) {
    assert(o->LobbyDetailsHandle == result_details && o->LocalUserId == local);
    cb(&(EOS_Lobby_JoinLobbyCallbackInfo){.ResultCode=EOS_Success,.LobbyId=id});
}
EOS_EResult EOS_Lobby_CopyLobbyDetailsHandle(EOS_HLobby h, const EOS_Lobby_CopyLobbyDetailsHandleOptions *o, EOS_HLobbyDetails *out) {
    assert(o->LocalUserId==local && !strcmp(o->LobbyId,id));
    *out=(EOS_HLobbyDetails)2;
    ++handles;
    return EOS_Success;
}
EOS_ProductUserId EOS_LobbyDetails_GetLobbyOwner(EOS_HLobbyDetails h, const EOS_LobbyDetails_GetLobbyOwnerOptions *o) {
    return owner || invalid_owner ? local : other;
}
uint32_t EOS_LobbyDetails_GetMemberCount(EOS_HLobbyDetails h, const EOS_LobbyDetails_GetMemberCountOptions *o) {
    return absent ? 1 : 2;
}
EOS_ProductUserId EOS_LobbyDetails_GetMemberByIndex(EOS_HLobbyDetails h, const EOS_LobbyDetails_GetMemberByIndexOptions *o) {
    return o->MemberIndex == 0 ? local : absent ? NULL : other;
}
void EOS_LobbyDetails_Release(EOS_HLobbyDetails h) { --handles; }
void EOS_LobbySearch_Release(EOS_HLobbySearch h) { --handles; }
static void reset(void) {
    end_room();
    assert(!handles);
    search=NULL; result_details=NULL; peer=NULL;
    member=owner=invalid_owner=absent=misses=0;
}
int main(void) {
    local=(EOS_ProductUserId)1;
    assert(enter_room(1,id) && peer==other);
    absent=1;
    assert(!departed(1000,0) && !departed(19000,1));
    assert(!departed(20000,0) && departed(38000,0));
    reset();
    assert(destroyed==1);
    misses=2;
    assert(enter_room(2,id) && peer==other && !misses);
    reset();
    assert(left==1);
    misses=3;
    assert(!enter_room(2,id) && !peer);
    reset();
    assert(left==1);
    invalid_owner=1;
    assert(!enter_room(2,id) && !peer);
    reset();
    assert(left==2);
    skip_callback=1;
    assert(!enter_room(1,id) && !peer);
    reset();
    puts("Room creation, delayed discovery, membership, missing room, timeout and teardown passed");
}
