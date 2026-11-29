#include "radar_graphics.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int W = BadgeRadar::kPanelWidth;
constexpr int H = BadgeRadar::kPanelHeight;

void assertOutsideCircleBlack(const std::vector<uint16_t> &pixels) {
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      const double dx = static_cast<double>(x) - 232.5;
      const double dy = static_cast<double>(y) - 232.5;
      if (dx * dx + dy * dy > 233.5 * 233.5) {
        assert(pixels[static_cast<size_t>(y) * W + x] == 0);
      }
    }
  }
}

void writePpm(const std::string &path, const std::vector<uint16_t> &pixels) {
  std::ofstream out(path, std::ios::binary);
  out << "P6\n" << W << " " << H << "\n255\n";
  std::vector<uint8_t> rgb(static_cast<size_t>(W) * H * 3U);
  for (size_t i = 0; i < pixels.size(); ++i) {
    const uint16_t p = pixels[i];
    const uint8_t r5 = static_cast<uint8_t>((p >> 11) & 0x1FU);
    const uint8_t g6 = static_cast<uint8_t>((p >> 5) & 0x3FU);
    const uint8_t b5 = static_cast<uint8_t>(p & 0x1FU);
    rgb[i * 3 + 0] = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
    rgb[i * 3 + 1] = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
    rgb[i * 3 + 2] = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
  }
  out.write(reinterpret_cast<const char *>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
}

// Synthetic anime-gradient circular artwork backdrop for realistic visual inspection.
void makeSampleArtwork(std::vector<uint16_t> &art) {
  art.assign(static_cast<size_t>(W) * H, 0);
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      const double dx = static_cast<double>(x) - 232.5;
      const double dy = static_cast<double>(y) - 232.5;
      if (dx * dx + dy * dy > 233.0 * 233.0) continue;
      // Soft twilight sky + bright upper character aura gradient.
      const double t = static_cast<double>(y) / H;
      const double glow = std::exp(-((x - 233.0) * (x - 233.0) + (y - 165.0) * (y - 165.0)) / (115.0 * 115.0));
      int r = static_cast<int>(28 + 38 * (1.0 - t) + 175 * glow);
      int g = static_cast<int>(44 + 78 * (1.0 - t) + 145 * glow);
      int b = static_cast<int>(82 + 102 * (1.0 - t) + 120 * glow);
      if (r > 255) r = 255;
      if (g > 255) g = 255;
      if (b > 255) b = 255;
      art[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(
          ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }
  }
}

}  // namespace

int main(int argc, char **argv) {
  const std::string dumpDir = (argc > 1 && argv[1] && *argv[1]) ? std::string(argv[1]) : "";

  std::vector<uint16_t> base;
  makeSampleArtwork(base);
  const std::vector<uint16_t> baseCopy = base;
  std::vector<uint16_t> out(static_cast<size_t>(W) * H, 0xFFFF);

  // 1. Test Lv.3 Soul Sync overlay (Arknights + Endfield + Custom Tag).
  BadgeRadar::Profile local;
  local.gameMask = 0x0FULL;
  local.customTags[0] = BadgeRadar::hashCustomTag("Amiya");

  BadgeRadar::PeerBeacon peer3;
  peer3.hasAdv = true;
  peer3.hasScanResponse = true;
  peer3.rollingId = 0xA1B2C3D4U;
  peer3.gameMask = (1ULL << 1) | (1ULL << 3) | (1ULL << 0);
  peer3.customTags[0] = BadgeRadar::hashCustomTag("amiya");
  std::strcpy(peer3.nickname, "Dr.Kaltsit");

  BadgeRadar::AlertEvent alert3;
  alert3.sequence = 7;
  alert3.rollingId = peer3.rollingId;
  alert3.match = BadgeRadar::evaluateMatch(local, peer3);
  alert3.rssi = -52;
  alert3.proximity = BadgeRadar::classifyProximity(alert3.rssi);
  std::strcpy(alert3.nickname, peer3.nickname);

  BadgeRadar::renderEncounterOverlay(base.data(), out.data(), alert3, BadgeRadar::AlertMode::Full, 420U);
  assert(base == baseCopy); // Base artwork must never be mutated.
  assertOutsideCircleBlack(out);
  if (!dumpDir.empty()) writePpm(dumpDir + "/alert_lv3.ppm", out);

  // 2. Test Lv.1 Rim-only mode (Genshin).
  BadgeRadar::PeerBeacon peer1;
  peer1.hasAdv = true;
  peer1.rollingId = 0x33445566U;
  peer1.gameMask = (1ULL << 0);
  BadgeRadar::AlertEvent alert1;
  alert1.sequence = 2;
  alert1.rollingId = peer1.rollingId;
  alert1.match = BadgeRadar::evaluateMatch(local, peer1);
  alert1.rssi = -68;
  alert1.proximity = BadgeRadar::classifyProximity(alert1.rssi);
  std::strcpy(alert1.nickname, "Traveler");

  BadgeRadar::renderEncounterOverlay(base.data(), out.data(), alert1, BadgeRadar::AlertMode::Rim, 650U);
  assertOutsideCircleBlack(out);
  if (!dumpDir.empty()) writePpm(dumpDir + "/alert_rim.ppm", out);

  // 3. Test Standby Rim indicator.
  out = base;
  BadgeRadar::renderStandbyRim(out.data(), 1200U, BadgeRadar::kPresetGames[1].primaryColor, 1U);
  assertOutsideCircleBlack(out);

  // 4. Test Live Tactical Radar Scope with 3 matched peers.
  BadgeRadar::LivePeerTrack tracks[3] = {};
  tracks[0].occupied = true;
  tracks[0].rollingId = 0x1111U;
  tracks[0].primaryGameBit = 1;
  tracks[0].matchPercent = 96;
  tracks[0].tier = BadgeRadar::MatchTier::Soulmate;
  tracks[0].rssi = -50;
  tracks[0].accentColor565 = BadgeRadar::kPresetGames[1].primaryColor;
  tracks[0].secondaryColor565 = BadgeRadar::kPresetGames[1].secondaryColor;
  tracks[0].angleDeg = 42;
  std::strcpy(tracks[0].nickname, "Dr.Amiya");

  tracks[1].occupied = true;
  tracks[1].rollingId = 0x2222U;
  tracks[1].primaryGameBit = 0;
  tracks[1].matchPercent = 72;
  tracks[1].tier = BadgeRadar::MatchTier::Resonance;
  tracks[1].rssi = -67;
  tracks[1].accentColor565 = BadgeRadar::kPresetGames[0].primaryColor;
  tracks[1].secondaryColor565 = BadgeRadar::kPresetGames[0].secondaryColor;
  tracks[1].angleDeg = 158;
  std::strcpy(tracks[1].nickname, "FurinaFan");

  tracks[2].occupied = true;
  tracks[2].rollingId = 0x3333U;
  tracks[2].primaryGameBit = 2;
  tracks[2].matchPercent = 54;
  tracks[2].tier = BadgeRadar::MatchTier::Signal;
  tracks[2].rssi = -81;
  tracks[2].accentColor565 = BadgeRadar::kPresetGames[2].primaryColor;
  tracks[2].secondaryColor565 = BadgeRadar::kPresetGames[2].secondaryColor;
  tracks[2].angleDeg = 278;
  std::strcpy(tracks[2].nickname, "Rover");

  BadgeRadar::renderRadarScope(out.data(), 1180U, local, tracks, 3U, 7U);
  assertOutsideCircleBlack(out);
  if (!dumpDir.empty()) writePpm(dumpDir + "/radar_scope.ppm", out);

  // 5. Test menu glass primitives.
  BadgeRadar::renderMenuBackdrop(out.data(), BadgeRadar::kPresetGames[1].primaryColor);
  BadgeRadar::renderGlassButton(out.data(), 93, 108, 280, 44, 0x10C5, 0x3EDF, true);
  assertOutsideCircleBlack(out);
  if (!dumpDir.empty()) writePpm(dumpDir + "/menu_glass.ppm", out);

  std::cout << "radar graphics tests passed\n";
  return 0;
}
