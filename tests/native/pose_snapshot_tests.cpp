#include "ghost/visual/pose_snapshot.hpp"
#include <iostream>
#include <limits>
#include <memory>
#include "ghost/animation/rafik_reference.hpp"

namespace ue
{
struct Property
{
    Name name;
    int offset{}, size{};
    Property* next{};
};
struct Object
{
    unsigned short size{};
    Property* fields{};
    std::vector<std::unique_ptr<Property>> storage;
    std::function<void(Object*, void*)> call;
};
}

namespace
{
void check(bool result, const char* message)
{
    if (!result)
        throw std::runtime_error(message);
}
std::map<std::wstring, ue::Name> names;
std::map<std::wstring, ue::Object> functions;
void name(ue::Name* result, const wchar_t* text, int, void*)
{
    auto [it, inserted] = names.try_emplace(text, ue::Name{static_cast<unsigned>(names.size() + 1), 0});
    (void)inserted;
    *result = it->second;
}
template <class T> T read(void* data, int offset)
{
    T value;
    std::memcpy(&value, static_cast<char*>(data) + offset, sizeof(T));
    return value;
}
template <class T> void write(void* data, int offset, const T& value)
{
    std::memcpy(static_cast<char*>(data) + offset, &value, sizeof(T));
}
void field(ue::Object& function, const wchar_t* text, int offset, int size)
{
    auto p = std::make_unique<ue::Property>();
    name(&p->name, text, 0, nullptr);
    p->offset = offset;
    p->size = size;
    p->next = function.fields;
    function.fields = p.get();
    function.storage.push_back(std::move(p));
    function.size = static_cast<unsigned short>(std::max<int>(function.size, offset + size));
}
struct Source : ue::Object
{
    // Reproduce the dangerous case: a slave has no own local transforms, but its
    // checked socket getter can return the current pose supplied by its master.
    std::vector<ue::Transform> own_local_pose;
    std::vector<ue::Transform> master_pose;
    int count{2};
    int reads{};
};
struct Target : ue::Object
{
    std::vector<ue::Transform> applied;
};
}

int main()
{
    try
    {
        ue::Api api;
        api.find = [](ue::Object*, ue::Object*, const wchar_t* path, bool) -> ue::Object*
        {
            auto it = functions.find(path);
            return it == functions.end() ? nullptr : &it->second;
        };
        api.name_ctor = name;
        api.has_flags = [](ue::Object*, int) { return false; };
        api.parms_size = [](ue::Object* o) -> unsigned short& { return o->size; };
        api.child_properties = [](ue::Object* o) -> ue::Property*& { return o->fields; };
        api.next_property = [](ue::Property* p) -> ue::Property*& { return p->next; };
        api.property_name = [](ue::Property* p) -> ue::Name& { return p->name; };
        api.offset = [](ue::Property* p) -> int& { return p->offset; };
        api.element_size = [](ue::Property* p) -> int& { return p->size; };
        api.process_event = [](ue::Object* target, ue::Object* function, void* data)
        {
            function->call(target, data);
        };
        auto& count = functions[L"/Script/Engine.SkinnedMeshComponent:GetNumBones"];
        field(count, L"ReturnValue", 0, 4);
        count.call = [](ue::Object* o, void* data) { write(data, 0, static_cast<Source*>(o)->count); };
        auto& bone_name = functions[L"/Script/Engine.SkinnedMeshComponent:GetBoneName"];
        field(bone_name, L"BoneIndex", 0, 4);
        field(bone_name, L"ReturnValue", 4, 8);
        bone_name.call = [](ue::Object*, void* data)
        {
            write(data, 4, ue::Name{static_cast<unsigned>(read<int>(data, 0) + 100), 0});
        };
        auto& socket = functions[L"/Script/Engine.SceneComponent:GetSocketTransform"];
        field(socket, L"InSocketName", 0, 8);
        field(socket, L"TransformSpace", 8, 1);
        field(socket, L"ReturnValue", 16, 48);
        socket.call = [](ue::Object* o, void* data)
        {
            auto& source = *static_cast<Source*>(o);
            check(read<unsigned char>(data, 8) == 2, "capture must request component-space sockets");
            ++source.reads;
            write(data, 16, source.master_pose.at(read<ue::Name>(data, 0).index - 100));
        };
        auto& set = functions[L"/Script/Engine.PoseableMeshComponent:SetBoneTransformByName"];
        field(set, L"BoneName", 0, 8);
        field(set, L"InTransform", 16, 48);
        field(set, L"BoneSpace", 64, 1);
        set.call = [](ue::Object* o, void* data)
        {
            check(read<unsigned char>(data, 64) == 1, "apply must use component-space bones");
            auto& target = *static_cast<Target*>(o);
            check(read<ue::Name>(data, 0).index == 100 + target.applied.size(),
                  "capture must apply parents before children");
            target.applied.push_back(read<ue::Transform>(data, 16));
        };
        ue::Reflection reflection(api);
        Source source;
        source.master_pose.resize(2);
        source.master_pose[0].translation[0] = 17;
        source.master_pose[1].translation[2] = 41;
        Target target;
        ghost::snapshot_component_pose(reflection, &source, &target);
        check(source.own_local_pose.empty() && target.applied.size() == 2,
              "master-pose follower must freeze without accessing its empty local array");
        check(target.applied[0].translation[0] == 17 && target.applied[1].translation[2] == 41,
              "frozen pose must preserve the transforms resolved through the master");
        for (int count_value : {0, 1025})
        {
            source.count = count_value;
            source.reads = 0;
            bool rejected{};
            try { ghost::snapshot_component_pose(reflection, &source, &target); }
            catch (const std::runtime_error&) { rejected = true; }
            check(rejected && source.reads == 0 && target.applied.size() == 2,
                  "invalid bone counts must not read or overwrite a pose");
        }
        source.count = 2;
        source.master_pose[1].translation[0] = std::numeric_limits<float>::quiet_NaN();
        bool rejected{};
        try { ghost::snapshot_component_pose(reflection, &source, &target); }
        catch (const std::runtime_error&) { rejected = true; }
        check(rejected && target.applied.size() == 2,
              "a corrupt capture must leave the previous complete pose untouched");
        // Rafik snapshots use all 84 cached bones, including the tube and piston
        // tips. No live component getter may be invoked on this path.
        Target robot;
        auto cached=ghost::gait::rafik_data::reference;
        std::array<ue::Name,84> robot_names;
        for (std::size_t i=0;i<robot_names.size();++i)
            robot_names[i]={static_cast<unsigned>(100+i),0};
        source.reads=0;
        ghost::apply_cached_component_pose(reflection,&robot,robot_names,cached);
        check(source.reads==0 && robot.applied.size()==84,"Rafik capture must use its complete cached pose");
        for (std::size_t i=0;i<cached.size();++i)
            check(std::abs(robot.applied[i].translation[0]-cached[i].p.x)<.001f &&
                  std::abs(robot.applied[i].translation[2]-cached[i].p.z)<.001f,
                  "Rafik frozen pose differs from the calculated bones");
        const float frozen=robot.applied[83].translation[0];
        cached[83].p.x+=10;
        check(robot.applied[83].translation[0]==frozen,"later animation must not change a frozen copy");
        cached[83].p.z=std::numeric_limits<float>::quiet_NaN();
        rejected=false;
        try { ghost::apply_cached_component_pose(reflection,&robot,robot_names,cached); }
        catch (const std::runtime_error&) { rejected=true; }
        check(rejected && robot.applied.size()==84,"invalid cached tail must not partially overwrite a frozen Rafik");
        std::cout << "Checked master-pose snapshot and failed capture isolation tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
