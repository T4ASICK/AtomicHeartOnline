#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "ghost/animation/rafik_rig.hpp"
#include "ghost/core/character_model.hpp"

using namespace ghost;
using namespace ghost::gait;
void check(bool value,const char* message)
{ if (!value) throw std::runtime_error(message); }
BonePose read(std::istream& input)
{
    BonePose p;
    if (!(input>>p.p.x>>p.p.y>>p.p.z>>p.q.x>>p.q.y>>p.q.z>>p.q.w))
        throw std::runtime_error("Truncated Rafik fixture");
    return p;
}
int main(int argc,char** argv)
{
    try
    {
        check(character_model("rafik")==CharacterModel::Rafik,"Rafik skin whitelist");
        check(procedural_model(CharacterModel::Rafik),"Rafik must use mechanical animator");
        RafikRig robot;
        Presentation frame{}; CombatState state{};
        robot.apply(rafik_data::driver,frame,state);
        for (const auto& p:robot.pose)
            check(valid_vector(p.p),"Nonfinite Rafik reference pose");
        if (argc==2)
        {
            std::ifstream input(argv[1]);
            int count=0,controls=0;
            check(static_cast<bool>(input>>count>>controls) && count>0 && controls==68,"Invalid differential fixture");
            std::vector<int> indices(static_cast<std::size_t>(controls));
            for (auto& i:indices) check(static_cast<bool>(input>>i) && i>=0 && i<84,"Invalid target index");
            float maximum=0;
            for (int f=0;f<count;++f)
            {
                int visible=0;
                check(static_cast<bool>(input>>frame.weapon_id>>visible>>state.pitch),"Invalid frame header");
                frame.weapon_visible=visible!=0;
                frame.weapon=read(input);
                std::array<BonePose,58> canonical;
                for (auto& p:canonical) p=read(input);
                robot.apply(canonical,frame,state);
                for (const auto i:indices)
                {
                    const auto expected=read(input);
                    const auto error=length(robot.pose[i].p-expected.p);
                    maximum=std::max(maximum,error);
                    if (error>.04f)
                        throw std::runtime_error("Rafik preview/live position differs at frame "+std::to_string(f)+" bone "+std::to_string(i)+" error "+std::to_string(error));
                    const auto& q=robot.pose[i].q; const auto& e=expected.q;
                    check(std::abs(std::abs(q.x*e.x+q.y*e.y+q.z*e.z+q.w*e.w)-1)<.00005f,"Rafik preview/live rotation differs");
                }
                const auto expected=read(input);
                check(length(frame.weapon.p-expected.p)<.04f,"Rafik carrier position differs");
                const auto& q=frame.weapon.q; const auto& e=expected.q;
                check(std::abs(std::abs(q.x*e.x+q.y*e.y+q.z*e.z+q.w*e.w)-1)<.00005f,"Rafik carrier rotation differs");
            }
            std::cout<<"Rafik preview/live differential: "<<count<<" frames, maximum position error "<<maximum<<" cm\n";
        }
        std::cout<<"Rafik skin and mechanical rig tests passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
