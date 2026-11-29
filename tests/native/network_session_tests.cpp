#include "fixtures/network_fixture.hpp"
#include <iostream>
using namespace network_fixture;

static void profile()
{
    Directory temp; Session session(temp.path,0);
    check(session.name=="Player","Missing profile default changed");
    session.command("set_name","  Советский Рафик 🚀  ","","",0);
    const auto original=read(temp.path/L"profile.json");
    check(parse_json(original)==Json({{"version",1},{"name","Советский Рафик 🚀"}}),"Saved profile schema changed");
    { Session second(temp.path,0); check(second.name==session.name,"Unicode nickname not restored"); }
    for (const auto& bad:std::vector<std::string>{"","   ",std::string(25,'a'),"bad\tname","bad\nname",std::string("a\0b",3),"bad\x7f","\xed\xa0\x80"})
    {
        rejects([&]{session.command("set_name",bad,"","",0);},"Invalid nickname saved");
        check(read(temp.path/L"profile.json")==original,"Invalid nickname replaced profile");
    }
    const auto file=CreateFileW((temp.path/L"profile.json").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(file!=INVALID_HANDLE_VALUE,"Could not lock profile replacement");
    bool failed{};
    try { session.command("set_name","Не записан","","",0); } catch (const std::runtime_error&) { failed=true; }
    bool host_failed{};
    try { session.command("lan_host","Не записан","room","",0); } catch (const std::runtime_error&) { host_failed=true; }
    CloseHandle(file);
    check(failed && read(temp.path/L"profile.json")==original && session.name=="Советский Рафик 🚀","Failed profile save lost last valid name");
    session.step(0);
    check(host_failed && !menu_status(temp.path).active(),"Failed nickname save left a LAN session running");
    for (const auto& bad:std::vector<std::string>{"{","\xff",std::string(1025,' '),"[]","{\"version\":true,\"name\":\"x\"}",
        "{\"version\":1,\"name\":null}","{\"version\":1,\"name\":12}","{\"version\":1,\"name\":\"\"}"})
    {
        write(temp.path/L"profile.json",bad); session.step(1);
        check(session.name=="Советский Рафик 🚀","Corrupt profile replaced live nickname");
        Session fresh(temp.path,0); check(fresh.name=="Player","Corrupt profile accepted on restart");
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
    Directory temp;
    Session session(temp.path,0);
    UdpRelay relay(0,"room");
    const auto address="127.0.0.1:"+std::to_string(relay.port());
    UdpClient peer(Endpoint::parse(address),"room");
    write(temp.path/L"local.tsv",local());
    const auto step=[&](double now)
    {
        session.step(now);
        relay.step(now);
        session.step(now);
    };
    const auto command=[&](const std::string& text,double now)
    {
        write(temp.path/L"gui_command.tsv",text);
        step(now);
    };
    peer.step(nullptr,"Напарник",0);
    command("AHGUI1\tgame\t1\tlan_join\t\troom\t"+address+"\n",0);
    auto menu=menu_status(temp.path);
    check(menu.mode=="lan" && menu.phase=="connected" && menu.members==2 && menu.expected==1 && menu.live==0 && menu.local_ready,
          "Room membership confused with character readiness");
    command("AHGUI1\tgame\t1\tdisconnect\t\t\t\n",.1);
    check(menu_status(temp.path).phase=="connected","Duplicate GUI revision executed");
    command("AHGUI1\tgame\t2\tset_name\tНовый ник\t\t\n",.2);
    check(menu_status(temp.path).phase=="connected" && session.name=="Новый ник","Live rename disconnected LAN");
    command("AHGUI1\tgame\t3\tlan_host\tOverwritten\troom\t\n",.3);
    check(session.name=="Новый ник" && menu_status(temp.path).mode=="lan" && !menu_status(temp.path).notice.empty(),"Active-session guard failed");
    for (const auto& bad:std::vector<std::string>{"",std::string(4097,'x'),"AHGUI1\tbad/id\t4\tdisconnect\t\t\t\n",
        "AHGUI1\tgame\t0\tdisconnect\t\t\t\n","AHGUI1\tgame\t4\tunknown\t\t\t\n","AHGUI1\tgame\t5\tset_name\tbad\nrow\t\t\n"})
    { command(bad,.4); check(menu_status(temp.path).phase=="connected" && session.name=="Новый ник","Malformed command changed connection or profile"); }
    peer.step(state(),"Напарник",.5); step(.5); menu=menu_status(temp.path);
    const auto roster=ghost::parse_roster(read(temp.path/L"remote.tsv"));
    check(menu.members==2 && menu.live==1 && menu.local_ready && roster && roster->players.size()==1 &&
          roster->players[0].skin==ghost::CharacterModel::Rafik,"Valid LAN peer character did not reach the game");
    command("AHGUI1\tother-menu\t1\tdisconnect\t\t\t\n",.6);
    menu=menu_status(temp.path);
    check(menu.mode=="none" && menu.phase=="idle" && !menu.members && !menu.live && !menu.local_ready,"Disconnect did not reset menu");
    check(ghost::parse_roster(read(temp.path/L"remote.tsv"))->players.empty(),"Disconnect left a remote character");

    for (const auto* verb : {"steam_host","steam_join","steam_invite"})
        rejects([&]{session.command(verb,"","room","100",1);},"Removed Steam command was accepted");
    StateLock external(temp.path/L"bridge.lock");
    write(temp.path/L"remote.tsv","external sentinel");
    rejects([&]{session.command("lan_host","","room","",2);},"Second network owner accepted");
    session.disconnect();
    check(read(temp.path/L"remote.tsv")=="external sentinel","Failed admission overwrote another session's snapshot");
}
static void failure_cleanup()
{
    Directory temp;
    Winsock winsock;
    unsigned port{};
    std::unique_ptr<Session> session;
    {
        UdpRelay blocker(0,"room");
        port=blocker.port();
        session=std::make_unique<Session>(temp.path,port);
        write(temp.path/L"gui_command.tsv","AHGUI1\tgame\t1\tlan_host\t\troom\t\n");
        session->step(0);
        const auto menu=menu_status(temp.path);
        check(menu.mode=="none" && menu.phase=="idle" && !menu.notice.empty(),"Occupied UDP port did not report an error");
        StateLock released(temp.path/L"bridge.lock");
    }
    write(temp.path/L"native_status.txt","disabled: native fault");
    session->command("lan_host","","room","",1);
    session->step(1); session->step(1.1);
    const auto menu=menu_status(temp.path);
    check(menu.phase=="connected" && !menu.local_ready && menu.details.find("Мод отключился")!=std::string::npos,
          "LAN retry failed or disabled local character marked ready");
}
int main()
{
    try { profile(); commands_and_lifecycle(); failure_cleanup(); std::cout<<"Native profile, LAN commands, ownership and failure cleanup tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
