// tbmatch - matchmaking, introducer and relay server for Team Buddies online play (2-6 players).
//
// One UDP port. A game asks for a quick match (fullest open public room with the same build and
// disc, or a new one it hosts), a private room (short code to share) or a room by code. Members
// get everyone's public address as the server sees it plus the LAN address they report, so the
// games can punch holes and play peer to peer. The host's START closes the room to joins; from then
// on the server only relays, per pair, for members that bound to it with their member key. The wire
// format and the client flow are documented in tbmatch_proto.h.
//
// Hardening: stateless address cookies before any state or larger reply (no amplification, no
// spoofed members); keyed MACs on every member message; per-IP token buckets; fixed caps on every
// table; keyed hashing for client-chosen keys; malformed input dropped silently; single-threaded.
// State is memory only, except the 32-byte key in TBMATCH_KEY_FILE (cookies survive a restart).
// Logs carry counts only, never addresses, tickets or keys.
//
// Build (Linux): g++ -std=c++17 -O2 -Wall -Wextra -static -o tbmatch tbmatch.cpp
// Run:           TBMATCH_KEY_FILE=/data/tbmatch.key tbmatch [--port 7847]
// Health:        tbmatch --health [--port 7847]      (exit 0 = a local PING got its PONG)
#include "tbmatch_proto.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

using namespace tbm;

namespace {

// ---------------------------------------------------------------- limits (ms unless noted)
#ifndef TBM_MEMBER_TIMEOUT_MS
#define TBM_MEMBER_TIMEOUT_MS 10000
#endif
#ifndef TBM_RELAY_IDLE_MS
#define TBM_RELAY_IDLE_MS 60000
#endif
#ifndef TBM_LOBBY_MAX_MS
#define TBM_LOBBY_MAX_MS (30 * 60 * 1000)
#endif
const uint64_t MEMBER_TIMEOUT_MS = TBM_MEMBER_TIMEOUT_MS; // lobby: silent member removed
const uint64_t RELAY_IDLE_MS = TBM_RELAY_IDLE_MS;         // started room dropped when idle
const uint64_t LOBBY_MAX_MS = TBM_LOBBY_MAX_MS;           // lobby (and its code) hard lifetime
const uint64_t COOKIE_EPOCH_MS = 30000;                   // cookie valid 1-2 epochs
const uint64_t HOUSE_MS = 250, STATS_MS = 60000;
const size_t MAX_ROOMS = 4096;
const int MAX_MEMBERS_PER_IP = 16; // generous: CGNAT puts many players behind one IP
const double CTRL_RATE = 20, CTRL_BURST = 40;            // control packets/s per IP
const double JOINFAIL_RATE = 0.2, JOINFAIL_BURST = 10;   // wrong room codes per IP
// relayed packets per sending member. The host (member 0) has more: it sends to every other player, and passes on
// what two players who cannot reach each other send (6 players, all relayed: about 1500 packets/s).
const double RELAY_PPS = 400, RELAY_PPS_BURST = 800, RELAY_HOST_PPS = 1800, RELAY_HOST_PPS_BURST = 3600;
const double RELAY_BPS = 256 * 1024, RELAY_BPS_BURST = 512 * 1024, RELAY_HOST_BPS = 512 * 1024, RELAY_HOST_BPS_BURST = 1024 * 1024;
const size_t LIMIT_SLOTS = 1 << 16; // per-IP buckets, indexed by keyed hash (fixed memory)

volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

void log_line(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void log_line(const char* fmt, ...) {
    char ts[32];
    time_t t = time(nullptr);
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", &tmv);
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    printf("%s %s\n", ts, msg);
    fflush(stdout);
}

uint64_t now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

bool random_bytes(void* p, size_t n) {
    uint8_t* b = (uint8_t*)p;
    while (n) {
        ssize_t r = getrandom(b, n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        b += r;
        n -= (size_t)r;
    }
    return true;
}

// ---------------------------------------------------------------- keys
uint8_t g_kcookie[16], g_khash[16];

struct KeyedHash { // client-chosen keys must not be able to force hash collisions
    size_t operator()(uint64_t x) const { return (size_t)siphash24(g_khash, &x, sizeof x); }
};

// ---------------------------------------------------------------- basic types
struct Endpoint {
    uint32_t ip = 0;   // network order
    uint16_t port = 0; // network order
    bool operator==(const Endpoint& o) const { return ip == o.ip && port == o.port; }
    bool operator!=(const Endpoint& o) const { return !(*this == o); }
};
sockaddr_in sa_of(const Endpoint& e) {
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = e.ip;
    a.sin_port = e.port;
    return a;
}

struct Bucket {
    double tokens = -1; // < 0: never used, starts full
    uint64_t last = 0;
    void refill(double rate, double burst, uint64_t t) {
        if (tokens < 0) {
            tokens = burst;
            last = t;
        } else if (t > last) {
            tokens = std::min(burst, tokens + (double)(t - last) * rate / 1000.0);
            last = t;
        }
    }
    bool has(double rate, double burst, uint64_t t, double cost = 1) {
        refill(rate, burst, t);
        return tokens >= cost;
    }
    bool take(double rate, double burst, uint64_t t, double cost = 1) {
        if (!has(rate, burst, t, cost)) return false;
        tokens -= cost;
        return true;
    }
};

struct Member {
    bool used = false;
    uint64_t ticket = 0;
    Endpoint pub;          // last address seen from it (validated by cookie)
    uint32_t count_ip = 0; // the IP its per-IP count was charged to
    Addr4 lan = {};
    uint64_t last = 0;     // last authenticated message
    uint8_t key[16] = {};
    bool bound = false;    // relay
    Endpoint relay;
    Bucket pps, bps;
    bool seq_init = false;
    uint32_t seq_hi = 0;
    uint64_t seq_win = 0;
};

struct RoomS {
    uint32_t id = 0;
    char code[CODE_LEN] = {};
    bool is_public = false;
    uint8_t state = ROOM_LOBBY;
    uint16_t rev = 0;
    uint64_t build = 0, disc = 0;
    uint8_t nonce[16] = {};
    uint64_t created = 0, active = 0;
    Member m[ROOM_SLOTS];
    int count() const {
        int n = 0;
        for (const Member& x : m) n += x.used;
        return n;
    }
};

struct Stats {
    uint64_t rx = 0, malformed = 0, ratelimited = 0, cookies = 0, bad_mac = 0, relay_drop = 0;
    uint64_t relay_pkts = 0, relay_bytes = 0, send_fail = 0, errors = 0, rooms_made = 0, starts = 0;
};

// ---------------------------------------------------------------- state
int g_sock = -1;
std::unordered_map<uint32_t, RoomS> g_rooms;                // id (server random) -> room
std::unordered_map<uint64_t, uint32_t> g_codes;             // packed code (server random) -> id
std::unordered_map<uint64_t, uint32_t, KeyedHash> g_tickets; // member ticket -> room id
std::unordered_map<uint64_t, int, KeyedHash> g_ip_members;  // ip -> members charged to it
std::vector<Bucket> g_ctrl, g_joinfail;                     // LIMIT_SLOTS each
Stats g_st;

size_t limit_slot(uint32_t ip) { return (size_t)siphash24(g_khash, &ip, sizeof ip) & (LIMIT_SLOTS - 1); }

uint64_t code_key(const char* c) {
    uint64_t k = 0;
    memcpy(&k, c, CODE_LEN);
    return k;
}
bool normalize_code(const char* in, char* out) {
    for (int i = 0; i < CODE_LEN; i++) {
        char c = in[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        bool ok = false;
        for (int j = 0; j < 32; j++) ok |= CODE_ALPHABET[j] == c;
        if (!ok) return false;
        out[i] = c;
    }
    return true;
}

// Only private / CGNAT / link-local LAN addresses are passed to peers (no aiming punches at others).
Addr4 sanitize_lan(const Addr4& a) {
    uint32_t ip = ntohl(a.ip);
    bool priv = (ip >> 24) == 10 || (ip >> 20) == (172u << 4 | 1) || (ip >> 16) == (192u << 8 | 168) ||
                (ip >> 16) == (169u << 8 | 254) || (ip >> 22) == (100u << 2 | 1);
    if (!priv || a.port == 0) return Addr4{0, 0};
    return a;
}

// ---------------------------------------------------------------- sending
template <class T> void init(T& p, uint8_t type) {
    memset(&p, 0, sizeof p);
    p.h.magic = MAGIC;
    p.h.version = VERSION;
    p.h.type = type;
}
void send_raw(const void* p, size_t n, const Endpoint& to) {
    sockaddr_in a = sa_of(to);
    if (sendto(g_sock, p, n, MSG_DONTWAIT, (const sockaddr*)&a, sizeof a) < 0) g_st.send_fail++;
}
template <class T> void send_pkt(const T& p, const Endpoint& to) { send_raw(&p, sizeof p, to); }

uint64_t cookie_for(const Endpoint& e, uint64_t epoch) {
    uint8_t b[14];
    memcpy(b, &e.ip, 4);
    memcpy(b + 4, &e.port, 2);
    memcpy(b + 6, &epoch, 8);
    return siphash24(g_kcookie, b, sizeof b);
}
uint64_t cookie_now(const Endpoint& e, uint64_t t) { return cookie_for(e, t / COOKIE_EPOCH_MS); }
bool cookie_ok(const Endpoint& e, uint64_t c, uint64_t t) {
    uint64_t ep = t / COOKIE_EPOCH_MS;
    return mac_equal(c, cookie_for(e, ep)) || (ep > 0 && mac_equal(c, cookie_for(e, ep - 1)));
}

void send_cookie(uint64_t ticket, const Endpoint& to, uint64_t t) {
    Cookie c;
    init(c, T_COOKIE);
    c.ticket = ticket;
    c.cookie = cookie_now(to, t);
    send_pkt(c, to);
    g_st.cookies++;
}
void send_error(uint64_t ticket, uint8_t code, const Endpoint& to) {
    Error e;
    init(e, T_ERROR);
    e.ticket = ticket;
    e.code = code;
    send_pkt(e, to);
}

void send_room_to(const RoomS& r, int s, uint64_t t) {
    const Member& me = r.m[s];
    Room p;
    init(p, T_ROOM);
    p.ticket = me.ticket;
    p.cookie = cookie_now(me.pub, t);
    p.room = r.id;
    p.rev = r.rev;
    p.state = r.state;
    p.you = (uint8_t)s;
    memcpy(p.code, r.code, CODE_LEN);
    for (int i = 0; i < ROOM_SLOTS; i++) {
        const Member& x = r.m[i];
        if (!x.used) continue;
        p.m[i].flags = MEMBER_PRESENT;
        p.m[i].pub.ip = x.pub.ip;
        p.m[i].pub.port = x.pub.port;
        p.m[i].lan = x.lan;
    }
    send_pkt(p, me.pub);
}
void push_room(const RoomS& r, uint64_t t) {
    for (int i = 0; i < ROOM_SLOTS; i++)
        if (r.m[i].used) send_room_to(r, i, t);
}
void room_changed(RoomS& r, uint64_t t) {
    r.rev++;
    push_room(r, t);
}

void send_joined(const RoomS& r, int s, uint64_t t) {
    const Member& me = r.m[s];
    Joined j;
    init(j, T_JOINED);
    j.ticket = me.ticket;
    j.cookie = cookie_now(me.pub, t);
    j.room = r.id;
    j.slot = (uint8_t)s;
    memcpy(j.code, r.code, CODE_LEN);
    memcpy(j.key, me.key, 16);
    memcpy(j.nonce, r.nonce, 16);
    send_pkt(j, me.pub);
}

// ---------------------------------------------------------------- rooms and members
void forget_member(Member& m) {
    auto it = g_ip_members.find(m.count_ip);
    if (it != g_ip_members.end() && --it->second <= 0) g_ip_members.erase(it);
    g_tickets.erase(m.ticket);
    m = Member();
}

void delete_room(uint32_t id) {
    auto it = g_rooms.find(id);
    if (it == g_rooms.end()) return;
    for (Member& m : it->second.m)
        if (m.used) forget_member(m);
    g_codes.erase(code_key(it->second.code));
    g_rooms.erase(it);
}

void close_room(uint32_t id, uint8_t reason) { // tells every remaining member, then deletes
    auto it = g_rooms.find(id);
    if (it == g_rooms.end()) return;
    for (const Member& m : it->second.m)
        if (m.used) send_error(m.ticket, reason, m.pub);
    delete_room(id);
}

// Removes slot s. The room may be deleted: callers must not touch r afterwards.
void remove_member(RoomS& r, int s, uint64_t t, bool tell_removed) {
    Member& m = r.m[s];
    if (!m.used) return;
    if (tell_removed) send_error(m.ticket, ERR_NOT_MEMBER, m.pub);
    forget_member(m);
    uint32_t id = r.id;
    if (r.state == ROOM_LOBBY && s == 0) {
        close_room(id, ERR_ROOM_CLOSED);
        return;
    }
    if (r.count() == 0) {
        delete_room(id);
        return;
    }
    room_changed(r, t);
}

RoomS* create_room(bool is_public, uint64_t build, uint64_t disc, uint64_t t) {
    if (g_rooms.size() >= MAX_ROOMS) return nullptr;
    RoomS r;
    for (int a = 0; a < 16 && !r.id; a++) {
        uint32_t id = 0;
        if (!random_bytes(&id, sizeof id)) return nullptr;
        if (id && !g_rooms.count(id)) r.id = id;
    }
    bool have_code = false;
    for (int a = 0; a < 32 && !have_code; a++) {
        uint8_t b[CODE_LEN];
        if (!random_bytes(b, sizeof b)) return nullptr;
        for (int i = 0; i < CODE_LEN; i++) r.code[i] = CODE_ALPHABET[b[i] & 31]; // 256 % 32 == 0: unbiased
        have_code = !g_codes.count(code_key(r.code));
    }
    if (!r.id || !have_code || !random_bytes(r.nonce, sizeof r.nonce)) return nullptr;
    r.is_public = is_public;
    r.build = build;
    r.disc = disc;
    r.created = r.active = t;
    g_codes[code_key(r.code)] = r.id;
    g_st.rooms_made++;
    return &(g_rooms[r.id] = r);
}

int add_member(RoomS& r, uint64_t ticket, const Endpoint& from, const Addr4& lan, uint64_t t) {
    int s = 0;
    while (s < ROOM_SLOTS && r.m[s].used) s++;
    if (s == ROOM_SLOTS) return -1;
    Member m;
    if (!random_bytes(m.key, sizeof m.key)) return -1;
    m.used = true;
    m.ticket = ticket;
    m.pub = from;
    m.count_ip = from.ip;
    m.lan = sanitize_lan(lan);
    m.last = t;
    r.m[s] = m;
    g_tickets[ticket] = r.id;
    g_ip_members[from.ip]++;
    r.active = t;
    return s;
}

int slot_of(const RoomS& r, uint64_t ticket) {
    for (int i = 0; i < ROOM_SLOTS; i++)
        if (r.m[i].used && r.m[i].ticket == ticket) return i;
    return -1;
}

// ---------------------------------------------------------------- handlers
void on_ping(const uint8_t* buf, const Endpoint& from) {
    Ping p;
    memcpy(&p, buf, sizeof p);
    p.h.type = T_PONG;
    send_pkt(p, from); // same size as the request: no amplification, no cookie needed
}

void on_find(const uint8_t* buf, const Endpoint& from, uint64_t t) {
    Find f;
    memcpy(&f, buf, sizeof f);
    if (f.ticket == 0 || f.mode < MODE_QUICK || f.mode > MODE_JOIN) return;
    if (!cookie_ok(from, f.cookie, t)) return send_cookie(f.ticket, from, t);

    const uint64_t ticket = f.ticket; // aligned copy: packed fields must not bind to const& (find())
    auto known = g_tickets.find(ticket);
    if (known != g_tickets.end()) { // retry (JOINED lost) or NAT rebinding: idempotent
        auto rit = g_rooms.find(known->second);
        int s = rit == g_rooms.end() ? -1 : slot_of(rit->second, f.ticket);
        if (s < 0) return; // cannot happen: tables are kept consistent
        RoomS& r = rit->second;
        bool moved = r.m[s].pub != from;
        r.m[s].pub = from;
        r.m[s].last = t;
        send_joined(r, s, t);
        if (moved) room_changed(r, t);
        else send_room_to(r, s, t);
        return;
    }

    auto ipc = g_ip_members.find(from.ip);
    if (ipc != g_ip_members.end() && ipc->second >= MAX_MEMBERS_PER_IP) return send_error(f.ticket, ERR_LIMIT, from);

    RoomS* r = nullptr;
    if (f.mode == MODE_QUICK) {
        for (auto& kv : g_rooms) {
            RoomS& c = kv.second;
            if (!c.is_public || c.state != ROOM_LOBBY || c.build != f.build || c.disc != f.disc) continue;
            int n = c.count();
            if (n >= QUICK_SLOTS) continue;
            bool self = false; // a stale membership of this same socket (new ticket) must not pair with itself
            for (const Member& m : c.m) self |= m.used && m.pub == from;
            if (self) continue;
            if (!r || n > r->count() || (n == r->count() && c.created < r->created)) r = &c;
        }
        if (!r) r = create_room(true, f.build, f.disc, t);
        if (!r) return send_error(f.ticket, ERR_BUSY, from);
    } else if (f.mode == MODE_CREATE) {
        r = create_room(false, f.build, f.disc, t);
        if (!r) return send_error(f.ticket, ERR_BUSY, from);
    } else {
        Bucket& jb = g_joinfail[limit_slot(from.ip)];
        if (!jb.has(JOINFAIL_RATE, JOINFAIL_BURST, t)) return send_error(f.ticket, ERR_LIMIT, from);
        char code[CODE_LEN];
        auto cit = normalize_code(f.code, code) ? g_codes.find(code_key(code)) : g_codes.end();
        auto rit = cit == g_codes.end() ? g_rooms.end() : g_rooms.find(cit->second);
        if (rit == g_rooms.end()) {
            jb.take(JOINFAIL_RATE, JOINFAIL_BURST, t);
            return send_error(f.ticket, ERR_NO_SUCH_ROOM, from);
        }
        r = &rit->second;
        if (r->state != ROOM_LOBBY) return send_error(f.ticket, ERR_ROOM_STARTED, from);
        if (r->build != f.build || r->disc != f.disc) return send_error(f.ticket, ERR_INCOMPATIBLE, from);
        uint32_t id = r->id;
        for (int i = 0; i < ROOM_SLOTS; i++) // same socket, older ticket: that membership is stale
            if (r->m[i].used && r->m[i].pub == from) {
                remove_member(*r, i, t, false);
                auto again = g_rooms.find(id);
                if (again == g_rooms.end()) return send_error(f.ticket, ERR_ROOM_CLOSED, from);
                r = &again->second;
            }
        if (r->count() >= (r->is_public ? QUICK_SLOTS : ROOM_SLOTS)) return send_error(f.ticket, ERR_ROOM_FULL, from);
    }

    int s = add_member(*r, f.ticket, from, f.lan, t);
    if (s < 0) {
        if (r->count() == 0) delete_room(r->id);
        return send_error(f.ticket, ERR_BUSY, from);
    }
    send_joined(*r, s, t);
    room_changed(*r, t);
}

// Common checks for member messages. Returns the room (slot in *slot) or nullptr after replying
// COOKIE / NOT_MEMBER or dropping a bad MAC. buf is the mutable receive buffer (mac zeroed).
RoomS* auth_member(uint8_t* buf, size_t n, size_t mac_off, uint64_t ticket, uint64_t cookie, uint32_t room,
                   uint8_t slot, const Endpoint& from, uint64_t t, int* slot_out) {
    if (ticket == 0) return nullptr;
    if (!cookie_ok(from, cookie, t)) {
        send_cookie(ticket, from, t);
        return nullptr;
    }
    auto it = g_rooms.find(room);
    if (it == g_rooms.end() || slot >= ROOM_SLOTS || !it->second.m[slot].used || it->second.m[slot].ticket != ticket) {
        send_error(ticket, ERR_NOT_MEMBER, from);
        return nullptr;
    }
    RoomS& r = it->second;
    uint64_t got;
    memcpy(&got, buf + mac_off, 8);
    if (!mac_equal(got, packet_mac(r.m[slot].key, buf, n, mac_off))) {
        g_st.bad_mac++;
        return nullptr;
    }
    r.m[slot].last = t;
    r.active = t;
    *slot_out = slot;
    return &r;
}

void on_heartbeat(uint8_t* buf, const Endpoint& from, uint64_t t) {
    Heartbeat h;
    memcpy(&h, buf, sizeof h);
    int s;
    RoomS* r = auth_member(buf, sizeof h, offsetof(Heartbeat, mac), h.ticket, h.cookie, h.room, h.slot, from, t, &s);
    if (!r) return;
    Member& m = r->m[s];
    Addr4 lan = sanitize_lan(h.lan);
    bool changed = m.pub != from || m.lan.ip != lan.ip || m.lan.port != lan.port;
    m.pub = from;
    m.lan = lan;
    if (changed) room_changed(*r, t);
    else send_room_to(*r, s, t);
}

void on_member_req(uint8_t type, uint8_t* buf, const Endpoint& from, uint64_t t) {
    MemberReq q;
    memcpy(&q, buf, sizeof q);
    int s;
    RoomS* r = auth_member(buf, sizeof q, offsetof(MemberReq, mac), q.ticket, q.cookie, q.room, q.slot, from, t, &s);
    if (!r) return;
    Member& m = r->m[s];
    if (type == T_LEAVE) return remove_member(*r, s, t, false);
    if (type == T_START) {
        if (s != 0) return send_error(q.ticket, ERR_NOT_HOST, from);
        if (r->state == ROOM_STARTED) return send_room_to(*r, s, t); // retry: ROOM lost
        if (r->count() < 2) return send_error(q.ticket, ERR_NEED_PLAYERS, from);
        r->state = ROOM_STARTED; // code stays mapped so late joiners hear ROOM_STARTED
        g_st.starts++;
        return room_changed(*r, t);
    }
    // T_RELAY_BIND: the cookie proved this address, the MAC proved the member
    m.bound = true;
    m.relay = from;
    RelayOk ok;
    init(ok, T_RELAY_OK);
    ok.ticket = q.ticket;
    ok.cookie = cookie_now(from, t);
    ok.room = r->id;
    ok.slot = (uint8_t)s;
    send_pkt(ok, from);
}

bool seq_accept(Member& m, uint32_t seq) { // 64-packet sliding replay window
    if (!m.seq_init) {
        m.seq_init = true;
        m.seq_hi = seq;
        m.seq_win = 1;
        return true;
    }
    uint32_t ahead = seq - m.seq_hi;
    if (ahead != 0 && ahead < 0x80000000u) {
        m.seq_win = ahead >= 64 ? 1 : (m.seq_win << ahead) | 1;
        m.seq_hi = seq;
        return true;
    }
    uint32_t back = m.seq_hi - seq;
    if (back >= 64) return false;
    uint64_t bit = 1ULL << back;
    if (m.seq_win & bit) return false;
    m.seq_win |= bit;
    return true;
}

void on_relay_data(uint8_t* buf, size_t n, const Endpoint& from, uint64_t t) {
    RelayData d;
    memcpy(&d, buf, sizeof d);
    const uint32_t room_id = d.room; // aligned copy (see on_find)
    auto it = g_rooms.find(room_id);
    if (d.h.version != VERSION || it == g_rooms.end() || d.from >= ROOM_SLOTS || d.to >= ROOM_SLOTS || d.from == d.to) {
        g_st.relay_drop++;
        return;
    }
    RoomS& r = it->second;
    Member& a = r.m[d.from];
    Member& b = r.m[d.to];
    if (!a.used || !a.bound || a.relay != from || !b.used || !b.bound) { // cheap checks before hashing
        g_st.relay_drop++;
        return;
    }
    const size_t off = offsetof(RelayData, mac);
    if (!mac_equal(d.mac, packet_mac(a.key, buf, n, off))) {
        g_st.bad_mac++;
        return;
    }
    const bool host = d.from == 0;
    if (!seq_accept(a, d.seq) || !a.pps.take(host ? RELAY_HOST_PPS : RELAY_PPS, host ? RELAY_HOST_PPS_BURST : RELAY_PPS_BURST, t) ||
        !a.bps.take(host ? RELAY_HOST_BPS : RELAY_BPS, host ? RELAY_HOST_BPS_BURST : RELAY_BPS_BURST, t, (double)n)) {
        g_st.relay_drop++;
        return;
    }
    a.last = t;
    r.active = t;
    uint64_t mac = packet_mac(b.key, buf, n, off); // re-MAC for the receiver (buf mac field is 0)
    memcpy(buf + off, &mac, 8);
    send_raw(buf, n, b.relay);
    g_st.relay_pkts++;
    g_st.relay_bytes += n;
}

void handle_packet(uint8_t* buf, size_t n, const Endpoint& from, uint64_t t) {
    Header h;
    memcpy(&h, buf, sizeof h);
    if (h.magic != MAGIC) return void(g_st.malformed++);
    if (h.type == T_RELAY_DATA) { // per-member limits, checked inside
        if (n < sizeof(RelayData) || n > sizeof(RelayData) + MAX_RELAY_PAYLOAD) return void(g_st.malformed++);
        return on_relay_data(buf, n, from, t);
    }
    if (!g_ctrl[limit_slot(from.ip)].take(CTRL_RATE, CTRL_BURST, t)) return void(g_st.ratelimited++);
    if (h.version != VERSION) { // small reply (15 B) only to requests at least 22 B long
        if (n < sizeof(Cookie)) return void(g_st.malformed++);
        uint64_t ticket;
        memcpy(&ticket, buf + sizeof(Header), 8);
        return send_error(ticket, ERR_BAD_VERSION, from);
    }
    switch (h.type) {
    case T_PING:
        if (n >= sizeof(Ping)) return on_ping(buf, from);
        break;
    case T_FIND:
        if (n == sizeof(Find)) return on_find(buf, from, t);
        break;
    case T_HEARTBEAT:
        if (n == sizeof(Heartbeat)) return on_heartbeat(buf, from, t);
        break;
    case T_START:
    case T_LEAVE:
    case T_RELAY_BIND:
        if (n == sizeof(MemberReq)) return on_member_req(h.type, buf, from, t);
        break;
    default: // includes server->client types: never answer those (no reflection loops)
        break;
    }
    g_st.malformed++;
}

void housekeeping(uint64_t t) {
    std::vector<uint32_t> ids;
    ids.reserve(g_rooms.size());
    for (const auto& kv : g_rooms) ids.push_back(kv.first);
    for (uint32_t id : ids) {
        auto it = g_rooms.find(id);
        if (it == g_rooms.end()) continue;
        RoomS& r = it->second;
        if (r.state == ROOM_STARTED) {
            if (t - r.active > RELAY_IDLE_MS) delete_room(id);
            continue;
        }
        if (t - r.created > LOBBY_MAX_MS) {
            close_room(id, ERR_ROOM_CLOSED);
            continue;
        }
        if (r.m[0].used && t - r.m[0].last > MEMBER_TIMEOUT_MS) {
            remove_member(r, 0, t, true); // host gone: closes the room
            continue;
        }
        for (int s = 1; s < ROOM_SLOTS; s++) {
            auto again = g_rooms.find(id);
            if (again == g_rooms.end()) break;
            if (again->second.m[s].used && t - again->second.m[s].last > MEMBER_TIMEOUT_MS)
                remove_member(again->second, s, t, true);
        }
    }
}

void log_stats(uint64_t interval_ms, uint64_t pkts_before, uint64_t bytes_before) {
    size_t lobby = 0, started = 0, members = 0, bound = 0;
    for (const auto& kv : g_rooms) {
        (kv.second.state == ROOM_STARTED ? started : lobby)++;
        for (const Member& m : kv.second.m) {
            members += m.used;
            bound += m.used && m.bound;
        }
    }
    double sec = interval_ms ? interval_ms / 1000.0 : 1;
    log_line("stats rooms=%zu lobby=%zu started=%zu members=%zu bound=%zu relay_pps=%.1f relay_kBps=%.1f "
         "rx=%llu relayed=%llu relay_drop=%llu bad_mac=%llu ratelimited=%llu malformed=%llu cookies=%llu "
         "send_fail=%llu errors=%llu rooms_made=%llu starts=%llu",
         g_rooms.size(), lobby, started, members, bound, (g_st.relay_pkts - pkts_before) / sec,
         (g_st.relay_bytes - bytes_before) / 1024.0 / sec, (unsigned long long)g_st.rx,
         (unsigned long long)g_st.relay_pkts, (unsigned long long)g_st.relay_drop, (unsigned long long)g_st.bad_mac,
         (unsigned long long)g_st.ratelimited, (unsigned long long)g_st.malformed, (unsigned long long)g_st.cookies,
         (unsigned long long)g_st.send_fail, (unsigned long long)g_st.errors, (unsigned long long)g_st.rooms_made,
         (unsigned long long)g_st.starts);
}

// ---------------------------------------------------------------- startup
bool siphash_selftest() { // reference vectors: key 00..0f, messages 00..(len-1)
    uint8_t k[16], m[15];
    for (int i = 0; i < 16; i++) k[i] = (uint8_t)i;
    for (int i = 0; i < 15; i++) m[i] = (uint8_t)i;
    return siphash24(k, m, 0) == 0x726fdb47dd0e0e31ULL && siphash24(k, m, 15) == 0xa129ca6149be45e5ULL;
}

// Reads the 32-byte key, creating it (0600, atomic temp + rename) if missing. Never logs it.
bool load_key(uint8_t out[32]) {
    const char* path = getenv("TBMATCH_KEY_FILE");
    if (!path || !*path) {
        log_line("TBMATCH_KEY_FILE not set: using an ephemeral key (cookies reset on restart)");
        return random_bytes(out, 32);
    }
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0 && errno == ENOENT) {
        uint8_t k[32];
        if (!random_bytes(k, sizeof k)) return false;
        std::string tmp = std::string(path) + ".tmp";
        unlink(tmp.c_str()); // leftover of a crash mid-write
        int w = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        bool ok = w >= 0 && write(w, k, sizeof k) == (ssize_t)sizeof k && fsync(w) == 0;
        if (w >= 0) close(w);
        ok = ok && rename(tmp.c_str(), path) == 0;
        memset(k, 0, sizeof k);
        if (!ok) {
            log_line("cannot create key file %s: %s (is its directory writable by this user?)", path, strerror(errno));
            unlink(tmp.c_str());
            return false;
        }
        std::string dir = path;
        size_t slash = dir.rfind('/');
        dir = slash == std::string::npos ? "." : slash == 0 ? "/" : dir.substr(0, slash);
        int d = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (d >= 0) {
            fsync(d);
            close(d);
        }
        log_line("created key file %s", path);
        fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    }
    if (fd < 0) {
        log_line("cannot open key file %s: %s", path, strerror(errno));
        return false;
    }
    struct stat st;
    bool ok = fstat(fd, &st) == 0;
    if (ok && (!S_ISREG(st.st_mode) || st.st_size != 32)) {
        log_line("key file %s must be a regular file of exactly 32 bytes (delete it to regenerate)", path);
        ok = false;
    } else if (ok && (st.st_mode & 077)) {
        log_line("key file %s is accessible by group/others: run chmod 600 on it", path);
        ok = false;
    }
    ok = ok && read(fd, out, 32) == 32;
    close(fd);
    return ok;
}

// bind: the local address to listen on (network order). On a host with several addresses, bind the one the
// games use: with INADDR_ANY the kernel answers from the route's primary address, and games (and their NATs)
// drop replies that come from another address than the one they sent to.
bool open_socket(int port, in_addr_t bind_addr) {
    g_sock = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_UDP);
    if (g_sock < 0) return false;
    int buf = 4 << 20; // absorb bursts; the kernel caps it at net.core.[rw]mem_max
    setsockopt(g_sock, SOL_SOCKET, SO_RCVBUF, &buf, sizeof buf);
    setsockopt(g_sock, SOL_SOCKET, SO_SNDBUF, &buf, sizeof buf);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = bind_addr;
    return bind(g_sock, (sockaddr*)&a, sizeof a) == 0;
}

int healthcheck(int port, in_addr_t bind_addr) {
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
    if (s < 0) return 1;
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = bind_addr == htonl(INADDR_ANY) ? htonl(INADDR_LOOPBACK) : bind_addr;
    if (connect(s, (sockaddr*)&a, sizeof a) != 0) return close(s), 1;
    for (int attempt = 0; attempt < 3; attempt++) {
        Ping p;
        init(p, T_PING);
        if (!random_bytes(&p.token, sizeof p.token)) break;
        if (send(s, &p, sizeof p, 0) != (ssize_t)sizeof p) continue;
        uint64_t deadline = now_ms() + 700;
        for (uint64_t t = now_ms(); t < deadline; t = now_ms()) {
            pollfd pf = {s, POLLIN, 0};
            if (poll(&pf, 1, (int)(deadline - t)) <= 0) break;
            Ping r;
            if (recv(s, &r, sizeof r, 0) == (ssize_t)sizeof r && r.h.magic == MAGIC && r.h.version == VERSION &&
                r.h.type == T_PONG && r.token == p.token) {
                close(s);
                return 0;
            }
        }
    }
    close(s);
    return 1;
}

int parse_port(const char* s) {
    char* end = nullptr;
    long v = strtol(s, &end, 10);
    return (end && *end == 0 && v >= 1 && v <= 65535) ? (int)v : -1;
}

// a dotted IPv4 address; empty = all addresses
bool parse_bind(const char* s, in_addr_t& out) {
    if (!*s) { out = htonl(INADDR_ANY); return true; }
    in_addr a;
    if (inet_pton(AF_INET, s, &a) != 1) return false;
    out = a.s_addr;
    return true;
}

} // namespace

int main(int argc, char** argv) {
    int port = DEFAULT_PORT;
    if (const char* e = getenv("TBMATCH_PORT")) port = parse_port(e);
    in_addr_t bind_addr = htonl(INADDR_ANY);
    bool bind_ok = true;
    if (const char* e = getenv("TBMATCH_BIND")) bind_ok = parse_bind(e, bind_addr);
    bool health = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = parse_port(argv[++i]);
        else if (!strcmp(argv[i], "--bind") && i + 1 < argc) bind_ok = parse_bind(argv[++i], bind_addr);
        else if (!strcmp(argv[i], "--health") || !strcmp(argv[i], "--healthcheck")) health = true;
        else {
            fprintf(stderr, "usage: tbmatch [--port N] [--bind IPv4] [--health]\n"
                            "env: TBMATCH_KEY_FILE (32-byte key, created 0600 if missing), TBMATCH_PORT, TBMATCH_BIND\n");
            return 2;
        }
    }
    if (port < 0) {
        fprintf(stderr, "tbmatch: port must be 1-65535\n");
        return 2;
    }
    if (!bind_ok) {
        fprintf(stderr, "tbmatch: --bind / TBMATCH_BIND must be an IPv4 address like 203.0.113.7\n");
        return 2;
    }
    if (health) return healthcheck(port, bind_addr);

    umask(077);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (!siphash_selftest()) {
        log_line("SipHash self-test failed: refusing to start");
        return 1;
    }
    uint8_t master[32];
    if (!load_key(master)) return 1;
    memcpy(g_kcookie, master, 16);
    memcpy(g_khash, master + 16, 16);
    memset(master, 0, sizeof master);
    g_ctrl.assign(LIMIT_SLOTS, Bucket());
    g_joinfail.assign(LIMIT_SLOTS, Bucket());
    g_rooms.reserve(MAX_ROOMS);

    struct sigaction sa = {};
    sa.sa_handler = on_signal; // no SA_RESTART: poll() returns EINTR and the loop sees g_stop
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    char bind_str[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &bind_addr, bind_str, sizeof bind_str);
    if (!open_socket(port, bind_addr)) {
        log_line("cannot bind UDP %s:%d: %s", bind_str, port, strerror(errno));
        return 1;
    }
    log_line("tbmatch protocol %d listening on UDP %s:%d", VERSION, bind_str, port);

    uint64_t t = now_ms(), next_house = t + HOUSE_MS, next_stats = t + STATS_MS, last_stats = t;
    uint64_t stat_pkts = 0, stat_bytes = 0;
    alignas(8) uint8_t buf[2048];
    while (!g_stop) {
        t = now_ms();
        int wait = next_house > t ? (int)std::min<uint64_t>(next_house - t, HOUSE_MS) : 0;
        pollfd pf = {g_sock, POLLIN, 0};
        int pr = poll(&pf, 1, wait);
        if (pr < 0 && errno != EINTR) {
            log_line("poll failed: %s", strerror(errno));
            break;
        }
        for (int burst = 0; pr > 0 && burst < 1024 && !g_stop; burst++) {
            sockaddr_in fa;
            socklen_t fl = sizeof fa;
            ssize_t n = recvfrom(g_sock, buf, sizeof buf, MSG_DONTWAIT | MSG_TRUNC, (sockaddr*)&fa, &fl);
            if (n < 0) {
                if (errno == EINTR) continue;
                break; // EAGAIN: drained (other errors: try again next round)
            }
            g_st.rx++;
            if (fl != sizeof fa || fa.sin_family != AF_INET || fa.sin_port == 0 || n < (ssize_t)sizeof(Header) ||
                n > MAX_DATAGRAM) {
                g_st.malformed++;
                continue;
            }
            Endpoint from;
            from.ip = fa.sin_addr.s_addr;
            from.port = fa.sin_port;
            try {
                handle_packet(buf, (size_t)n, from, now_ms());
            } catch (...) { // e.g. bad_alloc: lose this packet, keep serving
                g_st.errors++;
            }
        }
        t = now_ms();
        if (t >= next_house) {
            try {
                housekeeping(t);
            } catch (...) {
                g_st.errors++;
            }
            next_house = t + HOUSE_MS;
        }
        if (t >= next_stats) {
            log_stats(t - last_stats, stat_pkts, stat_bytes);
            last_stats = t;
            stat_pkts = g_st.relay_pkts;
            stat_bytes = g_st.relay_bytes;
            next_stats = t + STATS_MS;
        }
    }
    log_stats(now_ms() - last_stats, stat_pkts, stat_bytes);
    log_line("shutting down");
    close(g_sock);
    return 0;
}
