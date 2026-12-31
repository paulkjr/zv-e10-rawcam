// RawCam on the iPad and the iPhone: a small web server inside the app. It hands out one page (remote.html), and over a
// WebSocket it sends the live picture (JPEG) and the values, and takes the commands. The camera stays on this Mac.
//   Who may in:  only devices on the same network (or Tailscale), and only with the secret key that is in the QR code.
//   The picture: a device says "got it" for every picture. A slow device gets fewer pictures, never old ones, and it can never slow down the app.
// GPL-3.0, like the rest of RawCam.
#pragma once
#include <CommonCrypto/CommonDigest.h>
#include <Security/Security.h>
#include <arpa/inet.h>
#include <atomic>
#include <condition_variable>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <dns_sd.h>
#include <fcntl.h>
#include <functional>
#include <ifaddrs.h>
#include <memory>
#include <mutex>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

static const int SIZES[3][2] = {{672, 378}, {1008, 567}, {1344, 756}};      // the live picture for a slow line, for a phone, for an iPad
struct Remote {
    typedef std::shared_ptr<const std::string> Blob;
    enum { PICTURE = 1, TILES = 2, SMALL = 3, KINDS = 4, MOST = 8 };      // kinds of pictures (first byte of a binary message); MOST devices at the same time
    struct Client {
        int fd = -1, id = 0; std::string from; std::thread in, out; std::atomic<bool> known{false}, dead{false}, gone{false}, watch{false}; std::atomic<int> size{1}, page{0}, group{0};      // size = which of SIZES it gets
       
        std::mutex mu; std::condition_variable cv; std::deque<std::string> texts; Blob pic[KINDS]; int flying = 0; double flownAt = 0;
    };
    struct File { std::string type; Blob data; };
    std::string key; int port = 0; std::atomic<bool> on{false}; std::atomic<int> watching{0}, sizes{0}; std::atomic<bool> tiles{false}, light{false};      // what is wanted right now, for the picture thread. sizes: one bit for every size somebody looks at
    std::function<void(int id, const std::string &json)> got;       // a command from a device that knows the key (called on its own thread)
    std::function<void()> changed;                                  // a device came, went or looks at something else
    std::function<File(const std::string &path)> file;              // the page and what belongs to it

    // ---- addresses
    static bool near(uint32_t a) {      // host order: this Mac, private networks, Tailscale (100.64 to 100.127)
        const int x = a >> 24, y = a >> 16 & 255; return x == 127 || x == 10 || (x == 192 && y == 168) || (x == 172 && y >= 16 && y < 32) || (x == 169 && y == 254) || (x == 100 && y >= 64 && y < 128);
    }
    static std::string text(uint32_t a) { char s[32]; snprintf(s, sizeof s, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255); return s; }
    static uint32_t address(bool tail) {      // this Mac at home (cable or Wi-Fi), or in Tailscale. 0 = none
        ifaddrs *l = nullptr; uint32_t best = 0; std::string bestName; if (getifaddrs(&l)) return 0;
        for (ifaddrs *i = l; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP)) continue; const uint32_t a = ntohl(((sockaddr_in *)i->ifa_addr)->sin_addr.s_addr); const std::string n = i->ifa_name; const bool ts = a >> 24 == 100 && (a >> 16 & 255) >= 64 && (a >> 16 & 255) < 128;
            if (tail ? !ts : ts || n.compare(0, 2, "en") || !near(a) || a >> 16 == 0xA9FE) continue; if (!best || n.size() < bestName.size() || (n.size() == bestName.size() && n < bestName)) { best = a; bestName = n; }
        }
        freeifaddrs(l); return best;
    }
    // the name of the page at home: rawcam.local. macOS changes the name of the Mac by itself now and then, and the number (IP) can change too, so the page gets a name of its own
    std::string name = "rawcam"; DNSServiceRef dns = nullptr; DNSRecordRef record = nullptr; uint32_t named = 0; std::atomic<bool> nameTaken{false};
    void tellName() {      // now and then again: the Mac may have a new address
        const uint32_t a = address(false); if (a == named || !a) return; const uint32_t n = htonl(a);
        if (record) { if (DNSServiceUpdateRecord(dns, record, 0, 4, &n, 60) == kDNSServiceErr_NoError) { named = a; return; } DNSServiceRefDeallocate(dns); dns = nullptr; record = nullptr; }
        if (!dns) { if (DNSServiceCreateConnection(&dns) != kDNSServiceErr_NoError) { dns = nullptr; return; } DNSServiceSetDispatchQueue(dns, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0)); }
        const std::string full = name + ".local."; auto done = [](DNSServiceRef, DNSRecordRef, DNSServiceFlags, DNSServiceErrorType e, void *me) { ((Remote *)me)->nameTaken = e != kDNSServiceErr_NoError; };
        if (DNSServiceRegisterRecord(dns, &record, kDNSServiceFlagsUnique, kDNSServiceInterfaceIndexAny, full.c_str(), kDNSServiceType_A, kDNSServiceClass_IN, 4, &n, 60, done, this) == kDNSServiceErr_NoError) named = a; else { record = nullptr; nameTaken = true; }
    }
    void dropName() { if (dns) DNSServiceRefDeallocate(dns); dns = nullptr; record = nullptr; named = 0; }
    std::string link(bool away) {      // what the QR code says. The key stands behind the #: a browser never sends that part over the network
        const uint32_t a = address(away); if (!a) return ""; const std::string host = away || nameTaken ? text(a) : name + ".local"; return "http://" + host + ":" + std::to_string(port) + "/#" + key;
    }

    // ---- small helpers
    static double clock() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) * 1e-9; }
    static std::string freshKey() { uint8_t b[20]; if (SecRandomCopyBytes(kSecRandomDefault, sizeof b, b)) abort(); static const char *a = "abcdefghijkmnpqrstuvwxyz23456789"; std::string s; for (uint8_t x : b) s += a[x & 31]; return s; }      // 100 random bits
    static bool same(const std::string &a, const std::string &b) { if (a.size() != b.size() || a.empty()) return false; uint8_t d = 0; for (size_t i = 0; i < a.size(); i++) d |= a[i] ^ b[i]; return !d; }
    static std::string base64(const uint8_t *p, size_t n) { static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string s; for (size_t i = 0; i < n; i += 3) { const uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0); s += t[v >> 18]; s += t[v >> 12 & 63]; s += i + 1 < n ? t[v >> 6 & 63] : '='; s += i + 2 < n ? t[v & 63] : '='; } return s; }
    static bool sendAll(int fd, const void *p, size_t n) { const char *c = (const char *)p; while (n) { ssize_t k = ::send(fd, c, n, 0); if (k <= 0) return false; c += k; n -= k; } return true; }
    static bool readAll(int fd, void *p, size_t n) { char *c = (char *)p; while (n) { ssize_t k = ::recv(fd, c, n, 0); if (k <= 0) return false; c += k; n -= k; } return true; }
    static std::string low(std::string s) { for (char &c : s) c = tolower(c); return s; }
    static std::string head(const std::string &req, const char *name_) {      // one line of the request
        const std::string l = low(req), n = std::string("\r\n") + name_ + ":"; size_t a = l.find(n); if (a == std::string::npos) return ""; a += n.size(); while (a < req.size() && req[a] == ' ') a++; return req.substr(a, req.find("\r\n", a) - a);
    }
    static bool goodHost(std::string h) {      // only names that can be this Mac. Without this a strange web site could reach the page through its own name
        h = low(h); const size_t c = h.rfind(':'); if (c != std::string::npos) h = h.substr(0, c); if (h.empty()) return false; in_addr a; if (inet_pton(AF_INET, h.c_str(), &a) == 1 || h == "localhost") return true;
        auto ends = [&](const char *e) { const size_t n = strlen(e); return h.size() > n && !h.compare(h.size() - n, n, e); }; return ends(".local") || ends(".ts.net") || h.find('.') == std::string::npos;
    }

    // ---- the server
    std::mutex mu; std::vector<std::shared_ptr<Client>> all; int listener = -1, nextId = 1; std::thread door; std::atomic<bool> closing{false}, away{false};      // away: Tailscale devices may come in too
    bool start(int p) {
        if (on) return true; port = p; closing = false; listener = socket(AF_INET, SOCK_STREAM, 0); int y = 1; setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &y, sizeof y); fcntl(listener, F_SETFD, FD_CLOEXEC);
        sockaddr_in a = {}; a.sin_len = sizeof a; a.sin_family = AF_INET; a.sin_port = htons(p); a.sin_addr.s_addr = INADDR_ANY; if (::bind(listener, (sockaddr *)&a, sizeof a) || ::listen(listener, 8)) { ::close(listener); listener = -1; return false; }
        on = true; door = std::thread([this] { pthread_setname_np("remote door"); welcome(); }); tellName(); return true;
    }
    void stop() {
        if (!on) return; closing = true; on = false; ::shutdown(listener, SHUT_RDWR); ::close(listener); listener = -1; if (door.joinable()) door.join(); std::vector<std::shared_ptr<Client>> l; { std::lock_guard<std::mutex> g(mu); l.swap(all); }
        for (auto &c : l) bye(*c); for (auto &c : l) { if (c->in.joinable()) c->in.join(); if (c->out.joinable()) c->out.join(); ::close(c->fd); } dropName(); count();
    }
    ~Remote() { stop(); }
    void bye(Client &c) { c.dead = true; ::shutdown(c.fd, SHUT_RDWR); c.cv.notify_all(); }
    void sweep() {      // devices that left
        std::vector<std::shared_ptr<Client>> l; { std::lock_guard<std::mutex> g(mu); for (size_t i = 0; i < all.size();) if (all[i]->gone) { l.push_back(all[i]); all.erase(all.begin() + i); } else i++; }
        for (auto &c : l) { bye(*c); if (c->in.joinable()) c->in.join(); if (c->out.joinable()) c->out.join(); ::close(c->fd); } if (l.size()) count();
    }
    void welcome() {
        while (!closing) {
            sockaddr_in a = {}; socklen_t n = sizeof a; const int fd = ::accept(listener, (sockaddr *)&a, &n); if (closing) { if (fd >= 0) ::close(fd); break; } if (fd < 0) { usleep(50000); continue; } sweep();
            int y = 1; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &y, sizeof y); setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &y, sizeof y); fcntl(fd, F_SETFD, FD_CLOEXEC); int room = 256 << 10; setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &room, sizeof room);      // small on purpose: pictures must not pile up in there
            timeval tv = {6, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
            size_t have; { std::lock_guard<std::mutex> g(mu); have = all.size(); } const uint32_t from = ntohl(a.sin_addr.s_addr); if (!near(from) || (from >> 24 == 100 && !away) || have >= 40) { ::close(fd); continue; }
            auto c = std::make_shared<Client>(); c->fd = fd; c->from = text(ntohl(a.sin_addr.s_addr)); std::lock_guard<std::mutex> g(mu); c->id = nextId++; all.push_back(c); c->in = std::thread([this, c] { pthread_setname_np("remote"); talk(*c); bye(*c); c->gone = true; count(); });
        }
    }
    void answer(int fd, const char *code, const std::string &type, const std::string &body) {
        const std::string h = std::string("HTTP/1.1 ") + code + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\nCache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nContent-Security-Policy: default-src 'self' 'unsafe-inline' blob: data: ws:; frame-ancestors 'none'; form-action 'none'\r\nReferrer-Policy: no-referrer\r\n\r\n"; if (sendAll(fd, h.data(), h.size())) sendAll(fd, body.data(), body.size());
    }
    void talk(Client &c) {      // one connection: the page, or the live line
        std::string req; char b[2048]; while (req.find("\r\n\r\n") == std::string::npos) { ssize_t k = ::recv(c.fd, b, sizeof b, 0); if (k <= 0 || req.size() > 16000) return; req.append(b, k); if (req[0] != 'G') return; }      // also ends a try with https
        const size_t s = req.find(' '), e = req.find(' ', s + 1); if (req.compare(0, 4, "GET ") || e == std::string::npos) return; std::string path = req.substr(s + 1, e - s - 1); path = path.substr(0, path.find('?')); const std::string host = head(req, "host"); if (!goodHost(host)) { answer(c.fd, "403 Forbidden", "text/plain", "no"); return; }
        if (path != "/ws") { File f = file ? file(path) : File(); if (f.data) answer(c.fd, "200 OK", f.type, *f.data); else answer(c.fd, "404 Not Found", "text/plain", "nothing here"); return; }
        const std::string from = head(req, "origin"), k = head(req, "sec-websocket-key"); if (k.empty() || (from.size() && low(from) != "http://" + low(host))) { answer(c.fd, "403 Forbidden", "text/plain", "no"); return; }      // only our own page may open the line
        const std::string mix = k + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"; uint8_t d[CC_SHA1_DIGEST_LENGTH]; CC_SHA1(mix.data(), (CC_LONG)mix.size(), d); const std::string yes = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + base64(d, sizeof d) + "\r\n\r\n";
        if (!sendAll(c.fd, yes.data(), yes.size())) return; std::string m; int op; if (!frame(c, m, op) || op != 1) return;
        if (!same(m, key)) { put(c.fd, 1, "{\"t\":\"key\"}"); usleep(1200000); return; }      // slow on purpose: nobody can try many keys
        { std::lock_guard<std::mutex> g(mu); int n = 0; for (auto &x : all) n += x->known && !x->dead; if (n >= MOST) { put(c.fd, 1, "{\"t\":\"full\"}"); return; } } c.known = true; c.out = std::thread([this, &c] { pthread_setname_np("remote out"); write(c); }); if (got) got(c.id, "{\"a\":\"hello\"}"); count();
        while (!c.dead && frame(c, m, op)) { if (op == 8) break; if (op != 1 || m.empty()) continue; if (m[0] == '+') { std::lock_guard<std::mutex> g(c.mu); if (c.flying) c.flying--; c.cv.notify_all(); } else if (m[0] == '{' && got) got(c.id, m); }
    }
    bool frame(Client &c, std::string &m, int &op) {      // one whole message from the device; also answers its pings. The device says something at least every 2 seconds, or it is gone (6 s)
        m.clear(); op = 0;
        for (;;) {
            uint8_t h[2]; if (!readAll(c.fd, h, 2)) return false; const bool fin = h[0] & 0x80; const int o = h[0] & 15; uint64_t n = h[1] & 127; if (!(h[1] & 0x80)) return false;
            if (n == 126) { uint8_t x[2]; if (!readAll(c.fd, x, 2)) return false; n = x[0] << 8 | x[1]; } else if (n == 127) return false; if (m.size() + n > 65535) return false; uint8_t k[4]; if (!readAll(c.fd, k, 4)) return false; std::string p(n, 0); if (n && !readAll(c.fd, &p[0], n)) return false; for (uint64_t i = 0; i < n; i++) p[i] ^= k[i & 3];
            if (o == 9) { std::lock_guard<std::mutex> g(c.mu); c.texts.push_back("\x0A" + p); c.cv.notify_all(); continue; } if (o == 10) continue; if (o == 8) { op = 8; return true; } if (o) op = o; m += p; if (fin) return true;
        }
    }
    static bool put(int fd, int op, const std::string &d, int kind = 0) {
        uint8_t h[11]; int n = 2; const uint64_t len = d.size() + (kind ? 1 : 0); h[0] = 0x80 | op; if (len < 126) h[1] = len; else if (len < 65536) { h[1] = 126; h[2] = len >> 8; h[3] = len; n = 4; } else { h[1] = 127; for (int i = 0; i < 8; i++) h[2 + i] = len >> (56 - 8 * i); n = 10; } if (kind) h[n++] = kind; return sendAll(fd, h, n) && sendAll(fd, d.data(), d.size());
    }
    void write(Client &c) {      // texts first, then the newest picture. At most 2 pictures are on their way
        while (!c.dead) {
            std::string t; Blob p; int kind = 0; bool any = false;
            { std::unique_lock<std::mutex> g(c.mu); auto ready = [&] { if (c.dead || c.texts.size()) return true; if (c.flying >= 2 && clock() - c.flownAt > 1.5) c.flying = 0; if (c.flying < 2) for (auto &x : c.pic) if (x) return true; return false; }; c.cv.wait_for(g, std::chrono::milliseconds(500), ready); if (c.dead) break;
              if (c.texts.size()) { t.swap(c.texts.front()); c.texts.pop_front(); any = true; } else if (c.flying < 2) for (int k = KINDS - 1; k > 0; k--) if (c.pic[k]) { p = c.pic[k]; c.pic[k] = nullptr; kind = k; c.flying++; c.flownAt = clock(); break; } }
            if (any) { if (t.size() && t[0] == '\x0A') { if (!put(c.fd, 10, t.substr(1))) break; } else if (!put(c.fd, 1, t)) break; } else if (p && !put(c.fd, 2, *p, kind)) break;
        }
        bye(c);
    }

    // ---- for the app
    std::vector<std::shared_ptr<Client>> known() { std::vector<std::shared_ptr<Client>> l; std::lock_guard<std::mutex> g(mu); for (auto &c : all) if (c->known && !c->dead && !c->gone) l.push_back(c); return l; }
    void count() {      // what do the devices look at?
        int n = 0, w = 0; bool ti = false, li = false; for (auto &c : known()) if (c->watch) { n++; w |= 1 << c->size; if (c->page == 1) { ti |= c->group == 4; li |= c->group == 0; } } watching = n; sizes = w; tiles = ti; light = li; if (changed && !closing) changed();
    }
    void looks(int id, bool watch, int size, int page, int group) { for (auto &c : known()) if (c->id == id) { c->watch = watch; c->size = std::min(2, std::max(0, size)); c->page = page; c->group = group; if (!watch) { std::lock_guard<std::mutex> g(c->mu); for (auto &p : c->pic) p = nullptr; } } count(); }
    void tell(const std::string &t, int id = 0) { for (auto &c : known()) if (!id || c->id == id) { std::lock_guard<std::mutex> g(c->mu); if (c->texts.size() > 60) { c->dead = true; } c->texts.push_back(t); c->cv.notify_all(); } }
    bool hungry(int size) { for (auto &c : known()) if (c->watch && c->size == size) { std::lock_guard<std::mutex> g(c->mu); if (!c->pic[PICTURE]) return true; } return false; }      // is somebody ready for the next picture? If not, it need not be made
    void picture(int kind, Blob b, int size = 0) { for (auto &c : known()) if (c->watch && (kind == PICTURE ? c->size == size : c->page == 1 && c->group == (kind == TILES ? 4 : 0))) { std::lock_guard<std::mutex> g(c->mu); c->pic[kind] = b; c->cv.notify_all(); } }
};
