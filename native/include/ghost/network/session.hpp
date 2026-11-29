#pragma once
#include "ghost/network/udp.hpp"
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
    std::filesystem::path directory;
    std::unique_ptr<StateLock> connection_lock;
    std::unique_ptr<UdpRelay> relay;
    std::unique_ptr<UdpClient> udp;
    std::string phase="idle",notice,addresses;
    std::string last_command_session;
    std::uint64_t last_command_seq{},file_seq{},ui_seq{};
    double notice_until{};
    unsigned lan_port;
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
    void begin(bool host,const std::string& room,const std::string& address)
    {
        const auto length=wide(room).size();
        if (length<4 || length>128) throw std::invalid_argument("Код комнаты LAN должен содержать от 4 до 128 символов.");
        Endpoint endpoint;
        if (!host) endpoint=Endpoint::parse(address);

        connection_lock=std::make_unique<StateLock>(directory/L"bridge.lock");
        try
        {
            if (host)
            {
                relay=std::make_unique<UdpRelay>(lan_port,room);
                endpoint=Endpoint::parse("127.0.0.1:"+std::to_string(relay->port()));
                addresses=local_addresses(relay->port());
            }
            udp=std::make_unique<UdpClient>(endpoint,room);
            phase="waiting";
            notice.clear();
        }
        catch (...) { disconnect(); throw; }
    }
    void connection_step(double now)
    {
        local=read_local(directory/L"local.tsv");
        if (relay) relay->step(now);
        players=udp->step(local,name,now);
        if (relay) relay->step(now);
        phase=udp->connected(now) ? "connected" : "waiting";
        expected=static_cast<unsigned>(players.size()); members=phase=="connected" ? expected+1 : 0;
        live=0; for (const auto& peer:players) if (!peer["state"].is_null()) ++live;
        if (phase=="connected")
        {
            detail="Персонажи напарников: "+std::to_string(live)+"/"+std::to_string(expected)+". "+
                (local.is_null() ? "Загрузите сохранение для передачи персонажа." : "Ваш персонаж готов.");
            if (live<expected) detail+=" Ожидание координат напарников.";
        }
        else detail="Ожидание ответа сервера. Проверьте IP, код комнаты и доступ к UDP 47777.";
        if (!udp->error.empty()) detail="Сервер отклонил подключение. Проверьте версию мода и код комнаты.";
        if (!addresses.empty()) detail+=" Ваш адрес: "+addresses;
        if (local.is_null())
        {
            std::string state;
            if (platform::read_shared(directory/L"native_status.txt",state) && state.starts_with("disabled:"))
                detail="Мод отключился после ошибки. Обновите мод и перезапустите игру.";
        }
        platform::write_atomic(directory/L"remote.tsv",remote_text(ui_instance,++file_seq,players));
    }
public:
    const std::string ui_instance=random_token();
    std::string name="Player";
    explicit Session(std::filesystem::path path,unsigned port=47777):directory(std::move(path)),lan_port(port)
    { std::filesystem::create_directories(directory); read_profile(); }
    ~Session() { disconnect(); }
    void disconnect() noexcept
    {
        const bool owned=connection_lock!=nullptr;
        udp.reset(); relay.reset();
        players=Json::array(); local=nullptr; phase="idle";
        members=expected=live=0; addresses.clear(); detail="Создайте сессию или подключитесь к другу.";
        if (owned)
        {
            try { platform::write_atomic(directory/L"remote.tsv",remote_text(ui_instance,++file_seq,players)); }
            catch (...) { }
        }
        connection_lock.reset();
    }
    void command(const std::string& verb,const std::string& nick,const std::string& room,const std::string& address,double now)
    {
        if (verb=="set_name") { save_name(nick); notice="Ник сохранён"; notice_until=now+5; return; }
        if (verb=="disconnect") { disconnect(); return; }
        if (verb!="lan_host" && verb!="lan_join") throw std::invalid_argument("Неизвестная команда меню");
        if (udp) throw std::invalid_argument("Сначала покиньте текущую сессию.");
        const auto next=nick.empty() ? name : clean_name(nick);
        begin(verb=="lan_host",room,address);
        try { if (next!=name) save_name(next); }
        catch (...) { disconnect(); throw; }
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
        const auto label=udp ? "LAN · " : "";
        const auto status=phase=="connected" ? "Подключено" : phase=="waiting" ? "Ожидание сервера" : "Нет подключения";
        const auto summary=std::string(label)+status+(phase=="connected" ? " · "+std::to_string(members)+"/8" : "");
        const auto message=notice_until>now ? line(notice,160) : "";
        // AHUI2 retains its last field as zero for compatibility with existing LAN readers.
        const auto output="AHUI2\t"+ui_instance+"\t"+std::to_string(++ui_seq)+"\nC\t"+(udp ? "lan" : "none")+"\t"+phase+"\t"+
            std::to_string(members)+"\t"+std::to_string(live)+"\t"+std::to_string(expected)+"\t"+(local.is_null() ? "0" : "1")+"\t0"+
            "\nS\t"+summary+"\nD\t"+line(detail)+"\nE\t"+message+"\nN\t"+name+"\nEND\n";
        platform::write_atomic(directory/L"gui_status.tsv",output);
        platform::write_atomic(directory/L"bridge_status.txt",summary+" | "+line(detail)+"\n");
    }
    void step(double now)
    {
        read_profile();
        try { consume_command(now); } catch (const std::exception& error) { notice=line(error.what(),160); notice_until=now+8; }
        try { if (udp) connection_step(now); }
        catch (const std::exception& error)
        {
            disconnect(); notice=line(error.what(),160); notice_until=now+8;
            platform::write_atomic(directory/L"native_network.log",std::string(error.what())+"\n");
        }
        publish(now);
    }
};
} // namespace ghost::net
