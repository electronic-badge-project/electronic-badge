#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "radar_matcher.h"

namespace BadgeSfx {

constexpr uint8_t kMagic[4] = {'B', 'S', 'F', 'X'};
constexpr uint8_t kFormatVersion = 1U;
constexpr size_t kHeaderBytes = 24U;
constexpr size_t kMaxSlots = 16U;
constexpr uint16_t kStandardSampleRate = 16000U;
constexpr uint32_t kMaxSamples = 16000U * 8U; // Max 8 seconds @ 16 kHz
constexpr uint32_t kMaxFileBytes = 131072U;   // 128 KiB max per clip (holds ~16s ADPCM or 4s PCM16)

enum class Codec : uint8_t {
  ImaAdpcm = 1,
  Pcm16Le = 2,
};

struct Header {
  uint8_t version = kFormatVersion;
  Codec codec = Codec::ImaAdpcm;
  uint16_t sampleRate = kStandardSampleRate;
  uint32_t sampleCount = 0;
  uint32_t payloadBytes = 0;
  uint32_t payloadCrc32 = 0;
  int16_t initialPredictor = 0;
  uint8_t initialStepIndex = 0;
};

struct SoundBindings {
  int8_t defaultSlot = -1; // -1 = built-in synthesized chime
  int8_t tierSlots[3] = {-1, -1, -1}; // index 0=Lv1, 1=Lv2, 2=Lv3
  int8_t gameSlots[BadgeRadar::kPresetGameCount] = {
      -1, -1, -1, -1, -1, -1, -1, -1,
      -1, -1, -1, -1, -1, -1, -1, -1,
      -1, -1, -1, -1, -1, -1, -1, -1};
};

inline uint16_t readLe16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readLe32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline void writeLe16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

inline void writeLe32(uint8_t *p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFU);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

inline bool validSampleRate(uint16_t sr) {
  return sr == 8000U || sr == 16000U || sr == 22050U || sr == 24000U;
}

inline void encodeHeader(const Header &h, uint8_t out[kHeaderBytes]) {
  memset(out, 0, kHeaderBytes);
  memcpy(out, kMagic, 4);
  out[4] = h.version;
  out[5] = static_cast<uint8_t>(h.codec);
  writeLe16(out + 6, h.sampleRate);
  writeLe32(out + 8, h.sampleCount);
  writeLe32(out + 12, h.payloadBytes);
  writeLe32(out + 16, h.payloadCrc32);
  writeLe16(out + 20, static_cast<uint16_t>(h.initialPredictor));
  out[22] = h.initialStepIndex;
  out[23] = 0U;
}

inline bool parseHeader(const uint8_t *bytes, size_t available, size_t totalFileBytes, Header &out) {
  if (!bytes || available < kHeaderBytes || totalFileBytes < kHeaderBytes || totalFileBytes > kMaxFileBytes) {
    return false;
  }
  if (memcmp(bytes, kMagic, 4) != 0) return false;
  if (bytes[4] != kFormatVersion) return false;
  const uint8_t codecVal = bytes[5];
  if (codecVal != static_cast<uint8_t>(Codec::ImaAdpcm) &&
      codecVal != static_cast<uint8_t>(Codec::Pcm16Le)) {
    return false;
  }
  const uint16_t sr = readLe16(bytes + 6);
  const uint32_t sampleCount = readLe32(bytes + 8);
  const uint32_t payloadBytes = readLe32(bytes + 12);
  const uint32_t payloadCrc = readLe32(bytes + 16);
  const int16_t predictor = static_cast<int16_t>(readLe16(bytes + 20));
  const uint8_t stepIndex = bytes[22];

  if (!validSampleRate(sr)) return false;
  if (sampleCount == 0 || sampleCount > kMaxSamples) return false;
  if (kHeaderBytes + payloadBytes != totalFileBytes) return false;

  if (codecVal == static_cast<uint8_t>(Codec::ImaAdpcm)) {
    if (stepIndex > 88U) return false;
    // First sample is initialPredictor; remaining (sampleCount - 1) samples take 4 bits each.
    const uint32_t neededBytes = sampleCount > 1U ? (sampleCount - 1U + 1U) / 2U : 0U;
    if (payloadBytes < neededBytes) return false;
  } else {
    if (payloadBytes != sampleCount * 2U) return false;
  }

  out.version = kFormatVersion;
  out.codec = static_cast<Codec>(codecVal);
  out.sampleRate = sr;
  out.sampleCount = sampleCount;
  out.payloadBytes = payloadBytes;
  out.payloadCrc32 = payloadCrc;
  out.initialPredictor = predictor;
  out.initialStepIndex = stepIndex;
  return true;
}

inline bool sfxSlotName(const char *name, uint8_t &slot) {
  if (!name) return false;
  if (*name == '/') ++name;
  if (strncmp(name, "sfx", 3) != 0) return false;
  name += 3;
  const char *start = name;
  uint32_t val = 0;
  while (*name >= '0' && *name <= '9') {
    val = val * 10U + static_cast<uint32_t>(*name++ - '0');
    if (val >= kMaxSlots) return false;
  }
  if (name == start || (name - start > 1 && *start == '0') || strcmp(name, ".bsfx") != 0) return false;
  slot = static_cast<uint8_t>(val);
  return true;
}

// Intel/DVI IMA-ADPCM tables.
constexpr int8_t kImaIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

constexpr int16_t kImaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

class ImaAdpcmDecoder {
 public:
  void reset(int16_t predictor, uint8_t stepIndex) {
    predictor_ = predictor;
    stepIndex_ = stepIndex <= 88U ? stepIndex : 0;
  }

  int16_t decodeNibble(uint8_t nibble) {
    const int32_t step = kImaStepTable[stepIndex_];
    int32_t diff = step >> 3;
    if (nibble & 1U) diff += step >> 2;
    if (nibble & 2U) diff += step >> 1;
    if (nibble & 4U) diff += step;
    if (nibble & 8U) predictor_ -= diff;
    else predictor_ += diff;
    if (predictor_ > 32767) predictor_ = 32767;
    if (predictor_ < -32768) predictor_ = -32768;

    int32_t idx = static_cast<int32_t>(stepIndex_) + kImaIndexTable[nibble & 0x0FU];
    if (idx < 0) idx = 0;
    if (idx > 88) idx = 88;
    stepIndex_ = static_cast<uint8_t>(idx);
    return static_cast<int16_t>(predictor_);
  }

 private:
  int32_t predictor_ = 0;
  uint8_t stepIndex_ = 0;
};

class ImaAdpcmEncoder {
 public:
  void reset(int16_t predictor = 0, uint8_t stepIndex = 0) {
    predictor_ = predictor;
    stepIndex_ = stepIndex <= 88U ? stepIndex : 0;
  }

  uint8_t encodeSample(int16_t sample) {
    int32_t step = kImaStepTable[stepIndex_];
    int32_t diff = static_cast<int32_t>(sample) - predictor_;
    uint8_t nibble = 0;
    if (diff < 0) {
      nibble = 8U;
      diff = -diff;
    }
    int32_t delta = step >> 3;
    if (diff >= step) { nibble |= 4U; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nibble |= 2U; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nibble |= 1U; delta += step; }
    if (nibble & 8U) predictor_ -= delta;
    else predictor_ += delta;
    if (predictor_ > 32767) predictor_ = 32767;
    if (predictor_ < -32768) predictor_ = -32768;

    int32_t idx = static_cast<int32_t>(stepIndex_) + kImaIndexTable[nibble];
    if (idx < 0) idx = 0;
    if (idx > 88) idx = 88;
    stepIndex_ = static_cast<uint8_t>(idx);
    return nibble;
  }

 private:
  int32_t predictor_ = 0;
  uint8_t stepIndex_ = 0;
};

// Resolve which imported slot (0..15) to play for a match, or -1 for built-in chime.
inline int8_t resolveSoundSlot(const BadgeRadar::MatchResult &match,
                               const SoundBindings &bindings,
                               uint16_t occupiedSlotMask) {
  auto usable = [&](int8_t slot) -> int8_t {
    if (slot < 0 || slot >= static_cast<int8_t>(kMaxSlots)) return -1;
    return (occupiedSlotMask & (1U << static_cast<unsigned>(slot))) ? slot : -1;
  };
  const uint8_t tierIdx = static_cast<uint8_t>(match.tier);
  // Lv.3 soul-sync custom easter egg takes top priority when bound.
  if (match.tier == BadgeRadar::MatchTier::Soulmate) {
    if (const int8_t s = usable(bindings.tierSlots[2]); s >= 0) return s;
  }
  // Specific game sound override (e.g. Arknights / Genshin / WuWa / Endfield).
  if (match.primaryGameBit >= 0 && match.primaryGameBit < static_cast<int8_t>(BadgeRadar::kPresetGameCount)) {
    if (const int8_t s = usable(bindings.gameSlots[match.primaryGameBit]); s >= 0) return s;
  }
  // Tier-specific override (Lv.1 / Lv.2).
  if (tierIdx >= 1U && tierIdx <= 3U) {
    if (const int8_t s = usable(bindings.tierSlots[tierIdx - 1U]); s >= 0) return s;
  }
  // Global custom default override.
  if (const int8_t s = usable(bindings.defaultSlot); s >= 0) return s;
  return -1;
}

// Zero-asset musical crystalline bell synthesizer for built-in fallback radar chimes @ 16 kHz.
class SynthChime {
 public:
  void start(BadgeRadar::MatchTier tier) {
    tier_ = tier;
    sampleIndex_ = 0;
    totalSamples_ = tier == BadgeRadar::MatchTier::Soulmate ? 11200U // 700 ms
                  : tier == BadgeRadar::MatchTier::Resonance ? 7600U // 475 ms
                  : 4800U;                                           // 300 ms
  }

  bool done() const { return sampleIndex_ >= totalSamples_; }
  uint32_t totalSamples() const { return totalSamples_; }

  size_t render(int16_t *out, size_t maxSamples) {
    static constexpr float kSr = static_cast<float>(kStandardSampleRate);
    size_t written = 0;
    while (written < maxSamples && sampleIndex_ < totalSamples_) {
      const float t = static_cast<float>(sampleIndex_) / kSr;
      float mix = 0.0f;
      if (tier_ == BadgeRadar::MatchTier::Soulmate) {
        // Radiant E5 -> B5 -> E6 -> G#6 resonance chord cascade
        mix += bellNote(t, 0.00f, 659.25f, 0.36f, 6.2f);
        mix += bellNote(t, 0.09f, 987.77f, 0.34f, 6.0f);
        mix += bellNote(t, 0.18f, 1318.51f, 0.36f, 5.2f);
        mix += bellNote(t, 0.27f, 1661.22f, 0.32f, 4.4f);
      } else if (tier_ == BadgeRadar::MatchTier::Resonance) {
        // Warm A5 -> C#6 -> E6 maj triad arpeggio
        mix += bellNote(t, 0.00f, 880.00f, 0.40f, 7.5f);
        mix += bellNote(t, 0.10f, 1108.73f, 0.38f, 6.8f);
        mix += bellNote(t, 0.20f, 1318.51f, 0.42f, 5.8f);
      } else {
        // Crisp crystalline A5 -> E6 dual radar ping
        mix += bellNote(t, 0.00f, 880.00f, 0.46f, 9.5f);
        mix += bellNote(t, 0.09f, 1318.51f, 0.48f, 8.2f);
      }
      // Smooth anti-pop tail fade over last 15 ms.
      const uint32_t rem = totalSamples_ - sampleIndex_;
      if (rem < 240U) mix *= static_cast<float>(rem) / 240.0f;
      if (mix > 0.95f) mix = 0.95f;
      if (mix < -0.95f) mix = -0.95f;
      out[written++] = static_cast<int16_t>(mix * 28000.0f);
      ++sampleIndex_;
    }
    return written;
  }

 private:
  static float bellNote(float t, float onset, float freq, float gain, float decay) {
    if (t < onset) return 0.0f;
    const float dt = t - onset;
    const float attack = dt < 0.006f ? dt / 0.006f : 1.0f;
    const float env = attack * expf(-dt * decay);
    if (env < 0.001f) return 0.0f;
    static constexpr float kTwoPi = 6.2831853071795864769f;
    const float fundamental = sinf(kTwoPi * freq * dt);
    const float shimmer = 0.22f * sinf(kTwoPi * freq * 2.0f * dt) * expf(-dt * decay * 1.6f);
    return (fundamental + shimmer) * env * gain;
  }

  BadgeRadar::MatchTier tier_ = BadgeRadar::MatchTier::Signal;
  uint32_t sampleIndex_ = 0;
  uint32_t totalSamples_ = 0;
};

}  // namespace BadgeSfx
