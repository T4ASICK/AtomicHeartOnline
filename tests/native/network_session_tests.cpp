#include "fixtures/network_fixture.hpp"
#include <iostream>
using namespace network_fixture;

static void profile()
{
    Directory temp; FakeSteam api; Session session(temp.path,api,0);
    check(session.name=="Player","Missing profile default changed");
    session.command("set_name","  Советский Рафик 🚀  ","","",0);
    const auto original=read(temp.path/L"profile.json");
    check(parse_json(original)==Json({{"version",1},{"name","Советский Рафик 🚀"}}),"Saved profile schema changed");
    { Session second(temp.path,api,0); check(second.name==session.name,"Unicode nickname not restored"); }
    for (const auto& bad:std::vector<std::string>{"","   ",std::string(25,'a'),"bad\tname","bad\nname",std::string("a\0b",3),"bad\x7f","\xed\xa0\x80"})
    {
        rejects([&]{session.command("set_name",bad,"","",0);},"Invalid nickname saved");
        check(read(temp.path/L"profile.json")==original,"Invalid nickname replaced profile");
    }
    const auto file=CreateFileW((temp.path/L"profile.json").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(file!=INVALID_HANDLE_VALUE,"Could not lock profile replacement");
    bool failed{};
    try { session.command("set_name","Не записан","","",0); } catch (const std::runtime_error&) { failed=true; }
    CloseHandle(file);
    check(failed && read(temp.path/L"profile.json")==original && session.name=="Советский Рафик 🚀","Failed profile save lost last valid name");
    for (const auto& bad:std::vector<std::string>{"{","\xff",std::string(1025,' '),"[]","{\"version\":true,\"name\":\"x\"}",
        "{\"version\":1,\"name\":null}","{\"version\":1,\"name\":12}","{\"version\":1,\"name\":\"\"}"})
    {
        write(temp.path/L"profile.json",bad); session.step(1);
        check(session.name=="Советский Рафик 🚀","Corrupt profile replaced live nickname");
        Session fresh(temp.path,api,0); check(fresh.name=="Player","Corrupt profile accepted on restart");
    }
    write(temp.path/L"profile.json","{\"version\":1,\"name\":\"External\"}"); session.step(2);
    check(session.name=="External","External profile change not reloaded");
    std::string maximum; for (unsigned i=0;i<24;++i) maximum+="🚀";
    session.command("set_name",maximum,"","",3);
    check(read(temp.path/L"profile.json").size()<1024,"Maximum nickname exceeds profile byte limit");
    session.step(3); check(menu_status(temp.path).name==maximum,"Unicode code point limit broke menu parsing");
}
static void commands_and_lifecycle()
{
    Directory temp; FakeSteam api; api.sessions[2]="bridge2"; Session session(temp.path,api,0);
    write(temp.path/L"local.tsv",local());
    const auto command=[&](const std::string& text,double now){write(temp.path/L"gui_command.tsv",text); session.step(now);};
    command("AHGUI1\tgame\t1\tsteam_host\t\t\t\n",0);
    auto menu=menu_status(temp.path);
    check(api.created==1 && api.opened==1 && menu.phase=="connected" && menu.members==2 && menu.expected==1 && menu.live==0 && menu.local_ready,
          "Lobby membership confused with character readiness");
    const auto key=api.metadata["ahg_key"];
    check(!key.empty(),"Friends lobby without code did not generate a room key");
    const auto identity=decode(api.sent.back(),key)->at("bridge");
    command("AHGUI1\tgame\t1\tdisconnect\t\t\t\n",.1);
    check(menu_status(temp.path).phase=="connected","Duplicate GUI revision executed");
    command("AHGUI1\tgame\t2\tset_name\tНовый ник\t\t\n",.2);
    check(decode(api.sent.back(),key)->at("name")=="Новый ник" && decode(api.sent.back(),key)->at("bridge")==identity && api.left.empty(),
          "Live rename reset Steam identity or lobby");
    command("AHGUI1\tgame\t3\tlan_host\tOverwritten\troom\t\n",.3);
    check(session.name=="Новый ник" && menu_status(temp.path).mode=="steam" && !menu_status(temp.path).notice.empty(),"Active-session guard failed");
    for (const auto& bad:std::vector<std::string>{"",std::string(4097,'x'),"AHGUI1\tbad/id\t4\tdisconnect\t\t\t\n",
        "AHGUI1\tgame\t0\tdisconnect\t\t\t\n","AHGUI1\tgame\t4\tunknown\t\t\t\n","AHGUI1\tgame\t5\tset_name\tbad\nrow\t\t\n"})
    { command(bad,.4); check(menu_status(temp.path).phase=="connected" && session.name=="Новый ник","Malformed command changed connection or profile"); }
    api.packets.emplace_back(2,encode(steam_packet(),key)); session.step(.5); menu=menu_status(temp.path);
    check(menu.members==2 && menu.live==1 && menu.local_ready,"Valid peer character not marked ready");
    command("AHGUI1\tother-menu\t1\tdisconnect\t\t\t\n",.6);
    menu=menu_status(temp.path);
    check(menu.mode=="none" && menu.phase=="idle" && !menu.members && !menu.live && !menu.local_ready,"Disconnect did not reset menu");
    check(api.left==std::vector<std::uint64_t>{100} && api.closed==std::vector<std::uint64_t>{2},"Disconnect leaked Steam lobby or peer session");
    check(ghost::parse_roster(read(temp.path/L"remote.tsv"))->players.empty() && read(temp.path/L"steam_lobby.txt").empty(),"Disconnect left remote character or lobby ID");
    { StateLock lock(temp.path/L"bridge.lock"); }

    api.lobby_metadata(200,"invitation-key");
    session.command("steam_invite","","","200",1); session.step(1);
    check(menu_status(temp.path).lobby==200 && decode(api.sent.back(),"invitation-key")->at("name")=="Новый ник","Accepted invitation lost key or saved nickname");
    session.command("steam_invite","","","200",1.1);
    check(api.joined==1,"Duplicate invitation rejoined the same lobby");
    api.lobby_metadata(300,"new-key");
    session.command("steam_invite","","","300",1.2); session.step(1.2);
    check(api.left.back()==200 && menu_status(temp.path).lobby==300,"Explicit accepted invitation did not switch lobby");
    session.disconnect();
    {
        StateLock external(temp.path/L"bridge.lock");
        write(temp.path/L"remote.tsv","external sentinel");
        rejects([&]{session.command("steam_host","","","",2);},"Second network owner accepted");
        session.disconnect(); check(read(temp.path/L"remote.tsv")=="external sentinel","Failed admission overwrote another session's snapshot");
    }
}
static void failure_cleanup()
{
    for (unsigned failure=0;failure<4;++failure)
    {
        Directory temp; FakeSteam api; api.sessions[2]="bridge2"; Session session(temp.path,api,0);
        if (failure==0) { api.lobby_metadata(200,"room"); api.metadata["ahg_network"]="unrelated-app"; session.command("steam_join","","","200",0); }
        if (failure==1) { api.lobby_metadata(200,"room"); api.metadata["ahg_room"]="incorrect-signature"; session.command("steam_join","","","200",0); }
        if (failure==2) { api.metadata_error=true; session.command("steam_host","","room","",0); }
        if (failure==3) { api.ready=false; session.command("steam_host","","room","",0); }
        session.step(failure==3 ? 31 : .1);
        const auto menu=menu_status(temp.path);
        check(menu.phase=="idle" && !menu.notice.empty() && api.cancelled,"Failed Steam admission did not report error and cancel request");
        if (failure!=3) check(api.left.size()==1,"Failed Steam admission leaked the joined lobby");
        { StateLock released(temp.path/L"bridge.lock"); }
    }
    Directory temp; FakeSteam api; api.sessions[2]="bridge2"; Session session(temp.path,api,0);
    session.command("steam_host","","room","",0); session.step(.1);
    api.send_error=true; session.step(.2);
    check(menu_status(temp.path).phase=="idle" && api.left.back()==100 && !read(temp.path/L"native_network.log").empty(),"SDK exception did not clean up native session");
    { StateLock released(temp.path/L"bridge.lock"); }
    write(temp.path/L"native_status.txt","disabled: native fault");
    api.send_error=false; session.command("steam_host","","room","",1); session.step(1);
    check(!menu_status(temp.path).local_ready && menu_status(temp.path).details.find("Мод отключился")!=std::string::npos,"Disabled local character marked ready");
}
int main()
{
    try { profile(); commands_and_lifecycle(); failure_cleanup(); std::cout<<"Native profile, GUI commands, invitations, ownership and failure cleanup tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
