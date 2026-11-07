#pragma once
#include "ghost/core/protocol.hpp"
#include "ghost/engine/windows.hpp"
#include <bcrypt.h>
#include <map>
#include <set>
#include <sstream>
#include <iomanip>
#pragma comment(lib,"bcrypt.lib")
#ifdef _MSC_VER
#pragma warning(push,0)
#endif
#include "vendor/nlohmann-3.12.0/json.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace ghost::net
{
using Json=nlohmann::json;
inline constexpr std::size_t packet_limit=32768;
inline constexpr char network[]="AHGhostCoop-eight-v4";
inline constexpr double timeout=2;
inline std::string hex(const unsigned char* bytes,std::size_t count)
{
    static constexpr char digits[]="0123456789abcdef";
    std::string result(count*2,'0');
    for (std::size_t i=0;i<count;++i) { result[i*2]=digits[bytes[i]>>4]; result[i*2+1]=digits[bytes[i]&15]; }
    return result;
}
inline std::string random_token(std::size_t count=16)
{
    if (count>128) throw std::invalid_argument("random token size");
    std::vector<unsigned char> bytes(count);
    if (BCryptGenRandom(nullptr,bytes.data(),static_cast<ULONG>(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
        throw std::runtime_error("Windows random generator failed");
    return hex(bytes.data(),bytes.size());
}
inline std::string hmac(std::string_view key,std::string_view body)
{
    struct Provider
    {
        BCRYPT_ALG_HANDLE handle{};
        Provider() { if (BCryptOpenAlgorithmProvider(&handle,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)<0) throw std::runtime_error("Windows SHA256 unavailable"); }
        ~Provider() { if (handle) BCryptCloseAlgorithmProvider(handle,0); }
    };
    static Provider provider;
    BCRYPT_HASH_HANDLE hash{};
    std::array<unsigned char,32> digest{};
    if (key.size()>4096 || body.size()>packet_limit ||
        BCryptCreateHash(provider.handle,&hash,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(key.data())),static_cast<ULONG>(key.size()),0)<0)
        throw std::runtime_error("Windows HMAC initialization failed");
    const bool ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(const_cast<char*>(body.data())),static_cast<ULONG>(body.size()),0)>=0 &&
                  BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
    BCryptDestroyHash(hash);
    if (!ok) throw std::runtime_error("Windows HMAC failed");
    return hex(digest.data(),digest.size());
}
inline bool integer(const Json& value,std::uint64_t maximum,bool positive=false)
{
    return value.is_number_integer() && value>=0 && value<=maximum && (!positive || value>0);
}
inline bool whitespace(unsigned code)
{
    return (code>=9 && code<=13) || (code>=0x1c && code<=0x20) || code==0x85 || code==0xa0 || code==0x1680 ||
           (code>=0x2000 && code<=0x200a) || code==0x2028 || code==0x2029 || code==0x202f || code==0x205f || code==0x3000;
}
inline std::wstring wide(std::string_view value)
{
    if (value.empty()) return {};
    if (value.size()>packet_limit) throw std::invalid_argument("UTF8 input too large");
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0);
    if (!count) throw std::invalid_argument("invalid UTF8");
    std::wstring result(static_cast<std::size_t>(count),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),result.data(),count);
    return result;
}
inline std::string utf8(std::wstring_view value)
{
    if (value.empty()) return {};
    const int count=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
    if (!count) throw std::invalid_argument("invalid UTF16");
    std::string result(static_cast<std::size_t>(count),'\0');
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),result.data(),count,nullptr,nullptr);
    return result;
}
inline std::string clean_name(std::string_view value)
{
    auto text=wide(value);
    const auto first=std::find_if_not(text.begin(),text.end(),[](wchar_t c){return whitespace(c);});
    const auto last=std::find_if_not(text.rbegin(),text.rend(),[](wchar_t c){return whitespace(c);}).base();
    if (first>=last) throw std::invalid_argument("Ник должен содержать от 1 до 24 символов");
    text=std::wstring(first,last);
    std::size_t count{};
    for (wchar_t c:text)
    {
        if (c<32 || c==127) throw std::invalid_argument("Ник не должен содержать управляющие символы");
        if (c<0xdc00 || c>0xdfff) ++count;
    }
    if (count>24) throw std::invalid_argument("Ник должен содержать от 1 до 24 символов");
    return utf8(text);
}
inline bool finite_number(const Json& value,double bound)
{ return value.is_number() && std::isfinite(value.get<double>()) && std::abs(value.get<double>())<=bound; }
inline bool valid_state(const Json& state)
{
    if (!state.is_object() || state.size()!=14) return false;
    for (const auto* key:{"session","seq","world","p","yaw","v","weapon","pitch","flags","ability","shot","action","grip","skin"})
        if (!state.contains(key)) return false;
    if (!state["session"].is_string() || !token(state["session"].get_ref<const std::string&>()) ||
        !integer(state["seq"],(1ULL<<53)-1,true) || !state["world"].is_string() || !state["skin"].is_string()) return false;
    const auto& world=state["world"].get_ref<const std::string&>();
    if (!world.starts_with("/Game/") || !printable(world,256) || !character_model(state["skin"].get_ref<const std::string&>())) return false;
    try { wide(world); } catch (const std::invalid_argument&) { return false; }
    for (const auto* field:{"p","v"})
    {
        if (!state[field].is_array() || state[field].size()!=3) return false;
        for (const auto& value:state[field]) if (!finite_number(value,field[0]=='p' ? 1e8 : 1e5)) return false;
    }
    if (!finite_number(state["yaw"],36000) || !finite_number(state["pitch"],89) ||
        !integer(state["weapon"],15) || !integer(state["flags"],255) || !integer(state["ability"],8) ||
        !integer(state["shot"],0xffffffffULL) || !integer(state["action"],0xffffffffULL)) return false;
    const auto& grip=state["grip"];
    if (grip.is_null()) return true;
    if (!grip.is_array() || grip.size()!=18) return false;
    for (std::size_t i=0;i<18;++i) if (!finite_number(grip[i],i<3 ? 200 : i>=7 && i<10 ? 150 : 1.001)) return false;
    for (const auto start:{3U,10U,14U})
    {
        double norm{};
        for (unsigned i=0;i<4;++i) { const auto value=grip[start+i].get<double>(); norm+=value*value; }
        if (norm<.98 || norm>1.02) return false;
    }
    return true;
}
inline Json parse_json(std::string_view body)
{
    if (body.size()>packet_limit) throw std::invalid_argument("JSON too large");
    return Json::parse(body.begin(),body.end(),[](int depth,Json::parse_event_t,Json&)
        { if (depth>16) throw std::invalid_argument("JSON nesting limit"); return true; });
}
inline std::string encode(const Json& message,std::string_view key)
{
    const auto body=message.dump();
    if (body.size()+65>packet_limit) throw std::invalid_argument("packet too large");
    return hmac(key,body)+"\n"+body;
}
inline std::optional<Json> decode(std::string_view packet,std::string_view key,bool other_versions=false)
{
    if (packet.size()>packet_limit || packet.size()<66 || packet[64]!='\n') return {};
    const auto body=packet.substr(65);
    const auto expected=hmac(key,body);
    unsigned mismatch{};
    for (std::size_t i=0;i<64;++i) mismatch|=static_cast<unsigned char>(packet[i])^static_cast<unsigned char>(expected[i]);
    if (mismatch) return {};
    try
    {
        auto value=parse_json(body);
        if (!value.is_object() || !value.contains("version") || !value["version"].is_number_integer() ||
            (!other_versions && value["version"]!=6)) return {};
        return value;
    }
    catch (const Json::exception&) { return {}; }
    catch (const std::invalid_argument&) { return {}; }
}
inline bool valid_player(const Json& player)
{
    if (!player.is_object() || player.size()!=3 || !player.contains("id") || !player["id"].is_string() ||
        !player.contains("name") || !player["name"].is_string() || !player.contains("state") ||
        !token(player["id"].get_ref<const std::string&>()) || (!player["state"].is_null() && !valid_state(player["state"]))) return false;
    try { clean_name(player["name"].get_ref<const std::string&>()); return true; } catch (const std::invalid_argument&) { return false; }
}
inline std::string remote_text(std::string_view session,std::uint64_t seq,const Json& players)
{
    if (!players.is_array() || players.size()>7) throw std::invalid_argument("too many peers");
    std::set<std::string> ids;
    std::string rows;
    std::size_t count{};
    for (const auto& player:players)
    {
        if (!valid_player(player)) throw std::invalid_argument("invalid peer");
        const auto id=player["id"].get<std::string>();
        if (!ids.insert(id).second) throw std::invalid_argument("duplicate peer");
        const auto& s=player["state"];
        if (s.is_null()) continue;
        rows+=id+"\t"+clean_name(player["name"].get_ref<const std::string&>())+"\t"+s["session"].get<std::string>()+"\t"+s["seq"].dump()+"\t"+s["world"].get<std::string>();
        const auto add=[&](const Json& value){rows+='\t'; rows+=value.dump();};
        for (const auto& value:s["p"]) add(value); add(s["yaw"]);
        for (const auto& value:s["v"]) add(value);
        for (const auto* field:{"weapon","pitch","flags","ability","shot","action"}) add(s[field]);
        rows+=s["grip"].is_null() ? "\t0" : "\t1";
        for (std::size_t i=0;i<18;++i) add(s["grip"].is_null() ? Json(0) : s["grip"][i]);
        rows+='\t'; rows+=s["skin"].get<std::string>(); rows+='\n'; ++count;
    }
    auto result="AHGR6\t"+std::string(session)+"\t"+std::to_string(seq)+"\t"+std::to_string(count)+"\n"+rows;
    if (result.size()>packet_limit) throw std::invalid_argument("snapshot too large");
    return result;
}
inline Json local_state(std::string_view text)
{
    if (!text.starts_with("AHG6\t") || text.size()>packet_limit) return nullptr;
    const auto parsed=parse_roster("AHGR6\tlocal\t1\t1\nlocal\tPlayer\t"+std::string(text.substr(5)));
    if (!parsed || parsed->players.size()!=1) return nullptr;
    const auto& s=parsed->players.front();
    Json result={{"session",s.session},{"seq",s.seq},{"world",s.world},{"p",{s.position.x,s.position.y,s.position.z}},
                 {"yaw",s.yaw},{"v",{s.velocity.x,s.velocity.y,s.velocity.z}},{"weapon",s.combat.weapon},
                 {"pitch",s.combat.pitch},{"flags",s.combat.flags},{"ability",s.combat.ability},{"shot",s.combat.shot},
                 {"action",s.combat.action},{"grip",s.combat.calibrated ? Json(s.combat.grip) : Json(nullptr)},
                 {"skin",character_model_name(s.skin)}};
    return valid_state(result) ? result : Json(nullptr);
}
} // namespace ghost::net
