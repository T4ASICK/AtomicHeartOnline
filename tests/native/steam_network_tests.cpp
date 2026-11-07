#include "ghost/network/steam.hpp"
#include <iostream>
static void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
class Context:public ghost::platform::SteamContext
{
    HMODULE module{}; std::mutex mutex;
    std::mutex& access_mutex() override { return mutex; }
    HMODULE sdk_module() override { return module; }
public:
    Context() { module=LoadLibraryW(L"steam_network_fixture.dll"); if (!module) throw std::runtime_error("fixture missing"); }
    ~Context() { FreeLibrary(module); }
    void initialize(const std::filesystem::path&) override {}
    template<class T> T function(const char* name) { return reinterpret_cast<T>(GetProcAddress(module,name)); }
    std::optional<ghost::platform::SteamCallResult> take_result(std::uint64_t handle) override
    {
        ghost::platform::SteamCallResult result; result.bytes.resize(24);
        const auto size=function<int (*)(std::uint64_t,int*,void*,int)>("fixture_result")(handle,&result.event,result.bytes.data(),24);
        if (!size) return {}; result.bytes.resize(static_cast<std::size_t>(size)); result.valid=true; return result;
    }
};
int main()
{
    try
    {
        Context context; ghost::net::SteamNetwork api(context,L"ignored");
        api.create(); check(api.poll_lobby()==100,"Create callback ABI");
        check(!context.function<bool (*)()>("fixture_joinable")(),"Admission remains closed before metadata");
        api.data(100,"ahg_key","room"); check(api.data(100,"ahg_key")=="room","Lobby metadata ABI");
        api.member_session(100,"bridge"); api.open(100);
        check(api.own_id()==1 && api.members(100).at(2)=="remote-bridge","Membership ABI");
        check(api.send(2,"payload") && std::string(context.function<const char* (*)()>("fixture_sent")())=="payload","Steam snapshot flags/channel/identity");
        const auto inject=context.function<void (*)(int,int)>("fixture_inject");
        inject(7,73); inject(33000,73); inject(8,74);
        const auto received=api.receive();
        check(received.size()==1 && received[0].first==2 && received[0].second.size()==7,"Message filtering and identity ABI");
        check(context.function<unsigned (*)()>("fixture_released")()==3,"Every valid, oversized and foreign-channel message released");
        api.join(200); api.cancel(); api.maintenance();
        check(context.function<std::uint64_t (*)()>("fixture_left")()==200,"Cancelled join cleans up a late success");
        ghost::platform::SteamCallQueue queue;
        struct Complete { std::uint64_t handle; int event; std::uint32_t size; } complete{7,513,16};
        unsigned fetched{};
        const auto fetch=[&](std::uint64_t handle,void* data,int size,int event,bool* failed)
        { ++fetched; check(handle==7 && size==16 && event==513,"Manual callback routing"); std::memset(data,0,16); *failed=false; return true; };
        queue.complete(&complete,sizeof(complete),fetch);
        check(queue.take(7)->valid && !queue.take(7),"Call result survives invitation dispatch and is consumed once");
        complete.size=5000; queue.complete(&complete,sizeof(complete),fetch);
        queue.complete(nullptr,0,fetch); check(fetched==1,"Malformed callback bounded before allocation");
        std::cout<<"Native Steam flat API, async callbacks, cancellation and receive ownership tests passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
