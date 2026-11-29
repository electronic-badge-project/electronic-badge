#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace BadgeRadar {

constexpr uint16_t kCompanyId = 0xFFFFU;
constexpr uint8_t kAdvMagic0 = 'B';
constexpr uint8_t kAdvMagic1 = 'R';
constexpr uint8_t kScanMagic0 = 'B';
constexpr uint8_t kScanMagic1 = 'S';
constexpr uint8_t kProtocolVersion = 1U;

constexpr size_t kMaxBlePacketBytes = 31U;
constexpr size_t kMaxCustomTags = 4U;
constexpr size_t kMaxNicknameBytes = 18U;
constexpr size_t kPresetGameCount = 24U;

constexpr uint8_t kFlagHasScanResponse = 1U << 0;
constexpr uint8_t kFlagPhoneCompat = 1U << 1;
constexpr uint8_t kFlagFutureExchange = 1U << 2;
constexpr uint8_t kFlagQuietStatus = 1U << 3;

// Default starter games: Genshin, Arknights, Wuthering Waves, Endfield.
constexpr uint64_t kDefaultGameMask = 0x0FULL;

struct GameDescriptor {
  uint8_t bit;
  const char *id;
  const char *label;
  uint16_t primaryColor;
  uint16_t secondaryColor;
};

// Curated RGB565 palettes tailored for self-emissive circular AMOLED screens.
constexpr GameDescriptor kPresetGames[kPresetGameCount] = {
    {0,  "genshin",   "GENSHIN",      0xEE2E, 0x5F1C}, // Starlight Gold & Anemo Celadon
    {1,  "arknights", "ARKNIGHTS",    0x3EDF, 0xF5C8}, // Rhodes Cyan & Tactical Amber
    {2,  "wuwa",      "WUWA",         0x4D3F, 0xAF3F}, // Resonance Azure & Mist Pearl
    {3,  "endfield",  "ENDFIELD",     0xF687, 0x7EBE}, // Industrial Volt & Titanium Ice
    {4,  "hsr",       "STAR RAIL",    0x9C7F, 0xF64D}, // Astral Indigo & Comet Gold
    {5,  "zzz",       "ZZZ",          0xC788, 0xFBC9}, // Proxy Lime & Signal Orange
    {6,  "hi3",       "HONKAI 3RD",   0xB47F, 0x5EBF}, // Valkyrie Violet & Hyperion Blue
    {7,  "ba",        "BLUE ARCHIVE", 0x3E7F, 0xDFBF}, // Halo Sky & Kivotos White
    {8,  "r1999",     "REVERSE:1999", 0xE54A, 0x6D36}, // Vintage Brass & Storm Teal
    {9,  "gfl2",      "GFL 2",        0xFD28, 0x8E7C}, // Tactical Amber & Steel Blue
    {10, "snowbreak", "SNOWBREAK",    0x8F1F, 0xD6DF}, // Frost Cyan & Ice Silver
    {11, "nikke",     "NIKKE",        0xF38D, 0x6E9F}, // Ark Rose & Visor Cyan
    {12, "fgo",       "FGO",          0x4C5F, 0xEE0C}, // Chaldea Blue & Saint Gold
    {13, "azurlane",  "AZUR LANE",    0x3D9F, 0xF412}, // Ocean Azure & Sakura Coral
    {14, "pgr",       "PGR",          0xF2CA, 0x7DFD}, // Punishing Crimson & Gray Raven
    {15, "nikki",     "INF. NIKKI",   0xFC99, 0xAEBF}, // Dream Pink & Starlight Lavender
    {16, "lads",      "DEEP SPACE",   0x8C7F, 0xF537}, // Nebula Violet & Rose Quartz
    {17, "onmyoji",   "ONMYOJI",      0xE3CE, 0xF690}, // Shrine Vermilion & Gold Leaf
    {18, "idv",       "IDENTITY V",   0xC592, 0x7C97}, // Manor Parchment & Mist Violet
    {19, "pjsk",      "PJSK",         0x3F3B, 0xFC59}, // Sekai Mint & Stage Pink
    {20, "bangdream", "BANG DREAM",   0xF316, 0x6E3F}, // Live Magenta & Star Blue
    {21, "vocaloid",  "VOCALOID",     0x3F3B, 0x7FFF}, // Teal Miku & Neon Cyan
    {22, "touhou",    "TOUHOU",       0xF2AA, 0xF770}, // Hakurei Red & Danmaku Gold
    {23, "uma",       "UMAMUSUME",    0x5EB2, 0xFC96}, // Turf Emerald & Ribbon Pink
};

struct Profile {
  uint64_t gameMask = kDefaultGameMask;
  uint32_t customTags[kMaxCustomTags] = {0, 0, 0, 0}; // 24-bit hashes (0 = unused)
  uint32_t accentRgb = 0; // 0xRRGGBB; 0 means auto from matched game palette
  char nickname[kMaxNicknameBytes + 1] = "Badge";
  bool quietStatus = false;
};

struct PeerBeacon {
  uint8_t version = kProtocolVersion;
  uint8_t flags = 0;
  uint32_t rollingId = 0;
  uint64_t gameMask = 0;
  uint32_t customTags[kMaxCustomTags] = {0, 0, 0, 0};
  uint32_t accentRgb = 0;
  char nickname[kMaxNicknameBytes + 1] = "";
  bool hasAdv = false;
  bool hasScanResponse = false;
};

inline uint16_t rgb888To565(uint32_t rgb) {
  const uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xFFU);
  const uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xFFU);
  const uint8_t b = static_cast<uint8_t>(rgb & 0xFFU);
  return static_cast<uint16_t>(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

inline unsigned popcount64(uint64_t value) {
  unsigned count = 0;
  while (value) {
    value &= (value - 1U);
    ++count;
  }
  return count;
}

inline int lowestBit64(uint64_t value) {
  if (!value) return -1;
  int bit = 0;
  while ((value & 1ULL) == 0ULL) {
    value >>= 1;
    ++bit;
  }
  return bit;
}

inline const GameDescriptor *findGame(uint8_t bit) {
  return bit < kPresetGameCount ? &kPresetGames[bit] : nullptr;
}

inline void writeLe16(uint8_t *dst, uint16_t value) {
  dst[0] = static_cast<uint8_t>(value & 0xFFU);
  dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
}

inline void writeLe24(uint8_t *dst, uint32_t value) {
  dst[0] = static_cast<uint8_t>(value & 0xFFU);
  dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
  dst[2] = static_cast<uint8_t>((value >> 16) & 0xFFU);
}

inline void writeLe32(uint8_t *dst, uint32_t value) {
  dst[0] = static_cast<uint8_t>(value & 0xFFU);
  dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFU);
  dst[2] = static_cast<uint8_t>((value >> 16) & 0xFFU);
  dst[3] = static_cast<uint8_t>((value >> 24) & 0xFFU);
}

inline void writeLe64(uint8_t *dst, uint64_t value) {
  for (unsigned i = 0; i < 8; ++i) dst[i] = static_cast<uint8_t>((value >> (i * 8U)) & 0xFFU);
}

inline uint16_t readLe16(const uint8_t *src) {
  return static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
}

inline uint32_t readLe24(const uint8_t *src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16);
}

inline uint32_t readLe32(const uint8_t *src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

inline uint64_t readLe64(const uint8_t *src) {
  uint64_t value = 0;
  for (unsigned i = 0; i < 8; ++i) value |= static_cast<uint64_t>(src[i]) << (i * 8U);
  return value;
}

// Truncate UTF-8 safely without splitting a multi-byte codepoint.
inline size_t copyUtf8Bounded(char *dst, size_t maxBytes, const char *src) {
  if (!dst) return 0;
  if (!src || !maxBytes) {
    dst[0] = '\0';
    return 0;
  }
  size_t len = 0;
  while (src[len] && len < maxBytes) {
    const uint8_t byte = static_cast<uint8_t>(src[len]);
    size_t seq = 1;
    if ((byte & 0x80U) == 0U) seq = 1;
    else if ((byte & 0xE0U) == 0xC0U) seq = 2;
    else if ((byte & 0xF0U) == 0xE0U) seq = 3;
    else if ((byte & 0xF8U) == 0xF0U) seq = 4;
    else {
      // Skip invalid lead/continuation byte.
      ++src;
      continue;
    }
    if (len + seq > maxBytes) break;
    bool valid = true;
    for (size_t k = 1; k < seq; ++k) {
      if ((static_cast<uint8_t>(src[len + k]) & 0xC0U) != 0x80U) {
        valid = false;
        break;
      }
    }
    if (!valid) break;
    for (size_t k = 0; k < seq; ++k) dst[len + k] = src[len + k];
    len += seq;
  }
  dst[len] = '\0';
  return len;
}

// Produce a clean printable ASCII label for the on-device 5x7 font; fallback to peer ID.
inline void formatDisplayName(const char *nickname, uint32_t rollingId, char *out, size_t outSize) {
  if (!out || outSize < 2) return;
  size_t written = 0;
  if (nickname) {
    for (size_t i = 0; nickname[i] && written + 1 < outSize; ++i) {
      const unsigned char c = static_cast<unsigned char>(nickname[i]);
      if (c >= 32 && c <= 126) {
        out[written++] = static_cast<char>(c);
      }
    }
  }
  while (written > 0 && out[written - 1] == ' ') --written;
  size_t leading = 0;
  while (leading < written && out[leading] == ' ') ++leading;
  if (leading > 0 && leading < written) {
    memmove(out, out + leading, written - leading);
    written -= leading;
  } else if (leading == written) {
    written = 0;
  }
  if (written > 0) {
    out[written] = '\0';
    return;
  }
  static constexpr char kHex[] = "0123456789ABCDEF";
  const char prefix[] = "PEER #";
  size_t pos = 0;
  for (size_t i = 0; prefix[i] && pos + 1 < outSize; ++i) out[pos++] = prefix[i];
  for (int shift = 12; shift >= 0 && pos + 1 < outSize; shift -= 4) {
    out[pos++] = kHex[(rollingId >> shift) & 0x0FU];
  }
  out[pos] = '\0';
}

// Salted 24-bit FNV-1a hash for custom tags/oshi/secret codes.
// Trims ASCII whitespace and folds ASCII A-Z to a-z so browser and firmware match identically.
inline uint32_t hashCustomTag(const char *text) {
  if (!text) return 0;
  size_t start = 0;
  while (text[start] == ' ' || text[start] == '\t' || text[start] == '\r' || text[start] == '\n') ++start;
  size_t end = strlen(text);
  while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                         text[end - 1] == '\r' || text[end - 1] == '\n')) {
    --end;
  }
  if (end <= start) return 0;
  uint32_t hash = 0x811C9DC5U;
  static constexpr char kSalt[] = "BR1:";
  for (size_t i = 0; i < 4; ++i) {
    hash ^= static_cast<uint8_t>(kSalt[i]);
    hash *= 0x01000193U;
  }
  for (size_t i = start; i < end; ++i) {
    uint8_t byte = static_cast<uint8_t>(text[i]);
    if (byte >= 'A' && byte <= 'Z') byte = static_cast<uint8_t>(byte - 'A' + 'a');
    hash ^= byte;
    hash *= 0x01000193U;
  }
  const uint32_t folded = (hash ^ (hash >> 24)) & 0xFFFFFFU;
  return folded == 0 ? 1U : folded;
}

// Deterministic persistent 32-bit personal badge UID derived from factory eFuse MAC.
// Stable across APP firmware updates and NVS resets; never returns 0.
inline uint32_t deriveBadgeUid(uint64_t efuseMac) {
  uint64_t z = efuseMac ^ 0x4252554944563121ULL; // "BRUIDV1!"
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  z = z ^ (z >> 31);
  const uint32_t uid = static_cast<uint32_t>(z ^ (z >> 32));
  return uid == 0 ? 1U : uid;
}

// Legacy helper kept for deterministic ID hashing tests.
inline uint32_t computeRollingId(uint64_t secret, uint32_t epochWindow) {
  uint64_t z = secret ^ (static_cast<uint64_t>(epochWindow) * 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  z = z ^ (z >> 31);
  const uint32_t id = static_cast<uint32_t>(z ^ (z >> 32));
  return id == 0 ? 1U : id;
}

// Encode exact 31-byte Legacy BLE ADV packet.
inline size_t encodeAdvPacket(const Profile &profile, uint32_t rollingId, uint8_t out[kMaxBlePacketBytes]) {
  memset(out, 0, kMaxBlePacketBytes);
  // AD 1: Flags (3 bytes)
  out[0] = 0x02U;
  out[1] = 0x01U;
  out[2] = 0x06U;
  // AD 2: Manufacturer Specific Data (28 bytes total: len=27 + type 0xFF + 26 payload bytes)
  out[3] = 27U;
  out[4] = 0xFFU;
  writeLe16(out + 5, kCompanyId);
  out[7] = kAdvMagic0;
  out[8] = kAdvMagic1;
  uint8_t flags = static_cast<uint8_t>((kProtocolVersion << 4) | kFlagHasScanResponse | kFlagPhoneCompat);
  if (profile.quietStatus) flags |= kFlagQuietStatus;
  out[9] = flags;
  writeLe32(out + 10, rollingId ? rollingId : 1U);
  writeLe64(out + 14, profile.gameMask);
  writeLe24(out + 22, profile.customTags[0] & 0xFFFFFFU);
  writeLe24(out + 25, profile.customTags[1] & 0xFFFFFFU);
  out[28] = static_cast<uint8_t>((profile.accentRgb >> 16) & 0xFFU);
  out[29] = static_cast<uint8_t>((profile.accentRgb >> 8) & 0xFFU);
  out[30] = static_cast<uint8_t>(profile.accentRgb & 0xFFU);
  return kMaxBlePacketBytes;
}

// Encode exact 31-byte Legacy BLE Scan Response packet.
inline size_t encodeScanResponsePacket(const Profile &profile, uint8_t out[kMaxBlePacketBytes]) {
  memset(out, 0, kMaxBlePacketBytes);
  // AD 1: Manufacturer Specific Data (31 bytes total: len=30 + type 0xFF + 29 payload bytes)
  out[0] = 30U;
  out[1] = 0xFFU;
  writeLe16(out + 2, kCompanyId);
  out[4] = kScanMagic0;
  out[5] = kScanMagic1;
  const int firstBit = lowestBit64(profile.gameMask);
  const uint8_t hint = firstBit >= 0 && firstBit < 15 ? static_cast<uint8_t>(firstBit) : 0x0FU;
  out[6] = static_cast<uint8_t>((kProtocolVersion << 4) | (hint & 0x0FU));
  writeLe24(out + 7, profile.customTags[2] & 0xFFFFFFU);
  writeLe24(out + 10, profile.customTags[3] & 0xFFFFFFU);
  char safeNick[kMaxNicknameBytes + 1] = {};
  const size_t nickLen = copyUtf8Bounded(safeNick, kMaxNicknameBytes, profile.nickname);
  if (nickLen > 0) memcpy(out + 13, safeNick, nickLen);
  return kMaxBlePacketBytes;
}

// Locate Manufacturer Specific Data (0xFF) payload inside raw BLE AD stream.
inline bool findManufacturerData(const uint8_t *data, size_t length, const uint8_t *&payload, size_t &payloadLength) {
  if (!data || !length) return false;
  size_t offset = 0;
  while (offset < length) {
    const uint8_t fieldLen = data[offset];
    if (fieldLen == 0) break;
    if (offset + 1U + fieldLen > length) return false;
    const uint8_t adType = data[offset + 1U];
    if (adType == 0xFFU && fieldLen >= 5U) {
      payload = data + offset + 2U;
      payloadLength = fieldLen - 1U;
      return true;
    }
    offset += 1U + fieldLen;
  }
  return false;
}

// Fast Core 0 pre-filter: rejects unrelated BLE traffic with zero allocations.
inline bool looksLikeBadgePacket(const uint8_t *data, size_t length) {
  const uint8_t *payload = nullptr;
  size_t payloadLen = 0;
  if (!findManufacturerData(data, length, payload, payloadLen) || payloadLen < 6U) return false;
  if (readLe16(payload) != kCompanyId) return false;
  const bool isAdv = payload[2] == kAdvMagic0 && payload[3] == kAdvMagic1 && payloadLen >= 26U;
  const bool isScan = payload[2] == kScanMagic0 && payload[3] == kScanMagic1 && payloadLen >= 11U;
  return isAdv || isScan;
}

inline bool decodeAdvPacket(const uint8_t *data, size_t length, PeerBeacon &peer) {
  const uint8_t *payload = nullptr;
  size_t payloadLen = 0;
  if (!findManufacturerData(data, length, payload, payloadLen) || payloadLen < 26U) return false;
  if (readLe16(payload) != kCompanyId) return false;
  if (payload[2] != kAdvMagic0 || payload[3] != kAdvMagic1) return false;
  const uint8_t version = static_cast<uint8_t>(payload[4] >> 4);
  if (version != kProtocolVersion) return false;
  const uint32_t rollingId = readLe32(payload + 5);
  if (rollingId == 0) return false;

  peer.version = version;
  peer.flags = static_cast<uint8_t>(payload[4] & 0x0FU);
  peer.rollingId = rollingId;
  peer.gameMask = readLe64(payload + 9);
  peer.customTags[0] = readLe24(payload + 17);
  peer.customTags[1] = readLe24(payload + 20);
  peer.accentRgb = (static_cast<uint32_t>(payload[23]) << 16) |
                   (static_cast<uint32_t>(payload[24]) << 8) |
                   static_cast<uint32_t>(payload[25]);
  peer.hasAdv = true;
  return true;
}

inline bool decodeScanResponsePacket(const uint8_t *data, size_t length, PeerBeacon &peer) {
  const uint8_t *payload = nullptr;
  size_t payloadLen = 0;
  if (!findManufacturerData(data, length, payload, payloadLen) || payloadLen < 11U) return false;
  if (readLe16(payload) != kCompanyId) return false;
  if (payload[2] != kScanMagic0 || payload[3] != kScanMagic1) return false;
  const uint8_t version = static_cast<uint8_t>(payload[4] >> 4);
  if (version != kProtocolVersion) return false;

  peer.customTags[2] = readLe24(payload + 5);
  peer.customTags[3] = readLe24(payload + 8);
  char rawNick[kMaxNicknameBytes + 1] = {};
  const size_t available = payloadLen > 11U ? payloadLen - 11U : 0U;
  const size_t copyLen = available < kMaxNicknameBytes ? available : kMaxNicknameBytes;
  for (size_t i = 0; i < copyLen; ++i) {
    if (payload[11U + i] == 0) break;
    rawNick[i] = static_cast<char>(payload[11U + i]);
  }
  copyUtf8Bounded(peer.nickname, kMaxNicknameBytes, rawNick);
  peer.hasScanResponse = true;
  return true;
}

}  // namespace BadgeRadar
