#pragma once

#include "Simulation.hpp"
#include "Views.hpp"
#include "WorldPixels.hpp"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

inline void drawPhotonsAndTrails(const sim::Simulation& simulation, const PixelWindow& window,
                                 const Camera2D& camera, View currentView, bool showInfrared,
                                 Texture2D blackbodyAura) {
    // Energy-prioritized photon renderer:
    // - Always draws every on-screen non-IR photon in Normal view and every on-screen
    //   photon in Temperature view (at close/medium zoom, zero dropping/flickering).
    // - When zoomed out with huge on-screen counts, biases towards highest-energy (UV+) first.
    // - Trails in Temperature view always prioritize highest-energy (shortest wavelength) photons.
    // - Uses textured aura quads (2 tris) instead of DrawCircleGradient (36 tris) for glows.
    const auto& photons=simulation.photons();
    if(!photons.empty()) {
        const bool showTrails = (currentView==View::Temperature);
        const bool showingIR = showInfrared || showTrails;
        const bool zoomedFarOut = (camera.zoom < 0.5f);
        // 0.37.6 Cull sub-pixel non-UV photons when zoomed out enough that they only flicker on some frames!
        const bool skipNonUV = showTrails ? (camera.zoom < 0.25f) : (camera.zoom < 0.55f);
        const bool ultraFarOut = (camera.zoom < 0.125f);
        const float left=float(window.left), top=float(window.top);
        const float right=left+float(window.width*window.stride);
        const float bottom=top+float(window.height*window.stride);
        const float trailMargin = std::max(260.f, float(simulation.settings().photonSpeed) * 125.f);

        static std::vector<std::uint32_t> uvOnScreen, visOnScreen, irOnScreen;
        static std::array<std::vector<std::uint32_t>, 4> trailBuckets;
        uvOnScreen.clear();
        visOnScreen.clear();
        irOnScreen.clear();
        if (showTrails && !ultraFarOut) {
            for (auto& b : trailBuckets) b.clear();
        }

        // Single linear viewport-culling pass over photons_:
        // NEVER stride away UV+/X-ray/gamma photons or Neutrons so distant radiation wavefronts
        // are always 100% visible; only stride dense non-UV storms using STABLE p.id with
        // hysteresis on nonUvStride so fluctuating photon counts never chatter across thresholds!
        const std::size_t nPh = photons.size();
        static std::uint32_t nonUvStride = 1U;
        if (nonUvStride == 1U) {
            if (nPh > 85000U) nonUvStride = 4U;
            else if (nPh > 28000U) nonUvStride = 2U;
        } else if (nonUvStride == 2U) {
            if (nPh > 85000U) nonUvStride = 4U;
            else if (nPh < 20000U) nonUvStride = 1U;
        } else {
            if (nPh < 20000U) nonUvStride = 1U;
            else if (nPh < 65000U) nonUvStride = 2U;
        }
        const std::uint32_t nonUvMask = nonUvStride - 1U;
        for (std::size_t i = 0; i < nPh; ++i) {
            const auto& p = photons[i];
            const float wl = p.wavelength;
            const bool isHighEnergy = p.isNeutron || wl < 380.f;
            if (!isHighEnergy) {
                if (skipNonUV) continue;
                if (nonUvMask != 0U && (((p.id * 2654435761U) >> 16) & nonUvMask) != 0U) continue;
            }
            const bool isIR = (!p.isNeutron && wl >= 780.f);
            if (isIR && !showingIR) continue;
            const bool inView = (p.x >= left - 4.f && p.y >= top - 4.f && p.x <= right + 4.f && p.y <= bottom + 4.f);
            if (inView) {
                if (p.isNeutron || wl < 380.f) uvOnScreen.push_back(static_cast<std::uint32_t>(i));
                else if (!isIR) visOnScreen.push_back(static_cast<std::uint32_t>(i));
                else irOnScreen.push_back(static_cast<std::uint32_t>(i));
            }
            if (showTrails && !ultraFarOut &&
                p.x >= left - trailMargin && p.y >= top - trailMargin &&
                p.x <= right + trailMargin && p.y <= bottom + trailMargin) {
                const int b = (p.isNeutron || wl < 10.f) ? 0 : (wl < 380.f ? 1 : (wl < 780.f ? 2 : 3));
                trailBuckets[b].push_back(static_cast<std::uint32_t>(i));
            }
        }

        // 1. Trails in Temperature view: always draw highest-energy buckets first.
        if (showTrails && !ultraFarOut) {
            constexpr std::size_t MaxDrawnTrails = 1000;
            std::size_t remaining = MaxDrawnTrails;
            const double now = double(simulation.radiationTick());
            const double cutoff = std::max(0., now - 120.);
            const float lineThick = std::max(.35f, 1.f / camera.zoom);
            for (int b = 0; b < 4 && remaining > 0; ++b) {
                auto& bucket = trailBuckets[b];
                if (bucket.empty()) continue;
                if (bucket.size() > remaining) {
                    std::nth_element(bucket.begin(), bucket.begin() + remaining, bucket.end(),
                        [&](std::uint32_t a, std::uint32_t c) {
                            if (photons[a].wavelength != photons[c].wavelength)
                                return photons[a].wavelength < photons[c].wavelength;
                            return photons[a].id < photons[c].id;
                        });
                    bucket.resize(remaining);
                }
                for (std::uint32_t idx : bucket) {
                    const auto& photon = photons[idx];
                    const auto trailColor = Fade(photonColor(photon.wavelength), .34f);
                    auto previous = photon.trailStart;
                    auto segment = [&](sim::PhotonTrailPoint end) {
                        const double a = double(previous.tick), bTick = double(end.tick);
                        if (bTick >= cutoff && bTick > a) {
                            const float t = float(std::clamp((cutoff - a) / (bTick - a), 0., 1.));
                            const Vector2 from{previous.x + (end.x - previous.x) * t,
                                               previous.y + (end.y - previous.y) * t};
                            const Vector2 to{end.x, end.y};
                            if (std::max(from.x, to.x) >= left && std::min(from.x, to.x) <= right &&
                                std::max(from.y, to.y) >= top && std::min(from.y, to.y) <= bottom)
                                DrawLineEx(from, to, lineThick, trailColor);
                        }
                        previous = end;
                    };
                    if (photon.hasTrail) {
                        if (const auto* tr = simulation.photonTrail(photon.id))
                            for (const auto& point : *tr) segment(point);
                    }
                    segment({photon.x, photon.y, static_cast<std::uint32_t>(simulation.radiationTick() + 1)});
                }
                remaining -= bucket.size();
            }
        }

        // 2. Photon pixels + fast textured aura glows, split into two texture-batched passes
        // so GPU never flushes/rebinds textures per photon (turns up to 8,000 draw calls into 2!).
        auto photonHash16 = [](std::uint32_t id) -> std::uint32_t {
            return (id * 2654435761U) >> 16;
        };
        const Rectangle auraSrc{0.f, 0.f, float(blackbodyAura.width), float(blackbodyAura.height)};
        const std::size_t totalOnScreen = uvOnScreen.size() + visOnScreen.size() + irOnScreen.size();
        static float smoothOnScreen = 0.0f;
        smoothOnScreen = (smoothOnScreen <= 0.0f) ? float(totalOnScreen)
            : (smoothOnScreen * 0.90f + float(totalOnScreen) * 0.10f);
        const bool showRadGlow = (currentView == View::Normal || currentView == View::Temperature);
        static bool softGlowActive = true;
        if (softGlowActive && smoothOnScreen > 2800.f) softGlowActive = false;
        else if (!softGlowActive && smoothOnScreen < 2200.f) softGlowActive = true;
        const bool softGlow = showRadGlow && (camera.zoom >= 1.f) && softGlowActive;
        static int maxUvGlows = 512;
        if (maxUvGlows == 512) {
            if (smoothOnScreen > 28000.f) maxUvGlows = 128;
            else if (smoothOnScreen > 6000.f) maxUvGlows = 256;
        } else if (maxUvGlows == 256) {
            if (smoothOnScreen > 28000.f) maxUvGlows = 128;
            else if (smoothOnScreen < 4000.f) maxUvGlows = 512;
        } else {
            if (smoothOnScreen < 4000.f) maxUvGlows = 512;
            else if (smoothOnScreen < 20000.f) maxUvGlows = 256;
        }
        const float pixSize = ultraFarOut ? std::max(1.f, 1.f / camera.zoom) : 1.f;

        // Pass A: Draw ALL photon aura glows consecutively (single blackbodyAura texture batch!).
        if (showRadGlow && !ultraFarOut) {
            if (!uvOnScreen.empty()) {
                const std::uint32_t uvGlowThresh = (int(uvOnScreen.size()) > maxUvGlows)
                    ? static_cast<std::uint32_t>(std::max<std::size_t>(1U, (std::size_t(maxUvGlows) * 65536U) / uvOnScreen.size()))
                    : 65536U;
                int uvGlows = 0;
                for (std::uint32_t idx : uvOnScreen) {
                    if (uvGlows >= maxUvGlows) break;
                    const auto& photon = photons[idx];
                    if (uvGlowThresh < 65536U && photonHash16(photon.id ^ 0x9e3779b9U) >= uvGlowThresh) continue;
                    const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                    DrawTexturePro(blackbodyAura, auraSrc,
                                   {photon.x - 8.f, photon.y - 8.f, 16.f, 16.f}, {0, 0}, 0, Fade(color, .80f));
                    ++uvGlows;
                }
            }
            if (softGlow) {
                auto drawSoftTier = [&](const std::vector<std::uint32_t>& tier) {
                    for (std::uint32_t idx : tier) {
                        const auto& photon = photons[idx];
                        const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                        DrawTexturePro(blackbodyAura, auraSrc,
                                       {photon.x - 3.f, photon.y - 3.f, 6.f, 6.f}, {0, 0}, 0, Fade(color, .42f));
                    }
                };
                if (!skipNonUV) {
                    drawSoftTier(visOnScreen);
                    if (showingIR) drawSoftTier(irOnScreen);
                }
            }
        }

        // Pass B: Draw ALL photon core pixels consecutively (single white-texture batch, capped for high FPS!).
        std::size_t budget = zoomedFarOut ? 3500U : 9000U;
        auto drawCoreTier = [&](const std::vector<std::uint32_t>& tier) {
            if (tier.empty() || budget == 0) return;
            const std::uint32_t thresh = (tier.size() <= budget)
                ? 65536U
                : static_cast<std::uint32_t>(std::max<std::size_t>(1U, (budget * 65536U) / tier.size()));
            std::size_t drawn = 0;
            for (std::uint32_t idx : tier) {
                const auto& photon = photons[idx];
                if (thresh < 65536U && photonHash16(photon.id) >= thresh) continue;
                const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                if (ultraFarOut) {
                    DrawRectangleV({photon.x, photon.y}, {pixSize, pixSize}, Fade(color, .88f));
                } else {
                    DrawRectangle(int(photon.x), int(photon.y), 1, 1, Fade(color, .88f));
                }
                ++drawn;
            }
            budget = (drawn >= budget) ? 0U : (budget - drawn);
        };
        drawCoreTier(uvOnScreen);
        if (!skipNonUV) {
            drawCoreTier(visOnScreen);
            if (showingIR) drawCoreTier(irOnScreen);
        }
    }
}
