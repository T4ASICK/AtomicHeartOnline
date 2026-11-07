#include "ghost/network/steam.hpp"
#include <deque>
using ghost::net::SteamIdentity;
using ghost::net::SteamMessage;
#define EXPORT extern "C" __declspec(dllexport)
static std::map<std::string,std::string> metadata;
static std::string session,last_packet;
static std::deque<SteamMessage*> messages;
static std::uint64_t handle{},target{},left{};
static bool created{},joinable{};
static unsigned released{};
EXPORT void* SteamAPI_SteamMatchmaking_v009() { return reinterpret_cast<void*>(1); }
EXPORT void* SteamAPI_SteamUser_v023() { return reinterpret_cast<void*>(2); }
EXPORT void* SteamAPI_SteamNetworkingMessages_SteamAPI_v002() { return reinterpret_cast<void*>(3); }
EXPORT void* SteamAPI_SteamNetworkingUtils_SteamAPI_v004() { return reinterpret_cast<void*>(4); }
EXPORT void SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess(void*) {}
EXPORT std::uint64_t SteamAPI_ISteamUser_GetSteamID(void*) { return 1; }
EXPORT std::uint64_t SteamAPI_ISteamMatchmaking_CreateLobby(void*,int type,int capacity)
{ if (type!=1 || capacity!=8) return 0; target=100; created=true; return ++handle; }
EXPORT std::uint64_t SteamAPI_ISteamMatchmaking_JoinLobby(void*,std::uint64_t lobby)
{ target=lobby; created=false; return ++handle; }
EXPORT bool SteamAPI_ISteamMatchmaking_SetLobbyJoinable(void*,std::uint64_t,bool value) { joinable=value; return true; }
EXPORT bool SteamAPI_ISteamMatchmaking_SetLobbyData(void*,std::uint64_t,const char* key,const char* value) { metadata[key]=value; return true; }
EXPORT const char* SteamAPI_ISteamMatchmaking_GetLobbyData(void*,std::uint64_t,const char* key) { return metadata[key].c_str(); }
EXPORT void SteamAPI_ISteamMatchmaking_SetLobbyMemberData(void*,std::uint64_t,const char*,const char* value) { session=value; }
EXPORT int SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(void*,std::uint64_t) { return 2; }
EXPORT std::uint64_t SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(void*,std::uint64_t,int index) { return static_cast<std::uint64_t>(index+1); }
EXPORT const char* SteamAPI_ISteamMatchmaking_GetLobbyMemberData(void*,std::uint64_t,std::uint64_t peer,const char*) { return peer==1 ? session.c_str() : "remote-bridge"; }
EXPORT void SteamAPI_SteamNetworkingIdentity_SetSteamID64(SteamIdentity* identity,std::uint64_t peer)
{ identity->kind=16; identity->size=8; std::memcpy(identity->data.data(),&peer,sizeof(peer)); }
EXPORT std::uint64_t SteamAPI_SteamNetworkingIdentity_GetSteamID64(const SteamIdentity* identity)
{ std::uint64_t peer{}; std::memcpy(&peer,identity->data.data(),sizeof(peer)); return identity->kind==16 ? peer : 0; }
EXPORT bool SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser(void*,const SteamIdentity*) { return true; }
EXPORT int SteamAPI_ISteamNetworkingMessages_SendMessageToUser(void*,const SteamIdentity* who,const void* data,std::uint32_t size,int flags,int channel)
{ if (SteamAPI_SteamNetworkingIdentity_GetSteamID64(who)!=2 || flags!=33 || channel!=73) return 0; last_packet.assign(static_cast<const char*>(data),size); return 1; }
EXPORT int SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel(void*,int channel,SteamMessage** slots,int maximum)
{
    if (channel!=73) return -1; int count{};
    while (!messages.empty() && count<maximum) { slots[count++]=messages.front(); messages.pop_front(); }
    return count;
}
EXPORT void SteamAPI_SteamNetworkingMessage_t_Release(SteamMessage* message)
{ delete[] static_cast<char*>(message->data); delete message; ++released; }
EXPORT bool SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser(void*,const SteamIdentity*) { return true; }
EXPORT void SteamAPI_ISteamMatchmaking_LeaveLobby(void*,std::uint64_t lobby) { left=lobby; }
EXPORT int fixture_result(std::uint64_t request,int* event,void* data,int maximum)
{
    if (request!=handle) return 0;
    const int size=created ? 16 : 24; if (maximum<size) return 0;
    std::memset(data,0,static_cast<std::size_t>(size)); auto* bytes=static_cast<unsigned char*>(data);
    const int success=1;
    if (created) { *event=513; std::memcpy(bytes,&success,4); std::memcpy(bytes+8,&target,8); }
    else { *event=504; std::memcpy(bytes,&target,8); std::memcpy(bytes+16,&success,4); }
    return size;
}
EXPORT void fixture_inject(int size,int channel)
{
    auto* message=new SteamMessage; message->size=size; message->channel=channel;
    message->data=new char[static_cast<std::size_t>(size)]{}; SteamAPI_SteamNetworkingIdentity_SetSteamID64(&message->peer,2);
    messages.push_back(message);
}
EXPORT unsigned fixture_released() { return released; }
EXPORT std::uint64_t fixture_left() { return left; }
EXPORT bool fixture_joinable() { return joinable; }
EXPORT const char* fixture_sent() { return last_packet.c_str(); }
