#include "ghost/ui/menu_session.hpp"
#include <iostream>
#include <stdexcept>

static void check(bool value,const char* message)
{ if (!value) throw std::runtime_error(message); }
static std::string snapshot(std::string connection)
{
    return "AHUI2\tservice\t12\nC\t"+connection+
           "\nS\tSteam · Подключено · 2/8\nD\tОжидание координат\nE\t\nN\tСоветский Рафик\nEND\n";
}
int main()
{
    try
    {
        const auto valid=snapshot("steam\tconnected\t2\t0\t1\t1\t100");
        const auto parsed=ghost::parse_menu_session(valid);
        check(parsed && parsed->active() && parsed->lobby==100 && parsed->members==2 &&
              parsed->live==0 && parsed->expected==1 && parsed->name=="Советский Рафик",
              "Lobby membership must not imply character readiness");
        for (std::size_t size=0;size+1<valid.size();++size)
            check(!ghost::parse_menu_session(valid.substr(0,size)),"Truncated snapshot enabled actions");
        check(ghost::parse_menu_session(snapshot("none\tidle\t0\t0\t0\t0\t0")).has_value(),"Idle rejected");
        check(ghost::parse_menu_session(snapshot("lan\twaiting\t0\t0\t0\t0\t0")).has_value(),"LAN waiting rejected");
        check(ghost::parse_menu_session(snapshot("steam\tconnecting\t0\t0\t0\t0\t0")).has_value(),"Steam handshake rejected");
        for (const auto* bad : {"lan\tconnected\t2\t2\t1\t1\t0", "none\tconnected\t0\t0\t0\t0\t0",
                               "lan\twaiting\t0\t0\t0\t0\t100", "steam\tconnected\t2\t1\t1\t1\t0",
                               "steam\tconnected\t9\t1\t1\t1\t100", "other\tconnected\t1\t0\t0\t1\t100",
                               "steam\tconnected\t2\t1\t1\t2\t100"})
            check(!ghost::parse_menu_session(snapshot(bad)),"Invalid session enabled actions");
        ghost::Roster roster;
        ghost::State a,b; a.id="a"; b.id="b"; a.world=b.world="/Game/Test";
        a.received_at=b.received_at=10; roster.players={a,b};
        check(ghost::menu_teleport_ready(ghost::menu_peer(roster,"b"),"/Game/Test",10.5),"Fresh peer rejected");
        const std::array<std::string,7> rows={"a","b"};
        std::swap(roster.players[0],roster.players[1]);
        check(ghost::menu_row_target(roster,rows,201,"/Game/Test",10.5)->id=="b",
              "Row button must follow the displayed identity after roster reorder");
        check(!ghost::menu_row_target(roster,rows,201,"/Game/Test",11),"Stale row enabled teleport");
        check(!ghost::menu_row_target(roster,rows,201,"/Game/Other",10.5),"Other map row enabled teleport");
        check(!ghost::menu_row_target(roster,rows,206,"/Game/Test",10.5),"Empty row enabled teleport");
        check(!ghost::menu_row_target(roster,rows,199,"/Game/Test",10.5),"Unknown row request enabled teleport");
        roster.players.erase(roster.players.begin());
        check(!ghost::menu_row_target(roster,rows,201,"/Game/Test",10.5),"Departed peer redirected button to another player");
        check(!ghost::menu_teleport_ready(ghost::menu_peer(roster,"b"),"/Game/Test",11),"Stale target accepted");
        check(!ghost::menu_teleport_ready(ghost::menu_peer(roster,"b"),"/Game/Other",10.5),"Other map accepted");
        check(!ghost::menu_teleport_ready(ghost::menu_peer(roster,"missing"),"/Game/Test",10.5),"Departed target accepted");
        std::cout<<"Menu session validation, partial snapshots and per-player teleport identity tests passed\n";
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
