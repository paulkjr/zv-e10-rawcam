// This is the code that makes the picture. Change something, press Save, and you see it at once.
// A mistake never stops the picture: the app keeps the code that works and shows you the line.
// Text after two slashes is only a note. The app does not read it.

// ======== SLIDERS
// One line = one slider on the Developer page:
//     name in the code, "name on the page", lowest, highest, normal, step      // what it does
// Your own slider: 1. add a line   2. use P.name in the code below   3. Save.
// Try it: add   SLIDER(red, "Red", 0, 2, 1, 0.01)   and put   o.r *= P.red;   in the part PICTURE, where it says YOUR CODE.

SLIDER(nrA,      "Grain, light",    1,    60,  7.6,  0.2)     // Grain the filter expects in bright parts. Only with Noise filter on.
SLIDER(nrB,      "Grain, dark",     0.2,  20,  1,    0.1)     // Grain the filter expects in dark parts. Only with Noise filter on.
SLIDER(moveLo,   "Movement starts", 1,    40,  9,    1)       // Lower = less smear, more grain. Only with Noise filter on.
SLIDER(moveHi,   "Movement full",   2,    90,  25,   1)       // Above this nothing is mixed any more. Only with Noise filter on.
SLIDER(soft,     "Clean-up",        0,    6,   1.25, 0.05)    // Cleans moving things. Too much = soft skin. Only with Noise filter on.
SLIDER(lumaKeep, "Keep grain",      0,    1,   0.2,  0.01)    // Fine grain that stays, against plastic skin. Only with Noise filter on.
SLIDER(glowThr,  "Glow starts at",  0.05, 0.8, 0.37, 0.01)    // How red a light must be to glow. Only with Neon glow on.

// ======== START
#include <metal_stdlib>
using namespace metal;

struct Params {          // the values from the app. Same layout as in RawCam.mm: do not change this part
    float4 wb;           // white balance gains (r, g, b), w = clip level
    float4 m0, m1, m2;   // camera RGB -> S-Gamut3.Cine, rows
    float4 n0, n1, n2;   // S-Gamut3.Cine -> Rec.709, rows (for "normal" LUTs)
    float gain;          // sensor full scale in S-Log3 light, exposure slider included
    float look;          // LUT amount
    float nr;            // noise filter strength 0..0.95
    float sat, shadows, sharp;
    float contrast, highs, hue, glow, normal, blacks;
    uint  w, h, hist, frame, view, pad1, pad2, pad3;
    SLIDERS              // the app puts the sliders from the list above in here
};

static float sony_curve(uint code)          // 11-bit code -> 14-bit linear
{
    float v = float(code << 1);             // steps get coarser in the bright part
    float o = min(v, 2000.0f);
    o += 2.0f  * clamp(v - 2000.0f, 0.0f, 600.0f);
    o += 4.0f  * clamp(v - 2600.0f, 0.0f, 625.0f);
    o += 8.0f  * clamp(v - 3225.0f, 0.0f, 300.0f);
    o += 16.0f * max(v - 3525.0f, 0.0f);
    return min(o, 16383.0f);
}

// grain of one sensor pixel (variance), measured on a ZV-E10 at ISO 640: fixed part, light part, and a part for the
// coarser steps of the camera's RAW packing in bright areas
static float grain(float v, constant Params &P) { v = max(v, 0.0f); return P.nrB * 1e-7f + P.nrA * 1e-6f * v + 2e-5f * v * v; }

// The camera fills the last 10 columns with copies of column 2004/2005. Show mirrored real picture there instead.
constant int REAL_W = 2006;
static uint2 real(int2 p) { return uint2(p.x < REAL_W ? p.x : 2 * (REAL_W - 1) - p.x, p.y); }

static float wb_at(uint2 p, constant Params &P)   // RGGB
{
    return ((p.x ^ p.y) & 1) ? P.wb.g : ((p.y & 1) ? P.wb.b : P.wb.r);
}

// ======== UNPACK
// The camera sends packed data. This makes one number per sensor pixel out of it.
// one thread = one 16-byte block = 16 pixels of one colour in one row
kernel void unpack(device const uint *src [[buffer(0)]], constant Params &P [[buffer(1)]],
                   texture2d<float, access::write> out [[texture(0)]], uint2 g [[thread_position_in_grid]])
{
    uint base = (g.y * P.w + g.x * 16) >> 2;
    uint w[5] = { src[base], src[base + 1], src[base + 2], src[base + 3], 0 };
    uint mx = w[0] & 0x7FF, mn = (w[0] >> 11) & 0x7FF, ix = (w[0] >> 22) & 15;
    uint im = ((w[0] >> 26) & 15);
    int range = int(mx) - int(mn);
    uint sh = uint(range >= 0x80) + uint(range >= 0x100) + uint(range >= 0x200) + uint(range >= 0x400);
    uint pos = 30, x0 = (g.x >> 1) * 32 + (g.x & 1);
    for (uint i = 0; i < 16; i++) {
        uint v;
        if (i == ix) v = mx;
        else if (i == im) v = mn;
        else {
            uint k = pos >> 5, s = pos & 31, d = w[k] >> s;
            if (s > 25) d |= w[k + 1] << (32 - s);
            v = min(mn + ((d & 0x7F) << sh), 2047u);
            pos += 7;
        }
        uint2 p = uint2(x0 + i * 2, g.y);
        out.write(float4((sony_curve(v) - 512.0f) / 15871.0f, 0, 0, 1), p);
    }
}

// ======== NOISE
// Keeps what did not change and averages the grain away. Works on the raw sensor values, before white
// balance and before any 8-bit step. A pixel counts as moving when the average change around it is
// bigger than the grain can explain.
// The second value kept per pixel is how much grain is left (1 = all of it), so the next filter knows where to work.
kernel void denoise(texture2d<float, access::read> cur [[texture(0)]], texture2d<float, access::read> old [[texture(1)]],
                    texture2d<float, access::write> out [[texture(2)]], constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    float c = cur.read(real(int2(g))).r;
    if (P.hist == 0 || P.nr <= 0.0f) { out.write(float4(c, 1, 0, 1), g); return; }
    float2 o = old.read(g).rg;
    int2 hi = int2(P.w, P.h) - 1;
    float d[4] = { 0, 0, 0, 0 }, lvl = 0, left = 0;   // one sum per sensor colour, so a colour change is seen too
    float n[4] = { 0, 0, 0, 0 };
    for (int y = -3; y <= 3; y++)
        for (int x = -3; x <= 3; x++) {
            int2 q = clamp(int2(g) + int2(x, y), int2(0), hi);
            float a = cur.read(real(q)).r; float2 b = old.read(uint2(q)).rg;
            uint k = (q.x & 1) | ((q.y & 1) << 1);
            d[k] += a - b.r; n[k] += 1.0f; lvl += b.r; left += b.g;
        }
    float var = grain(lvl / 49.0f, P) * (1.0f + left / 49.0f);
    float z2 = 0;
    for (int k = 0; k < 4; k++) z2 = max(z2, d[k] * d[k] / (n[k] * var));
    float keep = P.nr * (1.0f - smoothstep(P.moveLo, max(P.moveHi, P.moveLo + 1.0f), z2));
    out.write(float4(mix(c, o.r, keep), (1 - keep) * (1 - keep) + keep * keep * o.g, 0, 1), g);
}

// ======== COLOR
static float3 slog3(float3 x)
{
    float3 hi = 420.0f + log10((max(x, 0.01125f) + 0.01f) / 0.19f) * 261.5f;
    float3 lo = x * (171.2102946929f - 95.0f) / 0.01125f + 95.0f;
    return clamp((select(lo, hi, x >= 0.01125f) - 64.0f) / 876.0f, 0.0f, 1.0f);
}

// full colour from the RGGB mosaic (Malvar-He-Cutler 5x5), then S-Log3 as OBS shows PP8
kernel void develop(texture2d<float, access::read> raw [[texture(0)]], texture2d<float, access::write> out [[texture(1)]],
                    constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    int2 last = int2(P.w, P.h) - 1;
    float v[5][5];
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 5; x++) {
            int2 q = int2(g) + int2(x - 2, y - 2);
            q = select(q, -q, q < 0);
            q = select(q, 2 * last - q, q > last);        // mirrored edges keep the colour pattern
            uint2 u = uint2(q);
            v[y][x] = min(raw.read(u).r * wb_at(u, P), P.wb.w);
        }
    float C = v[2][2];
    float cross1 = v[1][2] + v[3][2] + v[2][1] + v[2][3];
    float diag = v[1][1] + v[1][3] + v[3][1] + v[3][3];
    float H2 = v[2][0] + v[2][4], V2 = v[0][2] + v[4][2];
    float green = (4 * C + 2 * cross1 - H2 - V2) / 8;
    float horiz = (5 * C + 4 * (v[2][1] + v[2][3]) - diag - H2 + 0.5f * V2) / 8;
    float vert  = (5 * C + 4 * (v[1][2] + v[3][2]) - diag - V2 + 0.5f * H2) / 8;
    float other = (6 * C + 2 * diag - 1.5f * (H2 + V2)) / 8;
    // a guessed colour may not go past the real pixels it was guessed from (else: dots along hard bright edges)
    green = clamp(green, min(min(v[1][2], v[3][2]), min(v[2][1], v[2][3])), max(max(v[1][2], v[3][2]), max(v[2][1], v[2][3])));
    horiz = clamp(horiz, min(v[2][1], v[2][3]), max(v[2][1], v[2][3]));
    vert  = clamp(vert, min(v[1][2], v[3][2]), max(v[1][2], v[3][2]));
    other = clamp(other, min(min(v[1][1], v[1][3]), min(v[3][1], v[3][3])), max(max(v[1][1], v[1][3]), max(v[3][1], v[3][3])));
    float3 c;
    bool ox = g.x & 1, oy = g.y & 1;
    if (!oy && !ox)      c = float3(C, green, other);
    else if (oy && ox)   c = float3(other, green, C);
    else if (!oy)        c = float3(horiz, C, vert);
    else                 c = float3(vert, C, horiz);
    float3 lin = float3(dot(P.m0.xyz, c), dot(P.m1.xyz, c), dot(P.m2.xyz, c)) * P.gain;
    // how strong the grain is here after S-Log3 (average of the three colours), for the next filter
    float3 cv = float3(grain(c.r / P.wb.r, P), 0.5f * grain(c.g / P.wb.g, P), grain(c.b / P.wb.b, P)) * P.wb.rgb * P.wb.rgb;
    float3 lv = float3(dot(P.m0.xyz * P.m0.xyz, cv), dot(P.m1.xyz * P.m1.xyz, cv), dot(P.m2.xyz * P.m2.xyz, cv)) * P.gain * P.gain;
    float3 slope = min(0.12965f / (max(lin, 0.0f) + 0.01f), 7.73f);
    float sd = sqrt(dot(lv * slope * slope, float3(1.0f / 3.0f)) * raw.read(g).g * 0.6f);
    out.write(float4(slog3(lin), sd), g);
}

// ======== CLEAN-UP
// Averages neighbours that differ only by grain. sd says how much grain to expect: almost none where the picture
// stands still (the filter then keeps every detail), a lot where something moves.
kernel void clean(texture2d<float, access::read> img [[texture(0)]], texture2d<float, access::write> out [[texture(1)]],
                  constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    float4 c = img.read(g);
    float s2 = c.a * c.a * P.nr * P.soft;
    if (s2 < 1e-8f) { out.write(float4(c.rgb, c.a), g); return; }
    int2 last = int2(P.w, P.h) - 1;
    // compare with a small average instead of the single grainy pixel
    float3 m = c.rgb * 2;
    for (int k = 0; k < 4; k++) m += img.read(uint2(clamp(int2(g) + int2(k < 2 ? 1 : -1, (k & 1) ? 1 : -1), int2(0), last))).rgb;
    m /= 6;
    float3 sum = c.rgb; float ws = 1;
    for (int y = -3; y <= 3; y++)
        for (int x = -3; x <= 3; x++) {
            if ((x == 0 && y == 0) || x * x + y * y > 13) continue;
            float3 q = img.read(uint2(clamp(int2(g) + 2 * int2(x, y), int2(0), last))).rgb, e = q - m;
            float w = exp(-max(dot(e, e) / (3 * s2) - 1.5f, 0.0f) * 0.7f - float(x * x + y * y) * 0.06f);
            sum += q * w; ws += w;
        }
    float3 a = sum / ws;
    // colour specks go completely, a little of the brightness grain stays so skin does not look like plastic
    float3 luma = float3(0.2126f, 0.7152f, 0.0722f);
    out.write(float4(a + P.lumaKeep * dot(c.rgb - a, luma), c.a), g);      // alpha = how much grain was here
}

// ======== PICTURE
// The sliders of the Picture page, sharpness and the LUT.
static float3 normal_picture(float3 o, constant Params &P)     // S-Log3 -> an ordinary TV picture with soft highlights
{
    float3 code = o * 876.0f + 64.0f;
    float3 lin = select((code - 95.0f) * 0.01125f / (171.2102946929f - 95.0f), pow(10.0f, (code - 420.0f) / 261.5f) * 0.19f - 0.01f, code >= 171.2102946929f);
    float3 v = max(float3(dot(P.n0.xyz, lin), dot(P.n1.xyz, lin), dot(P.n2.xyz, lin)), 0.0f);
    v = select(0.35f + 0.65f * (1.0f - exp(-(v - 0.35f) / 0.65f)), v, v < 0.35f);
    return select(1.099f * pow(v, 0.45f) - 0.099f, 4.5f * v, v < 0.018f);
}

// sliders, sharpness, LUT
kernel void finish(texture2d<float, access::read> img [[texture(0)]], texture3d<float, access::sample> lut [[texture(1)]],
                   texture2d<float, access::write> out [[texture(2)]], constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    constexpr sampler smp(filter::linear, address::clamp_to_edge);
    float3 luma = float3(0.2126f, 0.7152f, 0.0722f);
    float3 src = img.read(g).rgb, o = src;
    if (P.sharp > 0) {
        int2 last = int2(P.w, P.h) - 1, p = int2(g);
        float3 b = src * 4 + img.read(uint2(clamp(p + int2(1, 0), int2(0), last))).rgb + img.read(uint2(clamp(p - int2(1, 0), int2(0), last))).rgb
                 + img.read(uint2(clamp(p + int2(0, 1), int2(0), last))).rgb + img.read(uint2(clamp(p - int2(0, 1), int2(0), last))).rgb;
        o += P.sharp * dot(src - b / 8, luma);   // brightness only: no colour fringes
    }
    if (P.normal > 0.5f) o = normal_picture(o, P);
    float mean = dot(o, float3(0.33f, 0.34f, 0.33f));
    o += P.shadows * (1.0f - smoothstep(0.0f, 0.35f, mean)) + P.highs * smoothstep(0.40f, 0.85f, mean) + P.blacks * (1.0f - clamp(o, 0.0f, 1.0f));
    o = 0.41f + (o - 0.41f) * P.contrast;
    float y = dot(o, luma);
    float3 c = o - y;
    if (P.hue != 0) {                            // turn the colours around the grey axis
        float3 k = float3(0.57735f); float cs = cos(P.hue), sn = sin(P.hue);
        c = c * cs + cross(k, c) * sn + k * dot(k, c) * (1 - cs);
    }
    o = clamp(y + c * P.sat, 0.0f, 1.0f);
    // YOUR CODE: o is the picture before the LUT. o.r, o.g, o.b = red, green, blue, from 0 (black) to 1 (white).

    float n = float(lut.get_width());
    o = mix(o, lut.sample(smp, (o * (n - 1) + 0.5f) / n).rgb, P.look);
    out.write(float4(o, 1), g);
}

// ======== GLOW
// picks only strong red / orange light (the neon), quarter size
kernel void glowpick(texture2d<float, access::sample> img [[texture(0)]], texture2d<float, access::write> out [[texture(1)]],
                     constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    constexpr sampler smp(filter::linear, address::clamp_to_edge, coord::pixel);
    float2 p = float2(g) * 4 + 2; float3 c = 0;
    for (int i = 0; i < 4; i++) c += img.sample(smp, p + float2(i & 1 ? 1 : -1, i & 2 ? 1 : -1)).rgb;
    c = clamp(c / 4, 0.0f, 1.0f);
    out.write(float4(c * smoothstep(P.glowThr - 0.04f, P.glowThr + 0.08f, c.r - 0.5f * c.g - 0.5f * c.b), 1), g);
}

// ======== OUTPUT
// The last step: glow on top, then 8 bit for OBS.
static float hash(uint3 p)
{
    p = p * uint3(1664525u, 22695477u, 1103515245u) + 1013904223u;
    p.x += p.y * p.z; p.y += p.z * p.x; p.z += p.x * p.y; p ^= p >> 16; p.x += p.y * p.z;
    return float(p.x) * (1.0f / 4294967296.0f);
}

kernel void output(texture2d<float, access::read> img [[texture(0)]], texture2d<float, access::sample> glow [[texture(1)]],
                   texture2d<float, access::write> out [[texture(2)]], constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    constexpr sampler smp(filter::linear, address::clamp_to_edge);
    float3 o = clamp(img.read(g).rgb, 0.0f, 1.0f);
    if (P.glow > 0) o = 1 - (1 - o) * (1 - clamp(glow.sample(smp, (float2(g) + 0.5f) / float2(P.w, P.h)).rgb * P.glow, 0.0f, 1.0f));
    o += (hash(uint3(g, P.frame)) - 0.5f) / 255.0f;      // tiny dither against banding
    out.write(float4(clamp(o, 0.0f, 1.0f), 1), g);
}

// ======== VIEWS
// check views. Only for the window of the app, never for OBS.
kernel void inspect(texture2d<float, access::read> fin [[texture(0)]], texture2d<float, access::read> flat_ [[texture(1)]], texture2d<float, access::read> raw [[texture(2)]],
                    texture2d<float, access::write> out [[texture(3)]], constant Params &P [[buffer(0)]], uint2 g [[thread_position_in_grid]])
{
    int2 last = int2(P.w, P.h) - 1; float3 f = fin.read(g).rgb, o = f;
    if (P.view == 1) o = flat_.read(g).rgb;                                   // before the LUT
    else if (P.view == 2) {                                                   // focus: sharp edges in green
        float e = 0; float3 l = float3(0.3f, 0.6f, 0.1f);
        float a = dot(flat_.read(uint2(clamp(int2(g) + int2(2, 0), int2(0), last))).rgb - flat_.read(uint2(clamp(int2(g) - int2(2, 0), int2(0), last))).rgb, l);
        float b = dot(flat_.read(uint2(clamp(int2(g) + int2(0, 2), int2(0), last))).rgb - flat_.read(uint2(clamp(int2(g) - int2(0, 2), int2(0), last))).rgb, l);
        e = sqrt(a * a + b * b); float lim = 0.05f + 6 * flat_.read(g).a; e = smoothstep(lim, lim + 0.07f, e);   // grain does not count as an edge
        o = mix(float3(dot(f, l)) * 0.7f, float3(0.1f, 1.0f, 0.3f), e);
    } else if (P.view == 3) {                                                 // exposure: red = burnt out, blue = drowning in noise
        float3 v = flat_.read(g).rgb; float hi = max(v.r, max(v.g, v.b)), m = (v.r + v.g + v.b) / 3;
        bool stripe = ((g.x + g.y + P.frame) >> 3) & 1; o = float3(dot(f, float3(0.3f, 0.6f, 0.1f)));
        if (hi > 0.93f && stripe) o = float3(1, 0.15f, 0.1f); else if (m < 0.13f) o = mix(o, float3(0.1f, 0.3f, 1), 0.6f);
    } else if (P.view == 4) o = float3(raw.read(g).g);                        // movement: white = the time filter lets go here
    else if (P.view == 5) o = float3(sqrt(max(raw.read(g).r, 0.0f)) * 2);     // sensor picture without any steps
    out.write(float4(clamp(o, 0.0f, 1.0f), 1), g);
}
