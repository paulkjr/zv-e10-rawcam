// The wheel on the camera's own screen and RawCam tell each other their values. Needs our camera plugin with INFO bit 20 (zvp_link.h in the plugin has the same words).
// Everything goes in pieces of 32 bits, 0 = nothing. At 60 no question is added: one piece goes along with every call (0x9F0E, fifth number), and the camera's wish comes in
// the head of the tail behind every picture. At 30 there is one small question, 0x9F10, four times a second.
// To the camera: what it is << 26 | the value. From the camera: what it is << 26 | a number that goes up with every wish << 20 | the value.
enum { L_ISO = 1, L_SHUTTER, L_FSTOP, L_KELVIN, L_LOST, L_SUM, L_NAME = 16, L_PARTS = 8, L_ALL = L_NAME + L_PARTS, L_AUTO = 0xFFFFF };
static std::atomic<int> linkKelvin{0}, linkWarm{-1}; static std::mutex linkMu; static std::string linkLook;      // Warmth and the name of the LUT, written by the window / the Warmth that was turned on the camera
static void linkName(const std::string &s) { std::lock_guard<std::mutex> l(linkMu); linkLook = s.substr(0, L_PARTS * 3); }
struct Link {
    uint32_t told[L_ALL], heard[L_KELVIN + 1]; int turn = 0; std::string look; double at = 0;
    void start() { std::fill(told, told + L_ALL, 1u << 31); std::fill(heard, heard + L_KELVIN + 1, 0u); turn = 0; at = 0; linkWarm = -1; }
    static uint32_t numberOf(int k, int64_t v) {      // RawCam's own number for ISO, shutter and f-stop -> the camera's
        if (v < 0) return 0; if (k == L_FSTOP) return (uint32_t)v & 0xFFFF; if (k == L_ISO) return (v & 0xFFFFFF) == 0xFFFFFF ? L_AUTO : (uint32_t)v & 0xFFFFFF;
        const uint32_t a = v >> 16 & 0xFFFF, b = v & 0xFFFF; return a && b >= a ? (b + a / 2) / a : 0; }      // 1/250 s = 250, longer than a second = unknown
    uint32_t value(int k) {
        if (k <= L_FSTOP) { const int c = k - L_ISO + ISO; const int64_t w = camWant[c]; return numberOf(k, w >= 0 ? w : camNow[c].load()); }
        if (k == L_KELVIN) return std::max(0, linkKelvin.load()); if (k == L_LOST) return std::min(lostSeq.load(), (1u << 26) - 1);
        if (k == L_SUM) { uint32_t a = 1, b = 0; for (uint8_t c : look) { a = (a + c) % 251; b = (b + a) % 251; } return look.empty() ? 0 : (uint32_t)look.size() << 16 | b << 8 | a; }
        uint32_t v = 0; for (size_t i = 0; i < 3; i++) if (const size_t p = (k - L_NAME) * 3 + i; p < look.size()) v |= (uint32_t)(uint8_t)look[p] << 8 * i; return v;
    }
    uint32_t piece() {      // the next one for the camera: something new first, else one after the other
        { std::lock_guard<std::mutex> l(linkMu); look = linkLook; }
        const int many = L_SUM + (int)(look.size() + 2) / 3; auto kind = [](int i) { return i < L_SUM ? i + 1 : L_NAME + i - L_SUM; }; int pick = turn % many;
        for (int i = 0; i < many; i++) if (const int n = (turn + i) % many; told[kind(n)] != value(kind(n))) { pick = n; break; }
        turn = (pick + 1) % many; const int k = kind(pick); told[k] = value(k); return (uint32_t)k << 26 | told[k];
    }
    void hear(uint32_t w) {      // USB thread. A wish comes many times, only a new one counts
        const int k = w >> 26; const uint32_t v = w & 0xFFFFF; if (k >= 32) { air.hear(w); return; } if (k < L_ISO || k > L_KELVIN || heard[k] == w) return; heard[k] = w; told[k] = 1u << 31;      // the answer goes out with the next call
        if (k == L_KELVIN) { say("turned on the camera: warmth %u K", v); linkWarm = (int)v; return; }
        const int c = k - L_ISO + ISO; if (camNow[c] < 0) return; std::vector<int64_t> all; { std::lock_guard<std::mutex> l(listMu); all = allowed[c]; } if (c == FSTOP && !(newer && all.size() > 1)) all.assign(std::begin(FSTOPS), std::end(FSTOPS));
        int64_t best = -1; double far = 1e9; for (int64_t o : all) { const uint32_t n = numberOf(k, o); if (!n) continue; const double d = n == v ? 0 : n == L_AUTO || v == L_AUTO ? 1e6 : fabs(log((double)n / v)); if (d < far) { far = d; best = o; } }
        say("turned on the camera: %s %u -> %lld", k == L_ISO ? "ISO" : k == L_SHUTTER ? "shutter 1/" : "f-stop", v, best); if (best >= 0 && far < 1) camWant[c] = best == camNow[c] ? -1 : best;
    }
};
