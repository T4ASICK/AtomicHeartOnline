#pragma once
#include "ghost/core/protocol.hpp"
#include <array>

namespace ghost
{
struct MenuSession
{
    std::string instance, mode="none", phase="idle", summary="Запуск сервиса подключения…";
    std::string details, notice, name="Player";
    std::uint64_t revision{}, lobby{};
    unsigned members{}, live{}, expected{};
    bool local_ready{};
    bool active() const { return mode!="none"; }
};

// A complete snapshot keeps the visible session and its available actions in sync.
inline std::optional<MenuSession> parse_menu_session(std::string_view data)
{
    if (data.empty() || data.size()>8192) return {};
    if (data.back()=='\n') data.remove_suffix(1);
    const auto lines=split(data,'\n');
    if (lines.size()!=7) return {};
    const auto header=split(lines[0],'\t');
    MenuSession result;
    if (header.size()!=3 || header[0]!="AHUI2" || !token(header[1]) ||
        !sequence(header[2],result.revision)) return {};
    result.instance=header[1];
    const auto fields=split(lines[1],'\t');
    const auto integer=[](std::string_view value,auto& output,std::uint64_t maximum)
    {
        const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),output);
        return error==std::errc{} && end==value.data()+value.size() && output<=maximum;
    };
    unsigned ready{};
    if (fields.size()!=8 || fields[0]!="C" ||
        (fields[1]!="none" && fields[1]!="steam" && fields[1]!="lan") ||
        (fields[2]!="idle" && fields[2]!="connecting" && fields[2]!="connected" && fields[2]!="waiting") ||
        !integer(fields[3],result.members,8) || !integer(fields[4],result.live,7) ||
        !integer(fields[5],result.expected,7) || !integer(fields[6],ready,1) ||
        !integer(fields[7],result.lobby,UINT64_MAX)) return {};
    result.mode=fields[1]; result.phase=fields[2]; result.local_ready=ready!=0;
    if (result.live>result.expected || (result.mode=="none")!=(result.phase=="idle") ||
        (result.mode!="steam" && result.lobby!=0) ||
        (result.mode=="steam" && result.phase=="connected" && !result.lobby) ||
        (result.members && result.expected>=result.members)) return {};
    std::string* outputs[]={&result.summary,&result.details,&result.notice,&result.name};
    const char tags[]={'S','D','E','N'};
    for (std::size_t i=0;i<4;++i)
    {
        const auto line=lines[i+2];
        if (line.size()<2 || line[0]!=tags[i] || line[1]!='\t') return {};
        const auto value=line.substr(2);
        const std::size_t maximum=i==3 ? 96 : 1024;
        if (!value.empty() && !printable(value,maximum)) return {};
        if ((i==0 || i==3) && value.empty()) return {};
        *outputs[i]=value;
    }
    // Final row is a schema terminator, so truncated writes never enable actions.
    if (lines[6]!="END") return {};
    return result;
}

inline const State* menu_peer(const Roster& roster,const std::string& id)
{
    for (const auto& peer:roster.players) if (peer.id==id) return &peer;
    return nullptr;
}
inline bool menu_teleport_ready(const State* peer,const std::string& world,double now)
{
    return peer && peer->world==world && now>=peer->received_at && now-peer->received_at<=.75;
}
inline const State* menu_row_target(const Roster& roster,const std::array<std::string,7>& rows,
                                    int request,const std::string& world,double now)
{
    if (request<200 || request>206) return nullptr;
    const auto* peer=menu_peer(roster,rows[static_cast<std::size_t>(request-200)]);
    return menu_teleport_ready(peer,world,now) ? peer : nullptr;
}
} // namespace ghost
