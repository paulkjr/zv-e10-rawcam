// The Okie design for a Mac window: the wheel of ticks from Okie Thermo Dial (same geometry, colours, glow and
// coasting as okie-thermo.js) and the scrolling text strip from Okie Calendar, drawn with Core Animation.
#pragma once
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <QuartzCore/QuartzCore.h>
#include <cmath>
#include <vector>
#include "okie_icons.h"

static NSColor *rgb(int v, double a = 1) { return [NSColor colorWithSRGBRed:(v >> 16) / 255.0 green:(v >> 8 & 255) / 255.0 blue:(v & 255) / 255.0 alpha:a]; }
static NSColor *white(double a) { return [NSColor colorWithSRGBRed:1 green:1 blue:1 alpha:a]; }
#define INK rgb(0x1D1B19)
#define DIMTEXT white(.62)
#define DOTRED rgb(0xFF453A)

// ---- fonts and icons
static NSFont *okieFont(NSString *name, CGFloat weight, CGFloat size) {
    static dispatch_once_t once; dispatch_once(&once, ^{
        for (NSString *n in @[@"Manrope-latin", @"Sora-tab"]) if (NSURL *u = [NSBundle.mainBundle URLForResource:n withExtension:@"ttf"]) CTFontManagerRegisterFontsForURL((__bridge CFURLRef)u, kCTFontManagerScopeProcess, NULL); });
    static NSMutableDictionary *cache; if (!cache) cache = [NSMutableDictionary new]; NSString *key = [NSString stringWithFormat:@"%@ %.0f %.1f", name, weight, size]; if (NSFont *had = cache[key]) return had;
    CTFontDescriptorRef d = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)@{(id)kCTFontNameAttribute: name, (id)kCTFontVariationAttribute: @{@2003265652: @(weight)}});
    NSFont *f = (__bridge_transfer NSFont *)CTFontCreateWithFontDescriptor(d, size, NULL); CFRelease(d); if (f) cache[key] = f; return f;
}
static NSFont *manrope(CGFloat w, CGFloat size) { return okieFont(@"Manrope-ExtraLight", w, size); }
static NSFont *sora(CGFloat w, CGFloat size) { return okieFont(@"Sora-Regular", w, size); }
static NSImage *okieIcon(NSString *name, CGFloat size, NSColor *c) {
    static NSMutableDictionary *cache; if (!cache) cache = [NSMutableDictionary new]; c = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    NSString *key = [NSString stringWithFormat:@"%@ %.0f %.2f %.2f %.2f %.2f", name, size, c.redComponent, c.greenComponent, c.blueComponent, c.alphaComponent]; NSImage *im = cache[key]; if (im) return im;
    if (cache.count > 400) [cache removeAllObjects];
    const BOOL full = [name hasSuffix:@".full"];      // "star.full" = the same icon, filled
    NSString *svg = [NSString stringWithFormat:@"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"96\" height=\"96\" viewBox=\"0 0 24 24\" fill=\"%@\" fill-opacity=\"%.2f\" stroke=\"rgb(%d,%d,%d)\" stroke-opacity=\"%.2f\" stroke-width=\"1.6\" stroke-linecap=\"round\" stroke-linejoin=\"round\">%@</svg>",
        full ? [NSString stringWithFormat:@"rgb(%d,%d,%d)", (int)(c.redComponent * 255), (int)(c.greenComponent * 255), (int)(c.blueComponent * 255)] : @"none", c.alphaComponent, (int)(c.redComponent * 255), (int)(c.greenComponent * 255), (int)(c.blueComponent * 255), c.alphaComponent, okieIcons()[full ? [name substringToIndex:name.length - 5] : name] ?: @""];
    im = [[NSImage alloc] initWithData:[svg dataUsingEncoding:NSUTF8StringEncoding]]; im.size = NSMakeSize(size, size); if (im) cache[key] = im; return im;
}
static void drawText(NSString *s, NSRect r, NSFont *f, NSColor *c, CGFloat kern = 0, NSTextAlignment al = NSTextAlignmentLeft) {
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new]; p.alignment = al; p.lineBreakMode = NSLineBreakByTruncatingTail;
    [s drawInRect:r withAttributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: c, NSKernAttributeName: @(kern), NSParagraphStyleAttributeName: p}];
}

// ---- the colour scale of the thermostat: blue, light blue, orange, red
struct RGB { double r, g, b; NSColor *ns(double a = 1) const { return [NSColor colorWithSRGBRed:r / 255 green:g / 255 blue:b / 255 alpha:a]; } };
static RGB mixc(RGB a, RGB b, double t) { t = fmin(1, fmax(0, t)); return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
static RGB okieScale(double t) {
    static const RGB c0 = {20, 70, 190}, c1 = {45, 130, 255}, c2 = {255, 150, 45}, c3 = {255, 45, 85};
    return t <= .4 ? mixc(c0, c1, t / .4) : t <= .6 ? mixc(c1, c2, (t - .4) / .2) : mixc(c2, c3, (t - .6) / .4);
}
static double zoomOf(NSView *v) { return fabs([v convertSize:NSMakeSize(1, 1) fromView:nil].width); }      // the controls are drawn smaller in a small window
static void tock() { [NSHapticFeedbackManager.defaultPerformer performFeedbackPattern:NSHapticFeedbackPatternAlignment performanceTime:NSHapticFeedbackPerformanceTimeNow]; }

// ---------------------------------------------------------------- plain boxes and buttons
@interface Board : NSView @property (nonatomic) NSColor *fill; @property (nonatomic) CGFloat round; @property (copy) void (^scrolled)(NSEvent *e); @end
@implementation Board
- (BOOL)isFlipped { return YES; }
- (void)scrollWheel:(NSEvent *)e { if (self.scrolled) self.scrolled(e); else [super scrollWheel:e]; }
- (void)drawRect:(NSRect)r { if (!self.fill) return; [self.fill setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:self.round yRadius:self.round] fill]; }
@end

enum { T_PILL, T_ROUND, T_MODE, T_ROW };       // text pill, round icon, round icon with name and value, list row
#define OKIEBLUE rgb(0x6687C6)      // the blue of my thermostat
@interface Tap : NSControl
@property (copy) void (^act)(void);
@property (nonatomic) NSString *icon, *title, *sub; @property (nonatomic) BOOL on, dot, toggle, glass; @property (nonatomic) NSColor *accent; @property int look; @property (nonatomic) int star; @property (copy) void (^starred)(void);      // star: 0 = the row has none, 1 = empty, 2 = full
+ (instancetype)look:(int)l icon:(NSString *)i title:(NSString *)t act:(void (^)(void))a;
- (CGFloat)wish;
@end
@implementation Tap { BOOL over, down; }
+ (instancetype)look:(int)l icon:(NSString *)i title:(NSString *)t act:(void (^)(void))a { Tap *b = [Tap new]; b.look = l; b.icon = i; b.title = t; b.act = a; b.toolTip = l == T_ROUND ? t : nil; return b; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setTitle:(NSString *)t { if ([_title isEqual:t]) return; _title = t; self.needsDisplay = YES; }
- (void)setSub:(NSString *)t { if ([_sub isEqual:t]) return; _sub = t; self.needsDisplay = YES; }
- (void)setOn:(BOOL)v { if (_on == v) return; _on = v; self.needsDisplay = YES; }
- (void)setStar:(int)v { if (_star == v) return; _star = v; self.needsDisplay = YES; }
- (NSRect)starRect { return self.star ? NSMakeRect(self.bounds.size.width - 46, 0, 46, self.bounds.size.height) : NSZeroRect; }
- (void)setDot:(BOOL)v { if (_dot == v) return; _dot = v; self.needsDisplay = YES; }
- (void)setAccent:(NSColor *)c { if ([_accent isEqual:c]) return; _accent = c; if (self.on) self.needsDisplay = YES; }
- (CGFloat)wish { return ceil([self.title sizeWithAttributes:@{NSFontAttributeName: [NSFont systemFontOfSize:12.5 weight:NSFontWeightSemibold]}].width) + (self.icon ? 52 : 30); }
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { over = NO; self.needsDisplay = YES; }
- (BOOL)lit { return over; }
- (void)unlit { if (over) { over = NO; self.needsDisplay = YES; } }
- (void)mouseDown:(NSEvent *)e { if (!self.enabled) return; down = YES; self.needsDisplay = YES; }
- (void)mouseUp:(NSEvent *)e { if (!down) return; down = NO; self.needsDisplay = YES; if (self.star && NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], [self starRect])) { tock(); if (self.starred) self.starred(); return; } if (NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], self.bounds)) { tock(); if (self.act) self.act(); } }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return self.sub ? [NSString stringWithFormat:@"%@, %@", self.title, self.sub] : self.title; }
- (BOOL)accessibilityPerformPress { if (self.act) self.act(); return YES; }
- (void)drawRect:(NSRect)dirty {
    NSRect b = self.bounds; CGFloat w = b.size.width, h = b.size.height; double lift = (over ? .06 : 0) + (down ? .10 : 0);
    if (self.look == T_PILL || self.look == T_ROUND) {
        [(self.on ? white(down ? .85 : 1) : self.glass ? rgb(0x141210, .55 + lift * 2) : white(.12 + lift)) setFill]; NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, .5, .5) xRadius:h / 2 yRadius:h / 2]; [p fill];
        if (!self.on && !self.glass) { [white(.26) setStroke]; p.lineWidth = 1; [p stroke]; }
        NSColor *c = self.on ? INK : white(self.enabled ? .92 : .35);
        if (self.look == T_ROUND) { CGFloat z = h > 40 ? 22 : 18; [okieIcon(self.icon, z, c) drawInRect:NSMakeRect((w - z) / 2, (h - z) / 2, z, z)]; return; }
        CGFloat x = 15; if (self.icon) { [okieIcon(self.icon, 16, c) drawInRect:NSMakeRect(13, h / 2 - 8, 16, 16)]; x = 35; }
        drawText(self.title, NSMakeRect(x, h / 2 - 8, w - x - (self.icon ? 10 : 15), 18), [NSFont systemFontOfSize:12.5 weight:NSFontWeightSemibold], c, 0, self.icon ? NSTextAlignmentLeft : NSTextAlignmentCenter);
    } else if (self.look == T_MODE) {
        // ring buttons of the thermostat: glass circle with a thin line; the chosen one is a filled circle inside a ring
        CGFloat d = fmin(62, w - 14), x = (w - d) / 2, z = floor(d * .40); NSRect o = NSMakeRect(x, 2, d, d); NSColor *ac = self.accent ?: OKIEBLUE, *ink = white(self.on ? 1 : .8); NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(o, 1, 1)];
        if (self.on && self.toggle) { [white(down ? .85 : 1) setFill]; [p fill]; ink = INK; }
        else if (self.on) { p.lineWidth = 2; [[ac colorWithAlphaComponent:.85] setStroke]; [p stroke]; [ac setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(o, d * .11, d * .11)] fill]; }
        else { [white(.10 + lift) setFill]; [p fill]; p.lineWidth = 1; [white(.18) setStroke]; [p stroke]; }
        [okieIcon(self.icon, z, ink) drawInRect:NSMakeRect((w - z) / 2, 2 + (d - z) / 2, z, z)];
        drawText(self.title, NSMakeRect(-6, d + 10, w + 12, 18), manrope(self.on ? 700 : 600, 13), white(self.on ? 1 : .66), 0, NSTextAlignmentCenter);
        if (self.dot) { [white(.6) setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(w / 2 - 2, d + 31, 4, 4)] fill]; }
    } else {
        [white((self.on ? .20 : self.icon ? .07 : 0) + lift) setFill]; [[NSBezierPath bezierPathWithRoundedRect:b xRadius:14 yRadius:14] fill];
        CGFloat tx = self.icon ? 46 : 16; if (self.icon) [okieIcon(self.icon, 18, white(.75)) drawInRect:NSMakeRect(16, h / 2 - 9, 18, 18)];
        CGFloat sw = self.sub.length ? 150 : self.star ? 30 : 0; if (self.star) [okieIcon(self.star == 2 ? @"star.full" : @"star", 17, self.star == 2 ? rgb(0xFFB84A) : white(over ? .8 : self.on ? .6 : .36)) drawInRect:NSMakeRect(w - 34, h / 2 - 8.5, 17, 17)]; drawText(self.title, NSMakeRect(tx, h / 2 - 10, w - tx - 14 - sw, 20), manrope(700, 14), white(self.on || self.icon ? 1 : .78)); if (self.sub.length) drawText(self.sub, NSMakeRect(w - sw - 14, h / 2 - 8, sw, 18), manrope(600, 12), white(.5), 0, NSTextAlignmentRight);
    }
}
@end

// the white pill that slides: Day / Week / Month / Year
@interface Segments : NSView @property (nonatomic) NSColor *back; @property (copy) void (^picked)(NSInteger); @property (nonatomic) NSInteger index; - (instancetype)initWithTitles:(NSArray<NSString *> *)t; - (CGFloat)wish; - (void)fill:(CGFloat)w; @end
@implementation Segments { NSArray<NSString *> *names; Board *thumb; std::vector<CGFloat> xs, ws; NSMutableArray<NSTextField *> *labels; }
- (instancetype)initWithTitles:(NSArray<NSString *> *)t {
    self = [super initWithFrame:NSMakeRect(0, 0, 10, 36)]; names = t; _index = 0; labels = [NSMutableArray new]; thumb = [Board new]; thumb.fill = white(1); thumb.round = 15; [self addSubview:thumb]; CGFloat x = 3;
    for (NSString *s in t) {
        NSTextField *l = [NSTextField labelWithString:s]; l.font = [NSFont systemFontOfSize:13.5 weight:NSFontWeightSemibold]; l.alignment = NSTextAlignmentCenter; CGFloat w = ceil([s sizeWithAttributes:@{NSFontAttributeName: l.font}].width) + 30;
        l.frame = NSMakeRect(x, 9.5, w, 18); [self addSubview:l]; [labels addObject:l]; xs.push_back(x); ws.push_back(w); x += w;
    }
    [self setFrameSize:NSMakeSize(x + 3, 36)]; [self place:NO]; return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (CGFloat)wish { return self.frame.size.width; }
- (void)fill:(CGFloat)w {      // exactly this wide: the room is shared out evenly
    CGFloat sum = 0; std::vector<CGFloat> t; for (NSTextField *l in labels) { t.push_back(ceil([l.stringValue sizeWithAttributes:@{NSFontAttributeName: l.font}].width) + 4); sum += t.back(); } const CGFloat more = fmax(0, (w - 6 - sum) / t.size()); CGFloat x = 3;
    for (size_t i = 0; i < t.size(); i++) { xs[i] = round(x); ws[i] = round(x + t[i] + more) - xs[i]; x += t[i] + more; labels[i].frame = NSMakeRect(xs[i], 9.5, ws[i], 18); } [self setFrameSize:NSMakeSize(w, 36)]; [self place:NO]; self.needsDisplay = YES;
}
- (void)place:(BOOL)glide {
    thumb.hidden = _index < 0; if (_index < 0) { for (NSTextField *l in labels) l.textColor = white(.78); return; }
    NSRect r = NSMakeRect(xs[_index], 3, ws[_index], 30);
    if (glide) [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = .26; c.timingFunction = [CAMediaTimingFunction functionWithControlPoints:.2 :.8 :.2 :1]; self->thumb.animator.frame = r; }]; else thumb.frame = r;
    for (NSUInteger i = 0; i < labels.count; i++) labels[i].textColor = (NSInteger)i == _index ? INK : white(.78);
}
- (void)setIndex:(NSInteger)i { if (i == _index || i < -1 || i >= (NSInteger)names.count) return; bool from = _index >= 0; _index = i; [self place:from]; }
- (void)drawRect:(NSRect)r { [(self.back ?: white(.10)) setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:18 yRadius:18] fill]; }
- (NSView *)hitTest:(NSPoint)p { return NSPointInRect(p, self.frame) ? self : nil; }
- (void)mouseDown:(NSEvent *)e { CGFloat x = [self convertPoint:e.locationInWindow fromView:nil].x; for (NSInteger i = 0; i < (NSInteger)xs.size(); i++) if (x < xs[i] + ws[i]) { if (i != _index) { self.index = i; tock(); if (self.picked) self.picked(i); } return; } }
@end

// ---------------------------------------------------------------- one value that is dragged, flicked and settles (shared by wheel and strip)
@interface Mover : NSView
@property (nonatomic) double fling; @property (nonatomic) double pos; @property (nonatomic) double count;      // pos runs from 0 to count, whole numbers are the resting places
@property (copy) void (^moved)(double pos, bool done);
- (void)glideTo:(double)p tell:(bool)tell;                                 // smooth, for clicks and for changes that come from outside
- (void)place;                                                             // draw at pos
- (void)stop;
@property (readonly) bool busy;
@end
@implementation Mover { CADisplayLink *link; double vel, target, from, t0, last; int mode; bool tellMoves; NSTimer *rest; long tick; @public double dragT, dragV; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)place {}
- (bool)busy { return mode != 0 || rest != nil; }
- (void)setPos:(double)p { _pos = p; [self place]; }
- (void)go:(double)p done:(bool)done {
    p = fmin(self.count, fmax(0, p)); long n = lround(p); if (n != tick) { tick = n; tock(); }
    self.pos = p; if (tellMoves && self.moved) self.moved(p, done);
}
- (void)stop { mode = 0; link.paused = YES; [rest invalidate]; rest = nil; }
- (void)run:(int)m { mode = m; last = CACurrentMediaTime(); if (!link) { link = [self displayLinkWithTarget:self selector:@selector(frame:)]; [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; } link.paused = NO; }
- (void)frame:(CADisplayLink *)l {
    double t = CACurrentMediaTime(), dt = fmin(48, (t - last) * 1000); last = t;
    if (mode == 1) {                                   // coasting: the friction of the thermostat wheel
        double p = _pos + vel * dt; vel *= pow(0.0000033, dt / 1000); bool edge = p <= 0 || p >= self.count; [self go:p done:false];
        if (edge || fabs(vel) < .003) [self glideTo:round(_pos) tell:true];
    } else if (mode == 2) {
        double k = fmin(1, (t - t0) / .28), e = 1 - pow(1 - k, 3); if (k >= 1) { mode = 0; link.paused = YES; [self go:target done:true]; tellMoves = true; return; } [self go:from + (target - from) * e done:false];
    } else link.paused = YES;
}
- (void)glideTo:(double)p tell:(bool)tell { [self stop]; tellMoves = tell; p = fmin(self.count, fmax(0, p)); if (!self.window || fabs(p - _pos) < 1e-6) { tick = lround(p); [self go:p done:true]; tellMoves = true; return; } from = _pos; target = p; t0 = CACurrentMediaTime(); tick = lround(_pos); [self run:2]; }
- (void)grab { [self stop]; tellMoves = true; vel = 0; dragV = 0; dragT = CACurrentMediaTime(); tick = lround(_pos); }
- (void)nudge:(double)d { double t = CACurrentMediaTime(), dt = (t - dragT) * 1000; dragT = t; dragV = dt > 0 && dt < 200 ? dragV * .45 + d / dt * .55 : 0; [self go:_pos + d done:false]; }
- (void)letGo { vel = (CACurrentMediaTime() - dragT) * 1000 > 90 ? 0 : dragV; if (self.fling > 0) vel = fmin(self.fling / 79, fmax(-self.fling / 79, vel));      // a flick rolls on, but not through the whole scale
    if (fabs(vel) > .003) [self run:1]; else [self glideTo:round(_pos) tell:true]; }
- (void)rolled:(double)d event:(NSEvent *)e {          // trackpad and mouse wheel: macOS adds its own coasting on a trackpad
    if (mode) [self stop]; tellMoves = true; if (e.phase == NSEventPhaseBegan) tick = lround(_pos);
    [self go:_pos + d done:false]; [rest invalidate]; __weak Mover *w = self;
    rest = [NSTimer scheduledTimerWithTimeInterval:.16 repeats:NO block:^(NSTimer *t) { Mover *s = w; if (s) { s->rest = nil; [s glideTo:round(s->_pos) tell:true]; } }];
}
- (void)viewWillMoveToWindow:(NSWindow *)w { if (!w) { [self stop]; [link invalidate]; link = nil; } }
@end

// ---------------------------------------------------------------- the wheel of ticks at the right edge
@interface Wheel : Mover
@property (nonatomic) double degPer; @property (nonatomic) bool asleep; @property (nonatomic) CGFloat radius, show; @property (copy) void (^rolling)(double k);      // show = how much of the wheel is visible
- (void)tint:(RGB)c gain:(double)g; - (void)rollIn;
@end
@implementation Wheel { CALayer *hub; CAGradientLayer *glow; CAShapeLayer *rim, *ticks, *majors; NSPoint at; double spin; std::vector<double> base; RGB col; CADisplayLink *intro; double introT; }
static double phi(double x) { return .5 * (1 + erf(x / M_SQRT2)); }
- (instancetype)initWithFrame:(NSRect)f {
    self = [super initWithFrame:f]; self.wantsLayer = YES; self.degPer = 2.36; col = {45, 130, 255}; hub = [CALayer layer]; [self.layer addSublayer:hub];
    glow = [CAGradientLayer layer]; glow.type = kCAGradientLayerRadial; glow.startPoint = CGPointMake(.5, .5); glow.endPoint = CGPointMake(1, 1); [hub addSublayer:glow];
    CAShapeLayer *__strong *all[3] = {&ticks, &majors, &rim}; for (auto l : all) { *l = [CAShapeLayer layer]; (*l).fillColor = nil; (*l).lineCap = kCALineCapRound; [hub addSublayer:*l]; }
    return self;
}
- (void)layout { [super layout]; [self build]; }
- (void)setRadius:(CGFloat)r { if (r == _radius) return; _radius = r; self.needsLayout = YES; }
- (void)build {      // scene units of the original: rim 152.1, ticks 135 to 148, long ones from 127, every 5th long; 200 around (197 there) so the long ones close evenly
    if (self.radius < 10) return; const double u = self.radius / 152.1, sigma = 40 / 2.113, half = 17 / 2.113, reach = ceil(half + 3 * sigma); [CATransaction begin]; [CATransaction setDisableActions:YES];
    CGFloat sc = self.window.backingScaleFactor ?: 2; hub.position = [self centre]; hub.bounds = CGRectZero;
    double R = (152.1 + reach) * u; glow.frame = CGRectMake(-R, -R, 2 * R, 2 * R); NSMutableArray *loc = [NSMutableArray new]; base.clear();
    auto add = [&](double at, double a) { [loc addObject:@(at)]; self->base.push_back(a); }; add(0, 0); add((152.1 - reach) / (152.1 + reach) - .001, 0);
    for (int k = -8; k <= 8; k++) { double d = reach * k / 8; add((152.1 + d) / (152.1 + reach), k == -8 || k == 8 ? 0 : .65 * (phi((d + half) / sigma) - phi((d - half) / sigma))); } glow.locations = loc;
    CGMutablePathRef a = CGPathCreateMutable(), b = CGPathCreateMutable(), c = CGPathCreateMutable(); CGPathAddArc(c, NULL, 0, 0, 152.1 * u, 0, 2 * M_PI, false);
    for (int i = 0; i < 200; i++) { double w = i * 2 * M_PI / 200 + M_PI; bool m = i % 5 == 0; CGMutablePathRef p = m ? b : a; CGPathMoveToPoint(p, NULL, cos(w) * (m ? 127 : 135) * u, sin(w) * (m ? 127 : 135) * u); CGPathAddLineToPoint(p, NULL, cos(w) * 148 * u, sin(w) * 148 * u); }
    ticks.path = a; majors.path = b; rim.path = c; CGPathRelease(a); CGPathRelease(b); CGPathRelease(c); ticks.lineWidth = 1.0 * u * .9; majors.lineWidth = 1.3 * u * .9; rim.lineWidth = 1.9 * u * .9;
    ticks.strokeColor = rgb(0xEBC8D0, .5).CGColor; majors.strokeColor = rgb(0xEBC8D0, .75).CGColor; for (CALayer *l in @[ticks, majors, rim]) l.contentsScale = sc; [CATransaction commit]; [self tint:col gain:self.asleep ? 0 : 1]; [self place];
}
- (CGPoint)centre { return CGPointMake(self.bounds.size.width + self.radius - self.show, self.bounds.size.height / 2); }
- (void)place { [CATransaction begin]; [CATransaction setDisableActions:YES]; CGAffineTransform r = CGAffineTransformMakeRotation((self.pos * self.degPer + spin) * M_PI / 180); ticks.affineTransform = r; majors.affineTransform = r; [CATransaction commit]; }
- (void)setAsleep:(bool)v { if (v == _asleep) return; _asleep = v; hub.opacity = v ? .3 : 1; }
- (void)tint:(RGB)c gain:(double)g {
    col = c; [CATransaction begin]; [CATransaction setDisableActions:YES]; rim.strokeColor = c.ns().CGColor; NSMutableArray *cs = [NSMutableArray new]; for (double a : base) [cs addObject:(id)c.ns(a * g).CGColor]; if (cs.count) glow.colors = cs; [CATransaction commit];
}
- (void)rollIn {      // swims in from the right while turning, a little too far, then rests
    CABasicAnimation *a = [CABasicAnimation animationWithKeyPath:@"transform.translation.x"]; a.fromValue = @(self.show + 90); a.toValue = @0; a.duration = .85; a.timingFunction = [CAMediaTimingFunction functionWithControlPoints:.22 :1.18 :.36 :1]; [hub addAnimation:a forKey:@"in"];
    introT = CACurrentMediaTime(); if (!intro) { intro = [self displayLinkWithTarget:self selector:@selector(introFrame:)]; [intro addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; } intro.paused = NO;
}
- (void)introFrame:(CADisplayLink *)l { double k = fmin(1, (CACurrentMediaTime() - introT) / 1.1); spin = -46 * pow(1 - k, 3); [self place]; if (self.rolling) self.rolling(1 - pow(1 - k, 3)); if (k >= 1) { spin = 0; [intro invalidate]; intro = nil; } }
- (NSView *)hitTest:(NSPoint)p { NSPoint q = [self convertPoint:p fromView:self.superview]; CGPoint c = [self centre]; return !self.hidden && NSPointInRect(q, self.bounds) && hypot(q.x - c.x, q.y - c.y) < self.radius + 24 ? self : nil; }
- (double)perPixel { return 180 / M_PI / self.radius / self.degPer; }      // the wheel stays under the finger
- (void)mouseDown:(NSEvent *)e { if (self.asleep) return; [self grab]; at = e.locationInWindow; [NSCursor.closedHandCursor push]; }
- (void)mouseDragged:(NSEvent *)e { if (self.asleep) return; NSPoint p = e.locationInWindow, c = [self convertPoint:[self centre] toView:nil];      // around the circle, so it follows the finger anywhere on the wheel
    double lx = at.x - c.x, ly = at.y - c.y, r2 = fmax(self.radius * self.radius * .3, lx * lx + ly * ly); [self nudge:-(lx * (p.y - at.y) - ly * (p.x - at.x)) / r2 * 180 / M_PI / self.degPer]; at = p; }
- (void)mouseUp:(NSEvent *)e { if (self.asleep) return; [NSCursor pop]; [self letGo]; }
- (void)scrollWheel:(NSEvent *)e { if (self.asleep) return; double d = fabs(e.scrollingDeltaY) >= fabs(e.scrollingDeltaX) ? -e.scrollingDeltaY : e.scrollingDeltaX; if (e.directionInvertedFromDevice) {} [self rolled:e.hasPreciseScrollingDeltas ? d * [self perPixel] * .8 : (d > 0 ? 1 : d < 0 ? -1 : 0) event:e]; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilitySliderRole; }
- (id)accessibilityValue { return @(lround(self.pos)); }
- (BOOL)accessibilityPerformIncrement { [self glideTo:round(self.pos) + 1 tell:true]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self glideTo:round(self.pos) - 1 tell:true]; return YES; }
@end

// ---------------------------------------------------------------- the strip: a row of spaced capitals, the chosen one white and big, the others small and grey.
//      A long row scrolls (chosen word at the left, the rest fades out). A row that fits stands still: no word ever leaves (AUTO / MANUAL).
@interface Strip : Mover
@property (nonatomic) NSArray<NSString *> *items; @property (nonatomic) NSInteger dot; @property (nonatomic) CGFloat big, small, gap;
- (void)fit;
@end
@implementation Strip { std::vector<float> w0, w1; double lastX, downX; bool dragged, fits; CAGradientLayer *fade; }
- (instancetype)initWithFrame:(NSRect)f { self = [super initWithFrame:f]; self.wantsLayer = YES; _dot = -1; _big = 19; _small = 14; _gap = 24; fade = [CAGradientLayer layer]; fade.startPoint = CGPointMake(0, .5); fade.endPoint = CGPointMake(1, .5); self.layer.mask = fade; return self; }
- (void)setItems:(NSArray<NSString *> *)a { if ([_items isEqual:a]) return; _items = a; w0.assign(a.count, -1); w1.assign(a.count, -1); self.count = a.count ? a.count - 1 : 0; [self place]; }
- (void)setFrameSize:(NSSize)s { const bool other = s.width != self.frame.size.width; [super setFrameSize:s]; if (fits && other) [self fit]; }
- (void)fit { fits = true; double b = 19, s = 14, g = 24; for (int k = 0; k < 8; k++) { _big = b; _small = s; _gap = g; w0.assign(_items.count, -1); w1.assign(_items.count, -1); if (!self.bounds.size.width || [self still]) break; b *= .95; s *= .95; g *= .84; } [self place]; }      // all words side by side: smaller, never cut off
- (bool)still { double x = 1; for (NSInteger i = 0; i < (NSInteger)_items.count; i++) { [self width:i]; x += w1[i] + (i ? _gap : 0); } return _items.count && x <= self.bounds.size.width; }
- (void)setDot:(NSInteger)d { if (d == _dot) return; _dot = d; self.needsDisplay = YES; }
- (NSDictionary *)style:(double)t { return @{NSFontAttributeName: [NSFont systemFontOfSize:self.small + (self.big - self.small) * t weight:t > .5 ? NSFontWeightBold : NSFontWeightSemibold], NSKernAttributeName: @((self.small + (self.big - self.small) * t) * (.14 - .02 * t)), NSForegroundColorAttributeName: white(.38 + .62 * t)}; }
- (double)width:(NSInteger)i { if (w0[i] < 0) { w0[i] = [self.items[i] sizeWithAttributes:[self style:0]].width; w1[i] = [self.items[i] sizeWithAttributes:[self style:1]].width; } double t = fmax(0, 1 - fabs(i - self.pos)); return w0[i] + (w1[i] - w0[i]) * t; }
- (void)place { self.needsDisplay = YES; [self shade]; }
- (void)layout { [super layout]; [self shade]; }
- (void)shade { double f = self.pos - floor(self.pos), ml = fmin(1, 4 * fmin(f, 1 - f)) * 26; CGFloat w = fmax(1, self.bounds.size.width); [CATransaction begin]; [CATransaction setDisableActions:YES]; fade.frame = self.bounds; fade.colors = @[(id)white(ml > 1 ? 0 : 1).CGColor, (id)white(1).CGColor, (id)white(1).CGColor, (id)white(0).CGColor]; fade.locations = @[@0, @(ml / w), @.68, @1]; if ([self still]) fade.colors = @[(id)white(1).CGColor, (id)white(1).CGColor, (id)white(1).CGColor, (id)white(1).CGColor]; [CATransaction commit]; }
- (void)each:(void (^)(NSInteger i, double x, double w, BOOL *stop))f {
    NSInteger n = self.items.count, i = (NSInteger)floor(self.pos); if (!n) return; if ([self still]) { double x = 1; BOOL stop = NO; for (i = 0; i < n && !stop; i++) { f(i, x, [self width:i], &stop); x += w1[i] + _gap; } return; } i = MIN(n - 1, MAX(0, i)); double x = 1 - (self.pos - i) * ([self width:i] + _gap); BOOL stop = NO;
    for (; i < n && x < self.bounds.size.width && !stop; i++) { double w = [self width:i]; f(i, x, w, &stop); x += w + _gap; }
}
- (void)drawRect:(NSRect)r {
    CGFloat line = self.bounds.size.height - 12;
    [self each:^(NSInteger i, double x, double w, BOOL *stop) {
        double t = fmax(0, 1 - fabs(i - self.pos)); NSDictionary *a = [self style:t]; NSFont *f = a[NSFontAttributeName]; [self.items[i] drawAtPoint:NSMakePoint(x, line - f.ascender - 1) withAttributes:a];
        if (i == self.dot) { [DOTRED setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x + w / 2 - 3.5, self.bounds.size.height - 6, 5, 5)] fill]; }
    }];
}
- (double)perPixel { NSInteger i = MIN((NSInteger)self.items.count - 1, MAX(0, (NSInteger)floor(self.pos))); return self.items.count ? ([self still] ? -1 : 1) / ([self width:i] + _gap) : 0; }      // standing still: the light follows the finger
- (void)mouseDown:(NSEvent *)e { [self grab]; lastX = downX = e.locationInWindow.x; dragged = false; }
- (void)mouseDragged:(NSEvent *)e { double x = e.locationInWindow.x; if (!dragged && fabs(x - downX) < 4) return; dragged = true; [self nudge:(lastX - x) * [self perPixel] * zoomOf(self)]; lastX = x; }
- (void)mouseUp:(NSEvent *)e {
    if (dragged) { [self letGo]; return; } double px = [self convertPoint:e.locationInWindow fromView:nil].x; __block NSInteger hit = -1;
    [self each:^(NSInteger i, double x, double w, BOOL *stop) { if (px >= x - _gap / 2 && px < x + w + _gap / 2) { hit = i; *stop = YES; } }]; [self glideTo:hit >= 0 ? hit : round(self.pos) tell:true];
}
- (void)scrollWheel:(NSEvent *)e { double d = fabs(e.scrollingDeltaX) >= fabs(e.scrollingDeltaY) ? e.scrollingDeltaX : e.scrollingDeltaY; [self rolled:e.hasPreciseScrollingDeltas ? -d * [self perPixel] : (d > 0 ? -1 : d < 0 ? 1 : 0) event:e]; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilitySliderRole; }
- (id)accessibilityValue { NSInteger i = lround(self.pos); return i < (NSInteger)self.items.count ? self.items[i] : @""; }
- (BOOL)accessibilityPerformIncrement { [self glideTo:round(self.pos) + 1 tell:true]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self glideTo:round(self.pos) - 1 tell:true]; return YES; }
@end

// ---------------------------------------------------------------- the reel: the strip standing up. Chosen number big in the middle, the others small, fading to both ends
@interface Reel : Mover
@property (nonatomic) NSArray<NSString *> *items; @property (nonatomic) CGFloat big, mid, band, left; @property (nonatomic) NSColor *tint; @property (nonatomic) double dim; @property (nonatomic) NSString *middle; @property (nonatomic, weak) NSTextField *above, *below; - (void)placeNotes;      // above, below = the small text around the chosen number; band = width of the light, mid = y of the chosen number, middle = word instead of the number (Auto)
@end
@implementation Reel { double lastY, downY; bool dragged, resting; double restT, seen; NSMutableDictionary *widths; }
static const CGFloat ROW = 52, SMALL = 30;
- (void)setItems:(NSArray<NSString *> *)a { if ([_items isEqual:a]) return; _items = a; widths = nil; self.count = a.count ? a.count - 1 : 0; self.needsDisplay = YES; }
- (void)setTint:(NSColor *)c { if ([_tint isEqual:c]) return; _tint = c; self.needsDisplay = YES; }
- (void)setMiddle:(NSString *)m { if (m == _middle || [_middle isEqual:m]) return; _middle = m; self.needsDisplay = YES; }
- (void)setDim:(double)d { if (d == _dim) return; _dim = d; self.needsDisplay = YES; }
- (void)place {      // while the numbers roll, the small text steps aside; it comes back when a number rests
    self.needsDisplay = YES; double f = fabs(self.pos - round(self.pos)), t = CACurrentMediaTime();
    if (f < .02) { if (resting) return; resting = true; restT = t; [self placeNotes]; [self notes:1 in:.22]; return; }
    if (resting) { seen = t - restT < .15 ? 0 : 1; resting = false; } seen = fmin(seen, fmax(0, 1 - f * 5)); [self notes:seen in:0];
}
- (void)notes:(double)a in:(double)s { [NSAnimationContext beginGrouping]; NSAnimationContext.currentContext.duration = s; self.above.animator.alphaValue = a; self.below.animator.alphaValue = a; [NSAnimationContext endGrouping]; }
- (CGFloat)light { return sora(800, self.big).capHeight + 80; }            // height of the band: number and small text
- (CGFloat)near { return [self light] / 2 + 30; }
- (void)placeNotes {      // left edge and distances as they were: above and below the number
    NSInteger i = lround(self.pos); NSString *s = self.middle ?: i >= 0 && i < (NSInteger)self.items.count ? self.items[i] : @""; if (!s.length) return; CGFloat w = self.bounds.size.width, size = [self bigFor:s]; NSFont *f = sora(800, size);
    CGFloat x = self.left ? self.left - 2 : round((w - [s sizeWithAttributes:@{NSFontAttributeName: f, NSKernAttributeName: @(-size * .03)}].width) / 2 - size * .015); [self.above sizeToFit]; [self.below sizeToFit]; CGFloat need = fmax(self.above.frame.size.width, self.below.frame.size.width); x = fmax(8, fmin(x, w - need - 6));
    [self.above setFrameOrigin:NSMakePoint(x, round(self.mid - f.capHeight / 2 - 16 - 16))]; [self.below setFrameOrigin:NSMakePoint(x, round(self.mid + f.capHeight / 2 + 12 - 5))];
}
- (CGFloat)yOf:(double)d { double a = fabs(d); return self.mid + (d < 0 ? -1 : 1) * (fmin(1, a) * [self near] + fmax(0, a - 1) * ROW); }
- (CGFloat)bigFor:(NSString *)s {      // as big as it may be, but never into the wheel; one size for one number of digits
    if (!widths) widths = [NSMutableDictionary new]; NSString *w = [s stringByReplacingOccurrencesOfString:@"[0-9]" withString:@"0" options:NSRegularExpressionSearch range:NSMakeRange(0, s.length)]; NSNumber *n = widths[w]; if (!n) widths[w] = n = @([w sizeWithAttributes:@{NSFontAttributeName: sora(800, 100), NSKernAttributeName: @(-3)}].width); return floor(fmin(self.big, (self.bounds.size.width - (self.left ? self.left + 10 : 34)) / fmax(1, n.doubleValue) * 100));
}
- (void)drawRect:(NSRect)r {
    const CGFloat w = self.bounds.size.width, h = self.bounds.size.height, soft = fmin(150, h * .28);
    for (NSInteger i = MAX(0, (NSInteger)floor(self.pos) - 7); i < (NSInteger)self.items.count && i <= self.pos + 8; i++) {
        double d = i - self.pos, a = fabs(d), t = fmax(0, 1 - a); CGFloat y = [self yOf:d], edge = fmin(y, h - y); if (edge < 4) continue; NSString *s = t > .5 && self.middle ? self.middle : self.items[i];
        CGFloat size = SMALL - fmin(4, fmax(0, a - 1)) * 1.4; size += ([self bigFor:s] - size) * t; double al = t > 0 ? .62 + .38 * t : fmax(.16, .62 - (a - 1) * .13); al *= fmin(1, fmax(0, (edge - 6) / soft)) * (t > .5 && self.middle ? 1 : 1 - self.dim);
        NSFont *f = sora(t > .5 ? 800 : 650, size); NSDictionary *at = @{NSFontAttributeName: f, NSForegroundColorAttributeName: white(al), NSKernAttributeName: @(-size * .03 * t)}; NSSize z = [s sizeWithAttributes:at]; [s drawAtPoint:NSMakePoint(self.left ? self.left - size * .045 : round((w - z.width) / 2 - size * .015 * t), y - f.ascender + f.capHeight / 2) withAttributes:at];
    }
}
- (double)perPixel { return 1.0 / 62; }
- (NSInteger)hit:(CGFloat)y { NSInteger best = lround(self.pos); CGFloat far = 1e9; for (NSInteger i = MAX(0, (NSInteger)self.pos - 8); i < (NSInteger)self.items.count && i < self.pos + 9; i++) { CGFloat q = fabs([self yOf:i - self.pos] - y); if (q < far) { far = q; best = i; } } return best; }
- (void)mouseDown:(NSEvent *)e { [self grab]; lastY = downY = e.locationInWindow.y; dragged = false; }
- (void)mouseDragged:(NSEvent *)e { double y = e.locationInWindow.y; if (!dragged && fabs(y - downY) < 4) return; dragged = true; [self nudge:(y - lastY) * [self perPixel] * zoomOf(self)]; lastY = y; }
- (void)mouseUp:(NSEvent *)e { if (dragged) { [self letGo]; return; } [self glideTo:[self hit:[self convertPoint:e.locationInWindow fromView:nil].y] tell:true]; }
- (void)scrollWheel:(NSEvent *)e { [self rolled:e.hasPreciseScrollingDeltas ? -e.scrollingDeltaY * [self perPixel] : (e.scrollingDeltaY > 0 ? -1 : e.scrollingDeltaY < 0 ? 1 : 0) event:e]; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilitySliderRole; }
- (id)accessibilityValue { NSInteger i = lround(self.pos); return i < (NSInteger)self.items.count ? self.items[i] : @""; }
- (BOOL)accessibilityPerformIncrement { [self glideTo:round(self.pos) + 1 tell:true]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self glideTo:round(self.pos) - 1 tell:true]; return YES; }
@end

// ---------------------------------------------------------------- a plain slider: name left, value right, thin line below. Double-click = back to normal
@interface Slide : NSControl
@property (nonatomic) NSString *key, *name; @property (nonatomic) double lo, hi, def, step, value; @property (nonatomic) NSArray<NSColor *> *rail; @property (nonatomic) NSColor *fill; @property (nonatomic) bool small, both, marked; @property (nonatomic) double mark;      // fill = its colour; both = the value goes both ways, so the colour starts at the normal value, not at the left end
@property (copy) NSString *(^show)(double v); @property (copy) void (^moved)(double v); @property (copy) void (^code)(void);      // code = a small </> behind the name
- (CGFloat)xAt:(double)v; - (CGFloat)lineY; - (CGFloat)way; - (bool)busy;
@end
@implementation Slide { double off; bool held, over, onCode; double rolled; }
- (bool)busy { return held; }
// like the time bar of a music player: a thin line that glows up to a small round dot. No card around it
- (CGFloat)kw { return self.small ? 11 : 13; }
- (CGFloat)side { return 2; }
- (CGFloat)way { return self.bounds.size.width - 2 * [self side] - [self kw]; }
- (CGFloat)textY { return [self lineY] - (self.small ? 28 : 36); }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setValue:(double)v { if (v == _value) return; _value = v; self.needsDisplay = YES; }
- (void)setMark:(double)v { if (v == _mark) return; _mark = v; self.needsDisplay = YES; }
- (CGFloat)xAt:(double)v { return [self side] + [self kw] / 2 + [self way] * fmin(1, fmax(0, (v - self.lo) / (self.hi - self.lo))); }
- (CGFloat)lineY { return round(self.bounds.size.height / 2) + (self.small ? 9 : 12); }
- (NSRect)codeRect { CGFloat x = ceil([self.name sizeWithAttributes:@{NSFontAttributeName: manrope(700, self.small ? 12.5 : 15.5)}].width); return self.code ? NSMakeRect([self side] + x + 2, [self textY] - 3, 34, 25) : NSZeroRect; }
- (void)mouseMoved:(NSEvent *)e { bool on = NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], [self codeRect]); if (on != onCode) { onCode = on; self.needsDisplay = YES; } }
- (void)drawRect:(NSRect)r {
    CGFloat w = self.bounds.size.width, y = [self lineY], sd = [self side], ty = [self textY], fs = self.small ? 12.5 : 15.5, th = 3; bool normal = fabs(self.value - self.def) < self.step * .5, hot = held || over;
    drawText(self.name, NSMakeRect(sd, ty, w - 2 * sd - 80, 22), manrope(700, fs), white(.92)); drawText(self.show ? self.show(self.value) : @"", NSMakeRect(w - sd - 90, ty + (self.small ? 1 : 2), 90, 22), sora(600, fs), white(normal ? .5 : 1), 0, NSTextAlignmentRight);
    if (self.code) { NSRect cr = [self codeRect]; [okieIcon(@"code", 15, white(onCode ? 1 : .45)) drawInRect:NSMakeRect(cr.origin.x + 7, ty + 1, 15, 15)]; }
    NSRect line = NSMakeRect(sd, y - th / 2, w - 2 * sd, th); NSBezierPath *rest = [NSBezierPath bezierPathWithRoundedRect:line xRadius:th / 2 yRadius:th / 2]; CGFloat kx = [self xAt:self.value], dx = [self xAt:self.def]; NSColor *c = self.fill ?: rgb(0x7FA2EA);
    auto glow = [&](NSColor *col, double a, double blur) { NSShadow *g = [NSShadow new]; g.shadowColor = [col colorWithAlphaComponent:a]; g.shadowBlurRadius = blur; [g set]; };
    if (self.rail) { [[[NSGradient alloc] initWithColors:self.rail] drawInBezierPath:rest angle:0]; NSGradient *g = [[NSGradient alloc] initWithColors:self.rail]; c = [g interpolatedColorAtLocation:fmin(1, fmax(0, (kx - sd) / (w - 2 * sd)))]; }
    else {
        [white(.24) setFill]; [rest fill]; CGFloat a = self.both ? fmin(kx, dx) : sd, b = self.both ? fmax(kx, dx) : kx;
        if (b - a > 1) { NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(a, y - th / 2, b - a, th) xRadius:th / 2 yRadius:th / 2]; [NSGraphicsContext saveGraphicsState]; glow(c, .75, hot ? 9 : 7); [c setFill]; [p fill]; [NSGraphicsContext restoreGraphicsState]; [[[NSGradient alloc] initWithStartingColor:[c blendedColorWithFraction:.35 ofColor:rgb(0x26251F)] endingColor:c] drawInBezierPath:p angle:self.both && kx < dx ? 180 : 0]; }
    }
    if (self.marked) { CGFloat mx = [self xAt:self.mark]; [white(.7) setFill]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(mx - 1, y - 6, 2, 12) xRadius:1 yRadius:1] fill]; }      // the advised value
    if (!normal && (self.rail || self.both)) { [white(.55) setFill]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(dx - .75, y - 4.5, 1.5, 9) xRadius:.75 yRadius:.75] fill]; }      // a small mark = normal
    CGFloat d = [self kw] + (held ? 4 : over ? 2 : 0); NSBezierPath *dot = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(kx - d / 2, y - d / 2, d, d)]; [NSGraphicsContext saveGraphicsState]; glow(c, .9, hot ? 13 : 10); [c setFill]; [dot fill]; [NSGraphicsContext restoreGraphicsState];
    [[c blendedColorWithFraction:.30 ofColor:white(1)] setFill]; [dot fill];
}
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = true; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { over = onCode = false; self.needsDisplay = YES; }
- (void)take:(double)v {      // whole steps, and a small stop on the normal value
    if (fabs([self xAt:v] - [self xAt:self.def]) < 5) v = self.def; else v = self.lo + round((v - self.lo) / self.step) * self.step; v = fmin(self.hi, fmax(self.lo, v)); if (fabs(v - self.value) < self.step * .25) return;
    if (fabs(v - self.def) < 1e-9 || v <= self.lo || v >= self.hi) tock(); self.value = v; if (self.moved) self.moved(v);
}
- (double)valueAt:(CGFloat)x { return self.lo + (x - [self side] - [self kw] / 2) / [self way] * (self.hi - self.lo); }
- (void)mouseDown:(NSEvent *)e {
    if (self.code && NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], [self codeRect])) { held = false; if (e.clickCount == 1) { tock(); self.code(); } return; }
    if (e.clickCount == 2) { held = false; tock(); self.value = self.def; if (self.moved) self.moved(self.def); return; }
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; CGFloat kx = [self xAt:self.value]; CGFloat grab = 14; held = fabs(p.y - [self lineY]) < 18; off = fabs(p.x - kx) < grab ? p.x - kx : 0; if (held && !off) [self take:[self valueAt:p.x]]; self.needsDisplay = YES;
}
- (void)mouseDragged:(NSEvent *)e { if (held) [self take:[self valueAt:[self convertPoint:e.locationInWindow fromView:nil].x - off]]; }
- (void)mouseUp:(NSEvent *)e { held = false; self.needsDisplay = YES; }
- (void)scrollWheel:(NSEvent *)e {      // sideways = change it, up and down = scroll the page
    if (fabs(e.scrollingDeltaX) <= fabs(e.scrollingDeltaY)) { [super scrollWheel:e]; return; } rolled += (e.hasPreciseScrollingDeltas ? e.scrollingDeltaX : e.scrollingDeltaX * 4) / [self way] * (self.hi - self.lo); if (fabs(rolled) >= self.step) { double d = trunc(rolled / self.step) * self.step; rolled -= d; [self take:self.value + d]; }
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilitySliderRole; }
- (NSString *)accessibilityLabel { return self.name; }
- (id)accessibilityValue { return self.show ? self.show(self.value) : @(self.value); }
- (BOOL)accessibilityPerformIncrement { [self take:self.value + self.step]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self take:self.value - self.step]; return YES; }
@end

// ---------------------------------------------------------------- a list that scrolls: always the thin bar that lies on top and fades out (with a mouse macOS would take the thick one, which covers the numbers)
@protocol Lit - (BOOL)lit; - (void)unlit; @end
@interface Roll : NSScrollView @end
@implementation Roll
- (NSScrollerStyle)scrollerStyle { return NSScrollerStyleOverlay; }
- (void)setScrollerStyle:(NSScrollerStyle)s { [super setScrollerStyle:NSScrollerStyleOverlay]; }
- (void)reflectScrolledClipView:(NSClipView *)c {      // rows that roll away under the mouse get no "mouse left" from macOS: they would stay light
    [super reflectScrolledClipView:c]; if (!self.window) return; NSPoint m = self.window.mouseLocationOutsideOfEventStream; for (NSView *v in self.documentView.subviews) if ([v respondsToSelector:@selector(unlit)] && !NSPointInRect([v convertPoint:m fromView:nil], v.bounds)) [(id)v unlit];
}
@end

// ---------------------------------------------------------------- edit mode: rows that can be pulled up and down. The row itself = click, the sign at the right end = its own small button
enum { M_NONE, M_EYE, M_EYEOFF, M_OPEN, M_PICKED, M_STAR, M_STILLSTAR, M_TRASH, M_RETURN };
@class Sorter;
@interface Item : NSView
@property (nonatomic) NSString *key, *title, *sub; @property (nonatomic) int mark, mark2; @property (nonatomic) BOOL on, held, fixed; @property (copy) void (^act)(void); @property (copy) void (^marked)(void); @property (copy) void (^marked2)(void);      // mark = the sign at the right end, mark2 = the one to the left of it. fixed = cannot be pulled, stays below the others
@end
@interface Sorter : Board
@property (nonatomic) NSMutableArray<Item *> *items; @property (copy) void (^sorted)(void);
- (void)lay:(BOOL)glide; - (void)lift:(Item *)i at:(NSPoint)p; - (void)pull:(NSPoint)p; - (void)drop;
@end
static const CGFloat ROWH = 42, ROWSTEP = 44;
@implementation Item { BOOL over, down, moved; NSPoint from; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)setTitle:(NSString *)t { _title = t; self.needsDisplay = YES; }
- (void)setSub:(NSString *)t { _sub = t; self.needsDisplay = YES; }
- (void)setMark:(int)v { if (_mark != v) { _mark = v; self.needsDisplay = YES; } }
- (void)setOn:(BOOL)v { if (_on != v) { _on = v; self.needsDisplay = YES; } }
- (void)setHeld:(BOOL)v { if (_held != v) { _held = v; self.needsDisplay = YES; } }
- (void)setMark2:(int)v { if (_mark2 != v) { _mark2 = v; self.needsDisplay = YES; } }
- (NSRect)markRect { CGFloat z = self.mark2 ? 44 : 50; return NSMakeRect(self.bounds.size.width - z, 0, z, self.bounds.size.height); }
- (NSRect)mark2Rect { return NSMakeRect(self.bounds.size.width - 84, 0, 40, self.bounds.size.height); }
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { over = NO; self.needsDisplay = YES; }
- (BOOL)lit { return over; }
- (void)unlit { if (over) { over = NO; self.needsDisplay = YES; } }
- (void)mouseDown:(NSEvent *)e { if (moved) [(Sorter *)self.superview drop]; down = YES; moved = NO; from = e.locationInWindow; self.needsDisplay = YES; }
- (void)mouseDragged:(NSEvent *)e {
    if (!down || self.fixed) return; Sorter *s = (Sorter *)self.superview; if (![s isKindOfClass:Sorter.class]) return;
    if (!moved) { if (fabs(e.locationInWindow.y - from.y) < 5) return; moved = YES; [s lift:self at:from]; } [s pull:e.locationInWindow];
}
- (void)mouseUp:(NSEvent *)e {
    if (!down) return; down = NO; self.needsDisplay = YES; if (moved) { moved = NO; [(Sorter *)self.superview drop]; return; }
    NSPoint q = [self convertPoint:e.locationInWindow fromView:nil]; if (!NSPointInRect(q, self.bounds)) return; tock(); if (self.marked && NSPointInRect(q, [self markRect])) self.marked(); else if (self.marked2 && NSPointInRect(q, [self mark2Rect])) self.marked2(); else if (self.act) self.act();
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return self.title; }
- (BOOL)accessibilityPerformPress { if (self.act) self.act(); return YES; }
- (void)drawRect:(NSRect)dirty {
    const CGFloat w = self.bounds.size.width, h = self.bounds.size.height; const bool off = self.mark == M_EYEOFF || self.mark2 == M_EYEOFF; NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:14 yRadius:14];
    if (self.held) { [rgb(0x5C564F) setFill]; [p fill]; } else { [white((self.on ? .20 : .055) + (over ? .05 : 0) + (down ? .06 : 0)) setFill]; [p fill]; }
    if (!self.fixed || self.mark == M_NONE) [okieIcon(self.fixed ? @"trash" : @"grip", self.fixed ? 17 : 18, white(self.held || over ? .8 : self.fixed ? .5 : .36)) drawInRect:self.fixed ? NSMakeRect(13, h / 2 - 8.5, 17, 17) : NSMakeRect(12, h / 2 - 9, 18, 18)];
    CGFloat right = self.mark == M_NONE ? w - 14 : self.mark2 ? w - 80 : w - 44, tx = self.fixed && self.mark ? 16 : 42; if (self.sub.length) { drawText(self.sub, NSMakeRect(right - 50, h / 2 - 8, 44, 18), manrope(600, 12), white(off ? .28 : .5), 0, NSTextAlignmentRight); right -= 52; }
    drawText(self.title, NSMakeRect(tx, h / 2 - 10, right - tx - 4, 20), manrope(700, 14), white(off ? .36 : self.on || self.held ? 1 : .86));
    NSRect m = NSMakeRect(w - 35, h / 2 - 9.5, 19, 19); if (self.mark2 == M_EYE || self.mark2 == M_EYEOFF) [okieIcon(off ? @"eyeoff" : @"eye", 19, white(off ? .36 : .72)) drawInRect:NSOffsetRect(m, -36, 0)];
    if (self.mark == M_EYE || self.mark == M_EYEOFF) [okieIcon(off ? @"eyeoff" : @"eye", 19, white(off ? .36 : .72)) drawInRect:m]; else if (self.mark == M_TRASH) [okieIcon(@"trash", 18, white(over ? .85 : .5)) drawInRect:NSInsetRect(m, .5, .5)]; else if (self.mark == M_RETURN) [okieIcon(@"undo", 18, white(over ? .95 : .7)) drawInRect:NSInsetRect(m, .5, .5)]; else if (self.mark == M_STAR || self.mark == M_STILLSTAR) [okieIcon(@"star.full", 18, rgb(0xFFB84A)) drawInRect:m];
    else if (self.mark == M_OPEN) { [white(over ? .75 : .42) setStroke]; NSBezierPath *o = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(m, 1, 1)]; o.lineWidth = 1.5; [o stroke]; }
    else if (self.mark == M_PICKED) { [OKIEBLUE setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(m, .2, .2)] fill]; [okieIcon(@"check", 12, white(1)) drawInRect:NSInsetRect(m, 3.5, 3.5)]; }
}
@end
@implementation Sorter { Item *lifted; CGFloat grab; NSPoint last; NSTimer *roll; }
- (instancetype)init { self = [super init]; self.items = [NSMutableArray new]; return self; }
- (void)lay:(BOOL)glide {
    auto put = ^{ CGFloat y = 0; for (Item *i in self.items) { if (i != self->lifted) { if (glide) [i.animator setFrameOrigin:NSMakePoint(0, y)]; else [i setFrameOrigin:NSMakePoint(0, y)]; } y += ROWSTEP; } };
    if (!glide) { put(); return; } [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = .16; c.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut]; put(); }];
}
- (void)lift:(Item *)i at:(NSPoint)p { lifted = i; i.held = YES; last = p; grab = [self convertPoint:p fromView:nil].y - i.frame.origin.y; [self addSubview:i positioned:NSWindowAbove relativeTo:nil]; tock(); __weak Sorter *me = self; roll = [NSTimer timerWithTimeInterval:1 / 60. repeats:YES block:^(NSTimer *t) { [me edge]; }]; [NSRunLoop.mainRunLoop addTimer:roll forMode:NSRunLoopCommonModes]; }
- (void)edge {      // held near the top or bottom: the list rolls on
    if (!lifted || !self.superview) return; NSRect v = self.visibleRect; CGFloat y = [self convertPoint:last fromView:nil].y, d = y < NSMinY(v) + 34 ? y - NSMinY(v) - 34 : y > NSMaxY(v) - 34 ? y - NSMaxY(v) + 34 : 0; if (!d) return;
    CGFloat to = fmin(self.frame.size.height - v.size.height, fmax(0, v.origin.y + fmax(-10, fmin(10, d * .28)))); if (to == v.origin.y || self.frame.size.height <= v.size.height) return; [self scrollPoint:NSMakePoint(0, to)]; [self pull:last];
}
- (void)pull:(NSPoint)p {
    if (!lifted) return; last = p; CGFloat y = fmin(ROWSTEP * (self.items.count - 1) + 8, fmax(-8, [self convertPoint:p fromView:nil].y - grab)); [lifted setFrameOrigin:NSMakePoint(0, y)];
    NSInteger at = [self.items indexOfObject:lifted], to = lround(y / ROWSTEP), end = self.items.count - 1; while (end > 0 && self.items[end].fixed) end--; to = MAX(0, MIN(end, to)); if (to == at) return; [self.items removeObjectAtIndex:at]; [self.items insertObject:lifted atIndex:to]; tock(); [self lay:YES];
}
- (void)drop { if (!lifted) return; [roll invalidate]; roll = nil; Item *i = lifted; lifted = nil; i.held = NO; [self lay:YES]; tock(); if (self.sorted) self.sorted(); }
- (void)viewDidMoveToSuperview { [super viewDidMoveToSuperview]; if (!self.superview) { [roll invalidate]; roll = nil; lifted = nil; } }
@end

// ---------------------------------------------------------------- the border between picture and panel
@interface Grip : NSView @property (copy) void (^dragged)(double dx, bool start); @property (copy) void (^reset)(void); @end
@implementation Grip { CGFloat x0; bool over, held; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.resizeLeftRightCursor]; }
- (void)updateTrackingAreas { [super updateTrackingAreas]; for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a]; [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]]; }
- (void)mouseEntered:(NSEvent *)e { over = true; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { over = false; self.needsDisplay = YES; }
- (void)mouseDown:(NSEvent *)e { if (e.clickCount == 2) { if (self.reset) self.reset(); return; } held = true; x0 = e.locationInWindow.x; if (self.dragged) self.dragged(0, true); self.needsDisplay = YES; }
- (void)mouseDragged:(NSEvent *)e { if (held && self.dragged) self.dragged(e.locationInWindow.x - x0, false); }
- (void)mouseUp:(NSEvent *)e { held = false; self.needsDisplay = YES; }
- (void)drawRect:(NSRect)r { CGFloat h = held || over ? 64 : 48, w = 5; [white(held ? .95 : over ? .7 : .28) setFill]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect((self.bounds.size.width - w) / 2, (self.bounds.size.height - h) / 2, w, h) xRadius:w / 2 yRadius:w / 2] fill]; }
@end

// ---------------------------------------------------------------- the icon pill on top: one round white spot that slides (44 x 40 per icon, like every Okie screen)
@interface Tabs : NSView @property (copy) void (^picked)(NSInteger); @property (nonatomic) NSInteger index; - (instancetype)initWithIcons:(NSArray<NSString *> *)i names:(NSArray<NSString *> *)n; @end
@implementation Tabs { NSArray<NSString *> *icons, *names; Board *thumb; NSMutableArray<NSImageView *> *pics; NSInteger over; }
- (instancetype)initWithIcons:(NSArray<NSString *> *)ic names:(NSArray<NSString *> *)n {
    self = [super initWithFrame:NSMakeRect(0, 0, 10 + ic.count * 44 + (ic.count - 1) * 4, 50)]; icons = ic; names = n; _index = 0; pics = [NSMutableArray new]; thumb = [[Board alloc] initWithFrame:NSMakeRect(5, 5, 44, 40)]; thumb.fill = white(1); thumb.round = 20; [self addSubview:thumb];
    for (NSUInteger i = 0; i < ic.count; i++) { NSRect q = NSMakeRect(5 + i * 48, 5, 44, 40); NSImageView *v = [[NSImageView alloc] initWithFrame:NSInsetRect(q, 12, 10)]; v.imageScaling = NSImageScaleNone; [self addSubview:v]; [pics addObject:v]; [self addToolTipRect:q owner:n[i] userData:NULL]; } [self paint]; return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (NSView *)hitTest:(NSPoint)p { return NSPointInRect(p, self.frame) && !self.hidden ? self : nil; }
- (void)paint { for (NSUInteger i = 0; i < icons.count; i++) pics[i].image = okieIcon(icons[i], 20, (NSInteger)i == _index ? INK : white(.72)); }
- (void)setIndex:(NSInteger)i { if (i == _index || i < 0 || i >= (NSInteger)icons.count) return; _index = i; [self paint]; [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = .28; c.timingFunction = [CAMediaTimingFunction functionWithControlPoints:.2 :.9 :.3 :1]; self->thumb.animator.frame = NSMakeRect(5 + i * 48, 5, 44, 40); }]; }
- (void)mouseDown:(NSEvent *)e { NSInteger i = (NSInteger)floor(([self convertPoint:e.locationInWindow fromView:nil].x - 3) / 48); i = MIN((NSInteger)icons.count - 1, MAX(0, i)); if (i == _index) return; tock(); self.index = i; if (self.picked) self.picked(i); }
- (void)drawRect:(NSRect)r { [white(.10) setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:25 yRadius:25] fill]; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityRadioGroupRole; }
- (NSString *)accessibilityLabel { return names[_index]; }
@end

// darkens the top and the bottom of the picture a little, so the white text on it can be read; clicks go through
@interface Shade : NSView @end
@implementation Shade
- (instancetype)initWithFrame:(NSRect)f { self = [super initWithFrame:f]; CAGradientLayer *g = [CAGradientLayer layer]; g.colors = @[(id)[NSColor colorWithWhite:0 alpha:.25].CGColor, (id)[NSColor colorWithWhite:0 alpha:0].CGColor, (id)[NSColor colorWithWhite:0 alpha:0].CGColor, (id)[NSColor colorWithWhite:0 alpha:.42].CGColor]; g.locations = @[@0, @.14, @.84, @1]; self.layer = g; self.wantsLayer = YES; return self; }
- (NSView *)hitTest:(NSPoint)p { return nil; }
@end

// ---------------------------------------------------------------- small numbers on the picture (temperature, time): icon and text side by side on dark glass
// ---- The level of the camera's microphone as small LED blocks, left and right channel. Lying: white, amber, red with the
// highest number beside it. Standing: green, amber, red. A click changes between the two. Amber from -12 dB, red from -4 (lying) or -3 dB (standing).
@interface Leds : NSView
@property (nonatomic) bool standing; @property (copy) void (^tapped)(void); @property (copy) void (^level)(float *two);      // level = the loudest since the last call, 0 to 1
- (NSSize)size;
@end
@implementation Leds { CADisplayLink *link; double now_[2], top[2], topAt[2], last, best, bestAt; int lit[2], dot[2]; NSString *number; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (int)many { return self.standing ? 20 : 28; }
- (double)step { return self.standing ? 3 : 2; }      // dB per block
- (NSSize)size { return self.standing ? NSMakeSize(42, 20 * 6 + 28) : NSMakeSize(28 * 7 + 72, 32); }
- (void)setStanding:(bool)s { _standing = s; lit[0] = -1; self.needsDisplay = YES; }
- (void)viewDidMoveToWindow { if (self.window && !link) { link = [self displayLinkWithTarget:self selector:@selector(frame:)]; link.preferredFrameRateRange = CAFrameRateRangeMake(20, 30, 30); [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes]; } }
- (void)frame:(CADisplayLink *)l {
    if (self.hidden) return; float v[2] = {0, 0}; if (self.level) self.level(v); const double t = CACurrentMediaTime(), d = fmin(.2, t - last); last = t; bool new_ = false; if (t - bestAt > 2) best = -99;
    for (int c = 0; c < 2; c++) {
        const double db = v[c] > 1e-5 ? 20 * log10(v[c]) : -99; now_[c] = fmax(db, now_[c] - 26 * d); if (db >= top[c]) { top[c] = db; topAt[c] = t; } else if (t - topAt[c] > 1.2) top[c] = fmax(now_[c], top[c] - 30 * d); if (db > best) { best = db; bestAt = t; }      // up at once, down slowly; the highest block stays a moment
        auto blocks = [&](double x) { return (int)fmax(0, fmin([self many], ceil([self many] + x / [self step] - 1e-6))); }; const int a = blocks(now_[c]), b = blocks(top[c]); new_ |= a != lit[c] || b != dot[c]; lit[c] = a; dot[c] = b;
    }
    NSString *n = best < -56 ? @"–" : round(best) >= 0 ? @"0" : [NSString stringWithFormat:@"%.0f", round(best)]; if (![n isEqual:number]) { number = n; new_ = true; } if (new_) self.needsDisplay = YES;
}
- (NSColor *)color:(int)k on:(bool)on { const double db = (k + 1 - [self many]) * [self step]; const bool red = db > (self.standing ? -3 : -4), amber = db > -12; NSColor *c = red ? rgb(0xFF4A3D) : amber ? rgb(0xFFA62B) : self.standing ? rgb(0x2BE56E) : rgb(0xF4F1EC); return on ? c : [c colorWithAlphaComponent:red ? .2 : .13]; }
- (void)drawRect:(NSRect)r {
    const bool s = self.standing; const NSSize z = self.bounds.size; [rgb(0x141210, .55) setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:s ? 13 : 16 yRadius:s ? 13 : 16] fill]; NSDictionary *w = @{NSFontAttributeName: [NSFont systemFontOfSize:7.5 weight:NSFontWeightBold], NSForegroundColorAttributeName: white(.6)};
    for (int c = 0; c < 2; c++) {
        for (int k = 0; k < [self many]; k++) { [[self color:k on:k < lit[c] || k == dot[c] - 1] setFill]; NSRectFillUsingOperation(s ? NSMakeRect(9 + c * 13, z.height - 21 - k * 6, 11, 4.5) : NSMakeRect(25 + k * 7, 9 + c * 8, 5.5, 5.5), NSCompositingOperationSourceOver); }
        NSString *n = c ? @"R" : @"L"; const CGFloat nw = [n sizeWithAttributes:w].width; [n drawAtPoint:s ? NSMakePoint(9 + c * 13 + (11 - nw) / 2, z.height - 15) : NSMakePoint(13, 7 + c * 8) withAttributes:w];
    }
    if (!s && number) { NSDictionary *a = @{NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightSemibold], NSForegroundColorAttributeName: best > -4 ? rgb(0xFF5A4D) : best > -12 ? rgb(0xFFB46A) : white(.8)}; const CGFloat nw = [number sizeWithAttributes:a].width; [number drawAtPoint:NSMakePoint(z.width - 14 - nw, 8.5) withAttributes:a]; }
}
- (void)mouseDown:(NSEvent *)e { if (self.tapped) self.tapped(); }
@end
@interface Gauge : NSView
@property (nonatomic) NSArray<NSArray *> *items; @property (nonatomic) int heat; @property (copy) void (^tapped)(void);      // item = icon, text, 0 fine / 1 warm / 2 hot
- (CGFloat)fit:(CGFloat)room;
@end
@implementation Gauge { NSUInteger used; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (NSFont *)font { return [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightSemibold]; }
- (CGFloat)wide:(NSArray *)i { return 18 + 5 + ceil([i[1] sizeWithAttributes:@{NSFontAttributeName: [self font]}].width); }
- (void)setItems:(NSArray *)a { _items = a; self.needsDisplay = YES; }
- (CGFloat)fit:(CGFloat)room { CGFloat x = 13; used = 0; for (NSArray *i in self.items) { CGFloat w = [self wide:i]; if (x + w + 13 > room) break; x += w + 14; used++; } return used ? x - 14 + 13 : 0; }
- (void)drawRect:(NSRect)r {
    [rgb(0x141210, .55) setFill]; [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:18 yRadius:18] fill]; CGFloat x = 13;
    for (NSUInteger k = 0; k < used && k < self.items.count; k++) { NSArray *i = self.items[k]; int h = [i[2] intValue]; NSColor *c = h == 2 ? rgb(0xFF5A4D) : h ? rgb(0xFFB46A) : white(.92); [okieIcon(i[0], 18, h ? c : white(.7)) drawInRect:NSMakeRect(x, 9, 18, 18)]; [i[1] drawAtPoint:NSMakePoint(x + 23, 10) withAttributes:@{NSFontAttributeName: [self font], NSForegroundColorAttributeName: c}]; x += [self wide:i] + 14; }
}
- (void)mouseDown:(NSEvent *)e { if (self.tapped) self.tapped(); }
@end
