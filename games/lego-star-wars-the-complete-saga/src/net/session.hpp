#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace saga::net {

inline constexpr std::uint8_t protocol_version = 23;
inline constexpr std::size_t wire_size = 40;
using Wire = std::array<std::uint8_t, wire_size>;

enum class Kind : std::uint8_t { hello = 1, welcome, incompatible, input, scene, host_input, player_state, story, progress, first_pose, second_pose, force_actions, gizmo_breaks, placed_pickups, dropped_studs, airborne_studs, lever_completions, party, build_completions, push_blocks, spinners };

struct Scene {
    std::uint64_t generation{};
    std::uint64_t room{};
    std::uint16_t stage{}; // One-based native stage index.
    bool operator==(const Scene&) const = default;
};

struct Input {
    std::uint32_t sequence{};
    std::uint16_t buttons{};
    std::int16_t x{};
    std::int16_t y{};
    bool operator==(const Input&) const = default;
};

struct PlayerState {
    std::uint32_t first{};
    std::uint32_t second{};
    std::array<std::uint8_t, 2> health{};
    std::array<std::uint16_t, 2> deaths{};
    bool operator==(const PlayerState&) const = default;
};

struct PlayerPose {
    std::array<float, 3> position{};
    std::uint16_t heading{};
};

struct CampaignProgress {
    std::uint64_t completed{};
    std::uint64_t unlocked{};
    std::uint16_t tail{};
    bool operator==(const CampaignProgress&) const = default;
};

struct Packet {
    Kind kind{};
    std::uint8_t version{protocol_version};
    std::uint64_t build{};
    std::uint64_t nonce{};
    std::uint64_t session{};
    Input input{};
    Scene scene{};
    PlayerState players{};
    bool operator==(const Packet&) const = default;
};

using AirborneStudPackets = std::array<std::optional<Packet>, 128>;
using Party = std::array<std::uint16_t, 2>;
using PosePackets = std::array<std::optional<Packet>, 2>;
using ObjectPackets = std::array<std::optional<Packet>, 16>;

inline constexpr std::size_t dropped_stud_slots = 64;
using DroppedStudPackets = std::array<std::optional<Packet>, dropped_stud_slots>;

struct DroppedStud {
    std::array<float, 3> position{};
    std::uint8_t descriptor{};
    std::uint8_t flags{};
};

DroppedStud dropped_stud(const Packet& packet);

struct Peer {
    std::uint32_t address{};
    std::uint16_t port{};
    bool operator==(const Peer&) const = default;
};

PlayerPose player_pose(const Packet& packet);
Wire encode(const Packet& packet);
std::optional<Packet> decode(std::span<const std::uint8_t> bytes);

class HostSession {
public:
    HostSession(std::uint64_t build, std::uint64_t session);
    std::optional<Packet> receive(Peer sender, std::span<const std::uint8_t> bytes);
    bool publish_scene(std::uint64_t room, std::uint16_t stage = 0);
    std::optional<Packet> scene_packet() const;
    std::optional<Packet> make_pose(std::size_t slot, PlayerPose pose);
    std::optional<Packet> make_airborne_stud(PlayerPose pose);
    std::optional<Packet> make_object_state(Kind kind, std::size_t group, std::uint32_t roster, std::uint64_t bits);
    std::optional<Packet> make_dropped_stud(std::size_t slot, DroppedStud stud);
    std::optional<Packet> make_progress(CampaignProgress progress);
    std::optional<Packet> make_story(std::uint64_t selection, std::uint16_t episode);
    std::optional<Packet> make_party(Party party);
    std::optional<Packet> make_player_state(PlayerState value);
    std::optional<Packet> make_input(std::uint16_t buttons, std::int16_t x, std::int16_t y);
    const std::optional<Input>& latest_input() const { return input_; }

private:
    std::optional<Packet> make_position(Kind kind, PlayerPose pose);
    std::uint64_t build_{};
    std::uint64_t session_{};
    std::optional<Peer> peer_;
    std::uint64_t nonce_{};
    std::uint32_t sequence_{};
    std::uint32_t last_input_sequence_{};
    std::optional<Input> input_;
    Scene scene_{};
};

enum class JoinState { waiting, connected, incompatible };

class ClientSession {
public:
    ClientSession(Peer host, std::uint64_t build, std::uint64_t nonce);
    Packet hello() const;
    JoinState receive(Peer sender, std::span<const std::uint8_t> bytes);
    Scene pending_scene() const { return scene_; }
    const ObjectPackets& latest_force_actions() const { return force_actions_; }
    const ObjectPackets& latest_gizmo_breaks() const { return gizmo_breaks_; }
    const ObjectPackets& latest_placed_pickups() const { return placed_pickups_; }
    const DroppedStudPackets& latest_dropped_studs() const { return dropped_studs_; }
    const ObjectPackets& latest_spinners() const { return spinners_; }
    const ObjectPackets& latest_push_blocks() const { return push_blocks_; }
    const ObjectPackets& latest_build_completions() const { return build_completions_; }
    const ObjectPackets& latest_lever_completions() const { return lever_completions_; }
    const AirborneStudPackets& latest_airborne_studs() const { return airborne_studs_; }
    const PosePackets& latest_poses() const { return poses_; }
    const std::optional<Packet>& latest_progress() const { return progress_; }
    const std::optional<Packet>& latest_story() const { return story_; }
    const std::optional<Packet>& latest_party() const { return party_; }
    const std::optional<Packet>& latest_player_state() const { return player_state_; }
    const std::optional<Input>& latest_input() const { return input_; }
    bool confirm_scene(Scene scene);
    std::optional<Packet> make_input(std::uint16_t buttons, std::int16_t x, std::int16_t y);

private:
    Peer host_{};
    std::uint64_t build_{};
    std::uint64_t nonce_{};
    std::uint64_t session_{};
    std::uint32_t sequence_{};
    std::uint32_t last_input_sequence_{};
    Scene scene_{};
    std::optional<Input> input_;
    std::optional<Packet> player_state_;
    std::optional<Packet> party_;
    std::optional<Packet> story_;
    std::optional<Packet> progress_;
    PosePackets poses_;
    ObjectPackets force_actions_;
    ObjectPackets gizmo_breaks_;
    ObjectPackets placed_pickups_;
    DroppedStudPackets dropped_studs_;
    AirborneStudPackets airborne_studs_;
    ObjectPackets lever_completions_;
    ObjectPackets build_completions_;
    ObjectPackets push_blocks_;
    ObjectPackets spinners_;
    bool scene_ready_{};
    JoinState state_{JoinState::waiting};
};

}  // namespace saga::net
