#pragma once

#include <Arduino.h>
#include <esp32-hal-alloc-ble-mem.h>
#include <atomic>
#include <string.h>
#include <esp_bt.h>
#include <esp_random.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <host/ble_hs_id.h>
#include <host/util/util.h>
#include "radar_protocol.h"

extern "C" void ble_store_config_init(void);

namespace BadgeRadar {

// Zero-allocation Core 0 NimBLE broadcaster + duty-cycled active observer.
// Filters incoming BLE traffic immediately by BadgeRadar magic bytes so crowded
// convention halls never fragment heap memory or stall Core 1 panel rendering.
class BleRadio {
 public:
  static constexpr uint32_t kDefaultScanPeriodMs = 3000U;
  static constexpr uint16_t kDefaultScanDurationMs = 360U;

  struct RawPacket {
    uint8_t addr[6] = {};
    uint8_t eventType = 0;
    int8_t rssi = -100;
    uint8_t length = 0;
    uint8_t data[kMaxBlePacketBytes] = {};
  };

  void configureUid(uint32_t uid) {
    badgeUid_ = uid ? uid : 1U;
  }

  void setScanTiming(uint32_t periodMs, uint16_t durationMs) {
    scanPeriodMs_ = periodMs >= 800U ? periodMs : 800U;
    scanDurationMs_ = durationMs >= 120U ? durationMs : 120U;
  }

  bool ok() const { return synced_.load(std::memory_order_acquire); }
  bool active() const { return enabled_ && ok(); }
  bool advActive() const { return ok() && ble_gap_adv_active() != 0; }
  int lastAdvRc() const { return lastAdvRc_; }
  int lastScanRc() const { return lastScanRc_; }
  uint32_t rawRxCount() const { return rawRxCount_.load(std::memory_order_relaxed); }
  uint32_t badgeUid() const { return badgeUid_; }
  uint32_t rollingId() const { return badgeUid_; }
  void copyAddr(uint8_t out[6]) const { memcpy(out, advAddr_, 6); }

  bool setEnabled(bool want, const Profile &profile, uint32_t nowMs) {
    profile_ = profile;
    if (!want) {
      enabled_ = false;
      if (ok()) stopRadio();
      return true;
    }
    if (!initialized_ && !initStack()) return false;
    if (!ok()) return false;
    enabled_ = true;
    configureStaticAddress();
    lastScanStartMs_ = nowMs - scanPeriodMs_;
    return startAdvertising();
  }

  void updateProfile(const Profile &profile, uint32_t) {
    profile_ = profile;
    if (!active()) return;
    startAdvertising();
  }

  void stop() {
    enabled_ = false;
    if (ok()) stopRadio();
  }

  // Called cooperatively from Core 1 loop(): handles duty-cycled active scanning
  // and ADV + ScanResp reassembly.
  template <typename OnBeacon>
  void poll(uint32_t nowMs, OnBeacon onBeacon) {
    if (!active()) return;

    if (!scanning_.load(std::memory_order_acquire) && nowMs - lastScanStartMs_ >= scanPeriodMs_) {
      lastScanStartMs_ = nowMs;
      startScanWindow();
    }

    RawPacket raw;
    unsigned budget = 0;
    while (budget++ < 16U && popPacket(raw)) {
      handleRawPacket(raw, nowMs, onBeacon);
    }
  }

 private:
  static constexpr size_t kQueueSize = 16U;
  static constexpr size_t kAssemblySlots = 16U;
  static constexpr uint32_t kAssemblyTtlMs = 8000U;

  struct AssemblySlot {
    bool occupied = false;
    uint8_t addr[6] = {};
    uint32_t updatedMs = 0;
    int8_t rssi = -90;
    PeerBeacon beacon;
  };

  static BleRadio *instance() { return instance_; }

  static void hostTask(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
  }

  static void onReset(int) {
    if (auto *self = instance()) {
      self->synced_.store(false, std::memory_order_release);
      self->scanning_.store(false, std::memory_order_release);
    }
  }

  static void onSync() {
    auto *self = instance();
    if (!self) return;
    ble_hs_util_ensure_addr(0);
    self->synced_.store(true, std::memory_order_release);
  }

  static int onGapEvent(struct ble_gap_event *event, void *) {
    auto *self = instance();
    if (!self || !event) return 0;
    if (event->type == BLE_GAP_EVENT_DISC) {
      self->rawRxCount_.fetch_add(1U, std::memory_order_relaxed);
      const auto &disc = event->disc;
      if (disc.length_data > 0 && disc.length_data <= kMaxBlePacketBytes &&
          looksLikeBadgePacket(disc.data, disc.length_data)) {
        RawPacket pkt;
        memcpy(pkt.addr, disc.addr.val, 6);
        pkt.eventType = disc.event_type;
        pkt.rssi = disc.rssi;
        pkt.length = disc.length_data;
        memcpy(pkt.data, disc.data, disc.length_data);
        self->pushPacket(pkt);
      }
      return 0;
    }
    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
      self->scanning_.store(false, std::memory_order_release);
      return 0;
    }
    if (event->type == BLE_GAP_EVENT_ADV_COMPLETE) {
      return 0;
    }
    return 0;
  }

  bool initStack() {
    instance_ = this;
    synced_.store(false, std::memory_order_release);
    scanning_.store(false, std::memory_order_release);
    if (nimble_port_init() != ESP_OK) return false;
    ble_hs_cfg.reset_cb = onReset;
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 0;
    ble_store_config_init();
    nimble_port_freertos_init(hostTask);
    const uint32_t started = millis();
    while (!synced_.load(std::memory_order_acquire) && millis() - started < 2000U) {
      delay(5);
    }
    if (!synced_.load(std::memory_order_acquire)) return false;
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P6);
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, ESP_PWR_LVL_P6);
    initialized_ = true;
    return true;
  }

  void stopRadio() {
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    if (ble_gap_adv_active()) ble_gap_adv_stop();
    scanning_.store(false, std::memory_order_release);
  }

  void configureStaticAddress() {
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    if (ble_gap_adv_active()) ble_gap_adv_stop();
    scanning_.store(false, std::memory_order_release);

    // Deterministic BLE Static Random Address derived from the persistent badge UID
    // (top two MSB of addr[5] set to 11 per BLE Core Spec Vol 6 Part B §1.3.2.1).
    uint8_t addr[6] = {
        static_cast<uint8_t>(badgeUid_ & 0xFFU),
        static_cast<uint8_t>((badgeUid_ >> 8) & 0xFFU),
        static_cast<uint8_t>((badgeUid_ >> 16) & 0xFFU),
        static_cast<uint8_t>((badgeUid_ >> 24) & 0xFFU),
        0x5AU,
        static_cast<uint8_t>(0xC0U | ((badgeUid_ ^ (badgeUid_ >> 13)) & 0x3FU)),
    };
    if (ble_hs_id_set_rnd(addr) == 0) {
      ownAddrType_ = BLE_OWN_ADDR_RANDOM;
      memcpy(advAddr_, addr, 6);
    } else {
      ownAddrType_ = BLE_OWN_ADDR_PUBLIC;
      ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, advAddr_, nullptr);
    }
  }

  bool startAdvertising() {
    if (!ok()) return false;
    if (ble_gap_adv_active()) ble_gap_adv_stop();

    uint8_t adv[kMaxBlePacketBytes] = {};
    uint8_t rsp[kMaxBlePacketBytes] = {};
    const size_t advLen = encodeAdvPacket(profile_, badgeUid_, adv);
    const size_t rspLen = encodeScanResponsePacket(profile_, rsp);

    lastAdvRc_ = ble_gap_adv_set_data(adv, static_cast<uint8_t>(advLen));
    if (lastAdvRc_ != 0) return false;
    lastAdvRc_ = ble_gap_adv_rsp_set_data(rsp, static_cast<uint8_t>(rspLen));
    if (lastAdvRc_ != 0) return false;

    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_NON;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = 320;  // 200 ms (faster discovery & cleaner RF visibility)
    params.itvl_max = 480;  // 300 ms
    lastAdvRc_ = ble_gap_adv_start(ownAddrType_, nullptr, BLE_HS_FOREVER, &params, onGapEvent, nullptr);
    return lastAdvRc_ == 0 || lastAdvRc_ == BLE_HS_EALREADY;
  }

  void startScanWindow() {
    if (!ok() || ble_gap_disc_active()) return;
    ble_gap_disc_params params = {};
    params.itvl = 80;              // 50 ms
    params.window = 60;            // 37.5 ms active listen within the short burst
    params.filter_policy = BLE_HCI_SCAN_FILT_NO_WL;
    params.limited = 0;
    params.passive = 0;            // Active scan requests 31-byte Scan Response (nickname + tags 3..4)
    params.filter_duplicates = 0;  // Keep scan response frames paired with ADV frames
    scanning_.store(true, std::memory_order_release);
    lastScanRc_ = ble_gap_disc(ownAddrType_, scanDurationMs_, &params, onGapEvent, nullptr);
    if (lastScanRc_ != 0) scanning_.store(false, std::memory_order_release);
  }

  void pushPacket(const RawPacket &pkt) {
    const uint32_t head = queueHead_.load(std::memory_order_relaxed);
    const uint32_t next = (head + 1U) % kQueueSize;
    if (next == queueTail_.load(std::memory_order_acquire)) return; // Drop cleanly if full
    queue_[head] = pkt;
    queueHead_.store(next, std::memory_order_release);
  }

  bool popPacket(RawPacket &out) {
    const uint32_t tail = queueTail_.load(std::memory_order_relaxed);
    if (tail == queueHead_.load(std::memory_order_acquire)) return false;
    out = queue_[tail];
    queueTail_.store((tail + 1U) % kQueueSize, std::memory_order_release);
    return true;
  }

  AssemblySlot *findOrAllocAssembly(const uint8_t addr[6], uint32_t nowMs) {
    AssemblySlot *empty = nullptr;
    AssemblySlot *oldest = &assembly_[0];
    uint32_t maxAge = 0;
    for (auto &slot : assembly_) {
      if (slot.occupied && nowMs - slot.updatedMs >= kAssemblyTtlMs) slot.occupied = false;
      if (slot.occupied && memcmp(slot.addr, addr, 6) == 0) return &slot;
      if (!slot.occupied && !empty) empty = &slot;
      if (slot.occupied) {
        const uint32_t age = nowMs - slot.updatedMs;
        if (age >= maxAge) {
          maxAge = age;
          oldest = &slot;
        }
      }
    }
    AssemblySlot *chosen = empty ? empty : oldest;
    *chosen = AssemblySlot{};
    chosen->occupied = true;
    memcpy(chosen->addr, addr, 6);
    chosen->updatedMs = nowMs;
    return chosen;
  }

  template <typename OnBeacon>
  void handleRawPacket(const RawPacket &raw, uint32_t nowMs, OnBeacon &onBeacon) {
    AssemblySlot *slot = findOrAllocAssembly(raw.addr, nowMs);
    slot->updatedMs = nowMs;
    slot->rssi = raw.rssi;

    bool decoded = false;
    if (decodeAdvPacket(raw.data, raw.length, slot->beacon)) {
      if (slot->beacon.rollingId == badgeUid_) return; // Ignore own echo if any
      decoded = true;
    } else if (decodeScanResponsePacket(raw.data, raw.length, slot->beacon)) {
      decoded = true;
    }

    if (decoded && slot->beacon.hasAdv) {
      onBeacon(slot->beacon, slot->rssi);
    }
  }

  static inline BleRadio *instance_ = nullptr;
  bool initialized_ = false;
  bool enabled_ = false;
  uint8_t ownAddrType_ = BLE_OWN_ADDR_PUBLIC;
  uint8_t advAddr_[6] = {};
  int lastAdvRc_ = 0;
  int lastScanRc_ = 0;
  uint32_t badgeUid_ = 1U;
  uint32_t lastScanStartMs_ = 0;
  uint32_t scanPeriodMs_ = kDefaultScanPeriodMs;
  uint16_t scanDurationMs_ = kDefaultScanDurationMs;
  Profile profile_;

  std::atomic<bool> synced_{false};
  std::atomic<bool> scanning_{false};
  std::atomic<uint32_t> rawRxCount_{0};
  std::atomic<uint32_t> queueHead_{0};
  std::atomic<uint32_t> queueTail_{0};
  RawPacket queue_[kQueueSize];
  AssemblySlot assembly_[kAssemblySlots];
};

}  // namespace BadgeRadar
