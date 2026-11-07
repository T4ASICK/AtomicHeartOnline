#include "fixtures/network_fixture.hpp"
#include <iostream>
#include <thread>
using namespace network_fixture;

static std::pair<Endpoint,std::string> receive(UdpSocket& socket)
{
    for (unsigned i=0;i<200;++i)
    { if (const auto packet=socket.receive()) return *packet; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    throw std::runtime_error("Loopback packet did not arrive");
}
static void oversized(unsigned port)
{
    const auto target=Endpoint::parse("127.0.0.1:"+std::to_string(port));
    const SOCKET raw=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    check(raw!=INVALID_SOCKET,"Could not create malformed datagram sender");
    const std::string body(60000,'x');
    const int sent=sendto(raw,body.data(),static_cast<int>(body.size()),0,reinterpret_cast<const sockaddr*>(&target.address),sizeof(target.address));
    closesocket(raw); check(sent==static_cast<int>(body.size()),"Could not inject oversized datagram");
}
static void relay_validation()
{
    Winsock winsock; UdpRelay relay(0,"room"); UdpSocket sender;
    const auto target=Endpoint::parse("127.0.0.1:"+std::to_string(relay.port()));
    oversized(relay.port()); relay.step(0);
    for (const auto* body:{"{\"version\":6,\"id\":\"peer\",\"seq\":NaN}","{\"version\":6,\"id\":\"\\ud800\",\"seq\":1}","{broken"})
    { sender.send(hmac("room",body)+"\n"+body,&target); relay.step(.1); }
    auto old=request(); old["version"]=2; sender.send(encode(old,"room"),&target); relay.step(.2);
    const auto mismatch=decode(receive(sender).second,"room");
    check(mismatch && (*mismatch)["version"]==6 && mismatch->contains("error"),"Old protocol did not receive explicit rejection");
    sender.send(encode(request(),"room"),&target); relay.step(.3);
    const auto good=decode(receive(sender).second,"room");
    check(good && !good->contains("error") && (*good)["players"].empty(),"Invalid traffic poisoned native relay admission");
}
static void loss_replay_timeout()
{
    Winsock winsock; UdpSocket server; server.bind_port(0);
    UdpClient client(Endpoint::parse("127.0.0.1:"+std::to_string(server.port())),"room");
    auto peers=client.step(state(),"Player",0);
    auto outbound=receive(server);
    const auto request1=*decode(outbound.second,"room");
    auto reply=Json{{"version",6},{"type","roster"},{"to",request1["id"]},{"ack",request1["seq"]},
        {"players",Json::array({{{"id","peer"},{"name","Peer"},{"state",state()}}})}};
    // No answer leaves the client waiting; the first delayed valid answer connects.
    check(peers.empty() && !client.connected(0),"Unanswered client claimed connection");
    server.send(encode(reply,"room"),&outbound.first);
    peers=client.step(state(),"Player",.1);
    check(peers.size()==1 && client.connected(.1),"Delayed valid reply did not connect");
    auto poison=reply; poison["players"][0]["state"]["p"][0]=999;
    server.send(encode(poison,"room"),&outbound.first);
    peers=client.step(state(),"Player",.2);
    check(peers[0]["state"]["p"][0]==10,"Reordered ACK overwrote current position");
    poison["ack"]=100000;
    server.send(encode(poison,"room"),&outbound.first);
    peers=client.step(state(),"Player",.3);
    check(peers[0]["state"]["p"][0]==10,"Unsent ACK authenticated as a response");
    peers=client.step(state(),"Player",3);
    check(peers.empty() && !client.connected(3),"Reply loss did not clear stale character");
    while (const auto next=server.receive()) outbound=*next;
    const auto latest=*decode(outbound.second,"room"); reply["ack"]=latest["seq"];
    reply["players"][0]["state"]["p"][0]=20;
    server.send(encode(reply,"room"),&outbound.first);
    peers=client.step(state(),"Player",3.1);
    check(peers.size()==1 && peers[0]["state"]["p"][0]==20 && client.connected(3.1),"Client did not recover after reply timeout");
}
static void local_file_limits()
{
    Directory temp; const auto file=temp.path/L"local.tsv";
    check(read_local(file).is_null(),"Missing pawn file accepted");
    for (const auto& bad:std::vector<std::string>{"\xff",std::string(packet_limit+1,'x'),"AHG5\told"})
    { write(file,bad); check(read_local(file).is_null(),"Invalid or oversized local snapshot accepted"); }
    write(file,local()); check(read_local(file)==state(),"Fresh local snapshot rejected");
    for (const std::int64_t offset:{-100000000LL,100000000LL})
    {
        const auto handle=CreateFileW(file.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        check(handle!=INVALID_HANDLE_VALUE,"Could not set fixture timestamp");
        FILETIME now{}; GetSystemTimeAsFileTime(&now); ULARGE_INTEGER stamp{};
        stamp.LowPart=now.dwLowDateTime; stamp.HighPart=now.dwHighDateTime;
        stamp.QuadPart=static_cast<ULONGLONG>(static_cast<std::int64_t>(stamp.QuadPart)+offset);
        const FILETIME modified{stamp.LowPart,stamp.HighPart};
        const bool ok=SetFileTime(handle,nullptr,nullptr,&modified)!=0; CloseHandle(handle);
        check(ok && read_local(file).is_null(),"Stale or future-dated pawn accepted");
    }
}
int main()
{
    try { relay_validation(); loss_replay_timeout(); local_file_limits(); std::cout<<"Native malformed traffic, loss/replay/timeout recovery and local-file limits tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
