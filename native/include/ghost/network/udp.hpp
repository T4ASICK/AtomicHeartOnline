#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include "ghost/network/roster.hpp"
#include <memory>
#pragma comment(lib,"ws2_32.lib")

namespace ghost::net
{
class Winsock
{
public:
    Winsock() { WSADATA data{}; if (WSAStartup(MAKEWORD(2,2),&data)) throw std::runtime_error("Windows networking unavailable"); }
    ~Winsock() { WSACleanup(); }
};
struct Endpoint
{
    sockaddr_in address{};
    std::string identity() const { return std::to_string(address.sin_addr.s_addr)+":"+std::to_string(address.sin_port); }
    static Endpoint parse(std::string_view value)
    {
        const auto colon=value.rfind(':');
        auto host=std::string(value.substr(0,colon));
        unsigned port=47777;
        if (colon!=value.npos)
        {
            const auto text=value.substr(colon+1);
            const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),port);
            if (error!=std::errc{} || end!=text.data()+text.size()) port=0;
        }
        if (host=="localhost") host="127.0.0.1";
        Endpoint result;
        result.address.sin_family=AF_INET;
        result.address.sin_port=htons(static_cast<u_short>(port));
        if (!port || port>65535 || InetPtonA(AF_INET,host.c_str(),&result.address.sin_addr)!=1)
            throw std::invalid_argument("Введите IPv4-адрес хоста, например 192.168.1.10:47777");
        return result;
    }
};
class UdpSocket
{
    SOCKET handle=INVALID_SOCKET;
public:
    UdpSocket()
    {
        handle=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        u_long nonblocking=1;
        if (handle==INVALID_SOCKET || ioctlsocket(handle,FIONBIO,&nonblocking))
        { if (handle!=INVALID_SOCKET) closesocket(handle); throw std::runtime_error("Could not open UDP socket"); }
    }
    ~UdpSocket() { if (handle!=INVALID_SOCKET) closesocket(handle); }
    UdpSocket(const UdpSocket&)=delete;
    UdpSocket& operator=(const UdpSocket&)=delete;
    void bind_port(unsigned port)
    {
        Endpoint endpoint; endpoint.address.sin_family=AF_INET; endpoint.address.sin_port=htons(static_cast<u_short>(port));
        if (bind(handle,reinterpret_cast<const sockaddr*>(&endpoint.address),sizeof(endpoint.address)))
            throw std::runtime_error("UDP-порт занят. Остановите отдельный сервер или выберите другое подключение.");
    }
    unsigned port() const
    {
        sockaddr_in value{}; int size=sizeof(value);
        if (getsockname(handle,reinterpret_cast<sockaddr*>(&value),&size)) return 0;
        return ntohs(value.sin_port);
    }
    void connect_to(const Endpoint& endpoint)
    { if (connect(handle,reinterpret_cast<const sockaddr*>(&endpoint.address),sizeof(endpoint.address))) throw std::runtime_error("UDP connection failed"); }
    void send(std::string_view data,const Endpoint* endpoint=nullptr)
    {
        if (data.size()>packet_limit) return;
        if (endpoint) sendto(handle,data.data(),static_cast<int>(data.size()),0,reinterpret_cast<const sockaddr*>(&endpoint->address),sizeof(endpoint->address));
        else ::send(handle,data.data(),static_cast<int>(data.size()),0);
    }
    std::optional<std::pair<Endpoint,std::string>> receive()
    {
        Endpoint endpoint; int length=sizeof(endpoint.address);
        std::array<char,packet_limit+1> buffer{};
        const int count=recvfrom(handle,buffer.data(),static_cast<int>(buffer.size()),0,reinterpret_cast<sockaddr*>(&endpoint.address),&length);
        if (count<0 || static_cast<std::size_t>(count)>packet_limit) return {};
        return std::pair{endpoint,std::string(buffer.data(),static_cast<std::size_t>(count))};
    }
};
class UdpRelay
{
    UdpSocket socket;
    Room room;
    std::string key;
public:
    UdpRelay(unsigned port,std::string secret):key(std::move(secret)) { socket.bind_port(port); }
    unsigned port() const { return socket.port(); }
    void step(double now)
    {
        room.expire(now);
        for (int n=0;n<64;++n)
        {
            const auto incoming=socket.receive(); if (!incoming) break;
            const auto message=decode(incoming->second,key,true);
            if (!message || !message->contains("id") || !(*message)["id"].is_string() ||
                !token((*message)["id"].get_ref<const std::string&>()) || !message->contains("seq") ||
                !integer((*message)["seq"],(1ULL<<53)-1,true)) continue;
            auto reply=room.receive(*message,incoming->first.identity(),now);
            reply["version"]=6; reply["type"]="roster"; reply["ack"]=(*message)["seq"]; reply["to"]=(*message)["id"];
            socket.send(encode(reply,key),&incoming->first);
        }
    }
};
class UdpClient
{
    UdpSocket socket;
    std::string key;
    std::uint64_t sequence{},ack{};
    double last_receive=-1e9;
    Json roster=Json::array();
public:
    std::string id=random_token(),error;
    UdpClient(const Endpoint& endpoint,std::string secret):key(std::move(secret)) { socket.connect_to(endpoint); }
    Json step(const Json& state,const std::string& name,double now)
    {
        socket.send(encode({{"version",6},{"type","state"},{"id",id},{"seq",++sequence},{"name",name},{"state",state}},key));
        for (int n=0;n<64;++n)
        {
            const auto incoming=socket.receive(); if (!incoming) break;
            const auto reply=decode(incoming->second,key,true);
            if (!reply || reply->value("type",Json())!="roster" || reply->value("to",Json())!=id ||
                !reply->contains("ack") || !integer((*reply)["ack"],sequence,true) || (*reply)["ack"]<=ack) continue;
            if ((*reply)["version"]!=6) { error="Несовместимая версия сервера"; roster=Json::array(); continue; }
            const auto next=reply->value("players",Json::array());
            try { remote_text(id,1,next); }
            catch (const std::invalid_argument&) { continue; }
            const auto notice=reply->value("error",Json(""));
            if (!notice.is_string() || notice.get_ref<const std::string&>().size()>256) continue;
            ack=(*reply)["ack"].get<std::uint64_t>(); last_receive=now; roster=next;
            error=notice.get<std::string>();
        }
        if (now-last_receive>timeout) roster=Json::array();
        return roster;
    }
    bool connected(double now) const { return now-last_receive<=timeout && error.empty(); }
};
} // namespace ghost::net
