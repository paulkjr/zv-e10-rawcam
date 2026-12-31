// Follow me. The camera sends a wider RAW picture (3:2, 202 lines more), the app cuts the normal shape out of it and moves the
// cut with the person. No zoom: a sensor pixel stays a picture pixel. The camera hangs on its side, so "lines" are left and right.
// GPL-3.0, like the rest of RawCam.
#pragma once
#import <Vision/Vision.h>
#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#include <atomic>
#include <mutex>
#include <vector>
#include <cmath>

// ---------------------------------------------------------------- the hand of the camera operator
// pos = first line of the cut. Small movements are left alone; when he walks away it starts softly, follows and stops softly, always on a whole line.
struct Pan {
    double pos = -1, vel = 0, aim = 0, mean = 0, longMean = 0, rest = 0; bool going = false, fine = true;      // mean = where he is on average, so dancing on the spot does not move the picture
    static constexpr double CALM = 40, AGAIN = 32, NEAR = 8;             // lines he may be off before anything happens: at rest, on the way, and once after a walk when he stands still again
    static constexpr double PULL = 3.2, FAST = 200, SLOW = .6, LONG = 1.5, WAIT = 2;      // how eager, most lines a second, seconds of the two averages, seconds of rest before that last correction
    void go(double to) { aim = round(to); going = true; rest = 0; }
    double step(double want, double room, double dt, bool follow) {
        want = fmin(room, fmax(0, round(want))); if (pos < 0 || pos > room) { pos = aim = mean = longMean = round(room / 2); vel = 0; going = false; fine = true; } dt = fmin(.1, fmax(.001, dt));
        if (!follow) { mean = longMean = want; fine = true; if (want != aim) go(want); }
        else {
            mean += (want - mean) * (1 - exp(-dt / SLOW)); longMean += (want - longMean) * (1 - exp(-dt / LONG)); if (!going) rest += dt;
            if (fabs(mean - aim) > (going ? AGAIN : CALM)) { go(mean); fine = false; } else if (!going && !fine && rest > WAIT) { fine = true; if (fabs(longMean - aim) > NEAR) go(longMean); }
        }
        if (!going) return pos; const double off = aim - pos;
        vel += (PULL * PULL * off - 2 * PULL * vel) * dt; vel = fmin(FAST, fmax(-FAST, vel)); pos = fmin(room, fmax(0, pos + vel * dt));
        if (fabs(aim - pos) < .4 && fabs(vel) < 5) { pos = aim; vel = 0; going = false; } return pos;
    }
};

// ---------------------------------------------------------------- where is he? Apple's Vision looks at a small copy, on this Mac only
struct Finder {
    enum { EVERY = 5, SMALL = 4 };      // every 5th picture (6 times a second), every 4th pixel
    std::atomic<bool> busy{false}; std::atomic<int> looks{0}, way_{-1}; int none = 0; std::atomic<double> ms{0}; dispatch_queue_t line = dispatch_queue_create("finder", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    std::mutex mu; double at = -100, place = .5, apart = 0; int sure = 0, odd = 0; double saw[2] = {-1, -1};      // saw = the last face and body (for tests). place = where he is, 0 = first line, 1 = last line. apart = from the middle of his body to his face

    struct Hit { double p, size; };
    static double along(CGRect b, int turn) { double x = CGRectGetMidX(b), y = CGRectGetMidY(b); return turn == 90 ? 1 - x : turn == 270 ? x : turn == 180 ? y : 1 - y; }
    static CGImagePropertyOrientation way(int turn) { return turn == 90 ? kCGImagePropertyOrientationRight : turn == 270 ? kCGImagePropertyOrientationLeft : turn == 180 ? kCGImagePropertyOrientationDown : kCGImagePropertyOrientationUp; }
    static const Hit *pick(const std::vector<Hit> &v, double near) { const Hit *b = nullptr; for (auto &h : v) if (!b || (near >= 0 ? fabs(h.p - near) < fabs(b->p - near) : h.size > b->size)) b = &h; return b; }      // the one who was there before, else the biggest

    // bytes = small picture, 4 bytes a pixel. They must stay as they are until busy is false again
    // seen = the way the window shows the picture. The camera may hang another way, so when nobody is found the next way is tried
    void look(const void *bytes, int w, int h, int seen, double t) {
        busy = true;
        dispatch_async(line, ^{ @autoreleasepool {
            const double t0 = CACurrentMediaTime(); CVPixelBufferRef px = nullptr; std::vector<Hit> faces, bodies; const int turn = this->way_ < 0 ? seen : this->way_.load();
            if (CVPixelBufferCreateWithBytes(nullptr, w, h, kCVPixelFormatType_32BGRA, (void *)bytes, w * 4, nullptr, nullptr, nullptr, &px) == kCVReturnSuccess && px) {
                VNDetectFaceRectanglesRequest *f = [VNDetectFaceRectanglesRequest new]; VNDetectHumanRectanglesRequest *b = [VNDetectHumanRectanglesRequest new]; b.upperBodyOnly = YES;
                if ([[[VNImageRequestHandler alloc] initWithCVPixelBuffer:px orientation:way(turn) options:@{}] performRequests:@[f, b] error:nil]) {
                    auto add = [&](VNDetectedObjectObservation *o, std::vector<Hit> &v) { if (o.confidence >= .5 && o.boundingBox.size.width > .03) v.push_back({along(o.boundingBox, turn), o.boundingBox.size.width * o.boundingBox.size.height}); };
                    for (VNFaceObservation *o in f.results) add(o, faces); for (VNHumanObservation *o in b.results) add(o, bodies); }
                CVPixelBufferRelease(px);
            }
            if (faces.size() || bodies.size()) { this->way_ = turn; this->none = 0; } else if (++this->none >= 6) { this->none = 0; this->way_ = turn == 90 ? 0 : turn == 0 ? 270 : turn == 270 ? 180 : 90; }
            this->found(faces, bodies, t); this->ms = (CACurrentMediaTime() - t0) * 1000; this->looks++; this->busy = false;
        } });
    }
    void found(const std::vector<Hit> &faces, const std::vector<Hit> &bodies, double t) {
        std::lock_guard<std::mutex> l(mu); const bool known = sure >= 3 && t - at < 3; const Hit *f = pick(faces, known ? place : -1), *b = pick(bodies, known ? place - apart : f ? f->p : -1); saw[0] = f ? f->p : -1; saw[1] = b ? b->p : -1; if (!f && !b) return;
        if (f && b && fabs(f->p - b->p) < .3) apart += (f->p - b->p - apart) * .3; const double p = f ? f->p : b->p + apart;
        if (!known) { if (t - at > 3 || fabs(p - place) > .1) sure = 0; sure++; place = p; at = t; odd = 0; return; }      // nobody was there: only after three looks at the same place, so a statue that is taken for a face once does nothing
        if (fabs(p - place) > .2 && ++odd < 3) return; odd = 0;      // a jump must show three times
        place += (p - place) * .45; at = t;
    }
    void forget() { std::lock_guard<std::mutex> l(mu); at = -100; sure = odd = 0; apart = 0; }
    // the first line of the cut that puts him in the middle. rows = lines that come, cut = lines that go out. Nobody for 5 seconds: the middle
    double want(double t, int rows, int cut, bool *there = nullptr) {
        const int turn = way_ < 0 ? 90 : way_.load();
        std::lock_guard<std::mutex> l(mu); const bool k = sure >= 3 && t - at < 5; if (there) *there = k; if (!k) return (rows - cut) / 2.; const double aim = turn % 180 ? .5 : .4;      // upright camera: up and down, with the face a little above the middle
        return place * rows - (turn == 180 ? 1 - aim : aim) * cut;
    }
};
