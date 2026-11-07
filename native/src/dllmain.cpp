#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <exception>
#include <ios>
#include <locale>
#include <stdexcept>
#include <string>
#include <utility>
#include "ghost/core/protocol.hpp"
#include "ghost/core/interpolation.hpp"
#include "ghost/core/retry_backoff.hpp"
#include "ghost/engine/ue4ss_abi.hpp"
#include "ghost/visual/ghost_visual.hpp"
#include "ghost/engine/game_tick.hpp"
#include "ghost/visual/ghost_navigation.hpp"
#include "ghost/visual/ghost_combat_sample.hpp"
#include "ghost/ui/ghost_menu.hpp"

#include "ghost/platform/shared_files.hpp"
#include "ghost/platform/menu_service.hpp"
#include "ghost/platform/steam_overlay.hpp"
#include "ghost/visual/pose_probe.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <map>
#include <set>
#include <sstream>

namespace
{
using Call = ue::Reflection::Call;
using ghost::State;
using ghost::Vec3;
using ghost::platform::read_shared;
using ghost::platform::write_atomic;
namespace fs = std::filesystem;

double clock_seconds()
{
    return static_cast<double>(GetTickCount64()) / 1000.0;
}
double precise_seconds()
{
    static const double frequency = []
    {
        LARGE_INTEGER value;
        QueryPerformanceFrequency(&value);
        return static_cast<double>(value.QuadPart);
    }();
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return static_cast<double>(value.QuadPart) / frequency;
}

enum Command : unsigned
{
    OnlineToggle = 8,
    Teleport = 32,
    MenuToggle = 128
};
class GhostMod final : public RC::CppUserModBase
{
    ue::Api api;
    ue::Reflection reflection{api};
    ghost::CombatSampler combat_sampler{api, reflection};
    ghost::Renderer renderer{api, reflection};
    ghost::Teleporter teleporter{api, reflection};
    ghost::ModMenu menu{api, reflection};
    GameTickHook game_tick;
    ghost::platform::SteamOverlay steam_overlay;
    ghost::platform::NativeMenuService menu_service{steam_overlay};
    std::string renderer_startup;
    fs::path mod_dir, state_dir, log_path, game_dir;
    std::atomic_bool initialized{false}, faulted{false};
    std::atomic_flag ticking = ATOMIC_FLAG_INIT;
    std::atomic<unsigned> commands{};
    ghost::CharacterModel selected_skin{ghost::CharacterModel::ProceduralP3};
    std::atomic<int> skin_to_save{-1};
    std::atomic<double> teleport_requested{};
    std::atomic<DWORD> game_thread{};
    std::atomic<ULONGLONG> tick_heartbeat{};
    std::atomic<double> mean_tick_ms{}, max_tick_ms{}, tick_rate{};
    std::atomic<std::uint64_t> lookups_per_window{};
    double performance_since{}, tick_sum{}, tick_max{};
    std::uint64_t measured_ticks{}, last_lookup_count{};
    std::mutex exchange_mutex;
    ghost::RosterFeed incoming;
    std::string outgoing, status = "waiting for a game-thread tick", last_logged;
    std::uint64_t outgoing_revision{}, written_revision{};
    std::string gui_command, teleport_peer;
    ghost::MenuSession gui_session;
    double gui_seen{};
    std::uint64_t gui_seq{}, gui_revision{}, gui_written{};
    std::string command_session;
    std::uint64_t command_seq{};
    double last_io{}, last_status_io{}, last_command{};
    double last_overlay_check{};
    std::string last_overlay_status;
    double last_frame{}, stable_since{}, last_publish{};
    std::string instance, world_key;
    std::uint64_t world_generation{}, sample_seq{};
    ue::Weak current_world, current_pawn;
    struct Remote
    {
        ghost::Visual visual;
        ghost::Track track;
        std::string session;
        ghost::RetryBackoff visual_retry;
        std::string visual_error;
    };
    std::map<std::string, Remote> remotes;
    bool online_enabled{true};
    ghost::PoseProbe pose_probe;
    std::atomic_bool pose_probe_enabled{};
    std::string pose_probe_pending;
    bool pose_probe_reset{};
    std::string action_message;
    double action_until{};

    void set_status(const std::string& message)
    {
        std::unique_lock lock(exchange_mutex, std::try_to_lock);
        if (lock.owns_lock())
            status = message;
    }
    void publish(const std::string& text)
    {
        std::unique_lock lock(exchange_mutex, std::try_to_lock);
        if (lock.owns_lock())
        {
            outgoing = text;
            ++outgoing_revision;
        }
    }
    struct Fault
    {
        DWORD code{};
        std::uintptr_t instruction{}, address{};
    };
    static int capture_exception(EXCEPTION_POINTERS* info, Fault* fault)
    {
        fault->code = info->ExceptionRecord->ExceptionCode;
        fault->instruction = info->ContextRecord->Rip;
        if (info->ExceptionRecord->NumberParameters > 1)
            fault->address = info->ExceptionRecord->ExceptionInformation[1];
        return EXCEPTION_EXECUTE_HANDLER;
    }
    static DWORD seh_guard(void (*function)(void*), void* context, Fault* fault)
    {
        __try
        {
            function(context);
            return 0;
        }
        __except (capture_exception(GetExceptionInformation(), fault))
        {
            return GetExceptionCode();
        }
    }
    struct Frame
    {
        GhostMod* self;
        ue::Object* context;
        bool engine;
    };
    void frame(ue::Object* context, bool engine = false)
    {
        if (!initialized.load(std::memory_order_acquire) || faulted.load() ||
            ticking.test_and_set())
            return;
        struct Release
        {
            std::atomic_flag& flag;
            ~Release()
            {
                flag.clear();
            }
        } release{ticking};
        DWORD expected = 0;
        game_thread.compare_exchange_strong(expected, GetCurrentThreadId());
        if (game_thread.load() != GetCurrentThreadId())
            return;
        tick_heartbeat = GetTickCount64();
        const double now = clock_seconds();
        if (now - last_frame < 0.008)
            return;
        last_frame = now;
        Frame data{this, context, engine};
        Fault fault;
        const double started = precise_seconds();
        DWORD exception = seh_guard(
            [](void* raw)
            {
                auto& f = *static_cast<Frame*>(raw);
                try
                {
                    auto* viewport = f.engine
                                         ? f.self->api.object_property(f.context, L"GameViewport")
                                         : f.context;
                    f.self->tick(viewport);
                }
                catch (const std::exception& error)
                {
                    try
                    {
                        f.self->menu.close();
                    }
                    catch (...)
                    {
                    }
                    f.self->faulted = true;
                    f.self->set_status(std::string("disabled: ") + error.what());
                    f.self->publish("");
                }
            },
            &data, &fault);
        const double elapsed = (precise_seconds() - started) * 1000.0;
        tick_sum += elapsed;
        tick_max = std::max(tick_max, elapsed);
        ++measured_ticks;
        if (!performance_since)
            performance_since = now;
        if (now - performance_since >= 2.0)
        {
            mean_tick_ms = tick_sum / static_cast<double>(measured_ticks);
            max_tick_ms = tick_max;
            tick_rate = static_cast<double>(measured_ticks) / (now - performance_since);
            lookups_per_window = api.slow_lookups - last_lookup_count;
            last_lookup_count = api.slow_lookups;
            measured_ticks = 0;
            tick_sum = 0;
            tick_max = 0;
            performance_since = now;
        }
        if (exception)
        {
            faulted = true;
            // After a native fault, no more Unreal calls or cleanup attempts in this session.
            MEMORY_BASIC_INFORMATION region{};
            VirtualQuery(reinterpret_cast<void*>(fault.instruction), &region, sizeof(region));
            char code[192];
            sprintf_s(
                code, "native fault 0x%08lX; instruction=%p; module_offset=0x%llX; address=%p",
                exception, reinterpret_cast<void*>(fault.instruction),
                static_cast<unsigned long long>(
                    fault.instruction - reinterpret_cast<std::uintptr_t>(region.AllocationBase)),
                reinterpret_cast<void*>(fault.address));
            set_status(std::string("disabled: ") + code + "; restart required; inspect native.log");
            publish("");
        }
    }
    ue::Object* player(ue::Object* world)
    {
        Call call(reflection, L"/Script/Engine.GameplayStatics:GetPlayerController");
        call.set(L"WorldContextObject", world)
            .set(L"PlayerIndex", 0)
            .run(api.require(L"/Script/Engine.Default__GameplayStatics"));
        return call.get<ue::Object*>();
    }
    void reset_world()
    {
        menu.close();
        for (auto& [id, remote] : remotes)
            renderer.remove(remote.visual);
        remotes.clear();
        world_key.clear();
        current_world = {};
        current_pawn = {};
        ++world_generation;
        publish("");
    }
    State sample(ue::Object* controller, ue::Object* pawn)
    {
        Call position(reflection, L"/Script/Engine.Actor:K2_GetActorLocation");
        position.run(pawn);
        Call rotation(reflection, L"/Script/Engine.Controller:GetControlRotation");
        rotation.run(controller);
        Call velocity(reflection, L"/Script/Engine.Actor:GetVelocity");
        velocity.run(pawn);
        State result;
        result.session = instance + "-" + std::to_string(world_generation);
        result.seq = ++sample_seq;
        result.world = world_key;
        result.skin = selected_skin;
        result.position = position.get<Vec3>();
        if (auto* capsule = api.object_property(pawn, L"CapsuleComponent"))
        {
            Call height(reflection, L"/Script/Engine.CapsuleComponent:GetScaledCapsuleHalfHeight");
            height.run(capsule);
            result.position = character_visual_anchor(result.position, height.get<float>());
        }
        result.velocity = velocity.get<Vec3>();
        result.yaw = rotation.get<ue::Rotation>().yaw;
        result.combat = combat_sampler.sample(pawn, result.yaw, rotation.get<ue::Rotation>().pitch,
                                              clock_seconds());
        return result;
    }
    void render(ghost::Visual& visual, ue::Object* world, const State& state, Vec3 viewer,
                ue::Object* controller)
    {
        if (!visual.ready || !api.weak_get(&visual.actor))
            renderer.create(visual, world, state);
        renderer.update(visual, state, viewer, controller, clock_seconds());
        if (!pose_probe_enabled.load())
            pose_probe.reset();
        else
        {
            try
            {
                if (auto sample = pose_probe.sample(api, reflection, visual, state,
                                                    state.position +
                                                        Vec3{0, 0, renderer.feet_for(visual.model)},
                                                    state.yaw + renderer.yaw_for(visual.model),
                                                    clock_seconds(), world_generation))
                {
                    std::scoped_lock lock(exchange_mutex);
                    pose_probe_pending = std::move(sample->text);
                    pose_probe_reset = pose_probe_reset || sample->first;
                }
            }
            catch (const std::exception& error)
            {
                pose_probe.disable();
                action_message = std::string("pose probe disabled: ") + error.what();
                action_until = clock_seconds() + 8;
            }
        }
    }
    void tick(ue::Object* viewport)
    {
        const double now = clock_seconds();
        ue::Object* world = viewport ? api.get_world(viewport) : nullptr;
        ue::Object* controller = world ? player(world) : nullptr;
        ue::Object* pawn = api.object_property(controller, L"Pawn");
        if (!world || !pawn)
        {
            commands.exchange(0);
            if (!world_key.empty())
                reset_world();
            publish("");
            set_status("ready; waiting for a loaded save and player pawn");
            return;
        }
        if (api.weak_get(&current_world) != world || api.weak_get(&current_pawn) != pawn)
        {
            reset_world();
            current_world = api.weak(world);
            current_pawn = api.weak(pawn);
            world_key = ue::utf8(api.get_name(api.outermost(world)));
            stable_since = now;
        }
        if (now - stable_since < 2.0 || !world_key.starts_with("/Game/") ||
            world_key.find("Menu") != std::string::npos)
        {
            commands.exchange(0);
            set_status("ready; waiting for world to settle: " + world_key);
            return;
        }
        State local = sample(controller, pawn);
        unsigned control = commands.exchange(0);
        try
        {
            if (control & MenuToggle)
                menu.toggle(controller);
            ghost::Roster menu_roster;
            ghost::MenuSession session;
            bool service_ready{};
            {
                std::scoped_lock lock(exchange_mutex);
                if (now - incoming.heartbeat < 2.0)
                    menu_roster = incoming.roster;
                session=gui_session;
                service_ready=session.revision && now-gui_seen<(session.phase=="connecting" ? 35 : 3);
            }
            const auto lobby=session.lobby;
            const int request=menu.update(session,service_ready,menu_roster,world_key,now,
                                          selected_skin,online_enabled,now<action_until ? action_message : "");
            if (!menu.network_command.empty())
            {
                std::scoped_lock lock(exchange_mutex);
                gui_command = "AHGUI1\t" + instance + "\t" + std::to_string(++gui_seq) + "\t" +
                              menu.network_command + "\n";
                ++gui_revision;
            }
            if (menu.invite_requested)
            {
                try
                {
                    steam_overlay.open(mod_dir / L"bridge/runtime/steam/ahg_steam_api64.dll",
                                       lobby);
                    menu.close();
                    action_message = "Открыто приглашение Steam";
                }
                catch (const std::exception& error)
                {
                    action_message = std::string("Steam Overlay: ") + error.what();
                    std::ofstream(log_path, std::ios::app) << action_message << '\n';
                }
                action_until = now + 12;
            }
            switch (request)
            {
            case 8:
            case 9:
            case 10:
            {
                const auto chosen = request == 10 ? ghost::CharacterModel::Rafik
                                    : request == 9 ? ghost::CharacterModel::Larisa
                                                 : ghost::CharacterModel::ProceduralP3;
                if (chosen == selected_skin)
                    break;
                ghost::Visual check;
                auto candidate = local;
                candidate.skin = chosen;
                renderer.create(check, world, candidate);
                renderer.remove(check);
                selected_skin = chosen;
                local.skin = chosen;
                skin_to_save.store(static_cast<int>(chosen));
                last_publish = 0;
                action_message = "Облик выбран. Изменение увидят все участники.";
                action_until = now + 5;
                break;
            }
            case 5:
                control |= OnlineToggle;
                break;
            case 6:
                teleport_peer = menu.selected_peer;
                menu.close();
                teleport_requested = now;
                control |= Teleport;
                break;
            default:
                break;
            }
        }
        catch (const std::exception& error)
        {
            action_message = std::string("menu: ") + error.what();
            action_until = now + 8;
            try
            {
                menu.close();
            }
            catch (...)
            {
            }
        }
        if (control & OnlineToggle)
        {
            online_enabled = !online_enabled;
            for (auto& [id, remote] : remotes)
                remote.visual_retry.reset();
        }

        ghost::Roster roster;
        double seen{};
        {
            std::unique_lock lock(exchange_mutex, std::try_to_lock);
            if (lock.owns_lock())
            {
                roster = incoming.roster;
                seen = incoming.heartbeat;
            }
            else
                return;
        }
        std::set<std::string> present;
        if (online_enabled && now - seen < 2.0)
        {
            for (const auto& state : roster.players)
            {
                if (state.world != world_key || now - state.received_at > 2.0)
                    continue;
                present.insert(state.id);
                auto& remote = remotes[state.id];
                const auto session = roster.session + "/" + state.session;
                if (remote.session != session)
                {
                    renderer.remove(remote.visual);
                    remote.track.clear();
                    remote.session = session;
                    remote.visual_retry.reset();
                    remote.visual_error.clear();
                }
                remote.track.push(state, state.received_at);
            }
        }
        for (auto it = remotes.begin(); it != remotes.end();)
        {
            if (!present.contains(it->first))
            {
                renderer.remove(it->second.visual);
                it = remotes.erase(it);
            }
            else
                ++it;
        }
        if ((control & Teleport) && now - teleport_requested.load() < 0.5)
        {
            try
            {
                std::optional<State> target;
                if (!teleport_peer.empty())
                {
                    auto peer = remotes.find(teleport_peer);
                    if (peer != remotes.end())
                        target = peer->second.track.latest(now);
                }
                else
                    for (const auto& [id, remote] : remotes)
                        if (auto candidate = remote.track.latest(now))
                            if (!target || ghost::length(candidate->position - local.position) <
                                               ghost::length(target->position - local.position))
                                target = *candidate;
                if (teleporter.attempt(pawn, controller, target, local, now, action_message))
                {
                    local = sample(controller, pawn);
                    last_publish = 0;
                }
            }
            catch (const std::exception& error)
            {
                action_message = std::string("teleport rejected: ") + error.what();
            }
            action_until = now + 8;
            teleport_peer.clear();
        }
        if (now - last_publish >= 0.05)
        {
            last_publish = now;
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << std::fixed << std::setprecision(3) << "AHG6\t" << local.session << '\t'
                 << local.seq << '\t' << world_key << '\t' << local.position.x << '\t'
                 << local.position.y << '\t' << local.position.z << '\t' << local.yaw << '\t'
                 << local.velocity.x << '\t' << local.velocity.y << '\t' << local.velocity.z << '\t'
                 << local.combat.weapon << '\t' << local.combat.pitch << '\t' << local.combat.flags
                 << '\t' << local.combat.ability << '\t' << local.combat.shot << '\t'
                 << local.combat.action << '\t' << static_cast<int>(local.combat.calibrated);
            for (float grip_value : local.combat.grip)
                line << '\t' << grip_value;
            line << '\t' << ghost::character_model_name(local.skin) << '\n';
            publish(line.str());
        }
        std::size_t visible{};
        std::string visual_errors;
        for (auto& [id, peer] : remotes)
        {
            if (peer.visual_retry.ready(now))
            {
                try
                {
                    auto remote = peer.track.evaluate(now);
                    if (remote && ghost::length(remote->position - local.position) < 100000)
                    {
                        render(peer.visual, world, *remote, local.position, controller);
                        if (!peer.visual_error.empty())
                            std::ofstream(log_path, std::ios::app)
                                << now << " visual recovered for " << id << '\n';
                        peer.visual_retry.reset();
                        peer.visual_error.clear();
                    }
                    else
                        renderer.remove(peer.visual);
                }
                catch (const std::exception& error)
                {
                    renderer.remove(peer.visual);
                    peer.visual_retry.failed(now);
                    peer.visual_error = error.what();
                    action_message = "visual recovery for " + id + ": " + peer.visual_error +
                                     "; automatic retry scheduled";
                    action_until = now + 8;
                    std::ofstream(log_path, std::ios::app) << now << ' ' << action_message << '\n';
                }
            }
            visible += peer.visual.ready ? 1 : 0;
            if (!peer.visual_error.empty())
                visual_errors += "; visual_retry[" + id + "]=" + peer.visual_error;
            if (!peer.visual.weapon_error.empty())
                visual_errors += "; weapon_error[" + id + "]=" + peer.visual.weapon_error;
            if (!peer.visual.afterimages.error.empty())
                visual_errors += "; afterimage_error[" + id + "]=" + peer.visual.afterimages.error;
        }
        std::string message = "game ready; online=" + std::to_string(online_enabled) +
                              "; remote=" + std::to_string(visible) + "; capacity=8";
        message += "; model=" + std::string(ghost::character_model_name(selected_skin));
        message += "; local_weapon=" + std::to_string(local.combat.weapon) +
                   "; grip=" + std::to_string(local.combat.calibrated);
        if (!combat_sampler.calibration_error.empty())
            message += "; grip_error=" + combat_sampler.calibration_error;
        message += visual_errors + "; world=" + world_key;
        if (now < action_until)
            message += "; " + action_message;
        set_status(message);
    }
    void poll_command(double now)
    {
        std::string line;
        if (!read_shared(state_dir / L"native_command.txt", line))
            return;
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        auto fields = ghost::split(line, '\t');
        std::uint64_t seq{};
        if (fields.size() != 4 || fields[0] != "AHGC2" || !ghost::token(fields[1]) ||
            !ghost::sequence(fields[2], seq))
            return;
        if (fields[1] == command_session && seq <= command_seq)
            return;
        command_session = fields[1];
        command_seq = seq;
        if (now - last_command < 0.35)
            return;
        last_command = now;
        unsigned value = 0;
        if (fields[3] == "online_toggle")
            value = OnlineToggle;
        if (fields[3] == "menu_toggle")
            value = MenuToggle;
        if (fields[3] == "teleport")
        {
            teleport_requested = now;
            value = Teleport;
        }
        commands.fetch_or(value);
    }

public:
    GhostMod()
    {
        ModName = L"AHGhostCoopNative";
        ModVersion = L"0.12.0";
        ModDescription = L"Eight-player LAN and Steam ghosts";
        ModAuthors = L"tchas";
        ModIntendedSDKVersion = L"3.0.1";
        DWORD mode{};
        const auto input = GetStdHandle(STD_INPUT_HANDLE);
        if (GetConsoleMode(input, &mode))
            SetConsoleMode(input, (mode | ENABLE_EXTENDED_FLAGS) & ~ENABLE_QUICK_EDIT_MODE);
        try
        {
            std::wstring path(32768, L'\0');
            const DWORD count =
                GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (!count || count == path.size())
                throw std::runtime_error("game executable path unavailable");
            path.resize(count);
            steam_overlay.initialize(fs::path(path).parent_path() /
                                     L"Mods/AHGhostCoop/bridge/runtime/steam/ahg_steam_api64.dll");
            renderer_startup = "Early Spacewar SDK initialized under a distinct DLL name; AppID " +
                               std::to_string(steam_overlay.application_id());
        }
        catch (const std::exception& error)
        {
            renderer_startup = std::string("Early Spacewar initialization: ") + error.what();
        }
    }
    void on_unreal_init() override
    {
        try
        {
            std::wstring path(32768, L'\0');
            DWORD count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (!count || count == path.size())
                throw std::runtime_error("game executable path unavailable");
            path.resize(count);
            const auto win64 = fs::path(path).parent_path();
            game_dir = win64.parent_path().parent_path().parent_path();
            mod_dir = win64 / L"Mods" / L"AHGhostCoop";
            state_dir = mod_dir / L"state";
            log_path = win64 / L"Mods" / L"AHGhostCoopNative" / L"native.log";
            fs::create_directories(state_dir);
            fs::create_directories(log_path.parent_path());
            std::ofstream(log_path) << "AHGhostCoopNative 0.12.0: concrete GameEngine "
                                       "post-tick, protocol AHG6\n";
            std::ofstream(log_path, std::ios::app) << renderer_startup << '\n';
            try
            {
                steam_overlay.initialize(mod_dir / L"bridge/runtime/steam/ahg_steam_api64.dll");
                std::ofstream(log_path, std::ios::app)
                    << "Real Steam UI context: AppID " << steam_overlay.application_id()
                    << "; Overlay "
                    << (steam_overlay.attached() ? "attached" : "waiting for renderer") << '\n';
            }
            catch (const std::exception& error)
            {
                // Steam is optional; LAN and the local menu must still initialize.
                std::ofstream(log_path, std::ios::app)
                    << "Steam Overlay startup: " << error.what() << '\n';
            }
            write_atomic(state_dir / L"local.tsv", "");
            DeleteFileW((state_dir / L"native_command.txt").c_str());
            DeleteFileW((state_dir / L"remote.tsv").c_str());
            DeleteFileW((state_dir / L"gui_command.tsv").c_str());
            DeleteFileW((state_dir / L"gui_status.tsv").c_str());
            instance =
                std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64());
            auto setting = [&](const wchar_t* name, float fallback)
            {
                wchar_t buffer[64];
                GetPrivateProfileStringW(L"Visual", name, L"", buffer, 64,
                                         (mod_dir / L"settings.ini").c_str());
                if (!*buffer)
                    return fallback;
                wchar_t* end{};
                float value = std::wcstof(buffer, &end);
                return end != buffer && !*end && std::isfinite(value) && std::abs(value) < 1000
                           ? value
                           : fallback;
            };
            wchar_t model_name[64];
            GetPrivateProfileStringW(L"Visual", L"CharacterModel", L"procedural_p3", model_name, 64,
                                     (mod_dir / L"settings.ini").c_str());
            auto model = ghost::character_model(ue::utf8(model_name));
            if (!model)
                throw std::runtime_error("unknown Visual.CharacterModel (use runner, story_p3, "
                                         "procedural_p3, larisa or rafik)");
            selected_skin = *model;
            renderer.feet_offset = setting(L"FeetOffset", -90);
            renderer.mesh_yaw_offset = setting(L"MeshYawOffset", 0);
            renderer.story_feet_offset = setting(L"StoryFeetOffset", -90);
            renderer.story_mesh_yaw_offset = setting(L"StoryMeshYawOffset", 0);
            renderer.procedural_feet_offset = setting(L"ProceduralFeetOffset", -90);
            renderer.procedural_mesh_yaw_offset = setting(L"ProceduralMeshYawOffset", 0);
            renderer.name_height = setting(L"NameHeight", 210);
            api.init();
            game_tick.install(api, this, [](void* self, ue::Object* engine)
                              { static_cast<GhostMod*>(self)->frame(engine, true); });
            std::ofstream(log_path, std::ios::app)
                << "GameEngine::Tick hooked at vtable slot " << game_tick.slot << '\n';
            initialized.store(true, std::memory_order_release);
        }
        catch (const std::exception& error)
        {
            faulted = true;
            set_status(std::string("initialization failed: ") + error.what());
        }
    }
    ~GhostMod() override
    {
        initialized = false;
        game_tick.stop();
    }
    void on_update() override
    {
        if (state_dir.empty())
            return;
        const double now = clock_seconds();
        if (now - last_io < 0.025)
            return;
        last_io = now;
        const int save_skin = skin_to_save.exchange(-1);
        if (save_skin >= 0)
        {
            const auto name = ue::wide(std::string(
                ghost::character_model_name(static_cast<ghost::CharacterModel>(save_skin))));
            if (!WritePrivateProfileStringW(L"Visual", L"CharacterModel", name.c_str(),
                                            (mod_dir / L"settings.ini").c_str()))
            {
                int idle = -1;
                skin_to_save.compare_exchange_strong(idle, save_skin);
                set_status("skin selected, but settings.ini could not be saved");
            }
        }

        try
        {
            if (initialized.load())
                menu_service.start(mod_dir, game_dir);
        }
        catch (const std::exception& error)
        {
            std::scoped_lock lock(exchange_mutex);
            gui_session.notice = std::string("Сервис подключения: ")+error.what();
        }
        poll_command(now);
        if (const auto invited = steam_overlay.poll_invitation())
        {
            std::scoped_lock lock(exchange_mutex);
            gui_command = "AHGUI1\t" + instance + "\t" + std::to_string(++gui_seq) +
                          "\tsteam_invite\t\t\t" + std::to_string(invited) + "\n";
            ++gui_revision;
        }
        if (now - last_overlay_check >= 1.0)
        {
            last_overlay_check = now;
            const std::string report =
                "AppID=" + std::to_string(steam_overlay.application_id()) +
                "; Overlay=" + (steam_overlay.attached() ? "enabled" : "unavailable");
            write_atomic(state_dir / L"steam_overlay_status.txt", report + "\n");
            if (report != last_overlay_status)
            {
                std::ofstream(log_path, std::ios::app) << "Steam UI: " << report << '\n';
                last_overlay_status = report;
            }
        }
        std::string data;
        if (read_shared(state_dir / L"gui_status.tsv", data))
            if (auto session=ghost::parse_menu_session(data))
            {
                std::scoped_lock lock(exchange_mutex);
                if (gui_session.instance!=session->instance || gui_session.revision!=session->revision)
                {
                    gui_session=std::move(*session);
                    gui_seen=now;
                }
            }
        if (read_shared(state_dir / L"remote.tsv", data))
            if (auto roster = ghost::parse_roster(data))
            {
                std::scoped_lock lock(exchange_mutex);
                incoming.push(std::move(*roster), now);
            }
        std::string local, message, gui_pending;
        std::uint64_t gui_pending_revision{};
        std::uint64_t revision{};
        std::string pose_report;
        bool reset_pose_report = false;
        {
            std::scoped_lock lock(exchange_mutex);
            local = outgoing;
            revision = outgoing_revision;
            gui_pending = gui_command;
            gui_pending_revision = gui_revision;
            message = status;
            pose_report = std::move(pose_probe_pending);
            pose_probe_pending.clear();
            reset_pose_report = pose_probe_reset;
            pose_probe_reset = false;
        }
        if (!pose_report.empty())
        {
            std::ofstream file(state_dir / L"native_pose_probe.jsonl",
                               reset_pose_report ? std::ios::trunc : std::ios::app);
            file << pose_report;
        }
        if (revision != written_revision && write_atomic(state_dir / L"local.tsv", local))
            written_revision = revision;
        if (gui_pending_revision != gui_written &&
            write_atomic(state_dir / L"gui_command.tsv", gui_pending))
            gui_written = gui_pending_revision;
        if (now - last_status_io >= 0.5)
        {
            last_status_io = now;
            api.uncached_lookup = GetPrivateProfileIntW(L"Diagnostics", L"UncachedObjectLookup", 0,
                                                        (mod_dir / L"settings.ini").c_str()) != 0;
            pose_probe_enabled = GetPrivateProfileIntW(L"Diagnostics", L"PoseProbe", 0,
                                                       (mod_dir / L"settings.ini").c_str()) != 0;
            std::ostringstream performance;
            performance.imbue(std::locale::classic());
            performance << std::fixed << std::setprecision(3)
                        << "mod_tick_avg_ms=" << mean_tick_ms.load()
                        << "; mod_tick_max_ms=" << max_tick_ms.load()
                        << "; mod_ticks_per_second=" << tick_rate.load()
                        << "; slow_lookups_per_2s=" << lookups_per_window.load()
                        << "; lookup_cache=" << !api.uncached_lookup.load() << '\n';
            write_atomic(state_dir / L"native_performance.txt", performance.str());
            if (!faulted.load() &&
                (!tick_heartbeat.load() || GetTickCount64() - tick_heartbeat.load() > 5000))
                message = "waiting for GameEngine tick; game may be loading or paused";
            write_atomic(state_dir / L"native_status.txt", message + "\n");
            if (message != last_logged)
            {
                std::ofstream log(log_path, std::ios::app);
                log << GetTickCount64() << " " << message << '\n';
                last_logged = message;
            }
        }
    }
};
} // namespace

extern "C" __declspec(dllexport) RC::CppUserModBase* start_mod()
{
    return new GhostMod();
}
extern "C" __declspec(dllexport) void uninstall_mod(RC::CppUserModBase* mod)
{
    delete mod;
}

// The standalone Python companion uses the same scoped SDK routing implementation.
// Loading this DLL alone does not construct GhostMod or access Unreal Engine.
extern "C" __declspec(dllexport) void* ahg_create_steam_client_route(HMODULE sdk, HMODULE client,
                                                                     const wchar_t* path,
                                                                     char* error,
                                                                     std::uint32_t capacity)
{
    try
    {
        if (!path)
            throw std::runtime_error("Missing real Steam client path");
        return new ghost::platform::SteamClientRoute(sdk, client, path);
    }
    catch (const std::exception& exception)
    {
        if (error && capacity)
            std::snprintf(error, capacity, "%s", exception.what());
        return nullptr;
    }
}
extern "C" __declspec(dllexport) void ahg_destroy_steam_client_route(void* route)
{
    delete static_cast<ghost::platform::SteamClientRoute*>(route);
}
