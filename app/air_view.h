// The camera's own screen in the window, while RawCam is connected over Wi-Fi (air.h). It lies where the live picture is with the cable. A click is a finger on the camera's screen, but only on our own menus there, never on Sony's.
@interface AirScreen : NSView
@property (copy) void (^finger)(int x, int y, bool down); @property (copy) void (^menuPressed)(void);
- (void)show;      // something is new: the picture, the words, the button
@end
@implementation AirScreen { CALayer *glass; NSTextField *note; Tap *menu; bool held, seen; double movedAt; std::vector<uint32_t> px; }
- (instancetype)initWithFrame:(NSRect)f {
    self = [super initWithFrame:f]; self.wantsLayer = YES; self.layer.backgroundColor = rgb(0x1B1816).CGColor; glass = [CALayer layer]; glass.cornerRadius = 14; glass.masksToBounds = YES; glass.borderWidth = 1; glass.borderColor = white(.16).CGColor; glass.backgroundColor = rgb(0x0E0D0C).CGColor; glass.contentsGravity = kCAGravityResize; [self.layer addSublayer:glass];
    note = [NSTextField labelWithString:@""]; note.alignment = NSTextAlignmentCenter; note.font = manrope(600, 14); note.textColor = white(.55); [self addSubview:note]; __weak AirScreen *me = self; menu = [Tap look:T_PILL icon:nil title:@"Menu" act:^{ AirScreen *s = me; if (s.menuPressed) s.menuPressed(); }]; menu.toolTip = @"Opens our menu on the camera, here and there"; [self addSubview:menu]; px.resize(Air::SW * Air::SH); return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)layout {
    [super layout]; const CGFloat w = self.bounds.size.width, h = self.bounds.size.height, top = 68, foot = 68, gw = floor(fmax(120, fmin(fmin(w - 40, 960), (h - top - foot - 86) * 4 / 3))), gh = round(gw * 3 / 4), y = round(top + fmax(0, (h - top - foot - gh - 86) / 2));
    [CATransaction begin]; [CATransaction setDisableActions:YES]; glass.frame = CGRectMake(round((w - gw) / 2), y, gw, gh); glass.contentsScale = self.window.backingScaleFactor ?: 2; [CATransaction commit]; note.frame = NSMakeRect(12, y + gh + 12, w - 24, 20); const CGFloat m = menu.wish + 16; menu.frame = NSMakeRect(round((w - m) / 2), y + gh + 44, m, 36);
}
- (void)show {
    seen = air.seen; note.stringValue = seen ? @"The live picture stays on HDMI" : @"Sony's own screen is on now"; NSString *t = air.menu ? @"Close menu" : @"Menu"; if (![t isEqual:menu.title]) { menu.title = t; self.needsLayout = YES; }
    air.picture(px.data()); static CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CFDataRef d = CFDataCreate(nullptr, (const UInt8 *)px.data(), px.size() * 4); CGDataProviderRef p = CGDataProviderCreateWithCFData(d); CGImageRef im = CGImageCreate(Air::SW, Air::SH, 8, 32, Air::SW * 4, cs, kCGImageAlphaNoneSkipLast, p, nullptr, true, kCGRenderingIntentDefault);
    [CATransaction begin]; [CATransaction setDisableActions:YES]; glass.contents = (__bridge id)im; glass.opacity = seen ? 1 : .35; [CATransaction commit]; CGImageRelease(im); CGDataProviderRelease(p); CFRelease(d);
}
- (void)at:(NSEvent *)e down:(bool)down { const NSPoint q = [self convertPoint:e.locationInWindow fromView:nil]; const CGRect g = glass.frame; if (self.finger) self.finger((int)floor((q.x - g.origin.x) / g.size.width * Air::SW), (int)floor((q.y - g.origin.y) / g.size.height * Air::SH), down); }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return NO; }      // the click that brings the window to the front must not press anything
- (void)mouseDown:(NSEvent *)e { const NSPoint q = [self convertPoint:e.locationInWindow fromView:nil]; held = seen && CGRectContainsPoint(glass.frame, q); if (held) { movedAt = now(); [self at:e down:true]; } }
- (void)mouseDragged:(NSEvent *)e { if (held && now() - movedAt > .025) { movedAt = now(); [self at:e down:true]; } }
- (void)mouseUp:(NSEvent *)e { if (held) { held = false; [self at:e down:true]; [self at:e down:false]; } }
@end
