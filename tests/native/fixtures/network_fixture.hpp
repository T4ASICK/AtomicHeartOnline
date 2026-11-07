#pragma once
#include "ghost/network/session.hpp"
#include "ghost/ui/menu_session.hpp"
#include <fstream>

namespace network_fixture
{
using namespace ghost::net;
inline void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejects(Action&& action,const char* message)
{
    bool rejected{};
    try { action(); } catch (const std::exception&) { rejected=true; }
    check(rejected,message);
}
struct Directory
{
    std::filesystem::path path=std::filesystem::temp_directory_path()/wide("AHGhostCoop-native-test-"+random_token());
    Directory() { std::filesystem::create_directories(path); }
    ~Directory() { std::error_code ignored; std::filesystem::remove_all(path,ignored); }
    Directory(const Directory&)=delete;
    Directory& operator=(const Directory&)=delete;
};
inline std::string read(const std::filesystem::path& path)
{
    std::string text;
    check(ghost::platform::read_shared(path,text),"Could not read test snapshot");
    return text;
}
inline void write(const std::filesystem::path& path,const std::string& text)
{ check(ghost::platform::write_atomic(path,text),"Could not publish test snapshot"); }
inline ghost::MenuSession menu_status(const std::filesystem::path& directory)
{
    const auto value=ghost::parse_menu_session(read(directory/L"gui_status.tsv"));
    check(value.has_value(),"Native session published an invalid menu snapshot");
    return *value;
}
inline Json state(unsigned sequence=1)
{
    return {{"session","game"},{"seq",sequence},{"world","/Game/Test"},{"p",{10,20,90}},{"v",{1,0,0}},
            {"yaw",359},{"pitch",-89},{"weapon",15},{"flags",255},{"ability",8},{"shot",4294967295ULL},
            {"action",7},{"skin","rafik"},{"grip",{10,2,-3,0,0,0,1,15,-25,0,0,0,0,1,0,0,0,1}}};
}
inline std::string local(unsigned sequence=1)
{
    return "AHG6\tgame\t"+std::to_string(sequence)+"\t/Game/Test\t10\t20\t90\t359\t1\t0\t0\t15\t-89\t255\t8\t4294967295\t7\t1\t10\t2\t-3\t0\t0\t0\t1\t15\t-25\t0\t0\t0\t0\t1\t0\t0\t0\t1\trafik\n";
}
inline Json request(const std::string& id="peer",unsigned sequence=1)
{ return {{"version",6},{"type","state"},{"id",id},{"seq",sequence},{"name","Same name"},{"state",state(sequence)}}; }
inline Json steam_packet(std::uint64_t sender=2,unsigned sequence=1,const std::string& bridge="bridge2",std::uint64_t lobby=100)
{
    return {{"version",6},{"type","steam-state"},{"network",network},{"lobby",std::to_string(lobby)},
            {"id",std::to_string(sender)},{"bridge",bridge},{"seq",sequence},{"name","Напарник"},{"state",state(sequence)}};
}
struct FakeSteam:SteamApi
{
    bool pending{},host{},cancelled{},ready=true,send_error{},metadata_error{};
    std::uint64_t room{},own=1;
    unsigned created{},joined{},opened{};
    std::map<std::string,std::string> metadata;
    std::map<std::uint64_t,std::string> sessions;
    std::vector<std::uint64_t> left,closed;
    std::vector<std::string> sent;
    std::vector<std::pair<std::uint64_t,std::string>> packets;
    void create() override { ++created; pending=true; host=true; }
    void join(std::uint64_t id) override { ++joined; pending=true; host=false; room=id; }
    std::optional<std::uint64_t> poll_lobby() override
    { if (!pending || !ready) return {}; pending=false; if (host) room=100; return room; }
    void cancel() override { pending=false; cancelled=true; }
    void maintenance() override {}
    std::uint64_t own_id() override { return own; }
    std::string data(std::uint64_t,const char* key) override { return metadata[key]; }
    void data(std::uint64_t,const char* key,const std::string& value) override
    { if (metadata_error) throw std::runtime_error("metadata unavailable"); metadata[key]=value; }
    void open(std::uint64_t) override { ++opened; }
    void member_session(std::uint64_t,const std::string&) override {}
    std::map<std::uint64_t,std::string> members(std::uint64_t) override { return sessions; }
    bool send(std::uint64_t,std::string_view packet) override
    { if (send_error) throw std::runtime_error("SDK send unavailable"); sent.emplace_back(packet); return true; }
    std::vector<std::pair<std::uint64_t,std::string>> receive() override
    { auto result=std::move(packets); packets.clear(); return result; }
    void close_peer(std::uint64_t peer) override { closed.push_back(peer); }
    void leave(std::uint64_t id) override { left.push_back(id); room=0; }
    void lobby_metadata(std::uint64_t id,const std::string& key)
    { metadata={{"ahg_network",network},{"ahg_key",key},{"ahg_room",hmac(key,std::string(network)+":"+std::to_string(id))}}; }
};
} // namespace network_fixture
