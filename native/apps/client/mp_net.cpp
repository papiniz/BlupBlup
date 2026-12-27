#include "mp_net.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <iphlpapi.h>
#include <mswsock.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <numbers>
#include <vector>

namespace aimval {
namespace {

constexpr std::uint32_t kMagic = 0x504D564Fu; // "OVMP"
constexpr std::uint8_t kProtoVersion = 1;

enum class PktType : std::uint8_t {
    hello = 1,
    hello_ack = 2,
    state = 3,
    shot = 4,
    ping = 5,
    pong = 6,
    kill_notify = 7,
    bye = 8,
    chat = 9,
};

#pragma pack(push, 1)
struct PktHeader {
    std::uint32_t magic = kMagic;
    std::uint8_t version = kProtoVersion;
    PktType type = PktType::state;
    std::uint16_t reserved = 0;
};

struct PktHello {
    PktHeader hdr{kMagic, kProtoVersion, PktType::hello, 0};
    char name[24]{};
    char look[16]{};
    std::uint32_t pass_hash = 0;
    std::uint8_t rank_tier = 4;
    std::uint8_t rank_rr = 0;
    std::uint16_t pad = 0;
};

struct PktHelloAck {
    PktHeader hdr{kMagic, kProtoVersion, PktType::hello_ack, 0};
    char name[24]{};
    char look[16]{};
    std::uint8_t rank_tier = 4;
    std::uint8_t rank_rr = 0;
    std::uint16_t pad = 0;
};

struct PktState {
    PktHeader hdr{kMagic, kProtoVersion, PktType::state, 0};
    std::uint32_t seq = 0;
    float pos[3]{};
    float vel[3]{};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float crouch = 0.0f;
    std::uint8_t alive = 1;
    std::uint8_t grounded = 1;
    std::uint8_t reloading = 0;
    std::uint8_t ads = 0;
    float hp = 100.0f;
    float armor = 50.0f;
    char weapon[16]{};
    char look[16]{};
    char name[24]{};
};

struct PktShot {
    PktHeader hdr{kMagic, kProtoVersion, PktType::shot, 0};
    std::uint32_t shot_id = 0;
    float origin[3]{};
    float dir[3]{};
    float hit_point[3]{};
    std::uint8_t hit_peer = 0;
    std::uint8_t hit_zone = 1; // 0=head, 1=body, 2=legs
    std::uint16_t pad = 0;
    float damage = 0.0f;
};

struct PktPing {
    PktHeader hdr{kMagic, kProtoVersion, PktType::ping, 0};
    std::uint64_t send_us = 0;
};

struct PktPong {
    PktHeader hdr{kMagic, kProtoVersion, PktType::pong, 0};
    std::uint64_t send_us = 0;
};

struct PktKillNotify {
    PktHeader hdr{kMagic, kProtoVersion, PktType::kill_notify, 0};
    std::uint32_t event_id = 0;
};

struct PktBye {
    PktHeader hdr{kMagic, kProtoVersion, PktType::bye, 0};
};

struct PktChat {
    PktHeader hdr{kMagic, kProtoVersion, PktType::chat, 0};
    std::uint32_t msg_id = 0;
    char sender[24]{};
    char text[160]{};
};
#pragma pack(pop)

std::uint64_t now_us() noexcept
{
    const auto d = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
}

std::uint32_t fnv1a_pass(std::string_view pass) noexcept
{
    if (pass.empty()) return 0u;
    std::uint32_t h = 2166136261u;
    for (unsigned char c : pass) {
        h ^= c;
        h *= 16777619u;
    }
    return h == 0 ? 1u : h;
}

void copy_str(char* dst, std::size_t cap, const std::string& src) noexcept
{
    std::memset(dst, 0, cap);
    if (cap == 0) return;
    const std::size_t n = std::min(cap - 1, src.size());
    std::memcpy(dst, src.data(), n);
}

std::string read_str(const char* src, std::size_t cap)
{
    std::size_t n = 0;
    while (n < cap && src[n] != '\0') ++n;
    return std::string(src, n);
}

void configure_nonblocking_udp(SOCKET s)
{
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
    BOOL new_behavior = FALSE;
    DWORD bytes_returned = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &new_behavior, sizeof(new_behavior),
             nullptr, 0, &bytes_returned, nullptr, nullptr);
}

} // namespace

struct MpSession::Impl {
    bool wsa_ready = false;
    SOCKET sock = INVALID_SOCKET;
    sockaddr_storage peer_addr{};
    int peer_addr_len = 0;
    bool has_peer_addr = false;
    bool just_connected_flag = false;

    std::string local_name = "Player";
    std::string local_look = "jett";
    std::uint32_t local_pass_hash = 0;
    int local_rank_tier = 4;
    int local_rank_rr = 0;

    std::uint32_t send_seq = 0;
    std::uint32_t shot_id_gen = 0;
    std::uint32_t kill_event_gen = 0;
    std::uint32_t chat_msg_gen = 0;
    std::uint64_t remote_shot_serial = 0;

    std::uint64_t last_recv_us = 0;
    std::uint64_t last_send_state_us = 0;
    std::uint64_t last_ping_us = 0;
    std::uint64_t last_hello_us = 0;

    // Packet loss tracking
    std::uint32_t last_remote_seq = 0;
    std::uint32_t recv_packets_win = 0;
    std::uint32_t expected_packets_win = 0;

    // Smooth remote state interpolation
    struct RemoteSample {
        PktState st{};
        std::uint64_t recv_us = 0;
    };
    std::optional<RemoteSample> curr_remote;
    std::optional<RemoteSample> prev_remote;
    double walk_time_acc = 0.0;
    double air_time_acc = 0.0;
    bool was_airborne = false;

    // Retransmit queues (redundancy against UDP packet drops)
    struct ReliableShot { PktShot pkt; int remaining_sends = 3; };
    struct ReliableKill { PktKillNotify pkt; int remaining_sends = 4; };
    struct ReliableChat { PktChat pkt; int remaining_sends = 3; };
    std::vector<ReliableShot> out_shots;
    std::vector<ReliableKill> out_kills;
    std::vector<ReliableChat> out_chats;

    std::deque<std::uint32_t> seen_shot_ids;
    std::deque<std::uint32_t> seen_kill_ids;
    std::deque<std::uint32_t> seen_chat_ids;
    std::vector<MpRemoteShotEvent> incoming_shots;
    std::vector<MpChatMessage> incoming_chats;

    bool dedup(std::deque<std::uint32_t>& ring, std::uint32_t id)
    {
        if (std::ranges::find(ring, id) != ring.end()) return false;
        ring.push_back(id);
        if (ring.size() > 64) ring.pop_front();
        return true;
    }

    void close_socket()
    {
        if (sock != INVALID_SOCKET) {
            if (has_peer_addr) {
                PktBye bye{};
                sendto(sock, reinterpret_cast<const char*>(&bye), sizeof(bye), 0,
                       reinterpret_cast<const sockaddr*>(&peer_addr), peer_addr_len);
            }
            closesocket(sock);
            sock = INVALID_SOCKET;
        }
        has_peer_addr = false;
        peer_addr_len = 0;
        curr_remote.reset();
        prev_remote.reset();
        out_shots.clear();
        out_kills.clear();
        out_chats.clear();
        seen_shot_ids.clear();
        seen_kill_ids.clear();
        seen_chat_ids.clear();
        incoming_shots.clear();
        incoming_chats.clear();
        send_seq = 0;
        last_remote_seq = 0;
        recv_packets_win = 0;
        expected_packets_win = 0;
    }

    template <class Pkt>
    void send_pkt(const Pkt& p)
    {
        if (sock == INVALID_SOCKET || !has_peer_addr) return;
        sendto(sock, reinterpret_cast<const char*>(&p), static_cast<int>(sizeof(Pkt)), 0,
               reinterpret_cast<const sockaddr*>(&peer_addr), peer_addr_len);
    }
};

MpSession::MpSession() : impl_(new Impl())
{
    WSADATA wsa{};
    impl_->wsa_ready = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
}

MpSession::~MpSession()
{
    stop();
    if (impl_) {
        if (impl_->wsa_ready) WSACleanup();
        delete impl_;
        impl_ = nullptr;
    }
}

std::vector<std::string> MpSession::discover_local_ips() const
{
    std::vector<std::string> hamachi;
    std::vector<std::string> lan;
    if (!impl_ || !impl_->wsa_ready) return {};

    ULONG buf_len = 16384;
    std::vector<std::uint8_t> buf(buf_len);
    auto* addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
    ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST,
                                    nullptr, addrs, &buf_len);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buf.resize(buf_len);
        addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST,
                                  nullptr, addrs, &buf_len);
    }
    if (rc != NO_ERROR) return {};

    for (auto* ad = addrs; ad != nullptr; ad = ad->Next) {
        if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* ua = ad->FirstUnicastAddress; ua != nullptr; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(ua->Address.lpSockaddr);
            char ip_buf[INET_ADDRSTRLEN]{};
            if (!inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf))) continue;
            const std::string ip(ip_buf);
            if (ip.starts_with("25.")) {
                hamachi.push_back(ip + " (Hamachi)");
            } else {
                lan.push_back(ip);
            }
        }
    }
    std::vector<std::string> result;
    result.insert(result.end(), hamachi.begin(), hamachi.end());
    result.insert(result.end(), lan.begin(), lan.end());
    return result;
}

bool MpSession::start_host(std::uint16_t port, const std::string& player_name, const std::string& look,
                           const std::string& password, int rank_tier, int rank_rr)
{
    stop();
    if (!impl_->wsa_ready) {
        status_text_ = "WSAStartup failed";
        return false;
    }
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        status_text_ = "Cannot create UDP socket";
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        closesocket(s);
        status_text_ = "Port bind failed (in use?)";
        return false;
    }
    configure_nonblocking_udp(s);

    impl_->sock = s;
    impl_->local_name = player_name.empty() ? "Host" : player_name;
    impl_->local_look = look.empty() ? "jett" : look;
    impl_->local_pass_hash = fnv1a_pass(password);
    impl_->local_rank_tier = std::clamp(rank_tier, 0, 9);
    impl_->local_rank_rr = std::clamp(rank_rr, 0, 100);
    is_host_ = true;
    port_ = port;
    mode_ = MpMode::hosting;
    peer_name_.clear();
    peer_rank_tier_ = 4;
    peer_rank_rr_ = 0;
    my_kills_ = 0;
    peer_kills_ = 0;
    rtt_ms_ = 0.0f;
    packet_loss_pct_ = 0.0f;
    status_text_ = "Hosting on UDP :" + std::to_string(port) + " (Waiting...)";
    return true;
}

bool MpSession::start_join(const std::string& ip, std::uint16_t port,
                           const std::string& player_name, const std::string& look,
                           const std::string& password, int rank_tier, int rank_rr)
{
    stop();
    if (!impl_->wsa_ready) {
        status_text_ = "WSAStartup failed";
        return false;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    addrinfo* res = nullptr;
    const std::string port_s = std::to_string(port);
    if (getaddrinfo(ip.c_str(), port_s.c_str(), &hints, &res) != 0 || !res) {
        status_text_ = "Invalid IP: " + ip;
        return false;
    }
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        freeaddrinfo(res);
        status_text_ = "Cannot create UDP socket";
        return false;
    }
    sockaddr_in local_bind{};
    local_bind.sin_family = AF_INET;
    local_bind.sin_addr.s_addr = INADDR_ANY;
    local_bind.sin_port = 0;
    if (bind(s, reinterpret_cast<const sockaddr*>(&local_bind), sizeof(local_bind)) == SOCKET_ERROR) {
        closesocket(s);
        freeaddrinfo(res);
        status_text_ = "Client socket bind failed";
        return false;
    }
    configure_nonblocking_udp(s);

    std::memcpy(&impl_->peer_addr, res->ai_addr, res->ai_addrlen);
    impl_->peer_addr_len = static_cast<int>(res->ai_addrlen);
    impl_->has_peer_addr = true;
    freeaddrinfo(res);

    impl_->sock = s;
    impl_->local_name = player_name.empty() ? "Client" : player_name;
    impl_->local_look = look.empty() ? "reyna" : look;
    impl_->local_pass_hash = fnv1a_pass(password);
    impl_->local_rank_tier = std::clamp(rank_tier, 0, 9);
    impl_->local_rank_rr = std::clamp(rank_rr, 0, 100);
    is_host_ = false;
    port_ = port;
    mode_ = MpMode::joining;
    peer_name_.clear();
    peer_rank_tier_ = 4;
    peer_rank_rr_ = 0;
    my_kills_ = 0;
    peer_kills_ = 0;
    rtt_ms_ = 0.0f;
    packet_loss_pct_ = 0.0f;
    impl_->last_recv_us = now_us();
    impl_->last_hello_us = 0;
    status_text_ = "Connecting to " + ip + ":" + port_s + "...";
    return true;
}

void MpSession::stop()
{
    if (impl_) impl_->close_socket();
    mode_ = MpMode::offline;
    is_host_ = false;
    peer_name_.clear();
    rtt_ms_ = 0.0f;
    packet_loss_pct_ = 0.0f;
    status_text_ = "Offline";
}

void MpSession::notify_local_died()
{
    if (!impl_ || mode_ != MpMode::connected) return;
    ++peer_kills_;
    PktKillNotify pkt{};
    pkt.event_id = ++impl_->kill_event_gen;
    impl_->out_kills.push_back({pkt, 5});
}

void MpSession::step(double dt_seconds, const MpLocalState& local,
                     std::vector<av::sim::NetworkHitDealt> hits_dealt,
                     bool local_fired_this_frame,
                     av::sim::Vec3 shot_origin, av::sim::Vec3 shot_dir, av::sim::Vec3 shot_end)
{
    if (!impl_ || impl_->sock == INVALID_SOCKET || mode_ == MpMode::offline) return;
    impl_->local_name = local.name.empty() ? impl_->local_name : local.name;
    impl_->local_look = local.look.empty() ? impl_->local_look : local.look;
    const std::uint64_t t_us = now_us();

    // 1. Drain incoming UDP packets
    std::array<char, 512> rx{};
    for (int iter = 0; iter < 64; ++iter) {
        sockaddr_storage from{};
        int from_len = sizeof(from);
        const int n = recvfrom(impl_->sock, rx.data(), static_cast<int>(rx.size()), 0,
                               reinterpret_cast<sockaddr*>(&from), &from_len);
        if (n <= 0) break;
        if (n < static_cast<int>(sizeof(PktHeader))) continue;
        PktHeader hdr{};
        std::memcpy(&hdr, rx.data(), sizeof(hdr));
        if (hdr.magic != kMagic || hdr.version != kProtoVersion) continue;

        if (is_host_ && mode_ == MpMode::hosting && hdr.type == PktType::hello &&
            n >= static_cast<int>(sizeof(PktHello))) {
            PktHello p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (impl_->local_pass_hash != 0 && p.pass_hash != impl_->local_pass_hash) {
                continue;
            }
            impl_->peer_addr = from;
            impl_->peer_addr_len = from_len;
            impl_->has_peer_addr = true;
            impl_->last_recv_us = t_us;
            peer_name_ = read_str(p.name, sizeof(p.name));
            if (peer_name_.empty()) peer_name_ = "Client";
            peer_rank_tier_ = std::clamp<int>(p.rank_tier, 0, 9);
            peer_rank_rr_ = std::clamp<int>(p.rank_rr, 0, 100);
            mode_ = MpMode::connected;
            impl_->just_connected_flag = true;
            status_text_ = "Connected: " + peer_name_;
            PktHelloAck ack{};
            copy_str(ack.name, sizeof(ack.name), impl_->local_name);
            copy_str(ack.look, sizeof(ack.look), impl_->local_look);
            ack.rank_tier = static_cast<std::uint8_t>(impl_->local_rank_tier);
            ack.rank_rr = static_cast<std::uint8_t>(impl_->local_rank_rr);
            impl_->send_pkt(ack);
            continue;
        }

        impl_->last_recv_us = t_us;
        if (hdr.type == PktType::hello_ack && n >= static_cast<int>(sizeof(PktHelloAck))) {
            PktHelloAck ack{};
            std::memcpy(&ack, rx.data(), sizeof(ack));
            peer_name_ = read_str(ack.name, sizeof(ack.name));
            if (peer_name_.empty()) peer_name_ = "Host";
            peer_rank_tier_ = std::clamp<int>(ack.rank_tier, 0, 9);
            peer_rank_rr_ = std::clamp<int>(ack.rank_rr, 0, 100);
            if (mode_ != MpMode::connected) {
                mode_ = MpMode::connected;
                impl_->just_connected_flag = true;
            }
            status_text_ = "Connected: " + peer_name_;
        } else if (hdr.type == PktType::hello && is_host_ && n >= static_cast<int>(sizeof(PktHello))) {
            PktHello p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (impl_->local_pass_hash != 0 && p.pass_hash != impl_->local_pass_hash) continue;
            peer_rank_tier_ = std::clamp<int>(p.rank_tier, 0, 9);
            peer_rank_rr_ = std::clamp<int>(p.rank_rr, 0, 100);
            PktHelloAck ack{};
            copy_str(ack.name, sizeof(ack.name), impl_->local_name);
            copy_str(ack.look, sizeof(ack.look), impl_->local_look);
            ack.rank_tier = static_cast<std::uint8_t>(impl_->local_rank_tier);
            ack.rank_rr = static_cast<std::uint8_t>(impl_->local_rank_rr);
            impl_->send_pkt(ack);
        } else if (hdr.type == PktType::state && n >= static_cast<int>(sizeof(PktState))) {
            PktState st{};
            std::memcpy(&st, rx.data(), sizeof(st));
            if (st.seq >= impl_->last_remote_seq || impl_->last_remote_seq == 0) {
                if (impl_->last_remote_seq > 0 && st.seq > impl_->last_remote_seq) {
                    impl_->expected_packets_win += (st.seq - impl_->last_remote_seq);
                    impl_->recv_packets_win += 1;
                    if (impl_->expected_packets_win >= 60) {
                        const float lost = static_cast<float>(
                            impl_->expected_packets_win - std::min(impl_->recv_packets_win, impl_->expected_packets_win));
                        packet_loss_pct_ = (lost / static_cast<float>(impl_->expected_packets_win)) * 100.0f;
                        impl_->expected_packets_win = 0;
                        impl_->recv_packets_win = 0;
                    }
                }
                impl_->last_remote_seq = st.seq;
                if (impl_->curr_remote) impl_->prev_remote = impl_->curr_remote;
                impl_->curr_remote = Impl::RemoteSample{st, t_us};
                const auto rname = read_str(st.name, sizeof(st.name));
                if (!rname.empty()) peer_name_ = rname;
                if (mode_ != MpMode::connected) {
                    mode_ = MpMode::connected;
                    impl_->just_connected_flag = true;
                    status_text_ = "Connected: " + peer_name_;
                }
            }
        } else if (hdr.type == PktType::shot && n >= static_cast<int>(sizeof(PktShot))) {
            PktShot p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (impl_->dedup(impl_->seen_shot_ids, p.shot_id)) {
                ++impl_->remote_shot_serial;
                MpRemoteShotEvent ev;
                ev.origin = {p.origin[0], p.origin[1], p.origin[2]};
                ev.direction = {p.dir[0], p.dir[1], p.dir[2]};
                ev.hit_point = {p.hit_point[0], p.hit_point[1], p.hit_point[2]};
                ev.hit_us = (p.hit_peer != 0);
                ev.hit_zone = p.hit_zone == 0 ? av::sim::HitZone::head
                    : p.hit_zone == 2 ? av::sim::HitZone::legs : av::sim::HitZone::body;
                ev.damage = static_cast<double>(p.damage);
                impl_->incoming_shots.push_back(ev);
            }
        } else if (hdr.type == PktType::kill_notify && n >= static_cast<int>(sizeof(PktKillNotify))) {
            PktKillNotify p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (impl_->dedup(impl_->seen_kill_ids, p.event_id)) {
                ++my_kills_;
            }
        } else if (hdr.type == PktType::ping && n >= static_cast<int>(sizeof(PktPing))) {
            PktPing p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            PktPong pong{};
            pong.send_us = p.send_us;
            impl_->send_pkt(pong);
        } else if (hdr.type == PktType::pong && n >= static_cast<int>(sizeof(PktPong))) {
            PktPong p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (t_us >= p.send_us) {
                const float sample_ms = static_cast<float>(t_us - p.send_us) / 1000.0f;
                rtt_ms_ = (rtt_ms_ <= 0.01f) ? sample_ms : (rtt_ms_ * 0.7f + sample_ms * 0.3f);
            }
        } else if (hdr.type == PktType::chat && n >= static_cast<int>(sizeof(PktChat))) {
            PktChat p{};
            std::memcpy(&p, rx.data(), sizeof(p));
            if (impl_->dedup(impl_->seen_chat_ids, p.msg_id)) {
                MpChatMessage msg;
                msg.sender = read_str(p.sender, sizeof(p.sender));
                if (msg.sender.empty()) msg.sender = peer_name_.empty() ? "Peer" : peer_name_;
                msg.text = read_str(p.text, sizeof(p.text));
                if (!msg.text.empty()) {
                    impl_->incoming_chats.push_back(std::move(msg));
                }
            }
        } else if (hdr.type == PktType::bye) {
            impl_->curr_remote.reset();
            impl_->prev_remote.reset();
            impl_->has_peer_addr = false;
            peer_name_.clear();
            if (is_host_) {
                mode_ = MpMode::hosting;
                status_text_ = "Peer left. Hosting on :" + std::to_string(port_);
            } else {
                stop();
                status_text_ = "Host closed match";
                return;
            }
        }
    }

    // 2. Connection handshake & keepalive timeouts
    if (mode_ == MpMode::joining) {
        if (t_us - impl_->last_hello_us > 100'000ULL) {
            impl_->last_hello_us = t_us;
            PktHello hello{};
            copy_str(hello.name, sizeof(hello.name), impl_->local_name);
            copy_str(hello.look, sizeof(hello.look), impl_->local_look);
            hello.pass_hash = impl_->local_pass_hash;
            hello.rank_tier = static_cast<std::uint8_t>(impl_->local_rank_tier);
            hello.rank_rr = static_cast<std::uint8_t>(impl_->local_rank_rr);
            impl_->send_pkt(hello);
        }
        return;
    }
    if (mode_ != MpMode::connected) return;

    if (t_us - impl_->last_recv_us > 6'000'000ULL) {
        impl_->curr_remote.reset();
        impl_->prev_remote.reset();
        impl_->has_peer_addr = false;
        peer_name_.clear();
        if (is_host_) {
            mode_ = MpMode::hosting;
            status_text_ = "Peer timed out. Hosting on :" + std::to_string(port_);
        } else {
            stop();
            status_text_ = "Connection timed out";
        }
        return;
    }

    // Advance smooth remote animation clock
    if (impl_->curr_remote) {
        const auto& st = impl_->curr_remote->st;
        const float hspd = std::hypot(st.vel[0], st.vel[2]);
        if (hspd > 0.35f && st.grounded) {
            impl_->walk_time_acc += dt_seconds;
        }
        if (!st.grounded) {
            impl_->air_time_acc = impl_->was_airborne ? (impl_->air_time_acc + dt_seconds) : 0.0;
        } else {
            impl_->air_time_acc = 0.0;
        }
        impl_->was_airborne = (st.grounded == 0);
    }

    // 3. Send local state snapshot (up to ~128 Hz / 8ms interval)
    if (t_us - impl_->last_send_state_us >= 7'500ULL) {
        impl_->last_send_state_us = t_us;
        PktState st{};
        st.seq = ++impl_->send_seq;
        st.pos[0] = static_cast<float>(local.position.x);
        st.pos[1] = static_cast<float>(local.position.y);
        st.pos[2] = static_cast<float>(local.position.z);
        st.vel[0] = static_cast<float>(local.velocity.x);
        st.vel[1] = static_cast<float>(local.velocity.y);
        st.vel[2] = static_cast<float>(local.velocity.z);
        st.yaw = static_cast<float>(local.yaw);
        st.pitch = static_cast<float>(local.pitch);
        st.crouch = static_cast<float>(local.crouch);
        st.alive = local.alive ? 1 : 0;
        st.grounded = local.grounded ? 1 : 0;
        st.reloading = local.reloading ? 1 : 0;
        st.ads = local.ads ? 1 : 0;
        st.hp = static_cast<float>(local.health);
        st.armor = static_cast<float>(local.armor);
        copy_str(st.weapon, sizeof(st.weapon), local.weapon);
        copy_str(st.look, sizeof(st.look), local.look);
        copy_str(st.name, sizeof(st.name), local.name);
        impl_->send_pkt(st);
    }

    // 4. Queue local hits/shots cleanly with redundancy
    if (!hits_dealt.empty()) {
        for (const auto& h : hits_dealt) {
            PktShot pkt{};
            pkt.shot_id = ++impl_->shot_id_gen;
            pkt.origin[0] = static_cast<float>(h.origin.x);
            pkt.origin[1] = static_cast<float>(h.origin.y);
            pkt.origin[2] = static_cast<float>(h.origin.z);
            pkt.dir[0] = static_cast<float>(h.direction.x);
            pkt.dir[1] = static_cast<float>(h.direction.y);
            pkt.dir[2] = static_cast<float>(h.direction.z);
            pkt.hit_point[0] = static_cast<float>(h.hitPoint.x);
            pkt.hit_point[1] = static_cast<float>(h.hitPoint.y);
            pkt.hit_point[2] = static_cast<float>(h.hitPoint.z);
            pkt.hit_peer = 1;
            pkt.hit_zone = h.zone == av::sim::HitZone::head ? 0 : h.zone == av::sim::HitZone::legs ? 2 : 1;
            pkt.damage = static_cast<float>(h.damage);
            impl_->out_shots.push_back({pkt, 3});
        }
    } else if (local_fired_this_frame) {
        PktShot pkt{};
        pkt.shot_id = ++impl_->shot_id_gen;
        pkt.origin[0] = static_cast<float>(shot_origin.x);
        pkt.origin[1] = static_cast<float>(shot_origin.y);
        pkt.origin[2] = static_cast<float>(shot_origin.z);
        pkt.dir[0] = static_cast<float>(shot_dir.x);
        pkt.dir[1] = static_cast<float>(shot_dir.y);
        pkt.dir[2] = static_cast<float>(shot_dir.z);
        pkt.hit_point[0] = static_cast<float>(shot_end.x);
        pkt.hit_point[1] = static_cast<float>(shot_end.y);
        pkt.hit_point[2] = static_cast<float>(shot_end.z);
        pkt.hit_peer = 0;
        impl_->out_shots.push_back({pkt, 2});
    }

    for (auto& rs : impl_->out_shots) {
        if (rs.remaining_sends > 0) {
            impl_->send_pkt(rs.pkt);
            --rs.remaining_sends;
        }
    }
    std::erase_if(impl_->out_shots, [](const Impl::ReliableShot& r) { return r.remaining_sends <= 0; });

    for (auto& rk : impl_->out_kills) {
        if (rk.remaining_sends > 0) {
            impl_->send_pkt(rk.pkt);
            --rk.remaining_sends;
        }
    }
    std::erase_if(impl_->out_kills, [](const Impl::ReliableKill& r) { return r.remaining_sends <= 0; });

    for (auto& rc : impl_->out_chats) {
        if (rc.remaining_sends > 0) {
            impl_->send_pkt(rc.pkt);
            --rc.remaining_sends;
        }
    }
    std::erase_if(impl_->out_chats, [](const Impl::ReliableChat& r) { return r.remaining_sends <= 0; });

    // 5. Periodic RTT ping (4 Hz)
    if (t_us - impl_->last_ping_us >= 250'000ULL) {
        impl_->last_ping_us = t_us;
        PktPing ping{};
        ping.send_us = t_us;
        impl_->send_pkt(ping);
    }
}

std::optional<av::sim::NetworkPeerSnapshot> MpSession::peer_snapshot() const
{
    if (!impl_ || mode_ != MpMode::connected || !impl_->curr_remote) {
        return std::nullopt;
    }
    const auto& cur = *impl_->curr_remote;
    const auto& st = cur.st;
    const double extrap_s = std::clamp(
        static_cast<double>(now_us() - cur.recv_us) / 1e6, 0.0, 0.055);

    av::sim::NetworkPeerSnapshot out{};
    out.active = true;
    out.position = {
        static_cast<double>(st.pos[0]) + static_cast<double>(st.vel[0]) * extrap_s,
        static_cast<double>(st.pos[1]) + static_cast<double>(st.vel[1]) * extrap_s,
        static_cast<double>(st.pos[2]) + static_cast<double>(st.vel[2]) * extrap_s,
    };
    out.velocity = {st.vel[0], st.vel[1], st.vel[2]};
    out.yaw = static_cast<double>(st.yaw);
    out.pitch = static_cast<double>(st.pitch);
    out.crouch = static_cast<double>(st.crouch);
    out.alive = (st.alive != 0);
    out.grounded = (st.grounded != 0);
    out.reloading = (st.reloading != 0);
    out.ads = (st.ads != 0);
    out.moving = std::hypot(st.vel[0], st.vel[2]) > 0.35f;
    out.walkTime = impl_->walk_time_acc;
    out.airPhase = out.grounded ? 0 : (st.vel[1] > 0.2f ? 1 : 2);
    out.airTime = impl_->air_time_acc;
    out.health = static_cast<double>(st.hp);
    out.armor = static_cast<double>(st.armor);
    out.name = peer_name_.empty() ? "Peer" : peer_name_;
    out.look = read_str(st.look, sizeof(st.look));
    if (out.look.empty()) out.look = "jett";
    out.weapon = read_str(st.weapon, sizeof(st.weapon));
    if (out.weapon.empty()) out.weapon = "vandal";
    out.shotSerial = impl_->remote_shot_serial;
    return out;
}

std::vector<MpRemoteShotEvent> MpSession::drain_remote_shots()
{
    if (!impl_) return {};
    auto out = std::move(impl_->incoming_shots);
    impl_->incoming_shots.clear();
    return out;
}

void MpSession::send_chat(const std::string& text)
{
    if (!impl_ || mode_ != MpMode::connected || text.empty()) return;
    PktChat pkt{};
    pkt.msg_id = ++impl_->chat_msg_gen;
    copy_str(pkt.sender, sizeof(pkt.sender), impl_->local_name);
    copy_str(pkt.text, sizeof(pkt.text), text);
    impl_->out_chats.push_back({pkt, 3});
}

std::vector<MpChatMessage> MpSession::drain_remote_chat()
{
    if (!impl_) return {};
    auto out = std::move(impl_->incoming_chats);
    impl_->incoming_chats.clear();
    return out;
}

bool MpSession::consume_just_connected() noexcept
{
    if (!impl_ || !impl_->just_connected_flag) return false;
    impl_->just_connected_flag = false;
    return true;
}

} // namespace aimval
