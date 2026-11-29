#include "fixtures/network_fixture.hpp"
#include "ghost/platform/menu_service.hpp"
#include <iostream>
#include <thread>
#include <io.h>
#include <fcntl.h>
using namespace network_fixture;

static void tests()
{
    using namespace ghost::net;
    check(hmac("key","The quick brown fox jumps over the lazy dog")=="f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8","HMAC known vector");
    check(valid_state(state()) && local_state(local())["grip"]==state()["grip"],"AHG6 grip and DLC state compatibility");
    check(clean_name("  Советский Рафик  ")=="Советский Рафик","Unicode persistent name");
    auto invalid=state(); invalid["seq"]=true; check(!valid_state(invalid),"Boolean sequence rejected");
    invalid=state(); invalid["weapon"]=ghost::max_weapon_id+1; check(!valid_state(invalid),"Unsupported weapon rejected");
    auto message=Json{{"version",6},{"type","state"},{"id","a"},{"seq",1},{"name","Рафик"},{"state",state()}};
    const auto packet=encode(message,"room");
    check(decode(packet,"room")==message && !decode(packet,"bad"),"Authenticated wire roundtrip");
    Room room;
    check(room.receive(message,"a:1",0).contains("players"),"Room admission");
    check(room.receive(message,"a:1",.1).contains("error"),"Room replay rejected");
    message["seq"]=2; check(room.receive(message,"b:1",.2).contains("error"),"Endpoint spoof rejected");
    for (int i=1;i<8;++i) { message["id"]=std::to_string(i); check(room.receive(message,std::to_string(i),.3).contains("players"),"Eight player admission"); }
    message["id"]="ninth"; check(room.receive(message,"extra",.4).contains("error"),"Ninth player rejected");
    check(room.receive(message,"extra",3).contains("players"),"Timed out peers release capacity");
    Directory temp;
    {
        const auto mod=temp.path/L"worker", directory=mod/L"state";
        ghost::platform::NativeMenuService service;
        service.start(mod);
        const auto wait_for=[&](const std::string& expected)
        {
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while (std::chrono::steady_clock::now()<deadline)
            {
                std::string text;
                if (ghost::platform::read_shared(directory/L"gui_status.tsv",text))
                    if (const auto status=ghost::parse_menu_session(text);status && status->name==expected) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            throw std::runtime_error("Native worker did not publish a complete menu snapshot");
        };
        wait_for("Player");
        bool locked{};
        try { StateLock duplicate(directory/L"gui_service.lock"); } catch (const std::runtime_error&) { locked=true; }
        check(locked,"Native worker owns its single-instance lock");
        ghost::platform::write_atomic(directory/L"gui_command.tsv","AHGUI1\ttest\t1\tset_name\tИмя потока\t\t\n");
        wait_for("Имя потока");
        service.stop();
        { StateLock released(directory/L"gui_service.lock"); }
        service.start(mod); wait_for("Имя потока"); service.stop();
    }
    {
        Winsock winsock; UdpRelay relay(0,"room");
        std::vector<std::unique_ptr<UdpClient>> clients;
        for (int i=0;i<8;++i) clients.push_back(std::make_unique<UdpClient>(Endpoint::parse("127.0.0.1:"+std::to_string(relay.port())),"room"));
        Json peers;
        for (int tick=0;tick<30;++tick)
        {
            const double now=tick*.01; relay.step(now);
            for (auto& client:clients) peers=client->step(state(static_cast<unsigned>(tick+1)),"Игрок",now);
            relay.step(now); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        for (auto& client:clients) { peers=client->step(state(31),"Новый ник",.31); check(peers.size()==7,"Real eight-client UDP roster"); }
    }
}
int wmain(int argc,wchar_t** argv)
{
    try
    {
        if (argc>=2 && std::wstring_view(argv[1])==L"--emit")
        { _setmode(_fileno(stdout),_O_BINARY); std::cout<<ghost::net::encode({{"version",6},{"type","state"},{"id","native"},{"seq",1},{"name","Рафик"},{"state",state()}},"wire-key"); return 0; }
        if (argc>=7 && (std::wstring_view(argv[1])==L"--lan-host" || std::wstring_view(argv[1])==L"--lan-join"))
        {
            const auto path=std::filesystem::path(argv[2]);
            ghost::net::Session session(path,static_cast<unsigned>(std::stoul(argv[3])));
            const bool host=std::wstring_view(argv[1])==L"--lan-host";
            session.command(host ? "lan_host" : "lan_join",ghost::net::utf8(argv[5]),ghost::net::utf8(argv[4]),host ? "" : "127.0.0.1:"+ghost::net::utf8(argv[3]),0);
            const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(std::stoi(argv[6]));
            while (std::chrono::steady_clock::now()<end && !std::filesystem::exists(path/L"harness.stop"))
            { session.step(static_cast<double>(GetTickCount64())/1000); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
            return 0;
        }
        tests(); std::cout<<"Native authenticated wire, menu worker and eight-client UDP tests passed\n"; return 0;
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
