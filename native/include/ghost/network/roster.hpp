#pragma once
#include "ghost/network/wire.hpp"

namespace ghost::net
{
struct PeerRecord { std::string endpoint; std::uint64_t seq{}; double seen{}; Json player; };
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
        peers[id]=PeerRecord{endpoint,seq,now,std::move(player)};
        auto players=Json::array();
        for (const auto& [other,record]:peers) if (other!=id) players.push_back(record.player);
        return {{"players",std::move(players)}};
    }
};
} // namespace ghost::net
