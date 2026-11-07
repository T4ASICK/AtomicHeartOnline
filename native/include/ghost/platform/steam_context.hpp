#pragma once
#include "ghost/engine/windows.hpp"
#include <filesystem>
#include <mutex>
#include <optional>
#include <vector>
#include <cstdint>
#include <stdexcept>
#include <map>
#include <cstring>

namespace ghost::platform
{
struct SteamCallResult { int event{}; std::vector<unsigned char> bytes; bool valid{}; };
class SteamCallQueue
{
    std::map<std::uint64_t,SteamCallResult> results;
public:
    template<class Fetch> void complete(const void* data,int size,Fetch&& fetch)
    {
        struct Complete { std::uint64_t handle; int event; std::uint32_t size; } value{};
        if (!data || size!=sizeof(value)) return;
        std::memcpy(&value,data,sizeof(value));
        if (!value.handle || !value.size || value.size>4096) return;
        SteamCallResult result; result.event=value.event; result.bytes.resize(value.size);
        bool failed{};
        result.valid=fetch(value.handle,result.bytes.data(),static_cast<int>(value.size),value.event,&failed) && !failed;
        if (results.size()>=64) results.erase(results.begin());
        results[value.handle]=std::move(result);
    }
    std::optional<SteamCallResult> take(std::uint64_t handle)
    {
        const auto found=results.find(handle); if (found==results.end()) return {};
        auto result=std::move(found->second); results.erase(found); return result;
    }
    void clear() { results.clear(); }
};
class SteamContext
{
protected:
    virtual std::mutex& access_mutex()=0;
    virtual HMODULE sdk_module()=0;
public:
    virtual ~SteamContext()=default;
    virtual void initialize(const std::filesystem::path&)=0;
    virtual std::optional<SteamCallResult> take_result(std::uint64_t)=0;
    template<class Function> decltype(auto) access(Function&& action)
    {
        std::scoped_lock lock(access_mutex());
        const auto module=sdk_module();
        if (!module) throw std::runtime_error("Steam SDK is not initialized");
        return action(module);
    }
};
} // namespace ghost::platform
