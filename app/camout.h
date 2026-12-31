// RawCam's picture and sound for other apps.
//
// CamOut = the picture as a camera in FaceTime, Zoom, a browser ... An own camera needs a paid Apple developer account, but
// OBS brings one along ("OBS Virtual Camera"), it stays on the Mac when OBS is closed, and it takes pictures from any app.
// It says it is 1920 x 1080. An upright picture (1080 x 1920) goes through too, but not every app shows it right.
// While OBS is open RawCam keeps its hands off: the camera belongs to OBS then (a live could hang on it).
//
// Ears = the sound of the camera's microphone (the plugin sends it with the pictures), played to an output of this Mac.
#pragma once
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreMediaIO/CMIOHardware.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <atomic>
#include <cstring>
#include <vector>

struct CamOut {
    enum { OFF, TAKEN, MISSING, BROKEN, LIVE };      // TAKEN = OBS is open. MISSING = OBS never installed its camera
    std::atomic<int> state{OFF}; std::atomic<bool> want{false}, obs{false}; std::atomic<uint32_t> sent{0}, noRoom{0};
    dispatch_queue_t line = dispatch_queue_create("camera for other apps", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));      // everything below happens on this line
    CMIOObjectID dev = 0; CMIOStreamID sink = 0; CMSimpleQueueRef q = nullptr; bool running = false; int stuck = 0;

    static CMIOObjectID find() {
        CMIOObjectPropertyAddress a{kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal, kCMIOObjectPropertyElementMain}; UInt32 n = 0, u = 0; if (CMIOObjectGetPropertyDataSize(kCMIOObjectSystemObject, &a, 0, nullptr, &n) || !n) return 0;
        std::vector<CMIOObjectID> d(n / 4); if (CMIOObjectGetPropertyData(kCMIOObjectSystemObject, &a, 0, nullptr, n, &u, d.data())) return 0; a.mSelector = kCMIODevicePropertyDeviceUID;
        for (CMIOObjectID o : d) { CFStringRef s = nullptr; if (!CMIOObjectGetPropertyData(o, &a, 0, nullptr, sizeof s, &u, &s) && s) { const bool yes = CFEqual(s, CFSTR("7626645E-4425-469E-9D8B-97E0FA59AC75")); CFRelease(s); if (yes) return o; } } return 0;
    }
    static CMIOStreamID sinkOf(CMIOObjectID d) {      // the camera has two streams: one gives pictures (direction 1), one takes them (0)
        CMIOObjectPropertyAddress a{kCMIODevicePropertyStreams, kCMIOObjectPropertyScopeGlobal, kCMIOObjectPropertyElementMain}; UInt32 n = 0, u = 0; if (CMIOObjectGetPropertyDataSize(d, &a, 0, nullptr, &n) || !n) return 0;
        std::vector<CMIOStreamID> s(n / 4); if (CMIOObjectGetPropertyData(d, &a, 0, nullptr, n, &u, s.data())) return 0; a.mSelector = kCMIOStreamPropertyDirection;
        for (CMIOStreamID x : s) { UInt32 way = 9; if (!CMIOObjectGetPropertyData(x, &a, 0, nullptr, 4, &u, &way) && way == 0) return x; } return 0;
    }
    void letGo() { if (running) { CMIODeviceStopStream(dev, sink); running = false; } if (q) { CFRelease(q); q = nullptr; } dev = 0; sink = 0; }
    void tend() {      // start or stop, whatever fits now. Called when something changes and once a second
        if (!want || obs) { if (running) { letGo(); say("camera for other apps: off"); } state = want ? TAKEN : OFF; return; }
        if (running && stuck < 120) return; if (running) { say("camera for other apps: it stopped taking pictures, trying again"); letGo(); } stuck = 0;
        if (!(dev = find()) || !(sink = sinkOf(dev))) { dev = 0; state = MISSING; return; }
        OSStatus r = CMIOStreamCopyBufferQueue(sink, [](CMIOStreamID, void *, void *) {}, nullptr, &q); if (!r && q) r = CMIODeviceStartStream(dev, sink); if (r || !q) { say("camera for other apps: %d", (int)r); letGo(); state = BROKEN; return; }
        running = true; state = LIVE; say("camera for other apps: on");
    }
    void change() { dispatch_async(line, ^{ tend(); }); }
    void changeNow() { dispatch_sync(line, ^{ tend(); }); }
    void put(CVPixelBufferRef p, double at) {      // takes over the reference
        dispatch_async(line, ^{
            CMVideoFormatDescriptionRef f = nullptr; CMSampleBufferRef s = nullptr;
            if (running && q && !CMVideoFormatDescriptionCreateForImageBuffer(nullptr, p, &f)) {
                CMSampleTimingInfo t{kCMTimeInvalid, CMTimeMakeWithSeconds(at, 1000000000), kCMTimeInvalid};
                if (!CMSampleBufferCreateReadyWithImageBuffer(nullptr, p, f, &t, &s)) { if (CMSimpleQueueEnqueue(q, s)) { CFRelease(s); noRoom++; stuck++; } else { sent++; stuck = 0; } }      // the other side gives the reference back
            }
            if (f) CFRelease(f); CVPixelBufferRelease(p);
        });
    }
};

// How the picture is laid into the camera. The numbers are the same as in CAM_CODE
struct Lay { uint32_t w, h; int32_t turn; float place; };
static NSString *const CAM_CODE = @R"(
#include <metal_stdlib>
using namespace metal;
struct Lay { uint w, h; int turn; float place; };
constexpr sampler S(coord::normalized, address::clamp_to_edge, filter::linear);
static float2 turned(float2 u, int t) { return t == 90 ? float2(u.y, 1 - u.x) : t == 180 ? 1 - u : t == 270 ? float2(1 - u.y, u.x) : u; }      // upright picture -> sensor picture
// sharp enlarging (Catmull-Rom, 9 looks)
static float3 sharp(texture2d<float, access::sample> t, float2 uv)
{
    float2 z = float2(t.get_width(), t.get_height()), p = uv * z, c = floor(p - 0.5f) + 0.5f, f = p - c;
    float2 a = f * (-0.5f + f * (1 - 0.5f * f)), b = 1 + f * f * (-2.5f + 1.5f * f), d = f * (0.5f + f * (2 - 1.5f * f)), e = f * f * (-0.5f + 0.5f * f), m = b + d;
    float2 x0 = (c - 1) / z, x1 = (c + d / m) / z, x2 = (c + 2) / z;
    float3 o = t.sample(S, float2(x0.x, x0.y)).rgb * a.x * a.y + t.sample(S, float2(x1.x, x0.y)).rgb * m.x * a.y + t.sample(S, float2(x2.x, x0.y)).rgb * e.x * a.y
             + t.sample(S, float2(x0.x, x1.y)).rgb * a.x * m.y + t.sample(S, float2(x1.x, x1.y)).rgb * m.x * m.y + t.sample(S, float2(x2.x, x1.y)).rgb * e.x * m.y
             + t.sample(S, float2(x0.x, x2.y)).rgb * a.x * e.y + t.sample(S, float2(x1.x, x2.y)).rgb * m.x * e.y + t.sample(S, float2(x2.x, x2.y)).rgb * e.x * e.y;
    return saturate(o);
}
kernel void camlay(texture2d<float, access::sample> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], constant Lay &l [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    float2 size = float2(l.w, l.h), o = (float2(g) + 0.5f) / size, z = float2(in.get_width(), in.get_height()), up = l.turn % 180 ? z.yx : z, k2 = size / up;
    float k = max(k2.x, k2.y); float2 part = size / (up * k), u = (1 - part) * l.place + o * part; float3 c;
    if (k >= 0.75f) c = sharp(in, turned(u, l.turn));
    else { float2 h = 0.25f / size * part; c = (in.sample(S, turned(u + h, l.turn)).rgb + in.sample(S, turned(u - h, l.turn)).rgb + in.sample(S, turned(u + float2(h.x, -h.y), l.turn)).rgb + in.sample(S, turned(u + float2(-h.x, h.y), l.turn)).rgb) / 4; }
    out.write(float4(saturate(c), 1), g);
})";

struct Ears {
    static const uint32_t ROOM = 1 << 17, RATE = 48000;      // 2.7 seconds of stereo
    static constexpr double AIR = .12;      // so long the sound waits. At 60 the camera sends nothing for about 50 ms every 2 seconds, with 90 ms there was a hole
    std::vector<int16_t> ring = std::vector<int16_t>(ROOM * 2); std::atomic<uint64_t> in{0}; std::atomic<bool> on{false}, broken{false}; std::atomic<int> gaps{0}, jumps{0}; std::atomic<double> wait{0}, late{AIR}; std::atomic<float> loud{0}; std::atomic<uint64_t> bytes{0};
    AudioUnit unit = nullptr; double at = 0, fill = 0, pace = 1; std::atomic<float> tops[2] = {0, 0}; std::atomic<double> heard{0}; bool playing = false; float lastL = 0, lastR = 0;

    // from the camera thread
    void put(const uint8_t *p, uint32_t n) {
        bytes += n; heard = now(); uint64_t w = in.load(std::memory_order_relaxed); const uint32_t f = n / 4; int16_t s[2]; int t2[2] = {0, 0}; const bool keep = on;
        for (uint32_t i = 0; i < f; i++) { memcpy(s, p + i * 4, 4); for (int c = 0; c < 2; c++) t2[c] = std::max(t2[c], abs((int)s[c])); if (keep) memcpy(&ring[(w + i) % ROOM * 2], s, 4); }
        const int top = std::max(t2[0], t2[1]); for (int c = 0; c < 2; c++) { float v = tops[c].load(); while (v < t2[c] / 32768.f && !tops[c].compare_exchange_weak(v, t2[c] / 32768.f)) {} } if (!keep) return;
        in.store(w + f, std::memory_order_release); loud = std::max(top / 32768.f, loud * .85f);
    }
    // from the sound output. The camera and the output each have their own clock, so the speed follows a tiny bit (up to 0.4 %, nobody hears that)
    static OSStatus play(void *me, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 n, AudioBufferList *o) { ((Ears *)me)->fillIn(n, (float *)o->mBuffers[0].mData, (float *)o->mBuffers[1].mData); return noErr; }
    void fillIn(uint32_t n, float *l, float *r) {
        const uint64_t w = in.load(std::memory_order_acquire); double have = (double)w - at; const double aim = late.load() * RATE;
        if (at > w || have > ROOM * .7) { at = (double)w; have = 0; playing = false; }
        if (!playing && have >= aim) { at = (double)w - aim; have = fill = aim; playing = true; }
        if (playing && have > aim + RATE * .25) { at = (double)w - aim; have = fill = aim; jumps++; }      // too much waiting (the picture stood still): jump to now
        if (playing) { fill += (have - fill) * fmin(1, n / (RATE * 1.5)); pace = 1 + fmax(-.004, fmin(.004, (fill - aim) / RATE * .08)); }
        for (uint32_t i = 0; i < n; i++) {
            if (playing && at + 3 >= w) { playing = false; gaps++; late = fmin(.25, late + .02); }      // ran dry: a little more air from now on
            if (!playing) { lastL *= .995f; lastR *= .995f; l[i] = lastL; r[i] = lastR; continue; }      // fades out instead of a click
            const uint64_t k = (uint64_t)at; const float t = (float)(at - k); auto s = [&](int j, int c) { return ring[(k + j) % ROOM * 2 + c] / 32768.f; };
            auto h = [&](int c) { const float a = s(0, c), b = s(1, c), d = s(2, c), e = s(3, c); return b + .5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a))); }; l[i] = lastL = h(0); r[i] = lastR = h(1); at += pace;
        }
        wait = have / RATE;
    }
    std::thread fileT; std::atomic<bool> toFile{false};
    bool startFile(const char *path) {      // only for tests: the sound goes into a file (48 kHz, stereo, 32-bit float) at the speed of a real output, and nobody hears it
        stop(); FILE *f = fopen(path, "wb"); if (!f) return false; at = (double)in.load(); playing = false; fill = 0; pace = 1; late = AIR; gaps = jumps = 0; on = toFile = true;
        fileT = std::thread([this, f] { float l[480], r[480], b[960]; double next = now(); while (toFile) { fillIn(480, l, r); for (int i = 0; i < 480; i++) { b[2 * i] = l[i]; b[2 * i + 1] = r[i]; } fwrite(b, 4, 960, f); next += .01; const double d = next - now(); if (d > 0) usleep((useconds_t)(d * 1e6)); } fclose(f); }); return true;
    }
    void stop() { on = false; toFile = false; if (fileT.joinable()) fileT.join(); if (unit) { AudioOutputUnitStop(unit); AudioUnitUninitialize(unit); AudioComponentInstanceDispose(unit); unit = nullptr; } }
    bool start(AudioDeviceID d) {
        stop(); AudioComponentDescription c{kAudioUnitType_Output, kAudioUnitSubType_HALOutput, kAudioUnitManufacturer_Apple, 0, 0}; AudioComponent k = AudioComponentFindNext(nullptr, &c); if (!k || AudioComponentInstanceNew(k, &unit)) { unit = nullptr; broken = true; return false; }
        AudioStreamBasicDescription f{(Float64)RATE, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved, 4, 1, 4, 2, 32, 0}; AURenderCallbackStruct cb{play, this};
        OSStatus e = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &d, sizeof d); if (!e) e = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f); if (!e) e = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
        if (!e) e = AudioUnitInitialize(unit); at = (double)in.load(); playing = false; fill = 0; pace = 1; late = AIR; gaps = jumps = 0; if (!e) { on = true; e = AudioOutputUnitStart(unit); } if (e) { say("sound: this output does not work (%d)", (int)e); stop(); } return !(broken = e != 0);
    }
    struct Way { AudioDeviceID id; std::string uid, name; };
    static std::string word(AudioDeviceID d, AudioObjectPropertySelector s) { AudioObjectPropertyAddress a{s, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain}; CFStringRef t = nullptr; UInt32 n = sizeof t; if (AudioObjectGetPropertyData(d, &a, 0, nullptr, &n, &t) || !t) return ""; char b[512] = ""; CFStringGetCString(t, b, sizeof b, kCFStringEncodingUTF8); CFRelease(t); return b; }
    static std::vector<Way> ways() {      // every output of this Mac, only read
        AudioObjectPropertyAddress a{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain}; UInt32 n = 0; std::vector<Way> o; if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &n) || !n) return o; std::vector<AudioDeviceID> d(n / 4); if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, d.data())) return o; d.resize(n / 4);
        for (AudioDeviceID x : d) { AudioObjectPropertyAddress s{kAudioDevicePropertyStreams, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain}; UInt32 m = 0, hid = 0, z = 4; if (AudioObjectGetPropertyDataSize(x, &s, 0, nullptr, &m) || !m) continue; AudioObjectPropertyAddress h{kAudioDevicePropertyIsHidden, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain}; AudioObjectGetPropertyData(x, &h, 0, nullptr, &z, &hid); if (!hid) o.push_back({x, word(x, kAudioDevicePropertyDeviceUID), word(x, kAudioObjectPropertyName)}); }
        return o;
    }
};
static Ears ears;
