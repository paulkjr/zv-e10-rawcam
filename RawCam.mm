// RawCam: live RAW picture from the ZV-E10 (ZVE10-Plugin loaded) over USB, into OBS through Syphon.
//
//   RawCam                      live from the camera
//   RawCam --play clip.RAW      play a recorded clip in a loop (no camera needed)
//   options: --still out.png N  save the finished picture number N as PNG, then quit
//            --no-usb-start     open the window only
//
// Talks to the camera with the plugin's USB commands (0x9F01..0x9F09, protocol from nolan2628/ZVE10-Plugin,
// GPL-3.0) for the picture, and with Sony's normal remote commands (0x9205, 0x9207, 0x9209) for ISO, shutter, f-stop
// and focus. Nothing is installed or stored on the camera or its card.
// Every way out (Quit, Ctrl+C, kill, cable error) stops the camera first.
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>
#include <objc/runtime.h>
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <QuartzCore/CAMetalLayer.h>
#import <ImageIO/ImageIO.h>
#include <libusb.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <cmath>
#include <memory>
#include <cstdio>

// The part of Syphon we use. The framework itself is the copy inside OBS.app.
@interface SyphonMetalServer : NSObject
- (id)initWithName:(NSString *)name device:(id<MTLDevice>)device options:(NSDictionary *)options;
- (void)publishFrameTexture:(id<MTLTexture>)tex onCommandBuffer:(id<MTLCommandBuffer>)cb imageRegion:(NSRect)region flipped:(BOOL)flipped;
- (void)stop;
@property (readonly) BOOL hasClients;
@end

static const int W = 2016, H = 1134, FRAME = W * H;
static double now() { return CFAbsoluteTimeGetCurrent(); }
static void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); fflush(stdout); }

struct Params {   // same layout as in shaders.metal
    float wb[4], m0[4], m1[4], m2[4], n0[4], n1[4], n2[4];
    float gain, look, nr, sat, shadows, sharp;
    float contrast, highs, hue, glow, normal, blacks;
    uint32_t w, h, hist, frame, view, pad1, pad2, pad3;
    float user[32];                                  // the sliders of the Developer page, in the order of the SLIDER lines in shaders.metal
};
static_assert(sizeof(Params) == 320, "must match the shader");

// ---------------------------------------------------------------- camera settings, shared by the window and the USB thread
enum { ISO, SHUTTER, FSTOP, FOCUS, PP, BATTERY, FOCUSPOS, NPROP };
static const uint16_t PROP[NPROP] = {0xD21E, 0xD20D, 0x5007, 0x500A, 0xD23F, 0xD218, 0xD24C};      // where to read it
static const uint16_t DIRECT[NPROP] = {0xD226, 0xD229, 0, 0x500A, 0, 0, 0};                               // where to write it, 0 = only step by step
static std::atomic<int64_t> camNow[NPROP], camWant[NPROP];      // -1 = unknown / nothing to do
static std::atomic<int> focusMove{0};                           // manual focus: steps to do, + far, - near
static std::atomic<bool> wantRealign{false}, wantDump{false}; static std::string homeDir;
static std::mutex listMu; static std::vector<int64_t> allowed[NPROP];      // the values the camera offers right now
static double rankOf(int k, int64_t v) {                        // bigger = one "+1" step further
    return (double)v;
}

// ---------------------------------------------------------------- newest frame, USB thread -> picture thread
struct Mail {
    std::mutex mu;
    std::vector<uint8_t> box = std::vector<uint8_t>(FRAME);
    bool full = false;
    uint64_t in = 0, replaced = 0; double at = 0, takenAt = 0;
    dispatch_semaphore_t bell = dispatch_semaphore_create(0);
    void put(const uint8_t *p) {
        { std::lock_guard<std::mutex> l(mu); memcpy(box.data(), p, FRAME); in++; at = CACurrentMediaTime(); if (full) replaced++; full = true; }
        dispatch_semaphore_signal(bell);
    }
    bool take(void *dst) {
        std::lock_guard<std::mutex> l(mu);
        if (!full) return false;
        memcpy(dst, box.data(), FRAME); takenAt = at; full = false; return true;
    }
};
static Mail mail;
static std::atomic<bool> quitting{false};
static std::mutex statusMu; static std::string status = "starting";
static std::atomic<uint32_t> camDrops{0}, lostSeq{0}, camSeq{0}, queued{0}; static std::atomic<int> oldBy{0};
static void setStatus(const std::string &s) {
    std::lock_guard<std::mutex> l(statusMu);
    if (s != status) say("[%s]", s.c_str());
    status = s;
}

// ---------------------------------------------------------------- camera over USB
struct Camera {
    libusb_context *ctx = nullptr; libusb_device_handle *h = nullptr;
    int intf = 0; uint8_t in = 0, out = 0; uint32_t tid = 0;
    bool streaming = false, recording = false;
    std::vector<uint8_t> buf = std::vector<uint8_t>(16 << 20);
    std::string err;

    static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
    static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
    bool fail(const std::string &e) { err = e; return false; }

    static void freeFromMacOS() {   // macOS photo helpers hold every PTP camera; they restart by themselves
        for (const char *n : {"ptpcamerad", "mscamerad-xpc", "PTPCamera"}) {
            NSTask *t = [NSTask new]; t.launchPath = @"/usr/bin/pkill"; t.arguments = @[@"-9", @"-x", @(n)];
            [t launch]; [t waitUntilExit];
        }
    }
    bool send(uint16_t op, std::initializer_list<uint32_t> p) {
        uint8_t c[32]; uint32_t n = 12 + 4 * (uint32_t)p.size(); uint16_t one = 1; tid++;
        memcpy(c, &n, 4); memcpy(c + 4, &one, 2); memcpy(c + 6, &op, 2); memcpy(c + 8, &tid, 4);
        int i = 0; for (uint32_t v : p) memcpy(c + 12 + 4 * i++, &v, 4);
        int done = 0, rc = libusb_bulk_transfer(h, out, c, n, &done, 3000);
        return rc == 0 && done == (int)n ? true : fail(std::string("USB write: ") + libusb_error_name(rc));
    }
    // one PTP container into buf; returns its length, 0 on error
    uint32_t container(unsigned timeout = 3000) {
        size_t got = 0; uint32_t total = 0; int zero = 0;
        while (got < 12 || got < total) {
            int n = 0, rc = libusb_bulk_transfer(h, in, buf.data() + got, 1 << 20, &n, timeout);
            if (rc != 0) { fail(std::string("USB read: ") + libusb_error_name(rc)); return 0; }
            if (n == 0) { if (++zero > 4) { fail("USB read: empty"); return 0; } continue; }
            zero = 0; got += n;
            if (!total && got >= 12) {
                total = u32(buf.data());
                if (total < 12 || total + (2 << 20) > buf.size()) { fail("USB read: bad size"); return 0; }
            }
        }
        return total;
    }
    // command with the small state answer
    bool ask(uint16_t op, std::initializer_list<uint32_t> p, uint32_t *flags = nullptr) {
        if (!send(op, p)) return false;
        uint32_t n = container(); if (!n) return false;
        if (u16(buf.data() + 4) != 2 || n < 36) return fail("camera refused the command (is the plugin loaded? SD card in?)");
        uint32_t dma = u32(buf.data() + 16), fl = u32(buf.data() + 32);
        if (!container()) return false;
        if (flags) *flags = fl;
        return u16(buf.data() + 6) == 0x2001 && dma ? true : fail("camera said no");
    }
    bool open() {
        if (!ctx) libusb_init(&ctx);
        h = libusb_open_device_with_vid_pid(ctx, 0x054C, 0x0D97);
        if (!h) return fail("waiting for the camera (USB mode: PC Remote)");
        int sp = libusb_get_device_speed(libusb_get_device(h));
        say("USB link: %s", sp >= LIBUSB_SPEED_SUPER ? "5 Gbps or more" : "480 Mbps (USB 2, too slow for 30 fps)");
        libusb_config_descriptor *cfg = nullptr;
        if (libusb_get_active_config_descriptor(libusb_get_device(h), &cfg) != 0) return fail("no USB configuration");
        for (int i = 0; i < cfg->bNumInterfaces; i++) {
            const auto &a = cfg->interface[i].altsetting[0];
            if (a.bInterfaceClass != 6) continue;
            intf = a.bInterfaceNumber; in = out = 0;
            for (int e = 0; e < a.bNumEndpoints; e++) {
                const auto &ep = a.endpoint[e];
                if ((ep.bmAttributes & 3) != LIBUSB_TRANSFER_TYPE_BULK) continue;
                if (ep.bEndpointAddress & 0x80) in = ep.bEndpointAddress; else out = ep.bEndpointAddress;
            }
        }
        libusb_free_config_descriptor(cfg);
        if (!in || !out) return fail("no USB data channel");
        int rc = -1;
        for (int i = 0; i < 12 && rc != 0; i++) { freeFromMacOS(); rc = libusb_claim_interface(h, intf); if (rc) usleep(150000); }
        if (rc) return fail(std::string("macOS is holding the camera: ") + libusb_error_name(rc));
        libusb_clear_halt(h, in); libusb_clear_halt(h, out);      // frees the line if an earlier command got stuck
        for (int i = 0, n = 0; i < 16 && libusb_bulk_transfer(h, in, buf.data(), 65536, &n, 150) == 0; i++) {}
        if (!send(0x1001, {}) || !container() || !container()) return false;
        uint32_t fl = 0;
        if (!ask(0x9F01, {}, &fl)) return false;
        // Bit 5 (Movie HD 30p) can stay off even when RAW runs fine (seen on a ZV-E10 with firmware 2.03), so it is not a stop sign.
        cmd(0x1002, {1}); remote = cmd(0x9201, {1, 0, 0}) == 0x2001 && cmd(0x9201, {2, 0, 0}) == 0x2001 && cmd(0x9202, {0xC8}) == 0x2001 && cmd(0x9201, {3, 0, 0}) == 0x2001;
        say(remote ? "camera settings: connected" : "camera settings: not available"); err.clear();
        streaming = true;
        if (!ask(0x9F03, {3, 0})) return false;          // sensor RAW, we are the reader
        if (!ask(0x9F09, {2, 0})) return false;          // HD 30p, compressed RAW
        return align();                                  // go: USB only, the SD card is not used
    }

    // ---- Sony remote commands
    uint16_t cmd(uint16_t op, std::initializer_list<uint32_t> p, const void *data = nullptr, uint32_t len = 0, std::vector<uint8_t> *reply = nullptr) {
        if (!send(op, p)) return 0;
        if (data) {
            uint8_t c[64]; uint32_t n = 12 + len; uint16_t two = 2; if (n > sizeof c) return 0;
            memcpy(c, &n, 4); memcpy(c + 4, &two, 2); memcpy(c + 6, &op, 2); memcpy(c + 8, &tid, 4); memcpy(c + 12, data, len);
            int done = 0, rc = libusb_bulk_transfer(h, out, c, n, &done, 3000);
            if (rc || done != (int)n) { fail(std::string("USB write: ") + libusb_error_name(rc)); return 0; }
        }
        uint32_t n = container(); if (!n) return 0;
        if (u16(buf.data() + 4) == 2) { if (reply) reply->assign(buf.data() + 12, buf.data() + n); if (!container()) return 0; }
        return u16(buf.data() + 6);
    }
    bool remote = false; std::vector<uint8_t> rep;
    bool readSettings() {
        if (cmd(0x9209, {}, nullptr, 0, &rep) != 0x2001) return false;
        if (wantDump.exchange(false)) if (FILE *f = fopen((homeDir + "/camera_settings.bin").c_str(), "wb")) { fwrite(rep.data(), 1, rep.size(), f); fclose(f); }
        size_t pos = 8; bool ok = true; static const int SZ[9] = {0, 1, 1, 2, 2, 4, 4, 8, 8};
        auto val = [&](uint16_t t) -> int64_t {
            if (t == 0xFFFF) { if (pos >= rep.size()) { ok = false; return 0; } pos += 1 + 2 * (size_t)rep[pos]; return 0; }
            int z = SZ[(t & 0xF) > 8 ? 0 : t & 0xF]; if (!z) { ok = false; return 0; }
            uint64_t v = 0;
            if (t & 0x4000) { if (pos + 4 > rep.size()) { ok = false; return 0; } pos += 4 + (size_t)u32(&rep[pos]) * z; return 0; }
            if (pos + z > rep.size()) { ok = false; return 0; }
            memcpy(&v, &rep[pos], z); pos += z;
            if ((t & 1) && z < 8 && (v >> (8 * z - 1))) v |= ~0ull << (8 * z);
            return (int64_t)v;
        };
        while (ok && pos + 6 <= rep.size()) {
            uint16_t code = u16(&rep[pos]), t = u16(&rep[pos + 2]); pos += 6;
            val(t); int64_t cur = val(t); if (!ok || pos >= rep.size()) break;
            uint8_t form = rep[pos++]; std::vector<int64_t> opts;
            if (form == 1) { val(t); val(t); val(t); }
            else if (form == 2) { if (pos + 2 > rep.size()) break; int n = u16(&rep[pos]); pos += 2; while (n-- && ok) opts.push_back(val(t)); }
            for (int k = 0; k < NPROP; k++) if (PROP[k] == code) camNow[k] = cur;
            if (opts.size()) for (int k = 0; k < NPROP; k++) if (DIRECT[k] == code) { std::lock_guard<std::mutex> l(listMu); allowed[k] = opts; }
        }
        return true;
    }
    struct Step { bool busy; int64_t from; int dir, fails; double t; } st[NPROP] = {};
    double lastRead = 0;
    // called between two pictures: one small thing at a time, so no picture is lost
    bool settings() {
        if (!remote) return true;
        bool todo = focusMove != 0; for (int k = 0; k < NPROP; k++) todo |= camWant[k] >= 0;
        double t = now();
        if (t - lastRead > (todo ? 0.05 : 1.0)) { lastRead = t; if (!readSettings()) return err.empty(); }
        if (int m = focusMove) { int one = m > 0 ? std::min(m, 7) : std::max(m, -7); int16_t v = one; focusMove -= one; if (!cmd(0x9207, {0xD2D1}, &v, 2)) return false; }
        for (int k = 0; k < NPROP; k++) {
            int64_t want = camWant[k], cur = camNow[k]; Step &s = st[k];
            if (want < 0) { s = {}; continue; }
            if (cur == want) { camWant[k] = -1; continue; }
            if (DIRECT[k]) {                             // these take the value directly
                if (s.busy && t - s.t < 1.5) continue;
                if (s.fails++ >= 2) { say("camera does not take this value"); camWant[k] = -1; continue; }
                uint32_t v = (uint32_t)want; s.busy = true; s.t = t; if (!cmd(0x9205, {DIRECT[k]}, &v, k == FOCUS ? 2 : 4)) return false;
                continue;
            }
            if (s.busy) {                                // the f-stop only knows "one up" and "one down"
                if (cur == s.from) { if (t - s.t < 1.2) continue; if (++s.fails >= 3) { say("camera does not take this value"); camWant[k] = -1; continue; } }
                else s.fails = 0;
            }
            int dir = rankOf(k, want) > rankOf(k, cur) ? 1 : -1;
            if (s.dir && dir != s.dir) { camWant[k] = -1; continue; }      // stepped past it: the camera has no such value
            int8_t v = dir; s.busy = true; s.from = cur; s.dir = dir; s.t = t;
            if (!cmd(0x9207, {PROP[k]}, &v, 1)) return false;
        }
        return true;
    }

    // The camera writes frames into a loop of 45 places. Bug in the plugin (v1.1.4): at a start it still sees the
    // place where the last run stopped and counts the way to place 0 as finished frames. From then on it hands out
    // places that are not written yet, so the picture is 0 to 44 frames (1.5 s) old. The count also slips when the
    // Mac hangs for more than a second. Way out: stop exactly when the loop is back at place 0, then start again.
    // Second trap: pictures asked for right after a start are leftovers of the old run and can jam the count, so
    // nothing is pulled until the camera has cleared its numbers.
    struct Loop { bool ok, cleared; uint32_t written, drops; int slot, slots, old; };
    Loop look() {
        Loop l = {}; l.slot = -1; l.old = -1;
        if (!send(0x9F06, {})) return l;
        uint32_t n = container(); if (n < 12 + 256 || u16(buf.data() + 4) != 2) return l;
        const uint8_t *q = buf.data() + 12;
        uint32_t base = u32(q + 32), stride = u32(q + 40), last = u32(q + 148);
        l.slots = u32(q + 44); l.written = u32(q + 48); l.drops = u32(q + 56); l.cleared = last == 0;
        if (!container()) return l;
        l.ok = stride && l.slots > 1;
        if (l.ok && last >= base) {
            l.slot = (last - base) / stride;
            if (l.written) l.old = (l.slot + l.slots - (l.written - 1) % l.slots) % l.slots;
        }
        return l;
    }
    int framesOld() { Loop a = look(), b = look(); return a.old == b.old ? b.old : look().old; }
    bool align() {
        for (int tries = 1; ; tries++) {
            recording = true; waiting = 0; Loop l;
            if (!ask(0x9F09, {1, 0})) return false;
            double t = now();
            do { l = look(); usleep(1000); } while (l.ok && !l.cleared && now() - t < 0.4);
            do { l = look(); usleep(1000); } while (l.ok && (l.slot < 1 || !l.written) && now() - t < 0.8);
            if (!l.ok) return fail("camera does not answer");
            int b = l.written ? framesOld() : -1;
            say("start %d: picture is %d frames old", tries, b);
            oldBy = b < 0 ? 0 : b;
            if (b == 0 || quitting || (tries >= 5 && b == 1) || tries >= 9) { dropsSeen = camDrops = l.drops; lostSeq = 0; return true; }
            for (t = now(); now() - t < 2.5 && !quitting; usleep(1000)) { l = look(); if (!l.ok || l.slot == l.slots - 2) break; }
            usleep(16000);                               // middle of the frame: the stop then lands on place 0
            if (!ask(0x9F09, {0, 0})) return false;
            recording = false; usleep(60000);
        }
    }
    uint32_t waiting = 0, dropsSeen = 0;
    // pulls up to n frames, hands over only the newest one
    bool pull(uint32_t &lastSeq, bool &gotFrame) {
        gotFrame = false;
        if (!send(0x9F07, {waiting > 1 ? 4u : 2u, 35})) return false;   // behind? take more at once, only the newest is shown
        uint32_t n = container(); if (!n) return false;
        if (u16(buf.data() + 4) != 2) return fail("camera stopped sending");
        const uint8_t *newest = nullptr; size_t pos = 12;
        while (pos + 52 <= n) {
            const uint8_t *q = buf.data() + pos;
            if (u32(q) != 0x4655565A) return fail("lost sync");
            uint32_t w = u32(q + 12), hh = u32(q + 16), enc = u32(q + 20), seq = u32(q + 24), fb = u32(q + 40), ab = u32(q + 44), lay = u32(q + 48);
            pos += 52;
            if (pos + (size_t)fb + ab > n) return fail("broken packet");
            const uint8_t *f = buf.data() + pos + ((lay & 1) ? 0 : ab);
            pos += (size_t)fb + ab;
            camDrops = u32(q + 28);
            if (!fb) continue;
            if (w != W || hh != H || enc != 2 || fb < FRAME) return fail("camera is in another RAW format, set HD 30P and cRAW");
            if (lastSeq && seq > lastSeq + 1) lostSeq += seq - lastSeq - 1;
            lastSeq = seq; newest = f; camSeq = seq;
            uint32_t written = u32(q + 32); waiting = written > seq + 1 ? written - seq - 1 : 0; queued = waiting;
        }
        if (newest) { mail.put(newest); gotFrame = true; }
        return container() != 0;      // the closing answer
    }
    void close() {
        if (!h) return;
        if (recording) { recording = false; ask(0x9F09, {0, 0}); }
        if (streaming) { streaming = false; ask(0x9F04, {1}); }
        libusb_release_interface(h, intf); libusb_close(h); h = nullptr;
        say("camera released");
    }
};

static void cameraThread() {
    for (int k = 0; k < NPROP; k++) { camNow[k] = -1; camWant[k] = -1; }
    pthread_setname_np("camera"); pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    Camera c;
    while (!quitting) {
        if (c.open()) {
            setStatus("live");
            uint32_t seq = 0; double last = now(); bool got = false;
            while (!quitting && c.pull(seq, got)) {
                if (got) last = now();
                if (!c.settings()) break;
                if (wantRealign.exchange(false)) c.dropsSeen = camDrops + 1;
                if (camDrops != c.dropsSeen) {           // the Mac hung for a moment: the count slipped, line up again
                    say("camera had to drop %u frames, lining up again", camDrops - c.dropsSeen);
                    if (!c.ask(0x9F09, {0, 0})) break;
                    c.recording = false; usleep(60000); seq = 0;
                    if (!c.align()) break;
                }
                else if (now() - last > 4) { c.fail("camera sends no picture"); break; }
            }
        }
        if (!quitting) setStatus(c.err);
        c.close(); for (int k = 0; k < NPROP; k++) { camNow[k] = -1; camWant[k] = -1; }
        for (int i = 0; i < 20 && !quitting; i++) usleep(100000);
    }
    if (c.ctx) libusb_exit(c.ctx);
}

static void playThread(std::string path) {
    FILE *f = fopen(path.c_str(), "rb"); uint8_t hd[4096];
    if (!f || fread(hd, 1, 4096, f) != 4096 || memcmp(hd, "ZCR1", 4)) { say("cannot play %s", path.c_str()); exit(1); }
    uint32_t w, h, enc, fb, n; memcpy(&w, hd + 8, 4); memcpy(&h, hd + 12, 4); memcpy(&enc, hd + 20, 4); memcpy(&fb, hd + 32, 4); memcpy(&n, hd + 36, 4);
    if (w != W || h != H || enc != 2 || !n) { say("clip format not supported"); exit(1); }
    setStatus("playing a clip"); std::vector<uint8_t> b(fb);
    double t = now();
    for (uint32_t i = 0; !quitting; i = (i + 1) % n) {
        fseeko(f, 4096 + (off_t)i * fb, SEEK_SET);
        if (fread(b.data(), 1, fb, f) != fb) continue;
        mail.put(b.data()); t += 1001.0 / 30000; double s = t - now(); if (s > 0) usleep(s * 1e6);
    }
    fclose(f);
}

// ---------------------------------------------------------------- colour maths (same as develop.py)
typedef std::array<double, 9> M3;
static M3 mul(const M3 &a, const M3 &b) { M3 r; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r[i*3+j] = a[i*3]*b[j] + a[i*3+1]*b[3+j] + a[i*3+2]*b[6+j]; return r; }
static M3 inv(const M3 &m) {
    double d = m[0]*(m[4]*m[8]-m[5]*m[7]) - m[1]*(m[3]*m[8]-m[5]*m[6]) + m[2]*(m[3]*m[7]-m[4]*m[6]);
    return {(m[4]*m[8]-m[5]*m[7])/d, (m[2]*m[7]-m[1]*m[8])/d, (m[1]*m[5]-m[2]*m[4])/d,
            (m[5]*m[6]-m[3]*m[8])/d, (m[0]*m[8]-m[2]*m[6])/d, (m[2]*m[3]-m[0]*m[5])/d,
            (m[3]*m[7]-m[4]*m[6])/d, (m[1]*m[6]-m[0]*m[7])/d, (m[0]*m[4]-m[1]*m[3])/d};
}
static const M3 XYZ2CAM = {.6355,-.2067,-.0490, -.3653,1.1542,.2400, -.0406,.1258,.5506};   // ZV-E10, LibRaw / Adobe
static M3 sgamut3cine() {
    double x[3] = {.766,.225,.089}, y[3] = {.275,.800,-.087}, wx = .3127, wy = .3290; M3 m;
    for (int i = 0; i < 3; i++) { m[i] = x[i]/y[i]; m[3+i] = 1; m[6+i] = (1-x[i]-y[i])/y[i]; }
    M3 k = inv(m); double wv[3] = {wx/wy, 1, (1-wx-wy)/wy};
    for (int i = 0; i < 3; i++) { double s = k[i*3]*wv[0] + k[i*3+1]*wv[1] + k[i*3+2]*wv[2]; for (int r = 0; r < 3; r++) m[r*3+i] *= s; }
    return m;
}
static void colour(Params &P, double T, double tint, double stops) {
    T = fmin(fmax(T, 2000), 12000); double x, y;
    if (T < 4000) {
        x = -0.2661239e9/(T*T*T) - 0.2343589e6/(T*T) + 0.8776956e3/T + 0.179910;
        y = T < 2222 ? -1.1063814*x*x*x - 1.34811020*x*x + 2.18555832*x - 0.20219683 : -0.9549476*x*x*x - 1.37418593*x*x + 2.09137015*x - 0.16748867;
    } else {
        x = T <= 7000 ? -4.6070e9/(T*T*T) + 2.9678e6/(T*T) + 0.09911e3/T + 0.244063 : -2.0064e9/(T*T*T) + 1.9018e6/(T*T) + 0.24748e3/T + 0.237040;
        y = -3*x*x + 2.870*x - 0.275;
    }
    double wv[3] = {x/y, 1, (1-x-y)/y}, n[3];
    for (int i = 0; i < 3; i++) n[i] = XYZ2CAM[i*3]*wv[0] + XYZ2CAM[i*3+1]*wv[1] + XYZ2CAM[i*3+2]*wv[2];
    P.wb[0] = n[1]/n[0]; P.wb[1] = pow(2, -tint); P.wb[2] = n[1]/n[2]; P.wb[3] = fmin(P.wb[0], fmin(P.wb[1], P.wb[2]));
    M3 m = mul(XYZ2CAM, sgamut3cine());
    for (int i = 0; i < 3; i++) { double s = m[i*3] + m[i*3+1] + m[i*3+2]; for (int j = 0; j < 3; j++) m[i*3+j] /= s; }
    m = inv(m);
    for (int j = 0; j < 3; j++) { P.m0[j] = m[j]; P.m1[j] = m[3+j]; P.m2[j] = m[6+j]; }
    P.gain = 12.47 * pow(2, stops);
    static const M3 XYZ2709 = {3.2404542,-1.5371385,-.4985314, -.9692660,1.8760108,.0415560, .0556434,-.2040259,1.0572252};
    M3 n7 = mul(XYZ2709, sgamut3cine());
    for (int j = 0; j < 3; j++) { P.n0[j] = n7[j]; P.n1[j] = n7[3+j]; P.n2[j] = n7[6+j]; }
}

// ---------------------------------------------------------------- app
#include "okie_ui.h"
#import "okie_curve.h"
#include "okie_code.h"
enum { G_LIGHT, G_COLOUR, G_CLEAN, G_GLOW, G_LUT };
// lo..hi and the normal value are what the picture code uses. Shown value = (value - off) * scale. none = "Off" at the low end.
struct Knob { NSString *key, *title; double lo, hi, def; int group; double step, off, scale; NSString *fmt; bool none; };
static const Knob KNOBS[] = {
    {@"stops",    @"Brightness", -3, 4, 0,          G_LIGHT,  .05, 0, 20,    @"%+.0f"},      // 20 = one stop
    {@"contrast", @"Contrast",   .5, 1.8, 1,        G_LIGHT,  .01, 1, 100,   @"%+.0f"},
    {@"highs",    @"Highlights", -.3, .3, 0,        G_LIGHT,  .005, 0, 200,  @"%+.0f"},
    {@"shadows",  @"Shadows",    -.15, .15, 0,      G_LIGHT,  .0025, 0, 400, @"%+.0f"},
    {@"blacks",   @"Blacks",     -.1, .1, 0,        G_LIGHT,  .0025, 0, 400, @"%+.0f"},
    {@"kelvin",   @"Warmth",     2500, 9000, 5200,  G_COLOUR, 100, 0, 1,     @"%.0f"},
    {@"sat",      @"Color",      0, 2, 1,           G_COLOUR, .02, 1, 100,   @"%+.0f"},
    {@"tint",     @"Green / pink", -.5, .5, 0,      G_COLOUR, .01, 0, 100,   @"%+.0f"},
    {@"hue",      @"Shift colors", -30, 30, 0,      G_COLOUR, 1, 0, 1,       @"%+.0f"},
    {@"noise",    @"Noise filter", 0, .95, .8,      G_CLEAN,  .01, 0, 100,   @"%.0f", true},
    {@"sharp",    @"Sharpness",  0, 2, .12,         G_CLEAN,  .02, 0, 100,   @"%.0f", true},
    {@"glow",     @"Neon glow",  0, 2, 0,           G_GLOW,   .02, 0, 100,   @"%.0f", true},
    {@"glowSize", @"Glow size",  4, 90, 36,         G_GLOW,   1, 0, 1,       @"%.0f"},
    {@"look",     @"Strength",   0, 1, 1,           G_LUT,    .01, 0, 100,   @"%.0f"},
};
struct Adj { NSString *key, *title, *tip; double lo, hi, def, step; };      // one SLIDER line of shaders.metal
static const CGFloat PANELMIN = 380, FEEDMIN = 340, PANEL = 440;      // his wide thermostat: glass column 451 next to the picture
static const int64_t FSTOPS[] = {140, 160, 180, 200, 220, 250, 280, 320, 350, 400, 450, 500, 560, 630, 710, 800, 900, 1000, 1100, 1300, 1400, 1600};

@interface Screen : NSView @property (weak) CALayer *pic; @property int turn; @property (nonatomic) bool grid; @end        // the viewfinder: keeps the picture's shape
@implementation Screen { CAShapeLayer *lines; }
- (void)setGrid:(bool)g { _grid = g; self.needsLayout = YES; }
- (void)layout {
    [super layout]; if (!self.pic) return;
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height; bool side = self.turn % 180 != 0; CGFloat k = side ? fmin(w / H, h / W) : fmin(w / W, h / H);
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    self.pic.affineTransform = CGAffineTransformIdentity; self.pic.bounds = CGRectMake(0, 0, W * k, H * k); self.pic.position = CGPointMake(w / 2, h / 2);
    self.pic.affineTransform = CGAffineTransformMakeRotation(-self.turn * M_PI / 180);
    if (!lines) { lines = [CAShapeLayer layer]; lines.strokeColor = white(.32).CGColor; lines.lineWidth = .75; lines.fillColor = nil; [self.layer addSublayer:lines]; }
    CGFloat pw = (side ? H : W) * k, ph = (side ? W : H) * k, x0 = (w - pw) / 2, y0 = (h - ph) / 2; CGMutablePathRef p = CGPathCreateMutable();
    for (int i = 1; i < 3; i++) { CGPathMoveToPoint(p, NULL, x0 + pw * i / 3, y0); CGPathAddLineToPoint(p, NULL, x0 + pw * i / 3, y0 + ph); CGPathMoveToPoint(p, NULL, x0, y0 + ph * i / 3); CGPathAddLineToPoint(p, NULL, x0 + pw, y0 + ph * i / 3); }
    lines.path = p; CGPathRelease(p); lines.hidden = !self.grid; [CATransaction commit];
}
@end
@interface App : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property NSString *home, *still; @property int stillAt;
@end

static NSString *const BIN = @"removed";      // what he took out of the list. The files stay on the disk
static NSString *const FAVS = @"Favorites";      // the first LUT folder
@implementation App {
    id<MTLDevice> dev; id<MTLCommandQueue> q;
    std::mutex pmu;                                              // guards everything the picture thread borrows from the window
    NSDictionary<NSString *, id<MTLComputePipelineState>> *pipes; id<MTLTexture> lut; Params P; MPSImageGaussianBlur *blur; NSString *photo; NSDate *shaderDate; std::vector<Adj> adj; CodeBox *codeBox; NSString *codeNow, *codeBefore; std::atomic<int> slowLeft, slowCount;
    id<MTLBuffer> raw[3]; dispatch_semaphore_t slots;
    id<MTLTexture> mosaic, hist[2], log3, soft, graded, glowA, glowB, final_, check;
    MPSImageBilinearScale *scaler; CAMetalLayer *layer; SyphonMetalServer *syphon;
    NSWindow *win; Board *root, *panel; Screen *screen; Shade *shade; NSTextField *head, *headSub; CAGradientLayer *glassy; Wheel *wheel; Reel *reel; NSView *rule; Strip *strip, *folderStrip; Tabs *tabs; Segments *shape; NSScrollView *list; Slide *strength; NSMutableArray<Slide *> *slides; Grip *grip;
    NSTextField *pageName, *pageState, *eyebrow, *state, *number, *numbers; NSMutableDictionary<NSString *, Tap *> *modes; NSColor *accent; CGFloat numWide, numMax, eyeY; double gripFrom; bool turning, liveBad; NSString *liveText;
    Tap *eyeBtn, *gridBtn, *turnBtn, *photoBtn, *panelBtn, *minus, *plus;
    int page, group; NSString *param, *devInfo; std::vector<int64_t> shownOptions; double touched, focusAt; NSTimer *camTimer, *saveTimer; double rollK;
    NSMutableDictionary *set; NSArray<NSString *> *lutFiles, *groupNames; NSMutableDictionary<NSString *, NSMutableArray *> *groups; NSInteger folderAt; NSArray<NSString *> *allNames; NSMutableDictionary<NSString *, NSString *> *called, *homeOf; NSMutableSet<NSString *> *hiddenOnes, *pickedLuts; NSMutableArray<NSString *> *binLuts, *binFolders; NSMutableDictionary<NSString *, NSArray *> *binned; int editing; NSString *editId, *backTo, *hintText; NSArray *planBefore; NSTextField *editHint, *nameField; Board *nameBox; void (^named)(NSString *);
    std::thread usb, pic; std::atomic<uint64_t> shown; std::atomic<bool> visible; std::atomic<double> gpuMs, lagMs; uint32_t lastSeqShown;
    std::atomic<int> recLeft; FILE *recFile; uint32_t recCount; NSString *recPath;
    uint64_t lastShown; double lastT; id activity; double worstMs;
    // the Light page
    id<MTLComputePipelineState> curvePipe, peekPipe; id<MTLBuffer> curveBuf, peekBuf; id<MTLTexture> curved; std::atomic<bool> peekOn, peekBusy; std::vector<uint8_t> peekPix; Graph peekGraph;
    Curves curves; Board *light; CurveCard *card; NSMutableArray<Turn *> *turns; NSMutableArray<Shot *> *ready; Shot *autoBtn, *resetBtn; NSDictionary *before; double shotsAt; int peekTurn; NSDictionary *places; NSArray *sizes; NSRect pullFrom; int pullX, pullY; double pullPanel, pullSpare;
}

// ---- picture side
- (id<MTLTexture>)tex:(MTLPixelFormat)f w:(int)w h:(int)h {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; d.storageMode = MTLStorageModePrivate;
    return [dev newTextureWithDescriptor:d];
}
- (id<MTLTexture>)readLUT:(NSString *)path size:(int *)size {
    NSData *d = [NSData dataWithContentsOfFile:path.stringByExpandingTildeInPath]; if (!d.length) return nil;
    std::string s((const char *)d.bytes, d.length); int n = 0; std::vector<__fp16> v; const char *c = s.c_str();
    while (*c) {
        while (*c == ' ' || *c == '\t' || *c == '\r' || *c == '\n') c++;
        if (!strncmp(c, "LUT_3D_SIZE", 11)) { n = atoi(c + 11); if (n > 129) return nil; v.reserve((size_t)std::max(n, 0) * n * n * 4); }
        else if (n && ((*c >= '0' && *c <= '9') || *c == '-' || *c == '+' || *c == '.')) {
            char *e; float a[3]; int k = 0; for (; k < 3; k++) { a[k] = strtof(c, &e); if (e == c) break; c = e; }
            if (k == 3) { for (float x : a) v.push_back(x); v.push_back(1); }
        }
        while (*c && *c != '\n' && *c != '\r') c++;
    }
    if (n < 2 || v.size() != (size_t)n * n * n * 4) return nil;
    MTLTextureDescriptor *t = [MTLTextureDescriptor new]; t.textureType = MTLTextureType3D; t.pixelFormat = MTLPixelFormatRGBA16Float; t.width = t.height = t.depth = n;
    t.storageMode = MTLStorageModeShared; t.usage = MTLTextureUsageShaderRead; id<MTLTexture> x = [dev newTextureWithDescriptor:t];
    [x replaceRegion:MTLRegionMake3D(0, 0, 0, n, n, n) mipmapLevel:0 slice:0 withBytes:v.data() bytesPerRow:n * 8 bytesPerImage:n * n * 8];
    *size = n; return x;
}
- (NSString *)codePath { return [self.home stringByAppendingPathComponent:@"shaders.metal"]; }
- (NSDate *)codeDate { return [NSFileManager.defaultManager attributesOfItemAtPath:[self codePath] error:nil].fileModificationDate; }
// the SLIDER lines. nil = fine, else "line: what is wrong"
- (NSString *)readSliders:(NSString *)src into:(std::vector<Adj> &)out {
    static NSRegularExpression *rx = [NSRegularExpression regularExpressionWithPattern:@"^[ \\t]*SLIDER\\s*\\(\\s*([A-Za-z_]\\w*)\\s*,\\s*\"([^\"]*)\"\\s*,\\s*(-?[0-9.]+)\\s*,\\s*(-?[0-9.]+)\\s*,\\s*(-?[0-9.]+)\\s*,\\s*([0-9.]+)\\s*\\)\\s*;?\\s*(?://\\s*(.*))?$" options:0 error:nil];
    int n = 0; for (NSString *l in [src componentsSeparatedByString:@"\n"]) {
        n++; if (![[l stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] hasPrefix:@"SLIDER"]) continue; if ([[l stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] isEqual:@"SLIDERS"] || [l rangeOfString:@"^\\s*SLIDERS\\b" options:NSRegularExpressionSearch].length) continue;
        NSTextCheckingResult *m = [rx firstMatchInString:l options:0 range:NSMakeRange(0, l.length)]; if (!m) return [NSString stringWithFormat:@"%d: A slider line looks like this:  SLIDER(name, \"Name on the page\", 0, 1, 0.5, 0.01)", n];
        auto g = [&](int k) { NSRange q = [m rangeAtIndex:k]; return q.length && q.location != NSNotFound ? [l substringWithRange:q] : @""; }; Adj a = {g(1), g(2), g(7), g(3).doubleValue, g(4).doubleValue, g(5).doubleValue, g(6).doubleValue};
        if (a.hi <= a.lo) return [NSString stringWithFormat:@"%d: The highest value must be bigger than the lowest.", n]; if (a.step <= 0) return [NSString stringWithFormat:@"%d: The step must be bigger than 0.", n]; if (a.def < a.lo || a.def > a.hi) return [NSString stringWithFormat:@"%d: The normal value must be between %g and %g.", n, a.lo, a.hi];
        for (auto &b : out) if ([b.key isEqual:a.key]) return [NSString stringWithFormat:@"%d: The name %@ is used twice.", n, a.key]; bool mine = false; for (auto &b : adj) mine |= [b.key isEqual:a.key]; if (!mine && [@[@"lut", @"look", @"lutOn", @"normal", @"turn", @"view", @"grid", @"page", @"param", @"group", @"panelTall", @"panelWide", @"panelOff", @"curve", @"favLuts", @"lutPlan", @"lutFolders", @"lutRules", @"myLUT", @"myLook", @"iso", @"shutter", @"fstop", @"focus", @"stops", @"kelvin", @"tint", @"noise", @"glowSize", @"sat", @"shadows", @"sharp", @"contrast", @"highs", @"hue", @"glow", @"blacks", @"tab", @"wheel", @"strip", @"panel", @"name", @"folder", @"width", @"height"] containsObject:a.key]) return [NSString stringWithFormat:@"%d: The app already uses the name %@. Take another one.", n, a.key];
        if (out.size() == 32) return [NSString stringWithFormat:@"%d: 32 sliders is the most.", n]; out.push_back(a);
    }
    return nil;
}
- (NSString *)loadCode:(NSString *)src {      // nil = works and runs from now on, else "line: what is wrong" (0 = no line). A mistake never stops the picture.
    if (!src.length) return @"0: The code file is empty or cannot be read."; std::vector<Adj> a; if (NSString *e = [self readSliders:src into:a]) return e;
    NSMutableString *head_ = [@"#define SLIDER(...)\n#define SLIDERS" mutableCopy]; for (auto &x : a) [head_ appendFormat:@" float %@;", x.key]; [head_ appendString:@"\n#line 1\n"]; NSError *e;
    id<MTLLibrary> lib = [dev newLibraryWithSource:[head_ stringByAppendingString:src] options:nil error:&e];
    if (!lib) {      // only the first mistake, in one line
        NSString *t = e.localizedDescription ?: @"?"; NSRegularExpression *rx = [NSRegularExpression regularExpressionWithPattern:@"program_source:(\\d+):\\d+: (?:fatal )?error: ([^\n]*)" options:0 error:nil]; NSTextCheckingResult *m = [rx firstMatchInString:t options:0 range:NSMakeRange(0, t.length)];
        return m ? [NSString stringWithFormat:@"%@: %@", [t substringWithRange:[m rangeAtIndex:1]], [t substringWithRange:[m rangeAtIndex:2]]] : [@"0: " stringByAppendingString:t];
    }
    NSMutableDictionary *d = [NSMutableDictionary new];
    for (NSString *n in @[@"unpack", @"denoise", @"develop", @"clean", @"finish", @"glowpick", @"output", @"inspect"]) {
        id<MTLFunction> fn = [lib newFunctionWithName:n]; id p = fn ? [dev newComputePipelineStateWithFunction:fn error:&e] : nil;
        if (!p) return [NSString stringWithFormat:@"0: %@: %@", n, fn ? e.localizedDescription ?: @"?" : @"this part is missing"]; d[n] = p;
    }
    for (auto &x : a) set[x.key] = @(set[x.key] ? fmin(x.hi, fmax(x.lo, [set[x.key] doubleValue])) : x.def);
    std::lock_guard<std::mutex> l(pmu); pipes = d; adj = a; codeNow = src; [self fillParams]; return nil;
}
- (NSString *)loadShaders { shaderDate = [self codeDate]; return [self loadCode:[NSString stringWithContentsOfFile:[self codePath] encoding:NSUTF8StringEncoding error:nil]]; }
- (NSString *)originalCode { return [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"shaders_original" ofType:@"metal"] encoding:NSUTF8StringEncoding error:nil]; }
- (NSString *)saveCode:(NSString *)t {      // from the code window: try it first, then keep the old file and write the new one
    NSString *was = codeNow, *e = [self loadCode:t]; if (e) { say("code: %s", e.UTF8String); return e; } NSString *d = [self folder:@"code_backups"]; NSFileManager *fm = NSFileManager.defaultManager;
    [fm copyItemAtPath:[self codePath] toPath:[d stringByAppendingFormat:@"/shaders_%@.metal", [self stamp]] error:nil]; NSArray *old = [[fm contentsOfDirectoryAtPath:d error:nil] sortedArrayUsingSelector:@selector(compare:)]; for (NSUInteger i = 0; i + 40 < old.count; i++) if ([old[i] hasPrefix:@"shaders_2"]) [fm removeItemAtPath:[d stringByAppendingPathComponent:old[i]] error:nil];
    bool ok = [t writeToFile:[self codePath] atomically:YES encoding:NSUTF8StringEncoding error:nil]; shaderDate = [self codeDate]; codeBefore = was; slowCount = 0; slowLeft = 90; say("code: saved and running"); if (page == 4) [self fillAdjusters]; [self saveSoon]; return ok ? nil : @"0: It runs now, but the file could not be written.";
}
- (void)tooSlow {      // new code that needs too long would stop the live picture: back to the code before
    if (!codeBefore) return; NSString *bad = codeNow, *good = codeBefore; codeBefore = nil; if ([self loadCode:good]) return; [good writeToFile:[self codePath] atomically:YES encoding:NSUTF8StringEncoding error:nil]; shaderDate = [self codeDate]; say("code: too slow, back to the code before"); if (page == 4) [self fillAdjusters];
    if (codeBox.win) { [codeBox refresh]; if (!codeBox.dirty) [codeBox put:bad]; [codeBox say:@"Too slow, not used" more:@"One picture took too long, the live picture would stop. The code from before runs again. Your text is still here." bad:true]; }
}
- (void)editCode:(NSString *)key {
    if (!codeBox) { codeBox = [CodeBox new]; __weak App *me = self; codeBox.draft = [self.home stringByAppendingPathComponent:@"shaders_not_saved.metal"]; codeBox.save = ^NSString *(NSString *t) { return [me saveCode:t]; }; codeBox.running = ^NSString * { App *s = me; return s ? s->codeNow : @""; }; codeBox.original = ^NSString * { return [me originalCode]; }; }
    NSString *n = nil; for (auto &a : adj) if ([a.key isEqual:key]) n = a.title; [codeBox openAt:n ? key : nil name:n beside:win hidden:[self testing]];
}
- (NSString *)settingsPath { return [self.home stringByAppendingPathComponent:@"settings.json"]; }
- (void)applyKnobs { std::lock_guard<std::mutex> l(pmu); [self fillParams]; }
- (void)fillParams {      // the caller holds the lock
    auto g = [&](NSString *k) { return [self->set[k] doubleValue]; };
    colour(P, g(@"kelvin"), g(@"tint"), g(@"stops"));
    P.look = [set[@"lutOn"] boolValue] ? g(@"look") : 0; P.normal = [set[@"normal"] boolValue];
    P.nr = g(@"noise"); P.sharp = g(@"sharp"); P.sat = g(@"sat"); P.shadows = g(@"shadows"); P.highs = g(@"highs"); P.blacks = g(@"blacks"); P.contrast = g(@"contrast"); P.hue = g(@"hue") * M_PI / 180;
    if (straight(curves)) curveBuf = nil; else { std::vector<float> t = curveTable(curves, CURVE_N); curveBuf = [dev newBufferWithBytes:t.data() length:t.size() * 4 options:MTLResourceStorageModeShared]; }
    P.glow = g(@"glow"); for (size_t i = 0; i < adj.size(); i++) P.user[i] = g(adj[i].key); P.view = [set[@"view"] intValue];
    float sigma = fmax(1, g(@"glowSize") / 4); if (!blur || fabs(blur.sigma - sigma) > 0.05) { blur = [[MPSImageGaussianBlur alloc] initWithDevice:dev sigma:sigma]; blur.edgeMode = MPSImageEdgeModeClamp; }
}
- (void)encode:(id<MTLComputeCommandEncoder>)e pipe:(id<MTLComputePipelineState>)p w:(int)w h:(int)h {
    [e setComputePipelineState:p]; NSUInteger tw = p.threadExecutionWidth;
    [e dispatchThreads:MTLSizeMake(w, h, 1) threadsPerThreadgroup:MTLSizeMake(tw, MAX(1, p.maxTotalThreadsPerThreadgroup / tw / 2), 1)];
}
- (void)looked {      // the small copy of the picture is there: count it here, draw it in the window
    const uint8_t *b = (const uint8_t *)peekBuf.contents; const size_t n = (W / PEEK) * (H / PEEK); auto px = std::make_shared<std::vector<uint8_t>>(b, b + n * 4); auto g = std::make_shared<Graph>(countPixels(b, n)); peekBusy = false;
    dispatch_async(dispatch_get_main_queue(), ^{ if (!self->card || !self->peekOn) return; self->peekPix = *px; self->peekGraph = *g; [self->card setGraph:*g]; if (now() - self->shotsAt > 1 || self->peekTurn != self->screen.turn) [self drawShots]; });
}
- (void)recordFrame:(const void *)bytes {
    if (recLeft <= 0) return;
    if (!recFile) {
        recFile = fopen(recPath.fileSystemRepresentation, "wb"); recCount = 0; if (!recFile) { recLeft = 0; return; }
        uint8_t z[4096] = {}; fwrite(z, 1, sizeof z, recFile);
    }
    if (fwrite(bytes, 1, FRAME, recFile) == (size_t)FRAME) recCount++; else recLeft = 1;
    if (--recLeft == 0) {
        uint8_t hd[4096] = {'Z', 'C', 'R', '1'}; uint32_t f[] = {1, (uint32_t)W, (uint32_t)H, 12, 2, 30000, 1001, (uint32_t)FRAME, recCount, 0, 0, 1}; memcpy(hd + 4, f, sizeof f);
        fseeko(recFile, 0, SEEK_SET); fwrite(hd, 1, sizeof hd, recFile); fclose(recFile); recFile = nullptr; say("RAW clip: %u frames, %s", recCount, recPath.UTF8String);
    }
}
- (void)pictureLoop {
    pthread_setname_np("picture"); pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    uint32_t k = 0; bool have = false;
    while (!quitting) @autoreleasepool {
        if (dispatch_semaphore_wait(mail.bell, dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC))) continue;
        if (dispatch_semaphore_wait(slots, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC))) continue;
        if (!mail.take(raw[k % 3].contents)) { dispatch_semaphore_signal(slots); continue; }
        [self recordFrame:raw[k % 3].contents];
        Params p; NSDictionary<NSString *, id<MTLComputePipelineState>> *pp; id<MTLTexture> l3; id<MTLBuffer> ct; MPSImageGaussianBlur *bl; NSString *ph;
        { std::lock_guard<std::mutex> l(pmu); p = P; pp = pipes; l3 = lut; ct = curveBuf; bl = blur; ph = photo; photo = nil; } p.frame = k; p.hist = have;
        id<MTLTexture> old = hist[(k + 1) & 1], neu = hist[k & 1];
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
        [e setBuffer:raw[k % 3] offset:0 atIndex:0]; [e setBytes:&p length:sizeof p atIndex:1]; [e setTexture:mosaic atIndex:0];
        [self encode:e pipe:pp[@"unpack"] w:W / 16 h:H];
        [e setBytes:&p length:sizeof p atIndex:0]; [e setTexture:old atIndex:1]; [e setTexture:neu atIndex:2]; [self encode:e pipe:pp[@"denoise"] w:W h:H];
        [e setTexture:neu atIndex:0]; [e setTexture:log3 atIndex:1]; [self encode:e pipe:pp[@"develop"] w:W h:H];
        [e setTexture:log3 atIndex:0]; [e setTexture:soft atIndex:1]; [self encode:e pipe:pp[@"clean"] w:W h:H];
        [e setTexture:soft atIndex:0]; [e setTexture:l3 atIndex:1]; [e setTexture:graded atIndex:2]; [self encode:e pipe:pp[@"finish"] w:W h:H];
        if (p.glow > 0) {
            [e setTexture:graded atIndex:0]; [e setTexture:glowA atIndex:1]; [self encode:e pipe:pp[@"glowpick"] w:W / 4 h:H / 4]; [e endEncoding];
            [bl encodeToCommandBuffer:cb sourceTexture:glowA destinationTexture:glowB];
            e = [cb computeCommandEncoder]; [e setBytes:&p length:sizeof p atIndex:0];
        }
        const bool look_ = peekOn && k % 4 == 0 && !peekBusy.exchange(true);      // 7 times a second, only while the Light page is open
        if (look_) { uint32_t pw = W / PEEK; [e setTexture:graded atIndex:0]; [e setBuffer:peekBuf offset:0 atIndex:1]; [e setBytes:&pw length:4 atIndex:2]; [self encode:e pipe:peekPipe w:W / PEEK h:H / PEEK]; }
        if (ct) { [e setTexture:graded atIndex:0]; [e setTexture:curved atIndex:1]; [e setBuffer:ct offset:0 atIndex:1]; [self encode:e pipe:curvePipe w:W h:H]; [e setBytes:&p length:sizeof p atIndex:0]; }
        [e setTexture:ct ? curved : graded atIndex:0]; [e setTexture:glowB atIndex:1]; [e setTexture:final_ atIndex:2]; [self encode:e pipe:pp[@"output"] w:W h:H];
        if (p.view) { [e setTexture:final_ atIndex:0]; [e setTexture:soft atIndex:1]; [e setTexture:neu atIndex:2]; [e setTexture:check atIndex:3]; [self encode:e pipe:pp[@"inspect"] w:W h:H]; }
        [e endEncoding];
        [syphon publishFrameTexture:final_ onCommandBuffer:cb imageRegion:NSMakeRect(0, 0, W, H) flipped:YES];
        dispatch_semaphore_t sl = slots; double t0 = mail.takenAt;
        [cb addCompletedHandler:^(id<MTLCommandBuffer> b) { self->lagMs = (CACurrentMediaTime() - t0) * 1000; double ms = (b.GPUEndTime - b.GPUStartTime) * 1000; self->gpuMs = ms; self->shown++;
            if (self->slowLeft > 0) { self->slowLeft--; if (b.status == MTLCommandBufferStatusError || ms > 60) if (++self->slowCount == 3) { self->slowLeft = 0; dispatch_async(dispatch_get_main_queue(), ^{ [self tooSlow]; }); } }
             dispatch_semaphore_signal(sl); if (look_) [self looked]; }];
        [cb commit]; have = true; k++;
        if (ph) { [cb waitUntilCompleted]; [self writePNG:ph from:final_]; }
        if (self.still && (int)k == self.stillAt) { [cb waitUntilCompleted]; [self writePNG:self.still from:p.view ? check : final_]; dispatch_async(dispatch_get_main_queue(), ^{ [NSApp terminate:nil]; }); return; }
        if (visible && layer) {
            id<CAMetalDrawable> d = [layer nextDrawable];
            if (d) { id<MTLCommandBuffer> c2 = [q commandBuffer]; [scaler encodeToCommandBuffer:c2 sourceTexture:p.view ? check : final_ destinationTexture:d.texture]; [c2 presentDrawable:d]; [c2 commit]; }
        }
    }
}
- (void)writePNG:(NSString *)path from:(id<MTLTexture>)t {
    id<MTLBuffer> b = [dev newBufferWithLength:W * H * 4 options:MTLResourceStorageModeShared]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1) toBuffer:b destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
    [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    if (self.still) [self saveBuffer:b to:path];
    else dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ [self saveBuffer:b to:path]; });
}
- (void)saveBuffer:(id<MTLBuffer>)b to:(NSString *)path {
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CGContextRef c = CGBitmapContextCreate(b.contents, W, H, 8, W * 4, cs, kCGImageAlphaNoneSkipFirst | (uint32_t)kCGBitmapByteOrder32Little);
    CGImageRef im = CGBitmapContextCreateImage(c); CGImageDestinationRef d = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], CFSTR("public.png"), 1, NULL);
    bool ok = false; if (d) { CGImageDestinationAddImage(d, im, NULL); ok = CGImageDestinationFinalize(d); CFRelease(d); } say("%s %s", ok ? "wrote" : "could not write", path.UTF8String);
    CGImageRelease(im); CGContextRelease(c); CGColorSpaceRelease(cs);
}

// ---- start
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    homeDir = self.home.UTF8String;
    dev = MTLCreateSystemDefaultDevice(); q = [dev newCommandQueue];
    slowLeft = 0; slowCount = 0;
    for (int i = 0; i < 3; i++) raw[i] = [dev newBufferWithLength:FRAME options:MTLResourceStorageModeShared];
    slots = dispatch_semaphore_create(3); recLeft = 0;
    mosaic = [self tex:MTLPixelFormatR32Float w:W h:H]; for (int i = 0; i < 2; i++) hist[i] = [self tex:MTLPixelFormatRG32Float w:W h:H];
    log3 = [self tex:MTLPixelFormatRGBA16Float w:W h:H]; soft = [self tex:MTLPixelFormatRGBA16Float w:W h:H]; graded = [self tex:MTLPixelFormatRGBA16Float w:W h:H];
    glowA = [self tex:MTLPixelFormatRGBA16Float w:W / 4 h:H / 4]; glowB = [self tex:MTLPixelFormatRGBA16Float w:W / 4 h:H / 4];
    curved = [self tex:MTLPixelFormatRGBA16Float w:W h:H]; peekBuf = [dev newBufferWithLength:(W / PEEK) * (H / PEEK) * 4 options:MTLResourceStorageModeShared]; peekOn = peekBusy = false; shotsAt = 0; peekTurn = -1;
    { NSError *ce; id<MTLLibrary> l = [dev newLibraryWithSource:CURVE_CODE options:nil error:&ce]; curvePipe = [dev newComputePipelineStateWithFunction:[l newFunctionWithName:@"curve"] error:&ce]; peekPipe = [dev newComputePipelineStateWithFunction:[l newFunctionWithName:@"peek"] error:&ce]; if (!curvePipe || !peekPipe) { say("curve code: %s", ce.localizedDescription.UTF8String); exit(1); } }
    final_ = [self tex:MTLPixelFormatBGRA8Unorm w:W h:H]; check = [self tex:MTLPixelFormatBGRA8Unorm w:W h:H]; scaler = [[MPSImageBilinearScale alloc] initWithDevice:dev];

    set = [NSMutableDictionary dictionaryWithDictionary:@{@"lut": @"", @"look": @1, @"lutOn": @NO, @"normal": @YES, @"turn": @90, @"view": @0, @"grid": @YES, @"page": @0, @"param": @"iso"}];
    for (auto &k : KNOBS) set[k.key] = @(k.def);
    NSData *js = [NSData dataWithContentsOfFile:self.settingsPath];
    if (js) { NSDictionary *d = [NSJSONSerialization JSONObjectWithData:js options:0 error:nil]; if ([d isKindOfClass:NSDictionary.class]) [set addEntriesFromDictionary:d]; }
    curves = curveRead(set[@"curve"]); set[@"curve"] = curveSave(curves);
    set[@"view"] = @([NSProcessInfo.processInfo.environment[@"RAWCAM_VIEW"] intValue]);
    memset(&P, 0, sizeof P); P.w = W; P.h = H; int size; lut = [self readLUT:[set[@"lut"] isKindOfClass:NSString.class] ? set[@"lut"] : @"" size:&size];
    if (![set[@"lut"] isKindOfClass:NSString.class]) set[@"lut"] = @""; if (!lut && [self mine].length) { set[@"lut"] = [self mine]; set[@"normal"] = @NO; lut = [self readLUT:[self mine] size:&size]; }
    if (!lut) {      // none yet: one that changes nothing
        set[@"lut"] = @""; set[@"lutOn"] = @NO; __fp16 v[32]; for (int i = 0; i < 8; i++) { v[i * 4] = i & 1; v[i * 4 + 1] = i >> 1 & 1; v[i * 4 + 2] = i >> 2; v[i * 4 + 3] = 1; }
        MTLTextureDescriptor *t = [MTLTextureDescriptor new]; t.textureType = MTLTextureType3D; t.pixelFormat = MTLPixelFormatRGBA16Float; t.width = t.height = t.depth = 2; t.storageMode = MTLStorageModeShared; t.usage = MTLTextureUsageShaderRead; lut = [dev newTextureWithDescriptor:t]; [lut replaceRegion:MTLRegionMake3D(0, 0, 0, 2, 2, 2) mipmapLevel:0 slice:0 withBytes:v bytesPerRow:16 bytesPerImage:32];
    }
    if (NSString *e = [self loadShaders]) { say("code: %s. Running the original code.", e.UTF8String); devInfo = [@"Mistake in the code file, line " stringByAppendingString:e]; if (NSString *e2 = [self loadCode:[self originalCode]]) { say("original code: %s", e2.UTF8String); exit(1); } }
    if (NSProcessInfo.processInfo.environment[@"RAWCAM_LUTTEST"]) {
        [self findLUTs]; int bad = 0; double t = now(), worst = 0;
        for (NSString *f in lutFiles) @autoreleasepool { double a = now(); int z; if (![self readLUT:f size:&z]) { bad++; say("BAD %s", f.UTF8String); } worst = fmax(worst, now() - a); }
        say("%lu LUTs, %d not readable, %.0f ms each, slowest %.0f ms", lutFiles.count, bad, (now() - t) * 1000 / MAX(1, lutFiles.count), worst * 1000); exit(0);
    }

    NSDictionary *env = NSProcessInfo.processInfo.environment; Class S = NSClassFromString(@"SyphonMetalServer");
    syphon = [[S alloc] initWithName:env[@"RAWCAM_NAME"] ?: @"ZV-E10 RAW" device:dev options:nil];
    say(syphon ? "OBS feed ready" : "Syphon did not start");
    if (!self.still) { [self findLUTs]; [self buildWindow]; }
    activity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiated | NSActivityLatencyCritical reason:@"live video"];
    pic = std::thread([self] { @autoreleasepool { [self pictureLoop]; } });
    NSArray *a = NSProcessInfo.processInfo.arguments; NSUInteger i = [a indexOfObject:@"--play"];
    for (int k = 0; k < NPROP; k++) { camNow[k] = -1; camWant[k] = -1; }
    if (i != NSNotFound && i + 1 < a.count) usb = std::thread(playThread, std::string([a[i + 1] UTF8String]));
    else if (![a containsObject:@"--no-usb-start"]) usb = std::thread(cameraThread);
    lastT = now();
    NSTimer *t = [NSTimer timerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *t) { [self tick]; }]; [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
}

// ---- LUT files
// Settings, not code (settings.json):
//   lutFolders  where to look for .cube files, best first. Without it: the folder "luts" next to the app
//   myLUT       the LUT behind the button "My LUT", myLook = its strength
//   lutRules    {"names": {"folder on the disk": "name in the list"}   a star at the end = every folder that starts like this
//                "log":   ["part of a path"]                           LUTs in there are made for a flat LOG picture
//                "skip":  ["start of a file name"]}                    not shown
- (NSArray<NSString *> *)lutRoots {
    NSMutableArray *a = [NSMutableArray new]; if ([set[@"lutFolders"] isKindOfClass:NSArray.class]) for (id p in set[@"lutFolders"]) if ([p isKindOfClass:NSString.class] && [p length]) [a addObject:[p stringByExpandingTildeInPath].stringByStandardizingPath];
    if (!a.count) [a addObject:[self.home stringByAppendingPathComponent:@"luts"].stringByStandardizingPath]; return a;
}
- (id)rule:(NSString *)k as:(Class)c { id d = set[@"lutRules"]; id v = [d isKindOfClass:NSDictionary.class] ? d[k] : nil; return [v isKindOfClass:c] ? v : nil; }
- (NSString *)mine { return [set[@"myLUT"] isKindOfClass:NSString.class] ? set[@"myLUT"] : @""; }
- (double)mineLook { return [set[@"myLook"] isKindOfClass:NSNumber.class] ? fmin(1, fmax(0, [set[@"myLook"] doubleValue])) : 1; }
- (void)findLUTs {
    NSMutableArray *a = [NSMutableArray new]; NSFileManager *fm = NSFileManager.defaultManager;
    for (NSString *r in [self lutRoots]) {
        NSMutableArray *b = [NSMutableArray new];
        for (NSString *f in [fm enumeratorAtPath:r]) if ([f.pathExtension.lowercaseString isEqual:@"cube"] && ![f.lastPathComponent hasPrefix:@"."]) {
            bool skip = false; for (id x in [self rule:@"skip" as:NSArray.class]) skip |= [x isKindOfClass:NSString.class] && [f.lastPathComponent hasPrefix:x];
            NSString *p = [r stringByAppendingPathComponent:f]; if (!skip && ![a containsObject:p]) [b addObject:p]; }
        [b sortUsingSelector:@selector(localizedStandardCompare:)]; [a addObjectsFromArray:b];
    }
    lutFiles = a;
}
- (BOOL)wantsFlat:(NSString *)p {      // made for a flat LOG picture, or for a normal one? A guess from the names. The button "For LOG / For normal" changes it
    NSString *l = p.lowercaseString;
    for (id x in [self rule:@"log" as:NSArray.class]) if ([x isKindOfClass:NSString.class] && [l containsString:[x lowercaseString]]) return YES;
    if ([l containsString:@"rec 709"] || [l containsString:@"rec709]"] || [l containsString:@"standard"]) return NO;
    return [l containsString:@"/log/"] || [l containsString:@"/raw/"] || [l containsString:@"slog"] || [l containsString:@"s-log"];
}
- (void)useLUT:(NSString *)path {
    int size = 0; id<MTLTexture> t = [self readLUT:path size:&size];
    if (!t) { say("cannot read LUT %s", path.UTF8String); NSBeep(); return; }
    { std::lock_guard<std::mutex> l(pmu); lut = t; }
    set[@"lut"] = path; set[@"lutOn"] = @YES; set[@"normal"] = @(![self wantsFlat:path]); [self changed];
}
- (void)lutFile:(id)x {
    NSOpenPanel *o = [NSOpenPanel openPanel]; o.allowedFileTypes = @[@"cube"]; o.allowsMultipleSelection = o.canChooseDirectories = YES; o.message = @"Pick .cube LUTs, or a whole folder"; o.prompt = @"Add";
    [o beginSheetModalForWindow:win completionHandler:^(NSModalResponse r) { if (r == NSModalResponseOK) { NSMutableArray *a = [NSMutableArray new]; for (NSURL *u in o.URLs) [a addObject:u.path]; [self addFiles:a]; } }];
}
// ---- the window: big picture left, narrow panel right; the border between them can be dragged.
//      Camera = the wheel (a camera has real dials). Picture = plain sliders. LUT = a list. Looks = a list.
static NSString *plain(NSString *fmt, double v) { NSString *s = [NSString stringWithFormat:fmt, v]; return s.doubleValue == 0 ? @"0" : s; }
static NSString *shutterText(int64_t v) { int64_t a = v >> 16, b = v & 0xFFFF; return v < 0 ? @"–" : b <= 1 ? [NSString stringWithFormat:@"%lld s", a] : a == 1 ? [NSString stringWithFormat:@"1/%lld", b] : [NSString stringWithFormat:@"%.1f s", (double)a / b]; }
static NSString *camText(int cam, int64_t v) {
    if (v < 0) return @"–"; if (cam == ISO) return v >= 0xFFFFFF ? @"Auto" : [NSString stringWithFormat:@"%lld", v];
    return cam == SHUTTER ? shutterText(v) : cam == FSTOP ? [NSString stringWithFormat:@"%.1f", v / 100.0] : v == 1 ? @"Manual" : @"Auto";
}
static bool isOff(const Knob &k, double v) { return k.none && v < k.step * .5; }
static NSString *knobText(const Knob &k, double v) { return isOff(k, v) ? @"Off" : plain(k.fmt, (v - k.off) * k.scale); }
static bool isNormal(const Knob &k, double v) { return fabs(v - k.def) < k.step * .5; }
- (std::vector<int64_t>)options:(int)cam {
    if (cam == FSTOP) return std::vector<int64_t>(std::begin(FSTOPS), std::end(FSTOPS)); if (cam == FOCUS) return {32772, 1};
    std::lock_guard<std::mutex> l(listMu); return allowed[cam];
}
- (const Knob &)knob:(NSString *)key { for (auto &k : KNOBS) if ([k.key isEqual:key]) return k; return KNOBS[0]; }
- (int)camOf:(NSString *)key { return [key isEqual:@"iso"] ? ISO : [key isEqual:@"shutter"] ? SHUTTER : [key isEqual:@"fstop"] ? FSTOP : [key isEqual:@"focus"] ? FOCUS : -1; }
- (int64_t)camValue:(int)cam { return camWant[cam] >= 0 ? camWant[cam].load() : camNow[cam].load(); }
- (bool)manualFocus { return [self camValue:FOCUS] == 1; }
- (bool)tall { return screen.turn % 180 != 0; }
- (NSArray<NSString *> *)knobsOf:(int)g { NSMutableArray *a = [NSMutableArray new]; for (auto &k : KNOBS) if (k.group == g) [a addObject:k.key]; return a; }
- (NSArray<NSString *> *)pageModes:(int)p { return p == 0 ? @[@"iso", @"shutter", @"fstop", @"kelvin", @"focus"] : p == 1 ? @[@"g0", @"g1", @"g2", @"g3"] : p == 2 ? (editing == 1 ? @[@"done", @"newFolder", @"file", @"resetPlan"] : editing == 2 ? ([editId isEqual:FAVS] || [editId isEqual:BIN] ? @[@"back"] : @[@"back", @"rename", @"move", @"drop"]) : @[@"lutOn", @"mine", @"editLuts", @"base"]) : p == 3 ? @[@"save", @"reset"] : @[@"edit", @"record", @"delay", @"report", @"files"]; }

- (void)buildWindow {
    bool test = NSProcessInfo.processInfo.environment[@"RAWCAM_TEST"] != nil; __weak App *me = self; NSRect f0 = NSMakeRect(0, 0, 1040, 900);
    win = [[NSWindow alloc] initWithContentRect:f0 styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
    win.title = @"RawCam"; if (getenv("RAWCAM_FRAMES")) { win.alphaValue = 0; win.ignoresMouseEvents = YES; } win.titleVisibility = NSWindowTitleHidden; win.titlebarAppearsTransparent = YES; win.releasedWhenClosed = NO; win.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]; win.backgroundColor = rgb(0x1B1816); win.contentMinSize = NSMakeSize(PANELMIN + FEEDMIN, 600);
    root = [[Board alloc] initWithFrame:f0]; root.fill = rgb(0x1B1816); win.contentView = root;

    screen = [Screen new]; screen.wantsLayer = YES;
    layer = [CAMetalLayer layer]; layer.device = dev; layer.pixelFormat = MTLPixelFormatBGRA8Unorm; layer.framebufferOnly = NO; layer.drawableSize = CGSizeMake(W, H); layer.allowsNextDrawableTimeout = YES; [screen.layer addSublayer:layer]; screen.pic = layer; screen.turn = [set[@"turn"] intValue]; screen.grid = [set[@"grid"] boolValue]; [root addSubview:screen];
    // on the picture, like every Okie screen: name in the middle, round glass buttons. The buttons go away when the mouse leaves the picture.
    shade = [[Shade alloc] initWithFrame:NSZeroRect]; [root addSubview:shade]; head = [self labelIn:root]; headSub = [self labelIn:root]; head.alignment = headSub.alignment = NSTextAlignmentCenter; head.font = [NSFont systemFontOfSize:16 weight:NSFontWeightSemibold]; headSub.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular]; headSub.textColor = white(.8); head.stringValue = @"ZV-E10";
    eyeBtn = [Tap look:T_ROUND icon:@"eye" title:@"What this window shows" act:^{ [me viewMenu]; }]; gridBtn = [Tap look:T_ROUND icon:@"thirds" title:@"Grid lines (only in this window)" act:^{ [me gridSwitch]; }]; gridBtn.on = screen.grid;
    turnBtn = [Tap look:T_ROUND icon:@"rotate" title:@"Turn the picture in this window a quarter to the left" act:^{ [me quarterLeft]; }];
    photoBtn = [Tap look:T_ROUND icon:@"photo" title:@"Save a photo" act:^{ [me takePhoto:nil]; }]; panelBtn = [Tap look:T_ROUND icon:@"sliders" title:@"Hide or show the controls" act:^{ [me panelSwitch]; }];
    shape = [[Segments alloc] initWithTitles:@[@"9:16", @"16:9"]]; shape.back = rgb(0x141210, .55); shape.toolTip = @"Shape of the picture in this window. Each one keeps its own window size."; shape.index = [self tall] ? 0 : 1; shape.picked = ^(NSInteger i) { [me setTurn:i ? 0 : 90]; };
    for (Tap *t in @[eyeBtn, gridBtn, turnBtn, photoBtn, panelBtn]) { t.glass = YES; [root addSubview:t]; } [root addSubview:shape]; [screen addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]];

    panel = [Board new]; panel.wantsLayer = YES; panel.layer.masksToBounds = YES; glassy = [CAGradientLayer layer]; glassy.colors = @[(id)rgb(0x35302A).CGColor, (id)rgb(0x2B2622).CGColor]; glassy.startPoint = CGPointMake(.2, 0); glassy.endPoint = CGPointMake(.8, 1); [panel.layer insertSublayer:glassy atIndex:0]; [root addSubview:panel];
    wheel = [Wheel new]; [panel addSubview:wheel]; wheel.moved = ^(double p, bool done) { [me dialled:p done:done]; }; rollK = 1; wheel.rolling = ^(double k) { App *s = me; if (s) { s->rollK = k; [s drawNumber]; } };
    panel.scrolled = ^(NSEvent *e) { App *s = me; if (s && !s->wheel.hidden) [s->wheel scrollWheel:e]; };
    tabs = [[Tabs alloc] initWithIcons:@[@"camera", @"sliders", @"half", @"star", @"code"] names:@[@"Camera", @"Picture", @"LUT", @"Looks", @"Developer"]]; tabs.picked = ^(NSInteger i) { [me showPage:(int)i param:nil]; }; [panel addSubview:tabs]; pageName = [self label]; pageState = [self label];
    eyebrow = [self label]; number = [self label]; state = [self label]; numbers = [self label]; numbers.maximumNumberOfLines = 0; numbers.lineBreakMode = NSLineBreakByClipping; numbers.font = [NSFont monospacedSystemFontOfSize:10.5 weight:NSFontWeightRegular]; numbers.textColor = white(.66);
    minus = [Tap look:T_ROUND icon:@"minus" title:@"Less" act:^{ [me step:-1]; }]; plus = [Tap look:T_ROUND icon:@"plus" title:@"More" act:^{ [me step:1]; }];
    reel = [Reel new]; reel.fling = 4; reel.moved = ^(double p, bool done) { App *s = me; if (s && [s camOf:s->param] != FOCUS) [s stripped:p done:done]; }; [panel addSubview:reel positioned:NSWindowAbove relativeTo:wheel]; [reel addSubview:eyebrow]; [reel addSubview:state]; reel.above = eyebrow; reel.below = state; rule = [NSView new]; rule.wantsLayer = YES; rule.layer.backgroundColor = white(.24).CGColor; rule.layer.cornerRadius = 1; [panel addSubview:rule]; strip = [Strip new]; strip.moved = ^(double p, bool done) { [me stripped:p done:done]; }; folderStrip = [Strip new]; folderStrip.big = 15; folderStrip.small = 12; folderStrip.moved = ^(double p, bool done) { [me folderMoved:p done:done]; };
    strength = [self slide:@"look"]; strength.def = [self mineLook]; for (NSView *v in @[minus, plus, strip, folderStrip, strength]) [panel addSubview:v];

    // the big round buttons: four in a row, the same place on every page
    modes = [NSMutableDictionary new]; [self mode:@"iso" title:@"ISO" icon:@"gauge" act:nil]; [self mode:@"shutter" title:@"Shutter" icon:@"clock" act:nil]; [self mode:@"fstop" title:@"F-stop" icon:@"iris" act:nil]; [self mode:@"kelvin" title:@"Warmth" icon:@"flame" act:nil]; [self mode:@"focus" title:@"Focus" icon:@"scan" act:nil];
    NSArray *gt = @[@"Light", @"Color", @"Noise", @"Glow"], *gi = @[@"sun", @"drop", @"spark", @"bulb"]; for (int g = 0; g < 4; g++) [self mode:[NSString stringWithFormat:@"g%d", g] title:gt[g] icon:gi[g] act:^{ [me showGroup:g]; }];
    [self mode:@"lutOn" title:@"LUT on" icon:@"toggle" act:^{ [me lutSwitch]; }]; [self mode:@"mine" title:@"My LUT" icon:@"home" act:^{ App *s = me; if (NSApp.currentEvent.modifierFlags & NSEventModifierFlagOption || ![s mine].length) [s keepMine]; else [s myLUT:nil]; }]; modes[@"mine"].toolTip = @"Back to your own LUT. Hold Option and click: the LUT you see now becomes My LUT"; [self mode:@"editLuts" title:@"Edit" icon:@"pencil" act:^{ [me edit:1 folder:nil]; }]; modes[@"editLuts"].toolTip = @"Sort, rename, hide and add folders";
    [self mode:@"done" title:@"Done" icon:@"check" act:^{ [me edit:0 folder:nil]; }]; [self mode:@"newFolder" title:@"New folder" icon:@"plus" act:^{ [me newFolder:nil]; }]; [self mode:@"file" title:@"Add LUTs" icon:@"folder" act:^{ [me lutFile:nil]; }]; modes[@"file"].toolTip = @"Pick .cube files or a whole folder from your Mac"; [self mode:@"resetPlan" title:@"Reset" icon:@"refresh" act:^{ [me resetPlan]; }];
    [self mode:@"back" title:@"Back" icon:@"back" act:^{ [me edit:1 folder:nil]; }]; [self mode:@"rename" title:@"Rename" icon:@"pencil" act:^{ [me renameFolder]; }]; [self mode:@"move" title:@"Move to" icon:@"folder" act:^{ [me moveMenu]; }]; [self mode:@"drop" title:@"Remove" icon:@"trash" act:^{ App *s = me; if (s->pickedLuts.count) [s dropLuts]; else [s dropFolder:s->editId]; }]; modes[@"drop"].toolTip = @"Takes it out of this list. The files on your Mac stay.";
    [self mode:@"base" title:@"Made for" icon:@"half" act:^{ App *s = me; [s basePicked:![s->set[@"normal"] boolValue]]; }]; modes[@"base"].toolTip = @"Sets itself when you pick a LUT. If a LUT looks too hard or too grey, tap here.";
    [self mode:@"save" title:@"Save look" icon:@"plus" act:^{ [me saveLook:nil]; }]; [self mode:@"reset" title:@"Reset all" icon:@"refresh" act:^{ [me reset:nil]; }];
    [self mode:@"edit" title:@"Edit code" icon:@"code" act:^{ [me editCode:nil]; }]; modes[@"edit"].toolTip = @"The code of the picture. Save = you see it at once."; [self mode:@"record" title:@"Record" icon:@"camera" act:^{ [me recordRaw:nil]; }]; modes[@"record"].toolTip = @"5 seconds of RAW, 340 MB, into rawcam/clips"; [self mode:@"delay" title:@"Fix delay" icon:@"clock" act:^{ [me realign:nil]; }]; [self mode:@"report" title:@"Report" icon:@"note" act:^{ [me copyReport:nil]; }]; modes[@"report"].toolTip = @"Copies all numbers and settings, ready to paste"; [self mode:@"files" title:@"Files" icon:@"folder" act:^{ [me openFolder:nil]; }];
    for (NSString *k in @[@"lutOn", @"mine", @"record", @"done"]) modes[k].toggle = YES; modes[@"done"].on = YES; editHint = [self label]; editHint.hidden = YES; pickedLuts = [NSMutableSet new];
    list = [Roll new]; list.drawsBackground = NO; list.hasVerticalScroller = YES; list.autohidesScrollers = YES; list.scrollerStyle = NSScrollerStyleOverlay; [panel addSubview:list]; if (!devInfo) devInfo = @"";
    grip = [Grip new]; grip.dragged = ^(double dx, bool start) { [me gripped:dx start:start]; }; grip.reset = ^{ [me panelTo:PANEL]; }; [root addSubview:grip];

    [self findFolders]; param = @"iso"; page = -1; group = MIN(3, MAX(0, [set[@"group"] intValue])); [self placeWindow:NO]; win.delegate = self; [self showPage:MIN(4, MAX(0, [set[@"page"] intValue])) param:set[@"param"]];
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
        App *s = me; if (!s || e.window != s->win || [s->win.firstResponder isKindOfClass:NSText.class] || (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) return e; int k = e.keyCode, d = k == 126 || k == 124 ? 1 : k == 125 || k == 123 ? -1 : 0; if (k == 53 && s->editing) { [s edit:s->editing - 1 folder:nil]; return (NSEvent *)nil; } if (s->editing || !d || (s->page != 0 && s->page != 2)) return e; if (s->page == 2) [s nextLUT:k == 126 || k == 123 ? -1 : 1]; else [s step:d]; return (NSEvent *)nil; }];
    if (test) { if (![self keepsFrames]) [win setFrameOrigin:NSMakePoint(-6000, 100)]; [win orderBack:nil]; } else [win orderFront:nil]; visible = true;
}
- (void)mode:(NSString *)key title:(NSString *)title icon:(NSString *)icon act:(void (^)(void))act { __weak App *me = self; Tap *t = [Tap look:T_MODE icon:icon title:title act:act ?: ^{ [me showPage:0 param:key]; }]; modes[key] = t; [panel addSubview:t]; }
- (NSTextField *)label { return [self labelIn:panel]; }
- (NSTextField *)labelIn:(NSView *)v { NSTextField *t = [NSTextField labelWithString:@""]; t.textColor = white(1); t.lineBreakMode = NSLineBreakByTruncatingTail; [v addSubview:t]; return t; }
- (void)mouseEntered:(NSEvent *)e { [self buttons:1]; }
- (void)mouseExited:(NSEvent *)e { if (![self testing]) [self buttons:0]; }
- (void)buttons:(CGFloat)a { [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = a ? .15 : .5; for (NSView *v in @[self->eyeBtn, self->gridBtn, self->turnBtn, self->photoBtn, self->panelBtn, self->shape]) v.animator.alphaValue = a || (v == self->panelBtn && self->panel.hidden) ? 1 : 0; }]; }
- (void)set:(NSTextField *)t text:(NSString *)s font:(NSFont *)f color:(NSColor *)c kern:(CGFloat)k { NSMutableParagraphStyle *p = [NSMutableParagraphStyle new]; p.lineBreakMode = NSLineBreakByTruncatingTail; t.attributedStringValue = [[NSAttributedString alloc] initWithString:s attributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: c, NSKernAttributeName: @(k), NSParagraphStyleAttributeName: p}]; }

// ---- window size: 9:16 and 16:9 each keep their own size and their own panel width
- (NSString *)frameName { return [self tall] ? @"RawCam5 tall" : @"RawCam5 wide"; }
- (bool)keepsFrames { static bool t = NSProcessInfo.processInfo.environment[@"RAWCAM_FRAMES"] != nil; return t || ![self testing]; }      // RAWCAM_FRAMES = a test that uses the saved window sizes too
- (bool)testing { static bool t = NSProcessInfo.processInfo.environment[@"RAWCAM_TEST"] != nil; return t; }
- (void)placeWindow:(BOOL)glide {
    NSRect vis = (win.screen ?: NSScreen.mainScreen).visibleFrame, old = win.frame, r; double pw = [self panelWide];
    const double a = [self tall] ? (double)H / W : (double)W / H; if ([set[@"panelOff"] boolValue]) pw = 0; double x, y, w, h; NSString *s = [self keepsFrames] ? [NSUserDefaults.standardUserDefaults stringForKey:[@"NSWindow Frame " stringByAppendingString:[self frameName]]] : nil;
    if (s && sscanf(s.UTF8String, "%lf %lf %lf %lf", &x, &y, &w, &h) == 4 && h > 300) {      // the size it had the last time, always in the shape of the picture
        if ((w - pw) / a > h * .75) h = fmin(h, (w - pw) / a);      // it was saved with empty bars: take the bars off, do not grow
        h = fmin(fmax(h, fmax(600, FEEDMIN / a)), fmin(vis.size.height, (vis.size.width - pw) / a)); r.size = NSMakeSize(round(h * a) + pw, round(h)); r.origin = NSMakePoint(fmin(NSMaxX(vis) - r.size.width, fmax(NSMinX(vis), x)), fmin(NSMaxY(vis) - r.size.height, fmax(NSMinY(vis), y))); [win setFrame:r display:YES animate:glide]; return;
    }
    r.size.height = [self tall] ? fmin(vis.size.height - 16, 1080) : fmin(vis.size.height - 16, 660); if (r.size.height * a + pw > vis.size.width - 20) r.size.height = floor((vis.size.width - 20 - pw) / a); r.size.width = floor(r.size.height * a) + pw;
    NSPoint c = glide ? NSMakePoint(NSMidX(old), NSMidY(old)) : NSMakePoint(NSMidX(vis), NSMidY(vis)); r.origin.x = fmin(NSMaxX(vis) - r.size.width, fmax(vis.origin.x, floor(c.x - r.size.width / 2))); r.origin.y = fmin(NSMaxY(vis) - r.size.height, fmax(vis.origin.y, floor(c.y - r.size.height / 2)));
    if ([self testing] && glide) r.origin = old.origin; [win setFrame:r display:YES animate:glide && [self keepsFrames]];
}
- (void)keepFrame { if ([self keepsFrames] && !(win.styleMask & NSWindowStyleMaskFullScreen)) [win saveFrameUsingName:[self frameName]]; }
// The window keeps the shape of the picture, so there are no empty bars. What leads (width, height or both) is settled when the pull begins, so nothing jumps
- (void)windowWillStartLiveResize:(NSNotification *)n {
    NSEvent *e = NSApp.currentEvent; NSPoint m = e.window == win ? [win convertPointToScreen:e.locationInWindow] : NSEvent.mouseLocation; pullFrom = win.frame; pullX = m.x < NSMinX(pullFrom) + 12 ? -1 : m.x > NSMaxX(pullFrom) - 12 ? 1 : 0; pullY = m.y < NSMinY(pullFrom) + 12 ? -1 : m.y > NSMaxY(pullFrom) - 12 ? 1 : 0;
    const double a = [self tall] ? (double)H / W : (double)W / H; pullPanel = [set[@"panelOff"] boolValue] ? 0 : panel.frame.size.width; pullSpare = pullFrom.size.width - pullFrom.size.height * a - pullPanel;      // spare = the border was moved before: that fades away while pulling
}
- (NSSize)windowWillResize:(NSWindow *)w toSize:(NSSize)n { return turning || !win.inLiveResize || (win.styleMask & NSWindowStyleMaskFullScreen) ? n : [self shaped:n]; }      // macOS also asks here when the app itself sets a size: leave that alone
- (NSSize)shaped:(NSSize)n {
    const double a = [self tall] ? (double)H / W : (double)W / H, h0 = pullFrom.size.height; const NSRect vis = [self testing] ? NSMakeRect(-1e5, -1e5, 2e5, 2e5) : (win.screen ?: NSScreen.mainScreen).visibleFrame;
    auto fit = [&](double sp) { return self->pullX && !self->pullY ? (n.width - self->pullPanel - sp) / a : self->pullY && !self->pullX ? n.height : (a * (n.width - self->pullPanel - sp) + n.height) / (a * a + 1); };      // a corner: the size that lies closest to the mouse
    double sp = pullSpare, hh = fit(sp); sp *= fmax(0, 1 - fabs(hh - h0) / 200); hh = fit(sp);
    const double mw = pullX < 0 ? NSMaxX(pullFrom) - NSMinX(vis) : NSMaxX(vis) - NSMinX(pullFrom), mh = pullY > 0 ? NSMaxY(vis) - NSMinY(pullFrom) : NSMaxY(pullFrom) - NSMinY(vis);      // not over the edge of the screen
    hh = fmin(hh, fmin(fmax(mh, h0), fmax(mw, pullFrom.size.width) / a - (pullPanel + sp) / a)); hh = fmax(hh, fmax(600, FEEDMIN / a)); return NSMakeSize(round(hh * a + sp) + pullPanel, round(hh));
}
- (void)windowDidEndLiveResize:(NSNotification *)n { if (!turning) [self keepFrame]; }
- (void)windowDidMove:(NSNotification *)n { if (!turning && !win.inLiveResize) [self keepFrame]; }
- (void)windowDidResize:(NSNotification *)n { [self arrange]; }
- (void)setTurn:(int)t {
    bool was = [self tall]; if ((t % 180 != 0) == was && t % 180 == screen.turn % 180 && t == screen.turn) return; if ((t % 180 != 0) != was) [self keepFrame]; set[@"turn"] = @(t); screen.turn = t; [screen setNeedsLayout:YES]; shape.index = [self tall] ? 0 : 1; if ([self tall] != was) { turning = true; [self placeWindow:YES]; turning = false; } [self arrange]; [self saveSoon];
}
- (NSString *)wideKey { return [self tall] ? @"panelTall" : @"panelWide"; }
- (double)panelWide { double v = [set[[self wideKey]] doubleValue]; return v < PANELMIN ? PANEL : v; }
- (void)panelTo:(double)w { bool off = w < 250; if (!off) set[[self wideKey]] = @(round(fmax(PANELMIN, w))); if (off != [set[@"panelOff"] boolValue]) { set[@"panelOff"] = @(off); tock(); } [self arrange]; [self saveSoon]; }
- (void)panelSwitch {      // the picture keeps its size, the window gets smaller or bigger
    bool off = ![set[@"panelOff"] boolValue]; set[@"panelOff"] = @(off); NSRect f = win.frame; if (!(win.styleMask & NSWindowStyleMaskFullScreen)) { f.size.width = off ? screen.frame.size.width : f.size.width + [self panelWide]; [win setFrame:f display:YES animate:NO]; [self keepFrame]; } [self arrange]; [self saveSoon];
}
- (void)gripped:(double)dx start:(bool)start { if (start) { gripFrom = panel.hidden ? 0 : panel.frame.size.width; return; } [self panelTo:gripFrom - dx]; }

- (void)showPage:(int)p param:(NSString *)key {
    if (p < 0) p = page; bool newPage = p != page; if (editing) { [self nameDone:YES]; editing = 0; editHint.hidden = YES; } if (camTimer) [camTimer fire]; if (p == 0 && key && [[self pageModes:0] containsObject:key]) param = key; page = p; tabs.index = p; set[@"page"] = @(p); set[@"param"] = param; [self saveSoon];
    NSArray *mine = [self pageModes:p]; for (NSString *k in modes) modes[k].hidden = ![mine containsObject:k];
    if (p == 0) for (NSString *k in mine) modes[k].on = [k isEqual:param]; reel.hidden = p != 0; number.hidden = YES; strip.hidden = p != 0 || ![param isEqual:@"focus"]; rule.hidden = p != 0 || !strip.hidden; folderStrip.hidden = strength.hidden = p != 2; list.hidden = p == 0; numbers.hidden = p != 4; if (p != 1) peekOn = false;
    if (newPage) rollK = p ? 1 : 0; if (p == 0) [self loadParam]; else { wheel.hidden = minus.hidden = plus.hidden = YES; [self arrange]; if (p == 1) [self showGroup:group]; if (p == 2) [self followLUT]; if (p == 3) [self fillLooks]; if (p == 4) [self fillAdjusters]; }
    [self pageTitle]; if (p == 0 && newPage) [wheel rollIn];
}
- (void)showGroup:(int)g { group = g; set[@"group"] = @(g); [self saveSoon]; for (int i = 0; i < 4; i++) modes[[NSString stringWithFormat:@"g%d", i]].on = i == g; [self pageTitle]; if (g == 0) [self fillLight]; else [self fillSlides:[self knobsOf:g] small:false]; }

// ---- the Light page
- (void)fillLight {
    __weak App *me = self; slides = [NSMutableArray new];
    if (!light) {
        light = [Board new]; card = [CurveCard new]; turns = [NSMutableArray new]; ready = [NSMutableArray new]; [light addSubview:card];
        card.began = ^{ [me touchedLight]; }; card.moved = ^(bool done) { App *s = me; if (!s) return; s->curves = [s->card curves]; [s curveChanged]; };
        for (NSString *key in [self knobsOf:0]) {
            const Knob &k = [self knob:key]; const Knob *kp = &k; Turn *t = [Turn new]; t.key = key; t.name = k.title; t.lo = k.lo; t.hi = k.hi; t.def = k.def; t.step = k.step; t.show = ^NSString *(double v) { return knobText(*kp, v); }; t.toolTip = @"Pull up or down. Double-click = back to normal"; t.began = ^{ [me touchedLight]; }; t.moved = ^(double v) { [me knob:key to:v]; }; [light addSubview:t]; [turns addObject:t]; }
        NSArray *names = @[@"Neutral", @"Soft Film", @"Punchy"]; for (int i = 0; i < 3; i++) { Shot *s = [Shot new]; s.name = names[i]; s.act = ^{ [me takeReady:i]; }; [light addSubview:s]; [ready addObject:s]; }
        autoBtn = [Shot new]; autoBtn.name = @"Auto"; autoBtn.icon = @"wand"; autoBtn.toolTip = @"Finds black and white in the picture you see now"; autoBtn.act = ^{ [me autoLight]; }; resetBtn = [Shot new]; resetBtn.act = ^{ [me resetLight]; }; [light addSubview:autoBtn]; [light addSubview:resetBtn];
    }
    list.documentView = light; [self showLight]; [self arrange]; [light scrollPoint:NSZeroPoint];
}
- (void)showLight { if (!light) return; [card setCurves:curves]; for (Turn *t in turns) t.value = [set[t.key] doubleValue]; for (int i = 0; i < 3; i++) ready[i].on = same(curves, curveNamed(i)); resetBtn.name = before ? @"Undo" : @"Reset"; resetBtn.icon = before ? @"undo" : @"refresh"; }
- (void)touchedLight { if (before) { before = nil; [self showLight]; } }      // something was changed by hand: the button is Reset again
- (void)curveChanged { set[@"curve"] = curveSave(curves); [self applyKnobs]; [self saveSoon]; [self drawModes]; [self showLight]; }
- (void)keepLight { NSMutableDictionary *d = [NSMutableDictionary new]; for (NSString *k in [self knobsOf:0]) d[k] = set[k]; d[@"curve"] = curveSave(curves); before = d; }      // for Undo
- (void)takeReady:(int)i { Curves c = curveNamed(i); if (same(c, curves)) return; [self keepLight]; curves = c; [self curveChanged]; }
- (void)resetLight {
    if (before) { NSDictionary *d = before; before = nil; [set addEntriesFromDictionary:d]; curves = curveRead(d[@"curve"]); } else { bool any = !straight(curves); for (NSString *k in [self knobsOf:0]) any |= !isNormal([self knob:k], [set[k] doubleValue]); if (!any) return; [self keepLight]; for (NSString *k in [self knobsOf:0]) set[k] = @([self knob:k].def); curves = Curves(); }
    [self curveChanged];
}
- (void)autoLight {      // darkest part to black, brightest part to white, the middle a little towards the middle. Gentle on purpose: a dark room stays dark
    if (peekPix.empty()) return; Graph g = peekGraph; double x0 = fmin(.10, fmax(0, g.dark - .01)), x1 = fmin(1, fmax(.70, g.bright + .02)), m = fmin(x1 - .2, fmax(x0 + .1, (double)g.mid)), y = (m - x0) / (x1 - x0), up = fmin(.07, fmax(-.07, (.36 - y) * .4)) * fmin(1, y / .3);
    [self keepLight]; curves = Curves(); curves.c[0] = {{x0, .01}, {m, fmin(.95, fmax(.05, y + up))}, {x1, .985}}; [self curveChanged];
}
- (void)drawShots { if (!light || peekPix.empty()) return; shotsAt = now(); peekTurn = screen.turn; for (int i = 0; i < 3; i++) ready[i].pic = shotImage(peekPix, W / PEEK, H / PEEK, peekTurn, curveNamed(i)); }
- (void)arrangeLight:(CGFloat)lw height:(CGFloat)lh {      // always fits without scrolling. Tall window: 3 + 2 big knobs. Lower: 5 small ones in a row. Low (16:9): the small pictures stand next to the curve, so the curve keeps its height
    const bool tall = lh > 560, side = lh < 436; const CGFloat x = 12, w = lw - 24, cw = tall ? floor(w / 3) : floor(w / 5), sh = tall ? 90 : 64, gap = tall ? 16 : side ? 10 : 9, kh = tall ? fmin(round((cw - 8) * .9) + 21, fmax(112, (lh - 260 - sh - 40) / 2)) : fmin(94, round((cw - 6) * .9) + 21), all = tall ? 2 * kh + 6 : kh;
    const CGFloat ch = side ? lh - all - gap - 2 : fmin(tall ? 440 : 400, lh - all - sh - 2 * gap - 2), rc = side ? round(fmin(150, fmax(108, w * .32))) : 0; card.frame = NSMakeRect(x, 0, side ? w - rc - 8 : w, ch); [card setNeedsDisplay:YES];
    CGFloat y = ch + gap; for (NSUInteger i = 0; i < turns.count; i++) { if (tall) turns[i].frame = i < 3 ? NSMakeRect(x + i * cw + 2, y, cw - 4, kh) : NSMakeRect(x + w / 2 + ((int)i - 4) * cw + 2, y + kh + 6, cw - 4, kh); else turns[i].frame = NSMakeRect(x + i * cw + 1, y, cw - 2, kh); }
    for (Shot *s in ready) s.inside = side; autoBtn.inside = resetBtn.inside = side; y += all + gap;
    if (side) { const CGFloat rx = x + w - rc, bh = 50, ph = (ch - bh - 3 * 4) / 3; for (int i = 0; i < 3; i++) ready[i].frame = NSMakeRect(rx, round(i * (ph + 4)), rc + 2, round(ph)); autoBtn.frame = NSMakeRect(rx, ch - bh, rc / 2, bh); resetBtn.frame = NSMakeRect(rx + rc / 2 + 2, ch - bh, rc / 2, bh); }
    else { const CGFloat bw = 54, pw = floor((w - 2 * bw - 34) / 3); for (int i = 0; i < 3; i++) ready[i].frame = NSMakeRect(x - 2 + i * (pw + 6), y, pw, sh); resetBtn.frame = NSMakeRect(x + w - bw + 2, y, bw, sh); autoBtn.frame = NSMakeRect(x + w - 2 * bw - 4, y, bw, sh); }
    light.frame = NSMakeRect(0, 0, lw, lh);
}

// ---- sliders
- (Slide *)slide:(NSString *)key {
    const Knob &k = [self knob:key]; Slide *s = [Slide new]; s.name = k.title; s.lo = k.lo; s.hi = k.hi; s.def = k.def; s.step = k.step; s.key = key; const Knob *kp = &k; s.show = ^NSString *(double v) { return knobText(*kp, v); }; s.toolTip = @"Double-click = back to normal"; s.both = k.lo < 0 || [key isEqual:@"contrast"];
    if ([key isEqual:@"kelvin"]) s.rail = @[rgb(0x2D82FF), rgb(0xE8E4DE), rgb(0xFF962D)]; if ([key isEqual:@"tint"]) s.rail = @[rgb(0x32CD5F), rgb(0xE4E2E4), rgb(0xFF5FAA)]; if ([key isEqual:@"sat"]) s.rail = @[rgb(0x8A8A8A), rgb(0xD98A5A), rgb(0xFF5A2D)]; if ([key isEqual:@"hue"]) s.rail = @[rgb(0xFF5FAA), rgb(0xFF962D), rgb(0xA8D13A)]; if ([key isEqual:@"glow"]) s.fill = rgb(0xFF6A2D);
    __weak App *me = self; s.moved = ^(double v) { [me knob:key to:v]; }; s.value = [set[key] doubleValue]; return s;
}
- (void)knob:(NSString *)key to:(double)v { set[key] = @(v); [self applyKnobs]; [self saveSoon]; [self drawModes]; }
- (void)fillSlides:(NSArray<NSString *> *)keys small:(bool)small {
    Board *b = [Board new]; slides = [NSMutableArray new]; for (NSString *k in keys) { Slide *s = [self slide:k]; s.small = small; [b addSubview:s]; [slides addObject:s]; } list.documentView = b; [self arrange];
}
- (void)fillAdjusters {      // the SLIDER lines of the code; the last row makes a new one
    Board *b = [Board new]; slides = [NSMutableArray new]; __weak App *me = self;
    for (auto &a : adj) {
        Slide *s = [Slide new]; NSString *key = a.key; s.key = key; s.name = a.title; s.lo = a.lo; s.hi = a.hi; s.def = a.def; s.step = a.step; s.small = true; s.toolTip = a.tip.length ? a.tip : nil; int dec = 0; for (double q = a.step; dec < 4 && fabs(q - round(q)) > 1e-6; q *= 10) dec++; NSString *f = [NSString stringWithFormat:@"%%.%df", dec];
        s.show = ^NSString *(double v) { return [NSString stringWithFormat:f, v]; }; s.moved = ^(double v) { [me knob:key to:v]; }; s.code = ^{ [me editCode:key]; }; s.value = [set[key] doubleValue]; [b addSubview:s]; [slides addObject:s];
    }
    Tap *t = [Tap look:T_ROW icon:@"plus" title:@"New slider" act:^{ [me editCode:nil]; App *s = me; if (s) [s->codeBox addSlider]; }]; t.identifier = @"new"; [b addSubview:t]; list.documentView = b; [self arrange];
}
- (void)arrange {
    if (!panel || page < 0) return; const CGFloat W0 = root.bounds.size.width, H0 = root.bounds.size.height, pad = 24; bool off = [set[@"panelOff"] boolValue]; const CGFloat pw = off ? 0 : fmin([self panelWide], W0 - FEEDMIN), fw = W0 - pw;
    screen.frame = shade.frame = NSMakeRect(0, 0, fw, H0); panel.hidden = off; panelBtn.on = !off; grip.frame = off ? NSMakeRect(fw - 14, H0 / 2 - 60, 14, 120) : NSMakeRect(fw - 7, 0, 14, H0);
    panelBtn.frame = NSMakeRect(fw - 16 - 40, 14, 40, 40); photoBtn.frame = NSMakeRect(fw - 16 - 86, 14, 40, 40); turnBtn.frame = NSMakeRect(fw - 16 - 132, 14, 40, 40); gridBtn.frame = NSMakeRect(fw - 16 - 40, H0 - 54, 40, 40); eyeBtn.frame = NSMakeRect(fw - 16 - 86, H0 - 54, 40, 40); [shape setFrameOrigin:NSMakePoint(16, H0 - 52)];
    [self placeHead]; if (off) return;
    panel.frame = NSMakeRect(fw, 0, pw, H0); const CGFloat Wp = pw, Hp = H0; [CATransaction begin]; [CATransaction setDisableActions:YES]; glassy.frame = CGRectMake(0, 0, Wp, Hp); [CATransaction commit];
    [tabs setFrameOrigin:NSMakePoint(floor((Wp - tabs.frame.size.width) / 2), 16)]; pageName.frame = NSMakeRect(pad, 84, Wp - 2 * pad, 20); pageState.frame = NSMakeRect(pad, 104, Wp - 2 * pad, 32);
    // ring buttons in one row at the bottom
    NSArray *ms = [self pageModes:page]; const NSInteger col = ms.count > 5 ? 3 : MAX((NSInteger)4, (NSInteger)ms.count); const CGFloat cw = floor((Wp - 24) / col), ch = 102; NSInteger rows = (ms.count + col - 1) / col; CGFloat top = Hp - 14 - rows * ch; for (NSUInteger i = 0; i < ms.count; i++) modes[ms[i]].frame = NSMakeRect(12 + (i % col) * cw, top + (i / col) * ch, cw, ch);
    // the wheel: 73 % of the window height is always filled by the ring, in 9:16 and in 16:9; in the tall window the circle is bigger, and ticks and rim grow with it
    const CGFloat sy = top - 56, cy = (142 + top - 116) / 2, half = Hp * .364, show = fmin(half * .554, Wp * .385), R = (half * half + show * show) / (2 * show), air = ceil(R * .46); wheel.show = show; wheel.radius = R; wheel.frame = NSMakeRect(Wp - show - air, cy - R - air, show + air, 2 * (R + air)); wheel.needsLayout = YES;
    double dy = sy + 24 - cy, in = fabs(dy) < R + 14 ? fmax(0, sqrt((R + 14) * (R + 14) - dy * dy) - (R - show)) : 0; strip.frame = NSMakeRect(pad, sy, Wp - pad - 10 - in, 46);
    CGFloat ly = 152, lh = top - 164; if (page == 4) { numbers.frame = NSMakeRect(pad, 146, Wp - 2 * pad, 86); ly = 244; lh = top - 254; } if (page == 2 && editing) { editHint.frame = NSMakeRect(pad, 143, Wp - 2 * pad, 20); ly = 176; lh = top - 12 - ly; } else if (page == 2) { folderStrip.frame = NSMakeRect(pad, 146, Wp - pad - 20, 38); ly = 190; strength.frame = NSMakeRect(pad, top - 90, Wp - 2 * pad, 76); lh = top - 90 - 12 - ly; }
    list.frame = NSMakeRect(12, ly, Wp - 24, lh); CGFloat lw = Wp - 24;
    peekOn = page == 1 && group == 0; if (peekOn && light) [self arrangeLight:lw height:lh];
    else if (page == 1 || page == 4) {      // five rows always fit; the first slider is always at the same height
        CGFloat row = floor(page == 4 ? fmin(72, fmax(60, (lh - 60) / fmax(1, slides.count))) : fmin(108, fmax(72, lh / 5))), y = 0; for (Slide *s in slides) { s.frame = NSMakeRect(12, y, lw - 24, row - (row > 80 ? 10 : 7)); y += row; } for (NSView *v in list.documentView.subviews) if ([v.identifier isEqual:@"new"]) { v.frame = NSMakeRect(12, y, lw - 24, 44); y += 56; } list.documentView.frame = NSMakeRect(0, 0, lw, fmax(y, page == 4 ? y : lh)); }
    else { for (NSView *v in list.documentView.subviews) [v setFrameSize:NSMakeSize(lw - 12, v.frame.size.height)]; NSRect d = list.documentView.frame; d.size.width = lw; list.documentView.frame = d; }
    if (page) { [self drawModes]; return; }
    // eyebrow, number, one grey sentence, - and +: the middle of the - + buttons sits just under the middle of the wheel
    const CGFloat by = top - 108, ry = 142; numWide = Wp - pad - show - 16; numMax = fmin(140, fmax(84, (Hp - 108) * .176)); eyeY = by; reel.frame = NSMakeRect(0, ry, Wp - show - 4, by - 8 - ry); reel.mid = cy - ry; reel.left = getenv("RAWCAM_CENTER") ? 0 : pad + 2; reel.big = numMax * .76; reel.band = Wp - show; reel.needsDisplay = YES;
    minus.frame = NSMakeRect(pad, by, 48, 48); plus.frame = NSMakeRect(pad + 60, by, 48, 48); rule.frame = NSMakeRect(pad + 2, top - 30, 15, 2); [self drawNumber];
}

// ---- the value under the wheel
- (bool)warm { return [param isEqual:@"kelvin"]; }
- (void)loadParam { wheel.asleep = false; camTimer = nil; [self sizes]; wheel.pos = [self posNow]; [self syncStrip]; [self dialOnOff]; [self arrange]; }
- (void)dialOnOff { bool off = page != 0; if (wheel.hidden == off && minus.hidden == off) return; wheel.hidden = minus.hidden = plus.hidden = off; [self arrange]; if (!off) [wheel rollIn]; }      // auto focus needs no wheel
- (void)sizes {      // the wheel takes the scale of the picked value
    int cam = [self camOf:param]; if (cam == FOCUS) { NSMutableArray *a = [NSMutableArray new]; for (int i = 0; i <= 100; i++) [a addObject:[NSString stringWithFormat:@"%d", i]]; reel.items = a; strip.items = @[@"AUTO", @"MANUAL"]; strip.dot = [self manualFocus]; wheel.count = 4000; wheel.degPer = 4; focusAt = 2000; shownOptions.clear(); }
    else if (cam >= 0) {
        std::vector<int64_t> o = [self options:cam]; shownOptions = o; NSMutableArray *a = [NSMutableArray new]; NSInteger dotAt = -1; for (size_t i = 0; i < o.size(); i++) { [a addObject:camText(cam, o[i])]; if ((cam == ISO && o[i] == 500) || (cam == SHUTTER && o[i] == (1 << 16 | 60))) dotAt = i; }
        reel.items = a; strip.dot = dotAt; wheel.count = o.size() ? o.size() - 1 : 0; wheel.degPer = 360.0 / 200 * 5;
    } else { const Knob &k = [self knob:param]; shownOptions.clear(); NSMutableArray *a = [NSMutableArray new]; for (double v = k.lo; v <= k.hi + 1; v += k.step) { shownOptions.push_back(llround(v)); [a addObject:knobText(k, v)]; } reel.items = a; strip.dot = lround((k.def - k.lo) / k.step); wheel.count = a.count - 1; wheel.degPer = 360.0 / 200 * 2.5; }
    wheel.fling = cam == FOCUS ? 0 : fmax(6, wheel.count * .25);
}
- (double)posNow {
    int cam = [self camOf:param]; if (cam == FOCUS) return 2000; if (cam >= 0) { int64_t v = [self camValue:cam]; for (size_t i = 0; i < shownOptions.size(); i++) if (shownOptions[i] == v) return i; return 0; }
    const Knob &k = [self knob:param]; return ([set[param] doubleValue] - k.lo) / k.step;
}
- (void)syncStrip { int cam = [self camOf:param]; if (cam == FOCUS) { if (!strip.busy) strip.pos = [self manualFocus]; strip.dot = [self manualFocus]; reel.pos = fmax(0, camNow[FOCUSPOS].load()); } else reel.pos = wheel.pos; }
- (void)dialled:(double)p done:(bool)done {      // the wheel was turned
    int cam = [self camOf:param]; touched = now();
    if (cam == FOCUS) { double d = p - focusAt; if (![self manualFocus]) { if (fabs(p - 2000) > 1) camWant[FOCUS] = 1; } int st = (int)trunc(d); if (st) { focusMove += st; focusAt += st; } if (done) { focusAt = 2000; wheel.pos = 2000; } [self drawNumber]; return; }
    [self syncStrip]; if (cam >= 0) [self camSoon]; else [self warmTo:p]; [self drawNumber];
}
- (void)stripped:(double)p done:(bool)done {     // the strip was scrolled
    touched = now();
    int cam = [self camOf:param]; if (cam == FOCUS) { if (done && camNow[FOCUS] >= 0) camWant[FOCUS] = lround(p) ? 1 : 32772; } else { wheel.pos = p; if (cam >= 0) [self camSoon]; else [self warmTo:p]; } [self drawNumber];
}
- (void)warmTo:(double)p { const Knob &k = [self knob:param]; set[param] = @(k.lo + p * k.step); [self applyKnobs]; [self saveSoon]; }
- (void)step:(int)d { if ([self camOf:param] == FOCUS) { if (![self manualFocus]) return; focusMove += d; touched = now(); return; } [wheel glideTo:round(wheel.pos) + d tell:true]; }
- (void)camSoon {       // sent once the wheel rests, like the thermostat (450 ms)
    [camTimer invalidate]; NSString *key = param; __weak App *me = self; camTimer = [NSTimer scheduledTimerWithTimeInterval:.45 repeats:NO block:^(NSTimer *t) {
        App *s = me; if (!s) return; s->camTimer = nil; int cam = [s camOf:key]; long i = lround(s->wheel.pos); if (cam < 0 || camNow[cam] < 0 || i < 0 || i >= (long)s->shownOptions.size()) return; if (s->shownOptions[i] != camNow[cam]) camWant[cam] = s->shownOptions[i]; else camWant[cam] = -1; [s drawNumber]; }];
}
- (RGB)colourNow {
    int cam = [self camOf:param]; double n = fmax(1, wheel.count), t = wheel.pos / n;
    if (cam < 0) { double v = ([set[param] doubleValue] - 5200) / 3000; RGB mid = {238, 232, 226}; return v < 0 ? mixc(mid, {45, 130, 255}, -v * 1.35) : mixc(mid, {255, 140, 35}, v * 1.1); }      // the colour the picture moves to
    return cam == FOCUS ? okieScale(.4) : cam == ISO ? okieScale(t) : okieScale(.62 * (1 - t));      // more light = warmer; red is kept for noise
}
- (NSString *)wordsNow {
    int cam = [self camOf:param]; long i = lround(wheel.pos); if (cam == FOCUS && camNow[FOCUS] >= 0) return [self manualFocus] ? @"0 is near, 100 is far" : @"The camera focuses";
    if (cam < 0) { const Knob &k = [self knob:param]; double v = [set[param] doubleValue]; return isNormal(k, v) ? @"Normal" : v < k.def ? @"Cooler" : @"Warmer"; }
    if (camNow[cam] < 0) return @"Waiting for the camera"; if (i < 0 || i >= (long)shownOptions.size()) return @""; int64_t v = shownOptions[i], b = v & 0xFFFF;
    if (cam == ISO) return v >= 0xFFFFFF ? @"Camera decides" : v <= 800 ? @"Clean" : v <= 2500 ? @"Some grain" : @"Very grainy";
    if (cam == SHUTTER) return b < 30 ? @"Too slow, picture lags" : b < 60 ? @"Bright, soft movement" : b <= 60 ? @"Most light for live" : b <= 200 ? @"Sharp movement" : @"Very sharp, darker";
    return v <= 200 ? @"Most light" : v <= 400 ? @"Less light" : @"Dark, all in focus";
}
- (void)drawNumber {
    if (page) return;
    int cam = [self camOf:param]; RGB c = [self colourNow]; c = mixc(c, {150, 142, 136}, .38); long i = lround(wheel.pos), ir = lround(wheel.pos * rollK);
    NSString *title = cam < 0 ? @"Warmth" : cam == ISO ? @"ISO" : cam == SHUTTER ? @"Shutter" : cam == FSTOP ? @"F-stop" : @"Focus"; int64_t v = cam == FOCUS ? [self camValue:FOCUS] : i >= 0 && i < (long)shownOptions.size() ? shownOptions[i] : -1;
    NSString *big = cam < 0 ? [NSString stringWithFormat:@"%.0f", round([set[param] doubleValue] * rollK / 100) * 100] : cam == FOCUS && [self manualFocus] && camNow[FOCUSPOS] >= 0 ? [NSString stringWithFormat:@"%lld", camNow[FOCUSPOS].load()] : camText(cam, cam != FOCUS && rollK < 1 && ir < (long)shownOptions.size() ? shownOptions[ir] : v); wheel.asleep = cam >= 0 && camNow[cam] < 0; const bool none = [big isEqual:@"–"]; if (none) big = @"Off";
    
    // big, but never into the wheel: the size only changes when the number gets longer or shorter
    NSString *wide = [big stringByReplacingOccurrencesOfString:@"[0-9]" withString:@"0" options:NSRegularExpressionSearch range:NSMakeRange(0, big.length)]; CGFloat w100 = [wide sizeWithAttributes:@{NSFontAttributeName: sora(800, 100), NSKernAttributeName: @(-3)}].width, size = floor(fmin(big.length > 2 ? numMax * .76 : numMax, numWide / fmax(1, w100) * 100));
const bool af = cam == FOCUS && ![self manualFocus]; reel.middle = none ? @"Off" : af ? @"Auto" : nil; reel.dim = none || af ? .6 : 0; if (cam == FOCUS) wheel.asleep = af; minus.alphaValue = plus.alphaValue = none || af ? .35 : 1; reel.tint = c.ns();
    [self set:eyebrow text:title.uppercaseString font:manrope(700, 15) color:white(.45) kern:1]; [self set:state text:[self wordsNow] font:manrope(600, 15) color:white(.45) kern:0]; [self set:number text:big font:sora(800, size) color:wheel.asleep ? white(.3) : rgb(0xF6F5F7) kern:-size * .03];
    [reel placeNotes]; [wheel tint:c gain:1]; accent = c.ns(); [self pageTitle]; [self drawModes];
}
- (void)pageTitle {      // who and how: SONY ZV-E10 / Live in OBS
    NSString *a, *b; NSColor *c = page == 0 && accent ? accent : OKIEBLUE;
    if (page == 0) { a = @"Sony ZV-E10"; b = liveText ?: @""; if (liveBad) c = rgb(0xE0964F); } else if (page == 1) { a = @"Picture"; b = @[@"Light", @"Color", @"Noise", @"Glow"][group]; }
    else if (page == 2 && editing) { a = @"LUT"; b = editing == 1 ? @"Edit folders" : [self nameOf:editId]; } else if (page == 2) { a = @"LUT"; b = ![set[@"lut"] length] ? @"None yet" : [set[@"lutOn"] boolValue] ? [self tidy:[set[@"lut"] lastPathComponent].stringByDeletingPathExtension] : @"Off"; } else if (page == 3) { a = @"Looks"; b = @"Your saved pictures"; } else { a = @"Developer"; b = liveText ?: @""; }
    [self set:pageName text:a.uppercaseString font:manrope(700, 14) color:white(.7) kern:2.4]; [self set:pageState text:b font:manrope(700, 23) color:c kern:0];
}
- (void)drawModes {
    if (page == 0) for (NSString *key in [self pageModes:0]) modes[key].accent = accent;
    if (page == 1) {      // a small dot = something in this group is not on normal
        for (int g = 0; g < 4; g++) { bool any = false; for (NSString *k in [self knobsOf:g]) any |= !isNormal([self knob:k], [set[k] doubleValue]); if (g == 0) any |= !straight(curves); Tap *t = modes[[NSString stringWithFormat:@"g%d", g]]; t.dot = any; } }
    if (page == 2) { modes[@"lutOn"].on = [set[@"lutOn"] boolValue]; modes[@"lutOn"].title = modes[@"lutOn"].on ? @"LUT on" : @"LUT off"; modes[@"base"].title = [set[@"normal"] boolValue] ? @"For normal" : @"For LOG"; modes[@"mine"].on = [[set[@"lut"] stringByExpandingTildeInPath] isEqual:[self mine].stringByExpandingTildeInPath] && [self mine].length; }
    if (page == 2 && editing) { modes[@"resetPlan"].title = planBefore ? @"Undo" : @"Reset"; modes[@"resetPlan"].icon = planBefore ? @"undo" : @"refresh"; modes[@"resetPlan"].needsDisplay = YES; modes[@"drop"].title = pickedLuts.count ? [NSString stringWithFormat:@"Remove %lu", pickedLuts.count] : @"Remove folder"; modes[@"move"].title = pickedLuts.count ? [NSString stringWithFormat:@"Move %lu", pickedLuts.count] : @"Move to"; modes[@"move"].alphaValue = pickedLuts.count ? 1 : .4; }
    if (page == 4) { modes[@"record"].on = recLeft > 0; modes[@"record"].title = recLeft > 0 ? [NSString stringWithFormat:@"%d s", recLeft / 30 + 1] : @"Record"; }
}

// ---- LUTs: folders in the strip, names in a list
- (NSString *)groupOf:(NSString *)p {      // the folder a LUT is shown in: its folder on the disk, without the parts that say nothing
    NSString *dir = p.stringByDeletingLastPathComponent, *root = nil; for (NSString *r in [self lutRoots]) if (([dir isEqual:r] || [dir hasPrefix:[r stringByAppendingString:@"/"]]) && r.length > root.length) root = r;
    NSString *g = root ? [dir substringFromIndex:root.length] : [@"/" stringByAppendingString:dir.lastPathComponent]; for (NSString *cut in @[@"/Main/LUTs", @"/LUTs Files", @"/LUTs"]) g = [g stringByReplacingOccurrencesOfString:cut withString:@""];
    if ([g hasPrefix:@"/Packs/"]) g = [g substringFromIndex:7]; else if ([g hasPrefix:@"/"]) g = [g substringFromIndex:1]; if (!g.length) g = root.lastPathComponent ?: @"LUTs";
    NSDictionary *names = [self rule:@"names" as:NSDictionary.class]; for (NSString *k in names) if ([names[k] isKindOfClass:NSString.class] && ([k hasSuffix:@"*"] ? [g hasPrefix:[k substringToIndex:k.length - 1]] : [g isEqual:k])) return names[k];
    return [g isEqual:@"luts"] ? @"LUTs" : [g stringByReplacingOccurrencesOfString:@"/" withString:@" · "];
}
- (NSString *)tidy:(NSString *)n {      // file and folder names as words: no underscores, no shop numbers
    n = [n stringByReplacingOccurrencesOfString:@"[_ ]*source[_ ]*[0-9]+" withString:@"" options:NSRegularExpressionSearch | NSCaseInsensitiveSearch range:NSMakeRange(0, n.length)]; n = [n stringByReplacingOccurrencesOfString:@"_" withString:@" "];
    return [n stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]; }
- (NSMutableArray *)favs {      // the LUTs with a star, in the order they got it. A file that is gone is left out, but kept in the settings (a disk may be away)
    NSMutableArray *a = [NSMutableArray new]; if ([set[@"favLuts"] isKindOfClass:NSArray.class]) for (id p in set[@"favLuts"]) if ([p isKindOfClass:NSString.class]) { NSString *f = [p stringByExpandingTildeInPath]; if (![a containsObject:f] && [NSFileManager.defaultManager fileExistsAtPath:f]) [a addObject:f]; } return a;
}
- (void)starLUT:(NSString *)p {
    NSString *f = p.stringByExpandingTildeInPath; NSMutableArray *a = [NSMutableArray new]; bool had = false; if ([set[@"favLuts"] isKindOfClass:NSArray.class]) for (id q in set[@"favLuts"]) if ([q isKindOfClass:NSString.class]) { if ([[q stringByExpandingTildeInPath] isEqual:f]) had = true; else [a addObject:q]; }
    if (!had) [a addObject:f.stringByAbbreviatingWithTildeInPath]; set[@"favLuts"] = a; groups[FAVS] = [self favs]; [self saveSoon]; if (page != 2) return;
    if (editing) { [self fillEdit]; return; }
    if ([[self folderNow] isEqual:FAVS]) { NSPoint at = list.contentView.bounds.origin; [self showFolder:folderAt]; NSView *d = list.documentView; at.y = fmin(at.y, fmax(0, d.frame.size.height - list.contentView.bounds.size.height)); [d scrollPoint:at]; } else for (Tap *t in list.documentView.subviews) if ([t isKindOfClass:Tap.class] && [t.identifier isEqual:f]) t.star = had ? 1 : 2;
}
// The files stay where they are on the disk. What he changes here is only kept as a plan in the settings: "lutPlan" = [{id, name, hidden, luts}], in the order of the list.
// id = the folder on the disk, "Favorites", or "own:..." for a folder he made. "luts" is only there when he sorted that folder or moved something into it
- (NSArray<NSMutableDictionary *> *)readPlan {
    NSMutableArray *a = [NSMutableArray new]; NSMutableSet *seen = [NSMutableSet new]; if ([set[@"lutPlan"] isKindOfClass:NSArray.class]) for (NSDictionary *d in set[@"lutPlan"]) {
        if (![d isKindOfClass:NSDictionary.class] || ![d[@"id"] isKindOfClass:NSString.class] || [seen containsObject:d[@"id"]]) continue; [seen addObject:d[@"id"]]; NSMutableDictionary *e = [@{@"id": d[@"id"]} mutableCopy];
        if ([d[@"name"] isKindOfClass:NSString.class] && [d[@"name"] length]) e[@"name"] = d[@"name"]; if ([d[@"hidden"] isKindOfClass:NSNumber.class] && [d[@"hidden"] boolValue] && ![d[@"id"] isEqual:FAVS]) e[@"hidden"] = @YES; if ([d[@"removed"] isKindOfClass:NSNumber.class] && [d[@"removed"] boolValue] && ![d[@"id"] isEqual:FAVS]) e[@"removed"] = @YES;
        if ([d[@"luts"] isKindOfClass:NSArray.class]) { NSMutableArray *l = [NSMutableArray new]; for (id p in d[@"luts"]) if ([p isKindOfClass:NSString.class] && ![l containsObject:p]) [l addObject:p]; e[@"luts"] = l; } [a addObject:e]; }
    return a;
}
- (void)findFolders {
    NSMutableDictionary<NSString *, NSMutableArray *> *disk = [NSMutableDictionary new]; NSMutableArray *order = [NSMutableArray new]; homeOf = [NSMutableDictionary new]; called = [NSMutableDictionary new]; hiddenOnes = [NSMutableSet new]; groups = [NSMutableDictionary new]; binLuts = [NSMutableArray new]; binFolders = [NSMutableArray new]; binned = [NSMutableDictionary new];
    for (NSString *p in lutFiles) { NSString *g = [self groupOf:p]; if ([g isEqual:FAVS] || [g isEqual:BIN] || [g hasPrefix:@"own:"]) g = [g stringByAppendingString:@" (folder)"]; if (!disk[g]) { disk[g] = [NSMutableArray new]; [order addObject:g]; } [disk[g] addObject:p]; homeOf[p] = g; }
    NSArray *plan = [self readPlan]; NSMutableSet *placed = [NSMutableSet new]; NSMutableArray *names = [NSMutableArray new]; bool fav = false;
    for (NSDictionary *d in plan) { NSMutableArray *l = [NSMutableArray new]; for (NSString *q in d[@"luts"]) { NSString *f = q.stringByExpandingTildeInPath; if ([placed containsObject:f]) continue; [placed addObject:f]; if (homeOf[f] || [NSFileManager.defaultManager fileExistsAtPath:f]) [l addObject:f]; } groups[d[@"id"]] = l; }
    for (NSDictionary *d in plan) {
        NSString *k = d[@"id"]; if ([k isEqual:BIN]) { binLuts = groups[k]; [groups removeObjectForKey:k]; continue; } if ([k isEqual:FAVS]) { fav = true; [names addObject:k]; continue; } for (NSString *p in disk[k]) if (![placed containsObject:p]) [groups[k] addObject:p];
        if (!disk[k] && ![k hasPrefix:@"own:"] && !groups[k].count) { [groups removeObjectForKey:k]; continue; }      // a pack that is not there now: not shown, but it stays in the plan
        if (d[@"name"]) called[k] = d[@"name"]; if (d[@"removed"]) { if (groups[k].count) { [binFolders addObject:k]; } binned[k] = groups[k]; [groups removeObjectForKey:k]; continue; }
        [names addObject:k]; if (d[@"hidden"]) [hiddenOnes addObject:k];
    }
    for (NSString *k in order) if (!groups[k] && !binned[k]) { NSMutableArray *l = [NSMutableArray new]; for (NSString *p in disk[k]) if (![placed containsObject:p]) [l addObject:p]; groups[k] = l; [names addObject:k]; }      // new packs come last
    if (!fav) [names insertObject:FAVS atIndex:0]; groups[FAVS] = [self favs]; allNames = names; NSMutableArray *n = [NSMutableArray new], *u = [NSMutableArray new]; for (NSString *k in names) if (![hiddenOnes containsObject:k]) { [n addObject:k]; [u addObject:[self nameOf:k].uppercaseString]; } groupNames = n; folderStrip.items = u; if (folderAt >= (NSInteger)n.count) folderAt = 0;
}
- (NSString *)nameOf:(NSString *)k { return called[k] ?: [k isEqual:FAVS] ? FAVS : [k isEqual:BIN] ? @"Removed" : [k hasPrefix:@"own:"] ? @"New folder" : [self tidy:k]; }
- (NSString *)folderNow { return folderAt >= 0 && folderAt < (NSInteger)groupNames.count ? groupNames[folderAt] : FAVS; }
- (void)goFolder:(NSString *)k { NSUInteger i = k ? [groupNames indexOfObject:k] : NSNotFound; if (i == NSNotFound) i = MAX(0, [self folderOfLUT]); folderStrip.pos = i; [self showFolder:i]; }

// ---- edit mode: 1 = the folders, 2 = the LUTs in one folder
- (void)edit:(int)level folder:(NSString *)k {
    [self nameDone:YES]; if (page != 2) return; if (level && !editing) backTo = [self folderNow]; if (!level && editing == 2) backTo = editId; editing = level; if (level == 2) editId = k; else if (level == 1 && !k) k = editId; if (level != 2) editId = nil; [pickedLuts removeAllObjects]; hintText = nil;
    folderStrip.hidden = strength.hidden = level; editHint.hidden = !level; NSArray *mine = [self pageModes:2]; for (NSString *m in modes) modes[m].hidden = ![mine containsObject:m]; list.documentView = nil; [self arrange]; if (level) { [self fillEdit]; if (level == 1 && k) [self showItem:k]; } else [self goFolder:backTo]; [self pageTitle]; [self drawModes];
}
- (Item *)itemOf:(NSString *)k { if ([list.documentView isKindOfClass:Sorter.class]) for (Item *i in ((Sorter *)list.documentView).items) if ([i.key isEqual:k]) return i; return nil; }
- (void)showItem:(NSString *)k { Item *i = [self itemOf:k]; if (i) [list.documentView scrollRectToVisible:NSInsetRect(i.frame, 0, -88)]; }
- (void)fillEdit {
    if (!editing) return; __weak App *me = self; NSPoint at = [list.documentView isKindOfClass:Sorter.class] ? list.contentView.bounds.origin : NSZeroPoint; Sorter *s = [Sorter new]; const CGFloat w = fmax(200, list.frame.size.width - 12); const bool one = editing == 1, fav = !one && [editId isEqual:FAVS], bin = !one && [editId isEqual:BIN]; NSString *now = [set[@"lut"] stringByExpandingTildeInPath];
    NSMutableArray *rows = [NSMutableArray arrayWithArray:one ? allNames : bin ? binFolders : (NSArray *)groups[editId]]; if (bin) [rows addObjectsFromArray:binLuts]; if (one && binFolders.count + binLuts.count) [rows addObject:BIN];
    for (NSString *k in rows) {
        Item *i = [Item new]; i.key = k; i.frame = NSMakeRect(0, 0, w, ROWH);
        if (one) { i.title = [self nameOf:k]; i.sub = [NSString stringWithFormat:@"%lu", groups[k].count]; i.act = ^{ [me edit:2 folder:k]; }; if ([k isEqual:BIN]) { i.sub = [NSString stringWithFormat:@"%lu", binFolders.count + binLuts.count]; i.fixed = YES; } else if ([k isEqual:FAVS]) i.mark = M_STILLSTAR; else { i.mark = M_TRASH; i.mark2 = [hiddenOnes containsObject:k] ? M_EYEOFF : M_EYE; i.marked = ^{ [me dropFolder:k]; }; i.marked2 = ^{ [me hideFolder:k]; }; } }
        else if (bin) { const bool dir = binned[k] != nil; i.title = dir ? [self nameOf:k] : [self tidy:k.lastPathComponent.stringByDeletingPathExtension]; if (dir) i.sub = [NSString stringWithFormat:@"%lu", binned[k].count]; i.fixed = YES; i.on = [k isEqual:now]; i.mark = M_RETURN; i.marked = ^{ [me bringBack:k]; }; i.act = ^{ if (dir) [me bringBack:k]; else [me useLUT:k]; }; }
        else { i.title = [self tidy:k.lastPathComponent.stringByDeletingPathExtension]; i.on = [k isEqual:now]; i.mark = fav ? M_STAR : [pickedLuts containsObject:k] ? M_PICKED : M_OPEN; i.act = ^{ [me useLUT:k]; }; i.marked = ^{ if (fav) [me starLUT:k]; else [me pickLUT:k]; }; }
        [s.items addObject:i]; [s addSubview:i];
    }
    CGFloat y = s.items.count * ROWSTEP; if (!s.items.count) { NSTextField *t = [NSTextField wrappingLabelWithString:fav ? @"No favorites yet." : one ? @"" : @"This folder is empty. Open another folder, pick LUTs with the circle, then press Move."]; t.font = manrope(600, 14); t.textColor = DIMTEXT; t.selectable = NO; t.frame = NSMakeRect(12, 8, w - 24, 44); [s addSubview:t]; y = 60; }
    s.sorted = ^{ [me sorted]; }; s.frame = NSMakeRect(0, 0, list.frame.size.width, y); [s lay:NO]; list.documentView = s; at.y = fmin(at.y, fmax(0, y - list.contentView.bounds.size.height)); [s scrollPoint:at]; [self drawHint];
}
- (void)drawHint { [self set:editHint text:hintText ?: editing == 1 ? @"Pull a row to move it. Click it to look inside." : [editId isEqual:BIN] ? @"The arrow brings it back." : [editId isEqual:FAVS] ? @"Pull a row to move it." : @"Pick with the circle, then Move or Remove." font:manrope(600, 13) color:white(hintText ? .85 : .45) kern:0]; }
- (NSMutableArray<NSMutableDictionary *> *)planNow {      // every folder in the order he sees, ready to be changed. What is not shown (removed, or not there now) keeps its place
    NSMutableArray *a = [NSMutableArray arrayWithArray:[self readPlan]]; if (![self entry:FAVS of:a]) [a insertObject:[@{@"id": FAVS} mutableCopy] atIndex:0]; for (NSString *k in allNames) if (![self entry:k of:a]) [a addObject:[@{@"id": k} mutableCopy]]; return a;
}
- (NSMutableDictionary *)entry:(NSString *)k of:(NSArray *)plan { for (NSMutableDictionary *d in plan) if ([d[@"id"] isEqual:k]) return d; return nil; }
- (NSMutableArray *)lutsOf:(NSMutableDictionary *)e order:(NSArray *)now {      // the list as it is on the screen, and behind it the files that are not there at the moment
    NSMutableArray *a = [NSMutableArray new]; for (NSString *p in now) [a addObject:p.stringByAbbreviatingWithTildeInPath]; for (NSString *q in e[@"luts"]) if (![a containsObject:q] && !homeOf[q.stringByExpandingTildeInPath] && ![NSFileManager.defaultManager fileExistsAtPath:q.stringByExpandingTildeInPath]) [a addObject:q]; return a;
}
- (void)keepPlan:(NSArray *)plan { set[@"lutPlan"] = plan; [self saveSoon]; [self findFolders]; if (editing) [self fillEdit]; [self pageTitle]; [self drawModes]; }
- (void)markStep { planBefore = @[set[@"lutPlan"] ?: @[]]; }      // for Undo
- (void)sorted {
    Sorter *s = (Sorter *)list.documentView; if (![s isKindOfClass:Sorter.class] || [editId isEqual:BIN]) return; NSMutableArray *k = [NSMutableArray new]; for (Item *i in s.items) [k addObject:i.key]; planBefore = nil; hintText = nil;
    if (editing == 2 && [editId isEqual:FAVS]) { NSMutableArray *a = [NSMutableArray new]; for (NSString *p in k) [a addObject:p.stringByAbbreviatingWithTildeInPath]; for (id q in set[@"favLuts"]) if ([q isKindOfClass:NSString.class] && ![a containsObject:q] && ![k containsObject:[q stringByExpandingTildeInPath]]) [a addObject:q]; set[@"favLuts"] = a; [self saveSoon]; groups[FAVS] = [self favs]; [self drawModes]; [self drawHint]; return; }
    NSMutableArray *plan = [self planNow]; if (editing == 1) { [k removeObject:BIN]; NSMutableArray *a = [NSMutableArray new]; NSUInteger n = 0; for (NSMutableDictionary *d in plan) [a addObject:[k containsObject:d[@"id"]] && n < k.count ? [self entry:k[n++] of:plan] : d]; plan = a; } else { NSMutableDictionary *e = [self entry:editId of:plan]; e[@"luts"] = [self lutsOf:e order:k]; }
    set[@"lutPlan"] = plan; [self saveSoon]; [self findFolders]; [self drawModes]; [self drawHint];      // the rows are already in place: no refill, so the glide is not cut off
}
- (void)hideFolder:(NSString *)k { [self nameDone:YES]; planBefore = nil; hintText = nil; NSMutableArray *plan = [self planNow]; NSMutableDictionary *e = [self entry:k of:plan]; if (e[@"hidden"]) [e removeObjectForKey:@"hidden"]; else e[@"hidden"] = @YES; [self keepPlan:plan]; }
- (void)pickLUT:(NSString *)p { if ([pickedLuts containsObject:p]) [pickedLuts removeObject:p]; else [pickedLuts addObject:p]; hintText = nil; [self itemOf:p].mark = [pickedLuts containsObject:p] ? M_PICKED : M_OPEN; [self drawModes]; [self drawHint]; }
- (NSMutableDictionary *)freshFolder:(NSString *)name in:(NSMutableArray *)plan {      // at the top, right under Favorites if that is first
    NSMutableDictionary *e = [@{@"id": [@"own:" stringByAppendingString:NSUUID.UUID.UUIDString], @"name": name, @"luts": [NSMutableArray new]} mutableCopy]; [plan insertObject:e atIndex:plan.count && [plan[0][@"id"] isEqual:FAVS] ? 1 : 0]; return e;
}
- (void)newFolder:(id)x {
    [self nameDone:YES]; planBefore = nil; hintText = nil; NSMutableArray *plan = [self planNow]; NSString *k = [self freshFolder:@"New folder" in:plan][@"id"]; [self keepPlan:plan]; [self showItem:k]; Item *i = [self itemOf:k]; __weak App *me = self;
    [self askName:@"" in:i at:NSMakeRect(36, 4, i.frame.size.width - 84, ROWH - 8) then:^(NSString *n) { App *s = me; if (!s) return; if (n) [s call:k name:n]; else { NSMutableArray *p = [s planNow]; [p removeObject:[s entry:k of:p]]; [s keepPlan:p]; } }];
}
- (void)call:(NSString *)k name:(NSString *)n { NSMutableArray *plan = [self planNow]; NSMutableDictionary *e = [self entry:k of:plan]; if (n.length) { if ([n isEqual:[self tidy:k]]) [e removeObjectForKey:@"name"]; else e[@"name"] = n; } [self keepPlan:plan]; }
- (void)renameFolder { [self nameDone:YES]; NSString *k = editId; if (!k) return; __weak App *me = self; [self askName:[self nameOf:k] in:panel at:NSMakeRect(16, 105, panel.frame.size.width - 32, 33) then:^(NSString *n) { if (n.length) [me call:k name:n]; }]; }
- (void)askName:(NSString *)old in:(NSView *)v at:(NSRect)f then:(void (^)(NSString *))then {      // a field in the place of the name. Enter or a click elsewhere = keep, Esc = leave it
    nameBox = [[Board alloc] initWithFrame:f]; nameBox.fill = rgb(0x4A453F); nameBox.round = 11; const CGFloat z = v == panel ? 19 : 14, h = ceil(z * 1.45); nameField = [[NSTextField alloc] initWithFrame:NSMakeRect(7, ceil((f.size.height - h) / 2) + 1, f.size.width - 14, h)]; nameField.bordered = NO; nameField.drawsBackground = NO; nameField.focusRingType = NSFocusRingTypeNone; nameField.font = manrope(700, z); nameField.textColor = white(1); nameField.stringValue = old; nameField.placeholderAttributedString = [[NSAttributedString alloc] initWithString:@"Name of the folder" attributes:@{NSFontAttributeName: manrope(600, z), NSForegroundColorAttributeName: white(.4)}]; nameField.usesSingleLineMode = YES; nameField.cell.scrollable = YES; nameField.delegate = (id)self;
    [nameBox addSubview:nameField]; [v addSubview:nameBox]; named = then; [win makeFirstResponder:nameField];
}
- (void)nameDone:(bool)keep {
    if (!nameBox) return; NSString *n = [nameField.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; Board *b = nameBox; void (^t)(NSString *) = named; nameField.delegate = nil; nameBox = nil; nameField = nil; named = nil; [win makeFirstResponder:nil]; [b removeFromSuperview]; if (t) t(keep ? n : nil);
}
- (BOOL)control:(NSControl *)c textView:(NSTextView *)v doCommandBySelector:(SEL)s { if (c != nameField) return NO; if (s == @selector(insertNewline:)) { [self nameDone:YES]; return YES; } if (s == @selector(cancelOperation:)) { [self nameDone:NO]; return YES; } return NO; }
- (void)controlTextDidEndEditing:(NSNotification *)n { if (n.object == nameField) [self nameDone:YES]; }
- (void)moveMenu {
    [self nameDone:YES]; if (!pickedLuts.count) { hintText = @"First pick LUTs with the circle on the right."; [self drawHint]; return; }
    NSMenu *m = [NSMenu new]; m.autoenablesItems = NO; NSMenuItem *it = [m addItemWithTitle:@"New folder" action:@selector(movePicked:) keyEquivalent:@""]; it.target = self; [m addItem:NSMenuItem.separatorItem];
    for (NSString *k in allNames) if (![k isEqual:FAVS] && ![k isEqual:editId]) { it = [m addItemWithTitle:[self nameOf:k] action:@selector(movePicked:) keyEquivalent:@""]; it.target = self; it.representedObject = k; } NSView *b = modes[@"move"]; [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(10, 0) inView:b];
}
- (void)movePicked:(NSMenuItem *)m { [self moveTo:m.representedObject]; }
- (void)moveTo:(NSString *)to {      // nil = into a new folder
    NSMutableArray *ps = [NSMutableArray new], *qs = [NSMutableArray new]; for (NSString *p in groups[editId]) if ([pickedLuts containsObject:p]) { [ps addObject:p]; [qs addObject:p.stringByAbbreviatingWithTildeInPath]; } if (!ps.count) return; [self markStep]; NSMutableArray *plan = [self planNow]; const bool fresh = !to; if (fresh) to = [self freshFolder:@"New folder" in:plan][@"id"];
    bool allHome = true; for (NSString *p in ps) allHome &= [homeOf[p] isEqual:to]; NSMutableDictionary *e = [self entry:to of:plan]; if (!e) return; NSMutableArray *l = allHome && !e[@"luts"] ? nil : [self lutsOf:e order:groups[to]];
    for (NSMutableDictionary *d in plan) if (d[@"luts"]) { NSMutableArray *a = [NSMutableArray new]; for (NSString *q in d[@"luts"]) if (![ps containsObject:q.stringByExpandingTildeInPath]) [a addObject:q]; d[@"luts"] = a; } if (l) { [l addObjectsFromArray:qs]; e[@"luts"] = l; }
    [pickedLuts removeAllObjects]; hintText = [NSString stringWithFormat:ps.count == 1 ? @"%lu LUT moved to %@." : @"%lu LUTs moved to %@.", ps.count, fresh ? @"New folder" : [self nameOf:to]]; [self keepPlan:plan]; if (fresh) { [self edit:2 folder:to]; [self renameFolder]; nameField.stringValue = @""; }
}
- (void)take:(NSArray<NSString *> *)ps outOf:(NSArray *)plan { for (NSMutableDictionary *d in plan) if (d[@"luts"]) { NSMutableArray *a = [NSMutableArray new]; for (NSString *q in d[@"luts"]) if (![ps containsObject:q.stringByExpandingTildeInPath]) [a addObject:q]; d[@"luts"] = a; } }
- (void)dropFolder:(NSString *)k {      // out of the list, into "Removed". Never touches a file. A folder he made himself: LUTs that came from a pack go back there
    if (!k || [k isEqual:FAVS]) return; [self nameDone:NO]; NSString *n = [self nameOf:k]; const bool own = [k hasPrefix:@"own:"]; bool back = false; [self markStep]; NSArray *was = planBefore; NSMutableArray *plan = [self planNow]; NSMutableDictionary *e = [self entry:k of:plan]; if (!e) return;
    if (own) { NSMutableArray *l = [NSMutableArray new]; for (NSString *q in e[@"luts"]) if (homeOf[q.stringByExpandingTildeInPath]) back = true; else [l addObject:q]; e[@"luts"] = l; if (l.count) e[@"removed"] = @YES; else [plan removeObject:e]; } else e[@"removed"] = @YES;
    set[@"lutPlan"] = plan; [self saveSoon]; [self findFolders]; if (editing == 2) { editId = nil; [self edit:1 folder:nil]; } planBefore = was; hintText = [NSString stringWithFormat:back ? @"%@ removed, its LUTs are back." : @"%@ removed.", n]; [self fillEdit]; [self drawModes];
}
- (void)dropLuts {
    [self nameDone:YES]; NSMutableArray *ps = [NSMutableArray new]; for (NSString *p in groups[editId]) if ([pickedLuts containsObject:p]) [ps addObject:p]; if (!ps.count) return; [self markStep]; NSMutableArray *plan = [self planNow]; [self take:ps outOf:plan];
    NSMutableDictionary *e = [self entry:BIN of:plan]; if (!e) { e = [@{@"id": BIN} mutableCopy]; [plan addObject:e]; } NSMutableArray *l = [NSMutableArray arrayWithArray:e[@"luts"] ?: @[]]; for (NSString *p in ps) [l addObject:p.stringByAbbreviatingWithTildeInPath]; e[@"luts"] = l;
    [pickedLuts removeAllObjects]; hintText = [NSString stringWithFormat:ps.count == 1 ? @"%lu LUT removed." : @"%lu LUTs removed.", ps.count]; [self keepPlan:plan];
}
- (void)bringBack:(NSString *)k {
    planBefore = nil; NSMutableArray *plan = [self planNow]; NSString *n; if (binned[k]) { n = [self nameOf:k]; [[self entry:k of:plan] removeObjectForKey:@"removed"]; }
    else { n = [self tidy:k.lastPathComponent.stringByDeletingPathExtension]; [self take:@[k] outOf:plan]; if (!homeOf[k]) { NSMutableDictionary *e = [self entry:@"own:added" of:plan]; if (!e) { e = [self freshFolder:@"Added" in:plan]; e[@"id"] = @"own:added"; } [e removeObjectForKey:@"removed"]; e[@"luts"] = [[NSMutableArray arrayWithArray:e[@"luts"] ?: @[]] arrayByAddingObject:k.stringByAbbreviatingWithTildeInPath]; } else [[self entry:homeOf[k] of:plan] removeObjectForKey:@"removed"]; }
    hintText = [NSString stringWithFormat:@"%@ is back.", n]; NSString *say_ = hintText; [self keepPlan:plan]; if (!binFolders.count && !binLuts.count) { [self edit:1 folder:nil]; hintText = say_; [self drawHint]; }
}
- (void)resetPlan {      // Reset = the folders as they are on the disk. Then the button is Undo
    [self nameDone:YES]; if (planBefore) { NSArray *p = planBefore[0]; planBefore = nil; hintText = @"Undone."; [self keepPlan:p]; return; } if (![self readPlan].count) { hintText = @"Nothing to reset."; [self drawHint]; return; } [self markStep]; hintText = @"All folders as at the start. Undo brings yours back."; [self keepPlan:@[]];
}
- (void)addFiles:(NSArray<NSString *> *)ps {      // from anywhere on the Mac: a folder becomes a folder here, single files go to "Added"
    [self nameDone:YES]; NSFileManager *fm = NSFileManager.defaultManager; NSMutableArray *plan = [self planNow]; NSMutableSet *known = [NSMutableSet new]; for (NSString *k in groups) if (![k isEqual:FAVS]) [known addObjectsFromArray:groups[k]]; NSMutableArray *loose = [NSMutableArray new]; NSString *last = nil, *open = nil; NSUInteger n = 0; NSArray *was = @[set[@"lutPlan"] ?: @[]];
    for (NSString *p in ps) { BOOL dir = NO; if (![fm fileExistsAtPath:p isDirectory:&dir]) continue; if (!dir) { if (![p.pathExtension.lowercaseString isEqual:@"cube"]) continue; last = p; if (![known containsObject:p]) { [known addObject:p]; [loose addObject:p.stringByAbbreviatingWithTildeInPath]; } continue; }
        NSMutableArray *a = [NSMutableArray new]; int looked = 0; for (NSString *f in [fm enumeratorAtPath:p]) { if (++looked > 20000) break; NSString *q = [p stringByAppendingPathComponent:f]; if ([f.pathExtension.lowercaseString isEqual:@"cube"] && ![f.lastPathComponent hasPrefix:@"."] && ![known containsObject:q]) { [known addObject:q]; [a addObject:q.stringByAbbreviatingWithTildeInPath]; } }
        if (!a.count) continue; [a sortUsingSelector:@selector(localizedStandardCompare:)]; NSMutableArray *full = [NSMutableArray new]; for (NSString *q in a) [full addObject:q.stringByExpandingTildeInPath]; [self take:full outOf:plan]; NSMutableDictionary *e = [self freshFolder:[self tidy:p.lastPathComponent] in:plan]; e[@"luts"] = a; n += a.count; open = e[@"id"]; }
    NSMutableArray *fresh = [NSMutableArray new]; for (NSString *q in loose) [fresh addObject:q.stringByExpandingTildeInPath]; if (loose.count) [self take:fresh outOf:plan];
    if (loose.count) { NSMutableDictionary *e = [self entry:@"own:added" of:plan]; [e removeObjectForKey:@"removed"]; if (!e) { e = [self freshFolder:@"Added" in:plan]; e[@"id"] = @"own:added"; } e[@"luts"] = [[self lutsOf:e order:groups[@"own:added"]] arrayByAddingObjectsFromArray:loose].mutableCopy; n += loose.count; open = e[@"id"]; }
    if (ps.count == 1 && last) [self useLUT:last]; if (n) { planBefore = was; set[@"lutPlan"] = plan; [self saveSoon]; [self findFolders]; } else if (last) for (NSString *k in allNames) if (![k isEqual:FAVS] && [groups[k] containsObject:last]) open = k;
    if (open && editing) [self edit:2 folder:open]; hintText = n ? [NSString stringWithFormat:n == 1 ? @"%lu LUT added." : @"%lu LUTs added.", n] : last || ps.count ? @"Nothing new: these are already in the list." : nil; [self drawHint]; [self drawModes];
}
- (void)showFolder:(NSInteger)i {
    if (i < 0 || i >= (NSInteger)groupNames.count || page != 2 || editing) return; folderAt = i; Board *b = [Board new]; CGFloat y = 0, w = fmax(200, list.frame.size.width - 12); __weak App *me = self; NSString *now = [set[@"lut"] stringByExpandingTildeInPath]; Tap *sel = nil;
    NSArray *fav = groups[FAVS]; for (NSString *p in groups[groupNames[i]]) { Tap *t = [Tap look:T_ROW icon:nil title:[self tidy:p.lastPathComponent.stringByDeletingPathExtension] act:^{ [me useLUT:p]; }]; t.identifier = p; t.star = [fav containsObject:p] ? 2 : 1; t.starred = ^{ [me starLUT:p]; }; t.on = [p isEqual:now]; if (t.on) sel = t; t.frame = NSMakeRect(0, y, w, 42); [b addSubview:t]; y += 44; }
    if (!b.subviews.count) { NSTextField *t = [NSTextField wrappingLabelWithString:!lutFiles.count && groupNames.count == 1 ? @"No LUTs yet. Press Edit, then Add LUTs. Or put .cube files into the folder \"luts\" next to the app." : [groupNames[i] isEqual:FAVS] ? @"No favorites yet. Press the star next to a LUT and it shows up here." : @"This folder is empty. Press Edit to move LUTs into it."]; t.font = manrope(600, 14); t.textColor = DIMTEXT; t.selectable = NO; t.frame = NSMakeRect(12, 8, w - 24, 44); [b addSubview:t]; y = 60; }
    b.frame = NSMakeRect(0, 0, list.frame.size.width, y); list.documentView = b; if (sel) [b scrollRectToVisible:NSInsetRect(sel.frame, 0, -88)]; else [b scrollPoint:NSZeroPoint];
}
- (NSInteger)folderOfLUT { NSString *f = [set[@"lut"] stringByExpandingTildeInPath]; for (NSUInteger i = 0; i < groupNames.count; i++) if ([groups[groupNames[i]] containsObject:f]) return i; return -1; }
- (void)followLUT { NSInteger i = [self folderOfLUT]; if (page != 2 || editing) return; [self arrange]; folderStrip.pos = MAX(0, i); [self showFolder:MAX(0, i)]; }
- (void)folderMoved:(double)p done:(bool)done { NSInteger i = lround(p); if (i != folderAt) [self showFolder:i]; }      // looking into a folder changes nothing yet
- (void)markLUT { if (page != 2) return; NSString *now = [set[@"lut"] stringByExpandingTildeInPath]; for (Tap *t in list.documentView.subviews) if ([t isKindOfClass:Tap.class]) t.on = [t.identifier isEqual:now]; if (editing == 2 && [list.documentView isKindOfClass:Sorter.class]) for (Item *i in ((Sorter *)list.documentView).items) i.on = [i.key isEqual:now]; }
- (void)nextLUT:(int)d { if (editing) return; NSMutableArray<NSView *> *a = [NSMutableArray new]; for (NSView *v in list.documentView.subviews) if ([v isKindOfClass:Tap.class]) [a addObject:v]; NSInteger at = -1; for (NSUInteger i = 0; i < a.count; i++) if ([(Tap *)a[i] on]) at = i; at = at < 0 ? 0 : at + d; if (at < 0 || at >= (NSInteger)a.count) return; Tap *t = (Tap *)a[at]; tock(); if (t.act) t.act(); [list.documentView scrollRectToVisible:NSInsetRect(t.frame, 0, -44)]; }

// ---- values <-> window
- (void)save { NSData *d = [NSJSONSerialization dataWithJSONObject:set options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes error:nil]; [d writeToFile:self.settingsPath atomically:YES]; }
- (void)saveSoon { [saveTimer invalidate]; __weak App *me = self; saveTimer = [NSTimer scheduledTimerWithTimeInterval:.6 repeats:NO block:^(NSTimer *t) { App *s = me; if (s) { s->saveTimer = nil; [s save]; } }]; }
- (void)changed { [self applyKnobs]; [self saveSoon]; if (!win) return; for (Slide *s in slides) s.value = [set[s.key] doubleValue]; [self showLight]; strength.value = [set[@"look"] doubleValue]; [self markLUT]; if (page == 2) [self pageTitle]; if (page == 0 && [self warm] && !wheel.busy && !strip.busy) { wheel.pos = [self posNow]; [self syncStrip]; [self drawNumber]; } [self drawModes]; }
- (void)reset:(id)x { for (auto &k : KNOBS) set[k.key] = @(k.def); curves = Curves(); set[@"curve"] = curveSave(curves); before = nil; [self myLUT:nil]; }
- (void)myLUT:(id)x { if (![self mine].length) { [self changed]; return; } set[@"look"] = @([self mineLook]); [self useLUT:[self mine].stringByExpandingTildeInPath]; [self followLUT]; }
- (void)keepMine { if (![set[@"lut"] length]) { NSBeep(); return; } set[@"myLUT"] = [set[@"lut"] stringByAbbreviatingWithTildeInPath]; set[@"myLook"] = set[@"look"]; strength.def = [self mineLook]; strength.needsDisplay = YES; [self saveSoon]; [self drawModes]; }
- (void)lutSwitch { if (![set[@"lut"] length]) { NSBeep(); return; } set[@"lutOn"] = @(![set[@"lutOn"] boolValue]); [self changed]; }
- (void)basePicked:(NSInteger)i { set[@"normal"] = @(i == 1); [self changed]; }
- (void)viewMenu {
    NSMenu *m = [NSMenu new]; NSArray *n = @[@"Finished picture", @"Before the LUT", @"Focus help (green edges)", @"Too bright / too dark", @"Movement map", @"Sensor picture"];
    for (NSUInteger i = 0; i < n.count; i++) { NSMenuItem *it = [m addItemWithTitle:n[i] action:@selector(viewPicked:) keyEquivalent:@""]; it.target = self; it.tag = i; it.state = [set[@"view"] intValue] == (int)i; } [m addItem:NSMenuItem.separatorItem]; NSMenuItem *up = [m addItemWithTitle:@"Turn upside down" action:@selector(flipView:) keyEquivalent:@""]; up.target = self; [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, 42) inView:eyeBtn];
}
- (void)viewPicked:(NSMenuItem *)m { set[@"view"] = @(m.tag); eyeBtn.on = m.tag != 0; [self applyKnobs]; }
- (void)placeHead {      // in the middle of the picture, but never under the buttons at the top right
    CGFloat fw = turnBtn.frame.origin.x + 16 + 132, w = ceil(headSub.attributedStringValue.size.width) + 8, right = turnBtn.frame.origin.x - 8, x = fmax(76, fmin((fw - w) / 2, right - w)); w = fmin(w, right - x);
    headSub.frame = NSMakeRect(x, 35, w, 18); head.frame = NSMakeRect(x + w / 2 - 60, 14, 120, 21);
}
- (void)quarterLeft { [self setTurn:(screen.turn + 270) % 360]; }
- (void)flipView:(id)x { [self setTurn:(screen.turn + 180) % 360]; }
- (void)gridSwitch { screen.grid = !screen.grid; gridBtn.on = screen.grid; set[@"grid"] = @(screen.grid); [self saveSoon]; }
- (NSString *)stamp { NSDateFormatter *f = [NSDateFormatter new]; f.dateFormat = @"yyyyMMdd_HHmmss"; return [f stringFromDate:NSDate.date]; }
- (NSString *)folder:(NSString *)rel { NSString *d = [self.home stringByAppendingPathComponent:rel].stringByStandardizingPath; [NSFileManager.defaultManager createDirectoryAtPath:d withIntermediateDirectories:YES attributes:nil error:nil]; return d; }
- (void)takePhoto:(id)x { NSString *f = [[self folder:@"photos"] stringByAppendingFormat:@"/photo_%@.png", [self stamp]]; std::lock_guard<std::mutex> l(pmu); photo = f; }

// ---- looks
- (void)fillLooks {
    NSString *d = [self folder:@"looks"]; Board *b = [Board new]; CGFloat y = 0, w = fmax(200, list.frame.size.width - 8); __weak App *me = self; NSDateFormatter *df = [NSDateFormatter new]; df.dateStyle = NSDateFormatterMediumStyle; df.timeStyle = NSDateFormatterShortStyle;
    for (NSString *f in [[NSFileManager.defaultManager contentsOfDirectoryAtPath:d error:nil] sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) if ([f.pathExtension isEqual:@"json"]) {
        NSString *p = [d stringByAppendingPathComponent:f]; Tap *t = [Tap look:T_ROW icon:@"star" title:f.stringByDeletingPathExtension act:^{ [me loadLook:p]; }]; t.sub = [df stringFromDate:[NSFileManager.defaultManager attributesOfItemAtPath:p error:nil].fileModificationDate ?: NSDate.date]; t.frame = NSMakeRect(0, y, w, 54); [b addSubview:t]; y += 62; }
    if (!b.subviews.count) { NSTextField *t = [NSTextField labelWithString:@"No looks yet. Set up a picture you like, then save it here."]; t.font = manrope(600, 14); t.textColor = DIMTEXT; t.maximumNumberOfLines = 2; t.lineBreakMode = NSLineBreakByWordWrapping; t.frame = NSMakeRect(12, 0, w - 12, 44); [b addSubview:t]; y = 50; } b.frame = NSMakeRect(0, 0, w + 8, y); list.documentView = b;
}
- (void)saveLook:(id)x {
    NSAlert *a = [NSAlert new]; a.messageText = @"Name of this look"; [a addButtonWithTitle:@"Save"]; [a addButtonWithTitle:@"Cancel"]; NSTextField *t = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 220, 24)]; t.stringValue = @"My look"; a.accessoryView = t; a.window.initialFirstResponder = t;
    [a beginSheetModalForWindow:win completionHandler:^(NSModalResponse r) {
        NSString *n = [[t.stringValue stringByReplacingOccurrencesOfString:@"/" withString:@"-"] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]; if (r != NSAlertFirstButtonReturn || !n.length || [n hasPrefix:@"."]) return;
        NSMutableDictionary *d = [self->set mutableCopy]; for (NSString *k in @[@"view", @"turn", @"grid", @"page", @"param", @"group", @"panelTall", @"panelWide", @"panelOff", @"favLuts", @"lutPlan", @"lutFolders", @"lutRules", @"myLUT", @"myLook"]) [d removeObjectForKey:k]; for (auto &a : self->adj) [d removeObjectForKey:a.key];
        [[NSJSONSerialization dataWithJSONObject:d options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:nil] writeToFile:[[self folder:@"looks"] stringByAppendingFormat:@"/%@.json", n] atomically:YES]; [self fillLooks];
    }];
}
- (void)loadLook:(NSString *)p {
    NSData *j = [NSData dataWithContentsOfFile:p]; NSDictionary *d = j ? [NSJSONSerialization JSONObjectWithData:j options:0 error:nil] : nil; if (![d isKindOfClass:NSDictionary.class]) return;
    if (d[@"lut"]) [self useLUT:d[@"lut"]]; [set addEntriesFromDictionary:d]; curves = curveRead(d[@"curve"]); set[@"curve"] = curveSave(curves); before = nil; [self changed];      // looks from before the curve: a straight line
}

// ---- developer
- (void)reload:(id)x {      // the file was changed from outside
    NSString *was = codeNow, *e = [self loadShaders]; devInfo = e ? [@"Mistake in line " stringByAppendingString:e] : [NSString stringWithFormat:@"new code %@", [self stamp]]; say("code: %s", e ? e.UTF8String : "loaded again"); if (!e) { codeBefore = was; slowCount = 0; slowLeft = 90; if (page == 4) [self fillAdjusters]; if (codeBox.win) [codeBox refresh]; }
}
- (void)openFolder:(id)x { [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:self.home]]; }
- (void)realign:(id)x { wantRealign = true; }
- (void)recordRaw:(id)x { if (recLeft > 0) return; recPath = [[self folder:@"clips"] stringByAppendingFormat:@"/%@.RAW", [self stamp]]; recLeft = 150; }
- (NSArray *)adjKeys { NSMutableArray *a = [NSMutableArray new]; for (auto &x : adj) [a addObject:x.key]; return a; }
- (void)copyReport:(id)x {
    NSData *d = [NSJSONSerialization dataWithJSONObject:set options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes error:nil];
    [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:[NSString stringWithFormat:@"%@\n%@", numbers.stringValue, [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding]] forType:NSPasteboardTypeString];
}
// Remote control for scripts (ctl.py): the app reads command.json in its own folder, does it, and writes state.json.
- (void)readCommand {
    NSString *f = [self.home stringByAppendingPathComponent:@"command.json"]; NSData *d = [NSData dataWithContentsOfFile:f]; if (!d) return;
    [NSFileManager.defaultManager removeItemAtPath:f error:nil];
    NSDictionary *c = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil]; if (![c isKindOfClass:NSDictionary.class]) return;
    auto num = [&](NSString *k) -> NSNumber * { return [c[k] isKindOfClass:NSNumber.class] ? c[k] : nil; };
    bool change = false;
    for (auto &k : KNOBS) if (NSNumber *v = num(k.key)) { set[k.key] = @(fmin(k.hi, fmax(k.lo, v.doubleValue))); change = true; }
    for (auto &k : adj) if (NSNumber *v = num(k.key)) { set[k.key] = @(fmin(k.hi, fmax(k.lo, v.doubleValue))); change = true; }
    if (NSNumber *v = num(@"view")) { set[@"view"] = @(MIN(5, MAX(0, v.intValue))); eyeBtn.on = v.intValue != 0; [self applyKnobs]; }
    if ([c[@"lut"] isKindOfClass:NSString.class]) { [self useLUT:c[@"lut"]]; [self followLUT]; }
    if (NSNumber *v = num(@"lutOn")) { set[@"lutOn"] = v; change = true; }
    if (NSNumber *v = num(@"normal")) { set[@"normal"] = v; change = true; }
    if ([c[@"curve"] isKindOfClass:NSDictionary.class]) { curves = curveRead(c[@"curve"]); set[@"curve"] = curveSave(curves); change = true; } if (NSNumber *v = num(@"channel")) card.channel = MIN(3, MAX(0, v.intValue));
    if (change) [self changed];
    NSArray *names = @[@"iso", @"shutter", @"fstop", @"focus"];
    for (int k = 0; k < 4; k++) if (NSNumber *v = num(names[k])) if (camNow[k] >= 0) camWant[k] = k == SHUTTER ? (1 << 16 | v.longLongValue) : k == ISO && !v.longLongValue ? 0xFFFFFF : v.longLongValue;
    if (num(@"reload")) [self reload:nil]; if (num(@"realign")) wantRealign = true; if (num(@"dump")) wantDump = true; if (num(@"record")) [self recordRaw:nil]; if (num(@"photo")) [self takePhoto:nil];
    NSString *pk = [c[@"param"] isKindOfClass:NSString.class] ? c[@"param"] : nil; if (num(@"tab") || pk) [self showPage:num(@"tab") ? MIN(4, MAX(0, num(@"tab").intValue)) : page param:pk]; if (NSNumber *v = num(@"group")) [self showPage:1 param:nil], [self showGroup:MIN(3, MAX(0, v.intValue))];
    if (NSNumber *v = num(@"turn")) [self setTurn:(v.intValue / 90 * 90) % 360]; if (NSNumber *v = num(@"panel")) [self panelTo:v.doubleValue];
    if (NSNumber *v = num(@"reelAt")) if (getenv("RAWCAM_TEST")) reel.pos = v.doubleValue;      // halfway between two numbers, for pictures
    if (NSNumber *v = num(@"wheel")) [wheel glideTo:v.doubleValue tell:true]; if (NSNumber *v = num(@"strip")) [strip glideTo:v.doubleValue tell:true];      // same way as a finger
    if (NSNumber *v = num(@"folder")) [folderStrip glideTo:v.doubleValue tell:true]; if (NSNumber *v = num(@"name")) { NSArray *a = list.documentView.subviews; if (page == 2 && v.unsignedIntegerValue < a.count && [a[v.intValue] isKindOfClass:Tap.class] && [a[v.intValue] act]) [a[v.intValue] act](); } if (NSNumber *v = num(@"width")) [win setContentSize:NSMakeSize(v.doubleValue, num(@"height") ? num(@"height").doubleValue : win.contentView.frame.size.height)];
    if (getenv("RAWCAM_TEST") && [c[@"drag"] isKindOfClass:NSString.class]) {      // tests only: a pretend mouse, "x,y,x,y,..." from the top left of the window
        NSArray<NSString *> *q = [c[@"drag"] componentsSeparatedByString:@","]; CGFloat H = win.contentView.bounds.size.height; auto send = [&](NSEventType t, double x, double y) { [self->win sendEvent:[NSEvent mouseEventWithType:t location:NSMakePoint(x, H - y) modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:self->win.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]]; };
        double x = q[0].doubleValue, y = q[1].doubleValue; send(NSEventTypeLeftMouseDown, x, y); for (NSUInteger i = 2; i + 1 < q.count; i += 2) { double x1 = q[i].doubleValue, y1 = q[i + 1].doubleValue; for (int k = 1; k <= 8; k++) send(NSEventTypeLeftMouseDragged, x + (x1 - x) * k / 8, y + (y1 - y) * k / 8); x = x1; y = y1; } if (!num(@"hold")) send(NSEventTypeLeftMouseUp, x, y);
    }
    if (num(@"release") && getenv("RAWCAM_TEST")) { NSPoint m = NSMakePoint(num(@"release").doubleValue, win.contentView.bounds.size.height - num(@"releaseY").doubleValue); [win sendEvent:[NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:m modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:win.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]]; }
    if (getenv("RAWCAM_TEST") && [c[@"edge"] isKindOfClass:NSString.class]) {      // tests only: pull at an edge of the window: "x,y,dx,dy" with x, y = -1, 0, 1 (left / right, bottom / top)
        NSArray<NSString *> *q = [c[@"edge"] componentsSeparatedByString:@","]; NSMutableArray *o = [NSMutableArray new]; NSRect f0 = win.frame; [self windowWillStartLiveResize:[NSNotification notificationWithName:@"x" object:win]]; pullX = q[0].intValue; pullY = q[1].intValue; double dx = q[2].doubleValue, dy = q[3].doubleValue;
        for (int i = 1; i <= 40; i++) { NSSize p = NSMakeSize(pullX ? f0.size.width + dx * i / 40 : i % 2 ? win.frame.size.width : f0.size.width, pullY ? f0.size.height + dy * i / 40 : i % 2 ? win.frame.size.height : f0.size.height), z = [self shaped:p]; NSRect r = win.frame; r.origin.y += r.size.height - z.height; r.size = z; [win setFrame:r display:YES]; [o addObject:@[@(z.width), @(z.height)]]; } sizes = o;
    }
    if (getenv("RAWCAM_TEST")) {      // tests only: where things are, from the top left of the window
        NSMutableDictionary *pl = [NSMutableDictionary new]; auto at = [&](NSString *n, NSView *v, NSRect f) { NSRect t = [v convertRect:f toView:nil]; pl[n] = @[@(t.origin.x), @(self->win.contentView.bounds.size.height - NSMaxY(t)), @(t.size.width), @(t.size.height)]; };
        if (page == 1 && group == 0 && card) { at(@"box", card, [card box]); for (int i = 0; i < 5; i++) at([NSString stringWithFormat:@"b%d", i], card, [card button:i]); for (Turn *t in turns) at(t.key, t, t.bounds); for (Shot *t in ready) at(t.name, t, t.bounds); at(@"Auto", autoBtn, autoBtn.bounds); at(@"Reset", resetBtn, resetBtn.bounds); }
        else for (Slide *t in slides) at(t.key, t, NSMakeRect([t xAt:t.lo], [t lineY], [t way], 0)); if (page == 2) at(@"look", strength, NSMakeRect([strength xAt:strength.lo], [strength lineY], [strength way], 0)); if (page == 2) { int i = 0; for (Tap *t in list.documentView.subviews) if ([t isKindOfClass:Tap.class] && i < 40) { at([NSString stringWithFormat:@"row%d", i], t, t.bounds); at([NSString stringWithFormat:@"star%d", i++], t, [t starRect]); } } for (NSString *k in modes) if (!modes[k].hidden) at([@"m:" stringByAppendingString:k], modes[k], modes[k].bounds); if ([list.documentView isKindOfClass:Sorter.class]) { int i = 0; for (Item *t in ((Sorter *)list.documentView).items) { at([NSString stringWithFormat:@"item%d", i], t, t.bounds); at([NSString stringWithFormat:@"eye%d", i], t, [t mark2Rect]); at([NSString stringWithFormat:@"mark%d", i++], t, [t markRect]); } } places = pl;
    }
    if (getenv("RAWCAM_TEST")) {      // tests only: what needs a real keyboard, a menu or a file window
        if ([c[@"keys"] isKindOfClass:NSString.class]) for (NSUInteger i = 0; i < [c[@"keys"] length]; i++) { NSString *k = [c[@"keys"] substringWithRange:NSMakeRange(i, 1)]; unsigned short kc = [k isEqual:@"\r"] ? 36 : [k isEqual:@"\033"] ? 53 : 0; [win.firstResponder keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:win.windowNumber context:nil characters:k charactersIgnoringModifiers:k isARepeat:NO keyCode:kc]]; }
        if (num(@"light")) for (NSView *v in list.documentView.subviews) if ([v respondsToSelector:@selector(lit)]) [v mouseEntered:win.currentEvent]; if (NSNumber *v = num(@"scroll")) [list.documentView scrollPoint:NSMakePoint(0, v.doubleValue)];
        if ([c[@"typeName"] isKindOfClass:NSString.class]) { nameField.stringValue = c[@"typeName"]; [self nameDone:YES]; } if (num(@"escName")) [self nameDone:NO]; if ([c[@"moveTo"] isKindOfClass:NSString.class]) { NSString *to = nil; for (NSString *k in allNames) if ([[self nameOf:k] isEqual:c[@"moveTo"]]) to = k; [self moveTo:to]; } if ([c[@"addFiles"] isKindOfClass:NSArray.class]) [self addFiles:c[@"addFiles"]];
    }
    if (getenv("RAWCAM_TEST")) {      // tests only: use the code window
        if ([c[@"code"] isKindOfClass:NSString.class]) [self editCode:c[@"code"]]; if (num(@"newSlider")) { [self editCode:nil]; [codeBox addSlider]; }
        if ([c[@"codeText"] isKindOfClass:NSString.class]) [codeBox put:[NSString stringWithContentsOfFile:c[@"codeText"] encoding:NSUTF8StringEncoding error:nil]]; if (num(@"codeSave")) [codeBox saveNow]; if (num(@"codeOriginal")) [codeBox put:[self originalCode]];
    }
    NSWindow *shotOf = num(@"codeShot") && codeBox.win ? codeBox.win : win;
    if ([c[@"shot"] isKindOfClass:NSString.class]) {      // picture of our own window
        typedef CGImageRef (*Fn)(CGRect, uint32_t, uint32_t, uint32_t); Fn fn = (Fn)dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
        CGImageRef im = fn ? fn(CGRectNull, 8, (uint32_t)shotOf.windowNumber, 1) : NULL;
        if (im) { CGImageDestinationRef o = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:c[@"shot"]], CFSTR("public.png"), 1, NULL); if (o) { CGImageDestinationAddImage(o, im, NULL); CGImageDestinationFinalize(o); CFRelease(o); } CGImageRelease(im); }
        else say("no picture of the window");
    }
    std::string st; { std::lock_guard<std::mutex> l(statusMu); st = status; } NSMutableDictionary *o = [set mutableCopy]; NSString *pn[NPROP] = {@"iso", @"shutter", @"fstop", @"focus", @"pp", @"battery", @"focusPosition"};
    NSMutableDictionary *cam = [NSMutableDictionary new]; for (int k = 0; k < NPROP; k++) cam[pn[k]] = k == SHUTTER ? (id)shutterText(camNow[k]) : @(camNow[k].load());
    cam[@"busy"] = @(camWant[ISO] >= 0 || camWant[SHUTTER] >= 0 || camWant[FSTOP] >= 0 || camWant[FOCUS] >= 0);
    NSDictionary *all = @{@"state": @(st.c_str()), @"camera": cam, @"settings": o, @"framesOld": @(oldBy.load() + (int)queued.load()), @"lost": @(lostSeq.load()), @"cameraDrops": @(camDrops.load()), @"macMs": @(lagMs.load()), @"gpuMs": @(gpuMs.load()), @"obs": @(syphon.hasClients), @"seq": @(camSeq.load()), @"shaders": devInfo ?: @"", @"sliders": [self adjKeys], @"param": param ?: @"", @"places": places ?: @{}, @"sizes": sizes ?: @[], @"folders": [self folderList], @"bin": @[binFolders ?: @[], binLuts ?: @[]], @"hint": hintText ?: @"", @"lit": @([self litRows]), @"wheel": @(wheel.pos), @"strip": @(strip.pos)};
    [[NSJSONSerialization dataWithJSONObject:all options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes error:nil] writeToFile:[self.home stringByAppendingPathComponent:@"state.json"] atomically:YES];
}
- (int)litRows { int n = 0; if (getenv("RAWCAM_TEST")) for (NSView *v in list.documentView.subviews) if ([v respondsToSelector:@selector(lit)] && [(id<Lit>)v lit]) n++; return n; }
- (NSArray *)folderList { NSMutableArray *a = [NSMutableArray new]; if (getenv("RAWCAM_TEST")) for (NSString *k in allNames) [a addObject:@{@"name": [self nameOf:k], @"id": k, @"n": @(groups[k].count), @"hidden": @([hiddenOnes containsObject:k]), @"first": [groups[k].firstObject lastPathComponent] ?: @""}]; return a; }
- (void)fakeCamera {      // for tests without a camera: answers like one
    if (camNow[ISO] < 0) { std::lock_guard<std::mutex> l(listMu); allowed[ISO] = {0xFFFFFF, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000, 10000, 12800, 16000, 20000, 25600, 32000}; allowed[SHUTTER].clear(); for (int d : {4, 5, 6, 8, 10, 13, 15, 20, 25, 30, 40, 50, 60, 80, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000}) allowed[SHUTTER].push_back(1 << 16 | d); camNow[ISO] = 640; camNow[SHUTTER] = 1 << 16 | 160; camNow[FSTOP] = 140; camNow[FOCUS] = 32772; camNow[FOCUSPOS] = 40; camNow[BATTERY] = 42; }
    for (int k : {ISO, SHUTTER, FSTOP, FOCUS}) if (camWant[k] >= 0) { say("pretend camera: %d -> %lld", k, camWant[k].load()); camNow[k] = camWant[k].load(); camWant[k] = -1; } int m = focusMove.exchange(0); if (m) { say("pretend camera: focus %+d", m); camNow[FOCUSPOS] = std::max<int64_t>(0, std::min<int64_t>(100, camNow[FOCUSPOS] + m)); }
}
- (void)tick {
    static bool fake = NSProcessInfo.processInfo.environment[@"RAWCAM_FAKE"] != nil; if (fake) [self fakeCamera];
    if (win) [self readCommand];
    double t = now(), dt = t - lastT; if (dt < 0.2) return; std::string st; { std::lock_guard<std::mutex> l(statusMu); st = status; }
    uint32_t sq = camSeq; static double cam_ = 0, out = 0; double c1 = sq > lastSeqShown ? (sq - lastSeqShown) / dt : 0, o1 = (shown - lastShown) / dt; cam_ = cam_ * 0.7 + c1 * 0.3; out = out * 0.7 + o1 * 0.3;
    lastSeqShown = sq; lastShown = shown; lastT = t; bool live = st == "live"; int old = oldBy.load() + (int)queued.load(); worstMs = fmax(worstMs * 0.98, lagMs);
    if (win) {
        bool late = old > 1, slow = out < 27;
        NSString *why = !live ? [[@(st.c_str()) substringToIndex:MIN(1, st.size())].uppercaseString stringByAppendingString:st.size() ? @(st.c_str() + 1) : @""] : late ? [NSString stringWithFormat:@"%d pictures late", old] : slow ? [NSString stringWithFormat:@"Slow, %.0f fps", out] : nil; if ([why hasPrefix:@"Waiting for the camera"]) why = @"Camera is off";
        NSString *now_ = why ?: syphon.hasClients ? @"Live in OBS" : @"Live, OBS is off"; int64_t bat = camNow[BATTERY]; if (![now_ isEqual:liveText]) { liveText = now_; liveBad = why != nil; [self pageTitle]; }
        NSString *line = camNow[ISO] < 0 ? now_ : [NSString stringWithFormat:@"%@ISO %@ · %@ · f/%@ · Battery %lld%%", why ? [why stringByAppendingString:@" · "] : @"", camText(ISO, camNow[ISO]), camText(SHUTTER, camNow[SHUTTER]), camText(FSTOP, camNow[FSTOP]), bat]; if (![headSub.stringValue isEqual:line]) { headSub.stringValue = line; [self placeHead]; } headSub.textColor = why || (bat >= 0 && bat < 20) ? rgb(0xFFB46A) : white(.8);
        int cam = [self camOf:param];
        if (page == 0 && cam >= 0) {      // follow the dials on the camera
            if (cam != FOCUS && [self options:cam] != shownOptions) [self loadParam]; bool idle = !wheel.busy && !strip.busy && !camTimer && now() - touched > 1.5;
            if (cam == FOCUS) { [self dialOnOff]; strip.dot = [self manualFocus]; if (!strip.busy && fabs(strip.pos - [self manualFocus]) > .01) [strip glideTo:[self manualFocus] tell:false]; } else if (idle && fabs(wheel.pos - [self posNow]) > .01) { wheel.pos = [self posNow]; [self syncStrip]; } [self drawNumber];
        }
        if (page == 4) [self drawModes];
        if (page == 4) {
            auto cell = [](const char *name, NSString *v) { return [NSString stringWithFormat:@"%-12s%-14s", name, v.UTF8String]; }; auto f = [](NSString *t, double v) { return [NSString stringWithFormat:t, v]; };
            numbers.stringValue = [@[[cell("camera", f(@"%.1f fps", cam_)) stringByAppendingString:cell("to OBS", f(@"%.1f fps", out))], [cell("frames old", f(@"%.0f of 45", old)) stringByAppendingString:cell("OBS", syphon.hasClients ? @"connected" : @"off")], [cell("lost", f(@"%.0f", lostSeq)) stringByAppendingString:cell("cam drops", f(@"%.0f", camDrops))],
                [cell("graphics", f(@"%.1f ms", gpuMs)) stringByAppendingString:cell("Mac total", [NSString stringWithFormat:@"%.0f, max %.0f ms", lagMs.load(), worstMs])], [cell("profile", camNow[PP] < 0 ? @"-" : f(@"PP%.0f", camNow[PP])) stringByAppendingString:cell("focus at", camNow[FOCUSPOS] < 0 ? @"-" : f(@"%.0f", camNow[FOCUSPOS]))], devInfo.length ? devInfo : @"picture code   ok"] componentsJoinedByString:@"\n"];
        }
        [codeBox speed:o1 > 0 ? gpuMs.load() : 0]; NSDate *d = [self codeDate]; if (d && ![d isEqual:shaderDate]) [self reload:nil];      // changed in another editor
    }
    static int c = 0; if (++c % 20 == 0) say("%s  |  camera %.1f fps, out %.1f fps  |  lost %u  |  picture %d frames old, Mac needs %.0f ms (graphics %.1f)  |  OBS %s", st.c_str(), cam_, out, lostSeq.load(), old, lagMs.load(), gpuMs.load(), syphon.hasClients ? "connected" : "not connected");
}
- (void)windowDidChangeOcclusionState:(NSNotification *)n { if (!NSProcessInfo.processInfo.environment[@"RAWCAM_TEST"]) visible = (win.occlusionState & NSWindowOcclusionStateVisible) != 0; }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return NO; }       // closing the window must not cut the stream
- (BOOL)applicationShouldHandleReopen:(NSApplication *)a hasVisibleWindows:(BOOL)f { [win makeKeyAndOrderFront:nil]; return YES; }
- (void)applicationWillTerminate:(NSNotification *)n {
    quitting = true; [codeBox keepDraft]; if (saveTimer) [self save]; if (usb.joinable()) usb.join(); if (pic.joinable()) pic.join(); [syphon stop];
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication; App *d = [App new]; NSArray *a = NSProcessInfo.processInfo.arguments;
        NSString *home = NSProcessInfo.processInfo.environment[@"RAWCAM_HOME"];
        d.home = home ?: [NSBundle.mainBundle.bundlePath stringByDeletingLastPathComponent];
        NSUInteger i = [a indexOfObject:@"--still"]; if (i != NSNotFound && i + 2 < a.count) { d.still = a[i + 1]; d.stillAt = [a[i + 2] intValue]; }
        app.delegate = d; app.activationPolicy = d.still || getenv("RAWCAM_TEST") ? NSApplicationActivationPolicyAccessory : NSApplicationActivationPolicyRegular;
        NSMenu *bar = [NSMenu new], *m = [NSMenu new]; NSMenuItem *it = [NSMenuItem new]; [bar addItem:it]; it.submenu = m;
        [m addItemWithTitle:@"Quit RawCam" action:@selector(terminate:) keyEquivalent:@"q"]; NSMenuItem *it2 = [NSMenuItem new]; [bar addItem:it2]; NSMenu *ed = [[NSMenu alloc] initWithTitle:@"Edit"]; it2.submenu = ed; [ed addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"]; [ed addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"]; [ed addItem:NSMenuItem.separatorItem];
        [ed addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"]; [ed addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"]; [ed addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"]; [ed addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"]; [ed addItem:NSMenuItem.separatorItem];
        NSMenuItem *fi = [ed addItemWithTitle:@"Find" action:@selector(performFindPanelAction:) keyEquivalent:@"f"]; fi.tag = NSTextFinderActionShowFindInterface; [ed addItemWithTitle:@"Close window" action:@selector(performClose:) keyEquivalent:@"w"]; app.mainMenu = bar;
        static dispatch_source_t src[3]; int sig[3] = {SIGINT, SIGTERM, SIGHUP};
        for (int s = 0; s < 3; s++) { signal(sig[s], SIG_IGN); src[s] = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, sig[s], 0, dispatch_get_main_queue());
            dispatch_source_set_event_handler(src[s], ^{ [NSApp terminate:nil]; }); dispatch_resume(src[s]); }
        [app run];
    }
}
