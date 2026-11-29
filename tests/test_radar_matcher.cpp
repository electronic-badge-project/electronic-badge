#include "radar_matcher.h"
#include <cassert>
#include <cstring>
#include <iostream>

namespace {

void testMatchTiers() {
  BadgeRadar::Profile local;
  local.gameMask = (1ULL << 0) | (1ULL << 1) | (1ULL << 2) | (1ULL << 3);
  local.customTags[0] = BadgeRadar::hashCustomTag("Amiya");

  // Unrelated peer: no alert.
  BadgeRadar::PeerBeacon unrelated;
  unrelated.hasAdv = true;
  unrelated.rollingId = 0x1001U;
  unrelated.gameMask = (1ULL << 12) | (1ULL << 13);
  auto m0 = BadgeRadar::evaluateMatch(local, unrelated);
  assert(m0.tier == BadgeRadar::MatchTier::None);
  assert(m0.matchPercent == 0);

  // Lv.1 single shared game (Arknights).
  BadgeRadar::PeerBeacon lv1;
  lv1.hasAdv = true;
  lv1.rollingId = 0x1002U;
  lv1.gameMask = (1ULL << 1) | (1ULL << 12);
  auto m1 = BadgeRadar::evaluateMatch(local, lv1);
  assert(m1.tier == BadgeRadar::MatchTier::Signal);
  assert(m1.sharedGameCount == 1);
  assert(m1.primaryGameBit == 1);
  assert(m1.accentColor565 == BadgeRadar::kPresetGames[1].primaryColor);
  assert(m1.matchPercent > 0 && m1.matchPercent < 80);

  // Lv.2 two shared games (Genshin + WuWa).
  BadgeRadar::PeerBeacon lv2;
  lv2.hasAdv = true;
  lv2.rollingId = 0x1003U;
  lv2.gameMask = (1ULL << 0) | (1ULL << 2);
  auto m2 = BadgeRadar::evaluateMatch(local, lv2);
  assert(m2.tier == BadgeRadar::MatchTier::Resonance);
  assert(m2.sharedGameCount == 2);
  assert(m2.primaryGameBit == 0);
  assert(m2.secondaryGameBit == 2);
  assert(m2.matchPercent >= 50);

  // Lv.3 custom tag resonance even with zero shared preset games.
  BadgeRadar::PeerBeacon lv3Custom;
  lv3Custom.hasAdv = true;
  lv3Custom.rollingId = 0x1004U;
  lv3Custom.gameMask = 0;
  lv3Custom.customTags[2] = BadgeRadar::hashCustomTag("amiya");
  auto m3c = BadgeRadar::evaluateMatch(local, lv3Custom);
  assert(m3c.tier == BadgeRadar::MatchTier::Soulmate);
  assert(m3c.sharedCustomCount == 1);
  assert(m3c.matchPercent >= 88);

  // Lv.3 three shared games without custom tag.
  BadgeRadar::PeerBeacon lv3Games;
  lv3Games.hasAdv = true;
  lv3Games.rollingId = 0x1005U;
  lv3Games.gameMask = (1ULL << 0) | (1ULL << 1) | (1ULL << 3);
  auto m3g = BadgeRadar::evaluateMatch(local, lv3Games);
  assert(m3g.tier == BadgeRadar::MatchTier::Soulmate);
  assert(m3g.sharedGameCount == 3);
}

void testCooldownUpgradeAndPruning() {
  BadgeRadar::Profile local;
  local.gameMask = (1ULL << 0) | (1ULL << 1);
  local.customTags[0] = BadgeRadar::hashCustomTag("Perlica");

  BadgeRadar::RadarEngine engine;
  BadgeRadar::AlertEvent alert;

  // 1. Initial ADV matches Lv.1 (Arknights only).
  BadgeRadar::PeerBeacon peer;
  peer.hasAdv = true;
  peer.rollingId = 0x7777U;
  peer.gameMask = (1ULL << 1);
  assert(engine.ingest(local, peer, -72, 1000U, 100U, false, alert));
  assert(alert.sequence == 1U);
  assert(!alert.upgraded);
  assert(alert.match.tier == BadgeRadar::MatchTier::Signal);
  assert(engine.activeTrackCount(1000U) == 1U);
  assert(engine.historyCount() == 1U);

  // 2. Duplicate ADV 2 seconds later must be suppressed by cooldown.
  assert(!engine.ingest(local, peer, -60, 3000U, 102U, false, alert));
  assert(engine.historyCount() == 1U);

  // 3. Scan Response arrives 200ms later carrying custom tag -> upgrades to Lv.3!
  peer.hasScanResponse = true;
  peer.customTags[2] = BadgeRadar::hashCustomTag("perlica");
  std::strcpy(peer.nickname, "Dr.Alice");
  assert(engine.ingest(local, peer, -56, 3200U, 102U, false, alert));
  assert(alert.upgraded);
  assert(alert.match.tier == BadgeRadar::MatchTier::Soulmate);
  assert(std::strcmp(alert.nickname, "Dr.Alice") == 0);
  // Upgrade refreshes existing encounter record rather than double-counting.
  assert(engine.historyCount() == 1U);
  BadgeRadar::EncounterRecord rec;
  assert(engine.getHistory(0, rec));
  assert(rec.tier == BadgeRadar::MatchTier::Soulmate);
  assert(std::strcmp(rec.nickname, "Dr.Alice") == 0);

  // 4. Live track prunes after 25s silence, yet 5-minute absence window still prevents re-alerting at 40s!
  assert(engine.activeTrackCount(30000U) == 0U);
  assert(!engine.ingest(local, peer, -54, 40000U, 140U, false, alert));
  assert(engine.activeTrackCount(40000U) == 1U);

  // 5. Continuous presence every 60s for 30 minutes NEVER triggers a second strike.
  for (uint32_t t = 100000U; t <= 1900000U; t += 60000U) {
    assert(!engine.ingest(local, peer, -53, t, t / 1000U, false, alert));
  }
  assert(engine.historyCount() == 1U);

  // 6. After genuine absence >= 5 minutes (last seen at 1,900,000 ms -> returns at 2,205,000 ms),
  // peer triggers Strike 2.
  assert(engine.ingest(local, peer, -52, 2205000U, 2205U, false, alert));
  assert(!alert.upgraded);
  assert(alert.sequence == 2U);
  assert(alert.strikeCount == 2U);
  assert(!alert.autoMutedNow);
  assert(alert.peerStatus == BadgeRadar::PeerStatus::Normal);
  assert(engine.historyCount() == 2U);
}

void testThreeStrikesAutoMuteAndWhitelist() {
  BadgeRadar::Profile local;
  local.gameMask = (1ULL << 0) | (1ULL << 1);

  BadgeRadar::RadarEngine engine;
  BadgeRadar::AlertEvent alert;

  BadgeRadar::PeerBeacon coworker;
  coworker.hasAdv = true;
  coworker.hasScanResponse = true;
  coworker.rollingId = 0xC0FFEE01U;
  coworker.gameMask = (1ULL << 1);
  std::strcpy(coworker.nickname, "Coworker");

  // Strike 1
  assert(engine.ingest(local, coworker, -58, 1000U, 10U, false, alert));
  assert(alert.strikeCount == 1U);
  assert(!alert.autoMutedNow);
  assert(alert.peerStatus == BadgeRadar::PeerStatus::Normal);
  assert(engine.consumePeerMemoryDirty());

  // Strike 2 (after >5 min absence)
  assert(engine.ingest(local, coworker, -58, 400000U, 400U, false, alert));
  assert(alert.strikeCount == 2U);
  assert(!alert.autoMutedNow);
  assert(alert.peerStatus == BadgeRadar::PeerStatus::Normal);
  assert(engine.consumePeerMemoryDirty());

  // Strike 3 -> alerts once with autoMutedNow == true, then automatically becomes Muted!
  assert(engine.ingest(local, coworker, -58, 800000U, 800U, false, alert));
  assert(alert.strikeCount == 3U);
  assert(alert.autoMutedNow);
  assert(alert.peerStatus == BadgeRadar::PeerStatus::Muted);
  assert(engine.mutedPeerCount() == 1U);
  assert(engine.consumePeerMemoryDirty());

  // 4th encounter (even hours later) must stay completely silent and NOT dirty Flash!
  assert(!engine.ingest(local, coworker, -55, 5000000U, 5000U, false, alert));
  assert(!engine.consumePeerMemoryDirty());
  assert(engine.historyCount() == 3U);

  // Persist to store & restore after "reboot" -> coworker stays Muted!
  BadgeRadar::PeerMemoryStore store;
  engine.exportPeerMemory(store);
  BadgeRadar::RadarEngine rebooted;
  assert(rebooted.importPeerMemory(store));
  assert(rebooted.mutedPeerCount() == 1U);
  assert(!rebooted.ingest(local, coworker, -55, 1000U, 10U, false, alert));

  // Manually move coworker to Whitelist -> revived and NEVER auto-muted again!
  assert(rebooted.setPeerStatus(coworker.rollingId, BadgeRadar::PeerStatus::Whitelisted, "BestFriend"));
  assert(rebooted.mutedPeerCount() == 0U);
  assert(rebooted.whitelistedPeerCount() == 1U);
  assert(rebooted.consumePeerMemoryDirty());

  uint32_t t = 10000U;
  for (int i = 0; i < 4; ++i) {
    assert(rebooted.ingest(local, coworker, -54, t, t / 1000U, false, alert));
    assert(!alert.autoMutedNow);
    assert(alert.peerStatus == BadgeRadar::PeerStatus::Whitelisted);
    t += 400000U;
  }

  // LRU protection: filling all 32 slots with Normal peers must never evict Whitelisted peer!
  for (uint32_t id = 1; id <= 40; ++id) {
    BadgeRadar::PeerBeacon p = coworker;
    p.rollingId = 0x10000U + id;
    assert(rebooted.ingest(local, p, -60, t, t / 1000U, false, alert));
  }
  BadgeRadar::PeerStatus st = BadgeRadar::PeerStatus::Normal;
  uint8_t strikes = 0;
  assert(rebooted.getPeerStatus(coworker.rollingId, st, strikes));
  assert(st == BadgeRadar::PeerStatus::Whitelisted);
  assert(rebooted.whitelistedPeerCount() == 1U);

  // Clear non-whitelisted peers preserves Whitelist.
  assert(rebooted.clearPeerMemory(false) > 0U);
  assert(rebooted.whitelistedPeerCount() == 1U);
  assert(rebooted.deletePeerMemory(coworker.rollingId));
  assert(rebooted.whitelistedPeerCount() == 0U);
}

}  // namespace

int main() {
  testMatchTiers();
  testCooldownUpgradeAndPruning();
  testThreeStrikesAutoMuteAndWhitelist();
  std::cout << "radar matcher tests passed\n";
  return 0;
}
