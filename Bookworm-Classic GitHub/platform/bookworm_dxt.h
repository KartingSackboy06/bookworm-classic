// bookworm_dxt.h - DXT1 / DXT5 (S3TC) block encoder and decoder for the big art sheets. Plain C++, no platform calls (host-testable).
// Pixels are RGBA bytes in a uint32 (R in the lowest byte), as everywhere in this port. The sheets arrive premultiplied: transparent texels
// keep alpha 0 and (see keep_clear_texels_black) no visible colour.
#pragma once
#include <cstdint>
#include <cstring>

namespace bookworm_dxt {

inline uint16_t pack565(float r, float g, float b)
{
    int R = (int)(r * 31.0f / 255.0f + 0.5f), G = (int)(g * 63.0f / 255.0f + 0.5f), B = (int)(b * 31.0f / 255.0f + 0.5f);
    R = R < 0 ? 0 : R > 31 ? 31 : R; G = G < 0 ? 0 : G > 63 ? 63 : G; B = B < 0 ? 0 : B > 31 ? 31 : B;
    return (uint16_t)((R << 11) | (G << 5) | B);
}
inline void unpack565(uint16_t c, int* rgb)
{
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    rgb[0] = (r << 3) | (r >> 2); rgb[1] = (g << 2) | (g >> 4); rgb[2] = (b << 3) | (b >> 2);
}
// the four colours of a block with c0 > c1
inline void palette4(uint16_t c0, uint16_t c1, int pal[4][3])
{
    unpack565(c0, pal[0]); unpack565(c1, pal[1]);
    for (int k = 0; k < 3; k++) { pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3; pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3; }
}
// nearest palette entry per texel; returns the summed squared error
inline int match4(const int px[16][3], uint16_t c0, uint16_t c1, uint32_t& bits)
{
    int pal[4][3];
    palette4(c0, c1, pal);
    int total = 0; bits = 0;
    const int n = c0 == c1 ? 1 : 4;   // equal endpoints: the hardware switches to the 3-colour mode, so only index 0 is safe
    for (int i = 0; i < 16; i++) {
        int best = 0x7fffffff, idx = 0;
        for (int p = 0; p < n; p++) {
            int dr = px[i][0] - pal[p][0], dg = px[i][1] - pal[p][1], db = px[i][2] - pal[p][2];
            int d = dr * dr + dg * dg + db * db;
            if (d < best) { best = d; idx = p; }
        }
        total += best; bits |= (uint32_t)idx << (2 * i);
    }
    return total;
}
inline void order4(uint16_t& a, uint16_t& b) { if (a < b) { uint16_t t = a; a = b; b = t; } }

// colour block: principal-axis endpoints, then up to two least-squares refinements
inline void encode_colour(const uint32_t* texels, uint8_t* out)
{
    int px[16][3];
    float mean[3] = { 0, 0, 0 };
    bool flat = true;
    for (int i = 0; i < 16; i++) {
        px[i][0] = (int)(texels[i] & 255); px[i][1] = (int)((texels[i] >> 8) & 255); px[i][2] = (int)((texels[i] >> 16) & 255);
        for (int k = 0; k < 3; k++) mean[k] += (float)px[i][k];
        if ((texels[i] & 0xFFFFFF) != (texels[0] & 0xFFFFFF)) flat = false;
    }
    uint16_t c0, c1;
    uint32_t bits = 0;
    if (flat) {
        c0 = c1 = pack565((float)px[0][0], (float)px[0][1], (float)px[0][2]);
        // 565 cannot hold every colour: also try a one-step neighbour pair and its two in-between colours
        int want[3] = { px[0][0], px[0][1], px[0][2] }, got[3];
        unpack565(c0, got);
        uint16_t d = pack565((float)(2 * want[0] - got[0]), (float)(2 * want[1] - got[1]), (float)(2 * want[2] - got[2]));
        if (d != c0) {
            uint16_t a = c0, b = d; order4(a, b);
            uint32_t tb;
            int e = match4(px, a, b, tb), e0 = match4(px, c0, c0, bits);
            if (e < e0) { c0 = a; c1 = b; bits = tb; }
        }
    } else {
        for (int k = 0; k < 3; k++) mean[k] /= 16.0f;
        float cov[6] = { 0, 0, 0, 0, 0, 0 };
        for (int i = 0; i < 16; i++) {
            float r = (float)px[i][0] - mean[0], g = (float)px[i][1] - mean[1], b = (float)px[i][2] - mean[2];
            cov[0] += r * r; cov[1] += r * g; cov[2] += r * b; cov[3] += g * g; cov[4] += g * b; cov[5] += b * b;
        }
        float v[3] = { cov[0] + cov[1] + cov[2], cov[1] + cov[3] + cov[4], cov[2] + cov[4] + cov[5] };
        if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 1e-3f) { v[0] = cov[0]; v[1] = -cov[3]; v[2] = 0.3f * cov[5] + 1.0f; }
        for (int it = 0; it < 4; it++) {
            float x = cov[0] * v[0] + cov[1] * v[1] + cov[2] * v[2];
            float y = cov[1] * v[0] + cov[3] * v[1] + cov[4] * v[2];
            float z = cov[2] * v[0] + cov[4] * v[1] + cov[5] * v[2];
            float m = x < 0 ? -x : x, ay = y < 0 ? -y : y, az = z < 0 ? -z : z;
            if (ay > m) m = ay;
            if (az > m) m = az;
            if (m < 1e-6f) break;
            v[0] = x / m; v[1] = y / m; v[2] = z / m;
        }
        float lo = 1e30f, hi = -1e30f; int ilo = 0, ihi = 0;
        for (int i = 0; i < 16; i++) {
            float d = (float)px[i][0] * v[0] + (float)px[i][1] * v[1] + (float)px[i][2] * v[2];
            if (d < lo) { lo = d; ilo = i; }
            if (d > hi) { hi = d; ihi = i; }
        }
        c0 = pack565((float)px[ihi][0], (float)px[ihi][1], (float)px[ihi][2]);
        c1 = pack565((float)px[ilo][0], (float)px[ilo][1], (float)px[ilo][2]);
        order4(c0, c1);
        int err = match4(px, c0, c1, bits);
        for (int it = 0; it < 2 && err > 0; it++) {
            // least squares: texel = w * end0 + (1 - w) * end1 for the chosen indices
            static const float kW[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
            float aa = 0, bb = 0, ab = 0, ax[3] = { 0, 0, 0 }, bx[3] = { 0, 0, 0 };
            for (int i = 0; i < 16; i++) {
                float a = kW[(bits >> (2 * i)) & 3], b = 1.0f - a;
                aa += a * a; bb += b * b; ab += a * b;
                for (int k = 0; k < 3; k++) { ax[k] += a * (float)px[i][k]; bx[k] += b * (float)px[i][k]; }
            }
            float det = aa * bb - ab * ab;
            if (det < 1e-6f) break;
            float e0[3], e1[3];
            for (int k = 0; k < 3; k++) { e0[k] = (ax[k] * bb - bx[k] * ab) / det; e1[k] = (bx[k] * aa - ax[k] * ab) / det; }
            uint16_t n0 = pack565(e0[0], e0[1], e0[2]), n1 = pack565(e1[0], e1[1], e1[2]);
            order4(n0, n1);
            uint32_t nb;
            int ne = match4(px, n0, n1, nb);
            if (ne >= err) break;
            err = ne; c0 = n0; c1 = n1; bits = nb;
        }
    }
    out[0] = (uint8_t)c0; out[1] = (uint8_t)(c0 >> 8); out[2] = (uint8_t)c1; out[3] = (uint8_t)(c1 >> 8);
    for (int k = 0; k < 4; k++) out[4 + k] = (uint8_t)(bits >> (8 * k));
}

// Premultiplied art adds its colour to what is behind it even where alpha is 0, so a clear texel must not pick up colour (it would show as a
// speck beside a sprite). If the general fit does that, redo the block with one end fixed at black, which clear texels then match exactly.
inline void keep_clear_texels_black(const uint32_t* texels, uint8_t* out)
{
    int pal[4][3];
    uint16_t c0 = (uint16_t)(out[0] | (out[1] << 8)), c1 = (uint16_t)(out[2] | (out[3] << 8));
    palette4(c0, c1, pal);
    bool speck = false;
    for (int i = 0; i < 16; i++) {
        if (texels[i] != 0) continue;
        const int* q = pal[(out[4 + i / 4] >> (2 * (i % 4))) & 3];
        if (q[0] > 6 || q[1] > 6 || q[2] > 6) speck = true;
    }
    if (!speck) return;
    int px[16][3], far = 0, farSum = -1;
    for (int i = 0; i < 16; i++) {
        for (int k = 0; k < 3; k++) px[i][k] = (int)((texels[i] >> (8 * k)) & 255);
        const int sum = px[i][0] + px[i][1] + px[i][2];
        if (sum > farSum) { farSum = sum; far = i; }
    }
    c0 = pack565((float)px[far][0], (float)px[far][1], (float)px[far][2]);
    uint32_t bits;
    int err = match4(px, c0, 0, bits);
    for (int it = 0; it < 2 && err > 0 && c0 != 0; it++) {
        static const float kW[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
        float aa = 0, ax[3] = { 0, 0, 0 };
        for (int i = 0; i < 16; i++) {
            const float a = kW[(bits >> (2 * i)) & 3];
            aa += a * a;
            for (int k = 0; k < 3; k++) ax[k] += a * (float)px[i][k];
        }
        if (aa < 1e-6f) break;
        const uint16_t n0 = pack565(ax[0] / aa, ax[1] / aa, ax[2] / aa);
        uint32_t nb;
        const int ne = match4(px, n0, 0, nb);
        if (ne >= err) break;
        err = ne; c0 = n0; bits = nb;
    }
    out[0] = (uint8_t)c0; out[1] = (uint8_t)(c0 >> 8); out[2] = 0; out[3] = 0;
    for (int k = 0; k < 4; k++) out[4 + k] = (uint8_t)(bits >> (8 * k));
}

inline void alpha_palette(int a0, int a1, int* pal)
{
    pal[0] = a0; pal[1] = a1;
    if (a0 > a1) for (int i = 1; i < 7; i++) pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    else { for (int i = 1; i < 5; i++) pal[i + 1] = ((5 - i) * a0 + i * a1) / 5; pal[6] = 0; pal[7] = 255; }
}
inline int alpha_match(const int* a, int a0, int a1, uint64_t& bits)
{
    int pal[8];
    alpha_palette(a0, a1, pal);
    int total = 0; bits = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0x7fffffff, idx = 0;
        for (int p = 0; p < 8; p++) { int d = a[i] - pal[p]; d *= d; if (d < best) { best = d; idx = p; } }
        total += best; bits |= (uint64_t)idx << (3 * i);
    }
    return total;
}
// alpha block: the 8-step ramp, or the 6-step ramp (which has exact 0 and 255 besides its ends) when that fits better
inline void encode_alpha(const uint32_t* texels, uint8_t* out)
{
    int a[16], lo = 255, hi = 0, lo2 = 255, hi2 = 0;
    for (int i = 0; i < 16; i++) {
        a[i] = (int)(texels[i] >> 24);
        if (a[i] < lo) lo = a[i];
        if (a[i] > hi) hi = a[i];
        if (a[i] != 0 && a[i] != 255) { if (a[i] < lo2) lo2 = a[i]; if (a[i] > hi2) hi2 = a[i]; }
    }
    int a0 = hi, a1 = lo;
    uint64_t bits = 0;
    if (lo != hi) {
        int e = alpha_match(a, a0, a1, bits);
        if (e > 0 && (lo == 0 || hi == 255)) {
            if (lo2 > hi2) lo2 = hi2 = 128;
            uint64_t b6;
            int e6 = alpha_match(a, lo2, hi2, b6);
            if (e6 < e) { a0 = lo2; a1 = hi2; bits = b6; }
        }
    }
    out[0] = (uint8_t)a0; out[1] = (uint8_t)a1;
    for (int k = 0; k < 6; k++) out[2 + k] = (uint8_t)(bits >> (8 * k));
}

inline int block_bytes(bool dxt5) { return dxt5 ? 16 : 8; }

// encodes block rows [by0, by1) of a w x h image into `out`, which holds `blocksW` blocks per row; texels outside the image repeat the edge
inline void encode_rows(const uint32_t* px, int w, int h, bool dxt5, uint8_t* out, int blocksW, int by0, int by1, int usedBlocksW)
{
    const int bs = block_bytes(dxt5);
    for (int by = by0; by < by1; by++) {
        for (int bx = 0; bx < usedBlocksW; bx++) {
            uint32_t t[16];
            for (int y = 0; y < 4; y++) {
                int sy = by * 4 + y; if (sy >= h) sy = h - 1;
                for (int x = 0; x < 4; x++) {
                    int sx = bx * 4 + x; if (sx >= w) sx = w - 1;
                    t[y * 4 + x] = px[(size_t)sy * (size_t)w + (size_t)sx];
                }
            }
            uint8_t* o = out + ((size_t)by * (size_t)blocksW + (size_t)bx) * (size_t)bs;
            if (dxt5) { encode_alpha(t, o); encode_colour(t, o + 8); keep_clear_texels_black(t, o + 8); }
            else encode_colour(t, o);
        }
    }
}

// decodes the top-left w x h texels (used if the GPU refuses a compressed upload, and by the tests)
inline void decode(const uint8_t* blocks, int blocksW, bool dxt5, int w, int h, uint32_t* out)
{
    const int bs = block_bytes(dxt5);
    for (int by = 0; by * 4 < h; by++) {
        for (int bx = 0; bx * 4 < w; bx++) {
            const uint8_t* b = blocks + ((size_t)by * (size_t)blocksW + (size_t)bx) * (size_t)bs;
            int alpha[8]; uint64_t abits = 0;
            if (dxt5) {
                alpha_palette(b[0], b[1], alpha);
                for (int k = 0; k < 6; k++) abits |= (uint64_t)b[2 + k] << (8 * k);
                b += 8;
            }
            uint16_t c0 = (uint16_t)(b[0] | (b[1] << 8)), c1 = (uint16_t)(b[2] | (b[3] << 8));
            int pal[4][3];
            palette4(c0, c1, pal);
            if (!dxt5 && c0 <= c1) for (int k = 0; k < 3; k++) { pal[2][k] = (pal[0][k] + pal[1][k]) / 2; pal[3][k] = 0; }
            uint32_t bits = (uint32_t)b[4] | ((uint32_t)b[5] << 8) | ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
            for (int y = 0; y < 4 && by * 4 + y < h; y++) {
                for (int x = 0; x < 4 && bx * 4 + x < w; x++) {
                    int i = y * 4 + x, p = (int)((bits >> (2 * i)) & 3);
                    int a = dxt5 ? alpha[(abits >> (3 * i)) & 7] : (c0 <= c1 && p == 3 ? 0 : 255);
                    out[(size_t)(by * 4 + y) * (size_t)w + (size_t)(bx * 4 + x)] = (uint32_t)pal[p][0] | ((uint32_t)pal[p][1] << 8) | ((uint32_t)pal[p][2] << 16) | ((uint32_t)a << 24);
                }
            }
        }
    }
}

}   // namespace bookworm_dxt
