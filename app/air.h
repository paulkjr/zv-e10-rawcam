// The camera over Wi-Fi, for when the USB cable is not in. Our camera plugin has a switch "Wi-Fi remote" (SYSTEM); the small server behind it speaks the words in zvp_air.h there.
// RawCam learns the address and the key while it is on the cable (Link::hear, pieces 32 to 39) and keeps them in the file air_key, which only the owner of this Mac can read.
// The key never goes over the air: each side proves that it knows it (HMAC-SHA256 over two random numbers).
// No live picture comes this way, that one stays on HDMI. The cable always goes first: when it is in, this one lets go.
#include <CommonCrypto/CommonHMAC.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
struct Air {
    enum { PORT = 4003, WORDS = 11, W_ISO = 0, W_SHUTTER, W_FSTOP, W_COMP, W_KELVIN, W_MODE, W_PROFILE, SW = 640, SH = 480, KEYLEN = 20 };      // the words as the camera counts them
    enum How { OFF, NOKEY, CABLE, LOOKING, NOTFOUND, NEWCODE, IN };      // what the card says
    std::atomic<bool> want{false}, usb{false}, live{false}, look{false}, kick{false}, seen{false}, menu{false}, recording{false}; std::atomic<int> how{OFF}, kelvin{-1}, kelvinWant{-1};
    std::function<void()> news;      // there is a new picture of the camera's own screen, or something else to draw
    std::atomic<double> usbAt{0};

    // ---- what the window may ask
    std::string where() { std::lock_guard<std::mutex> l(mu); return address; }
    std::string locked(int word) { std::lock_guard<std::mutex> l(mu); return word >= 0 && word < WORDS ? locks[word] : ""; }
    std::string saying() { std::lock_guard<std::mutex> l(mu); return now() - saidAt < 3.5 ? said : ""; }
    bool known() { std::lock_guard<std::mutex> l(mu); return key.size() == KEYLEN; }
    void picture(uint32_t *to) { std::lock_guard<std::mutex> l(mu); for (size_t i = 0; i < screen.size(); i++) { const uint32_t v = screen[i], a = (v & 15) * 17; to[i] = (v >> 12 & 15) * a / 15 | ((v >> 8 & 15) * a / 15) << 8 | ((v >> 4 & 15) * a / 15) << 16 | 255u << 24; } }      // black where the live picture is
    void finger(int x, int y, bool down) { char b[40]; snprintf(b, sizeof b, "tap %d %d %d", std::min(SW - 1, std::max(0, x)), std::min(SH - 1, std::max(0, y)), down); line(b, down); }
    void pressMenu() { line("menu", false); }
    void forget() { { std::lock_guard<std::mutex> l(mu); key.clear(); address.clear(); } unlink(file.c_str()); leave = kick = true; }
    void change(bool on) { want = on; leave = !on; kick = true; }

    void start(const std::string &home, bool on) {
        file = home + "/air_key"; want = on; const char *t = getenv("RAWCAM_AIR"); if (getenv("RAWCAM_TEST") && !t) return;      // a test never looks for the real camera
        if (FILE *f = fopen(file.c_str(), "r")) { char k[64] = "", a[64] = ""; if (fscanf(f, "%63s %63s", k, a) >= 1 && good(k)) { key = k; in_addr x; address = inet_pton(AF_INET, a, &x) == 1 ? a : ""; } fclose(f); }
        if (t) { fixed = t; if (const size_t c = fixed.find(':'); c != std::string::npos) { port = atoi(fixed.c_str() + c + 1); fixed.resize(c); } }
        std::thread([this] { run(); }).detach();
    }

    // ---- the key, told by the camera over the cable. USB thread
    void hear(uint32_t w) {
        const int k = (int)(w >> 26) - 32; if (k < 0 || k > 7 || got[k] == w) return; got[k] = w; for (int i = 0; i < 8; i++) if ((got[i] >> 26) != 32u + i || (got[i] >> 20 & 63) != (w >> 20 & 63)) return;
        std::string n(KEYLEN, 0); for (int i = 0; i < KEYLEN; i++) n[i] = letters()[got[i / 4] >> (i % 4 * 5) & 31]; const uint32_t ip = (got[5] & 0xFFFF) << 16 | (got[6] & 0xFFFF); std::string all = n; for (int i = 0; i < 4; i++) all += (char)(ip >> (24 - 8 * i));
        uint32_t a = 1, b = 0; for (uint8_t c : all) { a = (a + c) % 251; b = (b + a) % 251; } if ((b << 8 | a) != (got[7] & 0xFFFFF) || !ip) return;
        in_addr x; x.s_addr = htonl(ip); char t[32]; inet_ntop(AF_INET, &x, t, sizeof t); { std::lock_guard<std::mutex> l(mu); if (key == n && address == t) return; key = n; address = t; } save(); say("the camera told its Wi-Fi remote, address %s", t); kick = true;
    }

private:
    std::mutex mu; std::string key, address, file, fixed, locks[WORDS], said, mine, theirs; double saidAt = -99; std::vector<uint16_t> screen = std::vector<uint16_t>(SW * SH); std::vector<std::string> lines;
    std::vector<int64_t> list[WORDS]; int port = PORT, place[WORDS]; int64_t sent[WORDS]; double sentAt[WORDS]; uint32_t got[8] = {}; std::atomic<bool> leave{false}; const bool tests = getenv("RAWCAM_TEST"); bool in = false, refused = false; double heard = 0;
    static const char *letters() { return "abcdefghijkmnpqrstuvwxyz23456789"; }
    static bool good(const std::string &k) { return k.size() == KEYLEN && k.find_first_not_of(letters()) == std::string::npos; }
    void line(const std::string &s, bool move) { std::lock_guard<std::mutex> l(mu); if (!live) return; if (move && lines.size() && lines.back().size() > 4 && lines.back().compare(0, 4, "tap ") == 0 && lines.back().back() == '1') lines.back() = s; else if (lines.size() < 64) lines.push_back(s); }      // of many moves only the newest counts
    void save() {
        std::string t; { std::lock_guard<std::mutex> l(mu); t = key + " " + address + "\n"; } const std::string n = file + ".new"; unlink(n.c_str()); const int f = ::open(n.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
        const bool ok = f >= 0 && write(f, t.data(), t.size()) == (ssize_t)t.size(); if (f >= 0) ::close(f); if (!ok || rename(n.c_str(), file.c_str())) say("the key for the Wi-Fi remote could not be saved");
    }
    void tell() { if (news) news(); }
    void be(int h) { if (how.exchange(h) != h) tell(); }
    void nap(double s) { const double e = now() + s; while (!quitting && now() < e && !kick.exchange(false)) usleep(50000); }

    // ---- the thread
    void run() {
        pthread_setname_np("camera over Wi-Fi"); int misses = 0; usbAt = now();
        while (!quitting) {
            leave = false; const bool k = known(); if (!want || !k || usb) { misses = 0; be(!want ? OFF : !k ? NOKEY : CABLE); nap(.3); continue; }
            if (now() - usbAt < 2.5) { nap(.2); continue; }      // RawCam looks for the cable every 2 seconds
            if (how != NOTFOUND && how != NEWCODE) be(LOOKING); refused = false; const int f = dial(); if (f >= 0) { talk(f); ::close(f); } const bool was = live; gone();
            if (quitting) break; if (was) { say("camera over Wi-Fi: gone"); misses = 0; be(LOOKING); nap(1); continue; } misses++; if (refused) { be(NEWCODE); nap(30); } else { if (misses > 1) be(NOTFOUND); nap(std::min(20, 2 + 3 * misses)); }
        }
    }
    bool stop() { return quitting || usb || leave || !want; }
    int dial() {      // the address the camera told first, then its name in the net: the address can change
        std::string a = where(); for (const std::string &h : {fixed.size() ? fixed : a, fixed.size() ? std::string() : std::string("zv-e10.local")}) if (h.size() && !stop()) if (const int f = dial(h); f >= 0) return f; return -1;
    }
    int dial(const std::string &host) {
        addrinfo q = {}, *r = nullptr; q.ai_family = AF_INET; q.ai_socktype = SOCK_STREAM; if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &q, &r) || !r) return -1;
        const int f = socket(AF_INET, SOCK_STREAM, 0); int one = 1; if (f < 0) { freeaddrinfo(r); return -1; } setsockopt(f, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); setsockopt(f, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); fcntl(f, F_SETFD, FD_CLOEXEC); fcntl(f, F_SETFL, O_NONBLOCK);
        int rc = connect(f, r->ai_addr, r->ai_addrlen); char t[32] = ""; inet_ntop(AF_INET, &((sockaddr_in *)r->ai_addr)->sin_addr, t, sizeof t); freeaddrinfo(r);
        if (rc && errno == EINPROGRESS) for (int i = 0; i < 20 && rc && !stop(); i++) { pollfd p = {f, POLLOUT, 0}; if (poll(&p, 1, 100) > 0) { socklen_t n = sizeof rc; getsockopt(f, SOL_SOCKET, SO_ERROR, &rc, &n); break; } }
        if (rc) { ::close(f); return -1; } peer = t; return f;
    }
    std::string peer;
    static std::string hex(const uint8_t *b, size_t n) { std::string s; char c[3]; for (size_t i = 0; i < n; i++) { snprintf(c, 3, "%02x", b[i]); s += c; } return s; }
    std::string proof(const char *who, const std::string &a, const std::string &b) { std::string k; { std::lock_guard<std::mutex> l(mu); k = key; } const std::string t = who + a + b; uint8_t h[32]; CCHmac(kCCHmacAlgSHA256, k.data(), k.size(), t.data(), t.size(), h); return hex(h, 32); }
    bool push(int f, const char *p, size_t n) { for (int i = 0; n && i < 40; i++) { const ssize_t k = ::send(f, p, n, 0); if (k > 0) { p += k; n -= k; continue; } if (k < 0 && errno != EAGAIN && errno != EINTR) return false; pollfd q = {f, POLLOUT, 0}; poll(&q, 1, 50); } return !n; }
    bool put(int f, const std::string &s, int op = 1) {      // one message. From this side every one is masked, that is how a WebSocket wants it
        std::string o; o += (char)(0x80 | op); if (s.size() < 126) o += (char)(0x80 | s.size()); else { o += (char)0xFE; o += (char)(s.size() >> 8); o += (char)s.size(); } const uint32_t m = arc4random(); o.append((const char *)&m, 4); for (size_t i = 0; i < s.size(); i++) o += (char)(s[i] ^ ((const char *)&m)[i & 3]); return push(f, o.data(), o.size());
    }
    void gone() {
        const bool was = live; if (was) { for (int k : {ISO, SHUTTER, FSTOP, PP, BATTERY}) { camNow[k] = -1; camWant[k] = -1; } bodyC10 = cellC10 = -1; liveSince = 0; std::lock_guard<std::mutex> l(listMu); for (int k : {ISO, SHUTTER, FSTOP}) allowed[k].clear(); }
        kelvin = kelvinWant = -1; in = seen = menu = recording = false; { std::lock_guard<std::mutex> l(mu); for (auto &x : locks) x.clear(); lines.clear(); std::fill(screen.begin(), screen.end(), 0); } for (auto &x : list) x.clear(); live = false; if (was) tell();
    }
    void talk(int f) {
        uint8_t r[16]; arc4random_buf(r, 16); mine = hex(r, 16); theirs.clear(); for (int i = 0; i < WORDS; i++) { sent[i] = -1; sentAt[i] = 0; place[i] = -1; }
        const std::string q = "GET /air HTTP/1.1\r\nHost: " + peer + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"; if (!push(f, q.data(), q.size())) return;
        std::string b; bool open = false, looking = false; double pinged = now(); heard = now(); char c[65536];
        while (!stop() && now() - heard < 5) {
            pollfd p = {f, POLLIN, 0}; poll(&p, 1, 20); if (const ssize_t n = recv(f, c, sizeof c, 0); n > 0) { b.append(c, n); heard = now(); } else if (!n || (errno != EAGAIN && errno != EINTR)) return;
            if (!open) { const size_t e = b.find("\r\n\r\n"); if (e == std::string::npos) { if (b.size() > 4096) return; continue; } if (b.compare(0, 12, "HTTP/1.1 101")) return; b.erase(0, e + 4); open = true; }
            size_t at = 0; for (;;) {
                if (b.size() - at < 2) break; const uint8_t *m = (const uint8_t *)b.data() + at; size_t n = m[1] & 127, h = 2; if (n == 126) { if (b.size() - at < 4) break; n = (size_t)m[2] << 8 | m[3]; h = 4; } else if (n == 127) { if (b.size() - at < 10) break; n = 0; for (int i = 2; i < 10; i++) n = n << 8 | m[i]; h = 10; }
                if (n > 2 << 20) return; if (b.size() - at < h + n) break; const int op = m[0] & 15; if (op == 8) return; if (op == 9) put(f, std::string((const char *)m + h, n), 10); if (op == 2 && in) pieces(m + h, n); if (op == 1) { @autoreleasepool { if (!text(f, (const char *)m + h, n)) return; } } at += h + n;
            }
            b.erase(0, at); if (!in) continue;
            if (look != looking) { looking = look; if (!put(f, looking ? "look 1" : "look 0")) return; } if (now() - pinged > 1.5) { pinged = now(); if (!put(f, "ping")) return; } if (!wishes(f)) return;
        }
    }
    bool text(int f, const char *t, size_t n) {      // false = the line ends
        NSDictionary *d = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:t length:n] options:0 error:nil]; if (![d isKindOfClass:NSDictionary.class] || ![d[@"t"] isKindOfClass:NSString.class]) return true; NSString *k = d[@"t"]; auto word = [&](NSString *x) -> std::string { return [d[x] isKindOfClass:NSString.class] ? [d[x] UTF8String] : ""; };
        if (!in) {
            if ([k isEqual:@"hi"]) { theirs = word(@"n"); if (theirs.size() != 32) return false; return put(f, "auth " + mine + " " + proof("d", theirs, mine) + " mac"); }
            if ([k isEqual:@"no"]) { refused = true; say("camera over Wi-Fi: it has a new code"); return false; } if (![k isEqual:@"ok"]) return true;
            if (theirs.empty() || word(@"h") != proof("c", mine, theirs)) { say("camera over Wi-Fi: this is not our camera"); return false; } in = true;
            bool fresh; { std::lock_guard<std::mutex> l(mu); fresh = fixed.empty() && address != peer; if (fresh) address = peer; } if (fresh) save(); return true;
        }
        if ([k isEqual:@"l"]) { lists(d[@"w"]); return true; } if (![k isEqual:@"s"] || stop()) return true;
        auto at = [&](NSString *x, NSUInteger i) -> int { NSArray *a = d[x]; return [a isKindOfClass:NSArray.class] && i < a.count && [a[i] isKindOfClass:NSNumber.class] ? [a[i] intValue] : -1; }; auto num = [&](NSString *x) -> int { return [d[x] isKindOfClass:NSNumber.class] ? [d[x] intValue] : -1; };
        for (int i = 0; i < WORDS; i++) place[i] = at(@"v", i); values(); camNow[BATTERY] = num(@"bat"); bodyC10 = at(@"hot", 0); cellC10 = at(@"hot", 1); seen = num(@"scr") > 0; menu = num(@"menu") > 0; recording = num(@"rec") > 0;
        { std::lock_guard<std::mutex> l(mu); NSArray *a = d[@"l"]; for (NSUInteger i = 0; i < WORDS; i++) locks[i] = [a isKindOfClass:NSArray.class] && i < a.count && [a[i] isKindOfClass:NSString.class] ? [a[i] UTF8String] : ""; if (const std::string s = word(@"say"); s.size()) { said = s; saidAt = now(); } }
        if (!live) { liveSince = now(); live = true; say("camera over Wi-Fi: connected, %s", peer.c_str()); } be(IN); tell(); return true;
    }
    static int64_t numberOf(int word, const char *t) {      // the text on the camera's wheel -> RawCam's own number
        if (word == W_ISO) return !strcmp(t, "AUTO") ? 0xFFFFFF : atoi(t) > 0 ? atoi(t) : -1; if (word == W_KELVIN) return atoi(t) > 0 ? atoi(t) : -1; if (word == W_FSTOP) return atof(t) > 0 ? lround(atof(t) * 100) : -1; if (word == W_PROFILE) return !strncmp(t, "PP", 2) ? atoi(t + 2) : 0;
        if (word == W_SHUTTER) { if (!strncmp(t, "1/", 2)) return atoi(t + 2) > 0 ? 1 << 16 | (atoi(t + 2) & 0xFFFF) : -1; return atoi(t) > 0 ? (int64_t)atoi(t) << 16 | 1 : -1; } return -1;
    }
    void lists(NSArray *w) {
        if (![w isKindOfClass:NSArray.class]) return; for (NSUInteger i = 0; i < WORDS; i++) { std::vector<int64_t> v; NSArray *a = i < w.count ? w[i] : nil; if ([a isKindOfClass:NSArray.class]) for (NSUInteger j = 1; j < a.count; j++) v.push_back([a[j] isKindOfClass:NSString.class] ? numberOf((int)i, [a[j] UTF8String]) : -1); list[i] = v; }
        if (!stop()) { { std::lock_guard<std::mutex> l(listMu); allowed[ISO] = list[W_ISO]; allowed[SHUTTER] = list[W_SHUTTER]; allowed[FSTOP] = list[W_FSTOP]; } values(); }
    }
    int64_t valueOf(int w) { return place[w] >= 0 && place[w] < (int)list[w].size() ? list[w][place[w]] : -1; }
    void values() { camNow[ISO] = valueOf(W_ISO); camNow[SHUTTER] = valueOf(W_SHUTTER); camNow[FSTOP] = valueOf(W_FSTOP); camNow[PP] = valueOf(W_PROFILE); kelvin = (int)valueOf(W_KELVIN); }
    template <class T> bool wish(int f, int w, std::atomic<T> &to, int64_t is) {
        T v = to; if (v < 0) { sent[w] = -1; return true; } if (sent[w] == v && (v == is || now() - sentAt[w] > 2.5)) { if (tests) say("camera over Wi-Fi: word %d to %lld %s after %.0f ms", w, (long long)v, v == is ? "taken" : "NOT taken", 1000 * (now() - sentAt[w])); to.compare_exchange_strong(v, -1); sent[w] = -1; tell(); return true; }      // done, or the camera does not want to
        if (sent[w] == v || now() - sentAt[w] < .12) return true; int best = -1; double far = 1e18; for (size_t i = 0; i < list[w].size(); i++) if (const double d = fabs((double)(list[w][i] - v)); list[w][i] >= 0 && d < far) { far = d; best = (int)i; }
        sent[w] = v; sentAt[w] = now(); return best < 0 || (far && w != W_KELVIN) || put(f, "set " + std::to_string(w) + " " + std::to_string(best));
    }
    bool wishes(int f) {
        if (!wish(f, W_ISO, camWant[ISO], camNow[ISO]) || !wish(f, W_SHUTTER, camWant[SHUTTER], camNow[SHUTTER]) || !wish(f, W_FSTOP, camWant[FSTOP], camNow[FSTOP]) || !wish(f, W_KELVIN, kelvinWant, kelvin)) return false;
        std::vector<std::string> o; { std::lock_guard<std::mutex> l(mu); o.swap(lines); } for (auto &s : o) if (!put(f, s)) return false; return true;
    }
    void pieces(const uint8_t *m, size_t n) {      // changed squares of the camera's own screen, 32 x 32 dots, packed
        if (n < 1 || m[0] != 1) return; { std::lock_guard<std::mutex> l(mu);
            for (size_t i = 1; i + 4 <= n;) { const int x = m[i] * 32, y = m[i + 1] * 32; const size_t e = i + 4 + ((size_t)m[i + 2] << 8 | m[i + 3]); size_t q = i + 4; if (e > n || x + 32 > SW || y + 32 > SH) return; int o = 0;
                while (q < e && o < 1024) { int c = m[q++]; const bool same = c < 128; c = same ? c + 1 : c - 127; while (c-- && o < 1024) { if (q + 2 > e) return; screen[(y + o / 32) * SW + x + o % 32] = (uint16_t)(m[q] | m[q + 1] << 8); o++; if (!same) q += 2; } if (same) q += 2; } i = e; } }
        tell();
    }
};
static Air &air = *new Air;      // never taken down: its thread may still wait for an answer of the net when the app ends
