#pragma once
#include "ghost/network/session.hpp"
#include <atomic>
#include <thread>
#include <chrono>

namespace ghost::platform
{
// No child executable/interpreter. All I/O belongs to this bounded native worker;
// Unreal objects remain exclusively on the existing game-thread tick.
class NativeMenuService
{
    SteamOverlay& sdk;
    std::thread worker;
    std::atomic_bool stopping{};
    std::atomic_bool failed{};
    std::mutex mutex;
    std::string error;
    ULONGLONG retry_at{};
public:
    explicit NativeMenuService(SteamOverlay& overlay):sdk(overlay){}
    ~NativeMenuService() { stop(); }
    void stop()
    {
        stopping=true;
        if (worker.joinable()) worker.join();
    }
    void start(const std::filesystem::path& mod,const std::filesystem::path&)
    {
        if (worker.joinable() && !failed.load()) return;
        const auto now=GetTickCount64();
        if (failed.load() && now<retry_at)
        { std::scoped_lock lock(mutex); throw std::runtime_error(error); }
        stop(); stopping=false; failed=false; retry_at=now+5000;
        worker=std::thread([this,mod]
        {
            try
            {
                const auto state=mod/L"state";
                std::filesystem::create_directories(state);
                net::StateLock owner(state/L"gui_service.lock");
                net::SteamNetwork steam(sdk,mod/L"bridge/runtime/steam/ahg_steam_api64.dll");
                net::Session session(state,steam);
                while (!stopping.load(std::memory_order_relaxed))
                {
                    session.step(static_cast<double>(GetTickCount64())/1000);
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
            }
            catch (const std::exception& exception)
            { { std::scoped_lock lock(mutex); error=exception.what(); } failed=true; }
        });
    }
};
} // namespace ghost::platform
