// The camera over Wi-Fi, the part inside the app: the card with the switch, the camera's own screen where the live picture is otherwise, and the camera's color temperature on the Warmth wheel.
// Read in the middle of @implementation App. Setting "air": 1 = on (normal). The connection itself is in air.h.
- (void)airStart {
    if (![set[@"air"] isKindOfClass:NSNumber.class]) set[@"air"] = @1; __weak App *me = self; static std::atomic<bool> waits{false}; air.news = [me] { if (!waits.exchange(true)) dispatch_async(dispatch_get_main_queue(), ^{ waits = false; [me airNews]; }); };
    air.start(homeDir, [set[@"air"] boolValue]);
}
- (bool)overAir { return air.live; }
- (void)airNews {
    const bool on = air.live; if (on && !airScreen) { airScreen = [AirScreen new]; airScreen.finger = ^(int x, int y, bool down) { air.finger(x, y, down); }; airScreen.menuPressed = ^{ air.pressMenu(); }; [root addSubview:airScreen positioned:NSWindowAbove relativeTo:shade]; airScreen.hidden = YES; }
    if (airScreen && airScreen.hidden == on) { airScreen.hidden = !on; [self arrange]; if (page == 0) { [self loadParam]; [self drawNumber]; } } if (on && !airScreen.hidden) [airScreen show]; air.look = on && win && visible && shared.way != ONLY; if (airBtn.on != on) { airBtn.on = on; [dock look]; } [self drawAir]; [self airFollow]; if (page == 0 && !wheel.busy && !strip.busy) [self drawNumber];
}
- (void)airPlace {      // called at the end of every new layout: the buttons for the live picture go away while there is none
    const bool on = airScreen && !airScreen.hidden, only = shared.way == ONLY; if (airScreen) { airScreen.frame = screen.frame; if (only && on) airScreen.alphaValue = 0; else airScreen.alphaValue = 1; } for (NSView *v in @[eyeBtn, gridBtn, followBtn, shape]) v.hidden = on || only; air.look = on && win && visible && !only;
}
- (void)airFollow { if (page || [self camOf:param] >= 0) return; if (!wheel.busy && !strip.busy && now() - touched > 1.5 && fabs(wheel.pos - [self posNow]) > .01) { wheel.pos = [self posNow]; [self syncStrip]; [self drawNumber]; } }
- (double)warmNow { if (air.live) { const int w = air.kelvinWant, k = w > 0 ? w : air.kelvin.load(); if (k > 0) return fmin(9000, fmax(2500, k)); } return [set[@"kelvin"] doubleValue]; }
- (NSString *)airWord {      // the grey sentence under the number, nil = the normal one
    if (!air.live) return nil; const std::string s = air.saying(); if (s.size()) return @(s.c_str()); const int cam = [self camOf:param]; if (cam == FOCUS) return @"Focus needs the\nUSB cable"; const std::string l = air.locked(cam < 0 ? Air::W_KELVIN : cam == ISO ? Air::W_ISO : cam == SHUTTER ? Air::W_SHUTTER : Air::W_FSTOP); return l.size() ? @(l.c_str()) : nil;
}
- (bool)airLocked { if (!air.live) return false; const int cam = [self camOf:param]; return cam == FOCUS || air.locked(cam < 0 ? Air::W_KELVIN : cam == ISO ? Air::W_ISO : cam == SHUTTER ? Air::W_SHUTTER : Air::W_FSTOP).size(); }

// ---- the card
- (void)buildAir {
    __weak App *me = self; airCard = [Board new]; airCard.fill = rgb(0x24201D, .97); airCard.round = 30; airCard.hidden = YES; [root addSubview:airCard]; airTitle = [self labelIn:airCard]; airNote = [self labelIn:airCard]; airTitle.alignment = airNote.alignment = NSTextAlignmentCenter; airNote.maximumNumberOfLines = 6; airNote.lineBreakMode = NSLineBreakByWordWrapping;
    airPick = [[Segments alloc] initWithTitles:@[@"Off", @"On"]]; airPick.picked = ^(NSInteger i) { App *s = me; if (!s) return; s->set[@"air"] = @(i); [s saveSoon]; air.change(i > 0); [s drawAir]; }; airPick.toolTip = @"On = when the USB cable is not in, RawCam goes to the camera over Wi-Fi.\nThe cable always goes first."; [airCard addSubview:airPick];
    airForget = [Tap look:T_PILL icon:@"trash" title:@"Forget camera" act:^{ air.forget(); [me drawAir]; }]; airForget.toolTip = @"RawCam throws the code away. The next time on the cable it gets it again, if the Wi-Fi remote is on in the camera."; [airCard addSubview:airForget]; airX = [Tap look:T_ROUND icon:@"check" title:@"Done" act:^{ [me showAir:NO]; }]; [airCard addSubview:airX];
}
- (void)showAir:(bool)on { if (!airCard) [self buildAir]; if (on && remoteCard && !remoteCard.hidden) [self showRemote:NO]; if (on && camCard && !camCard.hidden) [self showCam:NO]; airCard.hidden = !on; [self drawAir]; }
- (void)drawAir {
    if (!airCard || airCard.hidden) return; const int h = air.how; const bool has = air.known(); const CGFloat w = 324, in = 22, cw = w - 2 * in; CGFloat y = 24; const std::string at = air.where(); auto center = [&](NSView *v, CGFloat ww, CGFloat hh, CGFloat gap) { v.frame = NSMakeRect(round((w - ww) / 2), y, ww, hh); y += hh + gap; };
    [self set:airTitle text:@"Camera over Wi-Fi" font:manrope(700, 20) color:white(1) kern:0]; center(airTitle, cw, 26, 12); airPick.index = [set[@"air"] intValue] ? 1 : 0; [airPick fill:cw]; center(airPick, cw, 36, 12);
    NSString *n = ![set[@"air"] boolValue] ? @"Off. RawCam only uses the USB cable." : !has ? @"RawCam does not know your camera yet.\n1. On the camera: SYSTEM, Wi-Fi remote, On.\n2. Plug in the USB cable for a moment. RawCam gets the code by itself." : h == Air::IN ? [NSString stringWithFormat:@"Connected, %s.\nThe live picture stays on HDMI.", at.c_str()] : h == Air::CABLE ? @"The USB cable is in, so RawCam uses that. Without the cable it goes on over Wi-Fi." : h == Air::NEWCODE ? @"The camera has a new code. Plug in the USB cable for a moment, then RawCam knows it." : h == Air::NOTFOUND ? @"Camera not found. Is Wi-Fi remote on in the camera, and are both in the same Wi-Fi? RawCam keeps looking." : @"Looking for your camera";
    const bool warn = h == Air::NEWCODE || h == Air::NOTFOUND; [self set:airNote text:n font:manrope(600, 13) color:warn && [set[@"air"] boolValue] && has ? rgb(0xE0964F) : white(.66) kern:0]; center(airNote, cw, [self wrap:airNote wide:cw], 16);
    airForget.hidden = !has; const CGFloat f = has ? airForget.wish : 0, all = has ? f + 48 : 36; airForget.frame = NSMakeRect(round((w - all) / 2), y + 1, f, 34); airX.frame = NSMakeRect(round((w - all) / 2) + all - 36, y, 36, 36); y += 36 + 18; [self card:airCard wide:w high:y];
}
