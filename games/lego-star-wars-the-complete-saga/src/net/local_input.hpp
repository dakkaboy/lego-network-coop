#pragma once

#include <cstdint>
#include <optional>

#include "session.hpp"

namespace saga::net {

enum class LocalRole { host, client };

struct NativeScene {
    std::uint32_t loading{};
    std::uint32_t publication{};
    std::uint64_t room{};
    bool mission{};
    bool hub{};
    std::optional<std::uint64_t> story;
    std::uint16_t story_episode{};
    std::uint16_t stage{};
};

struct Pad {
    std::uint16_t buttons{};
    std::int16_t x{};
    std::int16_t y{};
};

struct ObjectState {
    std::uint32_t roster{};
    std::array<std::uint64_t, ObjectPackets{}.size()> completed{};
};

struct InputSource {
    NativeScene (*scene)();
    Pad (*pad)();
    std::optional<PlayerState> (*players)();
    std::optional<Party> (*party)();
    std::optional<CampaignProgress> (*campaign)();
    std::optional<std::array<PlayerPose, 2>> (*poses)();
    ObjectState (*force_actions)();
    ObjectState (*gizmo_breaks)();
    ObjectState (*placed_pickups)();
    ObjectState (*lever_completions)();
    ObjectState (*build_completions)();
    ObjectState (*push_blocks)();
    ObjectState (*spinners)();
    std::optional<std::array<DroppedStud, dropped_stud_slots>> (*dropped_studs)();
    std::array<std::optional<PlayerPose>, AirborneStudPackets{}.size()> (*airborne_studs)();
};

void run_local_input(LocalRole role, InputSource source);
struct RemoteState {
    std::optional<Pad> pad;
    std::optional<PlayerState> players;
    std::optional<Party> party;
    std::optional<Packet> story;
    std::optional<CampaignProgress> campaign;
    PosePackets poses;
    bool return_to_hub{};
    Scene host_scene{};
    ObjectPackets force_actions;
    ObjectPackets gizmo_breaks;
    ObjectPackets placed_pickups;
    ObjectPackets lever_completions;
    ObjectPackets build_completions;
    ObjectPackets push_blocks;
    ObjectPackets spinners;
    DroppedStudPackets dropped_studs;
    AirborneStudPackets airborne_studs;
};

RemoteState remote_state(std::uint32_t loading, std::uint32_t publication);

}
