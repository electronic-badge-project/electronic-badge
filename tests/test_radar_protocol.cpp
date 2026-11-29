#include "radar_protocol.h"
#include <cassert>
#include <cstring>
#include <iostream>

namespace {

void testRoundTripAdvAndScanResponse() {
  BadgeRadar::Profile profile;
  profile.gameMask = (1ULL << 0) | (1ULL << 1) | (1ULL << 2) | (1ULL << 3) | (1ULL << 23) | (1ULL << 63);
  profile.customTags[0] = BadgeRadar::hashCustomTag("  Amiya ");
  profile.customTags[1] = BadgeRadar::hashCustomTag("Furina");
  profile.customTags[2] = BadgeRadar::hashCustomTag("今汐");
  profile.customTags[3] = BadgeRadar::hashCustomTag("Endfield:Perlica");
  profile.accentRgb = 0x38D9F5U;
  BadgeRadar::copyUtf8Bounded(profile.nickname, BadgeRadar::kMaxNicknameBytes, "博士Dr.K");
  profile.quietStatus = true;

  uint8_t adv[BadgeRadar::kMaxBlePacketBytes] = {};
  uint8_t rsp[BadgeRadar::kMaxBlePacketBytes] = {};
  const uint32_t rollingId = BadgeRadar::computeRollingId(0x1122334455667788ULL, 42U);
  assert(rollingId != 0);
  assert(rollingId != BadgeRadar::computeRollingId(0x1122334455667788ULL, 43U));

  const size_t advLen = BadgeRadar::encodeAdvPacket(profile, rollingId, adv);
  const size_t rspLen = BadgeRadar::encodeScanResponsePacket(profile, rsp);
  assert(advLen == 31U);
  assert(rspLen == 31U);
  assert(BadgeRadar::looksLikeBadgePacket(adv, advLen));
  assert(BadgeRadar::looksLikeBadgePacket(rsp, rspLen));

  BadgeRadar::PeerBeacon decoded;
  assert(BadgeRadar::decodeAdvPacket(adv, advLen, decoded));
  assert(decoded.hasAdv);
  assert(!decoded.hasScanResponse);
  assert(decoded.rollingId == rollingId);
  assert(decoded.gameMask == profile.gameMask);
  assert(decoded.customTags[0] == profile.customTags[0]);
  assert(decoded.customTags[1] == profile.customTags[1]);
  assert(decoded.customTags[2] == 0);
  assert(decoded.customTags[3] == 0);
  assert(decoded.accentRgb == 0x38D9F5U);
  assert((decoded.flags & BadgeRadar::kFlagQuietStatus) != 0);

  assert(BadgeRadar::decodeScanResponsePacket(rsp, rspLen, decoded));
  assert(decoded.hasScanResponse);
  assert(decoded.customTags[2] == profile.customTags[2]);
  assert(decoded.customTags[3] == profile.customTags[3]);
  assert(std::strcmp(decoded.nickname, "博士Dr.K") == 0);
}

void testTagHashNormalization() {
  assert(BadgeRadar::hashCustomTag("") == 0);
  assert(BadgeRadar::hashCustomTag("   \t\r\n ") == 0);
  const uint32_t a = BadgeRadar::hashCustomTag("Amiya");
  const uint32_t b = BadgeRadar::hashCustomTag("  amiya  ");
  const uint32_t c = BadgeRadar::hashCustomTag("AMIYA");
  assert(a != 0 && a == b && b == c);
  assert((a & 0xFF000000U) == 0);
  assert(BadgeRadar::hashCustomTag("Furina") != a);
  assert(BadgeRadar::hashCustomTag("阿米娅") != 0);
}

void testUtf8TruncationAndDisplayName() {
  char out[BadgeRadar::kMaxNicknameBytes + 1] = {};
  // 7 Chinese characters = 21 bytes; must truncate cleanly to 6 characters = 18 bytes.
  const size_t len = BadgeRadar::copyUtf8Bounded(out, BadgeRadar::kMaxNicknameBytes, "罗德岛博士阿米");
  assert(len == 18U);
  assert(std::strcmp(out, "罗德岛博士阿") == 0);

  char display[24] = {};
  BadgeRadar::formatDisplayName("罗德岛博士", 0xABCD1234U, display, sizeof(display));
  assert(std::strcmp(display, "PEER #1234") == 0);

  BadgeRadar::formatDisplayName("博士 Dr.K ", 0xABCD1234U, display, sizeof(display));
  assert(std::strcmp(display, "Dr.K") == 0);
}

void testRejectMalformedPackets() {
  uint8_t bogus[16] = {0x02, 0x01, 0x06, 0x05, 0xFF, 0x4C, 0x00, 0x10, 0x02};
  assert(!BadgeRadar::looksLikeBadgePacket(bogus, sizeof(bogus)));
  BadgeRadar::PeerBeacon peer;
  assert(!BadgeRadar::decodeAdvPacket(bogus, sizeof(bogus), peer));
  assert(!BadgeRadar::decodeScanResponsePacket(bogus, sizeof(bogus), peer));

  // Corrupt AD length beyond buffer.
  uint8_t truncated[10] = {0x02, 0x01, 0x06, 0x1B, 0xFF, 0xFF, 0xFF, 'B', 'R', 0x10};
  assert(!BadgeRadar::looksLikeBadgePacket(truncated, sizeof(truncated)));
}

void testPersistentUidDerivation() {
  const uint32_t u0 = BadgeRadar::deriveBadgeUid(0ULL);
  const uint32_t u1 = BadgeRadar::deriveBadgeUid(0x112233445566ULL);
  const uint32_t u2 = BadgeRadar::deriveBadgeUid(0x112233445567ULL);
  assert(u0 != 0 && u1 != 0 && u2 != 0);
  assert(u1 == BadgeRadar::deriveBadgeUid(0x112233445566ULL));
  assert(u1 != u2);
}

}  // namespace

int main() {
  testRoundTripAdvAndScanResponse();
  testTagHashNormalization();
  testUtf8TruncationAndDisplayName();
  testRejectMalformedPackets();
  testPersistentUidDerivation();
  std::cout << "radar protocol tests passed\n";
  return 0;
}
