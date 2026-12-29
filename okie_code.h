// The code window: a plain editor for the picture code, in the look of the other pages. Save tries the code first;
// only code that works is used and written to the file.
#pragma once
#include "okie_ui.h"

@interface CodeText : NSTextView @property (copy) void (^save)(void); @end
@implementation CodeText
- (BOOL)performKeyEquivalent:(NSEvent *)e { if ((e.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) == NSEventModifierFlagCommand && [e.charactersIgnoringModifiers isEqual:@"s"]) { if (self.save) self.save(); return YES; } return [super performKeyEquivalent:e]; }
- (void)insertTab:(id)x { [self insertText:@"    " replacementRange:self.selectedRange]; }
- (void)insertNewline:(id)x {      // the new line starts under the old one
    NSRange l = [self.string lineRangeForRange:NSMakeRange(self.selectedRange.location, 0)]; NSUInteger n = 0; while (n < self.selectedRange.location - l.location && [self.string characterAtIndex:l.location + n] == ' ') n++;
    [self insertText:[@"\n" stringByPaddingToLength:n + 1 withString:@" " startingAtIndex:0] replacementRange:self.selectedRange];
}
@end

// line numbers. bad = the line with the mistake
@interface Gutter : NSView @property (weak) NSTextView *text; @property (nonatomic) NSInteger bad; @end
@implementation Gutter
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)r {
    NSLayoutManager *lm = self.text.layoutManager; NSString *s = self.text.string; NSRect vis = self.text.enclosingScrollView.contentView.bounds; CGFloat top = self.text.textContainerInset.height;
    NSRange g = [lm glyphRangeForBoundingRect:NSOffsetRect(vis, 0, -top) inTextContainer:self.text.textContainer], c = [lm characterRangeForGlyphRange:g actualGlyphRange:NULL]; NSInteger n = 1; for (NSUInteger i = 0; i < c.location; i++) n += [s characterAtIndex:i] == '\n';
    for (NSUInteger at = [s lineRangeForRange:NSMakeRange(c.location, 0)].location; at < NSMaxRange(c);) {
        NSRange l = [s lineRangeForRange:NSMakeRange(at, 0)]; NSRect f = [lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:at] effectiveRange:NULL]; CGFloat y = f.origin.y + top - vis.origin.y; bool b = n == self.bad;
        if (b) { [DOTRED setFill]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(8, y, 38, 18) xRadius:9 yRadius:9] fill]; }
        drawText([NSString stringWithFormat:@"%ld", (long)n], NSMakeRect(4, y + 2, 38, 16), [NSFont monospacedDigitSystemFontOfSize:11 weight:b ? NSFontWeightBold : NSFontWeightRegular], white(b ? 1 : .34), 0, NSTextAlignmentRight); at = NSMaxRange(l); n++; }
}
@end

@interface CodeBox : NSObject <NSTextViewDelegate, NSWindowDelegate>
@property (copy) NSString *(^save)(NSString *text);            // nil = works and is running now, else "line: what is wrong" (0 = no line)
@property (copy) NSString *(^running)(void), *(^original)(void); @property (copy) NSString *draft;      // file for text that is not saved yet
@property (readonly) NSWindow *win; @property (readonly) CodeText *text; @property (readonly) bool dirty;
- (void)openAt:(NSString *)key name:(NSString *)name beside:(NSWindow *)w hidden:(bool)test;
- (void)addSlider; - (void)saveNow; - (void)refresh; - (void)speed:(double)ms; - (void)say:(NSString *)a more:(NSString *)b bad:(bool)bad; - (void)keepDraft;
@end
@implementation CodeBox { Board *root; CAGradientLayer *glassy; NSScrollView *scroll; Gutter *gutter; NSTextField *title, *state, *more; Tap *saveBtn, *undoBtn, *origBtn, *spotBtn; Strip *parts; NSString *saved, *key, *keyName; NSMutableArray<NSNumber *> *partAt; NSInteger spot; NSTimer *later; bool shown; }
- (void)build {
    __weak CodeBox *me = self; _win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 820, 900) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
    _win.title = @"RawCam code"; _win.titleVisibility = NSWindowTitleHidden; _win.titlebarAppearsTransparent = YES; _win.releasedWhenClosed = NO; _win.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]; _win.backgroundColor = rgb(0x2B2622); _win.contentMinSize = NSMakeSize(640, 420); _win.delegate = self;
    root = [Board new]; root.wantsLayer = YES; glassy = [CAGradientLayer layer]; glassy.colors = @[(id)rgb(0x35302A).CGColor, (id)rgb(0x2B2622).CGColor]; glassy.startPoint = CGPointMake(.2, 0); glassy.endPoint = CGPointMake(.8, 1); [root.layer insertSublayer:glassy atIndex:0]; _win.contentView = root;
    title = [self label]; state = [self label]; more = [self label]; more.maximumNumberOfLines = 2; more.lineBreakMode = NSLineBreakByWordWrapping; more.cell.truncatesLastVisibleLine = YES;
    NSTextStorage *st = [NSTextStorage new]; NSLayoutManager *lm = [NSLayoutManager new]; [st addLayoutManager:lm]; NSTextContainer *tc = [[NSTextContainer alloc] initWithSize:NSMakeSize(700, 1e7)]; tc.widthTracksTextView = YES; [lm addTextContainer:tc];
    _text = [[CodeText alloc] initWithFrame:NSMakeRect(0, 0, 700, 100) textContainer:tc]; NSTextView *t = _text; objc_setAssociatedObject(t, "storage", st, OBJC_ASSOCIATION_RETAIN); t.minSize = NSZeroSize; t.maxSize = NSMakeSize(1e7, 1e7); t.verticallyResizable = YES; t.autoresizingMask = NSViewWidthSizable; t.textContainerInset = NSMakeSize(4, 12);
    t.richText = NO; t.importsGraphics = NO; t.allowsUndo = YES; t.usesFindBar = YES; t.incrementalSearchingEnabled = YES; t.automaticQuoteSubstitutionEnabled = t.automaticDashSubstitutionEnabled = t.automaticTextReplacementEnabled = t.automaticSpellingCorrectionEnabled = t.continuousSpellCheckingEnabled = t.grammarCheckingEnabled = t.smartInsertDeleteEnabled = t.automaticLinkDetectionEnabled = t.automaticDataDetectionEnabled = t.automaticTextCompletionEnabled = NO; if (@available(macOS 15.0, *)) t.writingToolsBehavior = NSWritingToolsBehaviorNone;
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new]; p.minimumLineHeight = p.maximumLineHeight = 18; p.headIndent = 28; t.defaultParagraphStyle = p; NSFont *mono = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular]; t.font = mono; t.textColor = white(.86); t.typingAttributes = @{NSFontAttributeName: mono, NSForegroundColorAttributeName: white(.86), NSParagraphStyleAttributeName: p}; t.insertionPointColor = white(1); t.selectedTextAttributes = @{NSBackgroundColorAttributeName: rgb(0x6687C6, .55)}; t.drawsBackground = NO; t.delegate = self; _text.save = ^{ [me saveNow]; };
    scroll = [Roll new]; scroll.drawsBackground = YES; scroll.backgroundColor = rgb(0x1D1A17); scroll.hasVerticalScroller = YES; scroll.autohidesScrollers = YES; scroll.scrollerStyle = NSScrollerStyleOverlay; scroll.documentView = t; [root addSubview:scroll]; gutter = [Gutter new]; gutter.clipsToBounds = YES; gutter.text = t; Board *gb = [Board new]; gb.fill = rgb(0x1D1A17); gb.identifier = @"gb"; [root addSubview:gb]; [root addSubview:gutter];
    scroll.contentView.postsBoundsChangedNotifications = YES; [NSNotificationCenter.defaultCenter addObserverForName:NSViewBoundsDidChangeNotification object:scroll.contentView queue:nil usingBlock:^(NSNotification *n) { CodeBox *s = me; if (!s) return; s->gutter.needsDisplay = YES; [s followScroll]; }];
    parts = [Strip new]; parts.big = 12.5; parts.small = 10.5; parts.gap = 18; parts.moved = ^(double v, bool done) { if (done) [me goPart:lround(v)]; }; [root addSubview:parts];
    saveBtn = [Tap look:T_PILL icon:@"check" title:@"Save" act:^{ [me saveNow]; }]; saveBtn.toolTip = @"Command + S"; undoBtn = [Tap look:T_PILL icon:nil title:@"Undo all" act:^{ CodeBox *s = me; if (s) [s put:s->saved]; }]; undoBtn.toolTip = @"Back to the code that is running now"; origBtn = [Tap look:T_PILL icon:nil title:@"Original" act:^{ CodeBox *s = me; if (s.original) [s put:s.original()]; }]; origBtn.toolTip = @"Puts the code back as it came with the app. Runs only after Save.";
    spotBtn = [Tap look:T_PILL icon:@"code" title:@"" act:^{ CodeBox *s = me; if (s) [s goSpot:s->spot + 1]; }]; spotBtn.toolTip = @"Next place in the code where this slider is used"; for (Tap *b in @[saveBtn, undoBtn, origBtn, spotBtn]) [root addSubview:b];
}
- (NSTextField *)label { NSTextField *t = [NSTextField labelWithString:@""]; t.lineBreakMode = NSLineBreakByTruncatingTail; [root addSubview:t]; return t; }
- (void)windowDidResize:(NSNotification *)n { [self arrange]; }
- (void)arrange {
    const CGFloat w = root.bounds.size.width, h = root.bounds.size.height, top = 166; [CATransaction begin]; [CATransaction setDisableActions:YES]; glassy.frame = root.bounds; [CATransaction commit];
    CGFloat x = w - 20; for (Tap *b in @[saveBtn, undoBtn, origBtn]) { CGFloat bw = [b wish]; x -= bw; b.frame = NSMakeRect(x, 40, bw, 34); x -= 8; } CGFloat sw = fmin(280, [spotBtn wish]); spotBtn.frame = NSMakeRect(w - 20 - sw, 82, sw, 34);
    title.frame = NSMakeRect(24, 36, x - 30, 20); state.frame = NSMakeRect(24, 55, x - 30, 32); more.frame = NSMakeRect(24, 88, w - 60 - (spotBtn.hidden ? 0 : sw), 36); parts.frame = NSMakeRect(24, 128, w - 48, 32);
    for (NSView *v in root.subviews) if ([v.identifier isEqual:@"gb"]) v.frame = NSMakeRect(0, top, 52, h - top); gutter.frame = NSMakeRect(0, top, 52, h - top); scroll.frame = NSMakeRect(52, top, w - 52, h - top); gutter.needsDisplay = YES;
}
- (void)say:(NSString *)a more:(NSString *)b bad:(bool)bad {
    title.attributedStringValue = [[NSAttributedString alloc] initWithString:@"PICTURE CODE" attributes:@{NSFontAttributeName: manrope(700, 14), NSForegroundColorAttributeName: white(.7), NSKernAttributeName: @2.4}]; state.font = manrope(700, 23); state.textColor = bad ? rgb(0xE0964F) : OKIEBLUE; state.stringValue = a; more.font = manrope(600, 13); more.textColor = white(.66); more.stringValue = b;
}
// ---- text
- (void)load:(NSString *)s { [_text.textStorage replaceCharactersInRange:NSMakeRange(0, _text.string.length) withAttributedString:[[NSAttributedString alloc] initWithString:s attributes:_text.typingAttributes]]; [_text.undoManager removeAllActions]; }
- (void)put:(NSString *)s { if (!s || [s isEqual:_text.string]) return; NSRange a = NSMakeRange(0, _text.string.length); NSPoint at = scroll.contentView.bounds.origin; if (![_text shouldChangeTextInRange:a replacementString:s]) return; [_text.textStorage replaceCharactersInRange:a withAttributedString:[[NSAttributedString alloc] initWithString:s attributes:_text.typingAttributes]]; [_text didChangeText]; [_text scrollPoint:at]; }      // can be undone with Command + Z
- (void)refresh {      // the file was changed from outside, or this is the first time
    NSString *now = self.running ? self.running() : @"", *d = shown ? nil : [NSString stringWithContentsOfFile:self.draft encoding:NSUTF8StringEncoding error:nil]; bool had = _dirty; saved = now; if (had) { [self mark]; return; }
    [self load:d.length ? d : now]; [self mark]; [self colours]; [self say:_dirty ? @"Not saved yet" : @"Running" more:_dirty ? @"Your text from last time. Save tries it, Undo all goes back." : @"Command + S saves. A mistake never stops the picture." bad:_dirty];
}
- (void)mark { _dirty = ![_text.string isEqual:saved]; saveBtn.on = _dirty; saveBtn.enabled = undoBtn.enabled = _dirty; saveBtn.needsDisplay = undoBtn.needsDisplay = YES; _win.documentEdited = _dirty; }
- (void)textDidChange:(NSNotification *)n { bool was = _dirty; [self mark]; gutter.bad = 0; gutter.needsDisplay = YES; if (_dirty) [self say:@"Not saved yet" more:@"The picture still runs the code from before. Command + S saves." bad:true]; else if (was) [self say:@"Running" more:@"Command + S saves. A mistake never stops the picture." bad:false]; [later invalidate]; __weak CodeBox *me = self; later = [NSTimer scheduledTimerWithTimeInterval:.15 repeats:NO block:^(NSTimer *t) { [me colours]; [me keepDraft]; }]; }
- (void)keepDraft { if (!shown) return; if (_dirty) [_text.string writeToFile:self.draft atomically:YES encoding:NSUTF8StringEncoding error:nil]; else [NSFileManager.defaultManager removeItemAtPath:self.draft error:nil]; }
- (void)saveNow {
    NSString *t = [_text.string copy], *e = self.save ? self.save(t) : nil; [_text breakUndoCoalescing]; int line = e.intValue; NSRange c = [e rangeOfString:@": "];
    if (!e) { saved = t; gutter.bad = 0; [self mark]; [self say:@"Running" more:@"Saved. The picture uses it now." bad:false]; } else { gutter.bad = line; [self say:line ? [NSString stringWithFormat:@"Mistake in line %d", line] : @"Mistake" more:[NSString stringWithFormat:@"%@\nThe picture still runs the code from before.", c.length ? [e substringFromIndex:NSMaxRange(c)] : e] bad:true]; if (line) [self goLine:line]; }
    gutter.needsDisplay = YES; [self keepDraft]; [self colours];
}
- (void)speed:(double)ms { if (!_win.visible || _dirty || gutter.bad || ![state.stringValue hasPrefix:@"Running"]) return; NSString *s = ms > 0 ? [NSString stringWithFormat:@"Running · %.0f ms", ms] : @"Running"; if ([state.stringValue isEqual:s]) return; state.stringValue = s; state.textColor = ms > 25 ? rgb(0xE0964F) : OKIEBLUE; state.toolTip = @"Time for one picture. The limit is 33 ms."; }
// ---- colours of the words, the parts in the strip, the places of the picked slider
- (void)each:(NSString *)rx do:(void (^)(NSTextCheckingResult *m))f { static NSMutableDictionary *had; if (!had) had = [NSMutableDictionary new]; NSRegularExpression *r = had[rx] ?: (had[rx] = [NSRegularExpression regularExpressionWithPattern:rx options:NSRegularExpressionAnchorsMatchLines error:nil]); NSString *s = _text.string; [r enumerateMatchesInString:s options:0 range:NSMakeRange(0, s.length) usingBlock:^(NSTextCheckingResult *m, NSMatchingFlags g, BOOL *stop) { if (m) f(m); }]; }
- (NSArray<NSValue *> *)spots { NSMutableArray *a = [NSMutableArray new]; if (key) [self each:[NSString stringWithFormat:@"^[ \\t]*SLIDER\\([ \\t]*%@\\b[^\\n]*|\\bP\\.%@\\b", key, key] do:^(NSTextCheckingResult *m) { [a addObject:[NSValue valueWithRange:m.range]]; }]; return a; }
- (void)colours {
    NSLayoutManager *lm = _text.layoutManager; NSRange all = NSMakeRange(0, _text.string.length); [lm removeTemporaryAttribute:NSForegroundColorAttributeName forCharacterRange:all]; [lm removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:all]; auto paint = [&](NSString *rx, NSColor *c) { [self each:rx do:^(NSTextCheckingResult *m) { [lm addTemporaryAttribute:NSForegroundColorAttributeName value:c forCharacterRange:m.range]; }]; };
    paint(@"\\b\\d+\\.?\\d*(e-?\\d+)?[fu]?\\b", rgb(0xFFB27A)); paint(@"\\b(float[234]?|int[234]?|uint[234]?|bool|void|for|if|else|return|constant|static|kernel|struct|continue|using|namespace|select|constexpr|sampler|texture[23]d)\\b", rgb(0x8FAEEA)); paint(@"\\bP\\.\\w+|\\bSLIDERS?\\b", rgb(0xEBC8D0)); paint(@"\"[^\"\\n]*\"", rgb(0xFFB27A)); paint(@"//[^\\n]*", white(.46)); paint(@"^// =+ .*$", white(.95));
    for (NSValue *v in [self spots]) [lm addTemporaryAttribute:NSBackgroundColorAttributeName value:rgb(0x6687C6, .34) forCharacterRange:v.rangeValue];
    NSMutableArray *names = [NSMutableArray new]; partAt = [NSMutableArray new]; [self each:@"^// =+ (.+)$" do:^(NSTextCheckingResult *m) { [names addObject:[self->_text.string substringWithRange:[m rangeAtIndex:1]]]; [self->partAt addObject:@(m.range.location)]; }]; parts.items = names; [self followScroll]; [self showSpot];
}
- (CGFloat)yOf:(NSUInteger)c { NSLayoutManager *lm = _text.layoutManager; if (c >= _text.string.length) c = _text.string.length ? _text.string.length - 1 : 0; [lm ensureLayoutForCharacterRange:NSMakeRange(0, c + 1)]; return [lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:c] effectiveRange:NULL].origin.y + _text.textContainerInset.height; }
- (void)scrollTo:(NSUInteger)c up:(CGFloat)up { [_text.layoutManager ensureLayoutForTextContainer:_text.textContainer]; [_text sizeToFit]; CGFloat most = fmax(0, _text.frame.size.height - scroll.contentView.bounds.size.height); [scroll.contentView scrollToPoint:NSMakePoint(0, fmin(most, fmax(0, [self yOf:c] - up)))]; [scroll reflectScrolledClipView:scroll.contentView]; gutter.needsDisplay = YES; }
- (void)goPart:(NSInteger)i { if (i < 0 || i >= (NSInteger)partAt.count) return; [self scrollTo:partAt[i].unsignedIntegerValue up:10]; }
- (void)followScroll { if (parts.busy || !partAt.count) return; CGFloat y = scroll.contentView.bounds.origin.y; NSInteger at = 0; for (NSUInteger i = 0; i < partAt.count; i++) if (partAt[i].unsignedIntegerValue < _text.string.length && [self yOf:partAt[i].unsignedIntegerValue] <= y + 60) at = i; if (parts.pos != at) parts.pos = at; }
- (void)goLine:(int)n { NSString *s = _text.string; NSUInteger at = 0; for (int i = 1; i < n && at < s.length; i++) at = NSMaxRange([s lineRangeForRange:NSMakeRange(at, 0)]); if (at >= s.length) return; NSRange l = [s lineRangeForRange:NSMakeRange(at, 0)]; [self scrollTo:at up:120]; _text.selectedRange = NSMakeRange(l.location, 0); }
- (void)showSpot { NSUInteger n = [self spots].count; spotBtn.hidden = !key || !n; spotBtn.title = [NSString stringWithFormat:@"%@ · %ld of %lu", keyName, (long)MIN((NSInteger)n, spot + 1), (unsigned long)n]; [self arrange]; }
- (void)goSpot:(NSInteger)i { NSArray<NSValue *> *a = [self spots]; if (!a.count) return; spot = i % (NSInteger)a.count; [self scrollTo:a[spot].rangeValue.location up:120]; [self showSpot]; [_text showFindIndicatorForRange:a[spot].rangeValue]; }
- (void)openAt:(NSString *)k name:(NSString *)name beside:(NSWindow *)w hidden:(bool)test {
    if (!_win) { [self build]; [self say:@"" more:@"" bad:false]; [self refresh]; shown = true;
        if (test) [_win setFrameOrigin:NSMakePoint(-6000, 100)]; else if (![_win setFrameUsingName:@"RawCam code"]) { NSRect v = (w.screen ?: NSScreen.mainScreen).visibleFrame, m = w.frame, f = _win.frame; f.size.height = fmin(v.size.height - 20, m.size.height); CGFloat right = NSMaxX(v) - NSMaxX(m), left = m.origin.x - v.origin.x; f.size.width = fmin(860, fmax(700, fmax(left, right) - 16)); f.origin.x = right >= left ? fmin(NSMaxX(m) + 8, NSMaxX(v) - f.size.width) : fmax(v.origin.x, m.origin.x - 8 - f.size.width); f.origin.y = NSMaxY(m) - f.size.height; [_win setFrame:f display:NO]; } if (!test) _win.frameAutosaveName = @"RawCam code"; }
    else if (!_dirty) [self refresh]; if (test) [_win orderBack:nil]; else [_win makeKeyAndOrderFront:nil]; [_win makeFirstResponder:_text]; [self arrange]; key = k; keyName = name; spot = 0; [self colours]; if (k) [self goSpot:0];
}
- (void)addSlider {      // a new line under the last slider, ready to fill in
    __block NSUInteger at = 0; NSMutableSet *used = [NSMutableSet new]; [self each:@"^[ \\t]*SLIDER\\([ \\t]*(\\w+)[^\\n]*\\n?" do:^(NSTextCheckingResult *m) { at = NSMaxRange(m.range); [used addObject:[self->_text.string substringWithRange:[m rangeAtIndex:1]]]; }]; int n = 1; while ([used containsObject:[NSString stringWithFormat:@"my%d", n]]) n++;
    NSString *l = [NSString stringWithFormat:@"SLIDER(my%d,      \"My slider\",       0,    1,   0.5,  0.01)    // Say here what it does. Use it in the code as P.my%d\n", n, n]; [_text insertText:l replacementRange:NSMakeRange(at, 0)]; key = [NSString stringWithFormat:@"my%d", n]; keyName = @"My slider"; spot = 0; [self colours]; [self goSpot:0]; _text.selectedRange = NSMakeRange(at + [l rangeOfString:@"My slider"].location, 9);
    [self say:@"New slider" more:@"1. Give it a name.  2. Write what it does, for example  o.r *= P.my1;  in PICTURE, at YOUR CODE.  3. Save." bad:false]; more.stringValue = [more.stringValue stringByReplacingOccurrencesOfString:@"my1" withString:key];
}
@end
