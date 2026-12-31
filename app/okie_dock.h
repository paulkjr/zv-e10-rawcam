// One icon for all the buttons on the picture.
// The mouse on it, or a click, opens it. A lighter piece of glass follows the mouse and says what the icon under it does. Its front edge leads, so it
// stretches and gets flatter on the way, a pale one runs after it, it goes a little too far and comes back, and the new icon hops. No lines around the glass.
// The glass is our own (macOS shows none when "Reduce transparency" is on): a blurred small copy of the live picture, bent at the edges like a lens.
static NSString *const GLASS_CODE = @R"(
#include <metal_stdlib>
using namespace metal;
struct Glass { float4 uvx, uvy, pill, tail, back; float2 size; float scale, left, soft, open; };      // uvx, uvy = from a place in the bar to a place in the picture; pill, tail = left, right, height, strength
static float capsule(float2 p, float x0, float x1, float h, float mid, thread float2 &n) { float r = min(h, x1 - x0) / 2; float2 c = float2(clamp(p.x, x0 + r, x1 - r), clamp(p.y, mid - h / 2 + r, mid + h / 2 - r)), d = p - c; float l = length(d); n = l > 1e-4 ? d / l : float2(0, -1); return l - r; }
static float3 behind(texture2d<float> t, constant Glass &g, float2 p) {
    constexpr sampler s(filter::linear, address::clamp_to_edge); float2 uv = float2(dot(g.uvx.xyz, float3(p, 1)), dot(g.uvy.xyz, float3(p, 1))); float2 w = float2(length(g.uvx.xy), length(g.uvy.xy)) * g.soft, in = smoothstep(-w, w, uv) * smoothstep(-w, w, 1 - uv); return mix(g.back.rgb, t.sample(s, uv).rgb, in.x * in.y);
}
kernel void glass(texture2d<float> t [[texture(0)]], texture2d<float, access::write> o [[texture(1)]], constant Glass &g [[buffer(0)]], uint2 i [[thread_position_in_grid]]) {
    if (i.x >= o.get_width() || i.y >= o.get_height()) return; const float2 p = (float2(i) + .5) / g.scale; const float mid = g.size.y / 2; float2 n, m; const float d = capsule(p, g.left, g.size.x, g.size.y, mid, n), a = clamp(.5 - d * g.scale, 0., 1.); if (a <= 0) { o.write(float4(0), i); return; }
    const float e = clamp(1 + d / 15, 0., 1.); float2 q = p - n * 20 * e * e * e;                                             // the edge bends the picture
    const float dp = capsule(p, g.pill.x, g.pill.y, g.pill.z, mid, m), in = clamp(.5 - dp * g.scale, 0., 1.) * g.pill.w, ep = clamp(1 + dp / 13, 0., 1.); q = mix(q, p - m * 17 * ep * ep * ep, in);
    float3 c = behind(t, g, q); const float y = dot(c, float3(.21, .72, .07)); c = max(0., mix(float3(y), c, 1.3)) * mix(.92, .46, smoothstep(.12, .85, y)); c += mix(.085, .045, p.y / g.size.y);      // a bright picture gets darker, so the white icons can be read
    c += .05 * e * e * (1 - p.y / g.size.y);                                                                                  // light from above, very soft. No line
    const float dt = capsule(p, g.tail.x, g.tail.y, g.tail.z, mid, m), tail = clamp(.5 - dt * g.scale, 0., 1.) * g.tail.w; c += .06 * tail * (1 - in);
    c = mix(c, c * 1.2 + mix(.135, .07, clamp((p.y - mid) / g.pill.z + .5, 0., 1.)), in); o.write(float4(min(c, 1.) * a, a), i);
}
)";
struct GlassMap { float x[4], y[4]; };
struct Springy { double x = 0, v = 0; bool go(double to, double w, double z, double d) { for (int i = 0; i < 4; i++) { const double h = d / 4; v += (w * w * (to - x) - 2 * z * w * v) * h; x += v * h; } if (fabs(to - x) < .02 && fabs(v) < .5) { x = to; v = 0; return false; } return true; } };
@interface Dock : NSView
@property (copy) void (^moved)(double left, double open);      // where its left edge is now, 0 = closed, 1 = open
- (instancetype)initWithTaps:(NSArray<Tap *> *)t names:(NSArray<NSString *> *)n narrow:(NSArray<NSString *> *)s dots:(NSIndexSet *)d;
- (void)rightAt:(CGFloat)r top:(CGFloat)y room:(CGFloat)w;      // right edge, top, and how wide it may get
- (void)open:(bool)o; - (void)point:(double)x;      // x from its left edge
- (bool)step:(double)d;
- (void)device:(id<MTLDevice>)d queue:(id<MTLCommandQueue>)q;
@property (nonatomic) id<MTLTexture> picture; @property (copy) GlassMap (^map)(void);      // the blurred picture, and where the bar lies on it
- (void)paint;
- (bool)seen;
@end
@interface DockInk : NSView @property (weak) Dock *dock; @end
@implementation Dock {
    NSArray<Tap *> *taps; NSArray<NSString *> *names, *longs, *shorts; NSIndexSet *dots; CAMetalLayer *glass; id<MTLCommandQueue> cq; id<MTLComputePipelineState> pipe; DockInk *ink; CADisplayLink *link; NSTimer *shut; double last, since;
    @public Springy gate, L, R, gL, gR, word; std::vector<Springy> at, hop; bool isOpen, down, frozen; int pick, was; double pitch, wide, full; unsigned lit;
}
- (instancetype)initWithTaps:(NSArray<Tap *> *)t names:(NSArray<NSString *> *)n narrow:(NSArray<NSString *> *)s dots:(NSIndexSet *)d {
    self = [super initWithFrame:NSMakeRect(0, 0, 300, 44)]; taps = t; names = longs = n; shorts = s; dots = d; at.resize(t.count); hop.resize(t.count); pick = was = (int)t.count - 1; pitch = 42; wide = 110; full = 300;
    self.wantsLayer = YES; ink = [DockInk new]; ink.dock = self; [self addSubview:ink]; self.accessibilityLabel = @"Options"; return self;
}
- (void)device:(id<MTLDevice>)d queue:(id<MTLCommandQueue>)q {
    NSError *e; pipe = [d newComputePipelineStateWithFunction:[[d newLibraryWithSource:GLASS_CODE options:nil error:&e] newFunctionWithName:@"glass"] error:&e]; if (!pipe) { NSLog(@"glass: %@", e.localizedDescription); return; }
    cq = q; glass = [CAMetalLayer layer]; glass.device = d; glass.pixelFormat = MTLPixelFormatBGRA8Unorm; glass.framebufferOnly = NO; glass.opaque = NO; glass.presentsWithTransaction = YES; [self.layer insertSublayer:glass atIndex:0]; [self place];
}
- (void)place { if (!glass) return; const double s = self.window.backingScaleFactor ?: 2; [CATransaction begin]; [CATransaction setDisableActions:YES]; glass.frame = self.bounds; glass.contentsScale = s; glass.drawableSize = CGSizeMake(self.bounds.size.width * s, 44 * s); [CATransaction commit]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; [self place]; }
- (bool)seen { return !self.hidden && self.alphaValue > 0; }
- (void)paint {      // the glass and what lies on it change in the same moment
    if (!glass || !self.picture || !self.map || ![self seen]) return; id<CAMetalDrawable> o = [glass nextDrawable]; if (!o) return; const double w = self.bounds.size.width, z = fmin(1, fmax(0, gate.x)), ow = R.x - L.x, st = fmin(.5, fmax(0, ow / wide - 1)), far = fmin(1, (fabs(gL.x - L.x) + fabs(gR.x - R.x)) / 40);
    struct { float x[4], y[4], pill[4], tail[4], back[4], size[2], scale, left, soft, open; } g; const GlassMap m = self.map(); memcpy(g.x, m.x, 16); memcpy(g.y, m.y, 16); g.size[0] = w; g.size[1] = 44; g.scale = glass.contentsScale; g.left = [self left]; g.soft = 14; g.open = z;
    const float a[4] = {(float)L.x, (float)fmax(R.x, L.x + 30), (float)(36 * (1 - .34 * st) - (down ? 2 : 0)), (float)z}, b[4] = {(float)gL.x, (float)fmax(gR.x, gL.x + 30), 34, (float)(z * far)}, k[4] = {.055, .05, .047, 1}; memcpy(g.pill, a, 16); memcpy(g.tail, b, 16); memcpy(g.back, k, 16);
    id<MTLCommandBuffer> c = [cq commandBuffer]; id<MTLComputeCommandEncoder> e = [c computeCommandEncoder]; [e setComputePipelineState:pipe]; [e setTexture:self.picture atIndex:0]; [e setTexture:o.texture atIndex:1]; [e setBytes:&g length:sizeof g atIndex:0]; [e dispatchThreadgroups:MTLSizeMake((o.texture.width + 15) / 16, (o.texture.height + 15) / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)]; [e endEncoding]; [c commit]; [c waitUntilScheduled]; [o present];
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (double)left { return self.bounds.size.width - 44 - (full - 44) * gate.x; }
- (NSView *)hitTest:(NSPoint)p { const NSPoint q = [self convertPoint:p fromView:self.superview]; return !self.hidden && self.alphaValue > .1 && NSPointInRect(q, NSMakeRect([self left], 0, self.bounds.size.width - [self left], 44)) ? self : nil; }
- (double)slot:(int)i { return self.bounds.size.width - full + 4 + i * pitch + (i > pick ? wide - pitch : 0); }      // left edge of place i
- (double)rest:(int)i { return [self slot:i] + (i == pick ? 23 : pitch / 2); }                                        // middle of its icon
- (void)rightAt:(CGFloat)r top:(CGFloat)y room:(CGFloat)room {
    const int n = (int)taps.count; NSDictionary *f = @{NSFontAttributeName: [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold]}; auto most = [&](NSArray<NSString *> *a) { double w = 0; for (NSString *s in a) w = fmax(w, ceil([s sizeWithAttributes:f].width)); return w; };
    names = longs; pitch = 44; wide = 54 + most(names); if (8 + (n - 1) * pitch + wide > room) { names = shorts; wide = 50 + most(names); pitch = fmax(30, fmin(44, (room - 8 - wide) / (n - 1))); } full = 8 + (n - 1) * pitch + wide;
    const NSRect was_ = self.frame, now_ = NSMakeRect(r - full, y, full, 44); if (NSEqualRects(was_, now_)) return; self.frame = now_; ink.frame = self.bounds; [self place]; [self jump];
}
- (void)jump { for (int i = 0; i < (int)at.size(); i++) at[i] = {[self rest:i], 0}; L = gL = {[self slot:pick], 0}; R = gR = {[self slot:pick] + wide, 0}; word = {1, 0}; [self step:0]; }
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)viewDidMoveToWindow { if (self.window && !link) { link = [self displayLinkWithTarget:self selector:@selector(frame:)]; link.paused = YES; [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; } }
- (void)frame:(CADisplayLink *)l { const double t = CACurrentMediaTime(), d = fmin(1 / 30., t - last); last = t; if (![self step:d]) link.paused = YES; }
- (void)wake { if (link.paused && !frozen) { last = CACurrentMediaTime(); link.paused = NO; } }
- (void)open:(bool)o {
    [shut invalidate]; shut = nil; if (o == isOpen) return; isOpen = o; since = CACurrentMediaTime(); if (o) { pick = was = (int)taps.count - 1; [self jump]; L = gL = {self.bounds.size.width - 40, 0}; hop[pick].v = -120; }      // the glass grows out of the icon
    [self wake];
}
- (void)point:(double)x {      // which icon is the mouse on. The open one is wider, so it never jumps back and forth
    const int n = (int)taps.count; int i = pick; const double a = [self slot:pick]; if (x < a) i = pick - 1 - (int)floor((a - x) / pitch); else if (x > a + wide) i = pick + 1 + (int)floor((x - a - wide) / pitch); i = MIN(n - 1, MAX(0, i)); if (i == pick) return;
    was = pick; pick = i; word = {0, 0}; hop[i].v = -120; [NSHapticFeedbackManager.defaultPerformer performFeedbackPattern:NSHapticFeedbackPatternAlignment performanceTime:NSHapticFeedbackPerformanceTimeNow]; [self wake];
}
- (bool)step:(double)d {
    bool go = gate.go(isOpen, 15, .82, d); const double a = [self slot:pick], b = a + wide; const bool right = a + b > L.x + R.x;      // the edge in front is faster
    go |= L.go(a, right ? 13.5 : 19, .76, d); go |= R.go(b, right ? 19 : 13.5, .76, d); go |= gL.go(a, 11, 1, d); go |= gR.go(b, 11, 1, d); go |= word.go(1, 13, 1, d);
    for (int i = 0; i < (int)at.size(); i++) { go |= at[i].go([self rest:i], 17, .8, d); go |= hop[i].go(0, 24, .42, d); }
    const double l = [self left]; [self paint]; ink.needsDisplay = YES; if (self.moved) self.moved(NSMinX(self.frame) + l, fmin(1, fmax(0, gate.x))); return go;
}
- (void)mouseEntered:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseMoved:(NSEvent *)e {
    const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; const bool in = p.y >= -4 && p.y <= 48 && p.x >= [self left] - 4 && p.x <= self.bounds.size.width + 4;
    if (in) { if (!isOpen) [self open:true]; else { [shut invalidate]; shut = nil; } [self point:p.x]; } else if (isOpen && !shut) [self later];
}
- (void)mouseExited:(NSEvent *)e { if (isOpen) [self later]; }
- (void)later { [shut invalidate]; __weak Dock *me = self; shut = [NSTimer scheduledTimerWithTimeInterval:.4 repeats:NO block:^(NSTimer *t) { [me open:false]; }]; }
- (void)mouseDown:(NSEvent *)e { [self open:true]; if (CACurrentMediaTime() - since < .3) return; down = true;      // a quick click on the icon only opens it
    [self point:[self convertPoint:e.locationInWindow fromView:nil].x]; [self wake]; }
- (void)mouseUp:(NSEvent *)e {
    if (!down) return; down = false; [self wake]; const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; if (!NSPointInRect(p, self.bounds)) return; hop[pick].v = -120; tock(); Tap *t = taps[pick]; if (t.act) t.act();
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityToolbarRole; }
- (NSArray<NSAccessibilityCustomAction *> *)accessibilityCustomActions { NSMutableArray *a = [NSMutableArray new]; for (Tap *t in taps) [a addObject:[[NSAccessibilityCustomAction alloc] initWithName:t.title handler:^BOOL { if (t.act) t.act(); return YES; }]]; return a; }
- (void)ink {
    const double w = self.bounds.size.width, o = fmin(1, fmax(0, gate.x)), l = [self left]; const int n = (int)taps.count; NSBezierPath *bar = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(l, 0, w - l, 44) xRadius:22 yRadius:22]; [NSGraphicsContext saveGraphicsState]; [bar addClip];
    if (!glass) { [rgb(0x141210, .7) setFill]; [bar fill]; }
    for (int i = 0; i < n; i++) {      // they come out of the closed icon, the nearest first
        const double s = fmin(1, fmax(0, o * 1.9 - (n - 1 - i) * .16)); if (s < .01) continue; const bool on = i == pick; const double z = 19 * (.6 + .4 * s), x = at[i].x, up = hop[i].x; NSImage *im = okieIcon(taps[i].icon, 19, white(1));
        [im drawInRect:NSMakeRect(x - z / 2, 22 - z / 2 + up, z, z) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:s * (on ? 1 : .78) respectFlipped:YES hints:nil];
        if ([dots containsIndex:i] && taps[i].on) { [[rgb(0x7FB0FF) colorWithAlphaComponent:s] setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x + 8, 9 + up, 6, 6)] fill]; }
    }
    if (o > .3) { const double a = fmin(1, fmax(0, word.x)) * fmin(1, (o - .3) * 1.6); drawText(names[pick], NSMakeRect(at[pick].x + 17 + 5 * (1 - a), 14, wide, 18), [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold], white(a)); }
    const double c = fmax(0, 1 - o * 2.6); if (c > 0) { [white(.95 * c) setFill]; const double g = 4.6 + 6 * (1 - c), q = 2.7; for (int i = 0; i < 4; i++) [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(w - 22 + (i % 2 ? g : -g) - q, 22 + (i / 2 ? g : -g) - q, 2 * q, 2 * q)] fill]; if ([dots containsIndex:0] && taps[0].on) { [[rgb(0x7FB0FF) colorWithAlphaComponent:c] setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(w - 13, 7, 6, 6)] fill]; } }
    [NSGraphicsContext restoreGraphicsState];
}
- (void)look { unsigned b = 0; for (NSUInteger i = 0; i < taps.count; i++) b |= (unsigned)taps[i].on << i; if (b != lit) { lit = b; ink.needsDisplay = YES; } }
@end
@implementation DockInk
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)p { return nil; }
- (void)drawRect:(NSRect)r { [self.dock ink]; }
@end
