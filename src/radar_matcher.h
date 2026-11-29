#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "radar_protocol.h"

namespace BadgeRadar {

enum class MatchTier : uint8_t {
  None = 0,
  Signal = 1,    // Lv.1: 1 shared game
  Resonance = 2, // Lv.2: >=2 shared games
  Soulmate = 3,  // Lv.3: >=1 shared custom tag OR >=3 shared games
};

enum class Proximity : uint8_t {
  Far = 0,
  Near = 1,
  Close = 2,
};

enum class AlertMode : uint8_t {
  Full = 0,  // Perimeter aurora + expanding wave + frosted glass card
  Rim = 1,   // Subtle luminous perimeter pulse only
  Quiet = 2, // Log silently without visual interruption
};

enum class PeerStatus : uint8_t {
  Normal = 0,      // Counting encounters up to three-strikes-out
  Muted = 1,       // Auto-muted after 3 strikes or manually muted
  Whitelisted = 2, // Manually kept: never auto-muted and protected from LRU eviction
};

inline const char *peerStatusName(PeerStatus status) {
  switch (status) {
    case PeerStatus::Muted: return "muted";
    case PeerStatus::Whitelisted: return "whitelist";
    default: return "normal";
  }
}

struct MatchResult {
  MatchTier tier = MatchTier::None;
  uint64_t sharedGameMask = 0;
  uint8_t sharedGameCount = 0;
  uint8_t sharedCustomCount = 0;
  uint8_t matchPercent = 0;
  int8_t primaryGameBit = -1;
  int8_t secondaryGameBit = -1;
  uint16_t accentColor565 = 0x3EDF;    // Rhodes Cyan fallback
  uint16_t secondaryColor565 = 0xF5C8; // Tactical Amber fallback
};

struct LivePeerTrack {
  bool occupied = false;
  uint32_t rollingId = 0;
  uint64_t sharedGameMask = 0;
  uint8_t sharedGameCount = 0;
  uint8_t sharedCustomCount = 0;
  uint8_t matchPercent = 0;
  MatchTier tier = MatchTier::None;
  int8_t primaryGameBit = -1;
  int8_t rssi = -90;
  uint16_t accentColor565 = 0x3EDF;
  uint16_t secondaryColor565 = 0xF5C8;
  uint16_t angleDeg = 0; // Deterministic polar angle 0..359 for scope display
  uint32_t firstSeenMs = 0;
  uint32_t lastSeenMs = 0;
  uint32_t lastAlertMs = 0;
  MatchTier lastAlertTier = MatchTier::None;
  PeerStatus peerStatus = PeerStatus::Normal;
  uint8_t strikes = 0;
  char nickname[kMaxNicknameBytes + 1] = "";
};

struct EncounterRecord {
  uint32_t sequence = 0;
  uint32_t rollingId = 0;
  uint64_t sharedGameMask = 0;
  uint8_t sharedGameCount = 0;
  uint8_t sharedCustomCount = 0;
  uint8_t matchPercent = 0;
  MatchTier tier = MatchTier::None;
  int8_t bestRssi = -90;
  uint32_t accentRgb = 0;
  uint32_t timestampSec = 0;
  bool timeSynced = false;
  char nickname[kMaxNicknameBytes + 1] = "";
};

struct AlertEvent {
  uint32_t sequence = 0;
  uint32_t rollingId = 0;
  MatchResult match;
  int8_t rssi = -70;
  Proximity proximity = Proximity::Near;
  char nickname[kMaxNicknameBytes + 1] = "";
  bool upgraded = false;
  uint8_t strikeCount = 0;
  PeerStatus peerStatus = PeerStatus::Normal;
  bool autoMutedNow = false;
};

struct PeerMemoryEntry {
  uint32_t uid = 0; // 0 = empty slot
  uint8_t strikes = 0;
  PeerStatus status = PeerStatus::Normal;
  uint16_t reserved = 0;
  uint32_t lastOrder = 0;
  char nickname[kMaxNicknameBytes + 1] = "";
};

constexpr size_t kMaxPeerMemory = 32U;
constexpr uint8_t kDefaultStrikeLimit = 3U;
constexpr uint32_t kPeerStoreMagic = 0x52504D31U; // "RPM1"
constexpr uint16_t kPeerStoreVersion = 1U;

struct PeerMemoryStore {
  uint32_t magic = kPeerStoreMagic;
  uint16_t version = kPeerStoreVersion;
  uint16_t reserved = 0;
  uint32_t orderCounter = 0;
  PeerMemoryEntry entries[kMaxPeerMemory] = {};
};

inline Proximity classifyProximity(int8_t rssi) {
  if (rssi >= -58) return Proximity::Close;
  if (rssi >= -74) return Proximity::Near;
  return Proximity::Far;
}

inline const char *proximityText(Proximity proximity) {
  switch (proximity) {
    case Proximity::Close: return "CLOSE";
    case Proximity::Near: return "NEAR";
    default: return "FAR";
  }
}

inline const char *tierBadgeText(MatchTier tier) {
  switch (tier) {
    case MatchTier::Soulmate: return "SOUL SYNC LV.3";
    case MatchTier::Resonance: return "MULTI-MATCH LV.2";
    case MatchTier::Signal: return "SIGNAL LV.1";
    default: return "SCANNING";
  }
}

inline const char *alertModeName(AlertMode mode) {
  switch (mode) {
    case AlertMode::Rim: return "rim";
    case AlertMode::Quiet: return "quiet";
    default: return "full";
  }
}

inline uint16_t peerPolarAngle(uint32_t rollingId) {
  uint32_t h = rollingId * 2654435761U;
  return static_cast<uint16_t>((h ^ (h >> 16)) % 360U);
}

inline MatchResult evaluateMatch(const Profile &local, const PeerBeacon &peer) {
  MatchResult result;
  result.sharedGameMask = local.gameMask & peer.gameMask;
  result.sharedGameCount = static_cast<uint8_t>(popcount64(result.sharedGameMask));

  uint32_t matchedCustom[kMaxCustomTags] = {};
  uint8_t customCount = 0;
  for (size_t i = 0; i < kMaxCustomTags; ++i) {
    const uint32_t mine = local.customTags[i] & 0xFFFFFFU;
    if (!mine) continue;
    bool alreadyCounted = false;
    for (uint8_t k = 0; k < customCount; ++k) {
      if (matchedCustom[k] == mine) {
        alreadyCounted = true;
        break;
      }
    }
    if (alreadyCounted) continue;
    for (size_t j = 0; j < kMaxCustomTags; ++j) {
      if ((peer.customTags[j] & 0xFFFFFFU) == mine) {
        matchedCustom[customCount++] = mine;
        break;
      }
    }
  }
  result.sharedCustomCount = customCount;

  if (result.sharedGameCount == 0 && result.sharedCustomCount == 0) {
    result.tier = MatchTier::None;
    return result;
  }

  if (result.sharedCustomCount >= 1 || result.sharedGameCount >= 3) {
    result.tier = MatchTier::Soulmate;
  } else if (result.sharedGameCount >= 2) {
    result.tier = MatchTier::Resonance;
  } else {
    result.tier = MatchTier::Signal;
  }

  const uint64_t unionMask = local.gameMask | peer.gameMask;
  const unsigned unionCount = popcount64(unionMask);
  uint32_t score = 0;
  if (result.sharedGameCount > 0 && unionCount > 0) {
    const uint32_t jaccard = static_cast<uint32_t>(result.sharedGameCount) * 100U / unionCount;
    const uint32_t baseFloor = result.sharedGameCount >= 3 ? 78U
                             : result.sharedGameCount == 2 ? 62U
                             : 42U;
    score = jaccard > baseFloor ? jaccard : (jaccard + baseFloor) / 2U;
  }
  if (result.sharedCustomCount > 0) {
    const uint32_t boost = static_cast<uint32_t>(result.sharedCustomCount) * 35U;
    score = score + boost;
    if (score < 88U) score = 88U;
  }
  if (score > 100U) score = 100U;
  if (score < 1U) score = 1U;
  result.matchPercent = static_cast<uint8_t>(score);

  uint64_t remaining = result.sharedGameMask;
  const int first = lowestBit64(remaining);
  if (first >= 0) {
    result.primaryGameBit = static_cast<int8_t>(first);
    remaining &= ~(1ULL << first);
    const int second = lowestBit64(remaining);
    if (second >= 0) result.secondaryGameBit = static_cast<int8_t>(second);
  }

  if (peer.accentRgb != 0) {
    result.accentColor565 = rgb888To565(peer.accentRgb);
    if (const GameDescriptor *game = result.primaryGameBit >= 0 ? findGame(static_cast<uint8_t>(result.primaryGameBit)) : nullptr) {
      result.secondaryColor565 = game->secondaryColor;
    } else {
      result.secondaryColor565 = 0xF5C8;
    }
  } else if (const GameDescriptor *game = result.primaryGameBit >= 0 ? findGame(static_cast<uint8_t>(result.primaryGameBit)) : nullptr) {
    result.accentColor565 = game->primaryColor;
    result.secondaryColor565 = game->secondaryColor;
  } else {
    // Custom-tag-only resonance: radiant starlight gold & aurora cyan.
    result.accentColor565 = 0xF687;
    result.secondaryColor565 = 0x3EDF;
  }

  return result;
}

class RadarEngine {
 public:
  static constexpr size_t kMaxTracks = 12U;
  static constexpr size_t kMaxHistory = 32U;
  static constexpr uint32_t kTrackTimeoutMs = 25000U;
  static constexpr uint32_t kAlertCooldownMs = 300000U; // Must be away >= 5 min to count as a new encounter

  void reset() {
    for (auto &t : tracks_) t = LivePeerTrack{};
    for (auto &c : cooldowns_) c = CooldownEntry{};
    for (auto &h : history_) h = EncounterRecord{};
    for (auto &m : peerMemory_) m = PeerMemoryEntry{};
    cooldownHead_ = 0;
    historyHead_ = 0;
    historyCount_ = 0;
    encounterSequence_ = 0;
    peerOrderCounter_ = 0;
    peerMemoryDirty_ = false;
  }

  void clearHistory() {
    for (auto &c : cooldowns_) c = CooldownEntry{};
    for (auto &h : history_) h = EncounterRecord{};
    cooldownHead_ = 0;
    historyHead_ = 0;
    historyCount_ = 0;
    encounterSequence_ = 0;
  }

  void exportPeerMemory(PeerMemoryStore &out) const {
    out = PeerMemoryStore{};
    out.magic = kPeerStoreMagic;
    out.version = kPeerStoreVersion;
    out.orderCounter = peerOrderCounter_;
    for (size_t i = 0; i < kMaxPeerMemory; ++i) {
      out.entries[i] = peerMemory_[i];
    }
  }

  bool importPeerMemory(const PeerMemoryStore &in) {
    if (in.magic != kPeerStoreMagic || in.version != kPeerStoreVersion) return false;
    for (auto &m : peerMemory_) m = PeerMemoryEntry{};
    peerOrderCounter_ = in.orderCounter;
    for (size_t i = 0; i < kMaxPeerMemory; ++i) {
      if (in.entries[i].uid == 0) continue;
      PeerMemoryEntry clean = in.entries[i];
      if (static_cast<uint8_t>(clean.status) > static_cast<uint8_t>(PeerStatus::Whitelisted)) {
        clean.status = PeerStatus::Normal;
      }
      clean.reserved = 0;
      char safeNick[kMaxNicknameBytes + 1] = {};
      copyUtf8Bounded(safeNick, kMaxNicknameBytes, clean.nickname);
      memcpy(clean.nickname, safeNick, sizeof(clean.nickname));
      peerMemory_[i] = clean;
      if (clean.lastOrder > peerOrderCounter_) peerOrderCounter_ = clean.lastOrder;
    }
    peerMemoryDirty_ = false;
    return true;
  }

  bool consumePeerMemoryDirty() {
    const bool dirty = peerMemoryDirty_;
    peerMemoryDirty_ = false;
    return dirty;
  }

  bool setPeerStatus(uint32_t uid, PeerStatus status, const char *nickname = nullptr) {
    if (uid == 0) return false;
    PeerMemoryEntry *mem = findPeerMemory(uid);
    if (!mem) mem = allocatePeerMemory(uid);
    if (!mem) return false;
    mem->uid = uid;
    mem->status = status;
    mem->lastOrder = ++peerOrderCounter_;
    if (status == PeerStatus::Normal) {
      mem->strikes = 0;
      clearCooldown(uid);
    } else if (status == PeerStatus::Whitelisted) {
      clearCooldown(uid);
    }
    if (nickname && nickname[0] != '\0') {
      copyUtf8Bounded(mem->nickname, kMaxNicknameBytes, nickname);
    }
    if (LivePeerTrack *track = findTrack(uid)) {
      track->peerStatus = mem->status;
      track->strikes = mem->strikes;
    }
    peerMemoryDirty_ = true;
    return true;
  }

  bool deletePeerMemory(uint32_t uid) {
    if (uid == 0) return false;
    PeerMemoryEntry *mem = findPeerMemory(uid);
    if (!mem) return false;
    *mem = PeerMemoryEntry{};
    clearCooldown(uid);
    if (LivePeerTrack *track = findTrack(uid)) {
      track->peerStatus = PeerStatus::Normal;
      track->strikes = 0;
    }
    peerMemoryDirty_ = true;
    return true;
  }

  size_t clearPeerMemory(bool includeWhitelisted = false) {
    size_t removed = 0;
    for (auto &m : peerMemory_) {
      if (m.uid == 0) continue;
      if (!includeWhitelisted && m.status == PeerStatus::Whitelisted) continue;
      clearCooldown(m.uid);
      if (LivePeerTrack *track = findTrack(m.uid)) {
        track->peerStatus = PeerStatus::Normal;
        track->strikes = 0;
      }
      m = PeerMemoryEntry{};
      ++removed;
    }
    if (removed > 0) peerMemoryDirty_ = true;
    return removed;
  }

  bool getPeerStatus(uint32_t uid, PeerStatus &status, uint8_t &strikes) const {
    for (const auto &m : peerMemory_) {
      if (m.uid != 0 && m.uid == uid) {
        status = m.status;
        strikes = m.strikes;
        return true;
      }
    }
    status = PeerStatus::Normal;
    strikes = 0;
    return false;
  }

  size_t copyPeerMemory(PeerMemoryEntry *out, size_t capacity) const {
    if (!out || capacity == 0) return 0;
    size_t count = 0;
    for (const auto &m : peerMemory_) {
      if (m.uid != 0 && count < capacity) out[count++] = m;
    }
    // Sort newest lastOrder first (insertion sort, max 32 entries, zero allocations).
    for (size_t i = 1; i < count; ++i) {
      const PeerMemoryEntry key = out[i];
      size_t j = i;
      while (j > 0 && out[j - 1].lastOrder < key.lastOrder) {
        out[j] = out[j - 1];
        --j;
      }
      out[j] = key;
    }
    return count;
  }

  size_t mutedPeerCount() const {
    size_t count = 0;
    for (const auto &m : peerMemory_) {
      if (m.uid != 0 && m.status == PeerStatus::Muted) ++count;
    }
    return count;
  }

  size_t whitelistedPeerCount() const {
    size_t count = 0;
    for (const auto &m : peerMemory_) {
      if (m.uid != 0 && m.status == PeerStatus::Whitelisted) ++count;
    }
    return count;
  }

  void prune(uint32_t nowMs) {
    for (auto &track : tracks_) {
      if (track.occupied && nowMs - track.lastSeenMs >= kTrackTimeoutMs) {
        track.occupied = false;
      }
    }
  }

  // Returns true if a new or upgraded alert should be surfaced to the UI/audio layer.
  // Enforces presence suppression (no repeated alerts while peer stays continuously nearby)
  // and default three-strikes-out auto-muting unless manually whitelisted.
  bool ingest(const Profile &local, const PeerBeacon &peer, int8_t rssi,
              uint32_t nowMs, uint32_t timestampSec, bool timeSynced,
              AlertEvent &outAlert, bool recordPeerMemory = true) {
    if (!peer.hasAdv || peer.rollingId == 0) return false;
    prune(nowMs);

    const MatchResult match = evaluateMatch(local, peer);
    if (match.tier == MatchTier::None) return false;

    PeerMemoryEntry *mem = recordPeerMemory ? findPeerMemory(peer.rollingId) : nullptr;
    const PeerStatus existingStatus = mem ? mem->status : PeerStatus::Normal;
    const uint8_t existingStrikes = mem ? mem->strikes : 0U;

    LivePeerTrack *track = findTrack(peer.rollingId);
    if (!track) {
      track = allocateTrack(nowMs);
      track->occupied = true;
      track->rollingId = peer.rollingId;
      track->angleDeg = peerPolarAngle(peer.rollingId);
      track->firstSeenMs = nowMs;
      track->rssi = rssi;
      track->lastAlertMs = 0;
      track->lastAlertTier = MatchTier::None;
      track->nickname[0] = '\0';
    } else {
      const int filtered = (static_cast<int>(track->rssi) * 3 + static_cast<int>(rssi)) / 4;
      track->rssi = static_cast<int8_t>(filtered);
    }

    track->lastSeenMs = nowMs;
    track->sharedGameMask = match.sharedGameMask;
    track->sharedGameCount = match.sharedGameCount;
    track->sharedCustomCount = match.sharedCustomCount;
    track->matchPercent = match.matchPercent;
    track->tier = match.tier;
    track->primaryGameBit = match.primaryGameBit;
    track->accentColor565 = match.accentColor565;
    track->secondaryColor565 = match.secondaryColor565;
    track->peerStatus = existingStatus;
    track->strikes = existingStrikes;
    if (peer.nickname[0] != '\0') {
      copyUtf8Bounded(track->nickname, kMaxNicknameBytes, peer.nickname);
    }

    CooldownEntry *cooldown = findCooldown(peer.rollingId);

    // Muted peer (auto-muted on 3rd strike or manually muted): keep live presence & LRU hot in RAM,
    // never flash, never beep, never spam encounter history, and never write Flash on steady beacons.
    if (existingStatus == PeerStatus::Muted) {
      if (cooldown) cooldown->lastSeenMs = nowMs;
      if (mem) {
        mem->lastOrder = ++peerOrderCounter_;
        if (mem->nickname[0] == '\0' && track->nickname[0] != '\0') {
          copyUtf8Bounded(mem->nickname, kMaxNicknameBytes, track->nickname);
        }
      }
      return false;
    }

    // Presence suppression: peer must be absent for >= kAlertCooldownMs to count as a new encounter.
    const bool awayLongEnough = (cooldown == nullptr) ||
                                (nowMs - cooldown->lastSeenMs >= kAlertCooldownMs);
    const bool cooledDown = awayLongEnough &&
                            ((cooldown == nullptr) || (nowMs - cooldown->lastAlertMs >= kAlertCooldownMs));
    const bool tierUpgraded = (cooldown != nullptr && !cooledDown &&
                               static_cast<uint8_t>(match.tier) > static_cast<uint8_t>(cooldown->lastTier));

    if (!cooledDown && !tierUpgraded) {
      if (cooldown) cooldown->lastSeenMs = nowMs;
      updateRecentHistory(peer.rollingId, match, track->rssi, peer.accentRgb, track->nickname);
      return false;
    }

    bool autoMutedNow = false;
    uint8_t strikeCount = existingStrikes;
    PeerStatus finalStatus = existingStatus;

    if (tierUpgraded) {
      updateRecentHistory(peer.rollingId, match, track->rssi, peer.accentRgb, track->nickname);
      if (mem && track->nickname[0] != '\0' && strcmp(mem->nickname, track->nickname) != 0) {
        copyUtf8Bounded(mem->nickname, kMaxNicknameBytes, track->nickname);
        peerMemoryDirty_ = true;
      }
    } else {
      if (recordPeerMemory) {
        if (!mem) mem = allocatePeerMemory(peer.rollingId);
        if (mem) {
          mem->uid = peer.rollingId;
          if (mem->strikes < 255U) ++mem->strikes;
          mem->lastOrder = ++peerOrderCounter_;
          if (track->nickname[0] != '\0') {
            copyUtf8Bounded(mem->nickname, kMaxNicknameBytes, track->nickname);
          }
          if (mem->status == PeerStatus::Normal && mem->strikes >= kDefaultStrikeLimit) {
            mem->status = PeerStatus::Muted;
            autoMutedNow = true;
          }
          strikeCount = mem->strikes;
          finalStatus = mem->status;
          peerMemoryDirty_ = true;
        }
      }
      ++encounterSequence_;
      EncounterRecord rec;
      rec.sequence = encounterSequence_;
      rec.rollingId = peer.rollingId;
      rec.sharedGameMask = match.sharedGameMask;
      rec.sharedGameCount = match.sharedGameCount;
      rec.sharedCustomCount = match.sharedCustomCount;
      rec.matchPercent = match.matchPercent;
      rec.tier = match.tier;
      rec.bestRssi = track->rssi;
      rec.accentRgb = peer.accentRgb;
      rec.timestampSec = timestampSec;
      rec.timeSynced = timeSynced;
      copyUtf8Bounded(rec.nickname, kMaxNicknameBytes, track->nickname);
      pushHistory(rec);
    }

    if (!cooldown) {
      cooldown = &cooldowns_[cooldownHead_];
      cooldownHead_ = (cooldownHead_ + 1U) % kMaxHistory;
      cooldown->occupied = true;
      cooldown->rollingId = peer.rollingId;
    }
    cooldown->lastAlertMs = nowMs;
    cooldown->lastSeenMs = nowMs;
    cooldown->lastTier = match.tier;
    track->lastAlertMs = nowMs;
    track->lastAlertTier = match.tier;
    track->peerStatus = finalStatus;
    track->strikes = strikeCount;

    outAlert.sequence = encounterSequence_;
    outAlert.rollingId = peer.rollingId;
    outAlert.match = match;
    outAlert.rssi = track->rssi;
    outAlert.proximity = classifyProximity(track->rssi);
    copyUtf8Bounded(outAlert.nickname, kMaxNicknameBytes, track->nickname);
    outAlert.upgraded = tierUpgraded;
    outAlert.strikeCount = strikeCount;
    outAlert.peerStatus = finalStatus;
    outAlert.autoMutedNow = autoMutedNow;
    return true;
  }

  size_t activeTrackCount(uint32_t nowMs) {
    prune(nowMs);
    size_t count = 0;
    for (const auto &track : tracks_) {
      if (track.occupied) ++count;
    }
    return count;
  }

  size_t copyActiveTracks(LivePeerTrack *out, size_t capacity, uint32_t nowMs) {
    prune(nowMs);
    size_t written = 0;
    for (const auto &track : tracks_) {
      if (track.occupied && written < capacity) out[written++] = track;
    }
    return written;
  }

  size_t historyCount() const { return historyCount_; }
  uint32_t totalEncounters() const { return encounterSequence_; }

  // Index 0 is the most recent encounter.
  bool getHistory(size_t recentIndex, EncounterRecord &out) const {
    if (recentIndex >= historyCount_) return false;
    const size_t idx = (historyHead_ + kMaxHistory - 1U - recentIndex) % kMaxHistory;
    out = history_[idx];
    return true;
  }

 private:
  struct CooldownEntry {
    bool occupied = false;
    uint32_t rollingId = 0;
    uint32_t lastAlertMs = 0;
    uint32_t lastSeenMs = 0;
    MatchTier lastTier = MatchTier::None;
  };

  CooldownEntry *findCooldown(uint32_t rollingId) {
    for (auto &entry : cooldowns_) {
      if (entry.occupied && entry.rollingId == rollingId) return &entry;
    }
    return nullptr;
  }

  void clearCooldown(uint32_t rollingId) {
    for (auto &entry : cooldowns_) {
      if (entry.occupied && entry.rollingId == rollingId) {
        entry = CooldownEntry{};
      }
    }
  }

  PeerMemoryEntry *findPeerMemory(uint32_t uid) {
    for (auto &entry : peerMemory_) {
      if (entry.uid != 0 && entry.uid == uid) return &entry;
    }
    return nullptr;
  }

  // Allocate empty peer slot, or evict oldest non-whitelisted entry (Normal before Muted).
  PeerMemoryEntry *allocatePeerMemory(uint32_t uid) {
    for (auto &entry : peerMemory_) {
      if (entry.uid == 0) {
        entry = PeerMemoryEntry{};
        entry.uid = uid;
        return &entry;
      }
    }
    PeerMemoryEntry *victimNormal = nullptr;
    PeerMemoryEntry *victimMuted = nullptr;
    for (auto &entry : peerMemory_) {
      if (entry.status == PeerStatus::Normal) {
        if (!victimNormal || entry.lastOrder < victimNormal->lastOrder) victimNormal = &entry;
      } else if (entry.status == PeerStatus::Muted) {
        if (!victimMuted || entry.lastOrder < victimMuted->lastOrder) victimMuted = &entry;
      }
    }
    PeerMemoryEntry *chosen = victimNormal ? victimNormal : victimMuted;
    if (!chosen) return nullptr; // All 32 slots protected by Whitelist
    *chosen = PeerMemoryEntry{};
    chosen->uid = uid;
    return chosen;
  }

  LivePeerTrack *findTrack(uint32_t rollingId) {
    for (auto &track : tracks_) {
      if (track.occupied && track.rollingId == rollingId) return &track;
    }
    return nullptr;
  }

  LivePeerTrack *allocateTrack(uint32_t nowMs) {
    for (auto &track : tracks_) {
      if (!track.occupied) return &track;
    }
    // Evict the oldest unseen track.
    LivePeerTrack *oldest = &tracks_[0];
    uint32_t maxAge = nowMs - tracks_[0].lastSeenMs;
    for (size_t i = 1; i < kMaxTracks; ++i) {
      const uint32_t age = nowMs - tracks_[i].lastSeenMs;
      if (age > maxAge) {
        maxAge = age;
        oldest = &tracks_[i];
      }
    }
    return oldest;
  }

  void pushHistory(const EncounterRecord &rec) {
    history_[historyHead_] = rec;
    historyHead_ = (historyHead_ + 1U) % kMaxHistory;
    if (historyCount_ < kMaxHistory) ++historyCount_;
  }

  void updateRecentHistory(uint32_t rollingId, const MatchResult &match, int8_t rssi,
                           uint32_t accentRgb, const char *nickname) {
    for (size_t i = 0; i < historyCount_; ++i) {
      const size_t idx = (historyHead_ + kMaxHistory - 1U - i) % kMaxHistory;
      if (history_[idx].rollingId == rollingId) {
        if (static_cast<uint8_t>(match.tier) >= static_cast<uint8_t>(history_[idx].tier)) {
          history_[idx].sharedGameMask = match.sharedGameMask;
          history_[idx].sharedGameCount = match.sharedGameCount;
          history_[idx].sharedCustomCount = match.sharedCustomCount;
          history_[idx].matchPercent = match.matchPercent;
          history_[idx].tier = match.tier;
        }
        if (rssi > history_[idx].bestRssi) history_[idx].bestRssi = rssi;
        if (accentRgb != 0) history_[idx].accentRgb = accentRgb;
        if (nickname && nickname[0] != '\0') {
          copyUtf8Bounded(history_[idx].nickname, kMaxNicknameBytes, nickname);
        }
        return;
      }
    }
  }

  LivePeerTrack tracks_[kMaxTracks] = {};
  CooldownEntry cooldowns_[kMaxHistory] = {};
  EncounterRecord history_[kMaxHistory] = {};
  PeerMemoryEntry peerMemory_[kMaxPeerMemory] = {};
  size_t cooldownHead_ = 0;
  size_t historyHead_ = 0;
  size_t historyCount_ = 0;
  uint32_t encounterSequence_ = 0;
  uint32_t peerOrderCounter_ = 0;
  bool peerMemoryDirty_ = false;
};

}  // namespace BadgeRadar
