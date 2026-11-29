#include "fixtures/network_fixture.hpp"
#include <iostream>
#include <limits>
using namespace network_fixture;

static void validation()
{
    const auto nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
    const std::vector<std::pair<std::string,Json>> cases={
        {"p",{nan,0,0}},{"p",{1e9,0,0}},{"v",{0,inf,0}},{"v",{0,100001,0}},
        {"yaw",true},{"yaw",inf},{"yaw",36001},{"seq",true},{"seq",0},{"seq",-1},{"seq",1.0},{"seq",1ULL<<53},
        {"world","/Other/Test"},{"world","/Game/bad\nrow"},{"world",std::string("/Game/\xff")},{"session","../bad"},
        {"weapon",-1},{"weapon",ghost::max_weapon_id+1},{"weapon",true},{"weapon",1.0},{"pitch",nan},{"pitch",true},{"pitch",-89.01},{"pitch",89.01},
        {"flags",-1},{"flags",256},{"flags",true},{"ability",-1},{"ability",9},{"ability",1.0},
        {"shot",-1},{"shot",1ULL<<32},{"shot",true},{"shot",1.5},{"action",-1},{"action",1ULL<<32},{"action",true},
        {"skin","/Game/Unsafe"},{"skin",""},{"skin",Json::array()},{"skin",nullptr},{"skin",true},{"extra",0}};
    for (const auto& [field,value]:cases)
    { auto bad=state(); bad[field]=value; check(!valid_state(bad),field.c_str()); }
    const auto baseline=state();
    for (auto it=baseline.begin();it!=baseline.end();++it)
    { auto bad=baseline; bad.erase(it.key()); check(!valid_state(bad),"Missing state field accepted"); }
    for (const auto& bad:{Json(true),Json::object(),Json("bad"),Json::array(),Json{1,2}})
    { auto s=baseline; s["grip"]=bad; check(!valid_state(s),"Invalid grip shape accepted"); }
    for (const auto& [index,value]:std::vector<std::pair<unsigned,Json>>{
        {0,200.01},{2,-200.01},{7,150.01},{9,-150.01},{3,1.002},{6,0},{10,1},{17,-.5},{0,nan},{6,inf},{14,true}})
    { auto s=baseline; s["grip"][index]=value; check(!valid_state(s),"Invalid grip value accepted"); }
    for (const auto* skin:{"runner","story_p3","procedural_p3","larisa","rafik"})
        for (unsigned weapon=0;weapon<=ghost::max_weapon_id;++weapon)
        { auto s=baseline; s["skin"]=skin; s["weapon"]=weapon; check(valid_state(s),"Supported skin or weapon rejected"); }
}
static void wire_and_snapshots()
{
    // Frozen bytes from the released AHG6 wire format; no legacy runtime is loaded.
    const auto golden=read(L"tests/fixtures/ahg6-wire.txt");
    const auto decoded=decode(golden,"wire-key");
    auto expected=request("native"); expected["name"]="Рафик";
    check(decoded && *decoded==expected,"Released AHG6 packet no longer decodes");
    check(!decode(golden,"wrong"),"Wrong room authenticated");
    auto corrupt=golden; corrupt.back()='x'; check(!decode(corrupt,"wire-key"),"Tampered packet authenticated");
    check(!decode(std::string(packet_limit+1,'x'),"room"),"Oversized packet accepted");
    check(!decode("bad","room"),"Truncated signature accepted");
    for (const auto& version:{Json(2),Json(5),Json(6.0),Json(true)})
    { auto old=expected; old["version"]=version; check(!decode(encode(old,"room"),"room"),"Invalid protocol version accepted"); }
    for (const auto* body:{"{\"version\":6,\"seq\":NaN}","{\"version\":6,\"name\":\"\\ud800\"}","{broken"})
        check(!decode(hmac("room",body)+"\n"+body,"room"),"Malformed signed JSON accepted");
    const auto deep=std::string("{\"version\":6,\"x\":")+std::string(20,'[')+"0"+std::string(20,']')+"}";
    check(!decode(hmac("room",deep)+"\n"+deep,"room"),"Unbounded JSON nesting accepted");
    check(local_state(local())==state(),"Native TSV lost combat fields");
    const auto text=local(); const auto fields=ghost::split(text,'\t');
    for (const auto& [column,value]:std::vector<std::pair<unsigned,std::string>>{
        {0,"AHG5"},{11,std::to_string(ghost::max_weapon_id+1)},{12,"nan"},{13,"256"},{14,"9"},{15,"4294967296"},{16,"-1"},
        {15,"1.5"},{17,"2"},{17,"True"},{18,"nan"},{18,"201"},{25,"151"},{24,"0"},{28,"True"},{17,"0"}})
    {
        std::string bad;
        for (unsigned i=0;i<fields.size();++i) { if (i) bad+='\t'; bad+=i==column ? value : std::string(fields[i]); }
        check(local_state(bad).is_null(),"Malformed native TSV accepted");
    }
    check(local_state(text+"\textra").is_null(),"Extra TSV field accepted");
    check(local_state(text.substr(0,text.rfind('\t'))).is_null(),"Missing skin accepted");
    check(remote_text("bridge",1,Json::array())=="AHGR6\tbridge\t1\t0\n","Empty roster format changed");
    auto maximum=state(); maximum["seq"]=(1ULL<<53)-1; maximum["session"]=std::string(64,'s');
    std::string world="/Game/",emoji;
    for (unsigned i=0;i<125;++i) world+="я";
    for (unsigned i=0;i<24;++i) emoji+="🚀";
    maximum["world"]=world; maximum["p"]={1e8,-1e8,1e8}; maximum["v"]={1e5,-1e5,1e5}; maximum["yaw"]=36000;
    maximum["action"]=0xffffffffULL; maximum["grip"]={200,-200,200,.5,.5,.5,.5,150,-150,150,.5,.5,.5,.5,.5,.5,.5,.5};
    check(valid_state(maximum) && clean_name(emoji)==emoji,"Maximum metadata rejected");
    auto players=Json::array();
    for (char i='a';i<'h';++i) players.push_back({{"id",std::string(64,i)},{"name",emoji},{"state",maximum}});
    const auto snapshot=remote_text(std::string(64,'b'),(1ULL<<53)-1,players);
    const auto parsed=ghost::parse_roster(snapshot);
    check(snapshot.size()<=packet_limit && parsed && parsed->players.size()==7,"Maximum seven-peer TSV does not fit native reader");
    const auto roster=Json{{"version",6},{"type","roster"},{"to","native"},{"ack",1},{"players",players}};
    check(decode(encode(roster,"room"),"room")==roster,"Maximum seven-peer wire packet failed");
    players.push_back(players[0]); rejects([&]{remote_text("b",1,players);},"Eighth remote peer accepted");
    players=Json::array({players[0],players[0]}); rejects([&]{remote_text("b",1,players);},"Duplicate peer accepted");
    maximum["world"]=world+"x"; check(!valid_state(maximum),"World byte limit not enforced");
}
int main()
{
    try { validation(); wire_and_snapshots(); std::cout<<"Native AHG6 validation, frozen wire fixture and maximum roster tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
