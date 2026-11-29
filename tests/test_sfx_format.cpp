#include "sfx_format.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

uint32_t crc32(const uint8_t *data, size_t len) {
  uint32_t c = 0xFFFFFFFFU;
  for (size_t i = 0; i < len; ++i) {
    c ^= data[i];
    for (unsigned b = 0; b < 8; ++b) {
      c = (c >> 1) ^ ((c & 1U) ? 0xEDB88320U : 0U);
    }
  }
  return c ^ 0xFFFFFFFFU;
}

void testHeaderAndAdpcmRoundTrip() {
  constexpr size_t kSamples = 1601U;
  std::vector<int16_t> original(kSamples);
  for (size_t i = 0; i < kSamples; ++i) {
    const double t = static_cast<double>(i) / 16000.0;
    original[i] = static_cast<int16_t>(std::sin(2.0 * 3.14159265 * 660.0 * t) * 18000.0);
  }

  BadgeSfx::ImaAdpcmEncoder enc;
  enc.reset(original[0], 0);
  const size_t payloadBytes = (kSamples - 1U + 1U) / 2U;
  std::vector<uint8_t> payload(payloadBytes, 0);
  for (size_t i = 1; i < kSamples; ++i) {
    const uint8_t nib = enc.encodeSample(original[i]);
    const size_t idx = i - 1U;
    if ((idx & 1U) == 0U) payload[idx / 2U] |= nib;
    else payload[idx / 2U] |= static_cast<uint8_t>(nib << 4);
  }

  BadgeSfx::Header h;
  h.codec = BadgeSfx::Codec::ImaAdpcm;
  h.sampleRate = 16000U;
  h.sampleCount = static_cast<uint32_t>(kSamples);
  h.payloadBytes = static_cast<uint32_t>(payloadBytes);
  h.payloadCrc32 = crc32(payload.data(), payload.size());
  h.initialPredictor = original[0];
  h.initialStepIndex = 0;

  uint8_t hdrBytes[BadgeSfx::kHeaderBytes] = {};
  BadgeSfx::encodeHeader(h, hdrBytes);

  BadgeSfx::Header parsed;
  assert(BadgeSfx::parseHeader(hdrBytes, sizeof(hdrBytes), sizeof(hdrBytes) + payloadBytes, parsed));
  assert(parsed.codec == BadgeSfx::Codec::ImaAdpcm);
  assert(parsed.sampleRate == 16000U);
  assert(parsed.sampleCount == kSamples);
  assert(parsed.payloadCrc32 == h.payloadCrc32);

  // Reject truncated, oversized, or bad step index headers.
  assert(!BadgeSfx::parseHeader(hdrBytes, sizeof(hdrBytes), sizeof(hdrBytes) + payloadBytes - 1U, parsed));
  hdrBytes[22] = 95U;
  assert(!BadgeSfx::parseHeader(hdrBytes, sizeof(hdrBytes), sizeof(hdrBytes) + payloadBytes, parsed));

  // Verify decoded signal stays closely correlated to original sine wave.
  BadgeSfx::ImaAdpcmDecoder dec;
  dec.reset(parsed.initialPredictor, parsed.initialStepIndex);
  double errSq = 0.0;
  double sigSq = 0.0;
  for (size_t i = 1; i < kSamples; ++i) {
    const size_t idx = i - 1U;
    const uint8_t byte = payload[idx / 2U];
    const uint8_t nib = (idx & 1U) == 0U ? (byte & 0x0FU) : (byte >> 4);
    const int16_t decoded = dec.decodeNibble(nib);
    const double diff = static_cast<double>(decoded) - static_cast<double>(original[i]);
    errSq += diff * diff;
    sigSq += static_cast<double>(original[i]) * static_cast<double>(original[i]);
  }
  const double snrDb = 10.0 * std::log10(sigSq / (errSq + 1.0));
  assert(snrDb > 22.0);
}

void testSlotNamesAndBindings() {
  uint8_t slot = 99;
  assert(BadgeSfx::sfxSlotName("/sfx0.bsfx", slot) && slot == 0);
  assert(BadgeSfx::sfxSlotName("sfx15.bsfx", slot) && slot == 15);
  assert(!BadgeSfx::sfxSlotName("/sfx16.bsfx", slot));
  assert(!BadgeSfx::sfxSlotName("/sfx01.bsfx", slot));
  assert(!BadgeSfx::sfxSlotName("/slot0.jpg", slot));

  BadgeSfx::SoundBindings bindings;
  bindings.defaultSlot = 0;
  bindings.tierSlots[0] = 1;
  bindings.tierSlots[2] = 5;
  bindings.gameSlots[1] = 2; // Arknights -> slot 2

  const uint16_t occupied = (1U << 0) | (1U << 1) | (1U << 2) | (1U << 5);

  // Lv.1 Arknights prefers specific game slot 2 over tier1 slot 1.
  BadgeRadar::MatchResult m1;
  m1.tier = BadgeRadar::MatchTier::Signal;
  m1.primaryGameBit = 1;
  assert(BadgeSfx::resolveSoundSlot(m1, bindings, occupied) == 2);

  // Lv.1 Genshin (unbound game) falls back to tier1 slot 1.
  m1.primaryGameBit = 0;
  assert(BadgeSfx::resolveSoundSlot(m1, bindings, occupied) == 1);

  // Lv.3 Soulmate prefers tier3 easter egg slot 5 even when Arknights game slot is bound.
  BadgeRadar::MatchResult m3;
  m3.tier = BadgeRadar::MatchTier::Soulmate;
  m3.primaryGameBit = 1;
  assert(BadgeSfx::resolveSoundSlot(m3, bindings, occupied) == 5);

  // Deleted slot 5 falls cleanly through to Arknights game slot 2.
  assert(BadgeSfx::resolveSoundSlot(m3, bindings, occupied & ~(1U << 5)) == 2);

  // Empty occupied mask falls cleanly through to built-in chime (-1).
  assert(BadgeSfx::resolveSoundSlot(m3, bindings, 0U) == -1);
}

void testSynthChimes() {
  for (BadgeRadar::MatchTier tier : {BadgeRadar::MatchTier::Signal,
                                     BadgeRadar::MatchTier::Resonance,
                                     BadgeRadar::MatchTier::Soulmate}) {
    BadgeSfx::SynthChime chime;
    chime.start(tier);
    int16_t buf[256];
    uint32_t count = 0;
    int32_t peak = 0;
    while (!chime.done()) {
      const size_t n = chime.render(buf, 256);
      assert(n > 0);
      for (size_t i = 0; i < n; ++i) {
        const int32_t a = buf[i] < 0 ? -buf[i] : buf[i];
        if (a > peak) peak = a;
      }
      count += static_cast<uint32_t>(n);
    }
    assert(count == chime.totalSamples());
    assert(peak > 5000 && peak <= 28000);
  }
}

}  // namespace

int main() {
  testHeaderAndAdpcmRoundTrip();
  testSlotNamesAndBindings();
  testSynthChimes();
  std::cout << "sfx format and chime tests passed\n";
  return 0;
}
