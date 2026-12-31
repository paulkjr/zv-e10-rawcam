// The camera's own Focus Area menu: the same names, the same icons, the chosen one orange. The codes are Sony's (setting 0xD22C).
// Which ones there are is told by the camera itself, for example only "Flexible Spot: L" when S and M are switched off in its menu "Focus Area Limit".
#pragma once

static NSString *areaName(int64_t a) { return a == AREA_WIDE ? @"Wide" : a == AREA_ZONE ? @"Zone" : a == AREA_CENTER ? @"Center" : a == SPOT_S ? @"Flexible Spot: S" : a == SPOT_M ? @"Flexible Spot: M" : a == SPOT_L ? @"Flexible Spot: L" : a == SPOT_MORE ? @"Expand Flexible Spot" : nil; }      // nil = Tracking areas and others that do not work for movies
// drawn after the camera's screen, 44 x 30. The page on the iPhone and iPad gets the same drawings
static NSString *areaArt(int64_t a) {
    NSString *frame = @"<rect x=\"2.4\" y=\"2.4\" width=\"34.2\" height=\"23.6\" stroke-width=\"2.7\"/>", *open = @"<path d=\"M28.6 26H2.4V2.4h34.2v11.4\" stroke-width=\"2.7\"/>";
    NSString *cross = @"<g fill=\"C\" stroke=\"none\"><circle cx=\"19.5\" cy=\"14.2\" r=\"3.5\"/><path d=\"M19.5 5.3l3 3.7h-6zM19.5 23.1l3-3.7h-6zM9.6 14.2l3.7-3v6zM29.4 14.2l-3.7-3v6z\"/></g>";
    if (a == AREA_WIDE) return [frame stringByAppendingString:@"<path d=\"M16 11.4V7.8h7v3.6M16 17V20.6h7V17M11.6 10.7H8.2v7h3.4M27.4 10.7h3.4v7h-3.4\"/>"];
    if (a == AREA_ZONE) return [frame stringByAppendingString:@"<path d=\"M7.4 11.6V8.3h5.4v3.3M16.8 11.6V8.3h5.4v3.3M26.2 11.6V8.3h5.4v3.3M7.4 16.8v3.3h5.4v-3.3M16.8 16.8v3.3h5.4v-3.3M26.2 16.8v3.3h5.4v-3.3\" stroke-width=\"2.1\"/>"];
    if (a == AREA_CENTER) return [frame stringByAppendingString:@"<path d=\"M15.4 11.6V8.8h3M23.6 11.6V8.8h-3M15.4 16.8v2.8h3M23.6 16.8v2.8h-3\"/>"];
    if (a == SPOT_MORE) return [frame stringByAppendingString:@"<g fill=\"C\" stroke=\"none\"><circle cx=\"19.5\" cy=\"14.2\" r=\"2.6\"/></g><path d=\"M12.6 11.2V8h4M26.4 11.2V8h-4M12.6 17.2v3.2h4M26.4 17.2v3.2h-4\"/>"];
    NSString *letter = a == SPOT_S ? @"M40.4 18.6c-.8-1.2-2-1.8-3.4-1.8-1.9 0-3.3 1-3.3 2.6 0 3.6 6.9 1.8 6.9 5.2 0 1.7-1.6 2.7-3.5 2.7-1.7 0-3.1-.7-3.9-2" : a == SPOT_M ? @"M32.8 28.4V17.8l4 5.4 4-5.4v10.6" : @"M34.2 16.6v11.2h7";
    return [NSString stringWithFormat:@"%@%@<path d=\"%@\"/>", open, cross, letter];
}
static NSImage *areaIcon(int64_t a, NSColor *c) {
    static NSMutableDictionary *cache; if (!cache) cache = [NSMutableDictionary new]; c = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace]; NSString *col = [NSString stringWithFormat:@"rgba(%d,%d,%d,%.2f)", (int)(c.redComponent * 255), (int)(c.greenComponent * 255), (int)(c.blueComponent * 255), c.alphaComponent], *key = [NSString stringWithFormat:@"%lld %@", a, col];
    if (NSImage *had = cache[key]) return had; NSString *rgb_ = [NSString stringWithFormat:@"rgb(%d,%d,%d)", (int)(c.redComponent * 255), (int)(c.greenComponent * 255), (int)(c.blueComponent * 255)];
    NSString *svg = [NSString stringWithFormat:@"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"176\" height=\"120\" viewBox=\"0 0 44 30\" fill=\"none\" stroke=\"%@\" stroke-width=\"2.4\" opacity=\"%.2f\">%@</svg>", rgb_, c.alphaComponent, [areaArt(a) stringByReplacingOccurrencesOfString:@"\"C\"" withString:[NSString stringWithFormat:@"\"%@\"", rgb_]]];
    NSImage *im = [[NSImage alloc] initWithData:[svg dataUsingEncoding:NSUTF8StringEncoding]]; im.size = NSMakeSize(44, 30); if (im) cache[key] = im; return im;
}
#define SONYORANGE rgb(0xF6922B)      // the chosen line in the camera's menu

// ---------------------------------------------------------------- the menu: icons in a column, a thin line, the title and the name of the chosen one
@interface AreaList : NSView @property (nonatomic) NSArray<NSNumber *> *items; @property (nonatomic) int64_t on; @property (nonatomic) NSString *hint; @property (nonatomic) CGFloat mid; @property (copy) void (^picked)(int64_t); @end
@implementation AreaList { NSInteger over, down; NSTrackingArea *area; }
static const CGFloat AREAROW = 50;
- (instancetype)initWithFrame:(NSRect)f { self = [super initWithFrame:f]; over = down = -1; return self; }
- (BOOL)isFlipped { return YES; }
- (void)setItems:(NSArray<NSNumber *> *)a { if ([_items isEqual:a]) return; _items = a; self.needsDisplay = YES; }
- (void)setOn:(int64_t)a { if (a == _on) return; _on = a; self.needsDisplay = YES; }
- (void)setHint:(NSString *)t { if ([_hint isEqual:t]) return; _hint = t; self.needsDisplay = YES; }
- (void)setMid:(CGFloat)m { if (m == _mid) return; _mid = m; self.needsDisplay = YES; }
- (CGFloat)top { return fmax(4, round(self.mid - self.items.count * AREAROW / 2)); }
- (NSInteger)rowAt:(NSEvent *)e { const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; const double i = floor((p.y - [self top]) / AREAROW); return p.x < 78 && i >= 0 && i < self.items.count ? (NSInteger)i : -1; }
- (void)updateTrackingAreas { [super updateTrackingAreas]; if (area) [self removeTrackingArea:area]; area = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil]; [self addTrackingArea:area]; }
- (void)mouseMoved:(NSEvent *)e { const NSInteger i = [self rowAt:e]; if (i != over) { over = i; self.needsDisplay = YES; } }
- (void)mouseExited:(NSEvent *)e { if (over >= 0) { over = -1; self.needsDisplay = YES; } }
- (void)mouseDown:(NSEvent *)e { down = [self rowAt:e]; self.needsDisplay = YES; }
- (void)mouseUp:(NSEvent *)e { const NSInteger i = [self rowAt:e]; if (i >= 0 && i == down) { tock(); if (self.picked) self.picked(self.items[i].longLongValue); } down = -1; self.needsDisplay = YES; }
- (void)drawRect:(NSRect)r {
    const CGFloat y0 = [self top], x = 84, room = self.bounds.size.width - x; const NSInteger n = self.items.count; if (!n) return;
    CGFloat size = 19, most = [@"Focus Area" sizeWithAttributes:@{NSFontAttributeName: manrope(700, 100)}].width; for (NSNumber *k in self.items) most = fmax(most, [areaName(k.longLongValue) sizeWithAttributes:@{NSFontAttributeName: manrope(700, 100)}].width); size = fmin(size, floor(room / most * 1000) / 10);
    for (NSInteger i = 0; i < n; i++) { const int64_t a = self.items[i].longLongValue; [areaIcon(a, a == self.on ? SONYORANGE : white(i == down ? .6 : i == over ? 1 : .82)) drawInRect:NSMakeRect(22, y0 + i * AREAROW + 10, 44, 30)]; }
    [white(.22) setFill]; NSRectFill(NSMakeRect(73, y0 + 4, 1, n * AREAROW - 8));
    const bool look = over >= 0 && self.items[over].longLongValue != self.on; drawText(@"Focus Area", NSMakeRect(x, y0 + 8, room + 4, 26), manrope(700, size), white(.96)); drawText(areaName(look ? self.items[over].longLongValue : self.on) ?: @"", NSMakeRect(x, y0 + 32, room + 4, 26), manrope(700, size), look ? white(.55) : SONYORANGE);
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new]; p.lineSpacing = 1; [self.hint drawInRect:NSMakeRect(x, y0 + 64, room, 80) withAttributes:@{NSFontAttributeName: manrope(600, 14), NSForegroundColorAttributeName: white(.45), NSParagraphStyleAttributeName: p}];
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityRadioGroupRole; }
- (NSString *)accessibilityLabel { return [@"Focus Area, " stringByAppendingString:areaName(self.on) ?: @""]; }
@end
