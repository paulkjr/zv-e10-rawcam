// The Light page: tone curve with one curve for all colours and one each for red, green and blue (like DaVinci Resolve),
// knobs with the ticks of the Okie dial, and small live pictures for the ready-made curves.
#pragma once
#import "okie_ui.h"
#include <algorithm>
#include <array>

// ---------------------------------------------------------------- the maths
typedef std::vector<CGPoint> Points;                                       // from black (x = 0) to white (x = 1), sorted by x
struct Curves { Points c[4] = {{{0, 0}, {1, 1}}, {{0, 0}, {1, 1}}, {{0, 0}, {1, 1}}, {{0, 0}, {1, 1}}}; };      // 0 = all colours, 1 red, 2 green, 3 blue
static const int CURVE_N = 1024, PEEK = 6;                                 // size of the table for the graphics chip; every 6th pixel is looked at
static bool straight(const Points &p) { for (auto &q : p) if (fabs(q.x - q.y) > .0005) return false; return p.front().x < .0005 && p.back().x > .9995; }
static bool straight(const Curves &k) { for (auto &p : k.c) if (!straight(p)) return false; return true; }
static bool same(const Points &a, const Points &b) { if (a.size() != b.size()) return false; for (size_t i = 0; i < a.size(); i++) if (fabs(a[i].x - b[i].x) > .002 || fabs(a[i].y - b[i].y) > .002) return false; return true; }
static bool same(const Curves &a, const Curves &b) { for (int i = 0; i < 4; i++) if (!same(a.c[i], b.c[i])) return false; return true; }
// a smooth line through the points that never swings past them (Fritsch-Carlson); flat outside the first and the last point
struct Line {
    Points p; std::vector<double> m;
    Line(const Points &q) : p(q), m(q.size(), 0) {
        size_t n = p.size(); std::vector<double> d(n, 0); for (size_t i = 0; i + 1 < n; i++) d[i] = (p[i + 1].y - p[i].y) / fmax(1e-6, p[i + 1].x - p[i].x);
        m[0] = d[0]; m[n - 1] = d[n - 2]; for (size_t i = 1; i + 1 < n; i++) m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
        for (size_t i = 0; i + 1 < n; i++) { if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; } double a = m[i] / d[i], b = m[i + 1] / d[i], s = a * a + b * b; if (s > 9) { double t = 3 / sqrt(s); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; } }
    }
    double at(double x) const {
        if (x <= p.front().x) return p.front().y; if (x >= p.back().x) return p.back().y; size_t i = 0; while (i + 2 < p.size() && x > p[i + 1].x) i++;
        double h = fmax(1e-6, p[i + 1].x - p[i].x), t = (x - p[i].x) / h, t2 = t * t, t3 = t2 * t; return fmin(1, fmax(0, (2 * t3 - 3 * t2 + 1) * p[i].y + (t3 - 2 * t2 + t) * h * m[i] + (3 * t2 - 2 * t3) * p[i + 1].y + (t3 - t2) * h * m[i + 1]));
    }
};
static std::vector<float> curveTable(const Curves &k, int n) {             // n times red, green, blue, 1. First the curve for all colours, then the one of the colour
    Line a(k.c[0]), r(k.c[1]), g(k.c[2]), b(k.c[3]); std::vector<float> t(n * 4); for (int i = 0; i < n; i++) { double x = a.at(i / (n - 1.0)); t[i * 4] = r.at(x); t[i * 4 + 1] = g.at(x); t[i * 4 + 2] = b.at(x); t[i * 4 + 3] = 1; } return t;
}
static NSString *const CURVE_KEYS[4] = {@"all", @"red", @"green", @"blue"};
static NSDictionary *curveSave(const Curves &k) { NSMutableDictionary *d = [NSMutableDictionary new]; for (int i = 0; i < 4; i++) { NSMutableArray *a = [NSMutableArray new]; for (auto &p : k.c[i]) [a addObject:@[@(round(p.x * 1e4) / 1e4), @(round(p.y * 1e4) / 1e4)]]; d[CURVE_KEYS[i]] = a; } return d; }
static Curves curveRead(id d) {                                            // anything strange in the file = a straight line
    Curves k; if (![d isKindOfClass:NSDictionary.class]) return k;
    for (int i = 0; i < 4; i++) {
        NSArray *a = d[CURVE_KEYS[i]]; if (![a isKindOfClass:NSArray.class] || a.count < 2 || a.count > 16) continue; Points p; bool ok = true; double last = -1;
        for (NSArray *q in a) { if (![q isKindOfClass:NSArray.class] || q.count != 2 || ![q[0] isKindOfClass:NSNumber.class] || ![q[1] isKindOfClass:NSNumber.class]) { ok = false; break; } double x = [q[0] doubleValue], y = [q[1] doubleValue]; if (!(x > last && x >= 0 && x <= 1 && y >= 0 && y <= 1)) { ok = false; break; } last = x; p.push_back(CGPointMake(x, y)); }
        if (ok) k.c[i] = p;
    }
    return k;
}
static Curves curveNamed(int n) { Curves k; if (n == 1) k.c[0] = {{0, .045}, {.25, .262}, {.72, .70}, {1, .93}}; if (n == 2) k.c[0] = {{0, 0}, {.14, .095}, {.40, .44}, {.72, .83}, {1, 1}}; return k; }

// for the graphics chip: the curve itself, and a small copy of the picture before the curve (for the graph and the small pictures)
static NSString *const CURVE_CODE = @R"(
#include <metal_stdlib>
using namespace metal;
kernel void curve(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], constant float4 *t [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    float3 x = clamp(in.read(g).rgb, 0.0f, 1.0f) * 1023.0f; uint3 i = min(uint3(x), 1022u); float3 f = x - float3(i);
    out.write(float4(mix(t[i.r].r, t[i.r + 1].r, f.r), mix(t[i.g].g, t[i.g + 1].g, f.g), mix(t[i.b].b, t[i.b + 1].b, f.b), 1), g);
}
// Full RAW: 12 bit in 2 bytes, little end first, two empty bits at the end. Same scale as the unpacked compressed RAW: black 512, white 16383.
kernel void unpackFull(device const ushort *src [[buffer(0)]], texture2d<float, access::write> out [[texture(0)]], uint2 g [[thread_position_in_grid]])
{
    out.write(float4((float(src[g.y * out.get_width() + g.x]) - 512.0f) / 15871.0f, 0, 0, 1), g);
}
kernel void peek(texture2d<float, access::read> in [[texture(0)]], device uchar4 *out [[buffer(1)]], constant uint &w [[buffer(2)]], constant uint &top [[buffer(3)]], uint2 g [[thread_position_in_grid]])
{
    out[g.y * w + g.x] = uchar4(uchar3(clamp(in.read(g * 6 + 3 + uint2(0, top)).rgb, 0.0f, 1.0f) * 255.0f + 0.5f), 255);
}
// Follow me: a small, brighter copy of the whole wide picture, to look for the person
// S-Log3 / S-Gamut3.Cine (what RawCam makes) -> another picture mode, like the picture profiles in the camera. m0 to m2 = colour space, a and b = shape of the two Cine curves
struct Mode { float4 m0, m1, m2; float a, b; uint gamma, pad; };
kernel void picturemode(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], constant Mode &M [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    if (g.x >= in.get_width() || g.y >= in.get_height()) return;
    float3 code = in.read(g).rgb * 876.0f + 64.0f, lin = select((code - 95.0f) * 0.01125f / (171.2102946929f - 95.0f), pow(10.0f, (code - 420.0f) / 261.5f) * 0.19f - 0.01f, code >= 171.2102946929f);
    float3 v = float3(dot(M.m0.xyz, lin), dot(M.m1.xyz, lin), dot(M.m2.xyz, lin)), p = max(v, 0.0f), o;
    if (M.gamma == 2 || M.gamma == 3) o = M.b * log(1 + M.a * p);                                                      // Cine1, Cine2: close, Sony does not publish them
    else if (M.gamma == 4) { float3 x = v / 0.9f; o = select(x * 3.53881278538813f + 0.030001222851889303f, 0.432699f * log10(155.0f * max(x, 0.0f) / 219.0f + 0.037584f) + 0.646596f, x >= 0); }      // S-Log2
    else if (M.gamma == 5) o = (select(v * (171.2102946929f - 95.0f) / 0.01125f + 95.0f, 420.0f + log10((max(v, 0.01125f) + 0.01f) / 0.19f) * 261.5f, v >= 0.01125f) - 64.0f) / 876.0f;                // S-Log3
    else if (M.gamma == 6) { float3 e = min(p * 0.265f, 1.0f); o = select(sqrt(3 * e), 0.17883277f * log(max(12 * e - 0.28466892f, 1e-4f)) + 0.55991073f, e > 1 / 12.0f); }                           // HLG
    else { p = select(0.35f + 0.65f * (1.0f - exp(-(p - 0.35f) / 0.65f)), p, p < 0.35f); o = select(1.099f * pow(p, 0.45f) - 0.099f, 4.5f * p, p < 0.018f); }                                           // ordinary picture, soft highlights
    out.write(float4(clamp(o, 0.0f, 1.0f), 1), g);
}
kernel void shrink(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], constant uint &top [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    float3 s = 0; for (uint y = 0; y < 6; y += 2) for (uint x = 0; x < 6; x += 2) s += in.read(g * 6 + uint2(x, y + top)).rgb; out.write(float4(s / 9.0f, 1), g);
}
kernel void tile(texture2d<float, access::read> in [[texture(0)]], device uchar4 *out [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    out[g.y * in.get_width() + g.x] = uchar4(uchar3(clamp(in.read(g).rgb, 0.0f, 1.0f) * 255.0f + 0.5f), 255);
}
kernel void see(texture2d<float, access::read> in [[texture(0)]], device uchar4 *out [[buffer(1)]], constant uint &w [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
    float3 s = 0; for (uint y = 0; y < 4; y++) for (uint x = 0; x < 4; x++) s += in.read(g * 4 + uint2(x, y)).rgb;
    s = clamp((s / 16.0f - 0.06f) * 1.7f, 0.0f, 1.0f); out[g.y * w + g.x] = uchar4(uchar3(s.bgr * 255.0f + 0.5f), 255);
}
// 60 pictures per second: only the middle of the picture comes from the camera (1792 x 1008). Makes it 2016 x 1134 again, sharp, without rings along hard edges
kernel void grow(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], uint2 g [[thread_position_in_grid]])
{
    float2 size = float2(in.get_width(), in.get_height()), p = (float2(g) + 0.5f) * size / float2(out.get_width(), out.get_height()) - 0.5f, b = floor(p), f = p - b, f2 = f * f, f3 = f2 * f; int2 last = int2(size) - 1;
    float2 w[4] = { -0.5f * f + f2 - 0.5f * f3, 1 - 2.5f * f2 + 1.5f * f3, 0.5f * f + 2 * f2 - 1.5f * f3, 0.5f * f3 - 0.5f * f2 }; float4 s = 0, lo = 1e9f, hi = -1e9f;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { float4 v = in.read(uint2(clamp(int2(b) + int2(x - 1, y - 1), int2(0), last))); s += v * w[x].x * w[y].y; if ((x == 1 || x == 2) && (y == 1 || y == 2)) { lo = min(lo, v); hi = max(hi, v); } }
    float4 more = (hi - lo) * 0.1f; out.write(clamp(s, lo - more, hi + more), g);
}
kernel void blow(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], uint2 g [[thread_position_in_grid]])
{
    out.write(in.read(uint2(float2(g) * float2(in.get_width(), in.get_height()) / float2(out.get_width(), out.get_height()))), g);
}
// Follow me: the part that goes out. On a whole line every pixel is copied as it is; between two lines (only while it moves) a sharp in-between
kernel void cut(texture2d<float, access::read> in [[texture(0)]], texture2d<float, access::write> out [[texture(1)]], constant float &top [[buffer(1)]], uint2 g [[thread_position_in_grid]])
{
    int y = int(g.y) + int(floor(top)), last = int(in.get_height()) - 1; float f = top - floor(top);
    if (f < 0.002f) { out.write(in.read(uint2(g.x, clamp(y, 0, last))), g); return; }
    float4 k = float4(-0.5f * f + f * f - 0.5f * f * f * f, 1 - 2.5f * f * f + 1.5f * f * f * f, 0.5f * f + 2 * f * f - 1.5f * f * f * f, 0.5f * f * f * f - 0.5f * f * f); float3 s = 0;
    for (int i = 0; i < 4; i++) s += in.read(uint2(g.x, clamp(y - 1 + i, 0, last))).rgb * k[i];
    out.write(float4(clamp(s, 0.0f, 1.0f), 1), g);
}
)";

struct Graph { std::array<float, 256> v[4] = {}; float dark = 0, mid = .3, bright = 1; };      // how often each brightness is in the picture: 0 = brightness, 1 red, 2 green, 3 blue
static Graph countPixels(const uint8_t *p, size_t n) {
    std::array<uint32_t, 256> c[4] = {}; for (size_t i = 0; i < n; i++, p += 4) { c[1][p[0]]++; c[2][p[1]]++; c[3][p[2]]++; c[0][(p[0] * 54 + p[1] * 183 + p[2] * 19) >> 8]++; }
    Graph g; uint32_t sum = 0; bool a = false, b = false; for (int i = 0; i < 256; i++) { sum += c[0][i]; if (!a && sum >= n * .004) { g.dark = i / 255.f; a = true; } if (!b && sum >= n * .5) { g.mid = i / 255.f; b = true; } }
    g.bright = 0; for (int k = 1; k < 4; k++) { uint32_t u = 0; for (int i = 0; i < 256; i++) { u += c[k][i]; if (u >= n * .997) { g.bright = fmaxf(g.bright, i / 255.f); break; } } }      // the brightest single colour, so red neon keeps its colour
    for (int k = 0; k < 4; k++) for (int i = 0; i < 256; i++) { double s = 0, w = 0; for (int j = -4; j <= 4; j++) if (i + j >= 0 && i + j < 256) { double q = exp(-j * j / 6.0); s += q * c[k][i + j]; w += q; } g.v[k][i] = s / w / n; }
    return g;
}

static NSColor *curveColour(int c) { return c == 1 ? rgb(0xF0605A) : c == 2 ? rgb(0x63C27B) : c == 3 ? rgb(0x7397EA) : white(1); }

// ---------------------------------------------------------------- the card with the curve
@interface CurveCard : NSView
@property (nonatomic) int channel; @property (copy) void (^moved)(bool done); @property (copy) void (^began)(void);
- (void)setCurves:(const Curves &)c; - (const Curves &)curves; - (NSRect)box; - (NSRect)button:(int)c; - (void)setGraph:(const Graph &)g; - (void)clear:(int)c;
@end
@implementation CurveCard { Curves k; Graph graph; int picked, hover; bool held, away, any; double ox, oy; CGPoint lastGone; }
- (instancetype)initWithFrame:(NSRect)f { self = [super initWithFrame:f]; picked = hover = -1; self.toolTip = nil; return self; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setCurves:(const Curves &)c { if (held) return; if (!same(k, c)) picked = -1; k = c; self.needsDisplay = YES; }
- (const Curves &)curves { return k; }
- (void)setGraph:(const Graph &)g { for (int c = 0; c < 4; c++) for (int i = 0; i < 256; i++) graph.v[c][i] = any ? graph.v[c][i] * .55f + g.v[c][i] * .45f : g.v[c][i]; any = true; self.needsDisplay = YES; }
- (void)setChannel:(int)c { if (c == _channel) return; _channel = c; picked = hover = -1; self.needsDisplay = YES; }
- (void)clear:(int)c { k.c[c] = {{0, 0}, {1, 1}}; picked = -1; self.needsDisplay = YES; if (self.moved) self.moved(true); }
- (bool)low { return self.bounds.size.width < 300; }      // narrow, in a low window: no words, only the buttons and the graph
- (NSRect)box { NSSize s = self.bounds.size; return [self low] ? NSMakeRect(16, 52, s.width - 32, s.height - 52 - 16) : NSMakeRect(18, 54, s.width - 36, s.height - 54 - 32); }
- (NSRect)button:(int)c { if ([self low]) return c == 4 ? NSMakeRect(self.bounds.size.width - 14 - 28, 14, 30, 28) : c ? NSMakeRect(14 + 46 + (c - 1) * 33, 14, 28, 28) : NSMakeRect(14, 14, 41, 28); CGFloat x = self.bounds.size.width - 14 - 30; if (c == 4) return NSMakeRect(x, 13, 30, 28); x -= 10; for (int i = 3; i >= 0; i--) { CGFloat w = i ? 28 : 42; x -= w; if (i == c) return NSMakeRect(x, 13, w, 28); x -= 6; } return NSZeroRect; }
- (NSPoint)put:(CGPoint)p { NSRect b = [self box]; return NSMakePoint(b.origin.x + p.x * b.size.width, NSMaxY(b) - p.y * b.size.height); }
- (CGPoint)take:(NSPoint)p { NSRect b = [self box]; return CGPointMake((p.x - b.origin.x) / b.size.width, (NSMaxY(b) - p.y) / b.size.height); }
- (int)near:(NSPoint)p { int best = -1; double d = 15; auto &c = k.c[_channel]; for (size_t i = 0; i < c.size(); i++) { NSPoint q = [self put:c[i]]; double e = hypot(q.x - p.x, q.y - p.y); if (e < d) { d = e; best = (int)i; } } return best; }
- (NSBezierPath *)path:(int)c { Line l(k.c[c]); NSBezierPath *p = [NSBezierPath new]; int n = (int)[self box].size.width; for (int i = 0; i <= n; i++) { double x = i / (double)n; NSPoint q = [self put:CGPointMake(x, l.at(x))]; if (i) [p lineToPoint:q]; else [p moveToPoint:q]; } p.lineJoinStyle = NSLineJoinStyleRound; p.lineCapStyle = NSLineCapStyleRound; return p; }
- (void)drawRect:(NSRect)r {
    NSRect b = [self box]; CGFloat w = self.bounds.size.width; [white(.07) setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:18 yRadius:18] fill];
    const bool low = [self low], sel = picked >= 0 && picked < (int)k.c[_channel].size(); NSString *at = !sel ? nil : away ? @"let go to remove" : [NSString stringWithFormat:@"%.0f  →  %.0f", k.c[_channel][picked].x * 100, k.c[_channel][picked].y * 100];
    if (!low) drawText(@"TONE CURVE", NSMakeRect(18, 19, 130, 18), manrope(700, 12.5), white(.7), 1.8);
    for (int c = 0; c < 4; c++) {      // which curve: all colours, red, green, blue
        NSRect q = [self button:c]; NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:q xRadius:14 yRadius:14]; bool on = c == _channel; NSColor *col = curveColour(c); [(on ? col : white(.10)) setFill]; [p fill];
        drawText(@[@"All", @"R", @"G", @"B"][c], NSMakeRect(q.origin.x, q.origin.y + 6, q.size.width, 18), manrope(800, 12), on ? INK : c ? col : white(.8), 0, NSTextAlignmentCenter);
        if (!straight(k.c[c])) { [white(on ? .9 : .6) setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(NSMidX(q) - 2, NSMaxY(q) + 3, 4, 4)] fill]; }      // small dot = this curve is not straight
    }
    NSRect z = [self button:4]; bool flat = straight(k.c[_channel]); [okieIcon(@"refresh", 17, white(flat ? .25 : .8)) drawInRect:NSMakeRect(NSMidX(z) - 8.5, NSMidY(z) - 8.5, 17, 17)];
    NSBezierPath *frame = [NSBezierPath bezierPathWithRoundedRect:b xRadius:10 yRadius:10]; [NSGraphicsContext saveGraphicsState]; [frame addClip]; [rgb(0x1B1A19) setFill]; NSRectFill(b);
    // the live graph: how much of the picture is how bright
    double top = 0; for (int c = _channel ? _channel : 1; c <= (_channel ? _channel : 3); c++) { std::array<float, 256> s = graph.v[c]; std::sort(s.begin(), s.end()); top = fmax(top, s[249]); }
    if (top > 0) {
        CGContextRef x = NSGraphicsContext.currentContext.CGContext; CGContextSetBlendMode(x, kCGBlendModePlusLighter);
        for (int c = _channel ? _channel : 1; c <= (_channel ? _channel : 3); c++) {
            NSBezierPath *p = [NSBezierPath new]; [p moveToPoint:NSMakePoint(b.origin.x, NSMaxY(b))]; for (int i = 0; i < 256; i++) [p lineToPoint:NSMakePoint(b.origin.x + i / 255.0 * b.size.width, NSMaxY(b) - pow(fmin(1, graph.v[c][i] / top), .62) * b.size.height * .86)]; [p lineToPoint:NSMakePoint(NSMaxX(b), NSMaxY(b))]; [p closePath];
            [[curveColour(c) colorWithAlphaComponent:_channel ? .34 : .26] setFill]; [p fill];
        }
        CGContextSetBlendMode(x, kCGBlendModeNormal);
    }
    [white(.07) setFill]; for (int i = 1; i < 4; i++) { NSRectFillUsingOperation(NSMakeRect(round(b.origin.x + b.size.width * i / 4), b.origin.y, 1, b.size.height), NSCompositingOperationSourceOver); NSRectFillUsingOperation(NSMakeRect(b.origin.x, round(b.origin.y + b.size.height * i / 4), b.size.width, 1), NSCompositingOperationSourceOver); }
    NSBezierPath *diag = [NSBezierPath new]; [diag moveToPoint:[self put:CGPointMake(0, 0)]]; [diag lineToPoint:[self put:CGPointMake(1, 1)]]; [white(.13) setStroke]; diag.lineWidth = 1; if (!flat) [diag stroke];
    [NSGraphicsContext restoreGraphicsState]; [white(.10) setStroke]; frame.lineWidth = 1; [frame stroke];
    for (int c = 0; c < 4; c++) if (c != _channel && !straight(k.c[c])) { NSBezierPath *p = [self path:c]; p.lineWidth = 1.5; [[curveColour(c) colorWithAlphaComponent:.45] setStroke]; [p stroke]; }
    NSColor *col = curveColour(_channel); NSBezierPath *line = [self path:_channel]; line.lineWidth = 2.5; [NSGraphicsContext saveGraphicsState]; NSShadow *s = [NSShadow new]; s.shadowColor = [NSColor colorWithWhite:0 alpha:.6]; s.shadowBlurRadius = 5; s.shadowOffset = NSMakeSize(0, -1); [s set]; [col setStroke]; [line stroke]; [NSGraphicsContext restoreGraphicsState];
    auto &c = k.c[_channel]; NSColor *dot = _channel ? col : OKIEBLUE;
    for (size_t i = 0; i < c.size(); i++) { if (away && (int)i == picked) continue; NSPoint q = [self put:c[i]]; CGFloat d = (int)i == picked ? 17 : (int)i == hover ? 16 : 13; NSBezierPath *o = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(q.x - d / 2, q.y - d / 2, d, d)]; [dot setFill]; [o fill]; [white(1) setStroke]; o.lineWidth = 2; [o stroke]; }
    if (low) { if (at && held) drawText(at, NSMakeRect(b.origin.x + 10, b.origin.y + 8, b.size.width - 20, 18), sora(600, 12), white(.9)); return; } CGFloat ly = NSMaxY(b) + 8; NSFont *f = manrope(700, 10.5); drawText(@"BLACK", NSMakeRect(18, ly, 80, 16), f, white(.42), 1.4); drawText(@"WHITE", NSMakeRect(w - 98, ly, 81.4, 16), f, white(.42), 1.4, NSTextAlignmentRight);
    if (at) drawText(at, NSMakeRect(98, ly - 2, w - 196, 18), sora(600, 12), white(.8), 0, NSTextAlignmentCenter);
}
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseMoved:(NSEvent *)e { int h = [self near:[self convertPoint:e.locationInWindow fromView:nil]]; if (h != hover) { hover = h; self.needsDisplay = YES; } }
- (void)mouseExited:(NSEvent *)e { hover = -1; self.needsDisplay = YES; }
- (void)drop:(int)i {      // a point in the middle goes away, black and white go back to their corner
    auto &c = k.c[_channel]; if (i < 0 || i >= (int)c.size()) return; if (self.began) self.began(); if (i == 0) c[0] = {0, 0}; else if (i == (int)c.size() - 1) c.back() = {1, 1}; else c.erase(c.begin() + i); picked = hover = -1; tock(); self.needsDisplay = YES; if (self.moved) self.moved(true);
}
- (void)rightMouseDown:(NSEvent *)e { [self drop:[self near:[self convertPoint:e.locationInWindow fromView:nil]]]; }
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; held = away = false;
    for (int c = 0; c < 5; c++) if (NSPointInRect(p, NSInsetRect([self button:c], -3, -8))) { tock(); if (c < 4) { self.channel = c; return; } if (!straight(k.c[_channel])) { if (self.began) self.began(); [self clear:_channel]; } return; }
    if (!NSPointInRect(p, NSInsetRect([self box], -12, -12))) return; int i = [self near:p]; auto &c = k.c[_channel];
    if (e.clickCount == 2) { if (i >= 0) [self drop:i]; return; }
    if (self.began) self.began();
    if (i < 0) {      // a new point, on the line: nothing jumps until it is pulled
        double x = fmin(.985, fmax(.015, [self take:p].x)); if (c.size() >= 12) return; for (auto &q : c) if (fabs(q.x - x) < .02) return; if (x <= c.front().x || x >= c.back().x) return;
        CGPoint q = {x, Line(c).at(x)}; i = 0; while (c[i].x < x) i++; c.insert(c.begin() + i, q); tock(); if (self.moved) self.moved(false);
    }
    picked = i; held = true; CGPoint t = [self take:p]; ox = t.x - c[i].x; oy = t.y - c[i].y; self.needsDisplay = YES;
}
- (void)mouseDragged:(NSEvent *)e {
    if (!held) return; auto &c = k.c[_channel]; NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; CGPoint t = [self take:p]; int i = picked, n = (int)c.size(); bool end = i == 0 || i == n - 1; NSRect b = [self box];
    bool out = !end && (p.y < b.origin.y - 34 || p.y > NSMaxY(b) + 34 || p.x < b.origin.x - 30 || p.x > NSMaxX(b) + 30); if (out != away) { away = out; tock(); }
    double lo = i ? c[i - 1].x + .015 : 0, hi = i < n - 1 ? c[i + 1].x - .015 : 1; c[i] = CGPointMake(fmin(hi, fmax(lo, t.x - ox)), fmin(1, fmax(0, t.y - oy))); self.needsDisplay = YES; if (self.moved) self.moved(false);
}
- (void)mouseUp:(NSEvent *)e { if (!held) return; held = false; if (away) { away = false; [self drop:picked]; return; } if (self.moved) self.moved(true); self.needsDisplay = YES; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString *)accessibilityLabel { return @"Tone curve"; }
@end

// ---------------------------------------------------------------- a knob: normal is always at the top, left = less, right = more
@interface Turn : NSControl
@property (nonatomic) NSString *key, *name; @property (nonatomic) double lo, hi, def, step, value; @property (copy) NSString *(^show)(double v); @property (copy) void (^moved)(double v); @property (copy) void (^began)(void);
@end
@implementation Turn { bool held, over, pulled, ready; double at, rolled, shown, lift, last_; NSPoint last; CADisplayLink *link; }      // shown = the turn that is drawn, it glides to the value; lift = how much the ticks have grown
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setValue:(double)v { if (v == _value && ready) return; _value = v; if (!ready || !self.window) { ready = true; shown = [self turnOf:v]; } [self move]; }
- (void)move { self.needsDisplay = YES; if (!self.window) return; if (!link) { link = [self displayLinkWithTarget:self selector:@selector(frame:)]; [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; } if (link.paused || last_ == 0) last_ = CACurrentMediaTime(); link.paused = NO; }
- (void)frame:(CADisplayLink *)l {
    double n = CACurrentMediaTime(), dt = fmin(.05, n - last_), t = [self turnOf:self.value], up = held ? 1 : over ? .45 : 0; last_ = n; shown += (t - shown) * (1 - exp(-dt * (held ? 45 : 13))); lift += (up - lift) * (1 - exp(-dt * (up > lift ? 16 : 7)));
    if (fabs(t - shown) < .0015 && fabs(up - lift) < .004) { shown = t; lift = up; link.paused = YES; } self.needsDisplay = YES;
}
- (void)viewWillMoveToWindow:(NSWindow *)w { if (!w) { [link invalidate]; link = nil; shown = [self turnOf:self.value]; lift = 0; held = false; } }
- (double)turnOf:(double)v { return v < self.def ? -(self.def - v) / (self.def - self.lo) : (v - self.def) / (self.hi - self.def); }      // -1 .. 1
- (double)valueOf:(double)t { return t < 0 ? self.def + t * (self.def - self.lo) : self.def + t * (self.hi - self.def); }
- (CGFloat)size { return fmin(self.bounds.size.width - 4, (self.bounds.size.height - 21) / .9); }      // the scale is open at the bottom, the name moves up into the gap
// from outside to inside: the ticks of the dial, its glowing line, a grey metal ring with a dot, a dark middle with the number.
// The line grows from normal (top) to the value; the ticks around the value light up and grow while the knob is turned
- (void)drawRect:(NSRect)r {
    const CGFloat w = self.bounds.size.width, h = self.bounds.size.height, R = [self size] / 2; const bool big = R > 45, hot = held || over; const NSPoint c = NSMakePoint(w / 2, R + 1); const double t = shown; const bool normal = fabs(self.value - self.def) < self.step * .5 && fabs(shown) < .01;
    auto pol = [&](double q, double rad) { double a = q * 140 * M_PI / 180; return NSMakePoint(c.x + sin(a) * rad, c.y - cos(a) * rad); };      // q = -1 .. 1, 0 = top
    auto disc = [&](double rad) { return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x - rad, c.y - rad, 2 * rad, 2 * rad)]; };
    auto arc = [&](double a, double b, double rad) { NSBezierPath *p = [NSBezierPath new]; int n = (int)fmax(2, fabs(b - a) * 70); for (int i = 0; i <= n; i++) { NSPoint m = pol(a + (b - a) * i / n, rad); if (i) [p lineToPoint:m]; else [p moveToPoint:m]; } p.lineCapStyle = NSLineCapStyleRound; p.lineJoinStyle = NSLineJoinStyleRound; return p; };
    const RGB tone = t < 0 ? mixc({110, 165, 255}, {45, 115, 255}, -t) : mixc({255, 180, 75}, {255, 60, 60}, t); NSColor *col = tone.ns();      // my thermostat: less = blue, more = orange, then red
    // sizes (ring = 1): line 1.12, ticks from 1.23 to 2, every second one short and thin
    const int N = big ? 32 : 20; for (int i = -N; i <= N; i++) {
        const double q = i / (double)N, near_ = exp(-pow((q - t) / .10, 2)), up = near_ * (normal ? lift : .30 + .70 * lift); const bool lng = i % 2 == 0, lit = !normal && (t > 0 ? q > -.001 && q <= t + .001 : q < .001 && q >= t - .001);
        NSBezierPath *p = [NSBezierPath new]; [p moveToPoint:pol(q, R * .635)]; [p lineToPoint:pol(q, R * ((lng ? .925 : .83) + (lng ? .07 : .15) * up))]; p.lineWidth = (lng ? (big ? 1.35 : 1) : (big ? .7 : .55)) * (1 + .5 * up);
        NSColor *rest = rgb(0xFAF1F3, lng ? .88 : .36); [(lit ? tone.ns(lng ? 1 : .7) : [rest blendedColorWithFraction:up * .7 ofColor:normal ? white(1) : col]) setStroke]; [p stroke];
    }
    const double lr = R * .575; NSBezierPath *track = arc(-1, 1, lr); track.lineWidth = big ? 2 : 1.5; [white(.13) setStroke]; [track stroke];
    if (!normal) {
        NSBezierPath *g = arc(0, t, lr); const double fat = (big ? 2.6 : 1.9) * (1 + .45 * lift); [NSGraphicsContext saveGraphicsState]; [[NSBezierPath bezierPathWithRect:NSInsetRect(self.bounds, -8, -8)] addClip];
        NSBezierPath *halo = arc(0, t, lr); halo.lineCapStyle = NSLineCapStyleRound; for (int k = 1; k <= 9; k++) { halo.lineWidth = R * .075 * k * (.85 + .3 * lift); [tone.ns((.030 + .022 * lift) * (1.25 - k * .08)) setStroke]; [halo stroke]; }
        for (double k : {1.0, .45}) { NSShadow *s = [NSShadow new]; s.shadowColor = tone.ns(k == 1 ? .55 + .35 * lift : .9); s.shadowBlurRadius = (big ? 13 : 8) * k * (1 + .5 * lift); [s set]; g.lineWidth = fat; [col setStroke]; [g stroke]; }      // the soft light around the line, like on the big wheel
        [NSGraphicsContext restoreGraphicsState]; g.lineWidth = fat; [[col blendedColorWithFraction:.18 ofColor:white(1)] setStroke]; [g stroke];
    } else { NSPoint m = pol(0, lr); [white(.65) setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(m.x - 1.6, m.y - 1.6, 3.2, 3.2)] fill]; }
    const double br = R * .52, ir = R * .42; [NSGraphicsContext saveGraphicsState]; NSShadow *s = [NSShadow new]; s.shadowColor = [NSColor colorWithWhite:0 alpha:.55]; s.shadowBlurRadius = big ? 10 : 6; s.shadowOffset = NSMakeSize(0, big ? -4 : -2); [s set]; [rgb(0x4A4743) setFill]; [disc(br) fill]; [NSGraphicsContext restoreGraphicsState];
    [[[NSGradient alloc] initWithColors:@[rgb(hot ? 0xA9A49D : 0x98938C), rgb(hot ? 0x7D7973 : 0x6E6A65), rgb(hot ? 0x625E59 : 0x55524E)]] drawInBezierPath:disc(br) angle:90]; NSBezierPath *rim = disc(br - .5); rim.lineWidth = 1; [white(.22) setStroke]; [rim stroke];
    [rgb(0x181715) setFill]; [disc(ir) fill]; rim = disc(ir); rim.lineWidth = 1; [[NSColor colorWithWhite:0 alpha:.55] setStroke]; [rim stroke];
    NSPoint k = pol(t, (br + ir) / 2); const double kr = (br - ir) * .30 + .3; [rgb(0x24221F) setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(k.x - kr, k.y - kr, 2 * kr, 2 * kr)] fill];
    if (big) for (int up = -1; up <= 1; up += 2) { NSBezierPath *a = [NSBezierPath new]; double y = c.y - up * ir * .66; [a moveToPoint:NSMakePoint(c.x, y - up * 2.4)]; [a lineToPoint:NSMakePoint(c.x - 4.5, y + up * 2.4)]; [a lineToPoint:NSMakePoint(c.x + 4.5, y + up * 2.4)]; [a closePath]; [white(over ? .55 : .24) setFill]; [a fill]; }
    drawText(self.show ? self.show(self.value) : @"", NSMakeRect(0, c.y - (big ? 10.8 : 7.6), w, 23), sora(600, big ? 16 : 10.5), white(normal ? .72 : 1), 0, NSTextAlignmentCenter);
    drawText(self.name, NSMakeRect(-8, h - 19, w + 16, 19), manrope(700, big ? 13.5 : 11.5), white(.88), 0, NSTextAlignmentCenter);
}
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = true; [self move]; }
- (void)mouseExited:(NSEvent *)e { over = false; [self move]; }
- (void)turnTo:(double)t { t = fmin(1, fmax(-1, t)); double v = fabs(t) < .035 ? self.def : self.lo + round(([self valueOf:t] - self.lo) / self.step) * self.step; v = fmin(self.hi, fmax(self.lo, v)); if (fabs(v - self.value) < self.step * .25) return; if (fabs(v - self.def) < 1e-9 || v <= self.lo || v >= self.hi) tock(); self.value = v; if (self.moved) self.moved(v); }
- (void)mouseDown:(NSEvent *)e { if (self.began) self.began(); NSPoint q = [self convertPoint:e.locationInWindow fromView:nil]; bool arrow = [self size] > 90 && fabs([self size] / 2 + 1 - q.y) > [self size] * .07 && hypot(q.x - self.bounds.size.width / 2, [self size] / 2 + 1 - q.y) < [self size] * .21;
    if (e.clickCount == 2 && !arrow) { held = false; tock(); self.value = self.def; if (self.moved) self.moved(self.def); return; } held = true; pulled = false; at = [self turnOf:self.value]; last = e.locationInWindow; [self move]; }
- (void)mouseDragged:(NSEvent *)e { if (!held) return; NSPoint p = e.locationInWindow; at = fmin(1, fmax(-1, at + ((p.x - last.x) + (p.y - last.y)) / ((e.modifierFlags & NSEventModifierFlagShift) ? 700 : 140))); last = p; pulled = true; [self turnTo:at]; }      // up or right = more; with Shift it turns slowly
- (void)mouseUp:(NSEvent *)e {
    if (held && !pulled) { NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; double R = [self size] / 2, dy = R + 1 - p.y, dx = p.x - self.bounds.size.width / 2; if (R > 45 && hypot(dx, dy) < R * .42 && fabs(dy) > R * .14) { double v = fmin(self.hi, fmax(self.lo, self.value + (dy > 0 ? 1 : -1) * self.step)); if (v != self.value) { tock(); self.value = v; if (self.moved) self.moved(v); } } }      // the small arrows: one step
    held = false; [self move];
}
- (void)scrollWheel:(NSEvent *)e { if (fabs(e.scrollingDeltaX) <= fabs(e.scrollingDeltaY)) { [super scrollWheel:e]; return; } if (e.phase == NSEventPhaseBegan || e.phase == NSEventPhaseNone) { rolled = [self turnOf:self.value]; if (self.began) self.began(); } rolled = fmin(1, fmax(-1, rolled + e.scrollingDeltaX * (e.hasPreciseScrollingDeltas ? 1 : 6) / 220)); [self turnTo:rolled]; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilitySliderRole; }
- (NSString *)accessibilityLabel { return self.name; }
- (id)accessibilityValue { return self.show ? self.show(self.value) : @(self.value); }
- (BOOL)accessibilityPerformIncrement { [self turnTo:[self turnOf:self.value + self.step]]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self turnTo:[self turnOf:self.value - self.step]]; return YES; }
@end

// ---------------------------------------------------------------- a small picture with a name, or an icon with a name
@interface Shot : NSControl @property (nonatomic) NSImage *pic; @property (nonatomic) NSString *icon, *name; @property (nonatomic) BOOL on, inside; @property (copy) void (^act)(void); @end      // inside = the name lies on the picture
@implementation Shot { bool over, down; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setPic:(NSImage *)p { _pic = p; self.needsDisplay = YES; }
- (void)setOn:(BOOL)v { if (v != _on) { _on = v; self.needsDisplay = YES; } }
- (void)setInside:(BOOL)v { if (v != _inside) { _inside = v; self.needsDisplay = YES; } }
- (void)setName:(NSString *)n { if (![n isEqual:_name]) { _name = n; self.needsDisplay = YES; } }
- (void)setIcon:(NSString *)n { if (![n isEqual:_icon]) { _icon = n; self.needsDisplay = YES; } }
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = true; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { over = false; self.needsDisplay = YES; }
- (void)mouseDown:(NSEvent *)e { down = true; self.needsDisplay = YES; }
- (void)mouseUp:(NSEvent *)e { bool go = down && NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], self.bounds); down = false; self.needsDisplay = YES; if (go) { tock(); if (self.act) self.act(); } }
- (void)drawRect:(NSRect)r {
    CGFloat w = self.bounds.size.width, h = self.bounds.size.height, ph = self.inside ? h : h - 21; NSRect q = NSMakeRect(2, 2, w - 4, ph - 4); NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:q xRadius:11 yRadius:11];
    [white(.07 + (over ? .04 : 0) + (down ? .08 : 0)) setFill]; [p fill];
    if (self.pic) { [NSGraphicsContext saveGraphicsState]; [p addClip]; NSSize s = self.pic.size; CGFloat z = fmax(q.size.width / s.width, q.size.height / s.height); [self.pic drawInRect:NSMakeRect(NSMidX(q) - s.width * z / 2, NSMidY(q) - s.height * z / 2, s.width * z, s.height * z) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:self.on || over ? 1 : .82 respectFlipped:YES hints:nil]; [NSGraphicsContext restoreGraphicsState]; }
    if (self.icon) [okieIcon(self.icon, 20, white(.88)) drawInRect:NSMakeRect(w / 2 - 10, 2 + (ph - 4) / 2 - (self.inside ? 18 : 10), 20, 20)];
    if (self.inside && self.pic) { [NSGraphicsContext saveGraphicsState]; [p addClip]; [[[NSGradient alloc] initWithStartingColor:[NSColor colorWithWhite:0 alpha:0] endingColor:[NSColor colorWithWhite:0 alpha:.62]] drawInRect:NSMakeRect(q.origin.x, NSMaxY(q) - 32, q.size.width, 32) angle:90]; [NSGraphicsContext restoreGraphicsState]; }
    if (self.on) { NSBezierPath *o = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(q, -.5, -.5) xRadius:11.5 yRadius:11.5]; o.lineWidth = 2.5; [OKIEBLUE setStroke]; [o stroke]; }
    if (self.inside && self.pic) drawText(self.name, NSMakeRect(11, h - 22, w - 18, 17), manrope(700, 12), white(self.on ? 1 : .85)); else drawText(self.name, NSMakeRect(-6, h - (self.inside ? 22 : 17), w + 12, 17), manrope(self.on ? 700 : 600, self.inside ? 11 : 12), white(self.on ? 1 : .68), 0, NSTextAlignmentCenter);
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return self.name; }
- (BOOL)accessibilityPerformPress { if (self.act) self.act(); return YES; }
@end

// the small copy of the picture, turned upright, cut to 3:2, with a curve on it
static NSImage *shotImage(const std::vector<uint8_t> &px, int w, int h, int turn, const Curves &k) {
    if (px.size() < (size_t)w * h * 4) return nil; std::vector<float> t = curveTable(k, 256); uint8_t m[3][256]; for (int i = 0; i < 256; i++) for (int c = 0; c < 3; c++) m[c][i] = (uint8_t)lround(t[i * 4 + c] * 255);
    bool side = turn % 180 != 0; int uw = side ? h : w, uh = side ? w : h, ow = std::min(uw, uh * 3 / 2), oh = ow * 2 / 3, x0 = (uw - ow) / 2, y0 = (int)((uh - oh) * (side ? .30 : .5)); NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:ow pixelsHigh:oh bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:ow * 4 bitsPerPixel:32]; uint8_t *o = r.bitmapData; if (!o) return nil;
    for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++, o += 4) { int X = x + x0, Y = y + y0, sx, sy; if (turn == 90) { sx = Y; sy = h - 1 - X; } else if (turn == 180) { sx = w - 1 - X; sy = h - 1 - Y; } else if (turn == 270) { sx = w - 1 - Y; sy = X; } else { sx = X; sy = Y; } const uint8_t *s = &px[(size_t)(sy * w + sx) * 4]; o[0] = m[0][s[0]]; o[1] = m[1][s[1]]; o[2] = m[2][s[2]]; o[3] = 255; }
    NSImage *im = [[NSImage alloc] initWithSize:NSMakeSize(ow, oh)]; [im addRepresentation:[r bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: r]; return im;
}
