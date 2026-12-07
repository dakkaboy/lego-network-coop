#define WIN32_LEAN_AND_MEAN
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <psapi.h>
#include <dinput.h>
#include <xinput.h>

#include "local_input_hooks.hpp"
#include "net/local_input.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <span>
#include <string_view>

namespace saga::game {
namespace {

using namespace saga::net;

constexpr std::uintptr_t loading_site = 0x15f4a7;
constexpr std::uintptr_t publish_site = 0x160aa6;
constexpr std::uintptr_t scene_slot = 0x402c54;
constexpr std::uintptr_t keyboard_site = 0x2d5a0d;
constexpr std::uintptr_t state_thunk = 0x340a64;
constexpr std::uintptr_t player_slots = 0x53d7f0;
constexpr std::uintptr_t stud_first = 0x455f38;
constexpr std::uintptr_t stud_second = 0x455f48;
constexpr std::uintptr_t damage_entry = 0x38230;

INIT_ONCE init_once = INIT_ONCE_STATIC_INIT;
std::uintptr_t image_base{};
LocalRole local_role{};
std::atomic<std::uint64_t> host_keyboard{};
bool native_damage_verified{};
bool local_camera_installed{};
constexpr std::uintptr_t native_camera_focus = 0x3f3b14;
constexpr std::array<std::uintptr_t, 2> camera_follow_sites{0xb6d3, 0xb9fa};
alignas(4) volatile LONG camera_focus = -1;
using Damage = int (__cdecl*)(std::uintptr_t, std::uintptr_t, int, unsigned, int, int);
Damage damage_trampoline{};
volatile LONG scene_revision{};
volatile LONG loading_count{};
volatile LONG publish_count{};
volatile LONG published_loading{};

template <typename T>
bool read(std::uintptr_t address, T& result) {
    SIZE_T count{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             &result, sizeof(result), &count) && count == sizeof(result);
}

LONG load_counter(volatile LONG& value) {
    return InterlockedCompareExchange(&value, 0, 0);
}

extern "C" std::uint16_t saga_host_buttons(const std::uint8_t* keys);
extern "C" void saga_apply_remote_input(std::uint8_t* keys, std::uint16_t buttons,
                                         std::int16_t x, std::int16_t y, bool player_two, bool gameplay);
extern "C" std::uint64_t saga_room_key(const char* path);
extern "C" std::uint8_t saga_living_health_update(std::uint8_t current, std::uint8_t desired,
                                                  std::uint8_t maximum, std::uint32_t actor_flags);

constexpr std::uintptr_t current_area = 0x403784;
constexpr std::uintptr_t previous_area = 0x55121c;
constexpr std::uintptr_t requested_stage = 0x551b80;
constexpr std::uintptr_t stages = 0x551b78;
constexpr std::uintptr_t cantina_stage = 0x551b94;
constexpr std::uintptr_t story_stage = 0x479588;
constexpr std::uintptr_t story_started = 0x47b2c0;
constexpr std::uintptr_t story_fade = 0x550780;
constexpr std::uintptr_t free_play = 0x53b2a4;
constexpr std::uintptr_t selected_episode = 0x402af4;
constexpr std::uintptr_t scene_transition = 0x402e14;
constexpr std::uintptr_t begin_story = 0x15c650;

std::uintptr_t stage_record(std::uint32_t target) {
    std::uintptr_t table{};
    std::uint16_t index{};
    if (target >= 0x16d || !read(image_base + stages, table) || !table) return 0;
    const auto record = table + target * 0x130;
    return read(record + 0x62, index) && index == target ? record : 0;
}

std::uint16_t stage_key(std::uintptr_t record) {
    std::uint16_t index{};
    return record && read(record + 0x62, index) && stage_record(index) == record
        ? static_cast<std::uint16_t>(index + 1) : 0;
}

std::optional<std::uint64_t> story_selection(std::uint16_t& episode) {
    std::uint32_t starting{}, mode{}, source{}, target{}, episode_index{}, area{};
    if (!read(image_base + story_started, starting) || starting != 1
        || !read(image_base + free_play, mode) || mode
        || !read(image_base + previous_area, source) || source >= 0x48
        || !read(image_base + current_area, area) || area >= 0x48 || area == source
        || !read(image_base + story_stage, target)
        || !read(image_base + selected_episode, episode_index) || (episode_index >= 6 && episode_index != UINT32_MAX)) return {};
    const auto record = stage_record(target);
    std::uint8_t stage_area{};
    if (!record || !read(record + 0xa3, stage_area) || stage_area != area) return {};
    episode = static_cast<std::uint16_t>(episode_index);
    return (std::uint64_t{source} << 32) | target;
}

bool apply_story(const Packet& request) {
    std::uintptr_t queued{};
    std::uint32_t area{}, starting{};
    float fade{};
    if (!read(image_base + current_area, area) || area != request.scene.room >> 32
        || !read(image_base + story_started, starting) || starting
        || !read(image_base + requested_stage, queued) || queued
        || !read(image_base + story_fade, fade) || fade != 0.0f) return false;
    const auto target = stage_record(static_cast<std::uint32_t>(request.scene.room));
    std::uint8_t target_area{};
    if (!target || !read(target + 0xa3, target_area) || target_area >= 0x48 || target_area == area) return false;
    constexpr std::array<std::uint8_t, 6> signature{0xd9, 0xee, 0x8b, 0x44, 0x24, 0x04};
    std::array<std::uint8_t, signature.size()> raw{};
    if (!read(image_base + begin_story, raw) || raw != signature) return false;
    using BeginStory = void (__cdecl*)(std::uint32_t);
    const auto episode = static_cast<std::uint32_t>(std::bit_cast<std::int16_t>(request.input.buttons));
    std::bit_cast<BeginStory>(image_base + begin_story)(episode);
    *reinterpret_cast<volatile float*>(image_base + story_fade) = 1.0f;
    *reinterpret_cast<volatile std::uint32_t*>(image_base + scene_transition) = 0;
    *reinterpret_cast<volatile std::uintptr_t*>(image_base + requested_stage) = target;
    *reinterpret_cast<volatile std::uint32_t*>(image_base + story_started) = 1;
    OutputDebugStringA("Saga LAN client queued host Story mission");
    return true;
}

void queue_cantina_return() {
    std::uintptr_t queued{}, target{};
    std::uint16_t index{};
    std::array<char, 8> name{};
    constexpr std::array<char, 8> cantina_name{'M', 'a', 'p', '\\', 'M', 'a', 'p', 0};
    if (!read(image_base + requested_stage, queued) || queued
        || !read(image_base + cantina_stage, target) || !target
        || !read(target, name) || name != cantina_name
        || !read(target + 0x62, index) || stage_record(index) != target) return;
    // The game consumes this same stage request when leaving the results menu.
    *reinterpret_cast<volatile std::uintptr_t*>(image_base + requested_stage) = target;
    OutputDebugStringA("Saga LAN client queued host cantina return");
}

NativeScene scene() {
    static NativeScene previous;
    const auto before = load_counter(scene_revision);
    if ((before & 1) != 0) return previous;

    const auto load = load_counter(loading_count);
    const auto published = load_counter(publish_count);
    NativeScene current{static_cast<std::uint32_t>(load), static_cast<std::uint32_t>(published)};
    if (published != 0 && load == load_counter(published_loading)) {
        std::uintptr_t record{};
        std::array<char, 128> path{};
        if (read(image_base + scene_slot, record) && record && read(record + 0x80, path)) {
            std::uintptr_t stage{};
            if (read(record + 0x128, stage)) current.stage = stage_key(stage);
            current.room = saga_room_key(path.data());
            if (current.room) {
                for (auto& c : path) {
                    if (c == '\\') c = '/';
                    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                }
                const std::string_view name(path.data());
                current.hub = name.starts_with("levels/map/");
                current.mission = name.starts_with("levels/episode_") &&
                    name.find("_intro") == name.npos && name.find("_outro") == name.npos;
            }
        }
    }
    if (local_role == LocalRole::host) current.story = story_selection(current.story_episode);
    if (before == load_counter(scene_revision)) previous = current;
    return previous;
}

constexpr std::uintptr_t campaign_slot = 0x55136c;
constexpr std::uintptr_t campaign_storage = 0x46e0f4;
using CampaignTable = std::array<std::uint8_t, 72 * 12>;

extern "C" void saga_read_campaign(const std::uint8_t* table, CampaignProgress* progress);
extern "C" bool saga_merge_campaign(std::uint8_t* table, const CampaignProgress* progress);
static_assert(offsetof(CampaignProgress, tail) == 16);

std::uint8_t* campaign_table() {
    std::uintptr_t ptr{};
    if (!read(image_base + campaign_slot, ptr) || ptr != image_base + campaign_storage) return nullptr;
    return reinterpret_cast<std::uint8_t*>(ptr);
}

std::optional<CampaignProgress> current_campaign() {
    CampaignTable snapshot;
    const auto table = campaign_table();
    if (!table || !read(reinterpret_cast<std::uintptr_t>(table), snapshot)) return {};
    CampaignProgress progress;
    saga_read_campaign(snapshot.data(), &progress);
    return progress;
}

void apply_campaign(const CampaignProgress& progress) {
    if (const auto table = campaign_table(); table && saga_merge_campaign(table, &progress)) {
        OutputDebugStringA("Saga LAN client campaign flags applied");
    }
}

constexpr std::uintptr_t max_health = 0x107e;
constexpr std::uintptr_t health = 0x107f;
using Actors = std::array<std::uintptr_t, 2>;

std::optional<Actors> active_players() {
    constexpr std::array offsets{stud_first, stud_second};
    Actors players{};
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        std::uintptr_t current{};
        if (!read(image_base + player_slots + i * sizeof(players[i]), players[i]) || players[i] == 0
            || !read(players[i] + 0x7fc, current) || current != image_base + offsets[i]) return {};
    }
    return players;
}

constexpr std::uintptr_t character_id = 0x1064;

std::optional<Party> current_party() {
    const auto players = active_players();
    if (!players) return {};
    Party party{};
    for (std::size_t i = 0; i < party.size(); ++i) {
        if (!read((*players)[i] + character_id, party[i]) || party[i] >= 1024) return {};
    }
    return party;
}

bool is_vehicle_area(std::uintptr_t scene_record);

void apply_host_party(const Party& desired) {
    std::uintptr_t scene_record{};
    if (!read(image_base + scene_slot, scene_record) || !scene_record || is_vehicle_area(scene_record)) return;
    constexpr std::uintptr_t swap_character = 0x876a0;
    constexpr std::array<std::uint8_t, 11> signature{0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8, 0x81, 0xec, 0xc4, 1, 0};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + swap_character, bytes) || bytes != signature) return;
    using Swap = int (__cdecl*)(std::uintptr_t, std::uintptr_t, int, int, int);
    const auto swap = std::bit_cast<Swap>(image_base + swap_character);

    for (std::size_t slot = 0; slot < desired.size(); ++slot) {
        const auto players = active_players();
        const auto current = current_party();
        if (!players || !current) return;
        if ((*current)[slot] == desired[slot]) continue;
        std::uintptr_t target{};
        for (std::size_t i = 0; i < 8; ++i) {
            std::uintptr_t candidate{};
            std::uint16_t id{};
            if (!read(image_base + player_slots + i * sizeof(candidate), candidate) || !candidate
                || !read(candidate + character_id, id) || id != desired[slot]) continue;
            if (target) {
                target = 0;
                break;
            }
            target = candidate;
        }
        const auto other = 1 - slot;
        if (!target || (target == (*players)[other] && desired[other] != (*current)[slot])) continue;
        std::uint32_t busy{}, target_busy{};
        std::uint8_t target_flags{}, target_health{};
        if (!read((*players)[slot] + 0xcd0, busy) || busy
            || !read(target + 0xcd0, target_busy) || target_busy
            || !read(target + 0x1fc, target_flags) || !(target_flags & 1)
            || !read(target + health, target_health) || !target_health) continue;
        swap((*players)[slot], target, 0, 0, 1);
    }
}

constexpr std::uintptr_t character_position = 0x5c;
constexpr std::uintptr_t character_heading = 0x58;
constexpr std::uintptr_t reset_character_position = 0x15d720;
constexpr std::uintptr_t rebuild_character_collision = 0x15d2b0;

bool current_pose(std::uintptr_t actor, PlayerPose& pose) {
    std::uint8_t flags{}, health_value{}, blocked{};
    return read(actor + 0x1fc, flags) && (flags & 0x80) &&
        read(actor + health, health_value) && health_value &&
        read(actor + 0x28b, blocked) && !blocked &&
        read(actor + character_position, pose.position) &&
        read(actor + character_heading, pose.heading);
}

std::optional<std::array<PlayerPose, 2>> current_poses() {
    const auto actors = active_players();
    if (!actors) return {};
    std::array<PlayerPose, 2> poses{};
    for (std::size_t slot = 0; slot < poses.size(); ++slot) {
        if (!current_pose((*actors)[slot], poses[slot])) return {};
    }
    return poses;
}

bool is_vehicle_area(std::uintptr_t scene_record) {
    constexpr std::uintptr_t area_table = 0x551354;
    std::uintptr_t stage{}, table{};
    std::uint8_t area{};
    std::uint16_t flags{};
    return read(scene_record + 0x128, stage) && stage_key(stage)
        && read(stage + 0xa3, area) && area < 72
        && read(image_base + area_table, table) && table
        && read(table + area * 0x9c + 0x7a, flags) && (flags & 1);
}

void move_vehicle_toward_host(std::uintptr_t actor, const std::array<float, 3>& error) {
    const auto squared_distance = error[0] * error[0] + error[1] * error[1] + error[2] * error[2];
    if (!std::isfinite(squared_distance) || squared_distance < 0.09f) return;

    // Keep the vehicle's velocity and heading. Translate its current and
    // cached positions together so the native movement step sees no impulse.
    constexpr std::array<std::uintptr_t, 7> offsets{
        character_position, 0x80, 0x8c, 0x98, 0x1b4, 0x1c0, 0x1cc};
    std::array<std::array<float, 3>, offsets.size()> positions{};
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        if (!read(actor + offsets[i], positions[i])) return;
    }
    const auto gain = squared_distance > 16.0f ? 1.0f : 0.5f;
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        for (std::size_t axis = 0; axis < error.size(); ++axis) {
            positions[i][axis] += error[axis] * gain;
        }
        std::memcpy(reinterpret_cast<void*>(actor + offsets[i]), positions[i].data(), sizeof(positions[i]));
    }
}

void apply_poses(const PosePackets& packets, const PlayerState& players) {
    static std::array<std::uint32_t, 2> applied{};
    const auto actors = active_players();
    if (!actors) return;
    std::uintptr_t scene_record{}, collision{};
    if (!read(image_base + scene_slot, scene_record) || !scene_record ||
        !read(scene_record + 0x2ae8, collision) || !collision) return;
    const bool vehicle_area = is_vehicle_area(scene_record);
    constexpr std::array<std::uint8_t, 11> signature{
        0x8b, 0x44, 0x24, 0x08, 0x8b, 0x08, 0x56, 0x8b, 0x74, 0x24, 0x08};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + reset_character_position, bytes) || bytes != signature) return;
    using Reset = void (__cdecl*)(std::uintptr_t, const float*, std::uint16_t, const void*, int);
    const auto reset = std::bit_cast<Reset>(image_base + reset_character_position);
    constexpr std::array<std::uint8_t, 8> collision_signature{
        0x83, 0xec, 0x08, 0x56, 0x8b, 0x74, 0x24, 0x10};
    std::array<std::uint8_t, collision_signature.size()> collision_bytes{};
    if (!read(image_base + rebuild_character_collision, collision_bytes)
        || collision_bytes != collision_signature) return;
    using RebuildCollision = void (__cdecl*)(std::uintptr_t);
    const auto rebuild = std::bit_cast<RebuildCollision>(image_base + rebuild_character_collision);
    for (std::size_t slot = 0; slot < packets.size(); ++slot) {
        const auto& packet = packets[slot];
        if (!packet || packet->input.sequence <= applied[slot]) continue;
        applied[slot] = packet->input.sequence;
        const auto actor = (*actors)[slot];
        const auto host = player_pose(*packet);
        PlayerPose local{};
        if (!current_pose(actor, local)) {
            std::uint8_t local_health{}, maximum{}, action{}, blocked{};
            std::uint32_t flags{};
            const auto restored = players.health[slot];
            // A fall can leave the client idle at zero health after the host has respawned.
            if (!vehicle_area && restored && read(actor + health, local_health) && !local_health
                && read(actor + max_health, maximum) && restored <= maximum
                && read(actor + 0x1fc, flags) && (flags & 0x1081) == 0x1081
                && read(actor + 0x28b, blocked) && (blocked == 0 || blocked == 2)
                && read(actor + 0x7b5, action) && action == 0xff) {
                reset(actor, host.position.data(), host.heading, nullptr, 0);
                rebuild(actor);
                // The fall handler can leave the actor in its blocked death state.
                *reinterpret_cast<volatile std::uint8_t*>(actor + 0x28b) = 0;
                *reinterpret_cast<volatile std::uint8_t*>(actor + health) = restored;
            }
            continue;
        }
        const auto dx = host.position[0] - local.position[0];
        const auto dy = host.position[1] - local.position[1];
        const auto dz = host.position[2] - local.position[2];
        if (vehicle_area) {
            move_vehicle_toward_host(actor, {dx, dy, dz});
            continue;
        }
        const auto horizontal = dx * dx + dz * dz;
        if (!(horizontal > 0.04f && horizontal < 4.0f && std::abs(dy) < 0.1f)) continue;
        reset(actor, host.position.data(), host.heading, nullptr, 0);
        // Native placement initially puts the collision center at the character's feet.
        rebuild(actor);
        OutputDebugStringA("Saga LAN client applied host position");
    }
}

bool __cdecl suppress_local_damage(std::uintptr_t actor, int amount) {
    if (amount <= 0) return false;
    const auto state = remote_state(
        static_cast<std::uint32_t>(load_counter(loading_count)),
        static_cast<std::uint32_t>(load_counter(publish_count)));
    if (!state.players) return false;
    const auto players = active_players();
    if (!players || ((*players)[0] != actor && (*players)[1] != actor)) return false;
    OutputDebugStringA("Saga LAN client local damage suppressed");
    return true;
}

__declspec(naked) void damage_hook() {
    __asm {
        pushfd
        pushad
        mov eax, [esp + 44]
        mov ecx, [esp + 48]
        push ecx
        push eax
        call suppress_local_damage
        add esp, 8
        test al, al
        jnz suppressed
        popad
        popfd
        jmp dword ptr [damage_trampoline]
    suppressed:
        popad
        popfd
        mov eax, 0
        ret
    }
}

std::optional<PlayerState> current_player_state() {
    PlayerState value;
    const auto players = active_players();
    if (!players || !read(image_base + stud_first, value.first)
        || !read(image_base + stud_second, value.second)) return {};
    for (std::size_t i = 0; i < players->size(); ++i) {
        std::uint8_t maximum{};
        const auto actor = (*players)[i];
        if (!read(actor + max_health, maximum) || !read(actor + health, value.health[i])
            || maximum > 127 || value.health[i] > maximum) return {};
    }
    return value;
}

void apply_player_state(PlayerState value, std::uint32_t loading, std::uint32_t publication) {
    static std::array<std::uint16_t, 2> applied_deaths{};
    static std::uint32_t last_loading{}, last_publication{};
    if (last_loading != loading || last_publication != publication) {
        applied_deaths = {};
        last_loading = loading;
        last_publication = publication;
    }
    const auto players = active_players();
    if (!players) return;
    for (std::size_t i = 0; i < players->size(); ++i) {
        std::uint8_t local{}, maximum{};
        std::uint32_t flags{};
        const auto actor = (*players)[i];
        if (!read(actor + health, local) || !read(actor + max_health, maximum)
            || !read(actor + 0x1fc, flags)) continue;
        if (value.deaths[i] > applied_deaths[i]) {
            if (!damage_trampoline || (flags & 0x1001) != 0x1001) continue;
            if (!local) {
                applied_deaths[i] = value.deaths[i];
                continue;
            }
            if (local > maximum) continue;
            std::uint8_t blocked{};
            float immunity{};
            if (!read(actor + 0x28b, blocked) || blocked || !read(actor + 0x1010, immunity)
                || immunity > 0.0f) continue;
            // The game uses this damage form for forced deaths, including its drop and respawn logic.
            const auto damage = damage_trampoline;
            applied_deaths[i] = value.deaths[i];
            damage(0, actor, -1, 0, 0, 1);
            std::uint8_t after{};
            if (read(actor + health, after) && !after) {
                OutputDebugStringA("Saga LAN client native death applied");
            } else {
                OutputDebugStringA("Saga LAN client native death was not observed");
            }
            continue;
        }
        const auto corrected = saga_living_health_update(local, value.health[i], maximum, flags);
        if (!corrected) continue;
        if (corrected < local && damage_trampoline) {
            damage_trampoline(0, actor, local - corrected, 0, 0, 1);
            std::uint8_t after{};
            if (read(actor + health, after) && after < local) {
                OutputDebugStringA("Saga LAN client native damage applied");
            }
            continue;
        }
        *reinterpret_cast<volatile std::uint8_t*>(actor + health) = corrected;
        OutputDebugStringA("Saga LAN client health corrected");
    }

    std::uint32_t first{}, second{};
    if (read(image_base + stud_first, first) && read(image_base + stud_second, second)
        && (first != value.first || second != value.second)) {
        *reinterpret_cast<volatile std::uint32_t*>(image_base + stud_first) = value.first;
        *reinterpret_cast<volatile std::uint32_t*>(image_base + stud_second) = value.second;
        OutputDebugStringA("Saga LAN client studs corrected");
    }
}

Pad controller_pad() {
    const auto original = std::bit_cast<decltype(&XInputGetState)>(image_base + state_thunk);
    XINPUT_STATE state{};
    if (original(0, &state) != ERROR_SUCCESS) return {};
    return {state.Gamepad.wButtons, state.Gamepad.sThumbLX, state.Gamepad.sThumbLY};
}

Pad local_pad() {
    if (local_role == LocalRole::client) return controller_pad();
    const auto value = host_keyboard.load(std::memory_order_relaxed);
    if (GetTickCount64() - (value >> 16) >= 250) return {};
    return {static_cast<std::uint16_t>(value)};
}

void apply_remote_input(std::uint8_t* keys, Pad pad, bool player_two, bool gameplay) {
    saga_apply_remote_input(keys, pad.buttons, pad.x, pad.y, player_two, gameplay);
}

constexpr std::uint32_t force_object_completed = 0x4000;
constexpr std::size_t force_group_size = 64;
constexpr std::size_t force_capacity = force_group_size * ObjectPackets{}.size();

struct ForceRoster {
    std::uint32_t hash{};
    std::array<std::uintptr_t, force_capacity> objects{};
    std::size_t count{};
};

ForceRoster force_roster() {
    ForceRoster roster;
    std::uintptr_t scene{}, stage{}, context{}, types{}, entries{};
    std::uint32_t type{}, count{};
    if (!read(image_base + scene_slot, scene) || !scene
        || !read(scene + 0x128, stage) || !stage_key(stage)
        || !read(scene + 0x2ac8, context) || !context || !read(context, types) || !types
        || !read(image_base + 0x3f8cc4, type) || type != 2
        || !read(types + type * 20 + 4, count) || count > force_capacity
        || !read(types + type * 20 + 12, entries) || !entries) return roster;

    std::uint32_t hash = 2166136261u;
    for (std::size_t index = 0; index < count; ++index) {
        std::uintptr_t object{};
        std::array<std::uint8_t, 16> name{};
        std::uint32_t flags{};
        if (!read(entries + index * 8, object) || !object || !read(object, name)
            || !read(object + 0x74, flags)) return {};
        for (const auto byte : name) {
            hash = (hash ^ byte) * 16777619u;
            if (!byte) break;
        }
        // Type 4 uses the completion block verified in Negotiations.
        hash = (hash ^ flags) * 16777619u;
        if (flags == 4) roster.objects[index] = object;
    }
    roster.count = count;
    roster.hash = hash ? hash : 1;
    return roster;
}

ObjectState current_force_actions() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = force_roster();
    ObjectState state{.roster = roster.hash};
    for (std::size_t index = 0; index < roster.count; ++index) {
        std::uint32_t flags{};
        const auto object = roster.objects[index];
        if (object && read(object + 0xa0, flags) && (flags & force_object_completed)) {
            state.completed[index / force_group_size] |= std::uint64_t{1} << (index % force_group_size);
        }
    }
    return revision == load_counter(scene_revision) ? state : ObjectState{};
}

struct PlacedObjectRoster {
    std::uintptr_t table{};
    std::uint32_t count{};
    std::uint32_t hash{};
};

constexpr std::uintptr_t gizmo_stride = 0x114;
constexpr std::uint32_t gizmo_destroyed = 1;
constexpr std::uint32_t gizmo_breakable = 0x800000;

PlacedObjectRoster gizmo_roster() {
    PlacedObjectRoster roster;
    std::uintptr_t active{}, stage{};
    if (!read(image_base + scene_slot, active) || !active
        || !read(active + 0x128, stage) || !stage_key(stage)
        || !read(active + 0x50c0, roster.count) || roster.count > force_capacity
        || !read(active + 0x50c8, roster.table) || !roster.table) return {};

    std::uint32_t hash = 2166136261u;
    for (std::uint32_t index = 0; index < roster.count; ++index) {
        const auto object = roster.table + index * gizmo_stride;
        std::uintptr_t type{};
        std::array<std::uint8_t, 24> name{};
        std::array<std::uint32_t, 3> origin{};
        if (!read(object + 0xa4, type) || !type || !read(type + 0xd8, name)
            || !read(object + 0x30, origin)) return {};
        for (const auto byte : name) {
            hash = (hash ^ byte) * 16777619u;
            if (!byte) break;
        }
        for (const auto component : origin) hash = (hash ^ component) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

struct AirborneStud {
    std::uintptr_t particle{};
    LONG revision{};
    std::uint32_t sequence{};
    std::uint32_t roster{};
    std::uint16_t key{};
};

SRWLOCK airborne_lock = SRWLOCK_INIT;
std::array<AirborneStud, AirborneStudPackets{}.size()> airborne_studs{};
struct GizmoDebrisSpawn {
    std::uint32_t roster{};
    std::uint16_t index{};
    unsigned ordinal{};
};
thread_local GizmoDebrisSpawn debris_spawn;
constexpr std::uintptr_t stud_land = 0x6cc30;

void __cdecl land_airborne_stud(std::uintptr_t particle) {
    bool use_host_drop{};
    AcquireSRWLockExclusive(&airborne_lock);
    for (auto& record : airborne_studs) {
        if (record.particle == particle) {
            use_host_drop = record.revision == load_counter(scene_revision) && record.sequence != 0;
            record = {};
            break;
        }
    }
    ReleaseSRWLockExclusive(&airborne_lock);
    if (use_host_drop) {
        // The host publishes the grounded pickup separately. Replaying the local landing
        // would create a second pickup at the client's predicted position.
        *reinterpret_cast<std::uint32_t*>(particle + 0x144) &= ~std::uint32_t{1};
        return;
    }
    using Land = void (__cdecl*)(std::uintptr_t);
    std::bit_cast<Land>(image_base + stud_land)(particle);
}

std::uintptr_t __cdecl spawn_airborne_stud(std::uintptr_t effect) {
    using Spawn = std::uintptr_t (__cdecl*)(std::uintptr_t);
    const auto parent = debris_spawn;
    if (parent.roster) ++debris_spawn.ordinal;
    const auto particle = std::bit_cast<Spawn>(image_base + 0x24d270)(effect);
    if (!particle) return particle;
    const auto revision = load_counter(scene_revision);
    AcquireSRWLockExclusive(&airborne_lock);
    for (auto& record : airborne_studs) {
        if (record.particle == particle || record.revision != revision) record = {};
    }
    if (parent.roster && parent.ordinal < 64 && !(revision & 1)) {
        const auto entry = std::ranges::find(airborne_studs, std::uintptr_t{0}, &AirborneStud::particle);
        if (entry != airborne_studs.end()) {
            *entry = {particle, revision, 0, parent.roster, static_cast<std::uint16_t>((parent.index << 6) | parent.ordinal)};
        }
    }
    ReleaseSRWLockExclusive(&airborne_lock);
    return particle;
}

bool airborne_stud_active(std::uintptr_t particle) {
    std::uint8_t flags{};
    std::uintptr_t callback{};
    return read(particle + 0x144, flags) && (flags & 1)
        && read(particle + 0x1c8, callback) && callback == std::bit_cast<std::uintptr_t>(&land_airborne_stud);
}

std::array<std::optional<PlayerPose>, AirborneStudPackets{}.size()> current_airborne_studs() {
    std::array<std::optional<PlayerPose>, AirborneStudPackets{}.size()> samples{};
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return samples;
    AcquireSRWLockShared(&airborne_lock);
    for (std::size_t i = 0; i < airborne_studs.size(); ++i) {
        const auto& record = airborne_studs[i];
        PlayerPose sample{.heading = record.key};
        if (record.particle && record.revision == revision && airborne_stud_active(record.particle)
            && read(record.particle + 0x30, sample.position)) samples[i] = sample;
    }
    ReleaseSRWLockShared(&airborne_lock);
    return revision == load_counter(scene_revision) ? samples : decltype(samples){};
}

std::uint32_t object_packet_roster(const Packet& packet);

void apply_host_airborne_studs(const AirborneStudPackets& packets, const ObjectPackets& broken) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    AcquireSRWLockExclusive(&airborne_lock);
    for (const auto& packet : packets) {
        if (!packet) continue;
        const auto match = std::ranges::find_if(airborne_studs, [&](const AirborneStud& stud) {
            return stud.particle && stud.revision == revision && stud.key == packet->input.buttons;
        });
        if (match == airborne_studs.end() || packet->input.sequence <= match->sequence) continue;
        const auto parent = match->key >> 6;
        const auto& confirmation = broken[parent / force_group_size];
        if (!confirmation || object_packet_roster(*confirmation) != match->roster
            || !(confirmation->scene.room & (std::uint64_t{1} << (parent % force_group_size)))) continue;
        if (airborne_stud_active(match->particle)) {
            const auto sample = player_pose(*packet);
            std::memcpy(reinterpret_cast<void*>(match->particle + 0x30), sample.position.data(), sizeof(sample.position));
            match->sequence = packet->input.sequence;
        }
    }
    ReleaseSRWLockExclusive(&airborne_lock);
}

void __cdecl spawn_gizmo_debris(const float* origin, std::uintptr_t object, int use_offset, int flags, int direction) {
    using Spawn = void (__cdecl*)(const float*, std::uintptr_t, int, int, int);
    const auto spawn = std::bit_cast<Spawn>(image_base + 0x1672d0);
    static LONG roster_revision = -1;
    static PlacedObjectRoster roster;
    const auto revision = load_counter(scene_revision);
    if (!(revision & 1) && (revision != roster_revision || !roster.hash)) {
        roster = gizmo_roster();
        roster_revision = revision;
    }
    if ((revision & 1) || !roster.hash || object < roster.table) {
        spawn(origin, object, use_offset, flags, direction);
        return;
    }
    const auto offset = object - roster.table;
    if (offset % gizmo_stride || offset / gizmo_stride >= roster.count) {
        spawn(origin, object, use_offset, flags, direction);
        return;
    }

    // The native effect consumes both random streams. Keep other gameplay on its original streams.
    auto& random16 = *reinterpret_cast<std::uint32_t*>(image_base + 0x40253c);
    auto& random32 = *reinterpret_cast<std::uint32_t*>(image_base + 0x402538);
    const auto previous16 = random16;
    const auto previous32 = random32;
    const auto seed = (roster.hash ^ static_cast<std::uint32_t>(offset / gizmo_stride)) * 16777619u;
    random16 = seed & 0xffffu;
    random32 = seed;
    const auto previous_spawn = debris_spawn;
    debris_spawn = {roster.hash, static_cast<std::uint16_t>(offset / gizmo_stride), 0};
    spawn(origin, object, use_offset, flags, direction);
    debris_spawn = previous_spawn;
    random16 = previous16;
    random32 = previous32;
}

ObjectState current_gizmo_breaks() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = gizmo_roster();
    ObjectState state{.roster = roster.hash};
    for (std::uint32_t index = 0; index < roster.count; ++index) {
        std::uint32_t flags{};
        if (read(roster.table + index * gizmo_stride + 0x94, flags) && (flags & gizmo_destroyed)) {
            state.completed[index / force_group_size] |= std::uint64_t{1} << (index % force_group_size);
        }
    }
    return revision == load_counter(scene_revision) ? state : ObjectState{};
}

std::uint32_t object_packet_roster(const Packet& packet) {
    return (std::uint32_t(std::bit_cast<std::uint16_t>(packet.input.x)) << 16)
        | std::bit_cast<std::uint16_t>(packet.input.y);
}

constexpr std::uintptr_t lever_stride = 0xa0;
constexpr std::uint16_t lever_completed = 2;

PlacedObjectRoster lever_roster() {
    PlacedObjectRoster roster{};
    std::uintptr_t room{}, stage{};
    if (!read(image_base + scene_slot, room) || !room || !read(room + 0x128, stage) || !stage_key(stage)
        || !read(room + 0x5068, roster.table) || !roster.table
        || !read(room + 0x506c, roster.count) || roster.count > 32) return {};
    std::uint32_t hash = 2166136261u;
    for (std::size_t index = 0; index < roster.count; ++index) {
        const auto lever = roster.table + index * lever_stride;
        std::array<std::uint8_t, 16> name{};
        std::array<std::uint32_t, 3> origin{};
        if (!read(lever + 0x58, name) || !read(lever + 0x68, origin)) return {};
        for (auto byte : name) {
            hash = (hash ^ byte) * 16777619u;
            if (!byte) break;
        }
        for (auto axis : origin) hash = (hash ^ axis) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

ObjectState current_lever_completions() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = lever_roster();
    ObjectState state{.roster = roster.hash};
    for (std::size_t i = 0; i < roster.count; ++i) {
        const auto lever = roster.table + i * lever_stride;
        std::uint16_t flags{};
        float progress{};
        if (read(lever + 0x94, flags) && (flags & lever_completed)
            && read(lever + 0x78, progress) && progress >= 1.0f) {
            state.completed[0] |= std::uint64_t{1} << i;
        }
    }
    return load_counter(scene_revision) == revision ? state : ObjectState{};
}

void apply_host_lever_completions(const ObjectPackets& packets) {
    const auto& packet = packets.front();
    const auto revision = load_counter(scene_revision);
    if (!packet || (revision & 1)) return;
    const auto roster = lever_roster();
    if (!roster.hash || object_packet_roster(*packet) != roster.hash) return;
    auto bits = packet->scene.room;
    while (bits) {
        const auto i = std::countr_zero(bits);
        bits &= bits - 1;
        if (i >= roster.count || revision != load_counter(scene_revision)) break;
        const auto lever = roster.table + i * lever_stride;
        std::uint16_t flags{};
        float progress{};
        if (!read(lever + 0x94, flags) || !read(lever + 0x78, progress)
            || ((flags & lever_completed) && progress >= 1.0f)) continue;
        // Reconstruct the same terminal state used by the native room restore.
        *reinterpret_cast<float*>(lever + 0x78) = 1.0f;
        *reinterpret_cast<std::uint16_t*>(lever + 0x8e) = 0x8000;
        *reinterpret_cast<std::uint16_t*>(lever + 0x94) = flags | lever_completed;
    }
}

constexpr std::uintptr_t build_stride = 0x7c;
constexpr std::uint8_t build_completed = 2;

PlacedObjectRoster build_roster() {
    PlacedObjectRoster roster{};
    std::uintptr_t room{}, stage{}, manager{};
    std::uint16_t count{};
    if (!read(image_base + scene_slot, room) || !room || !read(room + 0x128, stage) || !stage_key(stage)
        || !read(room + 0x46a8, manager) || !manager || !read(manager, roster.table) || !roster.table
        || !read(manager + 4, count) || !count || count > force_capacity) return {};
    roster.count = count;
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < roster.count; ++i) {
        const auto build = roster.table + i * build_stride;
        std::array<std::uint8_t, 16> name{};
        std::array<std::uint32_t, 3> origin{};
        if (!read(build, name) || !read(build + 0x1c, origin)) return {};
        for (auto byte : name) {
            hash = (hash ^ byte) * 16777619u;
            if (!byte) break;
        }
        for (auto axis : origin) hash = (hash ^ axis) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

ObjectState current_build_completions() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = build_roster();
    ObjectState state{.roster = roster.hash};
    for (std::size_t i = 0; i < roster.count; ++i) {
        std::uint8_t status{};
        if (read(roster.table + i * build_stride + 0x6d, status) && status == build_completed) {
            state.completed[i / force_group_size] |= std::uint64_t{1} << (i % force_group_size);
        }
    }
    return load_counter(scene_revision) == revision ? state : ObjectState{};
}

void apply_host_build_completions(const ObjectPackets& packets) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    const auto roster = build_roster();
    if (!roster.hash) return;

    constexpr std::uintptr_t finish_build = 0x190da0;
    constexpr std::array<std::uint8_t, 9> signature{0x55, 0x8b, 0x6c, 0x24, 0x08, 0x85, 0xed, 0x0f, 0x84};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + finish_build, bytes) || bytes != signature) return;
    using FinishBuild = void (__cdecl*)(std::uintptr_t);
    const auto finish = std::bit_cast<FinishBuild>(image_base + finish_build);
    for (std::size_t group = 0; group < packets.size(); ++group) {
        const auto& packet = packets[group];
        if (!packet || object_packet_roster(*packet) != roster.hash) continue;
        auto bits = packet->scene.room;
        while (bits) {
            const auto index = group * force_group_size + std::countr_zero(bits);
            bits &= bits - 1;
            if (revision != load_counter(scene_revision)) return;
            if (index >= roster.count) break;
            const auto build = roster.table + index * build_stride;
            std::uint8_t status{};
            std::uintptr_t pieces{}, target{};
            if (!read(build + 0x6d, status) || status == build_completed
                || !read(build + 0x18, pieces)
                || !read(build + (pieces ? 0x14 : 0x10), target) || !target) continue;
            // Complete the native animation, collision, and script callback together.
            finish(build);
        }
    }
}

constexpr std::uintptr_t push_block_stride = 0xd4;
constexpr std::uint32_t push_block_enabled = 0x40000;
constexpr std::uint32_t push_block_scripted = 0x06000100;

PlacedObjectRoster push_block_roster(std::uintptr_t& room) {
    PlacedObjectRoster roster{};
    std::uintptr_t stage{};
    if (!read(image_base + scene_slot, room) || !room || !read(room + 0x128, stage) || !stage_key(stage)
        || !read(room + 0x46bc, roster.table) || !roster.table
        || !read(room + 0x46c0, roster.count) || !roster.count
        || roster.count > ObjectPackets{}.size()) return {};
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < roster.count; ++i) {
        std::array<std::uint8_t, 16> name{};
        if (!read(roster.table + i * push_block_stride + 0x44, name)) return {};
        for (auto byte : name) hash = (hash ^ byte) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

bool push_block_position(std::uintptr_t block, std::array<float, 3>& position, bool include_locked = false) {
    std::uint32_t flags{};
    std::uintptr_t transform{};
    return read(block + 0xc8, flags)
        && (((flags & push_block_enabled) && !(flags & push_block_scripted))
            || (include_locked && (flags & 0x02000000)))
        && read(block + 0x58, transform) && transform && read(transform, position)
        && std::isfinite(position[0]) && std::isfinite(position[2]);
}

ObjectState current_push_blocks() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    std::uintptr_t room{};
    const auto roster = push_block_roster(room);
    ObjectState state{.roster = roster.hash};
    for (std::size_t i = 0; i < roster.count; ++i) {
        std::array<float, 3> position{};
        if (push_block_position(roster.table + i * push_block_stride, position, true)) {
            const auto x = std::bit_cast<std::uint32_t>(position[0]);
            const auto z = std::bit_cast<std::uint32_t>(position[2]);
            const auto coordinates = (std::uint64_t{x} << 32) | z;
            state.completed[i] = coordinates ? coordinates : 0x80000000u;
        }
    }
    return load_counter(scene_revision) == revision ? state : ObjectState{};
}

void apply_host_push_blocks(const ObjectPackets& packets) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    std::uintptr_t room{};
    const auto roster = push_block_roster(room);
    if (!roster.hash) return;

    constexpr std::uintptr_t move_push_block = 0x1a54b0;
    constexpr std::array<std::uint8_t, 9> signature{0x83, 0xec, 0x1c, 0x8b, 0x44, 0x24, 0x2c, 0xd9, 0x00};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + move_push_block, bytes) || bytes != signature) return;
    using MovePushBlock = void (__cdecl*)(std::uintptr_t, std::uintptr_t, int, const float*);
    const auto move = std::bit_cast<MovePushBlock>(image_base + move_push_block);
    for (std::size_t i = 0; i < roster.count; ++i) {
        if (load_counter(scene_revision) != revision) return;
        const auto& packet = packets[i];
        if (!packet || !packet->scene.room || object_packet_roster(*packet) != roster.hash) continue;
        const auto block = roster.table + i * push_block_stride;
        std::array<float, 3> local{};
        if (!push_block_position(block, local)) continue;
        const auto x = std::bit_cast<float>(static_cast<std::uint32_t>(packet->scene.room >> 32));
        const auto z = std::bit_cast<float>(static_cast<std::uint32_t>(packet->scene.room));
        const std::array delta{x - local[0], 0.0f, z - local[2]};
        const auto error = delta[0] * delta[0] + delta[2] * delta[2];
        if (!(error > 0.0001f && error < 64.0f)) continue;
        // Use the native movement step so linked pieces, collision and sockets follow the block.
        move(room, block, static_cast<int>(i), delta.data());
    }
}

constexpr std::uintptr_t spinner_stride = 0x304;

PlacedObjectRoster spinner_roster() {
    PlacedObjectRoster roster{};
    std::uintptr_t room{}, stage{};
    std::uint8_t count{};
    if (!read(image_base + scene_slot, room) || !room || !read(room + 0x128, stage) || !stage_key(stage)
        || !read(stage + 0xf2, count) || !count || count > ObjectPackets{}.size()
        || !read(room + 0x46e0, roster.table) || !roster.table) return {};
    roster.count = count;
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < roster.count; ++i) {
        const auto spinner = roster.table + i * spinner_stride;
        std::array<std::uint8_t, 16> name{};
        std::array<std::uint32_t, 3> origin{};
        if (!read(spinner + 0x40, name) || !read(spinner + 0x5c, origin)) return {};
        for (auto byte : name) {
            hash = (hash ^ byte) * 16777619u;
            if (!byte) break;
        }
        for (auto axis : origin) hash = (hash ^ axis) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

struct SpinnerSave {
    float progress{};
    std::uint16_t angle{};
    std::uint8_t flags{};
    std::uint8_t reserved{};
};
static_assert(sizeof(SpinnerSave) == 8);

SpinnerSave spinner_save(std::uintptr_t spinner, bool include_disabled = false) {
    std::uintptr_t animation{}, linked{}, track{};
    std::uint32_t mode{}, native_flags{};
    std::uint8_t state{};
    SpinnerSave save{};
    if (!read(spinner + 0x84, native_flags) || (!include_disabled && (native_flags & 0x20))
        || !read(spinner + 0xac, state) || !(state & 1) || !read(spinner + 0x7c, save.angle)
        || !read(spinner + 0x68, animation) || !animation || !read(animation + 0xc, mode)
        || !read(spinner + 0x6c, linked) || !linked) return {};
    // These bits use the same inverted representation as the game's room save.
    save.flags = 1 | ((state & 2) ? 0 : 4) | ((state & 4) ? 0 : 2);
    float first{}, last{}, frame{};
    if (mode == 2) save.progress = 1.0f;
    else if (read(linked + 0x10, track) && track && read(linked + 0x18, first)
        && read(linked + 0x1c, last) && last > first && read(track + 0x4c, frame)
        && std::isfinite(frame)) save.progress = std::clamp((frame - first) / (last - first), 0.0f, 1.0f);
    return save;
}

ObjectState current_spinners() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = spinner_roster();
    ObjectState state{.roster = roster.hash};
    for (std::size_t i = 0; i < roster.count; ++i) {
        const auto save = spinner_save(roster.table + i * spinner_stride);
        if (save.flags) {
            state.completed[i] = (std::uint64_t{1} << 56)
                | (static_cast<std::uint64_t>(save.flags & 6) << 48)
                | (std::uint64_t{save.angle} << 32) | std::bit_cast<std::uint32_t>(save.progress);
        }
    }
    return load_counter(scene_revision) == revision ? state : ObjectState{};
}

void restore_spinner(std::uintptr_t spinner, SpinnerSave save) {
    constexpr std::uintptr_t seek_animation = 0x1a1270;
    constexpr std::uintptr_t finish_animation = 0x1a11f0;
    constexpr std::uintptr_t yaw_matrix = 0x1b4670;
    constexpr std::array<std::uint8_t, 6> animation_entry{0x8b, 0x44, 0x24, 0x04, 0x85, 0xc0};
    constexpr std::array<std::uint8_t, 6> yaw_entry{0x8b, 0x4c, 0x24, 0x08, 0x8d, 0x81};
    std::array<std::uint8_t, 6> bytes{};
    if (!read(image_base + seek_animation, bytes) || bytes != animation_entry
        || !read(image_base + finish_animation, bytes) || bytes != animation_entry
        || !read(image_base + yaw_matrix, bytes) || bytes != yaw_entry) return;

    std::uintptr_t animation{};
    std::uint16_t origin{};
    std::uint8_t state{};
    std::uint32_t flags{};
    std::array<float, 3> pivot{};
    if (!read(spinner + 0x68, animation) || !animation || !read(spinner + 0x82, origin)
        || !read(spinner + 0xac, state) || !read(spinner + 0x84, flags)
        || !read(spinner + 0x5c, pivot)) return;
    // Keep the live object registered. The room-load initializer rebuilds other state that is already in use.
    *reinterpret_cast<std::uint16_t*>(spinner + 0x7c) = save.angle;
    *reinterpret_cast<std::uint16_t*>(spinner + 0x7e) = save.angle;
    *reinterpret_cast<std::uint16_t*>(spinner + 0x80) = save.angle;
    *reinterpret_cast<float*>(spinner + 0x90) = 0.0f;
    *reinterpret_cast<std::uint8_t*>(spinner + 0xac) =
        (state & ~6) | ((save.flags & 4) ? 0 : 2) | ((save.flags & 2) ? 0 : 4);
    *reinterpret_cast<std::uint32_t*>(spinner + 0x84) = flags & ~0x20u;
    using Yaw = void (__cdecl*)(std::uintptr_t, std::uint16_t);
    std::bit_cast<Yaw>(image_base + yaw_matrix)(spinner, static_cast<std::uint16_t>(origin + save.angle));
    std::memcpy(reinterpret_cast<void*>(spinner + 0x30), pivot.data(), sizeof(pivot));
    if (save.progress == 1.0f) {
        using Finish = void (__cdecl*)(std::uintptr_t);
        std::bit_cast<Finish>(image_base + finish_animation)(animation);
    } else {
        using Seek = void (__cdecl*)(std::uintptr_t, float);
        std::bit_cast<Seek>(image_base + seek_animation)(animation, save.progress);
    }
}

void apply_host_spinners(const ObjectPackets& packets) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    const auto roster = spinner_roster();
    if (!roster.hash) return;

    for (std::size_t i = 0; i < roster.count; ++i) {
        if (load_counter(scene_revision) != revision) return;
        const auto& packet = packets[i];
        if (!packet || !packet->scene.room || object_packet_roster(*packet) != roster.hash) continue;
        const auto spinner = roster.table + i * spinner_stride;
        const auto local = spinner_save(spinner, true);
        if (!local.flags) continue;
        const SpinnerSave save{
            std::bit_cast<float>(static_cast<std::uint32_t>(packet->scene.room)),
            static_cast<std::uint16_t>(packet->scene.room >> 32),
            static_cast<std::uint8_t>(1 | ((packet->scene.room >> 48) & 6))
        };
        if (local.angle == save.angle && local.flags == save.flags
            && std::abs(local.progress - save.progress) < 0.0001f) continue;
        restore_spinner(spinner, save);
    }
}

void apply_host_gizmo_breaks(const ObjectPackets& packets) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;

    static LONG roster_revision = -1;
    static PlacedObjectRoster roster;
    if (roster_revision != revision || !roster.hash) {
        roster = gizmo_roster();
        roster_revision = revision;
    }
    if (!roster.hash) return;

    constexpr std::uintptr_t break_gizmo = 0x167800;
    constexpr std::array<std::uint8_t, 12> signature{
        0x83, 0xec, 0x14, 0x55, 0x33, 0xed, 0x56, 0x8b, 0x74, 0x24, 0x20, 0x3b};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + break_gizmo, bytes) || bytes != signature) return;
    using BreakGizmo = int (__cdecl*)(std::uintptr_t, int, int, int, int, int);
    const auto destroy = std::bit_cast<BreakGizmo>(image_base + break_gizmo);

    for (std::size_t group = 0; group < packets.size(); ++group) {
        const auto& packet = packets[group];
        if (!packet || object_packet_roster(*packet) != roster.hash) continue;
        auto bits = packet->scene.room;
        while (bits) {
            const auto index = group * force_group_size + std::countr_zero(bits);
            bits &= bits - 1;
            if (index >= roster.count || revision != load_counter(scene_revision)) break;
            const auto object = roster.table + index * gizmo_stride;
            std::uint32_t flags{};
            if (read(object + 0x94, flags) && (flags & gizmo_breakable) && !(flags & gizmo_destroyed)) {
                // Use the game's scripted destruction call with no local damage source.
                destroy(object, 1, -1, -1, 0, 1);
            }
        }
    }
}

constexpr std::uintptr_t pickup_stride = 0x2c;
constexpr std::uint8_t pickup_collected = 8;

std::uint8_t placed_pickup_type(std::uintptr_t object) {
    std::uint8_t type{};
    if (!read(object + 0x14, type)) return 0;
    switch (type) {
    case 's': case 'g': case 'b': case 'p': case 'm': case 'r':
        return type;
    default:
        return 0;
    }
}

void credit_placed_collectible(std::uintptr_t object, std::uint8_t type, std::uint8_t flags) {
    constexpr std::array<std::uint8_t, 8> minikit_signature{
        0xa1, 0x54, 0x2c, 0x80, 0, 0x8b, 0x88, 0xc0};
    constexpr std::array<std::uint8_t, 8> power_brick_signature{
        0xa1, 0x54, 0x2c, 0x80, 0, 0x8b, 0x88, 0x34};
    const auto entry = image_base + (type == 'm' ? 0x6b750 : 0x6b630);
    std::array<std::uint8_t, 8> bytes{};
    std::uint8_t descriptor{};
    if (!read(entry, bytes) || bytes != (type == 'm' ? minikit_signature : power_brick_signature)
        || !read(object + 0x25, descriptor) || descriptor != (type == 'm' ? 4 : 6)) return;

    *reinterpret_cast<std::uint8_t*>(object + 0x17) = flags | pickup_collected;
    const auto origin = reinterpret_cast<const float*>(object + 8);
    if (type == 'm') {
        using CollectMinikit = void(__cdecl*)(const float*, std::uintptr_t, int);
        std::bit_cast<CollectMinikit>(entry)(origin, object, 0);
    } else {
        using CollectPowerBrick = void(__cdecl*)(const float*);
        std::bit_cast<CollectPowerBrick>(entry)(origin);
    }
}

PlacedObjectRoster placed_pickup_roster() {
    PlacedObjectRoster roster;
    std::uintptr_t active{}, stage{}, list{};
    if (!read(image_base + scene_slot, active) || !active
        || !read(active + 0x128, stage) || !stage_key(stage)
        || !read(active + 0x50b8, list) || !list || !read(list, roster.table) || !roster.table
        || !read(list + 8, roster.count) || roster.count > force_capacity) return {};

    std::uint32_t hash = 2166136261u;
    for (std::uint32_t index = 0; index < roster.count; ++index) {
        const auto object = roster.table + index * pickup_stride;
        std::array<std::uint32_t, 3> origin{};
        std::uint8_t type{};
        if (!read(object + 8, origin) || !read(object + 0x14, type)) return {};
        for (const auto component : origin) hash = (hash ^ component) * 16777619u;
        hash = (hash ^ type) * 16777619u;
    }
    roster.hash = hash ? hash : 1;
    return roster;
}

ObjectState current_placed_pickups() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto roster = placed_pickup_roster();
    ObjectState state{.roster = roster.hash};
    for (std::uint32_t index = 0; index < roster.count; ++index) {
        const auto object = roster.table + index * pickup_stride;
        std::uint8_t flags{};
        if (placed_pickup_type(object) && read(object + 0x17, flags) && (flags & pickup_collected)) {
            state.completed[index / force_group_size] |= std::uint64_t{1} << (index % force_group_size);
        }
    }
    return revision == load_counter(scene_revision) ? state : ObjectState{};
}

void apply_host_placed_pickups(const ObjectPackets& packets) {
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    static LONG roster_revision = -1;
    static PlacedObjectRoster roster;
    if (roster_revision != revision || !roster.hash) {
        roster = placed_pickup_roster();
        roster_revision = revision;
    }
    if (!roster.hash) return;

    for (std::size_t group = 0; group < packets.size(); ++group) {
        const auto& packet = packets[group];
        if (!packet || object_packet_roster(*packet) != roster.hash) continue;
        auto bits = packet->scene.room;
        while (bits) {
            const auto index = group * force_group_size + std::countr_zero(bits);
            bits &= bits - 1;
            if (index >= roster.count || revision != load_counter(scene_revision)) break;
            const auto object = roster.table + index * pickup_stride;
            std::uint8_t flags{};
            const auto type = placed_pickup_type(object);
            if (!type || !read(object + 0x17, flags) || (flags & pickup_collected)) continue;
            if (type == 'm' || type == 'r') {
                credit_placed_collectible(object, type, flags);
            } else {
                // The host's player-state snapshot supplies the score.
                *reinterpret_cast<std::uint8_t*>(object + 0x17) = flags | pickup_collected;
            }
        }
    }
}

std::uintptr_t dropped_stud_ring() {
    std::uintptr_t active{}, manager{}, ring{};
    if (!read(image_base + scene_slot, active) || !active
        || !read(active + 0x50b8, manager) || !manager
        || !read(manager + 4, ring)) return 0;
    return ring;
}

std::optional<std::array<DroppedStud, dropped_stud_slots>> current_dropped_studs() {
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return {};
    const auto ring = dropped_stud_ring();
    if (!ring) return {};

    std::array<DroppedStud, dropped_stud_slots> slots{};
    for (std::size_t slot = 0; slot < slots.size(); ++slot) {
        const auto object = ring + slot * pickup_stride;
        auto& stud = slots[slot];
        if (!read(object + 0x17, stud.flags)) return {};
        if (!(stud.flags & 1) || (stud.flags & pickup_collected)) {
            stud = {};
            continue;
        }
        if (!read(object + 0x25, stud.descriptor) || stud.descriptor >= 4
            || !read(object + 8, stud.position)) return {};
    }
    if (revision != load_counter(scene_revision)) return {};
    return slots;
}

void apply_host_dropped_studs(const DroppedStudPackets& packets) {
    const auto revision = load_counter(scene_revision);
    if ((revision & 1) || std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto ring = dropped_stud_ring();
    if (!ring) return;
    float initial_scale{}, initial_lifetime{};
    if (!read(image_base + 0x351d84, initial_scale) || !read(image_base + 0x351640, initial_lifetime)) return;
    for (std::size_t slot = 0; slot < packets.size(); ++slot) {
        if (!packets[slot]) continue;
        if (revision != load_counter(scene_revision)) return;
        const auto object = ring + slot * pickup_stride;
        const auto stud = dropped_stud(*packets[slot]);
        auto& local_flags = *reinterpret_cast<std::uint8_t*>(object + 0x17);
        if (!(stud.flags & 1)) {
            local_flags &= ~std::uint8_t{1 | pickup_collected};
            continue;
        }

        std::array<float, 3> position{};
        std::uint8_t descriptor{};
        if (!read(object + 8, position) || !read(object + 0x25, descriptor)) continue;
        if (position != stud.position || descriptor != stud.descriptor || !(local_flags & (1 | pickup_collected))) {
            std::memset(reinterpret_cast<void*>(object), 0, pickup_stride);
            std::memcpy(reinterpret_cast<void*>(object + 8), stud.position.data(), sizeof(stud.position));
            *reinterpret_cast<float*>(object + 0x1c) = initial_scale;
            *reinterpret_cast<std::uint8_t*>(object + 0x24) = 0xff;
            *reinterpret_cast<std::uint8_t*>(object + 0x25) = stud.descriptor;
            *reinterpret_cast<float*>(object + 0x28) = initial_lifetime;
        }
        if (!(local_flags & pickup_collected)) local_flags = stud.flags & 0x77;
    }
}

std::array<std::uintptr_t, force_capacity> pending_force_objects;
std::uint32_t pending_force_count{};
std::uint32_t pending_force_revision{};

void prepare_host_force_actions(const ObjectPackets& packets) {
    pending_force_count = 0;
    if (std::ranges::none_of(packets, [](const auto& packet) { return packet.has_value(); })) return;
    const auto revision = load_counter(scene_revision);
    if (revision & 1) return;
    static LONG roster_revision = -1;
    static ForceRoster roster;
    if (roster_revision != revision || !roster.hash) {
        roster = force_roster();
        roster_revision = revision;
    }
    if (!roster.hash) return;
    for (std::size_t group = 0; group < packets.size(); ++group) {
        const auto& packet = packets[group];
        if (!packet) continue;
        if (object_packet_roster(*packet) != roster.hash) continue;
        auto bits = packet->scene.room;
        while (bits) {
            const auto index = group * force_group_size + std::countr_zero(bits);
            bits &= bits - 1;
            if (index >= roster.count) break;
            const auto object = roster.objects[index];
            std::uint32_t flags{};
            if (object && read(object + 0xa0, flags) && !(flags & force_object_completed)
                && (flags & 3) == 3) pending_force_objects[pending_force_count++] = object;
        }
    }
    pending_force_revision = revision;
}

bool __cdecl apply_host_force_break(std::uintptr_t object) {
    if (pending_force_revision != static_cast<std::uint32_t>(load_counter(scene_revision))) return false;
    const auto pending = std::span(pending_force_objects).first(pending_force_count);
    if (std::ranges::find(pending, object) == pending.end()) return false;
    std::uint32_t flags{};
    std::uintptr_t animation{};
    if (!read(object + 0xa0, flags) || (flags & force_object_completed) || (flags & 3) != 3
        || !read(object + 0x28, animation) || !animation) return false;

    constexpr std::uintptr_t finish_animation = 0x1a1230;
    constexpr std::array<std::uint8_t, 8> signature{0x8b, 0x44, 0x24, 0x04, 0x85, 0xc0, 0x74, 0x27};
    std::array<std::uint8_t, signature.size()> bytes{};
    if (!read(image_base + finish_animation, bytes) || bytes != signature) return false;
    using FinishAnimation = int (__cdecl*)(std::uintptr_t);
    std::bit_cast<FinishAnimation>(image_base + finish_animation)(animation);
    // Subsequent puzzles query the native animation state to unlock linked objects.
    *reinterpret_cast<std::uint32_t*>(animation + 0x0c) = 2;
    return true;
}

std::uintptr_t force_normal{}, force_skip{}, force_break{};

__declspec(naked) void force_break_hook() {
    __asm {
        pushfd
        cmp dword ptr [pending_force_count], 0
        je native_branch
        pushad
        push edi
        call apply_host_force_break
        add esp, 4
        test al, al
        jnz host_break
        popad
    native_branch:
        popfd
        jnz skip_break
        jmp dword ptr [force_normal]
    skip_break:
        jmp dword ptr [force_skip]
    host_break:
        popad
        popfd
        mov ebx, [edi + 0xa0]
        mov edx, [edi + 0x74]
        jmp dword ptr [force_break]
    }
}

void restore_player_two(std::uint8_t* keys, bool peer_ready) {
    static std::optional<std::uint8_t> previous_chapter;
    static bool player_two_joined{};
    static bool finishing_chapter{};
    static ULONGLONG next_join{};

    std::uintptr_t active{}, stage{};
    std::uint8_t chapter{};
    std::uint32_t flags{};
    if (!read(image_base + scene_slot, active) || !active || !read(active + 0x128, stage)
        || !stage_key(stage) || !read(stage + 0xa3, chapter) || !read(stage + 0x64, flags)) return;
    std::uintptr_t hub{};
    if (stage_key(stage) == 1 || (read(image_base + cantina_stage, hub) && stage == hub)) {
        previous_chapter.reset();
        finishing_chapter = false;
        return;
    }
    if (chapter >= 0x48) return;
    if (flags & 0x480) {
        if (previous_chapter == chapter && player_two_joined) finishing_chapter = true;
        return;
    }
    if (!(flags & 0x2000) || !peer_ready) return;

    const auto players = active_players();
    std::uint8_t actor_flags{};
    if (!players || !read((*players)[1] + 0x1fc, actor_flags)) return;

    // The native story transition can replace the player-controlled actor
    // with an AI companion. Use the normal join input once both copies are
    // in the new chapter, and stop as soon as native ownership is restored.
    if (finishing_chapter && previous_chapter != chapter && !(actor_flags & 0x80)) {
        const auto now = GetTickCount64();
        if (now >= next_join) {
            keys[DIK_F2] = 0x80;
            next_join = now + 250;
        }
        return;
    }
    previous_chapter = chapter;
    player_two_joined = (actor_flags & 0x80) != 0;
    finishing_chapter = false;
    next_join = 0;
}

HRESULT WINAPI keyboard_state(void* device, DWORD size, void* data) {
    using GetState = HRESULT (WINAPI*)(void*, DWORD, void*);
    const auto* vtable = *static_cast<void***>(device);
    const auto original = std::bit_cast<GetState>(vtable[9]);
    const auto result = original(device, size, data);
    if (result != DI_OK || size != 256 || !data) return result;

    const auto loading = static_cast<std::uint32_t>(load_counter(loading_count));
    const auto publication = static_cast<std::uint32_t>(load_counter(publish_count));
    const auto state = remote_state(loading, publication);
    const auto& pad = state.pad;
    if (local_camera_installed) {
        LONG native_focus = -1;
        read(image_base + native_camera_focus, native_focus);
        auto focus = native_focus;
        if (native_focus == -1 && pad) {
            if (const auto players = active_players()) {
                const auto slot = local_role == LocalRole::host ? 0 : 1;
                std::uint8_t flags{};
                if (read((*players)[slot] + 0x1fc, flags) && (flags & 0x80)) focus = slot;
            }
        }
        InterlockedExchange(&camera_focus, focus);
    }
    auto* keys = static_cast<std::uint8_t*>(data);
    if (local_role == LocalRole::client) {
        prepare_host_force_actions(state.force_actions);
        apply_host_gizmo_breaks(state.gizmo_breaks);
        apply_host_build_completions(state.build_completions);
        apply_host_push_blocks(state.push_blocks);
        apply_host_spinners(state.spinners);
        apply_host_lever_completions(state.lever_completions);
        apply_host_placed_pickups(state.placed_pickups);
        apply_host_dropped_studs(state.dropped_studs);
        apply_host_airborne_studs(state.airborne_studs, state.gizmo_breaks);
    }
    if (local_role == LocalRole::client && state.campaign) {
        std::uintptr_t active{}, stage{}, hub{};
        if (read(image_base + scene_slot, active) && active && read(active + 0x128, stage) && stage
            && read(image_base + cantina_stage, hub) && stage == hub) apply_campaign(*state.campaign);
    }
    if (local_role == LocalRole::client && state.return_to_hub) queue_cantina_return();
    else if (local_role == LocalRole::client && state.story) {
        static std::uint32_t dispatched_story{};
        const auto sequence = state.story->input.sequence;
        if (sequence > dispatched_story && apply_story(*state.story)) dispatched_story = sequence;
    }
    if (local_role == LocalRole::host) {
        const auto buttons = saga_host_buttons(keys);
        host_keyboard.store((GetTickCount64() << 16) | buttons, std::memory_order_relaxed);
        if (pad) apply_remote_input(keys, *pad, true, false);
    } else if (pad) {
        if (state.party) apply_host_party(*state.party);
        if (state.players) {
            apply_player_state(*state.players, loading, publication);
            apply_poses(state.poses, *state.players);
        }
        auto host_pad = *pad;
        if (state.party) {
            host_pad.buttons &= ~std::uint16_t{0x0200};
            keys[DIK_K] = 0;
        }
        apply_remote_input(keys, host_pad, false, state.players.has_value());
    }
    if (local_role == LocalRole::client) apply_remote_input(keys, controller_pad(), true, false);
    restore_player_two(keys, pad.has_value());
    return result;
}

using Instruction = std::array<std::uint8_t, 5>;

Instruction operand(std::uint8_t opcode, std::uintptr_t value) {
    Instruction bytes{opcode};
    std::memcpy(bytes.data() + 1, &value, sizeof(value));
    return bytes;
}

Instruction call(std::uintptr_t site, std::uintptr_t target) {
    return operand(0xe8, target - (site + 5));
}

struct Patch {
    std::uintptr_t address;
    std::span<const std::uint8_t> original;
    std::span<const std::uint8_t> replacement;
};

bool replace(const Patch& patch, bool restore = false) {
    auto* address = reinterpret_cast<void*>(patch.address);
    DWORD protection{};
    if (!VirtualProtect(address, patch.original.size(), PAGE_EXECUTE_READWRITE, &protection)) {
        return false;
    }
    const auto bytes = restore ? patch.original : patch.replacement;
    std::memcpy(address, bytes.data(), bytes.size());
    FlushInstructionCache(GetCurrentProcess(), address, bytes.size());
    DWORD ignored{};
    VirtualProtect(address, bytes.size(), protection, &ignored);
    return true;
}

void scene_stub(std::uint8_t* code, const Instruction& original, bool publication) {
    const auto byte = [&](std::uint8_t value) { *code++ = value; };
    const auto address = [&](volatile LONG& value) {
        const auto pointer = reinterpret_cast<std::uintptr_t>(&value);
        std::memcpy(code, &pointer, sizeof(pointer));
        code += sizeof(pointer);
    };
    const auto increment = [&](volatile LONG& counter) {
        byte(0xf0); byte(0xff); byte(0x05);
        address(counter);
    };

    // Each replaced instruction stores EAX without changing registers or flags.
    byte(0x9c);
    increment(scene_revision);
    std::memcpy(code, original.data(), original.size());
    code += original.size();
    if (publication) {
        byte(0x50);
        byte(0xa1); address(loading_count);
        byte(0xa3); address(published_loading);
        byte(0x58);
        increment(publish_count);
    } else {
        increment(loading_count);
    }
    increment(scene_revision);
    byte(0x9d);
    byte(0xc3);
}

DWORD WINAPI input_thread(void*) {
    run_local_input(local_role, {scene, local_pad, current_player_state, current_party, current_campaign, current_poses, current_force_actions, current_gizmo_breaks, current_placed_pickups, current_lever_completions, current_build_completions, current_push_blocks, current_spinners, current_dropped_studs, current_airborne_studs});
    return 0;
}

constexpr std::uintptr_t scene_update = 0x91d50;
constexpr std::uintptr_t scene_update_call = 0x934bf;
constexpr std::uintptr_t restart_requested = 0x47658c;

void defer_story_advance(std::uintptr_t scene_record) {
    static std::uintptr_t deferred{};
    static std::uint32_t deferred_restart{};
    std::uintptr_t current{};
    std::uint32_t current_flags{};
    std::uint8_t current_chapter{};
    if (!scene_record || !read(scene_record + 0x128, current) || !stage_key(current)
        || !read(current + 0x64, current_flags) || !(current_flags & 0x480)
        || !read(current + 0xa3, current_chapter) || current_chapter >= 0x48) {
        deferred = 0;
        return;
    }

    const auto state = remote_state(static_cast<std::uint32_t>(load_counter(loading_count)),
                                    static_cast<std::uint32_t>(load_counter(publish_count)));
    auto& requested = *reinterpret_cast<volatile std::uintptr_t*>(image_base + requested_stage);
    auto& restart = *reinterpret_cast<volatile std::uint32_t*>(image_base + restart_requested);
    const auto queued = requested;
    const auto host_stage = state.host_scene.stage ? stage_record(state.host_scene.stage - 1) : 0;
    const auto chapter_entry = [current_chapter](std::uintptr_t stage) -> std::optional<std::uint8_t> {
        std::uint8_t chapter{};
        std::uint32_t flags{};
        if (!stage_key(stage) || !read(stage + 0xa3, chapter) || chapter >= 0x48 || chapter == current_chapter
            || !read(stage + 0x64, flags) || !(flags & 0x2020)) return {};
        return chapter;
    };

    auto target = queued ? queued : deferred;
    const auto local_chapter = chapter_entry(target);
    if (state.return_to_hub && (!queued || local_chapter)) {
        deferred = 0;
        requested = 0;
        restart = 0;
        queue_cantina_return();
        return;
    }

    const auto host_chapter = chapter_entry(host_stage);
    if (!target && host_chapter && (current_flags & 0x400)) {
        // A client that shows its own results menu may have no local request.
        // Use the host's chapter entry even if the host is past its intro.
        target = host_stage;
        for (auto index = state.host_scene.stage - 1; index > 0; --index) {
            const auto previous = stage_record(index - 1);
            if (chapter_entry(previous) != host_chapter) break;
            target = previous;
        }
    }
    const auto chapter = chapter_entry(target);
    if (!chapter) return;

    if (host_chapter == chapter) {
        if (state.campaign) apply_campaign(*state.campaign);
        const auto table = campaign_table();
        std::uint8_t completed{};
        if (table && read(reinterpret_cast<std::uintptr_t>(table) + current_chapter * 12 + 1, completed)
            && completed == 1) {
            if (!queued) {
                if (deferred) restart = deferred_restart;
                requested = target;
            }
            deferred = 0;
            return;
        }
    }

    if (queued) {
        deferred = queued;
        deferred_restart = restart;
        requested = 0;
        restart = 0;
        OutputDebugStringA("Saga LAN client waiting for host chapter choice");
    }
}

void follow_host_endor_lift(std::uintptr_t scene_record) {
    constexpr char village[128] = "levels/episode_vi/endorbattle/endorbattle_a/endorbattle_a";
    constexpr char forest[128] = "levels/episode_vi/endorbattle/endorbattle_b/endorbattle_b";
    constexpr std::uint8_t endor_chapter = 51;
    std::uintptr_t current{}, queued{};
    std::array<char, 128> path{};
    std::uint8_t chapter{};
    if (!scene_record || !read(scene_record + 0x80, path)
        || saga_room_key(path.data()) != saga_room_key(village)
        || !read(scene_record + 0x128, current) || !stage_key(current)
        || !read(current + 0xa3, chapter) || chapter != endor_chapter
        || !read(image_base + requested_stage, queued) || queued) return;

    const auto state = remote_state(static_cast<std::uint32_t>(load_counter(loading_count)),
                                    static_cast<std::uint32_t>(load_counter(publish_count)));
    const auto host = state.host_scene;
    if (host.room != saga_room_key(forest) || host.stage != stage_key(current) + 1) return;
    const auto target = stage_record(host.stage - 1);
    if (!target || !read(target + 0xa3, chapter) || chapter != endor_chapter) return;

    // The host has already finished the shared lift puzzle and entered the forest.
    *reinterpret_cast<volatile std::uintptr_t*>(image_base + requested_stage) = target;
}

void __cdecl client_scene_update(std::uintptr_t scene_record, void* output) {
    follow_host_endor_lift(scene_record);
    defer_story_advance(scene_record);
    using Update = void (__cdecl*)(std::uintptr_t, void*);
    std::bit_cast<Update>(image_base + scene_update)(scene_record, output);
    defer_story_advance(scene_record);
}

bool install_gizmo_debris_sync() {
    constexpr std::array<std::uint8_t, 5> original{0xe8, 0x77, 0xf5, 0xff, 0xff};
    const auto site = image_base + 0x167d54;
    std::array<std::uint8_t, original.size()> bytes{};
    if (!read(site, bytes) || bytes != original) return false;
    const auto call = operand(0xe8, std::bit_cast<std::uintptr_t>(&spawn_gizmo_debris) - (site + 5));
    const auto spawn_site = image_base + 0x6ceb9;
    constexpr std::array<std::uint8_t, 5> spawn_original{0xe8, 0xb2, 3, 0x1e, 0};
    const auto spawn_call = operand(0xe8, std::bit_cast<std::uintptr_t>(&spawn_airborne_stud) - (spawn_site + 5));
    const auto land_site = image_base + 0x6cea6;
    const auto land_original = std::bit_cast<std::array<std::uint8_t, 4>>(image_base + stud_land);
    const auto land_callback = std::bit_cast<std::array<std::uint8_t, 4>>(&land_airborne_stud);
    std::array<std::uint8_t, 4> land_bytes{};
    if (!read(spawn_site, bytes) || bytes != spawn_original
        || !read(land_site, land_bytes) || land_bytes != land_original) return false;

    const Patch spawn_patch{spawn_site, spawn_original, spawn_call};
    const Patch land_patch{land_site, land_original, land_callback};
    if (!replace(spawn_patch)) return false;
    if (replace(land_patch)) {
        if (replace({site, original, call})) return true;
        replace(land_patch, true);
    }
    replace(spawn_patch, true);
    return false;
}

bool install_client_force_sync() {
    constexpr std::array<std::uint8_t, 6> original{0x0f, 0x85, 0xc6, 0x01, 0, 0};
    const auto site = image_base + 0x69204;
    std::array<std::uint8_t, original.size()> bytes{};
    if (!read(site, bytes) || bytes != original) return false;

    // Preserve the native animation check for every other Force object.
    // A confirmed break can enter the native completion block.
    force_normal = image_base + 0x6920a;
    force_skip = image_base + 0x693d0;
    force_break = image_base + 0x69289;
    auto replacement = original;
    const auto jump = operand(0xe9, std::bit_cast<std::uintptr_t>(&force_break_hook) - (site + 5));
    std::ranges::copy(jump, replacement.begin());
    replacement.back() = 0x90;
    return replace({site, original, replacement});
}

bool install_client_mission_gate() {
    // The episode, chapter and doorway menus branch here when native input has no confirmation.
    constexpr std::array<std::uint8_t, 6> episode_original{0x0f, 0x84, 0xd6, 0, 0, 0};
    constexpr std::array<std::uint8_t, 6> chapter_original{0x0f, 0x84, 0x15, 0x02, 0, 0};
    constexpr std::array<std::uint8_t, 6> episode_jump{0xe9, 0xd7, 0, 0, 0, 0x90};
    constexpr std::array<std::uint8_t, 6> chapter_jump{0xe9, 0x16, 0x02, 0, 0, 0x90};
    constexpr std::array<std::uint8_t, 6> doorway_original{0x0f, 0x84, 0x18, 0x01, 0, 0};
    constexpr std::array<std::uint8_t, 6> doorway_jump{0xe9, 0x19, 0x01, 0, 0, 0x90};
    constexpr std::array<std::uint8_t, 6> commit_original{0x0f, 0x8a, 0xd9, 0xfd, 0xff, 0xff};
    constexpr std::array<std::uint8_t, 6> commit_jump{0xe9, 0xda, 0xfd, 0xff, 0xff, 0x90};
    const auto update_site = image_base + scene_update_call;
    const auto update_original = call(update_site, image_base + scene_update);
    const auto update_redirect = call(update_site, std::bit_cast<std::uintptr_t>(&client_scene_update));
    const std::array patches{
        Patch{update_site, update_original, update_redirect},
        Patch{image_base + 0x7eb6d, commit_original, commit_jump},
        Patch{image_base + 0x7ef8e, episode_original, episode_jump},
        Patch{image_base + 0x7f1a2, chapter_original, chapter_jump},
        Patch{image_base + 0x7e90f, doorway_original, doorway_jump},
    };
    for (const auto& patch : patches) {
        std::array<std::uint8_t, 6> bytes{};
        SIZE_T count{};
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(patch.address),
                               bytes.data(), patch.original.size(), &count)
            || count != patch.original.size()
            || !std::ranges::equal(std::span(bytes).first(count), patch.original)) return false;
    }
    std::size_t installed{};
    while (installed < patches.size() && replace(patches[installed])) ++installed;
    if (installed == patches.size()) return true;
    while (installed != 0) replace(patches[--installed], true);
    return false;
}
bool install_local_camera() {
    // Redirect only the two target-selection reads. The original selector also controls gameplay.
    const auto original = operand(0xa1, image_base + native_camera_focus);
    const auto redirected = operand(0xa1, reinterpret_cast<std::uintptr_t>(&camera_focus));
    const Patch first{image_base + camera_follow_sites[0], original, redirected};
    const Patch second{image_base + camera_follow_sites[1], original, redirected};
    Instruction bytes{};
    if (!read(first.address, bytes) || bytes != original
        || !read(second.address, bytes) || bytes != original || !replace(first)) return false;
    if (replace(second)) return true;
    replace(first, true);
    return false;
}

BOOL CALLBACK install(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t config[8]{};
    const auto length = GetEnvironmentVariableW(L"COMPLETE_SAGA_LOCAL_INPUT", config, ARRAYSIZE(config));
    if (length != 4 && length != 6) return TRUE;
    const std::wstring_view role(config, length);
    if (role != L"host" && role != L"client") return TRUE;

    MODULEINFO info{};
    if (!K32GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(nullptr), &info, sizeof(info))
        || info.SizeOfImage != 0x268e000) return TRUE;
    image_base = reinterpret_cast<std::uintptr_t>(info.lpBaseOfDll);
    local_role = role == L"host" ? LocalRole::host : LocalRole::client;
    const auto cookie_address = operand(0xa1, image_base + 0x429570);
    std::array<std::uint8_t, 8> damage_bytes{};
    native_damage_verified = read(image_base + damage_entry, damage_bytes) &&
        damage_bytes[0] == 0x83 && damage_bytes[1] == 0xec && damage_bytes[2] == 0x4c &&
        std::memcmp(damage_bytes.data() + 3, cookie_address.data(), cookie_address.size()) == 0;

    const auto mov = operand(0xa3, image_base + scene_slot);
    constexpr std::array<std::uint8_t, 6> keyboard_original{0x8b, 0x41, 0x24, 0x56, 0xff, 0xd0};
    const auto loading_address = image_base + loading_site;
    const auto publish_address = image_base + publish_site;
    const auto keyboard_address = image_base + keyboard_site;
    Instruction loading_bytes{}, publish_bytes{};
    std::array<std::uint8_t, 6> keyboard_bytes{};
    if (!read(loading_address, loading_bytes) || loading_bytes != mov
        || !read(publish_address, publish_bytes) || publish_bytes != mov
        || !read(keyboard_address, keyboard_bytes) || keyboard_bytes != keyboard_original) {
        return TRUE;
    }
    std::array<std::uint8_t, 2> thunk{};
    if (!read(image_base + state_thunk, thunk) || thunk != std::array<std::uint8_t, 2>{0xff, 0x25}) {
        return TRUE;
    }

    auto* stubs = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 192, MEM_RESERVE | MEM_COMMIT,
                                                         PAGE_READWRITE));
    if (!stubs) return TRUE;
    scene_stub(stubs, mov, false);
    scene_stub(stubs + 64, mov, true);
    const auto loading_call = call(loading_address, reinterpret_cast<std::uintptr_t>(stubs));
    const auto publish_call = call(publish_address, reinterpret_cast<std::uintptr_t>(stubs + 64));
    const auto keyboard_call = call(keyboard_address + 1, std::bit_cast<std::uintptr_t>(&keyboard_state));
    std::array<std::uint8_t, 6> keyboard_replacement{0x56};
    std::memcpy(keyboard_replacement.data() + 1, keyboard_call.data(), keyboard_call.size());
    std::array<std::uint8_t, 8> damage_patch{0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    if (native_damage_verified && local_role == LocalRole::client) {
        auto* trampoline = stubs + 128;
        std::memcpy(trampoline, damage_bytes.data(), damage_bytes.size());
        const auto next = operand(0xe9, image_base + damage_entry + damage_bytes.size() -
            (reinterpret_cast<std::uintptr_t>(trampoline) + damage_bytes.size() + 5));
        std::memcpy(trampoline + damage_bytes.size(), next.data(), next.size());
        damage_trampoline = std::bit_cast<Damage>(trampoline);
        const auto jump = operand(0xe9, std::bit_cast<std::uintptr_t>(&damage_hook) -
            (image_base + damage_entry + 5));
        std::memcpy(damage_patch.data(), jump.data(), jump.size());
    }
    const std::array patches{
        Patch{loading_address, mov, loading_call},
        Patch{publish_address, mov, publish_call},
        Patch{keyboard_address, keyboard_original, keyboard_replacement},
        Patch{image_base + damage_entry, damage_bytes, damage_patch},
    };
    DWORD ignored{};
    if (!VirtualProtect(stubs, 192, PAGE_EXECUTE_READ, &ignored)) {
        VirtualFree(stubs, 0, MEM_RELEASE);
        return TRUE;
    }
    FlushInstructionCache(GetCurrentProcess(), stubs, 192);

    const auto count = damage_trampoline ? patches.size() : patches.size() - 1;
    std::size_t installed{};
    while (installed < count && replace(patches[installed])) ++installed;
    HMODULE self{};
    if (installed == count
        && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              std::bit_cast<LPCWSTR>(&input_thread), &self)) {
        if (const auto thread = CreateThread(nullptr, 0, input_thread, nullptr, 0, nullptr)) {
            if (local_role == LocalRole::client && !install_client_mission_gate()) {
                OutputDebugStringA("Saga LAN client mission menu signature mismatch");
            }
            if (local_role == LocalRole::client && !install_client_force_sync()) {
                OutputDebugStringA("Saga LAN client Force object signature mismatch");
            }
            if (!install_gizmo_debris_sync()) {
                OutputDebugStringA("Saga LAN gizmo debris signature mismatch");
            }
            local_camera_installed = install_local_camera();
            CloseHandle(thread);
            return TRUE;
        }
    }
    bool restored = true;
    while (installed != 0) restored = replace(patches[--installed], true) && restored;
    if (restored) {
        damage_trampoline = nullptr;
        VirtualFree(stubs, 0, MEM_RELEASE);
    }
    return TRUE;
}

}

void enable_local_input() {
    InitOnceExecuteOnce(&init_once, install, nullptr, nullptr);
}

}
