// port_forward.cpp - asks the router to forward this machine's UDP port for online play (netplay.cpp's upnp_map),
// the same code on Windows, Linux and macOS. In order: UPnP IGD (SSDP to the multicast group and straight to the
// default gateway, then SOAP to its WANIPConnection or WANPPPConnection service), then PCP (RFC 6887), then NAT-PMP
// (RFC 6886) at the default gateway. Best effort and bounded: every network step has a timeout and every reply a size
// cap. Test harness: TB_UPNP_LOCATION=http://... skips the SSDP discovery (a stand-in gateway); TB_GATEWAY=a.b.c.d[:port]
// stands in for the default gateway (PCP / NAT-PMP at that port, default 5351; SSDP straight to it at 1900). With
// either set, the real router is never asked.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __APPLE__
#include <net/route.h>
#include <sys/sysctl.h>
#endif
#include "platform_compat.h"
#endif
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <vector>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace {

const int STEP_MS = 3000;             // per HTTP request and for the SSDP discovery
const size_t MAX_REPLY = 256 * 1024;
const int NATPMP_PORT = 5351;         // PCP and NAT-PMP
const int LEASE_S = 7200;             // mapping asked for (all three); renewed at half of what the gateway grants

#ifdef _WIN32
typedef SOCKET sock_t;
const sock_t NO_SOCK = INVALID_SOCKET;
void sock_close(sock_t s) { closesocket(s); }
bool sock_pending() {
    const int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS;
}
void sock_nonblock(sock_t s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
}
int sock_poll(pollfd* p, int ms) { return WSAPoll(p, 1, ms); }
#else
typedef int sock_t;
const sock_t NO_SOCK = -1;
void sock_close(sock_t s) { close(s); }
bool sock_pending() { return errno == EINPROGRESS || errno == EAGAIN || errno == EWOULDBLOCK; }
void sock_nonblock(sock_t s) {
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
}
int sock_poll(pollfd* p, int ms) { return poll(p, 1, ms); }
#endif

sock_t open_sock(int type) {
    const sock_t s = socket(AF_INET, type, 0);
    if (s != NO_SOCK) sock_nonblock(s);
    return s;
}

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// waits for `ev` on s until `deadline` (now_ms() clock)
bool wait_for(sock_t s, short ev, long long deadline) {
    pollfd p = {};
    p.fd = s;
    p.events = ev;
    const long long left = deadline - now_ms();
    return left > 0 && sock_poll(&p, (int)left) > 0;
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string ip_str(uint32_t ip) { // network order
    char b[INET_ADDRSTRLEN] = "";
    in_addr a = {};
    a.s_addr = ip;
    inet_ntop(AF_INET, &a, b, sizeof b);
    return b;
}

// 10/8, 172.16/12, 192.168/16 and the providers' shared 100.64/10: a router behind another NAT
bool behind_nat(uint32_t ip) {
    const uint32_t h = ntohl(ip);
    return (h >> 24) == 10 || (h >> 20) == (172u << 4 | 1) || (h >> 16) == (192u << 8 | 168) || (h >> 22) == (100u << 2 | 1);
}

void put16(uint8_t* p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
void put32(uint8_t* p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xFFFF); }
unsigned get16(const uint8_t* p) { return (unsigned)p[0] << 8 | p[1]; }
uint32_t get32(const uint8_t* p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }

// ---- the default gateway (IPv4, network order; 0 = unknown) ----
uint32_t default_gateway() {
#ifdef _WIN32
    MIB_IPFORWARDROW row = {};
    if (GetBestRoute(htonl(0x08080808), 0, &row) == NO_ERROR) return row.dwForwardNextHop; // the route to the internet
    return 0;
#elif defined(__APPLE__)
    int mib[6] = {CTL_NET, PF_ROUTE, 0, AF_INET, NET_RT_FLAGS, RTF_GATEWAY};
    size_t len = 0;
    if (sysctl(mib, 6, nullptr, &len, nullptr, 0) != 0 || len == 0) return 0;
    std::vector<char> buf(len);
    if (sysctl(mib, 6, buf.data(), &len, nullptr, 0) != 0) return 0;
    for (size_t off = 0; off + sizeof(rt_msghdr) <= len;) {
        const rt_msghdr* rt = (const rt_msghdr*)(buf.data() + off);
        if (rt->rtm_msglen < sizeof(rt_msghdr) || off + rt->rtm_msglen > len) break;
        const char* p = (const char*)(rt + 1);
        const char* end = buf.data() + off + rt->rtm_msglen;
        const sockaddr* sa[RTAX_MAX] = {};
        for (int i = 0; i < RTAX_MAX && p < end; i++) {
            if (!(rt->rtm_addrs & (1 << i))) continue;
            const sockaddr* s = (const sockaddr*)p;
            sa[i] = s;
            p += s->sa_len ? (s->sa_len + 3) & ~3 : 4; // the kernel aligns each address to 4 bytes
        }
        const sockaddr* dst = sa[RTAX_DST];
        const sockaddr* gw = sa[RTAX_GATEWAY];
        if (dst && gw && dst->sa_family == AF_INET && gw->sa_family == AF_INET && gw->sa_len >= sizeof(sockaddr_in) &&
            (dst->sa_len < 8 || ((const sockaddr_in*)dst)->sin_addr.s_addr == 0))
            return ((const sockaddr_in*)gw)->sin_addr.s_addr;
        off += rt->rtm_msglen;
    }
    return 0;
#else
    FILE* f = fopen("/proc/net/route", "r");
    if (!f) return 0;
    char line[256];
    uint32_t gw = 0;
    while (!gw && fgets(line, sizeof line, f)) {
        char ifname[64];
        unsigned dst = 0, g = 0, flags = 0;
        // the kernel prints the network-order values as host-order hex, so they read back in network order
        if (sscanf(line, "%63s %x %x %x", ifname, &dst, &g, &flags) == 4 && dst == 0 && (flags & 0x2)) gw = g;
    }
    fclose(f);
    return gw;
#endif
}

// ---- UPnP IGD ----
struct Url { std::string host; int port = 80; std::string path = "/"; };

bool parse_url(const std::string& u, Url& out) {
    if (lower(u.substr(0, 7)) != "http://") return false;
    const size_t slash = u.find('/', 7);
    std::string hostport = u.substr(7, slash == std::string::npos ? std::string::npos : slash - 7);
    out.path = slash == std::string::npos ? "/" : u.substr(slash);
    out.port = 80;
    const size_t colon = hostport.rfind(':');
    if (colon != std::string::npos) {
        out.port = atoi(hostport.c_str() + colon + 1);
        hostport.resize(colon);
    }
    out.host = hostport;
    return !out.host.empty() && out.port > 0 && out.port < 65536;
}

// a header's value in an HTTP or SSDP message (any case)
std::string header(const std::string& msg, const std::string& name) {
    const std::string l = lower(msg), key = lower(name) + ":";
    for (size_t p = 0; p < l.size();) {
        size_t e = l.find('\n', p);
        if (e == std::string::npos) e = l.size();
        if (l.compare(p, key.size(), key) == 0) return trim(msg.substr(p + key.size(), e - p - key.size()));
        p = e + 1;
    }
    return "";
}

// the text of the first <name> element
std::string element(const std::string& xml, const std::string& name) {
    const size_t a = xml.find("<" + name + ">");
    if (a == std::string::npos) return "";
    const size_t s = a + name.size() + 2, e = xml.find("</" + name + ">", s);
    return e == std::string::npos ? "" : trim(xml.substr(s, e - s));
}

std::string unchunk(const std::string& b) {
    std::string out;
    for (size_t p = 0; p < b.size();) {
        const size_t e = b.find("\r\n", p);
        if (e == std::string::npos) break;
        const unsigned long n = strtoul(b.c_str() + p, nullptr, 16);
        p = e + 2;
        if (n == 0 || n > b.size() - p) break;
        out.append(b, p, n);
        p += n + 2;
    }
    return out;
}

// one HTTP exchange (Connection: close): the status code (0 = no proper answer) and the body
int http(const Url& u, const std::string& req, std::string& body) {
    addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(u.host.c_str(), std::to_string(u.port).c_str(), &hints, &res) != 0 || !res) return 0;
    const sock_t s = open_sock(SOCK_STREAM);
    if (s == NO_SOCK) { freeaddrinfo(res); return 0; }
    const long long deadline = now_ms() + STEP_MS;
    bool ok = connect(s, res->ai_addr, (int)res->ai_addrlen) == 0 || (sock_pending() && wait_for(s, POLLOUT, deadline));
    freeaddrinfo(res);
    if (ok) {
        int err = 0;
        socklen_t l = sizeof err;
        ok = getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &l) == 0 && err == 0;
    }
    for (size_t sent = 0; ok && sent < req.size();) {
        const long n = (long)send(s, req.data() + sent, (int)(req.size() - sent), MSG_NOSIGNAL);
        if (n > 0) sent += (size_t)n;
        else if (!(n < 0 && sock_pending() && wait_for(s, POLLOUT, deadline))) ok = false;
    }
    std::string resp;
    while (ok && resp.size() < MAX_REPLY) {
        char buf[4096];
        const long n = (long)recv(s, buf, (int)sizeof buf, 0);
        if (n > 0) resp.append(buf, (size_t)n);
        else if (n == 0 || !(sock_pending() && wait_for(s, POLLIN, deadline))) break;
    }
    sock_close(s);
    const size_t sp = resp.find(' '), end = resp.find("\r\n\r\n");
    if (resp.compare(0, 5, "HTTP/") != 0 || sp == std::string::npos || end == std::string::npos) return 0;
    body = resp.substr(end + 4);
    if (lower(header(resp.substr(0, end), "Transfer-Encoding")).find("chunked") != std::string::npos) body = unchunk(body);
    return atoi(resp.c_str() + sp + 1);
}

// SSDP: where the gateway's description is. To the multicast group from the interface that reaches the internet,
// and to the gateway itself (some systems drop the answer to a multicast search; the answer to a direct one passes)
std::string discover(uint32_t gw, const std::string& local_ip, bool multicast) {
    if (const char* e = getenv("TB_UPNP_LOCATION")) return e;
    const sock_t s = open_sock(SOCK_DGRAM);
    if (s == NO_SOCK) return "";
    in_addr ifa = {};
    if (multicast && inet_pton(AF_INET, local_ip.c_str(), &ifa) == 1)
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, (const char*)&ifa, sizeof ifa);
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(1900);
    for (int target = 0; target < 2; target++) {
        if (target == 0 && !multicast) continue;
        if (target == 1 && !gw) continue;
        if (target == 0) inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
        else to.sin_addr.s_addr = gw;
        const std::string host = target == 0 ? "239.255.255.250:1900" : ip_str(gw) + ":1900";
        for (const char* st : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                               "urn:schemas-upnp-org:service:WANIPConnection:1", "urn:schemas-upnp-org:service:WANPPPConnection:1"}) {
            const std::string m = "M-SEARCH * HTTP/1.1\r\nHOST: " + host + "\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: " + st + "\r\n\r\n";
            sendto(s, m.data(), (int)m.size(), 0, (const sockaddr*)&to, sizeof to);
        }
    }
    std::string loc;
    for (const long long deadline = now_ms() + STEP_MS; loc.empty() && wait_for(s, POLLIN, deadline);) {
        char buf[2048];
        sockaddr_in from = {};
        socklen_t fl = sizeof from;
        const long n = (long)recvfrom(s, buf, (int)sizeof buf, 0, (sockaddr*)&from, &fl);
        if (n <= 0) continue;
        const std::string r(buf, (size_t)n), st = lower(header(r, "ST"));
        if (st.find("internetgatewaydevice") == std::string::npos && st.find("wanipconnection") == std::string::npos &&
            st.find("wanpppconnection") == std::string::npos)
            continue;
        // only a description on the device that answered: anyone on the network can answer a search
        Url u;
        in_addr h = {};
        const std::string l = header(r, "LOCATION");
        if (parse_url(l, u) && inet_pton(AF_INET, u.host.c_str(), &h) == 1 && h.s_addr == from.sin_addr.s_addr) loc = l;
    }
    sock_close(s);
    return loc;
}

// in the gateway's description: the control URL and type of its WANIPConnection (else WANPPPConnection) service
bool find_control(const std::string& xml, const Url& location, Url& control, std::string& type) {
    for (const char* kind : {"WANIPConnection:", "WANPPPConnection:"})
        for (size_t pos = 0; (pos = xml.find("<service>", pos)) != std::string::npos;) {
            const size_t end = xml.find("</service>", pos);
            if (end == std::string::npos) break;
            const std::string svc = xml.substr(pos, end - pos), t = element(svc, "serviceType"), ctl = element(svc, "controlURL");
            pos = end;
            if (t.find(kind) == std::string::npos || ctl.empty()) continue;
            if (lower(ctl.substr(0, 7)) == "http://") {
                if (!parse_url(ctl, control)) continue;
            } else { // relative: to URLBase when the description has one, else to where it came from
                const std::string base = element(xml, "URLBase");
                if (base.empty() || !parse_url(base, control)) control = location;
                control.path = ctl[0] == '/' ? ctl : "/" + ctl;
            }
            if (control.host != location.host) continue; // the forward is asked of the device that described it
            type = t;
            return true;
        }
    return false;
}

int soap(const Url& c, const std::string& type, const std::string& action, const std::string& args, std::string& reply) {
    const std::string body = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                             "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" + action + " xmlns:u=\"" + type +
                             "\">" + args + "</u:" + action + "></s:Body></s:Envelope>\r\n";
    const std::string req = "POST " + c.path + " HTTP/1.1\r\nHost: " + c.host + ":" + std::to_string(c.port) +
                            "\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + type + "#" + action +
                            "\"\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    return http(c, req, reply);
}

// ---- PCP and NAT-PMP ----
// one request to the gateway (a connected UDP socket), sent again after 250, 500 and 1000 ms (RFC 6886's schedule,
// cut short); the size of the first reply that `mine` takes, or 0
int exchange(sock_t s, const uint8_t* req, int n, uint8_t* rep, int cap, const std::function<bool(const uint8_t*, int)>& mine) {
    for (int wait = 250; wait <= 1000; wait *= 2) {
        if ((long)send(s, (const char*)req, n, MSG_NOSIGNAL) != n) return 0;
        for (const long long deadline = now_ms() + wait; wait_for(s, POLLIN, deadline);) {
            const long r = (long)recv(s, (char*)rep, cap, 0);
            if (r > 0 && mine(rep, (int)r)) return (int)r;
        }
    }
    return 0;
}

struct Mapped { bool ok = false; bool old_gateway = false; uint32_t ext_ip = 0; unsigned ext_port = 0; uint32_t lifetime = 0; };

// PCP MAP for UDP `port` of client_ip (network order); lifetime 0 removes it (same nonce)
Mapped pcp_map(sock_t s, uint32_t client_ip, unsigned port, uint32_t lifetime, const uint8_t nonce[12]) {
    uint8_t q[60] = {};
    q[0] = 2;                          // version
    q[1] = 1;                          // MAP request
    put32(q + 4, lifetime);
    q[18] = q[19] = 0xFF;              // client address, IPv4-mapped
    memcpy(q + 20, &client_ip, 4);
    memcpy(q + 24, nonce, 12);
    q[36] = 17;                        // UDP
    put16(q + 40, port);
    put16(q + 42, lifetime ? port : 0); // the same port outside, if the gateway can
    q[54] = q[55] = 0xFF;              // suggested external address ::ffff:0.0.0.0, none
    uint8_t r[1100];
    const int n = exchange(s, q, sizeof q, r, sizeof r, [&](const uint8_t* b, int len) {
        if (len >= 4 && b[0] == 0) return true; // a NAT-PMP gateway: "unsupported version"
        return len >= 60 && b[0] == 2 && b[1] == 0x81 && memcmp(b + 24, nonce, 12) == 0 && b[36] == 17 && get16(b + 40) == port;
    });
    Mapped m;
    if (n >= 4 && r[0] == 0) { m.old_gateway = true; return m; }
    if (n < 60 || r[3] != 0) return m;  // r[3]: result code, 0 = success
    static const uint8_t v4[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    m.lifetime = get32(r + 4);
    m.ext_port = get16(r + 42);
    if (memcmp(r + 44, v4, 12) == 0) memcpy(&m.ext_ip, r + 56, 4);
    m.ok = lifetime == 0 || m.ext_port != 0;
    return m;
}

// NAT-PMP mapping of UDP `port`; lifetime 0 removes it
Mapped natpmp_map(sock_t s, unsigned port, uint32_t lifetime) {
    uint8_t q[12] = {0, 1};             // version 0, map UDP
    put16(q + 4, port);
    put16(q + 6, lifetime ? port : 0);
    put32(q + 8, lifetime);
    uint8_t r[64];
    int n = exchange(s, q, sizeof q, r, sizeof r,
                     [&](const uint8_t* b, int len) { return len >= 16 && b[0] == 0 && b[1] == 129 && get16(b + 8) == port; });
    Mapped m;
    if (n < 16 || get16(r + 2) != 0) return m;
    m.ext_port = get16(r + 10);
    m.lifetime = get32(r + 12);
    m.ok = lifetime == 0 || m.ext_port != 0;
    if (!lifetime || !m.ok) return m;
    const uint8_t a[2] = {0, 0};        // the gateway's public address
    n = exchange(s, a, sizeof a, r, sizeof r, [](const uint8_t* b, int len) { return len >= 12 && b[0] == 0 && b[1] == 128; });
    if (n >= 12 && get16(r + 2) == 0) memcpy(&m.ext_ip, r + 8, 4);
    return m;
}

// a UDP socket connected to the gateway's PCP / NAT-PMP port
sock_t gateway_sock(uint32_t gw, int gw_port) {
    const sock_t s = open_sock(SOCK_DGRAM);
    if (s == NO_SOCK) return s;
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)gw_port);
    a.sin_addr.s_addr = gw;
    if (connect(s, (const sockaddr*)&a, sizeof a) != 0) { sock_close(s); return NO_SOCK; }
    return s;
}

enum Kind { NONE, UPNP, PCP, NATPMP };
std::mutex s_lock;        // a forward, its renewal and its removal (other threads) one at a time
Kind s_kind = NONE;       // how the last forward was made (what its removal must undo)
unsigned s_port = 0;
Url s_control;            // UPnP
std::string s_type;
uint32_t s_gw = 0;        // PCP / NAT-PMP
int s_gw_port = NATPMP_PORT;
uint32_t s_client = 0;
uint8_t s_nonce[12];
int s_owner = 0;          // the caller's id for the forward that stands (only it may remove it)

// undoes the standing forward (s_lock held)
void remove_forward() {
    std::string reply;
    const std::string p = std::to_string(s_port);
    if (s_kind == UPNP) {
        soap(s_control, s_type, "DeletePortMapping",
             "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + p + "</NewExternalPort><NewProtocol>UDP</NewProtocol>", reply);
    } else if (s_kind == PCP || s_kind == NATPMP) {
        const sock_t s = gateway_sock(s_gw, s_gw_port);
        if (s != NO_SOCK) {
            if (s_kind == PCP) pcp_map(s, s_client, s_port, 0, s_nonce);
            else natpmp_map(s, s_port, 0);
            sock_close(s);
        }
    }
    s_kind = NONE;
}

// the gateway that this run may ask (network order; 0 = none), and whether it is a test's stand-in
uint32_t gateway(int& gw_port, bool& stand_in) {
    gw_port = NATPMP_PORT;
    stand_in = getenv("TB_UPNP_LOCATION") != nullptr;
    if (const char* e = getenv("TB_GATEWAY")) {
        stand_in = true;
        std::string v = e;
        const size_t colon = v.find(':');
        if (colon != std::string::npos) {
            gw_port = atoi(v.c_str() + colon + 1);
            v.resize(colon);
        }
        in_addr a = {};
        return gw_port > 0 && gw_port < 65536 && inet_pton(AF_INET, v.c_str(), &a) == 1 ? a.s_addr : 0;
    }
    return stand_in ? 0 : default_gateway();
}

std::string describe(uint32_t ext_ip, unsigned ext_port, unsigned port, const char* how) {
    if (!ext_ip) return std::string("port forwarded") + how;
    std::string s = "public address " + ip_str(ext_ip) + ":" + std::to_string(ext_port) + how;
    if (ext_port != port) s += ", another port than this one";
    if (behind_nat(ext_ip)) s += ", but that router is behind another NAT (the provider's?): players outside may need the relay";
    return s;
}

} // namespace

// add: forward UDP `port` to local_ip for `owner` (the caller's id for this use of the port); returns the text for the
// status ("public address ...", or why not; "" when wanted() says it is no longer wanted) and sets *renew_s to when to
// ask again (0: never). wanted() is asked once the forward's turn comes (s_lock held), so a removal that got there
// first is never undone by an older request. !add: removes the forward if `owner` made it (a newer owner's stays).
std::string port_forward(int port_in, bool add, const std::string& local_ip, int* renew_s, int owner,
                         const std::function<bool()>& wanted) {
    std::lock_guard<std::mutex> guard(s_lock);
    const unsigned port = (unsigned)port_in;
    const std::string p = std::to_string(port);
    std::string reply;
    if (renew_s) *renew_s = 0;
    if (!add) {
        if (s_kind != NONE && s_owner == owner) remove_forward();
        return "";
    }
    if (wanted && !wanted()) return "";
    if (s_kind != NONE && s_port != port) remove_forward(); // another port before: it goes
    const bool again = s_kind != NONE; // a renewal (or the same port again): PCP keeps its nonce
    const Kind before = again ? s_kind : NONE;
    s_kind = NONE;
    s_port = port;
    s_owner = owner;
    int gw_port;
    bool stand_in;
    const uint32_t gw = gateway(gw_port, stand_in);
    in_addr me = {};
    inet_pton(AF_INET, local_ip.c_str(), &me);

    // UPnP
    bool refused = false;
    if (before == NONE || before == UPNP) {
        const std::string loc = discover(gw, local_ip, !stand_in);
        Url u;
        std::string desc;
        if (!loc.empty() && parse_url(loc, u) &&
            http(u, "GET " + u.path + " HTTP/1.1\r\nHost: " + u.host + ":" + std::to_string(u.port) + "\r\nConnection: close\r\n\r\n", desc) == 200 &&
            find_control(desc, u, s_control, s_type)) {
            auto map = [&](const char* lease) {
                return soap(s_control, s_type, "AddPortMapping",
                            "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + p + "</NewExternalPort><NewProtocol>UDP</NewProtocol>"
                            "<NewInternalPort>" + p + "</NewInternalPort><NewInternalClient>" + local_ip + "</NewInternalClient>"
                            "<NewEnabled>1</NewEnabled><NewPortMappingDescription>Team Buddies online</NewPortMappingDescription>"
                            "<NewLeaseDuration>" + lease + "</NewLeaseDuration>", reply) == 200;
            };
            // limited, renewed at half of it, so a crash leaves no mapping for long; old gateways that take only
            // leases without an end (IGD 1: error 725) get one
            const bool limited = map(std::to_string(LEASE_S).c_str());
            if (limited || map("0")) {
                s_kind = UPNP;
                if (renew_s && limited) *renew_s = LEASE_S / 2;
                uint32_t ext = 0;
                if (soap(s_control, s_type, "GetExternalIPAddress", "", reply) == 200) {
                    in_addr a = {};
                    if (inet_pton(AF_INET, element(reply, "NewExternalIPAddress").c_str(), &a) == 1) ext = a.s_addr;
                }
                return describe(ext, port, port, "");
            }
            refused = true;
        }
    }

    // PCP, then NAT-PMP (a gateway that only knows NAT-PMP answers PCP with "unsupported version"; one that does not
    // answer PCP at all may still answer NAT-PMP)
    if (gw && me.s_addr) {
        const sock_t s = gateway_sock(gw, gw_port);
        if (s != NO_SOCK) {
            Mapped m;
            Kind kind = NONE;
            if (before != NATPMP) {
                if (before != PCP) {
                    std::random_device rd;
                    for (uint8_t& b : s_nonce) b = (uint8_t)rd();
                }
                m = pcp_map(s, me.s_addr, port, LEASE_S, s_nonce);
                if (m.ok) kind = PCP;
            }
            if (!m.ok) {
                m = natpmp_map(s, port, LEASE_S);
                if (m.ok) kind = NATPMP;
            }
            sock_close(s);
            if (kind != NONE) {
                s_kind = kind;
                s_gw = gw;
                s_gw_port = gw_port;
                s_client = me.s_addr;
                if (renew_s) *renew_s = (int)(m.lifetime / 2 < 60 ? 60 : m.lifetime / 2 > 86400 ? 86400 : m.lifetime / 2);
                return describe(m.ext_ip, m.ext_port, port, kind == PCP ? " (PCP)" : " (NAT-PMP)");
            }
        }
    }
    if (refused) return "UPnP refused the port forward";
    return "no UPnP or NAT-PMP on the router, forward the UDP port yourself for internet play";
}
