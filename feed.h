// The way of a picture through the Mac: fast USB reading (Pipe) and the small waiting line that makes the picture even (Mail).
// GPL-3.0, like the rest of RawCam.
#pragma once
#include <libusb.h>
#include <atomic>
#include <algorithm>
#include <deque>
#include <mutex>
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <time.h>
#include <unistd.h>

static double feedNow() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) * 1e-9; }      // the same clock as CACurrentMediaTime

// ---------------------------------------------------------------- USB: eight reads are always waiting, so the cable never pauses
// One read after the other left a small hole after every megabyte. Measured with the camera: 180 -> 225 MB a second in
// standby, 135 -> 150 while it records.
struct Pipe {
    enum { N = 8, SIZE = 2 << 20 };
    struct Part { libusb_transfer *t = nullptr; std::vector<uint8_t> b; bool done = false, live = false; int n = 0, rc = 0; } part[N];
    libusb_context *ctx = nullptr; int head = 0, off = 0; bool on = false;
    static void LIBUSB_CALL arrived(libusb_transfer *t) { Part *p = (Part *)t->user_data; p->n = t->actual_length; p->rc = t->status; p->live = false; p->done = true; }
    bool ask(Part &p) { p.done = false; p.n = p.rc = 0; p.live = libusb_submit_transfer(p.t) == 0; if (!p.live) { p.done = true; p.rc = LIBUSB_TRANSFER_ERROR; } return p.live; }
    bool start(libusb_context *c, libusb_device_handle *h, uint8_t ep) {
        ctx = c; head = off = 0; on = true;
        for (Part &p : part) { p.t = libusb_alloc_transfer(0); p.b.resize(SIZE); libusb_fill_bulk_transfer(p.t, h, ep, p.b.data(), SIZE, arrived, &p, 0); if (!ask(p)) return false; }
        return true;
    }
    // the next bytes, at most max. Same answers as libusb_bulk_transfer. n = 0 is an empty packet
    int read(uint8_t *to, int max, int *n, unsigned ms) {
        *n = 0; Part &p = part[head]; const double end = feedNow() + ms * 1e-3;
        while (!p.done) { timeval tv = {0, 20000}; libusb_handle_events_timeout_completed(ctx, &tv, nullptr); if (!p.done && feedNow() > end) return LIBUSB_ERROR_TIMEOUT; }
        if (p.rc != LIBUSB_TRANSFER_COMPLETED && off >= p.n) return p.rc == LIBUSB_TRANSFER_NO_DEVICE ? LIBUSB_ERROR_NO_DEVICE : p.rc == LIBUSB_TRANSFER_STALL ? LIBUSB_ERROR_PIPE : LIBUSB_ERROR_IO;
        int m = std::min(max, p.n - off); memcpy(to, p.b.data() + off, m); off += m; *n = m;
        if (off >= p.n && p.rc == LIBUSB_TRANSFER_COMPLETED) { off = 0; head = (head + 1) % N; ask(p); }
        return 0;
    }
    bool stop() {      // false = macOS still holds a read: this object must then stay in memory
        if (!on) return true; on = false; bool any = true;
        for (Part &p : part) if (p.t && p.live) libusb_cancel_transfer(p.t);
        for (double end = feedNow() + 1.5; any && feedNow() < end;) { any = false; for (Part &p : part) any |= p.live; if (any) { timeval tv = {0, 20000}; libusb_handle_events_timeout_completed(ctx, &tv, nullptr); } }
        if (any) return false;
        for (Part &p : part) if (p.t) { libusb_free_transfer(p.t); p.t = nullptr; }
        return true;
    }
};

// ---------------------------------------------------------------- waiting line, USB thread -> picture thread
// depth 0: the newest picture goes out at once, like a mirror. depth 1 to 6: every picture waits until its own time (when it
// should have come + depth pictures), so pictures that come a bit late do not make the video stumble. Like the buffer size in a music program.
struct Mail {
    enum { ROOM = 20, WARMUP = 60, MOST = 6 };      // ROOM pictures at most, but memory is only used for as many as really wait
    struct Pic { std::vector<uint8_t> d; int kind = 0; double at = 0, show = 0; };      // kind of RAW: 0 compressed, 1 full, 2 wide, 3 the middle at 60, 4 the whole picture at 60
    Mail(size_t small_, size_t big_, size_t wide_ = 0, size_t fast_ = 0, size_t whole_ = 0) : bytes{small_, big_, wide_, fast_, whole_} { for (int i = 0; i < ROOM; i++) empty.push_back(i); }
    const size_t bytes[5]; Pic pool[ROOM]; std::deque<int> line, empty; std::mutex mu; dispatch_semaphore_t bell = dispatch_semaphore_create(0);
    std::atomic<int> depth{0}, most{MOST}; std::atomic<double> period{1001.0 / 30000}; double expect = 0, takenAt = 0; uint32_t last = 0; uint64_t in = 0, replaced = 0;
    std::deque<float> late; int warm = 0;      // how late each picture of the last minute came, in seconds. The first two seconds after a start do not count: they always come in a rush

    double clock(double at, uint32_t seq) {      // when this picture should have come. Follows the camera's own beat, not the bumps of the cable
        const double p = period; bool fresh = !last || seq <= last || seq - last > 30 || at - expect > 1 || at < expect - 1; double diff = 0;
        if (fresh) expect = at; else { expect += p * (seq - last); diff = at - expect; if (diff < 0) { expect = at; diff = 0; } else expect += diff * .002; }
        last = seq; if (fresh) warm = 0; else if (++warm > WARMUP) { late.push_back(diff); while (late.size() * p > 60) late.pop_front(); }
        return expect;
    }
    void forget() { std::lock_guard<std::mutex> l(mu); late.clear(); last = 0; }      // a new start: old numbers say nothing
    void put(const uint8_t *p, int kind, uint32_t seq) {
        const double at = feedNow(); int i;
        static FILE *trace = getenv("RAWCAM_TRACE") ? fopen(getenv("RAWCAM_TRACE"), "w") : nullptr; if (trace) { fprintf(trace, "%.6f %u %d\n", at, seq, kind); fflush(trace); }      // for tests: when each picture came
        { std::lock_guard<std::mutex> l(mu); if (empty.empty()) { empty.push_back(line.front()); line.pop_front(); replaced++; } i = empty.back(); empty.pop_back(); }      // the one used last, so few places are really used
        Pic &q = pool[i]; if (q.d.size() < bytes[kind]) q.d.resize(bytes[kind]); memcpy(q.d.data(), p, bytes[kind]); q.kind = kind;
        { std::lock_guard<std::mutex> l(mu); q.at = at; q.show = clock(at, seq); line.push_back(i); in++; }
        dispatch_semaphore_signal(bell);
    }
    bool take(void *dst, int &kind) {
        for (;;) {
            int i = -1; double wait = 0;
            {
                std::lock_guard<std::mutex> l(mu); if (line.empty()) return false; const int n = depth; const double t = feedNow(), more = n * period.load();
                while (line.size() > 1 && (!n || pool[line[1]].show + more <= t)) { empty.push_back(line.front()); line.pop_front(); replaced++; }      // its time is over
                i = line.front(); wait = n ? pool[i].show + more - t : 0; if (wait < .0004) line.pop_front();
            }
            if (wait >= .0004) { usleep((useconds_t)(std::min(wait, .05) * 1e6)); continue; }      // looked at again, so a change of the slider works at once
            Pic &q = pool[i]; kind = q.kind; memcpy(dst, q.d.data(), bytes[kind]); const double came = q.at, was = q.show;
            { std::lock_guard<std::mutex> l(mu); empty.push_back(i); takenAt = depth ? std::max(came, was + depth * period.load()) : came; } return true;
        }
    }
    // advised = the smallest line that hides (almost) every late picture of the last minute; misses = how many still stumble with the line of now
    struct Tip { int advised = 0, misses = 0; float worst = 0; bool known = false; };
    Tip tip() {
        std::vector<float> v; { std::lock_guard<std::mutex> l(mu); v.assign(late.begin(), late.end()); } Tip r; const double p = period; r.known = v.size() * p > 5; if (v.empty()) return r;
        std::sort(v.begin(), v.end()); const double ok = .45 * p, usual = v[v.size() / 2];      // OBS takes a picture on its own beat: up to half a picture late does not show
        auto good = [&](int n) { return n ? n * p + ok : usual + ok; };                          // straight through: compared with a usual picture
        r.worst = v.back(); r.misses = (int)(v.end() - std::upper_bound(v.begin(), v.end(), (float)good(depth)));
        const float x = v[v.size() - 1 - v.size() / 900]; while (r.advised < most && x > good(r.advised)) r.advised++; return r;
    }
};
