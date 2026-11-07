#pragma once
#include "ghost/network/udp.hpp"
#include "ghost/network/steam.hpp"
#include "ghost/platform/shared_files.hpp"
#include <iphlpapi.h>
#pragma comment(lib,"iphlpapi.lib")

namespace ghost::net
{
inline std::string line(std::string value,std::size_t maximum=360)
{
    try
    {
        auto text=wide(value);
        for (auto& c:text) if (c<32 || c==127) c=L' ';
        if (text.size()>maximum) text.resize(maximum);
        if (!text.empty() && text.back()>=0xd800 && text.back()<=0xdbff) text.pop_back();
        return utf8(text);
    }
    catch (const std::invalid_argument&) { return "Ошибка сетевого компонента"; }
}
class StateLock
{
    HANDLE handle=INVALID_HANDLE_VALUE;
public:
    explicit StateLock(const std::filesystem::path& path)
    {
        handle=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        OVERLAPPED position{};
        if (handle==INVALID_HANDLE_VALUE || !LockFileEx(handle,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,1,0,&position))
        {
            if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); handle=INVALID_HANDLE_VALUE;
            throw std::runtime_error("Сетевой компонент уже запущен. Закройте отдельный Host/Join.");
        }
    }
    ~StateLock() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
    StateLock(const StateLock&)=delete;
    StateLock& operator=(const StateLock&)=delete;
};
inline Json read_local(const std::filesystem::path& path)
{
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return nullptr;
    FILETIME modified{},current{};
    const bool timed=GetFileTime(file,nullptr,nullptr,&modified)!=0;
    GetSystemTimeAsFileTime(&current);
    ULARGE_INTEGER a{},b{}; a.LowPart=current.dwLowDateTime; a.HighPart=current.dwHighDateTime;
    b.LowPart=modified.dwLowDateTime; b.HighPart=modified.dwHighDateTime;
    std::array<char,packet_limit+1> buffer{}; DWORD count{};
    const bool read=ReadFile(file,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr)!=0;
    CloseHandle(file);
    if (!read || !timed || count>packet_limit || a.QuadPart<b.QuadPart || a.QuadPart-b.QuadPart>=20000000ULL) return nullptr;
    return local_state(std::string_view(buffer.data(),count));
}
inline std::string local_addresses(unsigned port)
{
    ULONG bytes=16384;
    std::vector<unsigned char> storage(bytes);
    auto* adapters=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
    auto status=GetAdaptersAddresses(AF_INET,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,nullptr,adapters,&bytes);
    if (status==ERROR_BUFFER_OVERFLOW && bytes<1024*1024)
    { storage.resize(bytes); adapters=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data()); status=GetAdaptersAddresses(AF_INET,0,nullptr,adapters,&bytes); }
    if (status!=NO_ERROR) return {};
    std::set<std::string> values;
    for (auto* adapter=adapters;adapter;adapter=adapter->Next)
        if (adapter->OperStatus==IfOperStatusUp)
            for (auto* address=adapter->FirstUnicastAddress;address;address=address->Next)
                if (address->Address.lpSockaddr && address->Address.lpSockaddr->sa_family==AF_INET)
                {
                    const auto* ip=reinterpret_cast<const sockaddr_in*>(address->Address.lpSockaddr);
                    char text[INET_ADDRSTRLEN]{};
                    if (InetNtopA(AF_INET,const_cast<IN_ADDR*>(&ip->sin_addr),text,sizeof(text)))
                    { std::string value=text; if (!value.starts_with("127.") && !value.starts_with("169.254.")) values.insert(value+":"+std::to_string(port)); }
                }
    std::string result;
    for (const auto& value:values) { if (!result.empty()) result+=", "; result+=value; if (result.size()>120) break; }
    return result;
}
class Session
{
    Winsock winsock;
    SteamApi& steam;
    std::filesystem::path directory;
    std::unique_ptr<StateLock> connection_lock;
    std::unique_ptr<UdpRelay> relay;
    std::unique_ptr<UdpClient> udp;
    std::unique_ptr<SteamRoster> steam_roster;
    std::map<std::uint64_t,std::string> previous_members;
    std::string mode="none",phase="idle",wire_session=random_token(),key,notice,addresses;
    std::string last_command_session;
    std::uint64_t last_command_seq{},wire_seq{},file_seq{},ui_seq{},lobby{};
    double notice_until{},deadline{};
    unsigned lan_port;
    bool creating{};
    Json players=Json::array();
    Json local;
    std::string detail="Создайте сессию или подключитесь к другу.";
    unsigned members{},expected{},live{};
    void read_profile()
    {
        std::string text;
        if (!platform::read_shared(directory/L"profile.json",text) || text.size()>1024) return;
        try
        {
            const auto value=parse_json(text);
            if (value.is_object() && value.contains("version") && value["version"].is_number_integer() && value["version"]==1 &&
                value.contains("name") && value["name"].is_string()) name=clean_name(value["name"].get_ref<const std::string&>());
        }
        catch (const std::exception&) { }
    }
    void save_name(std::string_view value)
    {
        const auto next=clean_name(value);
        if (!platform::write_atomic(directory/L"profile.json",Json({{"version",1},{"name",next}}).dump()+"\n"))
            throw std::runtime_error("Не удалось сохранить ник. Повторите попытку.");
        name=next;
    }
    void begin(bool host,bool via_steam,const std::string& room,const std::string& address,double now)
    {
        if (mode!="none") throw std::invalid_argument("Сначала покиньте текущую сессию.");
        Endpoint endpoint;
        if (!via_steam)
        {
            const auto length=wide(room).size();
            if (length<4 || length>128) throw std::invalid_argument("Код комнаты LAN должен содержать от 4 до 128 символов.");
            if (!host) endpoint=Endpoint::parse(address);
        }
        std::uint64_t target{};
        if (via_steam && !host)
        {
            const auto [end,error]=std::from_chars(address.data(),address.data()+address.size(),target);
            if (error!=std::errc{} || end!=address.data()+address.size() || !target) throw std::invalid_argument("Введите корректный ID лобби Steam.");
        }
        connection_lock=std::make_unique<StateLock>(directory/L"bridge.lock");
        try
        {
            wire_session=random_token(); wire_seq=0; creating=host; key=room;
            mode=via_steam ? "steam" : "lan"; phase="connecting"; deadline=now+30;
            if (via_steam)
            {
                if (host) { if (key.empty()) key=random_token(32); steam.create(); }
                else steam.join(target);
                detail="Ожидание ответа Steam…";
            }
            else
            {
                if (host)
                {
                    relay=std::make_unique<UdpRelay>(lan_port,key);
                    endpoint=Endpoint::parse("127.0.0.1:"+std::to_string(relay->port()));
                    addresses=local_addresses(relay->port());
                }
                udp=std::make_unique<UdpClient>(endpoint,key);
                detail="Ожидание ответа сервера. Проверьте IP, код комнаты и UDP 47777.";
            }
            notice.clear();
        }
        catch (...) { disconnect(); throw; }
    }
    void steam_step(double now)
    {
        if (phase=="connecting")
        {
            if (now>=deadline) throw std::runtime_error("Steam не ответил. Повторите подключение.");
            if (!lobby)
            {
                const auto result=steam.poll_lobby(); if (!result) return;
                lobby=*result;
            }
            if (creating)
            {
                steam.data(lobby,"ahg_network",network);
                steam.data(lobby,"ahg_room",hmac(key,std::string(network)+":"+std::to_string(lobby)));
                steam.data(lobby,"ahg_key",key);
            }
            else
            {
                const auto marker=steam.data(lobby,"ahg_network");
                if (marker.empty()) return;
                if (marker!=network) throw std::runtime_error("В лобби друга другая версия мода.");
                const auto supplied=steam.data(lobby,"ahg_key"); if (!supplied.empty()) key=supplied;
                if (key.empty() || hmac(key,std::string(network)+":"+std::to_string(lobby))!=steam.data(lobby,"ahg_room"))
                    throw std::runtime_error("Код комнаты Steam не совпадает.");
            }
            steam.member_session(lobby,wire_session);
            if (creating) steam.open(lobby);
            steam_roster=std::make_unique<SteamRoster>(steam.own_id(),lobby,key);
            phase="connected";
        }
        if (steam.data(lobby,"ahg_network")!=network) throw std::runtime_error("Метаданные Steam-лобби изменились. Переподключитесь.");
        const auto sessions=steam.members(lobby);
        if (sessions.size()>7 || sessions.contains(0) || sessions.contains(steam.own_id())) throw std::runtime_error("Некорректный список Steam-лобби");
        for (const auto& [peer,bridge]:previous_members) { (void)bridge; if (!sessions.contains(peer)) steam.close_peer(peer); }
        previous_members=sessions; steam_roster->restrict(sessions);
        const auto payload=encode({{"version",6},{"type","steam-state"},{"network",network},{"lobby",std::to_string(lobby)},
            {"id",std::to_string(steam.own_id())},{"bridge",wire_session},{"seq",++wire_seq},{"name",name},{"state",local}},key);
        for (const auto& [peer,bridge]:sessions) { (void)bridge; steam.send(peer,payload); }
        for (const auto& [peer,data]:steam.receive()) steam_roster->receive(peer,data,sessions,now);
        players=steam_roster->players(now); expected=static_cast<unsigned>(sessions.size()); members=expected+1;
    }
    void connection_step(double now)
    {
        local=read_local(directory/L"local.tsv");
        if (mode=="steam") steam_step(now);
        if (udp)
        {
            if (relay) relay->step(now);
            players=udp->step(local,name,now);
            if (relay) relay->step(now);
            phase=udp->connected(now) ? "connected" : "waiting";
            expected=static_cast<unsigned>(players.size()); members=phase=="connected" ? expected+1 : 0;
        }
        live=0; for (const auto& peer:players) if (!peer["state"].is_null()) ++live;
        if (phase=="connected")
        {
            detail="Персонажи напарников: "+std::to_string(live)+"/"+std::to_string(expected)+". "+
                (local.is_null() ? "Загрузите сохранение для передачи персонажа." : "Ваш персонаж готов.");
            if (live<expected) detail+=" Ожидание координат напарников.";
        }
        else if (mode=="lan") detail="Ожидание ответа сервера. Проверьте IP, код комнаты и доступ к UDP 47777.";
        if (udp && !udp->error.empty()) detail="Сервер отклонил подключение. Проверьте версию мода и код комнаты.";
        if (!addresses.empty()) detail+=" Ваш адрес: "+addresses;
        if (local.is_null())
        {
            std::string state;
            if (platform::read_shared(directory/L"native_status.txt",state) && state.starts_with("disabled:"))
                detail="Мод отключился после ошибки. Обновите мод и перезапустите игру.";
        }
        platform::write_atomic(directory/L"remote.tsv",remote_text(ui_instance,++file_seq,players));
        platform::write_atomic(directory/L"steam_lobby.txt",lobby ? std::to_string(lobby)+"\n" : "");
    }
public:
    const std::string ui_instance=random_token();
    std::string name="Player";
    Session(std::filesystem::path path,SteamApi& api,unsigned port=47777):steam(api),directory(std::move(path)),lan_port(port)
    { std::filesystem::create_directories(directory); read_profile(); }
    ~Session() { disconnect(); }
    void disconnect() noexcept
    {
        const bool owned=connection_lock!=nullptr;
        try { steam.cancel(); } catch (...) { }
        for (const auto& [peer,bridge]:previous_members) { (void)bridge; try { steam.close_peer(peer); } catch (...) {} }
        try { if (lobby) steam.leave(lobby); } catch (...) { }
        lobby=0; relay.reset(); udp.reset(); steam_roster.reset(); previous_members.clear();
        players=Json::array(); local=nullptr; mode="none"; phase="idle";
        members=expected=live=0; addresses.clear(); detail="Создайте сессию или подключитесь к другу.";
        if (owned)
        {
            try { platform::write_atomic(directory/L"remote.tsv",remote_text(ui_instance,++file_seq,players));
                  platform::write_atomic(directory/L"steam_lobby.txt",""); } catch (...) { }
        }
        connection_lock.reset();
    }
    void command(const std::string& verb,const std::string& nick,const std::string& room,const std::string& address,double now)
    {
        if (verb=="set_name") { save_name(nick); notice="Ник сохранён"; notice_until=now+5; return; }
        if (verb=="disconnect") { disconnect(); return; }
        if (verb=="steam_invite") { if (lobby && address==std::to_string(lobby)) return; disconnect(); begin(false,true,room,address,now); return; }
        if (verb!="steam_host" && verb!="steam_join" && verb!="lan_host" && verb!="lan_join") throw std::invalid_argument("Неизвестная команда меню");
        if (mode!="none") throw std::invalid_argument("Сначала покиньте текущую сессию.");
        const auto next=nick.empty() ? name : clean_name(nick);
        begin(verb.ends_with("host"),verb.starts_with("steam"),room,address,now);
        if (next!=name) save_name(next);
    }
    void consume_command(double now)
    {
        std::string text;
        if (!platform::read_shared(directory/L"gui_command.tsv",text) || text.size()>4096) return;
        while (!text.empty() && (text.back()=='\r' || text.back()=='\n')) text.pop_back();
        const auto fields=split(text,'\t'); std::uint64_t seq{};
        if (fields.size()!=7 || fields[0]!="AHGUI1" || !token(fields[1]) || !sequence(fields[2],seq)) return;
        if (fields[1]==last_command_session && seq<=last_command_seq) return;
        last_command_session=fields[1]; last_command_seq=seq;
        for (std::size_t i=3;i<7;++i)
            if (fields[i].size()>1024 || std::any_of(fields[i].begin(),fields[i].end(),[](unsigned char c){return c<32 || c==127;}))
                throw std::invalid_argument("Некорректное поле команды");
        command(std::string(fields[3]),std::string(fields[4]),std::string(fields[5]),std::string(fields[6]),now);
    }
    void publish(double now)
    {
        const auto label=mode=="steam" ? "Steam · " : mode=="lan" ? "LAN · " : "";
        const auto status=phase=="connected" ? "Подключено" : phase=="connecting" ? "Подключение…" : phase=="waiting" ? "Ожидание сервера" : "Нет подключения";
        const auto summary=std::string(label)+status+(phase=="connected" ? " · "+std::to_string(members)+"/8" : "");
        const auto message=notice_until>now ? line(notice,160) : "";
        const auto output="AHUI2\t"+ui_instance+"\t"+std::to_string(++ui_seq)+"\nC\t"+mode+"\t"+phase+"\t"+
            std::to_string(members)+"\t"+std::to_string(live)+"\t"+std::to_string(expected)+"\t"+(local.is_null() ? "0" : "1")+"\t"+std::to_string(lobby)+
            "\nS\t"+summary+"\nD\t"+line(detail)+"\nE\t"+message+"\nN\t"+name+"\nEND\n";
        platform::write_atomic(directory/L"gui_status.tsv",output);
        platform::write_atomic(directory/L"bridge_status.txt",summary+" | "+line(detail)+"\n");
    }
    void step(double now)
    {
        read_profile();
        try { steam.maintenance(); } catch (const std::exception&) { }
        try { consume_command(now); } catch (const std::exception& error) { notice=line(error.what(),160); notice_until=now+8; }
        try { if (mode!="none") connection_step(now); }
        catch (const std::exception& error)
        {
            disconnect(); notice=line(error.what(),160); notice_until=now+8;
            platform::write_atomic(directory/L"native_network.log",std::string(error.what())+"\n");
        }
        publish(now);
    }
};
} // namespace ghost::net
