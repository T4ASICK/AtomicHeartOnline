#pragma once
#include "ghost/network/wire.hpp"

namespace ghost::net
{
struct PeerRecord { std::string endpoint,bridge; std::uint64_t seq{}; double seen{}; Json player; };
class Room
{
    std::map<std::string,PeerRecord> peers;
public:
    void expire(double now)
    { std::erase_if(peers,[&](const auto& pair){return now-pair.second.seen>=timeout;}); }
    Json receive(const Json& message,const std::string& endpoint,double now)
    {
        expire(now);
        if (!message.contains("version") || !message["version"].is_number_integer() || message["version"]!=6)
            return {{"error","incompatible protocol (expected 6)"}};
        if (!message.contains("id") || !message["id"].is_string() || !token(message["id"].get_ref<const std::string&>()) ||
            !message.contains("seq") || !integer(message["seq"],(1ULL<<53)-1,true) || message.value("type",Json())!="state")
            return {{"error","invalid packet"}};
        const auto id=message["id"].get<std::string>();
        const auto seq=message["seq"].get<std::uint64_t>();
        const Json state=message.value("state",Json());
        Json player={{"id",id},{"name",message.value("name",Json())},{"state",state}};
        if (!valid_player(player)) return {{"error","invalid state or name"}};
        const auto existing=peers.find(id);
        if (existing!=peers.end() && (existing->second.endpoint!=endpoint || seq<=existing->second.seq))
            return {{"error","old packet or endpoint changed"}};
        if (existing==peers.end() && peers.size()>=8) return {{"error","room is full (8 players)"}};
        player["name"]=clean_name(player["name"].get_ref<const std::string&>());
        peers[id]=PeerRecord{endpoint,"",seq,now,std::move(player)};
        auto players=Json::array();
        for (const auto& [other,record]:peers) if (other!=id) players.push_back(record.player);
        return {{"players",std::move(players)}};
    }
};
class SteamRoster
{
    std::uint64_t local,lobby;
    std::string key;
    std::map<std::uint64_t,PeerRecord> peers;
public:
    SteamRoster(std::uint64_t own,std::uint64_t room,std::string secret):local(own),lobby(room),key(std::move(secret)){}
    void restrict(const std::map<std::uint64_t,std::string>& sessions)
    {
        std::erase_if(peers,[&](const auto& pair){const auto found=sessions.find(pair.first);
            return found==sessions.end() || found->second!=pair.second.bridge;});
    }
    bool receive(std::uint64_t sender,std::string_view packet,const std::map<std::uint64_t,std::string>& sessions,double now)
    {
        const auto expected=sessions.find(sender);
        if (sender==local || expected==sessions.end() || sessions.size()>7) return false;
        const auto decoded=decode(packet,key);
        if (!decoded) return false;
        const auto& m=*decoded;
        if (m.value("type",Json())!="steam-state" || m.value("network",Json())!=network ||
            m.value("lobby",Json())!=std::to_string(lobby) || m.value("id",Json())!=std::to_string(sender) ||
            !m.contains("bridge") || !m["bridge"].is_string() || !token(m["bridge"].get_ref<const std::string&>()) ||
            m["bridge"]!=expected->second || !m.contains("seq") || !integer(m["seq"],(1ULL<<53)-1,true)) return false;
        const auto seq=m["seq"].get<std::uint64_t>();
        const auto previous=peers.find(sender);
        if (previous!=peers.end() && previous->second.bridge==expected->second && seq<=previous->second.seq) return false;
        Json player={{"id",std::to_string(sender)},{"name",m.value("name",Json())},{"state",m.value("state",Json())}};
        if (!valid_player(player)) return false;
        player["name"]=clean_name(player["name"].get_ref<const std::string&>());
        peers[sender]=PeerRecord{"",expected->second,seq,now,std::move(player)};
        return true;
    }
    Json players(double now) const
    {
        auto result=Json::array();
        for (const auto& [id,record]:peers) { (void)id; if (now-record.seen<timeout) result.push_back(record.player); }
        return result;
    }
};
} // namespace ghost::net
