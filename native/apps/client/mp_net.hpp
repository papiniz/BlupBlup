#pragma once

#include "av/sim/drill_round.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace aimval {

enum class MpMode {
    offline,
    hosting,
    joining,
    connected,
};

struct MpConfig {
    std::string player_name = "Player";
    std::string join_ip = "127.0.0.1";
    std::uint16_t port = 27015;
    int local_agent_idx = 0; // 0=jett, 1=reyna, 2=chamber, 3=neon, 4=iso, 5=raze, 6=cypher
    bool hide_ai_bots = true;
    bool opposite_spawn = true;
    std::string password;
    std::string server_name = "BlupBlup Server";
    std::string mp_mode = "5v5";
    std::string blup_tag = "Player#1001";
    int rank_tier = 4;
    int rank_rr = 0;
};

[[nodiscard]] inline const char* mp_agent_id(int idx) noexcept
{
    static constexpr std::array<const char*, 7> kAgents{
        "jett", "reyna", "chamber", "neon", "iso", "raze", "cypher"
    };
    if (idx < 0 || idx >= static_cast<int>(kAgents.size())) return "jett";
    return kAgents[static_cast<std::size_t>(idx)];
}

struct MpLocalState {
    av::sim::Vec3 position{};
    av::sim::Vec3 velocity{};
    double yaw = 0.0;
    double pitch = 0.0;
    double crouch = 0.0;
    bool alive = true;
    bool grounded = true;
    bool reloading = false;
    bool ads = false;
    double health = 100.0;
    double armor = 50.0;
    std::string weapon = "vandal";
    std::string look = "jett";
    std::string name = "Player";
    std::uint64_t shot_serial = 0;
};

struct MpChatMessage {
    std::string sender;
    std::string text;
};

struct MpRemoteShotEvent {
    av::sim::Vec3 origin{};
    av::sim::Vec3 direction{};
    av::sim::Vec3 hit_point{};
    bool hit_us = false;
    av::sim::HitZone hit_zone = av::sim::HitZone::body;
    double damage = 0.0;
};

struct MpStatusSnapshot {
    MpMode mode = MpMode::offline;
    bool is_host = false;
    bool connected = false;
    std::string status_text = "Offline";
    std::vector<std::string> local_ips;
    std::string peer_name;
    float rtt_ms = 0.0f;
    float packet_loss_pct = 0.0f;
    int my_kills = 0;
    int peer_kills = 0;
    double my_hp = 100.0;
    double peer_hp = 100.0;
    bool peer_alive = true;
    bool local_dead = false;
    double respawn_remaining = 0.0;
    std::uint16_t port = 27015;
};

class MpBridge {
public:
    enum class Action { none, host, join, disconnect, respawn, refresh_ips };

    [[nodiscard]] MpConfig config_snapshot() const
    {
        std::scoped_lock lock(mutex_);
        return cfg_;
    }

    template <class Fn>
    void mutate_config(Fn&& fn)
    {
        std::scoped_lock lock(mutex_);
        fn(cfg_);
    }

    void push_action(Action action)
    {
        std::scoped_lock lock(mutex_);
        actions_.push_back(action);
    }

    [[nodiscard]] std::vector<Action> drain_actions()
    {
        std::scoped_lock lock(mutex_);
        std::vector<Action> out;
        out.swap(actions_);
        return out;
    }

    void update_status(const MpStatusSnapshot& st)
    {
        std::scoped_lock lock(mutex_);
        status_ = st;
    }

    [[nodiscard]] MpStatusSnapshot status_snapshot() const
    {
        std::scoped_lock lock(mutex_);
        return status_;
    }

private:
    mutable std::mutex mutex_;
    MpConfig cfg_{};
    MpStatusSnapshot status_{};
    std::vector<Action> actions_;
};

class MpSession {
public:
    MpSession();
    ~MpSession();
    MpSession(const MpSession&) = delete;
    MpSession& operator=(const MpSession&) = delete;

    [[nodiscard]] std::vector<std::string> discover_local_ips() const;

    bool start_host(std::uint16_t port, const std::string& player_name, const std::string& look,
                    const std::string& password = {}, int rank_tier = 4, int rank_rr = 0);
    bool start_join(const std::string& ip, std::uint16_t port, const std::string& player_name,
                    const std::string& look, const std::string& password = {},
                    int rank_tier = 4, int rank_rr = 0);
    void stop();

    // Pumps sockets, interpolates peer pose, sends local snapshot & reliable shots/kills.
    void step(double dt_seconds, const MpLocalState& local,
              std::vector<av::sim::NetworkHitDealt> hits_dealt,
              bool local_fired_this_frame,
              av::sim::Vec3 shot_origin, av::sim::Vec3 shot_dir, av::sim::Vec3 shot_end);

    void notify_local_died();
    void send_chat(const std::string& text);

    [[nodiscard]] MpMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool connected() const noexcept { return mode_ == MpMode::connected; }
    [[nodiscard]] bool is_host() const noexcept { return is_host_; }
    [[nodiscard]] const std::string& status_text() const noexcept { return status_text_; }
    [[nodiscard]] float rtt_ms() const noexcept { return rtt_ms_; }
    [[nodiscard]] float packet_loss_pct() const noexcept { return packet_loss_pct_; }
    [[nodiscard]] int my_kills() const noexcept { return my_kills_; }
    [[nodiscard]] int peer_kills() const noexcept { return peer_kills_; }
    [[nodiscard]] std::string peer_name() const { return peer_name_; }
    [[nodiscard]] int peer_rank_tier() const noexcept { return peer_rank_tier_; }
    [[nodiscard]] int peer_rank_rr() const noexcept { return peer_rank_rr_; }
    [[nodiscard]] std::uint16_t port() const noexcept { return port_; }

    [[nodiscard]] std::optional<av::sim::NetworkPeerSnapshot> peer_snapshot() const;
    [[nodiscard]] std::vector<MpRemoteShotEvent> drain_remote_shots();
    [[nodiscard]] std::vector<MpChatMessage> drain_remote_chat();
    [[nodiscard]] bool consume_just_connected() noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    MpMode mode_ = MpMode::offline;
    bool is_host_ = false;
    std::uint16_t port_ = 27015;
    std::string status_text_ = "Offline";
    std::string peer_name_;
    int peer_rank_tier_ = 4;
    int peer_rank_rr_ = 0;
    float rtt_ms_ = 0.0f;
    float packet_loss_pct_ = 0.0f;
    int my_kills_ = 0;
    int peer_kills_ = 0;
};

} // namespace aimval
