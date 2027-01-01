// The part inside the app: makes the pictures for FaceTime and other apps, and the card where it is switched on. Read in the middle of @implementation App.
// The camera feed and the sound player are in camout.h. Settings: camOut 0 = off, 1 = 16:9, 2 = 9:16; 16:9 is always the wide picture of the sensor and 9:16 the upright one, whatever the window shows;
// cutWide = 16:9 cut out of the upright picture (the camera stands on its side), cutTall = 9:16 cut out of the wide one; camUp / camSide = which part (0 to 100); sound = the output for the camera's microphone ("" = off).
- (void)camStart {      // once, at the start of the app
    if (![set[@"meter"] isKindOfClass:NSNumber.class]) set[@"meter"] = @1; [self buildMeter];
    __weak App *me = self; auto n = [&](NSString *k, int d, int hi) { id v = self->set[k]; self->set[k] = [v isKindOfClass:NSNumber.class] ? @(MIN(hi, MAX(0, [v intValue]))) : @(d); }; n(@"camOut", 0, 2); n(@"cutWide", 0, 1); n(@"cutTall", 0, 1); { const int t = [set[@"turn"] intValue]; n(@"turnTall", t % 180 ? t : 90, 270); if ([set[@"turnTall"] intValue] % 180 == 0) set[@"turnTall"] = @90; tallTurn = [set[@"turnTall"] intValue]; } n(@"camUp", 22, 100); n(@"camSide", 50, 100); if (![set[@"sound"] isKindOfClass:NSString.class]) set[@"sound"] = @"";
    NSError *e; id<MTLLibrary> l = [dev newLibraryWithSource:CAM_CODE options:nil error:&e]; camPipe = [dev newComputePipelineStateWithFunction:[l newFunctionWithName:@"camlay"] error:&e]; if (!camPipe) { say("camera code: %s", e.localizedDescription.UTF8String); return; }
    CVMetalTextureCacheCreate(nullptr, nullptr, dev, nullptr, &camCache);
    NSNotificationCenter *c = NSWorkspace.sharedWorkspace.notificationCenter; auto isObs = [](NSNotification *x) { return [[x.userInfo[NSWorkspaceApplicationKey] bundleIdentifier] isEqual:@"com.obsproject.obs-studio"]; };
    [c addObserverForName:NSWorkspaceWillLaunchApplicationNotification object:nil queue:nil usingBlock:^(NSNotification *x) { App *s = me; if (s && isObs(x)) { s->camOut.obs = true; s->camOut.changeNow(); dispatch_async(dispatch_get_main_queue(), ^{ [me drawCam]; }); } }];
    [c addObserverForName:NSWorkspaceDidTerminateApplicationNotification object:nil queue:nil usingBlock:^(NSNotification *x) { if (isObs(x)) dispatch_async(dispatch_get_main_queue(), ^{ [me camTick]; }); }];
    [self camChanged]; [self soundTo:set[@"sound"]];
}
- (bool)obsOpen { static bool never = getenv("RAWCAM_TEST") && getenv("RAWCAM_OBS"); return never ? atoi(getenv("RAWCAM_OBS")) : [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.obsproject.obs-studio"].count > 0; }
- (void)camTick {      // once a second
    static bool was = false; const bool o = [self obsOpen]; if (o != camOut.obs) camOut.obs = o; camOut.change(); const int s = camOut.state; static int before_ = -1; if (s != before_ || o != was) { before_ = s; was = o; [self drawCam]; }
    if (camCard && !camCard.hidden) [self drawCam]; camBtn.on = s == CamOut::LIVE; [dock look];
}
- (void)camChanged { const int w = [set[@"camOut"] intValue]; camShape = w; cutWide = [set[@"cutWide"] intValue]; cutTall = [set[@"cutTall"] intValue]; camUp = [set[@"camUp"] doubleValue] / 100; camSide = [set[@"camSide"] doubleValue] / 100; camOut.obs = [self obsOpen]; camOut.want = w > 0; camOut.change(); [self drawCam]; }
- (void)camSet:(NSString *)k to:(int)v { set[k] = @(v); [self saveSoon]; [self camChanged]; }

// ---- the pictures, on the picture thread. Only made while the camera is on or its card is open
- (CVPixelBufferRef)camFrame:(id<MTLCommandBuffer>)cb turn:(int)turn CF_RETURNS_RETAINED {
    const int shape_ = camShape; if (!shape_ || !camPipe || (camOut.state != CamOut::LIVE && !camSeen)) return nullptr; const int w = shape_ == 2 ? 1080 : 1920, h = shape_ == 2 ? 1920 : 1080;
    if (!camPool || camPoolW != w) { CVPixelBufferPoolRelease(camPool); camPool = nullptr; camPoolW = w; CVPixelBufferPoolCreate(nullptr, nullptr, (__bridge CFDictionaryRef)@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA), (id)kCVPixelBufferWidthKey: @(w), (id)kCVPixelBufferHeightKey: @(h), (id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferMetalCompatibilityKey: @YES}, &camPool); }
    CVPixelBufferRef p = nullptr; if (!camPool || CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(nullptr, camPool, (__bridge CFDictionaryRef)@{(id)kCVPixelBufferPoolAllocationThresholdKey: @24}, &p)) return nullptr;
    CVMetalTextureRef t = nullptr; if (CVMetalTextureCacheCreateTextureFromImage(nullptr, camCache, p, nullptr, MTLPixelFormatBGRA8Unorm, w, h, 0, &t) || !t) { CVPixelBufferRelease(p); return nullptr; }
    const bool tall = shape_ == 2 ? !cutTall.load() : cutWide.load(); Lay l{(uint32_t)w, (uint32_t)h, tall ? (turn % 180 ? turn : tallTurn.load()) : turn % 180 ? 0 : turn, (float)(tall ? camUp : camSide)}; id<MTLComputeCommandEncoder> e;
    e = [cb computeCommandEncoder]; [e setTexture:final_ atIndex:0]; [e setTexture:CVMetalTextureGetTexture(t) atIndex:1]; [e setBytes:&l length:sizeof l atIndex:0]; [self encode:e pipe:camPipe w:w h:h]; [e endEncoding];
    [cb addCompletedHandler:^(id<MTLCommandBuffer>) { CFRelease(t); }]; return p;
}
- (void)camDone:(CVPixelBufferRef)p {      // the picture is finished. Takes over the reference
    if (NSString *f = camShot) { camShot = nil; CIImage *i = [CIImage imageWithCVPixelBuffer:p]; [[CIContext context] writePNGRepresentationOfImage:i toURL:[NSURL fileURLWithPath:f] format:kCIFormatRGBA8 colorSpace:CGColorSpaceCreateWithName(kCGColorSpaceSRGB) options:@{} error:nil]; }
    static double shownAt = 0; const double t = CACurrentMediaTime();
    if (camSeen && t - shownAt > .06) { shownAt = t; CVPixelBufferRetain(p); dispatch_async(dispatch_get_main_queue(), ^{ [CATransaction begin]; [CATransaction setDisableActions:YES]; self->camLayer.contents = (__bridge id)CVPixelBufferGetIOSurface(p); [CATransaction commit]; CVPixelBufferRelease(self->camOnCard); self->camOnCard = p; }); }
    camOut.put(p, t);
}

// ---- the sound of the camera's microphone
- (void)wantSound { soundWant = ears.on || [set[@"meter"] intValue]; }      // the camera only sends it at 60 when somebody wants it
- (void)buildMeter {
    meter = [Leds new]; meter.hidden = YES; __weak App *me = self; meter.level = ^(float *v) { for (int c = 0; c < 2; c++) v[c] = ears.tops[c].exchange(0); }; meter.tapped = ^{ App *s = me; [s meterTo:[s->set[@"meter"] intValue] == 1 ? 2 : 1]; }; meter.toolTip = @"The level of the camera's microphone, only in this window. White is fine, amber is loud, red is too loud.\nClick: lying or standing. To hide it: the eye button."; [root addSubview:meter positioned:NSWindowBelow relativeTo:shape]; [self meterTo:[set[@"meter"] intValue]];
}
- (void)meterTo:(int)way { const bool same = [set[@"meter"] intValue] == way; set[@"meter"] = @(way); meter.standing = way == 2; [self wantSound]; [self placeMeter]; if (!same) [self saveSoon]; }
- (void)meterSwitch:(id)x { [self meterTo:[set[@"meter"] intValue] ? 0 : 1]; }
- (void)placeMeter { const NSSize z = [meter size]; meter.hidden = ![set[@"meter"] intValue] || now() - ears.heard > 1.5; meter.frame = NSMakeRect(16, shape.frame.origin.y - 10 - z.height, z.width, z.height); }      // no sound comes: no meter
- (void)soundTo:(NSString *)uid {
    set[@"sound"] = uid ?: @""; ears.stop(); soundName = nil; if (getenv("RAWCAM_TEST") && [uid hasPrefix:@"/"]) ears.startFile(uid.UTF8String); else if (uid.length) for (auto &w : Ears::ways()) if ([@(w.uid.c_str()) isEqual:uid]) { soundName = @(w.name.c_str()); ears.start(w.id); } [self wantSound]; [self drawCam];
}
- (void)soundMenu {
    NSMenu *m = [NSMenu new]; NSString *now_ = set[@"sound"]; auto add = [&](NSString *t, NSString *uid) { NSMenuItem *i = [m addItemWithTitle:t action:@selector(soundPicked:) keyEquivalent:@""]; i.target = self; i.representedObject = uid; i.state = [now_ isEqual:uid] ? NSControlStateValueOn : NSControlStateValueOff; };
    add(@"Off", @""); [m addItem:NSMenuItem.separatorItem]; for (auto &w : Ears::ways()) add(@(w.name.c_str()), @(w.uid.c_str())); [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSMaxY(camSound.bounds) + 4) inView:camSound];
}
- (void)soundPicked:(NSMenuItem *)i { [self soundTo:i.representedObject]; [self saveSoon]; }

// ---- the card on top of the picture
- (void)buildCam {
    __weak App *me = self; camCard = [Board new]; camCard.fill = rgb(0x24201D, .97); camCard.round = 30; camCard.hidden = YES; [root addSubview:camCard]; camTitle = [self labelIn:camCard]; camNote = [self labelIn:camCard]; soundTitle = [self labelIn:camCard]; soundNote = [self labelIn:camCard]; camTitle.alignment = camNote.alignment = NSTextAlignmentCenter; camNote.maximumNumberOfLines = 3; camNote.lineBreakMode = NSLineBreakByWordWrapping; soundNote.maximumNumberOfLines = 2; soundNote.lineBreakMode = NSLineBreakByWordWrapping;
    camScreen = [Board new]; camScreen.fill = rgb(0x141210); camScreen.round = 14; camScreen.wantsLayer = YES; [camCard addSubview:camScreen]; camLayer = [CALayer layer]; camLayer.cornerRadius = 14; camLayer.masksToBounds = YES; camLayer.contentsGravity = kCAGravityResizeAspectFill; [camScreen.layer addSublayer:camLayer];
    camPick = [[Segments alloc] initWithTitles:@[@"Off", @"16:9", @"9:16"]]; camPick.picked = ^(NSInteger i) { [me camSet:@"camOut" to:(int)i]; }; camPick.toolTip = @"16:9 = the wide picture, right for FaceTime, Zoom and browsers.\n9:16 = the upright picture, for apps that take an upright camera.\nIt does not matter how the picture is turned in this window."; [camCard addSubview:camPick];
    camFit = [[Segments alloc] initWithTitles:@[@"Whole picture", @"Cut out"]]; camFit.picked = ^(NSInteger i) { App *s = me; if (s) [s camSet:[s->set[@"camOut"] intValue] == 2 ? @"cutTall" : @"cutWide" to:(int)i]; }; [camCard addSubview:camFit];
    camSlide = [Slide new]; camSlide.lo = 0; camSlide.hi = 100; camSlide.step = 1; camSlide.small = true; camSlide.show = ^NSString *(double v) { return [NSString stringWithFormat:@"%.0f", v]; }; camSlide.moved = ^(double v) { App *s = me; if (s) [s camSet:[s->set[@"camOut"] intValue] == 1 ? @"camUp" : @"camSide" to:(int)lround(v)]; }; [camCard addSubview:camSlide];
    camSound = [Tap look:T_PILL icon:nil title:@"Off" act:^{ [me soundMenu]; }]; camSound.toolTip = @"Where the sound of the camera's microphone goes. For FaceTime it needs a virtual microphone, like BlackHole or Loopback: pick it here and as the microphone in FaceTime."; [camCard addSubview:camSound]; camX = [Tap look:T_ROUND icon:@"check" title:@"Done" act:^{ [me showCam:NO]; }]; [camCard addSubview:camX];
}
- (CGFloat)wrap:(NSTextField *)t wide:(CGFloat)w { NSMutableAttributedString *a = [t.attributedStringValue mutableCopy]; NSMutableParagraphStyle *p = [NSMutableParagraphStyle new]; p.lineBreakMode = NSLineBreakByWordWrapping; [a addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0, a.length)]; t.attributedStringValue = a; return ceil([t.cell cellSizeForBounds:NSMakeRect(0, 0, w, 300)].height); }      // a note over more lines; tells how tall it is
- (void)showCam:(bool)on { if (!camCard) [self buildCam]; if (on && remoteCard && !remoteCard.hidden) [self showRemote:NO]; if (on && airCard && !airCard.hidden) [self showAir:NO]; camCard.hidden = !on; camSeen = on; if (on) [self drawCam]; else { camLayer.contents = nil; CVPixelBufferRelease(camOnCard); camOnCard = nullptr; } }
- (void)drawCam {
    if (!camCard || camCard.hidden) return; const int way = [set[@"camOut"] intValue], st = camOut.state; const bool t = way == 1, cut = way && [set[t ? @"cutWide" : @"cutTall"] intValue]; const CGFloat w = 324, in = 22, cw = w - 2 * in; CGFloat y = 22;
    auto center = [&](NSView *v, CGFloat ww, CGFloat hh, CGFloat air) { v.frame = NSMakeRect(round((w - ww) / 2), y, ww, hh); y += hh + air; }; [self set:camTitle text:@"Camera for other apps" font:manrope(700, 20) color:white(1) kern:0]; center(camTitle, cw, 26, 12);
    camScreen.hidden = !way; if (way) center(camScreen, way == 2 ? 101 : cw, way == 2 ? 180 : round(cw * 9 / 16), 14); [CATransaction begin]; [CATransaction setDisableActions:YES]; camLayer.frame = camScreen.bounds; [CATransaction commit];
    camPick.index = way; [camPick fill:cw]; center(camPick, cw, 36, 10); camFit.hidden = !way; if (way) { camFit.index = cut; camFit.toolTip = t ? @"Whole picture = everything the camera sees.\nCut out = for a camera that stands on its side: 16:9 is cut out of the upright picture." : @"Whole picture = everything, for a camera that stands on its side.\nCut out = for a camera that stands normally: 9:16 is cut out of the wide picture."; [camFit fill:cw]; center(camFit, cw, 36, 4); } camSlide.hidden = !cut; if (!camSlide.hidden) { camSlide.name = t ? @"Up and down" : @"Left and right"; camSlide.def = t ? 22 : 50; if (!camSlide.busy) camSlide.value = [set[t ? @"camUp" : @"camSide"] doubleValue]; camSlide.needsDisplay = YES; center(camSlide, cw, 46, 2); }
    NSString *n = !way ? @"RawCam as a camera in FaceTime, Zoom and other apps. Pick a shape to switch it on." : st == CamOut::TAKEN ? @"OBS is open and uses this camera itself. RawCam takes over when you close OBS." : st == CamOut::MISSING ? @"Open OBS one time and press Start Virtual Camera. OBS brings the camera part with it." : st == CamOut::BROKEN ? @"The camera part of OBS does not answer. Restart the Mac once." : liveBad ? @"Your ZV-E10 sends no picture right now." : @"In FaceTime open the menu Video and pick OBS Virtual Camera.";
    y += 4; const bool warn = way && (st != CamOut::LIVE || liveBad); [self set:camNote text:n font:manrope(600, 13) color:warn ? rgb(0xE0964F) : white(.66) kern:0]; center(camNote, cw, [self wrap:camNote wide:cw], 16);
    const bool here = ears.on; const uint64_t b = ears.bytes; static uint64_t last = 0; static double lastAt = 0; static bool comes = false; if (now() - lastAt > .9) { comes = b != last; last = b; lastAt = now(); }
    camSound.title = soundName ?: [set[@"sound"] length] ? @"Output is gone" : @"Off"; camSound.on = here; const CGFloat sw = fmin(190, camSound.wish); [self set:soundTitle text:@"Sound" font:manrope(700, 15) color:white(1) kern:0]; soundTitle.frame = NSMakeRect(in, y + 7, 90, 20); camSound.frame = NSMakeRect(w - in - sw, y, sw, 34); y += 42;
    NSString *sn = !here ? nil : comes ? nil : !soundCan ? @"Sound at 60 fps needs the newest camera plugin. With RAW on Compressed it works now." : @"No sound from the camera yet."; soundNote.hidden = !sn; if (sn) { [self set:soundNote text:sn font:manrope(600, 12.5) color:rgb(0xE0964F) kern:0]; const CGFloat h = [self wrap:soundNote wide:cw]; soundNote.frame = NSMakeRect(in, y - 2, cw, h); y += h + 2; }
    y += 6; center(camX, 36, 36, 18); [self card:camCard wide:w high:y];
}
