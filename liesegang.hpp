#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Periodic precipitation (Liesegang rings), reduced model. A diffusing front
// sets how far the pattern has spread, and the bands follow the empirical
// spacing law r(n+1) = r(n) * (1 + p). Each band's width grows with its radius,
// its intensity fades outward and it fades in as the front reaches it. The gel
// wobbles the bands. No precipitation chemistry is solved.
struct Liesegang {
    int width, height;
    unsigned seed = 42;
    float fps = 30;
    float spacing = .11f;     // p in the spacing law
    float speed = .05f;       // front growth, in short sides squared per second
    float drop = .035f;       // initial drop radius, relative to the short side
    float decay = .55f;       // how quickly bands fade with radius
    float wobble = .02f;      // relative band displacement
    float secondary = .35f;   // strength of the thin rings between the main ones

    static uint32_t hash(uint32_t x){
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        return x ^ (x >> 16);
    }
    static float random(uint32_t x){ return hash(x) / 4294967296.f; }
    static float smooth(float t){
        t = std::clamp(t, 0.f, 1.f);
        return t * t * (3 - 2 * t);
    }
    // Smooth value noise in [-1, 1].
    static float noise(float x, float y, unsigned s){
        float fx = std::floor(x), fy = std::floor(y);
        auto ix = int(fx), iy = int(fy);
        float tx = smooth(x - fx), ty = smooth(y - fy);
        auto at = [&](int i, int j){
            return random(uint32_t(i) * 0x9e3779b1u ^ uint32_t(j) * 0x85ebca6bu ^ s * 0xc2b2ae35u);
        };
        float a = at(ix, iy), b = at(ix + 1, iy);
        float c = at(ix, iy + 1), d = at(ix + 1, iy + 1);
        float top = a + (b - a) * tx, bottom = c + (d - c) * tx;
        return 2.f * (top + (bottom - top) * ty) - 1.f;
    }

    std::vector<RGBA> render(int frame) const {
        if(frame < 0) throw std::invalid_argument("negative frame");
        const int w = width, h = height;
        const float side = float(std::min(w, h));
        const float seconds = frame / std::max(fps, 1.f);
        const float r0 = std::max(1.f, drop * side);
        // The front spreads diffusively from the drop.
        const float front = std::sqrt(r0 * r0 + 4.f * speed * side * side * seconds);
        const float logSpacing = std::log(1.f + spacing);
        const float outer = std::log(std::max(front, r0) / r0) / logSpacing;
        const float cx = .5f * w, cy = .5f * h;
        std::vector<RGBA> pixels(size_t(w) * h);
        for(int y = 0; y < h; ++y){
            for(int x = 0; x < w; ++x){
                float dx = x + .5f - cx, dy = y + .5f - cy;
                float r = std::sqrt(dx * dx + dy * dy);
                float nx = dx / side, ny = dy / side;
                // Smooth gel distortion shared by every band.
                float warp = .6f * noise(nx * 5.f + 11.f, ny * 5.f - 4.f, seed)
                           + .4f * noise(nx * 13.f - 7.f, ny * 13.f + 3.f, seed + 1);
                float re = r * (1.f + wobble * warp);
                float intensity = 0;
                float tone = .5f;
                if(re > r0){
                    float n = std::log(re / r0) / logSpacing;
                    float band = std::floor(n);
                    float f = n - band;
                    // Each band wobbles on its own with a three-lobe wave.
                    float phase = 6.2831853f * random(uint32_t(band) * 747796405u + seed);
                    float c = r > 0 ? dx / r : 1.f, s = r > 0 ? dy / r : 0.f;
                    float cos3 = 4 * c * c * c - 3 * c;
                    float sin3 = 3 * s - 4 * s * s * s;
                    float lobe = cos3 * std::cos(phase) + sin3 * std::sin(phase);
                    float offset = .18f * wobble * lobe;
                    // Distance to the band centre in band units.
                    float d = std::min(f, 1.f - f) - offset;
                    constexpr float sigma = .16f;
                    // Fade in as the front passes: a fresh band is broad and
                    // diffuse, an aged one has sharpened.
                    float age = smooth((outer - n) * 2.5f);
                    float width = sigma * (1.25f - .25f * age);
                    float q = std::abs(d) / width;
                    // A flat-topped, sharp-edged band rather than a soft
                    // Gaussian, as the precipitate aggregates.
                    float profile = std::exp(-q * q * q * q);
                    // A thinner ring condenses halfway between the main bands,
                    // only after the front has passed that point.
                    float ds = f - .5f;
                    float sub = secondary * std::exp(-(ds * ds) / (2 * .05f * .05f))
                              * smooth((outer - n - .5f) * 2.f);
                    float falloff = std::exp(-re / (side * decay));
                    // The gel traps the precipitate unevenly: some arcs of a
                    // band are missing, and the band is stronger in places.
                    float mottle = (noise(nx * 26.f, ny * 26.f, seed + 2) + 1.f) * .5f;
                    float patch = smooth(mottle * 1.6f - .45f);
                    float angular = .75f + .25f * lobe;
                    tone = random(uint32_t(band) * 2246822519u + seed + 5);
                    intensity = std::max(profile, sub) * age * falloff * patch * angular;
                }
                // The original drop and the advancing front glow faintly.
                float core = std::exp(-(r * r) / (r0 * r0 * 1.7f));
                float edge = std::exp(-((r - front) * (r - front)) / (2.f * 9.f * side * .01f))
                           * .12f;
                float a = std::clamp(.85f * intensity + core + edge, 0.f, 1.f);
                // Warm precipitate: darker rust in thin bands, gold where
                // they pile up. Bands differ slightly in tone.
                float warm = std::clamp(intensity + core, 0.f, 1.f);
                RGBA p{a * (.58f + .42f * warm),
                       a * (.30f + .46f * warm) * (.85f + .30f * tone),
                       a * (.12f + .30f * warm), a};
                pixels[size_t(y) * w + x] = p;
            }
        }
        return pixels;
    }
};
}
