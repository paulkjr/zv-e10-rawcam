// RawCam on the iPad and the iPhone, the part inside the app: what the page gets to know, what it may do, the small live
// picture, and the card with the QR code. Read in the middle of @implementation App. The network part is remote.h.
static NSString *textOf(id o) { NSData *d = [NSJSONSerialization dataWithJSONObject:o options:NSJSONWritingWithoutEscapingSlashes error:nil]; return d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : @"{}"; }
static Remote::Blob jpegOf(const void *px, int w, int h, double quality) {
    static CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CGDataProviderRef p = CGDataProviderCreateWithData(NULL, px, (size_t)w * h * 4, NULL); CGImageRef im = CGImageCreate(w, h, 8, 32, w * 4, cs, kCGImageAlphaNoneSkipLast, p, NULL, false, kCGRenderingIntentDefault);
    NSMutableData *d = [NSMutableData new]; CGImageDestinationRef o = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)d, CFSTR("public.jpeg"), 1, NULL); bool ok = false;
    if (o && im) { CGImageDestinationAddImage(o, im, (__bridge CFDictionaryRef)@{(id)kCGImageDestinationLossyCompressionQuality: @(quality)}); ok = CGImageDestinationFinalize(o); } if (o) CFRelease(o); CGImageRelease(im); CGDataProviderRelease(p);
    return ok ? std::make_shared<const std::string>((const char *)d.bytes, d.length) : nullptr;
}
static NSString *const VIEW_CODE = @R"(
#include <metal_stdlib>
using namespace metal;
kernel void smaller(texture2d<float, access::sample> in [[texture(0)]], device uchar4 *out [[buffer(1)]], constant uint2 &size [[buffer(2)]], uint2 g [[thread_position_in_grid]])
{
    constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::linear); float2 d = 1.0f / float2(size), p = (float2(g) + 0.5f) * d, q = d * 0.25f;
    float3 c = in.sample(s, p + float2(-q.x, -q.y)).rgb + in.sample(s, p + float2(q.x, -q.y)).rgb + in.sample(s, p + float2(-q.x, q.y)).rgb + in.sample(s, p + q).rgb;
    out[g.y * size.x + g.x] = uchar4(uchar3(saturate(c * 0.25f) * 255.0f + 0.5f), 255);
})";

// ---- on and off. The setting "remote": 0 = off, 1 = on, the card shows the way at home, 2 = on, the card shows the way from everywhere (Tailscale)
- (NSString *)keyPath { return [self.home stringByAppendingPathComponent:@"remote_key"]; }
- (void)remoteStart {
    static const int PORT = getenv("RAWCAM_PORT") ? atoi(getenv("RAWCAM_PORT")) : 4002; if (remote.on || ![set[@"remote"] intValue]) return; __weak App *me = self;
    if (!viewQ) {
        viewQ = dispatch_queue_create("remote picture", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0)); NSError *e; viewPipe = [dev newComputePipelineStateWithFunction:[[dev newLibraryWithSource:VIEW_CODE options:nil error:&e] newFunctionWithName:@"smaller"] error:&e]; if (!viewPipe) say("remote: %s", e.localizedDescription.UTF8String);
        for (int i = 0; i < 3; i++) { viewBuf[i] = [dev newBufferWithLength:SIZES[i][0] * SIZES[i][1] * 4 options:MTLResourceStorageModeShared]; viewBusy[i] = false; }
        remote.file = [me](const std::string &p) { return [me remoteFile:p]; }; remote.changed = [me] { dispatch_async(dispatch_get_main_queue(), ^{ [me remoteLooked]; }); };
        remote.got = [me](int who, const std::string &t) { NSData *d = [NSData dataWithBytes:t.data() length:t.size()]; dispatch_async(dispatch_get_main_queue(), ^{ id c = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil]; if ([c isKindOfClass:NSDictionary.class]) [me remoteDo:c from:who]; }); };
    }
    if (remote.key.empty()) { NSString *k = [[NSString stringWithContentsOfFile:[self keyPath] encoding:NSUTF8StringEncoding error:nil] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; if (k.length >= 20) remote.key = k.UTF8String; else [self freshKey]; }
    remote.away = [set[@"remote"] intValue] == 2; remoteNo = remote.start(PORT) ? nil : @"Another program uses this door"; say(remoteNo ? "remote: port %d is taken" : "remote: open for iPad and iPhone, port %d", PORT); lutsNew = looksNew = true;
    if (!remoteTimer) { remoteTimer = [NSTimer timerWithTimeInterval:.1 repeats:YES block:^(NSTimer *t) { [me remoteTick]; }]; [NSRunLoop.mainRunLoop addTimer:remoteTimer forMode:NSRunLoopCommonModes]; }
}
- (void)freshKey {      // only the owner of this Mac can read the file
    remote.key = Remote::freshKey(); NSString *p = [self keyPath]; unlink(p.fileSystemRepresentation); const int f = open(p.fileSystemRepresentation, O_CREAT | O_EXCL | O_WRONLY, 0600); if (f < 0 || write(f, remote.key.data(), remote.key.size()) != (ssize_t)remote.key.size()) say("remote: the key could not be saved"); if (f >= 0) close(f);
}
- (void)remoteWay:(int)w { if (w == 1 && remote.away) remote.stop(); set[@"remote"] = @(w); remote.away = w == 2; [self saveSoon]; if (w) [self remoteStart]; else { remote.stop(); [self remoteLooked]; } [self drawRemote]; }
- (Remote::File)remoteFile:(const std::string &)p {      // on a network thread
    static NSString *const dir = NSProcessInfo.processInfo.environment[@"RAWCAM_PAGE"] ?: NSBundle.mainBundle.resourcePath; Remote::File f; auto give = [&](NSString *n, const char *type) { if (NSData *d = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:n]] ?: [NSData dataWithContentsOfFile:[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:n]]) { f.type = type; f.data = std::make_shared<const std::string>((const char *)d.bytes, d.length); } };
    if (p == "/") give(@"remote.html", "text/html; charset=utf-8"); else if (p == "/app.js") give(@"remote.js", "text/javascript; charset=utf-8"); else if (p == "/manrope.ttf") give(@"Manrope-latin.ttf", "font/ttf"); else if (p == "/sora.ttf") give(@"Sora-tab.ttf", "font/ttf"); else if (p == "/icon.png") give(@"remote_icon.png", "image/png");
    else if (p == "/icons.js") { f.type = "text/javascript; charset=utf-8"; f.data = std::make_shared<const std::string>(("const ICONS=" + std::string(textOf(okieIcons()).UTF8String) + ";")); } return f;
}

// ---- the small live picture. Only made while somebody looks at it
- (void)encodeView:(id<MTLComputeCommandEncoder>)e from:(id<MTLTexture>)t sizes:(int)mask {
    for (int i = 0; i < 3; i++) if (mask >> i & 1) { uint32_t s[2] = {(uint32_t)SIZES[i][0], (uint32_t)SIZES[i][1]}; [e setTexture:t atIndex:0]; [e setBuffer:viewBuf[i] offset:0 atIndex:1]; [e setBytes:s length:8 atIndex:2]; [self encode:e pipe:viewPipe w:s[0] h:s[1]]; }
}
- (int)viewsWanted { int m = remote.sizes, out = 0; for (int i = 0; i < 3; i++) if (m >> i & 1 && !viewBusy[i].exchange(true)) out |= 1 << i; return out; }
- (void)viewsReady:(int)mask { for (int i = 0; i < 3; i++) if (mask >> i & 1) dispatch_async(viewQ, ^{ @autoreleasepool { if (self->remote.hungry(i)) self->remote.picture(Remote::PICTURE, jpegOf(self->viewBuf[i].contents, SIZES[i][0], SIZES[i][1], i ? .7 : .5), i); self->viewBusy[i] = false; } }); }
- (void)sendSmall:(int)kind pixels:(std::shared_ptr<std::vector<uint8_t>>)px rows:(int)h { dispatch_async(viewQ, ^{ @autoreleasepool { self->remote.picture(kind, jpegOf(px->data(), W / PEEK, h, .8)); } }); }
- (void)peeks { const bool one = page == 1; if (!(peekOn = (one && group == 0) || remote.light)) peekPix.clear(); tilesOn = (one && group == 4) || remote.tiles; }      // which small copies does the picture thread make?
- (void)remoteLooked {      // a device came or went
    [self peeks]; const int n = (int)remote.known().size(); if (remoteBtn.on != (n > 0)) { remoteBtn.on = n > 0; [dock look]; } if (n > remoteWas && remoteCard && !remoteCard.hidden) { __weak App *me = self; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 900 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [me showRemote:NO]; }); } remoteWas = n; [self drawRemote];
}

// ---- what the page knows
- (NSString *)lutKey:(NSString *)p { uint64_t h = 1469598103934665603ull; for (const char *c = p.stringByExpandingTildeInPath.UTF8String; c && *c; c++) h = (h ^ (uint8_t)*c) * 1099511628211ull; return [NSString stringWithFormat:@"%016llx", h]; }
- (NSString *)lutTitle:(NSString *)p { return [self tidy:p.lastPathComponent.stringByDeletingPathExtension]; }
- (NSDictionary *)remoteHello {      // things that do not change while it runs
    NSMutableArray *k = [NSMutableArray new], *a = [NSMutableArray new], *r = [NSMutableArray new]; for (auto &x : KNOBS) [k addObject:@{@"k": x.key, @"t": x.title, @"g": @(x.group), @"lo": @(x.lo), @"hi": @(x.hi), @"d": @(x.def), @"s": @(x.step), @"o": @(x.off), @"m": @(x.scale), @"f": x.fmt, @"n": @(x.none)}];
    for (auto &x : adj) [a addObject:@{@"k": x.key, @"t": x.title, @"tip": x.tip ?: @"", @"lo": @(x.lo), @"hi": @(x.hi), @"d": @(x.def), @"s": @(x.step)}]; for (int i = 0; i < NREADY; i++) [r addObject:@{@"pp": @(READY[i].pp), @"t": [self readyName:i], @"g": @(READY[i].gamma), @"c": @(READY[i].colour)}];
    NSMutableArray *c = [NSMutableArray new]; for (int i = 0; i < 3; i++) [c addObject:curveSave(curveNamed(i))]; NSMutableDictionary *art = [NSMutableDictionary new]; for (int v : {AREA_WIDE, AREA_ZONE, AREA_CENTER, SPOT_S, SPOT_M, SPOT_L, SPOT_MORE}) art[@(v).stringValue] = @[areaName(v), areaArt(v)]; return @{@"t": @"hello", @"knobs": k, @"adj": a, @"ready": r, @"gammas": GAMMAS, @"colours": COLOURS, @"curves": c, @"tile": @[@(W / PEEK), @(H / PEEK)], @"areas": art};
}
- (NSDictionary *)remoteOptions { NSMutableDictionary *d = [@{@"t": @"options"} mutableCopy]; NSString *n[3] = {@"iso", @"shutter", @"fstop"}; int cam[3] = {ISO, SHUTTER, FSTOP}; for (int i = 0; i < 3; i++) { NSMutableArray *a = [NSMutableArray new]; for (int64_t v : [self options:cam[i]]) [a addObject:@(v)]; d[n[i]] = a; } return d; }
- (NSDictionary *)remoteLUTs {
    NSMutableArray *f = [NSMutableArray new]; lutById = [NSMutableDictionary new];
    for (NSString *g in groupNames) { NSMutableArray *l = [NSMutableArray new]; for (NSString *p in groups[g]) { NSString *k = [self lutKey:p]; lutById[k] = p; [l addObject:@[k, [self lutTitle:p]]]; } [f addObject:@{@"id": g, @"t": [self nameOf:g], @"l": l}]; }
    NSMutableArray *s = [NSMutableArray new]; for (NSString *p in [self favs]) [s addObject:[self lutKey:p]]; return @{@"t": @"luts", @"folders": f, @"stars": s};
}
- (NSDictionary *)remoteLooks { NSMutableArray *a = [NSMutableArray new]; NSDateFormatter *df = [NSDateFormatter new]; df.dateStyle = NSDateFormatterMediumStyle; df.timeStyle = NSDateFormatterShortStyle; for (NSString *n in [self lookNames]) [a addObject:@[n, [df stringFromDate:[NSFileManager.defaultManager attributesOfItemAtPath:[self lookFile:n] error:nil].fileModificationDate ?: NSDate.date]]]; return @{@"t": @"looks", @"l": a}; }
- (NSDictionary *)remoteState {
    NSMutableDictionary *s = [NSMutableDictionary new]; auto num = [&](NSString *k) { id v = self->set[k]; s[k] = [v isKindOfClass:NSNumber.class] && isfinite([v doubleValue]) ? v : @0; }; for (auto &k : KNOBS) num(k.key); for (auto &k : adj) num(k.key); for (NSString *k in @[@"lutOn", @"normal", @"gamma", @"gamut", @"view", @"turn", @"celsius"]) num(k);
    if (air.live) s[@"kelvin"] = @([self warmNow]);
    NSMutableArray *cam = [NSMutableArray new], *want = [NSMutableArray new]; for (int k = 0; k < NPROP; k++) { [cam addObject:@(camNow[k].load())]; [want addObject:@(camWant[k].load())]; }
    const double since = liveSince; bool bad = false, good = false; const bool lut_ = [set[@"lut"] length], mine_ = lut_ && [self mine].length && [[set[@"lut"] stringByExpandingTildeInPath] isEqual:[self mine].stringByExpandingTildeInPath]; NSString *note = [self qualityWords:&bad], *late = [self latencyWords:&good];
    return @{@"t": @"s", @"s": s, @"curve": curveSave(curves), @"cam": cam, @"want": want, @"live": liveText ?: @"", @"bad": @(liveBad), @"lut": lut_ ? [self lutKey:set[@"lut"]] : @"", @"lutName": lut_ ? [self lutTitle:set[@"lut"]] : @"", @"mine": @(mine_), @"hasMine": @([self mine].length > 0), @"mode": [self modeName], @"ready": @([self readyNow]), @"undo": @(before != nil),
             @"raw": @(wantKind.load()), @"note": note, @"noteBad": @(bad), @"free": @(freeOk.load()), @"late": @(mail.depth.load()), @"most": @(mail.most.load()), @"advised": @(tip.advised), @"beat": @(round(mail.period * 1e5) / 100), @"lateNote": late, @"lateGood": @(good), @"follow": @(following.load()), @"tap": @([self canTap]), @"fk": [self focusKinds], @"fi": @([self focusKind]), @"fw": @[[self focusWord], [self focusWords:YES]], @"frames": tracking || trackWait || now() - spotAt < 3 || now() - framesAsked < 5 ? [self focusFrames] : @[], @"track": @(tracking || trackWait), @"areas": hasAreas() ? [self areaCodes] : @[], @"area": @([self areaNow]), @"zone": @([self zoneMoves] ? [self zonePlace] : 0),
             @"body": @(bodyC10.load()), @"cell": @(cellC10.load()), @"min": since > 0 ? @((int)((now() - since) / 60)) : @-1, @"rec": recLeft > 0 ? @(recLeft / (is60(kindNow) ? 60 : 30) + 1) : @0, @"fps": @[@(round(fpsIn)), @(round(fpsOut))], @"old": @(oldBy.load() + (int)queued.load()), @"lost": @(lostSeq.load()), @"drops": @(camDrops.load()), @"gpu": @(round(gpuMs)), @"obs": @(syphon.hasClients)};
}
- (void)remoteTick {      // 10 times a second, but only what is new goes out
    if (!remote.on) return; static int n = 0; if (++n % 50 == 0) remote.tellName(); if (remote.known().empty()) { sentState = nil; return; } if (remote.tiles) autoNormal = [set[@"normal"] boolValue];
    if (n % 5 == 0) { NSString *o = textOf([self remoteOptions]); if (![o isEqual:sentOptions]) { sentOptions = o; remote.tell(o.UTF8String); } NSDate *d = [NSFileManager.defaultManager attributesOfItemAtPath:[self folder:@"looks"] error:nil].fileModificationDate; if (looksNew || (d && ![d isEqual:looksDate])) { looksNew = false; looksDate = d; remote.tell(textOf([self remoteLooks]).UTF8String); } if (n % 20 == 0 && now() - tipAt > 2) { tipAt = now(); tip = mail.tip(); line.mark = tip.advised; } }
    if (lutsNew) { lutsNew = false; remote.tell(textOf([self remoteLUTs]).UTF8String); } NSString *t = textOf([self remoteState]); if ([t isEqual:sentState]) return; sentState = t; remote.tell(t.UTF8String);
}
- (void)remoteSay:(NSString *)t to:(int)who { remote.tell(textOf(@{@"t": @"say", @"m": t}).UTF8String, who); }

// ---- what the page may do. Every number is checked, a LUT or a look can only be one from the lists
- (void)remoteDo:(NSDictionary *)c from:(int)who {
    auto num = [&](NSString *k) -> NSNumber * { return [c[k] isKindOfClass:NSNumber.class] && isfinite([c[k] doubleValue]) ? c[k] : nil; }; auto word = [&](NSString *k) -> NSString * { return [c[k] isKindOfClass:NSString.class] ? c[k] : @""; }; NSString *a = word(@"a"), *k = word(@"k"); NSNumber *v = num(@"v"); const int i = v ? (int)fmin(1e6, fmax(-1e6, v.doubleValue)) : 0;
    if ([a isEqual:@"hello"]) { for (NSDictionary *d in @[[self remoteHello], [self remoteOptions], [self remoteLUTs], [self remoteLooks], [self remoteState]]) remote.tell(textOf(d).UTF8String, who); return; }
    if ([a isEqual:@"see"]) { remote.looks(who, num(@"on").boolValue, num(@"size").intValue, num(@"page").intValue, num(@"group").intValue); return; } if ([a isEqual:@"still here"]) return;
    if ([a isEqual:@"set"] && v && air.live && [k isEqual:@"kelvin"]) air.kelvinWant = MIN(9000, MAX(2500, i));
    else if ([a isEqual:@"set"] && v) {
        for (auto &x : KNOBS) if ([x.key isEqual:k]) { set[k] = @(fmin(x.hi, fmax(x.lo, v.doubleValue))); if (x.group == G_LIGHT) [self touchedLight]; [self changed]; } for (auto &x : adj) if ([x.key isEqual:k]) { set[k] = @(fmin(x.hi, fmax(x.lo, v.doubleValue))); [self changed]; }
    } else if ([a isEqual:@"cam"] && v) {
        const int cam = [self camOf:k]; if (cam < 0 || camNow[cam] < 0) return; const int64_t x = v.longLongValue; bool there = false; for (int64_t o : [self options:cam]) there |= o == x; if (there) camWant[cam] = x == camNow[cam] ? -1 : x;
    } else if ([a isEqual:@"near"] && v) { if ([self manualFocus]) focusMove += MIN(40, MAX(-40, i)); }
    else if ([a isEqual:@"lut"]) { if (NSString *p = lutById[k]) { [self useLUT:p]; [self followLUT]; } } else if ([a isEqual:@"star"]) { if (NSString *p = lutById[k]) [self starLUT:p]; }
    else if ([a isEqual:@"lutOn"]) { if ([set[@"lut"] length]) [self lutSwitch]; } else if ([a isEqual:@"mine"]) [self myLUT:nil]; else if ([a isEqual:@"base"]) [self basePicked:![set[@"normal"] boolValue]];
    else if ([a isEqual:@"mode"]) [self takeMode:num(@"g") ? MIN(6, MAX(0, num(@"g").intValue)) : -1 colour:num(@"c") ? MIN(3, MAX(0, num(@"c").intValue)) : -1];
    else if ([a isEqual:@"ready"] && v) [self takeReady:MIN(2, MAX(0, i))]; else if ([a isEqual:@"auto"]) [self autoLight]; else if ([a isEqual:@"light"]) [self resetLight];
    else if ([a isEqual:@"curve"] && [c[@"v"] isKindOfClass:NSDictionary.class]) { [self touchedLight]; curves = curveRead(c[@"v"]); [self curveChanged]; }
    else if ([a isEqual:@"look"]) { if ([[self lookNames] containsObject:k]) { [self loadLook:[self lookFile:k]]; [self followLUT]; [self remoteSay:[k stringByAppendingString:@" is on"] to:who]; } }
    else if ([a isEqual:@"saveLook"]) { NSString *n = [self saveLookAs:k.length > 60 ? [k substringToIndex:60] : k]; [self remoteSay:n ? [n stringByAppendingString:@" is saved"] : @"This name does not work" to:who]; } else if ([a isEqual:@"resetAll"]) [self reset:nil];
    else if ([a isEqual:@"raw"] && v) [self rawKind:MIN((int)FAST, MAX((int)PACKED, i))]; else if ([a isEqual:@"free"] && v) [self freeKind:i != 0]; else if ([a isEqual:@"follow"] && v) [self follow:i != 0]; else if ([a isEqual:@"late"] && v) [self latency:i];
    else if ([a isEqual:@"fix"]) { [self realign:nil]; [self remoteSay:@"Starting the picture again" to:who]; } else if ([a isEqual:@"photo"]) { [self takePhoto:nil]; [self remoteSay:@"Photo is on the Mac" to:who]; } else if ([a isEqual:@"record"]) [self recordRaw:nil];
    else if ([a isEqual:@"view"] && v) { set[@"view"] = @(MIN(5, MAX(0, i))); eyeBtn.on = i != 0; [self applyKnobs]; } else if ([a isEqual:@"celsius"]) { set[@"celsius"] = @(![set[@"celsius"] boolValue]); [self saveSoon]; [self drawGauge]; }
    else if ([a isEqual:@"focus"] && v) { if (i >= 0 && i < (int)[self focusKinds].count) [self focusTo:i]; } else if ([a isEqual:@"area"] && v) { if ([[self areaCodes] containsObject:@(i)]) [self area:i]; } else if ([a isEqual:@"untrack"]) [self untrack]; else if ([a isEqual:@"frames"]) { framesAsked = now(); return; }
    else if ([a isEqual:@"tap"] && num(@"x") && num(@"y")) { const int t = num(@"turn").intValue; if (t == 0 || t == 90 || t == 180 || t == 270) [self focusAtX:fmin(1, fmax(0, num(@"x").doubleValue)) y:fmin(1, fmax(0, num(@"y").doubleValue)) turn:t reach:0 twice:num(@"two").boolValue]; }
    else if ([a isEqual:@"step"] && i >= 4 && i <= 7) [self zoneStep:i];
    else if ([a isEqual:@"zone"] && v && num(@"x") && num(@"y")) { const int t = num(@"turn").intValue; if (t == 0 || t == 90 || t == 180 || t == 270) [self zonePull:i dx:fmin(1, fmax(-1, num(@"x").doubleValue)) dy:fmin(1, fmax(-1, num(@"y").doubleValue)) turn:t]; } else return;
    [self remoteTick];
}

// ---- the card with the QR code, on top of the picture
- (void)buildRemote {
    __weak App *me = self; remoteCard = [Board new]; remoteCard.fill = rgb(0x24201D, .97); remoteCard.round = 30; remoteCard.hidden = YES; [root addSubview:remoteCard]; remoteTitle = [self labelIn:remoteCard]; remoteNote = [self labelIn:remoteCard]; remoteLink = [self labelIn:remoteCard]; remoteTitle.alignment = remoteNote.alignment = remoteLink.alignment = NSTextAlignmentCenter; remoteNote.maximumNumberOfLines = 2; remoteLink.selectable = YES;
    remotePaper = [Board new]; remotePaper.fill = white(1); remotePaper.round = 20; [remoteCard addSubview:remotePaper]; remoteCode = [NSImageView new]; remoteCode.imageScaling = NSImageScaleAxesIndependently; [remotePaper addSubview:remoteCode];
    remotePick = [[Segments alloc] initWithTitles:@[@"Off", @"At home", @"Everywhere"]]; remotePick.picked = ^(NSInteger i) { [me remoteWay:(int)i]; }; remotePick.toolTip = @"At home = works in your Wi-Fi.\nEverywhere = works on the road too, needs Tailscale switched on, on this Mac and on the device."; [remoteCard addSubview:remotePick];
    remoteFresh = [Tap look:T_PILL icon:@"refresh" title:@"New code" act:^{ App *s = me; if (!s) return; s->remote.stop(); [s freshKey]; [s remoteStart]; [s remoteLooked]; }]; remoteFresh.toolTip = @"All devices must scan again. For when somebody else has seen the code"; [remoteCard addSubview:remoteFresh]; remoteX = [Tap look:T_ROUND icon:@"check" title:@"Done" act:^{ [me showRemote:NO]; }]; [remoteCard addSubview:remoteX];
}
- (void)showRemote:(bool)on { if (!remoteCard) [self buildRemote]; if (on && camCard && !camCard.hidden) [self showCam:NO]; if (on && airCard && !airCard.hidden) [self showAir:NO]; if (on && ![set[@"remote"] intValue]) [self remoteWay:1]; remoteCard.hidden = !on; if (on) { [self placeRemote]; [self drawRemote]; } else remoteCode.image = nil; }
- (void)placeRemote {
    if (!remoteCard || remoteCard.hidden) return; const CGFloat w = 324, h = 470; [self card:remoteCard wide:w high:h]; remoteTitle.frame = NSMakeRect(20, 24, w - 40, 26); remotePaper.frame = NSMakeRect(w / 2 - 112, 66, 224, 224); remoteCode.frame = NSMakeRect(16, 16, 192, 192);
    remoteNote.frame = NSMakeRect(24, 304, w - 48, 40); remoteLink.frame = NSMakeRect(24, 344, w - 48, 20); [remotePick setFrameOrigin:NSMakePoint(round((w - remotePick.wish) / 2), 374)]; const CGFloat f = remoteFresh.wish; remoteFresh.frame = NSMakeRect(round((w - f - 48) / 2), 424, f, 34); remoteX.frame = NSMakeRect(NSMaxX(remoteFresh.frame) + 12, 423, 36, 36);
}
- (void)drawRemote {
    if (!remoteCard || remoteCard.hidden) return; const int way = [set[@"remote"] intValue], n = (int)remote.known().size(); remotePick.index = way; const std::string l = remote.on ? remote.link(way == 2) : ""; remotePaper.hidden = l.empty(); remoteFresh.enabled = remote.on;
    [self set:remoteTitle text:@"iPad and iPhone" font:manrope(700, 20) color:white(1) kern:0]; NSString *t = !way ? @"Off. No device can reach RawCam." : remoteNo ? remoteNo : l.empty() ? way == 2 ? @"Tailscale is not on, on this Mac" : @"This Mac is not in a network" : n ? n == 1 ? @"1 device is connected" : [NSString stringWithFormat:@"%d devices are connected", n] : @"Open the camera on your iPad or iPhone and point it at this code";
    [self set:remoteNote text:t font:manrope(600, 14) color:white(.66) kern:0]; const size_t cut = l.find("/#"); [self set:remoteLink text:l.empty() ? @"" : @(l.substr(7, cut - 7).c_str()) font:manrope(600, 12.5) color:white(.4) kern:0]; if (l.empty()) { remoteCode.image = nil; return; }
    CIFilter *f = [CIFilter filterWithName:@"CIQRCodeGenerator"]; [f setValue:[NSData dataWithBytes:l.data() length:l.size()] forKey:@"inputMessage"]; [f setValue:@"M" forKey:@"inputCorrectionLevel"]; CIImage *im = [f.outputImage imageByApplyingTransform:CGAffineTransformMakeScale(12, 12)]; NSCIImageRep *r = [NSCIImageRep imageRepWithCIImage:im]; NSImage *o = [[NSImage alloc] initWithSize:r.size]; [o addRepresentation:r]; remoteCode.image = o;
}
