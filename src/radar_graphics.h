#pragma once

#include <stddef.h>
#include <stdint.h>
#include "radar_matcher.h"

namespace BadgeRadar {

constexpr int kPanelWidth = 466;
constexpr int kPanelHeight = 466;
constexpr uint32_t kAlertDurationMs = 6000U;

// RGB565 compositing utilities exposed for menu polish and unit tests.
uint16_t blend565(uint16_t bg, uint16_t fg, uint8_t alpha);
uint16_t addGlow565(uint16_t bg, uint16_t glow, uint8_t intensity);

// Draw a subtle ambient rim arc along the outer circular glass edge while displaying pictures.
void renderStandbyRim(uint16_t *pixels, uint32_t nowMs, uint16_t accentColor,
                      size_t nearbyCount);

// Composite a full or rim-only encounter alert onto outputPixels without mutating basePixels.
// basePixels may be nullptr (falls back to deep obsidian circular backdrop).
void renderEncounterOverlay(const uint16_t *basePixels, uint16_t *outputPixels,
                            const AlertEvent &alert, AlertMode mode,
                            uint32_t elapsedMs, uint32_t durationMs = kAlertDurationMs);

// Render the full-screen live circular tactical radar scope onto outputPixels.
void renderRadarScope(uint16_t *outputPixels, uint32_t nowMs, const Profile &profile,
                      const LivePeerTrack *tracks, size_t trackCount,
                      uint32_t totalEncounters);

// Render a refined elevated frosted-glass menu button and bezel onto an RGB565 frame.
void renderMenuBackdrop(uint16_t *pixels, uint16_t accentColor);
void renderGlassButton(uint16_t *pixels, int x, int y, int width, int height,
                       uint16_t fillColor, uint16_t borderColor, bool activeAccent);

}  // namespace BadgeRadar
