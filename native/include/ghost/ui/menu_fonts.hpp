#pragma once
#include <cstring>
#include <string>
#include "ghost/engine/unreal_api.hpp"

namespace ghost
{
class MenuFonts
{
    ue::Api& api;
    struct Value
    {
        unsigned char* data;
        int size;
    };
    Value member(Value parent, const wchar_t* type, const wchar_t* name)
    {
        ue::Name wanted;
        api.name_ctor(&wanted, name, 1, nullptr);
        auto* field = api.child_properties(api.require(type));
        for (int i = 0; field && i < 128; ++i, field = api.next_property(field))
        {
            const auto id = api.property_name(field);
            if (id.index != wanted.index || id.number != wanted.number)
                continue;
            const int offset = api.offset(field), size = api.element_size(field);
            if (offset < 0 || size <= 0 || offset + size > parent.size)
                throw std::runtime_error("menu font member layout mismatch");
            return {parent.data + offset, size};
        }
        throw std::runtime_error("menu font member unavailable");
    }
    Value property(ue::Object* object, const wchar_t* name)
    {
        auto* field = object ? api.get_property(object, name) : nullptr;
        if (!field)
            throw std::runtime_error("menu font property unavailable");
        auto* data = static_cast<unsigned char*>(api.property_value(field, object, 0));
        const int size = api.element_size(field);
        if (!data || size <= 0 || size > 4096)
            throw std::runtime_error("invalid menu font property");
        return {data, size};
    }
    void font(Value value, ue::Object* asset)
    {
        const auto object = member(value, L"/Script/SlateCore.SlateFontInfo", L"FontObject");
        const auto face = member(value, L"/Script/SlateCore.SlateFontInfo", L"TypefaceFontName");
        if (object.size != sizeof(asset) || face.size != sizeof(ue::Name))
            throw std::runtime_error("menu font field size mismatch");
        const ue::Name first_face{};
        // Only trivial fields change; shared ownership and each label's size stay intact.
        std::memcpy(object.data, &asset, sizeof(asset));
        std::memcpy(face.data, &first_face, sizeof(first_face));
    }

public:
    explicit MenuFonts(ue::Api& a) : api(a) {}
    void apply(ue::Object* widget)
    {
        auto* asset =
            api.load(L"/Game/Development/UI/Fonts/BlenderPro-Medium_Font.BlenderPro-Medium_Font");
        const auto label = [&](const wchar_t* name)
        { font(property(api.object_property(widget, name), L"Font"), asset); };
        for (auto* name : {L"Title",L"StatusText",L"NoticeText",L"PageTitle",L"SessionDetail",
                           L"PlayersHint",L"PlayersDetail",L"NameNotice",L"SkinTitle",L"SkinHint",
                           L"NameCaption",L"SteamAddressCaption",L"SteamRoomCaption",L"LanAddressCaption",L"LanRoomCaption"})
            label(name);
        for (int id : {1,21,22,23,31,32,33,34,35,36,37,38,39,40,41,51,52,53})
            label((L"LabelAction"+std::to_wstring(id)).c_str());
        for (int i=0;i<7;++i)
        {
            label((L"ItemLabel"+std::to_wstring(i)).c_str());
            label((L"TeleportLabel"+std::to_wstring(i)).c_str());
        }
        for (auto* name : {L"NameInput",L"SteamRoomInput",L"SteamAddressInput",L"LanRoomInput",L"LanAddressInput"})
            font(member(property(api.object_property(widget,name),L"WidgetStyle"),
                        L"/Script/SlateCore.EditableTextBoxStyle",L"Font"),asset);

    }
};
} // namespace ghost
