    // ================================================================ 60 pictures per second (part of struct Camera)
    // Way 1, without a recording: with the HDMI cable in, the waiting camera makes 60 on EVERY movie setting, also on 30p. The plugin's
    // command STREAM brings the whole picture then: 1,680 pictures in 28 s, 0 missing, 0 twice. Without the HDMI cable the waiting camera makes 30.
    // So RawCam counts how many pictures the camera makes. At 60 even the normal mode must come through STREAM (every second picture),
    // the old way (0x9F07) cannot keep up and falls to 1 picture per second.
    // Without the HDMI cable our plugin can send the camera the same order that it sends itself when the cable goes in ("live picture speed, set by HDMI",
    // command SPEED, 0x9F0F). The order has two values, 1 and 0. free60 = we hold it now; the plugin gives it back by itself when the connection ends.
    bool free60 = false; int freeValue = 1;
    int order(uint32_t v) { std::vector<uint8_t> r; return cmd(0x9F0F, {1, v}, nullptr, 0, &r) == 0x2001 && r.size() >= 4 ? (int)u32(r.data()) : -99; }      // 0 = done
    bool giveBack() { if (!free60) return true; const int r = order(2); if (err.size()) return false; free60 = false; if (r) say("the camera did not take its own speed back (%d)", r); usleep(500000); return true; }
    bool speedUp(double &perSec) {                       // RAW is on and makes 30. Afterwards perSec is the new speed. false = the connection is broken
        uint32_t fl = 0; if (!ask(0x9F01, {}, &fl)) return false; if (!(fl & (1u << 18))) return true;      // a plugin without this command
        const int first = freeValue; for (int way = 0; way < 2; way++) for (int v : {first, 1 - first}) {
            const int r = order((uint32_t)v); if (err.size()) return false; if (r) { say("60 without the HDMI cable: the plugin says %d", r); hint(NOCABLE); return giveBack(); }
            free60 = true; usleep(500000); if (way) { if (!ask(0x9F09, {0, 0})) return false; recording = false; usleep(60000); } if (!count(perSec, way > 0)) return false;
            if (perSec > 45) { freeValue = v; say("60 without the HDMI cable: order %d%s", v, way ? " and a new start" : ""); return true; }
        }
        say("60 without the HDMI cable did not start, still %.0f per second", perSec); hint(NOCABLE); return giveBack();
    }
    bool count(double &perSec, bool start) {             // how many pictures does the camera make?
        Loop l; if (start) { if (!ask(0x9F09, {1, kind == FULLRAW ? 1u : 0u})) return false; recording = true; double t = now();
            do { l = look(); usleep(1000); } while (l.ok && !l.cleared && now() - t < .4);
            do { l = look(); usleep(1000); } while (l.ok && !l.written && now() - t < 1.5); } else l = look();
        if (!l.ok) return fail("camera does not answer");
        const uint32_t a = l.written + l.drops; const double t0 = now(); usleep(400000); l = look(); if (!l.ok) return fail("camera does not answer"); perSec = (l.written + l.drops - a) / (now() - t0); ringSlots = l.slots; return true;
    }
    bool via60 = false; double beatAt = 0, lined = 0; uint32_t beatSeq = 0; int odd = 0;
    int wish() const { return wantKind != FAST ? wantKind.load() : via60 ? FASTW : recordOk ? FAST : PACKED; }
    // RAW is ready, nothing is sent yet. Counts first, then takes the way that fits. false = the connection is broken
    bool begin() {
        if (free60 && !(freeOk && wantKind == FAST) && !giveBack()) return false; bool tried = false;
        for (;;) {
            double perSec = 0; if (!count(perSec, true)) return false; beatAt = 0; odd = 0; say("the waiting camera makes %.0f pictures per second%s", perSec, perSec > 45 && !free60 ? ": the HDMI cable is in" : "");
            if (perSec < 45 && wantKind == FAST && freeOk && !recordOk && hasStream && kind == PACKED && !tried) { tried = true; if (!speedUp(perSec)) return false; } const bool sixty = perSec > 45;
            if (sixty && hasStream && kind == PACKED) { via60 = true; unhint(); start60(); return true; }
            via60 = false; if (!ask(0x9F09, {0, 0})) return false; recording = false; usleep(60000);
            if (sixty && hasStream) { toPacked("take the HDMI cable out for this"); if (!preset(PACKED)) return false; if (kind == PACKED) continue; }      // full or wide RAW at 60 is too much for the cable
            if (kind == FASTW) kind = kindNow = PACKED; mail.period = 1001.0 / 30000; mail.forget(); if (wantKind == FAST && !recordOk) { if (!hasStream) toPacked("60 needs our new camera plugin"); else if (!tried || !hinted()) hint(freeOk ? CABLE : SWITCHON); } return align();
        }
    }
    void start60() { kind = kindNow = wish() == FASTW ? FASTW : PACKED; kindAt = now(); went = false; lostSeq = 0; oldBy = 0; queued = 0; beatAt = 0; dropsSeen = camDrops; mail.period = (kind == FASTW ? 1001.0 : 2002.0) / 60000; mail.forget(); }
    bool other60() { if (wantKind != FAST && wantKind != PACKED) toPacked("take the HDMI cable out for this"); start60(); return true; }      // 30 or 60: the camera does the same, only the counting changes
    bool again() { if (cardRuns()) return err.empty(); if (err.size()) return false; if (!ask(0x9F09, {0, 0})) return false; recording = false; usleep(60000); if (kind == FASTW) kind = kindNow = PACKED; via60 = false; return begin(); }
    // Was the HDMI cable pulled out or put in? Then the camera changes between 60 and 30. Counted by the numbers on the pictures, so a slow Mac does not matter
    bool beat(uint32_t &seq) {
        if (kind == FAST) return true; const double t = now(); if (!beatAt || seq < beatSeq) { beatAt = t; beatSeq = seq; return true; } if (t - beatAt < 2) return true;
        const double r = (seq - beatSeq) / (t - beatAt); beatAt = t; beatSeq = seq; const bool wrong = via60 ? r < 45 : r > 45 && hasStream; odd = wrong ? odd + 1 : 0; if (odd < 2) return true;
        odd = 0; say("the camera makes %.0f pictures per second now, looking again", r); seq = 0; return again();
    }
    // Way 2, with a recording, only after recordFor60=1: the camera makes 60 while it records to its card. RawCam presses the record button, and our own plugin sends the middle of every
    // picture (1792 x 1008, zoom 1.13) with the command STREAM, 0x9F0E.
    // Order in: stop sending - movie setting 60p 25M (0xD242 = 24) - RAW mode - button down - wait until it records - stream.
    // Order out: button up - wait until it does not record - RAW mode off - old movie setting - normal way again.
    // While it records nothing may change the RAW size (0x9F09 with 2): the camera crashed after that.
    // If this program dies in between, the camera records on. So a small file says "the button was pressed by RawCam", and the next connection lets it go.
    // The sound: a plugin with INFO bit 19 puts it behind every picture when it is asked to (bit 1). Always TAIL bytes: "ZVSN", bytes of sound, number, 0, sound
    enum { TAIL = 3392 }; bool hasSound = false; uint32_t tailNo = 0, tailsLost = 0; uint32_t goOn() const { return (went ? 1u : 0u) | (hasSound && (soundWant || hasLink) ? 2u : 0u); }      // the wheel's wish comes in the head of the sound
    bool hasStream = false, onAir = false, went = false; int64_t movieNow = -1; double stopAsk = 0; uint64_t lookBefore = 0; uint32_t twice = 0;
    std::string noteFile() const { return homeDir + "/recording_for_60"; }
    void remember(int64_t movie) { if (FILE *f = fopen(noteFile().c_str(), "w")) { fprintf(f, "%lld\n", movie); fclose(f); } onAir = true; }
    void forgetIt() { unlink(noteFile().c_str()); onAir = false; }
    int64_t remembered() const { long long v = 0; FILE *f = fopen(noteFile().c_str(), "r"); if (!f) return 0; if (fscanf(f, "%lld", &v) != 1) v = 0; fclose(f); return v > 0 && v != 24 ? v : 2; }      // 2 = 30p 50M, the normal one
    bool put16(uint16_t op, uint16_t what, uint16_t v) { return cmd(op, {what}, &v, 2) == 0x2001; }
    bool untilCard(int want, double sec) { for (const double t = now();; usleep(100000)) { if (!readSettings()) return false; if (cardState == want) return true; if (now() - t > sec) return false; } }
    bool movie(int64_t v) {
        for (int i = 0; i < 2; i++) { if (!put16(0x9205, 0xD242, (uint16_t)v) && err.size()) return false; for (const double t = now(); now() - t < 3; usleep(100000)) { if (!readSettings()) return false; if (movieNow == v) return true; } }
        return false;
    }
    // After the battery was out the camera is on 4K. The plugin's own way to HD (0x9F09 with 2) then leaves it half switched: it says HD, offers only
    // the 4K settings and sends no picture (seen on my camera). Sony's own command does it right. Only outside the RAW mode, never while it records.
    std::vector<int64_t> movieCan;
    bool hdFirst() {
        if (!remote) return true;
        if (!readSettings()) return false;
        auto hd = [&] { return movieCan.empty() || std::find(movieCan.begin(), movieCan.end(), (int64_t)2) != movieCan.end(); };
        if (cardState == 1 || hd()) return true;
        const double t = now(); double asked = -9;       // right after a battery pull the camera can need more than 4 seconds (seen on my camera), so it is asked again and gets 14
        while (now() - t < 14 && !quitting) {
            if (now() - asked > 4.5) { asked = now(); if (!put16(0x9205, 0xD241, 9) && err.size()) return false; }
            usleep(100000); if (!readSettings()) return false; if (hd()) { say("the camera was on 4K, now it is on HD (%.1f seconds)", now() - t); return movie(2) || err.empty(); }
        }
        say("the camera is on 4K and does not switch to HD"); return true;
    }
    bool letGo() {                                       // true = the camera does not record any more
        for (int i = 0; i < 2; i++) {
            if (i) { put16(0x9207, 0xD2C8, 2); usleep(200000); }      // still running: once more down and up
            if (!put16(0x9207, 0xD2C8, 1) && err.size()) return false; if (untilCard(0, 6)) { usleep(400000); if (!readSettings()) return false; if (cardState == 0) { say("the camera stopped recording"); return true; } } if (err.size()) return false;
        }
        return false;
    }
    // everything back as it was. again = the normal way goes on after it
    bool leave60(bool again) {
        const int64_t was = remembered(); bool ok = letGo(); if (!ok && err.size()) return false; if (!ok) toPacked("press the red button on the camera, it still records");
        if (!ask(0x9F04, {1})) return false; streaming = false; if (ok && movie(was)) forgetIt(); else if (err.size()) return false; onAir = false;
        kind = PACKED; mail.period = 1001.0 / 30000; if (!again) return true;
        if (wantKind == FAST) wantKind = PACKED; streaming = true; return ask(0x9F03, {3, 0}) && preset(wantKind) && align();
    }
    bool cleanUp() {                                     // the last run did not end properly: let the button go, old movie setting
        if (access(noteFile().c_str(), F_OK)) return true; if (!remote) { say("the last 60 run did not end properly, but the camera settings are not connected"); return true; }
        say("the last 60 run did not end properly, cleaning up"); if (!readSettings()) return false; const bool ok = cardState != 1 || letGo(); if (err.size()) return false;
        if (!ok) toPacked("press the red button on the camera, it still records"); else if (ask(0x9F04, {1}) && movie(remembered())) forgetIt(); return err.empty();
    }
    bool enter60() {                                     // from the normal way, nothing records. false = the connection is broken
        const char *no = !hasStream ? "60 needs our new camera plugin" : !remote ? "the camera settings are not connected" : nullptr; if (no) { toPacked(no); return true; }
        if (!ask(0x9F09, {0, 0})) return false; recording = false; usleep(60000); if (kind != PACKED && !preset(PACKED)) return false;
        if (!ask(0x9F04, {1})) return false; streaming = false; if (!readSettings()) return false; remember(movieNow == 24 ? 2 : movieNow);
        if (!movie(24)) { if (err.size()) return false; toPacked("the camera does not take the 60p setting"); return leave60(true); }
        streaming = true; if (!ask(0x9F03, {3, 0}) || !readied60()) return false; put16(0x9207, 0xD2C8, 2); if (err.size()) return false;
        if (!untilCard(1, 6)) { if (err.size()) return false; toPacked("the camera did not start to record. Is there room on the card?"); return leave60(true); }
        say("the camera records to its card at 60, the picture is the middle of it"); kind = kindNow = FAST; kindAt = now(); went = false; lostSeq = 0; oldBy = 0; queued = 0; mail.period = 1001.0 / 60000; mail.forget(); return true;
    }
    uint32_t callSize() const { return via60 ? tracking ? 10 : 20 : 120; }      // while waiting short calls cost nothing, and a click reaches the camera in a third of a second (while the camera tracks: a sixth, so its frame moves along). During a recording long ones, or pictures get lost
    static bool can60(uint32_t flags) { return flags & (1u << 17); }
    bool readied60() { return true; }
    bool ask60(uint32_t n) { const uint32_t b = goOn() | 3u << 4 | (via60 ? 0 : FX / 32u << 16 | FW / 32u << 24), c = 4000 | 30u << 24, d = via60 ? 0 : FY << 16 | FH; return hasLink ? send(0x9F0E, {n, b, c, d, link.piece()}) : send(0x9F0E, {n, b, c, d}); }
    // the closing words. true = it can go on without a hole
    bool closing60(const uint8_t *q, uint32_t n, uint32_t asked) {
        if (n < 72 || u32(q) != 0x5453565A) return false; const int why = (int)u32(q + 4); const uint32_t sent = u32(q + 8), out = u32(q + 12), fresh = u32(q + 16), worst = u32(q + 32);
        if (why || out || (fresh && went) || u32(q + 36) || u32(q + 40)) say("60: answer %d, %u of %u pictures, %u left out, %s, most waiting %u, broken %u, late %u", why, sent, asked, out, fresh ? "new start" : "went on", worst, u32(q + 36), u32(q + 40)); return !why && sent == asked;
    }
    // A real sensor never sends the same picture twice (noise). So a few pieces of every picture are enough to find a copy. A frame rate alone proves nothing
    static uint64_t lookOf(const uint8_t *d) { uint64_t m = 1469598103934665603ull; for (uint32_t y = 0; y < FH; y += FH / 8) for (uint32_t x = 0; x < 256; x += 8) { uint64_t v; memcpy(&v, d + y * FW + x, 8); m = (m ^ v) * 1099511628211ull; } return m; }
    // One call = 2 seconds of pictures, every one goes on at once. Between two calls the camera needs about 45 ms longer (before an answer its copying
    // must rest), and it catches up only 1.5 ms per picture. So few long calls. While a setting waits 60: shorter ones fall behind (30 in a row lost pictures)
    bool pull60(uint32_t &lastSeq, bool &gotFrame) {
        gotFrame = false; soundCan = hasSound; bool todo = focusMove != 0; for (auto &w : camWant) todo |= w >= 0; const uint32_t n = todo ? std::min(60u, callSize()) : callSize(); if (!ask60(n)) return false; bool on = false; const uint32_t w = via60 ? W : FW, hh = via60 ? H : FH;
        for (;;) {
            const uint32_t len = container(); if (!len) return false; const uint8_t *q = buf.data() + 12; const uint16_t what = u16(buf.data() + 4);
            if (what == 3) { if (u16(buf.data() + 6) != 0x2001) return fail("the camera refused 60"); went = on; return true; }
            if (what != 2) return fail("lost sync"); if (len < 4096) { on = closing60(q, len - 12, n); continue; }
            if (u32(q) != 0x4655565A || u32(q + 12) != w || u32(q + 16) != hh || u32(q + 40) != w * hh || len != 64 + w * hh + (hasSound && u32(q + 48) & 0x400 ? TAIL : 0)) return fail("broken picture at 60");
            if (len > 64 + w * hh) { const uint8_t *s = q + 52 + w * hh; const uint32_t m = u32(s + 4); if (u32(s) != 0x4E53565A || m > TAIL - 16) return fail("broken sound at 60"); if (tailNo && u32(s + 8) != tailNo + 1) tailsLost++; tailNo = u32(s + 8); if (m && soundWant) ears.put(s + 16, m); if (hasLink && u32(s + 12)) link.hear(u32(s + 12)); }
            const uint32_t seq = u32(q + 24); if (lastSeq && seq == lastSeq) { say("60: the same picture twice"); continue; } if (lastSeq && seq > lastSeq + 1) lostSeq += seq - lastSeq - 1;
            const uint64_t look = lookOf(q + 52); if (look == lookBefore) { twice++; if (twice < 20 || twice % 100 == 0) say("60: picture %u is a copy of the one before (%u so far)", seq, twice); } lookBefore = look;
            lastSeq = seq; gotFrame = true; if (kind != PACKED) { camSeq = seq; mail.put(q + 52, kind, seq); } else { camSeq = seq / 2; if (!(seq & 1)) mail.put(q + 52, PACKED, seq / 2); }
        }
    }
    void quiet60(double since) {                         // no picture for a moment: is the recording over?
        if (now() < stopAsk) return; stopAsk = now() + .5; if (readSettings() && cardState == 0) toPacked("the recording on the card stopped (card full, or the red button)"); else if (now() - since > 4) toPacked("no pictures at 60");
    }
