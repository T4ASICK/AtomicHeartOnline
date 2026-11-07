#pragma once
#include <stdexcept>
#include <string>
#include <array>
#include <vector>
#include <map>
#include "ghost/ui/menu_session.hpp"
#include "ghost/platform/clipboard.hpp"
#include "ghost/visual/ghost_tag.hpp"
#include "ghost/ui/menu_layout.hpp"
#include "ghost/ui/menu_fonts.hpp"

namespace ghost
{
class ModMenu
{
    ue::Api& api;
    ue::Reflection& reflection;
    ue::Weak widget, owner;
    int page{};
    bool lan{}, joining{}, advanced{}, profile_initialized{};
    std::array<std::string, 7> peer_ids{};
    std::string profile_name, form_error;
    double pending_until{};
    double next_layout_check{};
    std::optional<MenuViewport> viewport_layout;
    std::map<std::wstring,std::string> text_cache;
    std::map<std::wstring,bool> visibility_cache, enabled_cache, selected_cache;

    void text(ue::Object* target, const std::string& value,
              const wchar_t* setter=L"/Script/UMG.TextBlock:SetText")
    {
        auto wide = ue::wide(value);
        ue::String string{wide.data(), static_cast<int>(wide.size() + 1),
                          static_cast<int>(wide.size() + 1)};
        ue::Reflection::Call convert(reflection,
                                     L"/Script/Engine.KismetTextLibrary:Conv_StringToText");
        convert.set(L"InString", string)
            .run(api.require(L"/Script/Engine.Default__KismetTextLibrary"));
        try
        {
            ue::Reflection::Call set(reflection, setter);
            set.copy(L"InText", convert, L"ReturnValue");
            set.run(target);
        }
        catch (...)
        {
            convert.destroy(L"ReturnValue");
            throw;
        }
        convert.destroy(L"ReturnValue");
    }
    std::string input(const wchar_t* name)
    {
        auto* object = api.weak_get(&widget);
        ue::Reflection::Call get(reflection, L"/Script/UMG.EditableTextBox:GetText");
        get.run(api.object_property(object, name));
        ue::Reflection::Call convert(reflection,
                                     L"/Script/Engine.KismetTextLibrary:Conv_TextToString");
        bool converted = false;
        std::string result;
        try
        {
            convert.copy(L"InText", get, L"ReturnValue");
            convert.run(api.require(L"/Script/Engine.Default__KismetTextLibrary"));
            converted = true;
            const auto value = convert.get<ue::String>();
            if (value.count > 257 || value.count < 0)
                throw std::invalid_argument("Поле слишком длинное");
            if (value.count > 0 && value.count <= 257 && value.data)
                result =
                    ue::utf8(std::wstring(value.data, static_cast<std::size_t>(value.count - 1)));
        }
        catch (...)
        {
            if (converted)
                convert.destroy(L"ReturnValue");
            get.destroy(L"ReturnValue");
            throw;
        }
        convert.destroy(L"ReturnValue");
        get.destroy(L"ReturnValue");
        if (result.find_first_of("\t\r\n") != result.npos)
            throw std::invalid_argument("Поле не должно содержать табуляцию или перевод строки");
        return result;
    }
    void label(ue::Object* object, const std::wstring& name, const std::string& value)
    {
        const auto found=text_cache.find(name);
        if (found!=text_cache.end() && found->second==value) return;
        text(api.object_property(object,name.c_str()),value);
        text_cache[name]=value;
    }
    void visible(ue::Object* object, const std::wstring& name, bool show)
    {
        const auto found=visibility_cache.find(name);
        if (found!=visibility_cache.end() && found->second==show) return;
        ue::Reflection::Call call(reflection,L"/Script/UMG.Widget:SetVisibility");
        call.set(L"InVisibility",static_cast<unsigned char>(show ? 0 : 1))
            .run(api.object_property(object,name.c_str()));
        visibility_cache[name]=show;
    }
    void enabled(ue::Object* object,const std::wstring& name,bool value)
    {
        const auto found=enabled_cache.find(name);
        if (found!=enabled_cache.end() && found->second==value) return;
        ue::Reflection::Call call(reflection,L"/Script/UMG.Widget:SetIsEnabled");
        call.set(L"bInIsEnabled",value).run(api.object_property(object,name.c_str()));
        enabled_cache[name]=value;
    }
    void selected(ue::Object* object,const std::wstring& name,bool value)
    {
        const auto found=selected_cache.find(name);
        if (found!=selected_cache.end() && found->second==value) return;
        struct Color { float r,g,b,a; };
        ue::Reflection::Call call(reflection,L"/Script/UMG.Button:SetBackgroundColor");
        call.set(L"InBackgroundColor",value ? Color{.55f,.025f,.02f,1} : Color{.025f,.025f,.025f,1})
            .run(api.object_property(object,name.c_str()));
        selected_cache[name]=value;
    }
    void control(ue::Object* object,int id,bool show,bool usable,const std::string& caption,bool active=false)
    {
        const auto suffix=std::to_wstring(id);
        visible(object,L"ActionRow"+suffix,show);
        if (!show) return;
        label(object,L"LabelAction"+suffix,caption);
        enabled(object,L"Action"+suffix,usable);
        selected(object,L"Action"+suffix,active);
    }
    void property(ue::Object* target, const wchar_t* name, bool value)
    {
        ue::Name id;
        api.name_ctor(&id, name, 1, nullptr);
        ue::Reflection::Call set(reflection,
                                 L"/Script/Engine.KismetSystemLibrary:SetBoolPropertyByName");
        set.set(L"Object", target)
            .set(L"PropertyName", id)
            .set(L"Value", value)
            .run(api.require(L"/Script/Engine.Default__KismetSystemLibrary"));
    }
    bool layout(ue::Object* object,ue::Object* controller)
    {
        ue::Reflection::Call viewport(reflection,L"/Script/Engine.PlayerController:GetViewportSize");
        viewport.run(controller);
        ue::Reflection::Call dpi(reflection,L"/Script/UMG.WidgetLayoutLibrary:GetViewportScale");
        dpi.set(L"WorldContextObject",controller).run(api.require(L"/Script/UMG.Default__WidgetLayoutLibrary"));
        const auto value=menu_viewport(static_cast<float>(viewport.get<int>(L"SizeX")),
                                       static_cast<float>(viewport.get<int>(L"SizeY")),dpi.get<float>());
        if (!value) return false;
        if (viewport_layout==value) return true;
        ue::Reflection::Call size(reflection,L"/Script/UMG.UserWidget:SetDesiredSizeInViewport");
        size.set(L"Size",Vec2{value->width,value->height}).run(object);
        ue::Reflection::Call position(reflection,L"/Script/UMG.UserWidget:SetPositionInViewport");
        position.set(L"Position",Vec2{value->left,value->top}).set(L"bRemoveDPIScale",true).run(object);
        viewport_layout=value;
        return true;
    }

public:
    std::string selected_peer, network_command;
    bool invite_requested{};
    ModMenu(ue::Api& a, ue::Reflection& r) : api(a), reflection(r) {}
    bool open() const
    {
        return api.weak_get(&widget) != nullptr;
    }
    void close()
    {
        if (auto* controller = api.weak_get(&owner))
        {
            ue::Reflection::Call mode(reflection,
                                      L"/Script/UMG.WidgetBlueprintLibrary:SetInputMode_GameOnly");
            mode.set(L"PlayerController", controller)
                .run(api.require(L"/Script/UMG.Default__WidgetBlueprintLibrary"));
            property(controller, L"bShowMouseCursor", false);
        }
        owner = {};
        if (auto* object = api.weak_get(&widget))
        {
            ue::Reflection::Call remove(reflection, L"/Script/UMG.Widget:RemoveFromParent");
            remove.run(object);
        }
        widget = {};
        text_cache.clear(); visibility_cache.clear(); enabled_cache.clear(); selected_cache.clear();
        peer_ids={};
        profile_initialized=false;
        viewport_layout.reset(); next_layout_check=0;
        form_error.clear();
    }
    void toggle(ue::Object* controller)
    {
        if (open())
        {
            close();
            return;
        }
        // Do not take focus from an existing game menu, loading or a cutscene.
        ue::Reflection::Call ignored(reflection, L"/Script/Engine.Controller:IsMoveInputIgnored");
        ignored.run(controller);
        ue::Reflection::Call paused(reflection, L"/Script/Engine.GameplayStatics:IsGamePaused");
        paused.set(L"WorldContextObject", controller)
            .run(api.require(L"/Script/Engine.Default__GameplayStatics"));
        if (ignored.get<bool>() || paused.get<bool>())
            return;
        auto* type = api.load(L"/Game/Mods/AHGhostCoopNavigation/WBP_GhostMenu.WBP_GhostMenu_C");
        ue::Reflection::Call create(reflection, L"/Script/UMG.WidgetBlueprintLibrary:Create");
        create.set(L"WorldContextObject", controller)
            .set(L"WidgetType", type)
            .set(L"OwningPlayer", controller)
            .run(api.require(L"/Script/UMG.Default__WidgetBlueprintLibrary"));
        auto* object = create.get<ue::Object*>();
        if (!object)
            throw std::runtime_error("mod menu creation failed");
        widget = api.weak(object);
        owner = api.weak(controller);
        MenuFonts(api).apply(object);
        // Override the gameplay cursor while hovering this menu. Text fields may
        // still request their own text cursor; removing the menu restores gameplay.
        ue::Reflection::Call cursor(reflection, L"/Script/UMG.Widget:SetCursor");
        cursor.set(L"InCursor", static_cast<unsigned char>(1)).run(object); // Default arrow
        ue::Reflection::Call add(reflection, L"/Script/UMG.UserWidget:AddToViewport");
        add.set(L"ZOrder", 500).run(object);
        ue::Reflection::Call align(reflection, L"/Script/UMG.UserWidget:SetAlignmentInViewport");
        align.set(L"Alignment", Vec2{0,0}).run(object);
        if (!layout(object,controller))
            throw std::runtime_error("menu viewport unavailable");
        ue::Reflection::Call mode(reflection,
                                  L"/Script/UMG.WidgetBlueprintLibrary:SetInputMode_UIOnlyEx");
        mode.set(L"PlayerController", controller)
            .set(L"InWidgetToFocus", api.object_property(object, L"Action21"))
            .set(L"InMouseLockMode", static_cast<unsigned char>(0))
            .run(api.require(L"/Script/UMG.Default__WidgetBlueprintLibrary"));
        property(controller, L"bShowMouseCursor", true);
    }
    int update(const MenuSession& session,bool service_ready,const Roster& roster,
               const std::string& world,double now,CharacterModel skin,bool players_visible,
               const std::string& action_notice)
    {
        selected_peer.clear(); network_command.clear(); invite_requested=false;
        auto* object=api.weak_get(&widget);
        if (!object) return 0;
        if (now>=next_layout_check)
        {
            if (auto* controller=api.weak_get(&owner)) layout(object,controller);
            next_layout_check=now+.25;
        }
        if (!profile_initialized || profile_name!=session.name)
        {
            text(api.object_property(object,L"NameInput"),session.name,L"/Script/UMG.EditableTextBox:SetText");
            profile_name=session.name; profile_initialized=true;
        }
        const int request=api.read_property<int>(object,L"Request");
        if (request)
        {
            ue::Name id; api.name_ctor(&id,L"Request",1,nullptr);
            ue::Reflection::Call clear(reflection,L"/Script/Engine.KismetSystemLibrary:SetIntPropertyByName");
            clear.set(L"Object",object).set(L"PropertyName",id).set(L"Value",0)
                .run(api.require(L"/Script/Engine.Default__KismetSystemLibrary"));
        }
        if (request==1) { close(); return 1; }
        const bool active=session.active();
        const bool idle=service_ready && !active && now>=pending_until;
        if (active) lan=session.mode=="lan";
        int result=0;
        const int previous_page=page;
        try
        {
            if (request) form_error.clear();
            if (request>=21 && request<=23) page=request-21;
            if (page==0)
            {
                if (idle && (request==31 || request==32)) lan=request==32;
                if (idle && (request==33 || request==34)) joining=request==34;
                if (idle && !lan && request==35) advanced=!advanced;
                if (idle && request==36)
                {
                    const std::string verb=lan ? (joining ? "lan_join" : "lan_host") :
                                                            (joining ? "steam_join" : "steam_host");
                    const auto room=lan ? input(L"LanRoomInput") : advanced ? input(L"SteamRoomInput") : "";
                    const auto address=joining ? input(lan ? L"LanAddressInput" : L"SteamAddressInput") : "";
                    network_command=verb+"\t"+session.name+"\t"+room+"\t"+address;
                    pending_until=now+1;
                }
                if (service_ready && session.mode=="steam" && session.phase=="connected" && request==37)
                    invite_requested=true;
                if (service_ready && session.mode=="steam" && session.lobby && request==38)
                {
                    if (!platform::copy_clipboard(std::to_wstring(session.lobby)))
                        throw std::invalid_argument("Не удалось скопировать ID. Повторите попытку.");
                    form_error="ID лобби скопирован";
                }
                if (service_ready && active && request==39 && now>=pending_until)
                {
                    network_command="disconnect\t\t\t";
                    pending_until=now+1;
                }
            }
            else if (page==1)
            {
                if (request==41) result=5;
                if (request>=200 && request<=206)
                {
                    if (const auto* peer=menu_row_target(roster,peer_ids,request,world,now))
                    { selected_peer=peer->id; result=6; }
                    else form_error="Напарник сменил карту или его координаты устарели.";
                }
            }
            else if (page==2)
            {
                if (service_ready && request==40) network_command="set_name\t"+input(L"NameInput")+"\t\t";
                if (request>=51 && request<=53) result=request-43; // P-3 / Larisa / Rafik: 8 / 9 / 10.
            }
        }
        catch (const std::invalid_argument& error) { form_error=error.what(); }
        if (page!=previous_page)
        {
            ue::Reflection::Call scroll(reflection,L"/Script/UMG.ScrollBox:ScrollToStart");
            scroll.run(api.object_property(object,L"ContentScroll"));
        }
        label(object,L"StatusText",service_ready ? session.summary :
              session.revision ? "Сервис подключения не отвечает…" : "Запуск сервиса подключения…");
        const auto notice=!form_error.empty() ? form_error : !action_notice.empty() ? action_notice :
                          session.notice.starts_with("Ник сохранён") ? "" : session.notice;
        label(object,L"NoticeText",notice);
        for (int tab=0;tab<3;++tab) selected(object,L"Action"+std::to_wstring(21+tab),tab==page);
        visible(object,L"SessionPanel",page==0);
        visible(object,L"PlayersPanel",page==1);
        visible(object,L"CustomizationPanel",page==2);
        label(object,L"PageTitle",page==0 ? "СЕССИЯ" : page==1 ? "ИГРОКИ" : "КАСТОМИЗАЦИЯ");
        if (page==0)
        {
            control(object,31,true,idle,"Steam",!lan);
            control(object,32,true,idle,"LAN",lan);
            visible(object,L"IntentRow",!active);
            control(object,33,!active,idle,"Создать",!joining);
            control(object,34,!active,idle,"Подключиться",joining);
            visible(object,L"SteamAddressRow",!active && !lan && joining);
            visible(object,L"LanAddressRow",!active && lan && joining);
            visible(object,L"LanRoomRow",!active && lan);
            visible(object,L"SteamRoomRow",!active && !lan && advanced);
            control(object,35,!active && !lan,idle,advanced ? "− Код комнаты (необязательно)" : "+ Код комнаты (необязательно)");
            control(object,36,!active,idle,joining ? "ПОДКЛЮЧИТЬСЯ" : lan ? "СОЗДАТЬ LAN-СЕРВЕР" : "СОЗДАТЬ ЛОББИ");
            const bool steam_connected=session.mode=="steam" && session.phase=="connected";
            control(object,37,steam_connected,service_ready,"Пригласить друга через Steam");
            control(object,38,steam_connected,service_ready,"Скопировать ID лобби");
            control(object,39,active,service_ready && now>=pending_until,"Покинуть сессию");
            const auto detail=active ? session.details+(session.lobby ? "  ID лобби: "+std::to_string(session.lobby) : "") :
                lan ? (joining ? "Введите адрес хоста и общий код комнаты." : "Задайте код комнаты. Передайте другу код и свой IP.") :
                      (joining ? "Введите ID лобби друга или примите приглашение в Steam." : "Создайте лобби, затем пригласите друга через Steam.");
            label(object,L"SessionDetail",detail);
        }
        else if (page==1)
        {
            control(object,41,true,true,players_visible ? "Показывать напарников: ВКЛ" : "Показывать напарников: ВЫКЛ");
            peer_ids={};
            for (std::size_t index=0;index<7;++index)
            {
                const auto suffix=std::to_wstring(index);
                const bool exists=index<roster.players.size();
                visible(object,L"ItemRow"+suffix,exists);
                if (!exists) continue;
                const auto& peer=roster.players[index]; peer_ids[index]=peer.id;
                const bool fresh=menu_teleport_ready(&peer,world,now);
                label(object,L"ItemLabel"+suffix,peer.name+(peer.world!=world ? " · другая карта" :
                      fresh ? " · в игре" : " · ожидание координат"));
                enabled(object,L"Teleport"+suffix,fresh);
            }
            label(object,L"PlayersHint",roster.players.empty() ?
                  (session.expected ? "Напарники подключены. Ожидаем загрузку их персонажей." : "В сессии пока нет напарников.") :
                  "Нажмите «Телепортироваться» справа от нужного напарника.");
            label(object,L"PlayersDetail",session.details);
        }
        else
        {
            control(object,40,true,service_ready,"Сохранить ник");
            label(object,L"NameNotice",session.notice.starts_with("Ник сохранён") ? session.notice : "Ник изменится у всех участников после сохранения.");
            const bool larisa=skin==CharacterModel::Larisa, rafik=skin==CharacterModel::Rafik;
            control(object,51,true,true,!larisa && !rafik ? "П-3 · выбран" : "П-3",!larisa && !rafik);
            control(object,52,true,true,larisa ? "Лариса · выбрана" : "Лариса",larisa);
            control(object,53,true,true,rafik ? "Рафик · выбран" : "Рафик",rafik);
        }
        return result;
    }
};
} // namespace ghost
