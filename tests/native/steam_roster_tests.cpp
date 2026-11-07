#include "fixtures/network_fixture.hpp"
#include <iostream>
using namespace network_fixture;

static void authentication_and_ordering()
{
    const std::string key="steam-room";
    SteamRoster roster(1,100,key);
    std::map<std::uint64_t,std::string> sessions{{2,"bridge2"}};
    const auto good=steam_packet();
    for (const auto& [field,value]:std::vector<std::pair<std::string,Json>>{
        {"version",5},{"type","state"},{"network","other-app"},{"lobby","200"},{"id","3"},
        {"bridge","old-bridge"},{"seq",true},{"seq",0},{"seq",1.0},{"name","bad\tname"},{"state",true}})
    {
        auto bad=good; bad[field]=value;
        check(!roster.receive(2,encode(bad,key),sessions,0),"Steam roster accepted invalid identity, sequence or state");
    }
    check(!roster.receive(2,encode(good,"wrong"),sessions,0),"Wrong Steam room authenticated");
    auto corrupt=encode(good,key); corrupt.back()='x';
    check(!roster.receive(2,corrupt,sessions,0),"Corrupt Steam message authenticated");
    check(!roster.receive(1,encode(good,key),sessions,0) && !roster.receive(3,encode(good,key),sessions,0),"Nonmember sender accepted");
    check(roster.receive(2,encode(good,key),sessions,0),"Authenticated member rejected");
    auto replay=good; replay["state"]["shot"]=999;
    check(!roster.receive(2,encode(replay,key),sessions,.1) && roster.players(.1)[0]["state"]["shot"]==4294967295ULL,"Replay replaced Steam combat state");
    check(roster.players(2).empty(),"Stale Steam character did not expire");
    check(!roster.receive(2,encode(good,key),sessions,2.1),"Expiry reset replay protection");
    sessions[2]="new-bridge"; roster.restrict(sessions);
    check(roster.players(2.1).empty(),"Bridge restart retained old pose");
    check(roster.receive(2,encode(steam_packet(2,1,"new-bridge"),key),sessions,2.1),"New member session could not restart its sequence");
    sessions.clear(); roster.restrict(sessions);
    check(roster.players(2.2).empty(),"Departed member retained visual state");
    for (std::uint64_t id=2;id<=9;++id) sessions[id]="bridge"+std::to_string(id);
    check(!roster.receive(2,encode(good,key),sessions,3),"Oversized membership accepted");
}
static void skins_weapons_and_capacity()
{
    const std::string key="steam-room";
    SteamRoster roster(1,100,key);
    std::map<std::uint64_t,std::string> sessions;
    for (std::uint64_t id=2;id<=8;++id) sessions[id]="bridge"+std::to_string(id);
    for (std::uint64_t id=2;id<=8;++id)
    {
        auto value=steam_packet(id,1,sessions[id]); value["name"]="Same name";
        value["state"]["skin"]=id%2 ? "larisa" : "rafik";
        value["state"]["weapon"]=id%2 ? 14 : 15;
        check(roster.receive(id,encode(value,key),sessions,0),"One of seven Steam peers rejected");
    }
    const auto initial=roster.players(0);
    check(initial.size()==7 && ghost::parse_roster(remote_text("native",1,initial))->players.size()==7,"Seven Steam peers did not reach native game roster");
    for (unsigned seq=2;seq<=5;++seq)
    {
        auto value=steam_packet(2,seq); value["state"]["weapon"]=Json::array({2,3,14,15})[seq-2]; value["state"]["skin"]="larisa";
        check(roster.receive(2,encode(value,key),sessions,seq*.1),"Live weapon or skin switch rejected");
        const auto players=roster.players(seq*.1);
        check(players[0]["state"]["skin"]=="larisa" && players[0]["state"]["grip"]==state()["grip"],"Weapon switch lost skin or calibrated grip");
        for (std::size_t i=1;i<players.size();++i)
            check(players[i]==initial[i],"One sender's skin change affected another peer");
    }
    auto unloaded=steam_packet(2,6); unloaded["state"]=nullptr;
    check(roster.receive(2,encode(unloaded,key),sessions,1),"Member waiting for pawn was rejected");
    const auto parsed=ghost::parse_roster(remote_text("native",2,roster.players(1)));
    check(parsed && parsed->players.size()==6,"Null pawn was rendered or removed other players");

    Directory temp; FakeSteam api; api.sessions=sessions; Session service(temp.path,api,0);
    service.command("steam_host","","steam-room","",0); write(temp.path/L"local.tsv",local());
    for (std::uint64_t id=2;id<=8;++id) api.packets.emplace_back(id,encode(steam_packet(id,1,sessions[id]),key));
    service.step(.1);
    const auto menu=menu_status(temp.path);
    check(menu.members==8 && menu.live==7 && menu.expected==7 && api.sent.size()==7,"Native Steam service did not fan out to seven peers");
    api.sessions.erase(2); service.step(.2);
    check(api.closed==std::vector<std::uint64_t>{2} && menu_status(temp.path).live==6,"Departed Steam peer was not closed and removed");
}
int main()
{
    try { authentication_and_ordering(); skins_weapons_and_capacity(); std::cout<<"Native Steam roster authentication, replay, expiry, skins and seven-peer tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
