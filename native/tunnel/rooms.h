/* Lobby discovery only. Keep all game traffic in the existing P2P loop.
 * The caller derives distinct lobby and socket identifiers from the invite.
 * Never publish the invite or the private socket name as lobby attributes. */
#include "eos_lobby.h"
static EOS_HLobby lobby;
static EOS_HLobbySearch search;
static EOS_HLobbyDetails result_details;
static const char *room_id;
static EOS_EResult operation;
static int member, owner, ending;

static void EOS_CALL room_created(const EOS_Lobby_CreateLobbyCallbackInfo *info)
{
    operation = info->ResultCode;
    if (operation == EOS_Success) member = owner = 1;
}
static void EOS_CALL room_found(const EOS_LobbySearch_FindCallbackInfo *info)
{
    operation = info->ResultCode;
}
static void EOS_CALL room_joined(const EOS_Lobby_JoinLobbyCallbackInfo *info)
{
    operation = info->ResultCode;
    if (operation == EOS_Success) member = 1;
}
static void EOS_CALL room_destroyed(const EOS_Lobby_DestroyLobbyCallbackInfo *info)
{
    ending = info->ResultCode == EOS_OperationWillRetry;
}
static void EOS_CALL room_left(const EOS_Lobby_LeaveLobbyCallbackInfo *info)
{
    ending = info->ResultCode == EOS_OperationWillRetry;
}

static int wait_operation(const char *step)
{
    ULONGLONG deadline = GetTickCount64() + 30000;
    while (!failed && !stopping && operation == EOS_OperationWillRetry && GetTickCount64() < deadline) {
        tick();
        Sleep(10);
    }
    if (stopping || failed) return 0;
    return check(step, operation == EOS_OperationWillRetry ? EOS_TimedOut : operation);
}

static void end_room(void)
{
    if (member) {
        ending = 1;
        if (owner) {
            EOS_Lobby_DestroyLobbyOptions opts = {EOS_LOBBY_DESTROYLOBBY_API_LATEST, local, room_id};
            EOS_Lobby_DestroyLobby(lobby, &opts, NULL, room_destroyed);
        } else {
            EOS_Lobby_LeaveLobbyOptions opts = {EOS_LOBBY_LEAVELOBBY_API_LATEST, local, room_id};
            EOS_Lobby_LeaveLobby(lobby, &opts, NULL, room_left);
        }
        ULONGLONG deadline = GetTickCount64() + 1500;
        while (ending && GetTickCount64() < deadline) { EOS_Platform_Tick(platform); Sleep(10); }
    }
    if (result_details) EOS_LobbyDetails_Release(result_details);
    if (search) EOS_LobbySearch_Release(search);
}

static int find_room(void)
{
    EOS_Lobby_CreateLobbySearchOptions create = {EOS_LOBBY_CREATELOBBYSEARCH_API_LATEST, 1};
    if (!check("Room search", EOS_Lobby_CreateLobbySearch(lobby, &create, &search))) return 0;
    EOS_LobbySearch_SetLobbyIdOptions set = {EOS_LOBBYSEARCH_SETLOBBYID_API_LATEST, room_id};
    if (!check("Room search", EOS_LobbySearch_SetLobbyId(search, &set))) return 0;
    EOS_LobbySearch_FindOptions find = {EOS_LOBBYSEARCH_FIND_API_LATEST, local};
    EOS_LobbySearch_CopySearchResultByIndexOptions copy = {EOS_LOBBYSEARCH_COPYSEARCHRESULTBYINDEX_API_LATEST, 0};
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        operation = EOS_OperationWillRetry;
        EOS_LobbySearch_Find(search, &find, NULL, room_found);
        if (!wait_operation("Room search")) return 0;
        if (EOS_LobbySearch_CopySearchResultByIndex(search, &copy, &result_details) == EOS_Success) break;
        ULONGLONG until = GetTickCount64()+1400;
        while (!failed && !stopping && GetTickCount64() < until) { tick(); Sleep(10); }
        if (stopping || failed) return 0;
    }
    if (!result_details) { fputs("Room missing\n", stderr); return 0; }
    EOS_Lobby_JoinLobbyOptions join = {.ApiVersion=EOS_LOBBY_JOINLOBBY_API_LATEST,
        .LocalUserId=local, .LobbyDetailsHandle=result_details};
    operation = EOS_OperationWillRetry;
    EOS_Lobby_JoinLobby(lobby, &join, NULL, room_joined);
    return wait_operation("Room join");
}

static int enter_room(unsigned side, const char *id)
{
    room_id = id;
    lobby = EOS_Platform_GetLobbyInterface(platform);
    if (!lobby) { fputs("Room unavailable\n", stderr); return 0; }
    if (side == 1) {
        EOS_Lobby_CreateLobbyOptions create = {.ApiVersion=EOS_LOBBY_CREATELOBBY_API_LATEST,
            .LocalUserId=local, .PermissionLevel=EOS_LPL_PUBLICADVERTISED, .LobbyId=id,
            .MaxLobbyMembers=2, .BucketId="UltorRelayV1", .bDisableHostMigration=EOS_TRUE};
        operation = EOS_OperationWillRetry;
        EOS_Lobby_CreateLobby(lobby, &create, NULL, room_created);
        if (!wait_operation("Room create")) return 0;
        puts("Room ready");
    } else if (!find_room()) return 0;

    EOS_Lobby_CopyLobbyDetailsHandleOptions copy = {EOS_LOBBY_COPYLOBBYDETAILSHANDLE_API_LATEST, id, local};
    EOS_LobbyDetails_GetMemberCountOptions count = {EOS_LOBBYDETAILS_GETMEMBERCOUNT_API_LATEST};
    EOS_LobbyDetails_GetLobbyOwnerOptions host = {EOS_LOBBYDETAILS_GETLOBBYOWNER_API_LATEST};
    ULONGLONG until = GetTickCount64() + (owner ? 600000 : 30000);
    ULONGLONG inspect = 0, health = 0;
    while (!stopping && !failed && GetTickCount64() < until) {
        tick();
        ULONGLONG now = GetTickCount64();
        if (now >= health) { puts("Room waiting"); health = now + 5000; }
        if (now < inspect) { Sleep(20); continue; }
        inspect = now + 500;
        EOS_HLobbyDetails details = NULL;
        if (EOS_Lobby_CopyLobbyDetailsHandle(lobby, &copy, &details) != EOS_Success) continue;
        EOS_ProductUserId creator = EOS_LobbyDetails_GetLobbyOwner(details, &host);
        if (EOS_LobbyDetails_GetMemberCount(details, &count) == 2) {
            EOS_LobbyDetails_GetMemberByIndexOptions index = {EOS_LOBBYDETAILS_GETMEMBERBYINDEX_API_LATEST, 0};
            EOS_ProductUserId a = EOS_LobbyDetails_GetMemberByIndex(details, &index);
            index.MemberIndex = 1;
            EOS_ProductUserId b = EOS_LobbyDetails_GetMemberByIndex(details, &index);
            EOS_ProductUserId other = a == local ? b : b == local ? a : NULL;
            if (other && other != local && EOS_ProductUserId_IsValid(other) &&
                creator == (owner ? local : other)) peer = other;
        }
        EOS_LobbyDetails_Release(details);
        if (peer) return 1;
    }
    if (!stopping) fputs("Room expired\n", stderr);
    return 0;
}

/* While reconnecting, stop waiting for a departed lobby member. Never
 * interrupt healthy P2P traffic just because lobby metadata is stale. */
static int departed(ULONGLONG now, int connected)
{
    static ULONGLONG inspect, missing;
    if (!member || connected) { missing = 0; return 0; }
    if (now < inspect) return 0;
    inspect = now + 2000;
    EOS_Lobby_CopyLobbyDetailsHandleOptions copy = {EOS_LOBBY_COPYLOBBYDETAILSHANDLE_API_LATEST, room_id, local};
    EOS_HLobbyDetails details = NULL;
    EOS_EResult result = EOS_Lobby_CopyLobbyDetailsHandle(lobby, &copy, &details);
    if (result == EOS_Success) {
        int found = 0;
        for (unsigned i = 0; i < 2; ++i) {
            EOS_LobbyDetails_GetMemberByIndexOptions idx = {EOS_LOBBYDETAILS_GETMEMBERBYINDEX_API_LATEST, i};
            if (EOS_LobbyDetails_GetMemberByIndex(details, &idx) == peer) found = 1;
        }
        EOS_LobbyDetails_Release(details);
        if (found) { missing = 0; return 0; }
    } else if (result != EOS_NotFound) {
        missing = 0;
        return 0;
    }
    if (!missing) missing = now;
    return now - missing >= 16000;
}
