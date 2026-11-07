#pragma once
#include "ghost/network/roster.hpp"
#include "ghost/platform/steam_overlay.hpp"
#include <set>

namespace ghost::net
{
struct SteamApi
{
    virtual ~SteamApi()=default;
    virtual void create()=0;
    virtual void join(std::uint64_t)=0;
    virtual std::optional<std::uint64_t> poll_lobby()=0;
    virtual void cancel()=0;
    virtual void maintenance()=0;
    virtual std::uint64_t own_id()=0;
    virtual std::string data(std::uint64_t,const char*)=0;
    virtual void data(std::uint64_t,const char*,const std::string&)=0;
    virtual void open(std::uint64_t)=0;
    virtual void member_session(std::uint64_t,const std::string&)=0;
    virtual std::map<std::uint64_t,std::string> members(std::uint64_t)=0;
    virtual bool send(std::uint64_t,std::string_view)=0;
    virtual std::vector<std::pair<std::uint64_t,std::string>> receive()=0;
    virtual void close_peer(std::uint64_t)=0;
    virtual void leave(std::uint64_t)=0;
};
struct SteamIdentity { int kind{},size{}; std::array<unsigned char,128> data{}; };
struct SteamMessage
{
    void* data{}; int size{}; std::uint32_t connection{}; SteamIdentity peer;
    std::int64_t connection_data{},received{},number{};
    void* free_data{}; void* release{}; int channel{},flags{};
    std::int64_t user_data{}; std::uint16_t lane{},padding{};
};
static_assert(sizeof(SteamIdentity)==136 && sizeof(SteamMessage)==216 && offsetof(SteamMessage,channel)==192);
class SteamNetwork final:public SteamApi
{
    platform::SteamContext& sdk;
    std::filesystem::path runtime;
    void* match{}; void* user{}; void* net{};
    std::uint64_t pending{};
    bool creating{};
    std::map<std::uint64_t,bool> abandoned;
    struct Created { int result; std::uint64_t lobby; };
    struct Entered { std::uint64_t lobby; std::uint32_t permissions; bool locked; std::uint32_t response; };
    static_assert(sizeof(Created)==16 && sizeof(Entered)==24 && offsetof(Entered,response)==16);
    template<class Result,class... Args> Result call(const char* name,Args... args)
    {
        return sdk.access([&](HMODULE module)->Result
        {
            const auto address=GetProcAddress(module,name);
            if (!address) throw std::runtime_error(std::string("Steam export missing: ")+name);
            return reinterpret_cast<Result (*)(Args...)>(address)(args...);
        });
    }
    void* sdk_interface(const char* name) { return call<void*>(name); }
    void ensure()
    {
        if (match) return;
        sdk.initialize(runtime);
        auto* candidate_match=sdk_interface("SteamAPI_SteamMatchmaking_v009");
        auto* candidate_user=sdk_interface("SteamAPI_SteamUser_v023");
        auto* candidate_net=sdk_interface("SteamAPI_SteamNetworkingMessages_SteamAPI_v002");
        auto* utils=sdk_interface("SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
        if (!candidate_match || !candidate_user || !candidate_net || !utils) throw std::runtime_error("Steam networking interfaces unavailable");
        call<void>("SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess",utils);
        match=candidate_match; user=candidate_user; net=candidate_net;
    }
    SteamIdentity identity(std::uint64_t peer)
    { SteamIdentity result; call<void>("SteamAPI_SteamNetworkingIdentity_SetSteamID64",&result,peer); return result; }
    std::optional<std::uint64_t> result(std::uint64_t handle,bool host)
    {
        const auto event=sdk.take_result(handle);
        if (!event) return {};
        if (!event->valid) throw std::runtime_error("Steam lobby request failed");
        if (host)
        {
            if (event->event!=513 || event->bytes.size()!=sizeof(Created)) throw std::runtime_error("Steam lobby creation ABI mismatch");
            Created value{}; std::memcpy(&value,event->bytes.data(),sizeof(value));
            if (value.result!=1 || !value.lobby) throw std::runtime_error("Steam could not create a lobby");
            return value.lobby;
        }
        if (event->event!=504 || event->bytes.size()!=sizeof(Entered)) throw std::runtime_error("Steam lobby join ABI mismatch");
        Entered value{}; std::memcpy(&value,event->bytes.data(),sizeof(value));
        if (value.response!=1 || !value.lobby) throw std::runtime_error("Steam отклонил вход: лобби закрыто, заполнено или недоступно");
        return value.lobby;
    }
public:
    SteamNetwork(platform::SteamContext& overlay,std::filesystem::path path):sdk(overlay),runtime(std::move(path)){}
    void create() override
    {
        ensure(); cancel(); creating=true;
        if (abandoned.size()>=32) throw std::runtime_error("Дождитесь завершения предыдущих запросов Steam");
        pending=call<std::uint64_t>("SteamAPI_ISteamMatchmaking_CreateLobby",match,1,8);
        if (!pending) throw std::runtime_error("Steam rejected lobby creation");
    }
    void join(std::uint64_t lobby) override
    {
        ensure(); cancel(); creating=false;
        if (abandoned.size()>=32) throw std::runtime_error("Дождитесь завершения предыдущих запросов Steam");
        pending=call<std::uint64_t>("SteamAPI_ISteamMatchmaking_JoinLobby",match,lobby);
        if (!pending) throw std::runtime_error("Steam rejected lobby join");
    }
    std::optional<std::uint64_t> poll_lobby() override
    {
        if (!pending) return {};
        try
        {
            const auto value=result(pending,creating);
            if (value)
            {
                pending=0;
                if (creating && !call<bool>("SteamAPI_ISteamMatchmaking_SetLobbyJoinable",match,*value,false))
                { leave(*value); throw std::runtime_error("Steam could not close admission while setting lobby metadata"); }
            }
            return value;
        }
        catch (...) { pending=0; throw; }
    }
    void cancel() override { if (pending) { abandoned[pending]=creating; pending=0; } }
    void maintenance() override
    {
        for (auto it=abandoned.begin();it!=abandoned.end();)
        {
            try { const auto value=result(it->first,it->second); if (!value) {++it;continue;} leave(*value); }
            catch (const std::exception&) { }
            it=abandoned.erase(it);
        }
    }
    std::uint64_t own_id() override { ensure(); return call<std::uint64_t>("SteamAPI_ISteamUser_GetSteamID",user); }
    std::string data(std::uint64_t lobby,const char* key) override
    {
        return sdk.access([&](HMODULE module)
        {
            const auto function=reinterpret_cast<const char* (*)(void*,std::uint64_t,const char*)>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_GetLobbyData"));
            if (!function) throw std::runtime_error("Steam lobby metadata export missing");
            const auto* value=function(match,lobby,key); return value ? std::string(value) : std::string();
        });
    }
    void data(std::uint64_t lobby,const char* key,const std::string& value) override
    { if (!call<bool>("SteamAPI_ISteamMatchmaking_SetLobbyData",match,lobby,key,value.c_str())) throw std::runtime_error("Steam could not publish lobby metadata"); }
    void open(std::uint64_t lobby) override
    { if (!call<bool>("SteamAPI_ISteamMatchmaking_SetLobbyJoinable",match,lobby,true)) throw std::runtime_error("Steam could not open lobby"); }
    void member_session(std::uint64_t lobby,const std::string& session) override
    { call<void>("SteamAPI_ISteamMatchmaking_SetLobbyMemberData",match,lobby,static_cast<const char*>("ahg_session"),session.c_str()); }
    std::map<std::uint64_t,std::string> members(std::uint64_t lobby) override
    {
        const int count=call<int>("SteamAPI_ISteamMatchmaking_GetNumLobbyMembers",match,lobby);
        if (count<1 || count>8) throw std::runtime_error("Steam lobby membership unavailable");
        std::map<std::uint64_t,std::string> result;
        for (int i=0;i<count;++i)
        {
            const auto peer=call<std::uint64_t>("SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex",match,lobby,i);
            auto session=sdk.access([&](HMODULE module)
            {
                const auto fn=reinterpret_cast<const char* (*)(void*,std::uint64_t,std::uint64_t,const char*)>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_GetLobbyMemberData"));
                if (!fn) throw std::runtime_error("Steam member metadata export missing");
                const char* text=fn(match,lobby,peer,"ahg_session"); return text ? std::string(text) : std::string();
            });
            result[peer]=std::move(session);
        }
        if (result.size()!=static_cast<std::size_t>(count) || result.contains(0) || !result.contains(own_id())) throw std::runtime_error("Disconnected from Steam lobby");
        result.erase(own_id()); return result;
    }
    bool send(std::uint64_t peer,std::string_view payload) override
    {
        if (payload.size()>packet_limit) return false;
        auto who=identity(peer);
        call<bool>("SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser",net,&who);
        return call<int>("SteamAPI_ISteamNetworkingMessages_SendMessageToUser",net,&who,static_cast<const void*>(payload.data()),static_cast<std::uint32_t>(payload.size()),33,73)==1;
    }
    std::vector<std::pair<std::uint64_t,std::string>> receive() override
    {
        return sdk.access([&](HMODULE module)
        {
            const auto read=reinterpret_cast<int (*)(void*,int,SteamMessage**,int)>(GetProcAddress(module,"SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel"));
            const auto sender=reinterpret_cast<std::uint64_t (*)(const SteamIdentity*)>(GetProcAddress(module,"SteamAPI_SteamNetworkingIdentity_GetSteamID64"));
            const auto release=reinterpret_cast<void (*)(SteamMessage*)>(GetProcAddress(module,"SteamAPI_SteamNetworkingMessage_t_Release"));
            if (!read || !sender || !release) throw std::runtime_error("Steam receive exports missing");
            std::array<SteamMessage*,64> slots{};
            const int count=read(net,73,slots.data(),static_cast<int>(slots.size()));
            if (count<0 || count>static_cast<int>(slots.size())) throw std::runtime_error("Steam receive failed");
            struct Batch
            {
                std::array<SteamMessage*,64>& slots; int count; void (*release)(SteamMessage*);
                ~Batch() { for (int i=0;i<count;++i) if (slots[static_cast<std::size_t>(i)]) release(slots[static_cast<std::size_t>(i)]); }
            } batch{slots,count,release};
            std::vector<std::pair<std::uint64_t,std::string>> result;
            for (int i=0;i<count;++i)
            {
                const auto* message=slots[static_cast<std::size_t>(i)];
                if (message && message->data && message->size>0 && message->size<=static_cast<int>(packet_limit) && message->channel==73)
                {
                    const auto peer=sender(&message->peer);
                    if (peer) result.emplace_back(peer,std::string(static_cast<const char*>(message->data),static_cast<std::size_t>(message->size)));
                }
            }
            return result;
        });
    }
    void close_peer(std::uint64_t peer) override
    { auto who=identity(peer); call<bool>("SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser",net,&who); }
    void leave(std::uint64_t lobby) override { if (match && lobby) call<void>("SteamAPI_ISteamMatchmaking_LeaveLobby",match,lobby); }
};
} // namespace ghost::net
