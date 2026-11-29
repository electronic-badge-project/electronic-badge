#include <Arduino.h>
#include <Wire.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "pin_config.h"
#include "XPowersLib.h"
#include "TouchDrvCSTXXX.hpp"
#include "databus/Arduino_ESP32QSPI.h"
#include "display/Arduino_CO5300.h"
#include "canvas/Arduino_Canvas.h"
#include "auto_sleep.h"
#include "power_off.h"
#include "picture_animation.h"
#include "gravity_sensor.h"
#include "boot_animation.h"
#include "native_menu.h"
#include "battery_status.h"
#include "picture_player.h"
#include "touch_gesture.h"
#include "radar_protocol.h"
#include "radar_matcher.h"
#include "radar_graphics.h"
#include "radar_ble.h"
#include "sfx_format.h"
#include "badge_audio.h"
#include "upload_commit.h"
#include <driver/gpio.h>
#include <algorithm>
#include <vector>
#include "jpeg_decoder.h"

namespace {
constexpr size_t kFrameBytes = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
constexpr size_t kChunkBytes = 4096;
constexpr uint32_t kMaxSlot = BadgeJpeg::kMaxSlot;
constexpr uint32_t kChunkTimeout = 10000;
constexpr uint32_t kTransferTimeout = 90000;
constexpr char kTemporary[] = "/upload.tmp";
constexpr char kSfxTemporary[] = "/sfx.tmp";
static_assert(kFrameBytes == 434312, "Host and panel geometry must agree");
constexpr uint8_t kBootPin = 0; // ESP32-S3 BOOT is GPIO0.
constexpr uint16_t kIntervals[] = {2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600};
constexpr uint32_t kSleepIntervals[] = {0, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600, 7200, 14400, 28800, 43200, 86400};
constexpr uint16_t kRotationPeriods[] = {8, 12, 18, 24, 36, 60, 90, 120};
constexpr uint8_t kTearingPin = 13; // 1.75C schematic: GPIO13 -> LCD_TE.
constexpr const char *kTransitions[] = {"direct", "fade", "slide", "ripple"};
constexpr const char *kMotions[] = {"off", "shift", "rotate", "gravity"};


BadgeQSPI bus(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 gfx(&bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 6, 0, 0, 0);
PanelScan panelScan;
PictureAnimation animation(gfx, bus, panelScan);
badge_boot::Animation bootAnimation;
bool animationOk = false;
// getPoint() maps I2C/ACK errors to zero points; zero is not proof of release.
class SleepAwareTouch final : public TouchDrvCST92xx {
 public:
  bool confirmedRelease() {
    uint8_t report[CST92XX_MAX_FINGER_NUM * 5 + 5];
    uint8_t command[] = {highByte(CST92XX_READ_COMMAND), lowByte(CST92XX_READ_COMMAND), CST92XX_ACK};
    if (comm->writeThenRead(command, 2, report, sizeof(report)) != 0 ||
        comm->writeBuffer(command, sizeof(command)) != 0 || report[6] != CST92XX_ACK) return false;
    const uint8_t count = report[5] & 0x7f;
    if (count > CST92XX_MAX_FINGER_NUM) return false;
    for (uint8_t i = 0; i < count; ++i) {
      const uint8_t contact = report[i * 5 + (i ? 2 : 0)];
      // Vendor parseFingerData uses event 0x06 for pressed; only an explicit
      // release (0x00) with a valid finger ID can clear the sleep gate.
      if ((contact >> 4) >= CST92XX_MAX_FINGER_NUM || (contact & 0x0f) != 0) return false;
    }
    return true;
  }
};
SleepAwareTouch touch;
XPowersPMU power;
GravitySensor gravity;
Preferences preferences;

// Bind the existing PSRAM frame without allocating or initializing the panel.
class FrameCanvas : public Arduino_Canvas {
 public:
  explicit FrameCanvas(uint8_t *buffer) : Arduino_Canvas(LCD_WIDTH, LCD_HEIGHT, nullptr) {
    _framebuffer = reinterpret_cast<uint16_t *>(buffer);
  }
  ~FrameCanvas() { _framebuffer = nullptr; }
};
uint8_t *frame = nullptr;
uint8_t ioBuffer[kChunkBytes];
uint32_t crcTable[256];
struct SlotEntry { int32_t slot; uint32_t bytes; uint32_t storedCrc; uint32_t transferCrc; };
std::vector<SlotEntry> catalog;
std::vector<int32_t> catalogIds;
uint32_t catalogRevision = 0;
uint64_t catalogBytes = 0;
String catalogJson;
uint32_t catalogJsonCrc = 0;
bool catalogOk = false;
BadgeJpegDecoder jpegDecoder;
uint32_t loadUs = 0, decodeUs = 0;
size_t storageTotal = 0, storageUsed = 0;
int64_t nextSlotId = 0;
bool displayOk = false;
bool touchOk = false;
bool storageOk = false;
bool preferencesOk = false;
bool pmuOk = false;
bool pmicPowerKeyActive = false;
bool pmicPowerOffReady = false;
enum class PowerOffReason { None, ManualSleep, AutomaticTimeout, ScreenOffBattery };
PowerOffReason pendingPowerOff = PowerOffReason::None;
bool autoPowerOffBlocked = false;
bool sleeping = false;
uint8_t brightness = 80;
int current = -1;
uint32_t currentCrc = 0;
bool menuOpen = false;
PicturePlayer player;
TouchGesture gesture;
BatteryStatus menuBattery;
MenuPage menuPage = MenuPage::Main;
AutoSleep autoSleep;
bool slideshowEnabled = false;
uint16_t slideshowInterval = 10;
uint32_t slideshowStarted = 0;
const char *slideshowError = "";
volatile bool touchInterrupt = false;
bool fingerDown = false;
uint32_t fingerLastEvent = 0;
int16_t fingerLastX = 0, fingerLastY = 0;
bool suppressTouch = false;
uint32_t touchSuppressedAt = 0;
char commandLine[192];
size_t commandLength = 0;
bool commandInvalid = false;
uint32_t commandLastByte = 0;

BadgeRadar::Profile radarProfile;
BadgeRadar::RadarEngine radarEngine;
BadgeRadar::BleRadio radarBle;
uint32_t radarBadgeUid = 1U;
bool radarEnabled = false;
BadgeRadar::AlertMode radarAlertMode = BadgeRadar::AlertMode::Full;
bool radarStandbyEnabled = false;
bool radarStandbyActive = false;
bool standbyPulseWake = false;
uint8_t radarWakeMode = 2U; // 0=silent, 1=audio_only, 2=wake_pulse
bool cpuScaledDown = false;
bool radarScopeOpen = false;
uint32_t radarScopeLastFrame = 0;
bool radarAlertActive = false;
uint32_t radarAlertStarted = 0;
uint32_t radarAlertLastFrame = 0;
BadgeRadar::AlertEvent radarAlert;
uint8_t radarDemoStep = 0;
uint32_t clockBaseEpoch = 0;
uint32_t clockBaseMillis = 0;
bool clockSynced = false;

BadgeSfx::AudioEngine audio;
BadgeSfx::SoundBindings sfxBindings;
bool sfxEnabled = false;
uint8_t sfxVolume = 75U;
struct SfxSlotEntry {
  bool occupied = false;
  uint32_t bytes = 0;
  uint32_t transferCrc = 0;
  BadgeSfx::Header header;
};
SfxSlotEntry sfxCatalog[BadgeSfx::kMaxSlots];
uint16_t sfxSlotMask = 0;

const char *requestPmicPowerOff(bool automatic);
void executePmicPowerOff();
const char *restorePicture();
const char *setRadarScope(bool open);
void dismissRadarAlert(bool restore = true);
void playMatchAudio(const BadgeRadar::MatchResult &match);

void syncRadarStandbyPolicy() {
  autoSleep.radarStandbyEnabled = radarEnabled && radarStandbyEnabled;
}

bool saveRadarPeerMemory() {
  if (!preferencesOk) return false;
  BadgeRadar::PeerMemoryStore store;
  radarEngine.exportPeerMemory(store);
  if (preferences.putBytes("radar_peers", &store, sizeof(store)) != sizeof(store)) {
    preferencesOk = false;
    return false;
  }
  return true;
}

void restoreActiveCpu() {
  if (cpuScaledDown) {
    setCpuFrequencyMhz(240);
    cpuScaledDown = false;
  }
}

void applyStandbyCpuIfIdle() {
  if (radarStandbyActive && sleeping && !standbyPulseWake && !audio.playing() &&
      !commandLength && !Serial.available()) {
    if (!cpuScaledDown) {
      setCpuFrequencyMhz(80);
      cpuScaledDown = true;
    }
  } else {
    restoreActiveCpu();
  }
}

const char *wakeModeName(uint8_t mode) {
  return mode == 0 ? "silent" : mode == 1 ? "audio" : "pulse";
}

void sfxPath(uint8_t slot, char *path, size_t length) {
  snprintf(path, length, "/sfx%u.bsfx", static_cast<unsigned>(slot));
}

uint32_t currentTimestampSec() {
  const uint32_t now = millis();
  return clockSynced ? clockBaseEpoch + (now - clockBaseMillis) / 1000U : now / 1000U;
}

uint16_t radarThemeAccent() {
  if (radarProfile.accentRgb != 0) return BadgeRadar::rgb888To565(radarProfile.accentRgb);
  const int bit = BadgeRadar::lowestBit64(radarProfile.gameMask);
  if (const auto *game = bit >= 0 ? BadgeRadar::findGame(static_cast<uint8_t>(bit)) : nullptr) {
    return game->primaryColor;
  }
  return 0x3EDF; // Rhodes Cyan default
}

bool shutdownInputsIdle() {
  return PmicPowerOff::inputsIdle({fingerDown, suppressTouch || touchInterrupt,
      pmicPowerKeyActive, digitalRead(kBootPin) == LOW,
      commandLength != 0, commandInvalid, Serial.available() != 0});
}

void IRAM_ATTR onTouch() { touchInterrupt = true; }

void IRAM_ATTR onTearing() {
  const uint32_t now = micros();
  if (gpio_get_level(static_cast<gpio_num_t>(kTearingPin))) {
    const uint32_t period = now - panelScan.risingUs;
    const uint32_t previous = panelScan.periodUs;
    // NVS/LittleFS can mask interrupts. Missed pulses are not a slower panel:
    // never expand the scan window to two actual frames after a Flash write.
    if (panelScan.risingUs && period >= 5000U && period <= 50000U &&
        (!previous || (period * 8U >= previous * 7U && period * 8U <= previous * 9U))) {
      panelScan.periodUs = period;
    }
    panelScan.risingUs = now;
  } else {
    panelScan.fallingUs = now;
    panelScan.scans = panelScan.scans + 1U;
  }
}

void enablePanelSync() {
  bus.beginWrite();
  bus.writeC8D16(0x44, 0); // CO5300 Set Tear Scanline: vertical porch at line zero.
  bus.writeC8D8(CO5300_WC_TEARON, 0);
  bus.endWrite();
}

void resetTouchReports() {
  touch.reset();
  delay(50);
  touch.setMaxCoordinates(LCD_WIDTH, LCD_HEIGHT);
  touch.setMirrorXY(true, true);
  pinMode(TP_INT, INPUT);
  attachInterrupt(digitalPinToInterrupt(TP_INT), onTouch, FALLING);
}

void resetSlideshowTimer() { slideshowStarted = millis(); }

void clearGesture() {
  if (fingerDown) {
    suppressTouch = true;
    touchSuppressedAt = millis();
  }
  fingerDown = false;
  gesture.cancel();
  noInterrupts();
  touchInterrupt = false;
  interrupts();
}

void initCrc() {
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (unsigned bit = 0; bit < 8; ++bit) {
      c = (c >> 1) ^ ((c & 1) ? 0xEDB88320U : 0);
    }
    crcTable[n] = c;
  }
}

uint32_t updateCrc(uint32_t crc, const uint8_t *data, size_t length) {
  while (length--) crc = crcTable[(crc ^ *data++) & 0xFF] ^ (crc >> 8);
  return crc;
}

void tickBootAnimation() {
  if (!displayOk || !bootAnimation.active() || !bootAnimation.tick(millis())) return;
  auto *pixels = reinterpret_cast<uint16_t *>(frame);
  for (uint8_t patch = 0; patch < badge_boot::PatchCount; ++patch) {
    int16_t x, y;
    if (bootAnimation.renderPatch(patch, pixels, x, y))
      gfx.draw16bitRGBBitmap(x, y, pixels, badge_boot::PatchExtent, badge_boot::PatchExtent);
  }
}


void slotPath(unsigned slot, char *path, size_t length) {
  snprintf(path, length, "/slot%u.jpg", slot);
}

auto findSlot(unsigned slot) {
  return std::lower_bound(catalog.begin(), catalog.end(), slot,
      [](const SlotEntry& entry, unsigned id) { return static_cast<unsigned>(entry.slot) < id; });
}
bool hasSlot(unsigned slot) {
  const auto entry = findSlot(slot);
  return entry != catalog.end() && static_cast<unsigned>(entry->slot) == slot;
}
int64_t nextSlot() {
  uint32_t candidate = 0;
  for (const auto& entry : catalog) {
    if (static_cast<uint32_t>(entry.slot) != candidate) break;
    if (candidate == kMaxSlot) return -1;
    ++candidate;
  }
  return candidate;
}

void publishCatalog() {
  ++catalogRevision;
  storageTotal = LittleFS.totalBytes();
  storageUsed = LittleFS.usedBytes();
  nextSlotId = nextSlot();
  catalogBytes = 0;
  catalogIds.clear();
  catalogIds.reserve(catalog.size());
  catalogOk = catalogJson.reserve(64U + catalog.size() * 64U);
  catalogJson = "";
  if (catalogOk) {
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "{\"revision\":%lu,\"images\":[", static_cast<unsigned long>(catalogRevision));
    catalogJson += prefix;
  }
  bool first = true;
  for (const auto& entry : catalog) {
    catalogIds.push_back(entry.slot);
    catalogBytes += entry.bytes;
    if (!catalogOk) continue;
    if (!first) catalogJson += ',';
    first = false;
    char item[112];
    snprintf(item, sizeof(item), "{\"slot\":%ld,\"bytes\":%lu,\"crc32\":%lu}",
             static_cast<long>(entry.slot), static_cast<unsigned long>(entry.bytes), static_cast<unsigned long>(entry.transferCrc));
    catalogJson += item;
  }
  if (catalogOk) catalogJson += "]}";
  catalogJsonCrc = updateCrc(0xffffffffU, reinterpret_cast<const uint8_t*>(catalogJson.c_str()), catalogJson.length()) ^ 0xffffffffU;
  player.membership(catalogIds.data(), catalogIds.size());
}

const char *loadJpeg(File& file, uint32_t& crc, uint8_t* destination, uint32_t* transfer = nullptr) {
  if (!destination) return "psram_unavailable";
  const uint32_t started = micros();
  uint32_t exactCrc = 0;
  const char* error = jpegDecoder.decode(file, destination, ioBuffer, sizeof(ioBuffer), crcTable, crc, exactCrc);
  if (!error) {
    loadUs = micros() - started;
    decodeUs = jpegDecoder.decodeUs;
    if (transfer) *transfer = exactCrc;
  }
  return error;
}

// Catalog discovery validates every persistent byte without IDCT or touching
// canonical image buffers. Only the selected image is decoded at boot.
const char* inspectJpeg(File& file, uint32_t& storedCrc, uint32_t& transferCrc) {
  if (!file || !file.seek(0)) return "storage_read";
  const size_t length = file.size();
  BadgeJpeg::Integrity integrity(crcTable);
  uint32_t expected = 0;
  while (integrity.bytes < length) {
    const size_t count = min(sizeof(ioBuffer), length - integrity.bytes);
    if (file.read(ioBuffer, count) != count) return "storage_read";
    if (!integrity.bytes && !BadgeJpeg::header(ioBuffer, count, length, expected)) return "jpeg_metadata";
    integrity.append(ioBuffer, count); delay(0); tickBootAnimation();
  }
  if (const char* error = integrity.finish(length, expected)) return error;
  storedCrc = integrity.storedCrc(); transferCrc = integrity.transferCrc();
  return nullptr;
}

const char *loadPicture(unsigned slot, uint32_t &crc, uint8_t *destination = frame) {
  if (!storageOk) return "storage_unavailable";
  if (!hasSlot(slot)) return "empty_slot";
  char path[24];
  slotPath(slot, path, sizeof(path));
  File file = LittleFS.open(path, FILE_READ);
  uint32_t normalizedCrc = 0;
  return loadJpeg(file, normalizedCrc, destination, &crc);
}

void centeredText(const char *text, int y, uint8_t size, uint16_t color) {
  gfx.setTextSize(size);
  gfx.setTextColor(color);
  gfx.setCursor((LCD_WIDTH - static_cast<int>(strlen(text)) * 6 * size) / 2, y);
  gfx.print(text);
}

void drawWelcome() {
  if (!displayOk || sleeping) return;
  gfx.fillScreen(0x0843);
  gfx.drawCircle(233, 233, 220, 0x2DDB);
  gfx.drawCircle(233, 233, 214, 0x1230);
  gfx.fillRoundRect(153, 84, 160, 38, 19, 0x2DDB);
  centeredText("YOUR BADGE", 96, 2, 0x0843);
  centeredText("MAKE IT", 150, 5, 0xFFFF);
  centeredText("PERSONAL", 201, 5, 0xFFFF);
  centeredText("Upload a picture over USB", 275, 2, 0xBDF7);
  centeredText("Tap: next  |  Swipe up: menu", 308, 2, 0xBDF7);
  centeredText("Hold: sleep  |  PWR: toggle/start", 336, 2, 0xBDF7);
  if (!storageOk || !frame || !preferencesOk) {
    centeredText("Check device status", 372, 2, 0xFC80);
  } else {
    char capacity[40];
    snprintf(capacity, sizeof(capacity), "466 x 466  |  %u pictures", static_cast<unsigned>(catalog.size()));
    centeredText(capacity, 372, 2, 0x2DDB);
  }
}

const MenuButton *menuButtons(size_t &count) {
  return pageButtons(menuPage, count);
}

int hitMenuButton(int x, int y) {
  size_t count;
  const MenuButton *buttons = menuButtons(count);
  for (size_t i = 0; i < count; ++i) {
    const auto &button = buttons[i];
    if (!menuActionAllowed(menuPage, button.action, animation.motion == 2)) continue;
    if (x >= button.x && x < button.x + button.width &&
        y >= button.y && y < button.y + button.height) return static_cast<int>(i);
  }
  return -1;
}

void timeoutText(char *buffer, size_t size, uint32_t seconds) {
  if (!seconds) snprintf(buffer, size, "OFF");
  else if (seconds % 3600 == 0) snprintf(buffer, size, "%lu hr", static_cast<unsigned long>(seconds / 3600));
  else if (seconds % 60 == 0) snprintf(buffer, size, "%lu min", static_cast<unsigned long>(seconds / 60));
  else snprintf(buffer, size, "%lu sec", static_cast<unsigned long>(seconds));
}

void menuText(FrameCanvas &canvas, const char *text, int centerX, int y,
              uint8_t size, uint16_t color) {
  canvas.setTextSize(size);
  canvas.setTextColor(color);
  canvas.setCursor(centerX - static_cast<int>(strlen(text)) * 3 * size, y);
  canvas.print(text);
}

BatteryStatus readBatteryStatus(int reg00) {
  const int percent = pmuOk && reg00 >= 0 && (reg00 & 0x08)
                    ? power.readRegister(XPOWERS_AXP2101_BAT_PERCENT_DATA) : -1;
  const int reg01 = pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS2) : -1;
  return BatteryStatus::decode(reg00, percent, reg01);
}

void drawBatteryRow(FrameCanvas &canvas, const BatteryStatus &battery) {
  char text[32];
  battery.text(text, sizeof(text));
  canvas.fillRect(kMenuBatteryX, kMenuBatteryY, kMenuBatteryWidth, kMenuBatteryHeight, 0x0021);
  menuText(canvas, text, 233, kMenuBatteryTextY, 2, 0xBDF7);
}

void updateMenuBattery(int reg00) {
  if (!menuOpen || sleeping || !displayOk || !frame) return;
  const BatteryStatus battery = readBatteryStatus(reg00);
  if (battery == menuBattery) return;
  menuBattery = battery;
  FrameCanvas canvas(frame);
  drawBatteryRow(canvas, battery);
  gfx.startWrite();
  gfx.writeAddrWindow(kMenuBatteryX, kMenuBatteryY, kMenuBatteryWidth, kMenuBatteryHeight);
  auto *pixels = reinterpret_cast<uint16_t *>(frame);
  for (int y = kMenuBatteryY; y < kMenuBatteryY + kMenuBatteryHeight; ++y)
    gfx.writePixels(pixels + y * LCD_WIDTH + kMenuBatteryX, kMenuBatteryWidth);
  gfx.endWrite();
}

void drawMenu() {
  if (!displayOk || !frame || sleeping || !menuOpen) return;
  auto *pixels = reinterpret_cast<uint16_t *>(frame);
  const uint16_t accent = radarThemeAccent();
  BadgeRadar::renderMenuBackdrop(pixels, accent);
  FrameCanvas canvas(frame);
  menuText(canvas, menuTitle(menuPage), 233, kMenuTitleY, 2, 0xFFFF);
  menuBattery = readBatteryStatus(pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS1) : -1);
  drawBatteryRow(canvas, menuBattery);
  char picture[36];
  if (menuPage == MenuPage::Radar) {
    snprintf(picture, sizeof(picture), "%u tags  |  %u nearby",
             BadgeRadar::popcount64(radarProfile.gameMask),
             static_cast<unsigned>(radarEngine.activeTrackCount(millis())));
  } else if (current >= 0) {
    snprintf(picture, sizeof(picture), "Picture %d", current + 1);
  } else {
    snprintf(picture, sizeof(picture), "No picture");
  }
  menuText(canvas, picture, 233, kMenuPictureY, 1, 0xBDF7);
  size_t buttonCount = 0;
  const MenuButton *buttons = menuButtons(buttonCount);
  for (size_t i = 0; i < buttonCount; ++i) {
    const auto &button = buttons[i];
    const char *label = menuButtonLabel(button, slideshowEnabled, player.shuffle(),
                                      animation.transition, animation.motion,
                                      radarEnabled, static_cast<unsigned>(radarAlertMode),
                                      sfxEnabled, radarStandbyEnabled);
    const bool enabled = menuActionAllowed(menuPage, button.action, animation.motion == 2) &&
                         (strcmp(button.action, "previous") != 0 || player.previousAvailable());
    const bool highlighted =
        (strcmp(button.action, "radar_toggle") == 0 && radarEnabled) ||
        (strcmp(button.action, "radar") == 0 && radarEnabled) ||
        (strcmp(button.action, "radar_sound") == 0 && sfxEnabled) ||
        (strcmp(button.action, "radar_standby") == 0 && radarStandbyEnabled) ||
        (strcmp(button.action, "radar_scope") == 0) ||
        (strcmp(button.action, "slideshow") == 0 && slideshowEnabled) ||
        (strcmp(button.action, "shuffle") == 0 && player.shuffle());
    const uint16_t fill = highlighted ? BadgeRadar::blend565(0x0883, accent, 48U) : 0x08C4;
    const uint16_t border = highlighted ? accent : (enabled ? 0x3A2B : 0x1947);
    BadgeRadar::renderGlassButton(pixels, button.x, button.y, button.width, button.height,
                                  fill, border, highlighted);
    menuText(canvas, label, button.x + button.width / 2,
             button.y + (button.height - 16) / 2, 2, enabled ? 0xFFFF : 0x7BEF);
  }
  char value[40];
  if (menuPage == MenuPage::Timeout) {
    menuText(canvas, "USB SCREEN", 233, 105, 2, 0xBDF7);
    timeoutText(value, sizeof(value), autoSleep.usbSeconds);
    menuText(canvas, value, 233, 147, 2, 0xFFFF);
    menuText(canvas, "BATTERY OFF", 233, 205, 2, 0xBDF7);
    timeoutText(value, sizeof(value), autoSleep.batterySeconds);
    menuText(canvas, value, 233, 247, 2, 0xFFFF);
    menuText(canvas, pmicPowerOffReady ? "PWR HOLD 2 SEC TO TURN ON" : "PMU POWER-OFF UNAVAILABLE",
             233, 295, 1, pmicPowerOffReady ? 0xBDF7 : 0xFC80);
  } else if (menuPage == MenuPage::Animation) {
    if (!gravity.ok) menuText(canvas, "GRAVITY SENSOR UNAVAILABLE", 233, 225, 1, 0xFC80);
    else if (animation.motion == 3) menuText(canvas, "FLAT: LAST POSE / FIRST: NATIVE", 233, 225, 1, 0xBDF7);
    menuText(canvas, "ROTATE SPEED (SECONDS / TURN)", 233, 247, 1, 0xBDF7);
    snprintf(value, sizeof(value), "%u sec", animation.rotationPeriod);
    menuText(canvas, value, 233, 290, 2, 0xFFFF);
    menuText(canvas, animation.motion == 3 ? "GRAVITY USES SENSOR, NOT THIS SPEED"
                                         : "- FASTER / + SLOWER", 233, 330, 1, 0xBDF7);
    menuText(canvas, "Motion never renews idle timeout", 233, 414, 1, 0xBDF7);
  } else if (menuPage == MenuPage::Playback) {
    snprintf(value, sizeof(value), "%u sec", slideshowInterval);
    menuText(canvas, value, 233, 281, 2, 0xFFFF);
    menuText(canvas, "INTERVAL", 233, 236, 1, 0xBDF7);
  } else if (menuPage == MenuPage::Display) {
    snprintf(value, sizeof(value), "%u", brightness);
    menuText(canvas, value, 233, 165, 2, 0xFFFF);
    menuText(canvas, "BRIGHTNESS", 233, 110, 1, 0xBDF7);
  } else if (menuPage == MenuPage::Radar) {
    snprintf(value, sizeof(value), "BLE %s | SFX %u | #%lu",
             radarEnabled ? (radarBle.ok() ? "ON" : "ERR") : "OFF",
             static_cast<unsigned>(audio.ok ? (sfxEnabled ? sfxVolume : 0U) : 0U),
             static_cast<unsigned long>(radarEngine.totalEncounters()));
    menuText(canvas, value, 233, 404, 1, radarEnabled && !radarBle.ok() ? 0xFC80 : 0xBDF7);
  }
  gfx.draw16bitRGBBitmap(0, 0, pixels, LCD_WIDTH, LCD_HEIGHT);
}

bool rememberCurrent(int value) {
  if (!preferencesOk) return false;
  if (preferences.getInt("current", -1) == value) return true;
  if (preferences.putInt("current", value) == sizeof(int32_t)) return true;
  preferencesOk = false;
  return false;
}

void refreshGravity(bool prime = false) {
  gravity.enable(animation.motion == 3 && current >= 0 && !sleeping && !menuOpen && !radarScopeOpen && !radarAlertActive, prime);
  gravity.poll();
  animation.gravityAngle(gravity.pose.angle);
}

void wakePanel() {
  restoreActiveCpu();
  if (radarStandbyActive) {
    radarStandbyActive = false;
    standbyPulseWake = false;
    radarBle.setScanTiming(BadgeRadar::BleRadio::kDefaultScanPeriodMs,
                           BadgeRadar::BleRadio::kDefaultScanDurationMs);
  }
  if (sleeping) {
    if (displayOk) { gfx.displayOn(); enablePanelSync(); }
    animation.pauseClock();
    autoSleep.activity(millis());
  }
  sleeping = false;
  refreshGravity(true);
  if (displayOk) gfx.setBrightness(brightness);
  resetSlideshowTimer();
}

const char *showPicture(unsigned slot, bool remember = true, bool manual = true, bool closeMenu = false) {
  if (!displayOk) return "display_unavailable";
  if (remember && !preferencesOk) return "preferences_unavailable";
  if (!animationOk) return "psram_unavailable";
  radarScopeOpen = false;
  radarAlertActive = false;
  const bool animate = !sleeping && !menuOpen;
  animation.cancel(brightness);
  uint32_t crc;
  const char *error = loadPicture(slot, crc, reinterpret_cast<uint8_t *>(animation.nextSource()));
  if (error) return error;
  const bool wasSleeping = sleeping;
  if (wasSleeping) restoreActiveCpu();
  if (wasSleeping && displayOk) { gfx.displayOn(); enablePanelSync(); gfx.setBrightness(brightness); }
  error = animation.prepareImage(animate, brightness, !menuOpen || closeMenu);
  if (!error && remember && !rememberCurrent(slot)) {
    animation.rejectImage(!menuOpen);
    error = "preferences_write";
  }
  if (error) {
    if (menuOpen) drawMenu();
    if (wasSleeping && displayOk) { gfx.setBrightness(0); gfx.displayOff(); }
    return error;
  }
  animation.commitImage();
  current = slot;
  currentCrc = crc;
  if (manual) player.commitManual(slot);
  else player.commit(slot);
  if (closeMenu && menuOpen) {
    menuOpen = false;
    clearGesture();
  }
  wakePanel();
  if (remember) autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  return nullptr;
}

const char *nextPicture(bool remember = true) {
  const int slot = player.prepareNext(current);
  if (slot < 0) return "no_next_picture";
  return showPicture(static_cast<unsigned>(slot), remember, false);
}

const char *previousPicture() {
  const int slot = player.preparePrevious();
  if (slot < 0) return "previous_unavailable";
  return showPicture(static_cast<unsigned>(slot), true, false);
}

const char *setShuffle(bool enabled) {
  if (!preferencesOk) return "preferences_unavailable";
  if (enabled == player.shuffle()) return nullptr;
  if (preferences.getBool("shuffle", false) != enabled &&
      preferences.putBool("shuffle", enabled) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  player.setShuffle(enabled, current);
  autoSleep.activity(millis());
  resetSlideshowTimer();
  if (menuOpen) drawMenu();
  return nullptr;
}

const char *restorePicture() {
  if (current >= 0) return animation.presentCurrent();
  animation.invalidate(brightness);
  drawWelcome();
  return nullptr;
}

const char *enterRadarStandby() {
  if (!displayOk) return "display_unavailable";
  clearGesture();
  resetSlideshowTimer();
  animation.cancel(brightness);
  menuOpen = false;
  radarScopeOpen = false;
  radarAlertActive = false;
  standbyPulseWake = false;
  gfx.setBrightness(0);
  gfx.displayOff();
  sleeping = true;
  radarStandbyActive = true;
  radarBle.setScanTiming(4500U, 280U); // Low-duty ~6% standby scan cycle
  refreshGravity();
  applyStandbyCpuIfIdle();
  return nullptr;
}

const char *setSleeping(bool value) {
  if (!displayOk) return "display_unavailable";
  const uint32_t now = millis();
  autoSleep.activity(now);
  syncRadarStandbyPolicy();
  if (value) {
    const int reg00 = pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS1) : -1;
    const auto source = AutoSleep::decodeSupply(reg00);
    if (autoSleep.updateSupply(source, now)) autoPowerOffBlocked = false;
    if (source == AutoSleep::Supply::Battery) {
      const BatteryStatus bat = readBatteryStatus(reg00);
      if (autoSleep.radarStandbyEnabled && !AutoSleep::standbyBatteryCritical(bat.percent)) {
        return enterRadarStandby();
      }
      const char *error = requestPmicPowerOff(false);
      if (error) return error;
      menuOpen = false;
      clearGesture();
      resetSlideshowTimer();
      return nullptr;
    }
  }
  if (sleeping == value && !standbyPulseWake) return nullptr;
  clearGesture();
  resetSlideshowTimer();
  if (value) {
    animation.cancel(brightness);
    menuOpen = false;
    radarScopeOpen = false;
    radarAlertActive = false;
    radarStandbyActive = false;
    standbyPulseWake = false;
    gfx.setBrightness(0);
    gfx.displayOff();
    sleeping = true;
    refreshGravity();
    return nullptr;
  }
  if (pendingPowerOff == PowerOffReason::ScreenOffBattery) {
    pendingPowerOff = PowerOffReason::None;
    autoPowerOffBlocked = false;
  }
  wakePanel();
  return restorePicture();
}
const char *requestPmicPowerOff(bool automatic) {
  if (!pmuOk) return "pmu_unavailable";
  if (!pmicPowerOffReady) return "poweroff_unavailable";
  restoreActiveCpu();
  const uint32_t now = millis();
  const auto source = AutoSleep::decodeSupply(power.readRegister(XPOWERS_AXP2101_STATUS1));
  if (autoSleep.updateSupply(source, now)) autoPowerOffBlocked = false;
  if (source != AutoSleep::Supply::Battery) return "battery_power_required";
  if (automatic && !autoSleep.due(now)) return "idle_timeout_reset";
  radarStandbyActive = false;
  standbyPulseWake = false;
  pendingPowerOff = automatic ? PowerOffReason::AutomaticTimeout : PowerOffReason::ManualSleep;
  return nullptr;
}
void executePmicPowerOff() {
  if (pendingPowerOff == PowerOffReason::None || !shutdownInputsIdle()) return;
  if (pendingPowerOff == PowerOffReason::AutomaticTimeout && !autoSleep.due(millis())) {
    pendingPowerOff = PowerOffReason::None;
    return;
  }
  pendingPowerOff = PowerOffReason::None;
  restoreActiveCpu();
  Serial.flush(); // Complete the request acknowledgement before the final source check.
  const bool shutdownIssued = PmicPowerOff::shutdownOnBattery(
      power, pmuOk, pmicPowerOffReady, XPOWERS_AXP2101_STATUS1, [&] {
        // The preceding STATUS1 read gates every peripheral change; abort leaves them untouched.
        animation.cancel(brightness);
        audio.shutdown();
        if (displayOk) {
          gfx.setBrightness(0);
          gfx.displayOff();
        }
        if (touchOk) {
          detachInterrupt(digitalPinToInterrupt(TP_INT));
          touch.sleep();
        }
        radarBle.stop();
        gravity.enable(false);
      });
  if (!shutdownIssued) {
    autoPowerOffBlocked = true;
    return;
  }
  for (;;) delay(1000); // Never resume application work after the PMIC shutdown command.
}
void pollAutoSleep() {
  const uint32_t now = millis();
  syncRadarStandbyPolicy();
  static uint32_t lastSupplyPoll = 0;
  static bool supplyPolled = false;
  static int lastReg00 = -1;
  if (!supplyPolled || now - lastSupplyPoll >= 250) {
    supplyPolled = true;
    lastSupplyPoll = now;
    // STATUS1 bit 5 is VBUS-good, independent of charging or USB host presence.
    lastReg00 = pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS1) : -1;
    const auto source = AutoSleep::decodeSupply(lastReg00);
    if (autoSleep.updateSupply(source, now)) autoPowerOffBlocked = false;
    updateMenuBattery(lastReg00);
  }
  if (sleeping && autoSleep.supply == AutoSleep::Supply::Battery) {
    const BatteryStatus bat = readBatteryStatus(lastReg00);
    if (autoSleep.radarStandbyEnabled && !AutoSleep::standbyBatteryCritical(bat.percent)) {
      if (!radarStandbyActive) {
        radarStandbyActive = true;
        radarBle.setScanTiming(4500U, 280U);
      }
      applyStandbyCpuIfIdle();
      return;
    }
    radarStandbyActive = false;
    standbyPulseWake = false;
    restoreActiveCpu();
    if (pendingPowerOff == PowerOffReason::None && !autoPowerOffBlocked) {
      if (requestPmicPowerOff(false)) autoPowerOffBlocked = true;
      else pendingPowerOff = PowerOffReason::ScreenOffBattery;
    }
    return;
  }
  if (sleeping && autoSleep.supply != AutoSleep::Supply::Battery && radarStandbyActive) {
    radarStandbyActive = false;
    standbyPulseWake = false;
    restoreActiveCpu();
    radarBle.setScanTiming(BadgeRadar::BleRadio::kDefaultScanPeriodMs,
                           BadgeRadar::BleRadio::kDefaultScanDurationMs);
  }
  if (pendingPowerOff != PowerOffReason::None) return;
  if (sleeping || fingerDown || suppressTouch || touchInterrupt || commandLength || commandInvalid ||
      Serial.available() || pmicPowerKeyActive || digitalRead(kBootPin) == LOW) {
    autoPowerOffBlocked = false;
    return;
  }
  AutoSleep::TimeoutAction action = autoSleep.timeoutAction(now);
  if (action == AutoSleep::TimeoutAction::None) {
    autoPowerOffBlocked = false;
    return;
  }
  // Refresh supply at the timeout boundary so a newly attached USB source
  // cannot be treated as a battery timeout (or vice versa).
  const int reg00 = pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS1) : -1;
  const auto supply = AutoSleep::decodeSupply(reg00);
  if (autoSleep.updateSupply(supply, millis())) {
    autoPowerOffBlocked = false;
    return;
  }
  action = autoSleep.timeoutAction(millis());
  if (action == AutoSleep::TimeoutAction::None) return;
  if (action == AutoSleep::TimeoutAction::ScreenOff) {
    setSleeping(true);
    return;
  }
  if (action == AutoSleep::TimeoutAction::RadarStandby) {
    const BatteryStatus bat = readBatteryStatus(reg00);
    if (!AutoSleep::standbyBatteryCritical(bat.percent)) {
      enterRadarStandby();
      return;
    }
  }
  if (autoPowerOffBlocked || !pmicPowerOffReady) {
    autoPowerOffBlocked = true;
    return;
  }
  if (requestPmicPowerOff(true)) autoPowerOffBlocked = true;
}

const char *setMenu(bool open) {
  if (!displayOk) return "display_unavailable";
  if (open && !frame) return "psram_unavailable";
  clearGesture();
  autoSleep.activity(millis());
  resetSlideshowTimer();
  if (open) {
    wakePanel();
    animation.cancel(brightness);
    radarScopeOpen = false;
    radarAlertActive = false;
    menuOpen = true;
    menuPage = MenuPage::Main;
    refreshGravity();
    drawMenu();
    return nullptr;
  }
  if (!menuOpen) return nullptr;
  // Do not claim to have closed the menu if the selected image cannot be read.
  menuOpen = false;
  refreshGravity(true);
  const char *error = restorePicture();
  if (error) {
    menuOpen = true;
    refreshGravity();
    drawMenu();
    return error;
  }
  menuOpen = false;
  return nullptr;
}

const char *setSlideshow(bool enabled, uint16_t interval) {
  if (!preferencesOk) return "preferences_unavailable";
  const uint32_t packed = (static_cast<uint32_t>(interval) << 1) | (enabled ? 1U : 0U);
  if (preferences.getUInt("slideshow", 10U << 1) != packed &&
      preferences.putUInt("slideshow", packed) != sizeof(uint32_t)) {
    preferencesOk = false;
    slideshowError = "preferences_write";
    return slideshowError;
  }
  slideshowEnabled = enabled;
  slideshowInterval = interval;
  slideshowError = "";
  autoSleep.activity(millis());
  resetSlideshowTimer();
  if (menuOpen) drawMenu();
  return nullptr;
}



const char *setAutoSleep(uint32_t usbSeconds, uint32_t batterySeconds) {
  if (!AutoSleep::validTimeout(usbSeconds) || !AutoSleep::validTimeout(batterySeconds)) return "invalid_autosleep_arguments";
  if (!preferencesOk) return "preferences_unavailable";
  const uint64_t packed = static_cast<uint64_t>(usbSeconds) | (static_cast<uint64_t>(batterySeconds) << 17);
  if (preferences.getULong64("auto_sleep", 15) != packed &&
      preferences.putULong64("auto_sleep", packed) != sizeof(uint64_t)) {
    preferencesOk = false;
    return "preferences_write";
  }
  autoSleep.usbSeconds = usbSeconds;
  autoSleep.batterySeconds = batterySeconds;
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  return nullptr;
}


const char *setBrightness(uint8_t value) {
  if (!displayOk) return "display_unavailable";
  if (!preferencesOk) return "preferences_unavailable";
  if (brightness != value && preferences.putUChar("brightness", value) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  brightness = value;
  const bool interrupted = animation.transitioning();
  animation.cancel(brightness);
  autoSleep.activity(millis());
  if (!sleeping) gfx.setBrightness(brightness);
  if (interrupted && !sleeping && !menuOpen && current >= 0) return animation.presentCurrent();
  if (menuOpen) drawMenu();
  return nullptr;
}

const char *setAnimation(uint8_t transition, uint8_t motion, uint16_t period) {
  if (transition >= 4) return "invalid_animation";
  if (!displayOk) return "display_unavailable";
  if (!animationOk) return "psram_unavailable";
  if (!preferencesOk) return "preferences_unavailable";
  if (motion == 3) {
    if (const char *error = gravity.available()) return error;
    // Preflight before writing preferences, including while asleep/in menus.
    gravity.enable(true, true);
    if (const char *error = gravity.available()) return error;
  }
  const uint32_t packed = transition | (motion << 2) | (period << 4);
  constexpr uint32_t defaults = 1U | (2U << 2) | (24U << 4);
  if (preferences.getUInt("animation", defaults) != packed &&
      preferences.putUInt("animation", packed) != sizeof(uint32_t)) {
    preferencesOk = false;
    refreshGravity();
    return "preferences_write";
  }
  animation.configure(transition, motion, period, brightness);
  refreshGravity(true);
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  else if (!sleeping && current >= 0) return animation.presentCurrent();
  return nullptr;
}

bool inspectSfxFile(File &file, BadgeSfx::Header &header, uint32_t &transferCrc) {
  if (!file || !file.seek(0)) return false;
  const size_t totalLen = file.size();
  if (totalLen < BadgeSfx::kHeaderBytes || totalLen > BadgeSfx::kMaxFileBytes) return false;
  uint8_t hdrBytes[BadgeSfx::kHeaderBytes];
  if (file.read(hdrBytes, sizeof(hdrBytes)) != sizeof(hdrBytes)) return false;
  if (!BadgeSfx::parseHeader(hdrBytes, sizeof(hdrBytes), totalLen, header)) return false;
  uint32_t fullSum = updateCrc(0xFFFFFFFFU, hdrBytes, sizeof(hdrBytes));
  uint32_t paySum = 0xFFFFFFFFU;
  size_t remaining = header.payloadBytes;
  while (remaining > 0) {
    const size_t chunk = min(sizeof(ioBuffer), remaining);
    if (file.read(ioBuffer, chunk) != chunk) return false;
    fullSum = updateCrc(fullSum, ioBuffer, chunk);
    paySum = updateCrc(paySum, ioBuffer, chunk);
    remaining -= chunk;
    delay(0);
    tickBootAnimation();
  }
  if ((paySum ^ 0xFFFFFFFFU) != header.payloadCrc32) return false;
  transferCrc = fullSum ^ 0xFFFFFFFFU;
  return true;
}

bool playSfxSlotFile(uint8_t slot) {
  if (!storageOk || !audio.ok || slot >= BadgeSfx::kMaxSlots || !sfxCatalog[slot].occupied) return false;
  char path[24];
  sfxPath(slot, path, sizeof(path));
  File file = LittleFS.open(path, FILE_READ);
  if (!file || file.size() != sfxCatalog[slot].bytes) return false;
  if (!file.seek(BadgeSfx::kHeaderBytes)) return false;
  const size_t payloadLen = sfxCatalog[slot].header.payloadBytes;
  uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(payloadLen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) return false;
  const size_t got = file.read(buf, payloadLen);
  file.close();
  bool started = false;
  if (got == payloadLen) {
    restoreActiveCpu();
    started = audio.playBsfx(sfxCatalog[slot].header, buf, payloadLen);
  }
  heap_caps_free(buf);
  return started;
}

void playMatchAudio(const BadgeRadar::MatchResult &match) {
  if (!sfxEnabled || !audio.ok || sfxVolume == 0) return;
  restoreActiveCpu();
  const int8_t slot = BadgeSfx::resolveSoundSlot(match, sfxBindings, sfxSlotMask);
  if (slot >= 0 && playSfxSlotFile(static_cast<uint8_t>(slot))) return;
  audio.playChime(match.tier);
}

const char *setSfxConfig(bool enabled, uint8_t volume) {
  if (volume > 100U) return "invalid_sfx_arguments";
  if (!preferencesOk) return "preferences_unavailable";
  if (preferences.getBool("sfx_en", false) != enabled &&
      preferences.putBool("sfx_en", enabled) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  if (preferences.getUChar("sfx_vol", 75) != volume &&
      preferences.putUChar("sfx_vol", volume) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  sfxEnabled = enabled;
  sfxVolume = volume;
  audio.setVolume(sfxVolume);
  if (!sfxEnabled) audio.stop();
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  return nullptr;
}

const char *setSfxBind(const char *target, int slot) {
  if (!preferencesOk) return "preferences_unavailable";
  if (slot < -1 || slot >= static_cast<int>(BadgeSfx::kMaxSlots)) return "invalid_sfx_slot";
  BadgeSfx::SoundBindings next = sfxBindings;
  if (strcmp(target, "default") == 0) {
    next.defaultSlot = static_cast<int8_t>(slot);
  } else if (strcmp(target, "tier1") == 0) {
    next.tierSlots[0] = static_cast<int8_t>(slot);
  } else if (strcmp(target, "tier2") == 0) {
    next.tierSlots[1] = static_cast<int8_t>(slot);
  } else if (strcmp(target, "tier3") == 0) {
    next.tierSlots[2] = static_cast<int8_t>(slot);
  } else {
    int gameIdx = -1;
    if (strncmp(target, "game", 4) == 0) {
      uint32_t idx = 0;
      if (target[4] && target[4] >= '0' && target[4] <= '9') {
        char *end = nullptr;
        unsigned long parsed = strtoul(target + 4, &end, 10);
        if (end && !*end && parsed < BadgeRadar::kPresetGameCount) gameIdx = static_cast<int>(parsed);
        (void)idx;
      }
    } else {
      for (size_t i = 0; i < BadgeRadar::kPresetGameCount; ++i) {
        if (strcmp(target, BadgeRadar::kPresetGames[i].id) == 0) {
          gameIdx = static_cast<int>(i);
          break;
        }
      }
    }
    if (gameIdx < 0) return "invalid_sfx_target";
    next.gameSlots[gameIdx] = static_cast<int8_t>(slot);
  }
  if (preferences.putBytes("sfx_bind", &next, sizeof(next)) != sizeof(next)) {
    preferencesOk = false;
    return "preferences_write";
  }
  sfxBindings = next;
  autoSleep.activity(millis());
  return nullptr;
}

const char *deleteSfxSlot(uint8_t slot) {
  if (!storageOk) return "storage_unavailable";
  if (slot >= BadgeSfx::kMaxSlots) return "invalid_sfx_slot";
  if (!sfxCatalog[slot].occupied) return "empty_sfx_slot";
  char path[24];
  sfxPath(slot, path, sizeof(path));
  if (!LittleFS.remove(path)) return "storage_delete";
  sfxCatalog[slot] = SfxSlotEntry{};
  sfxSlotMask &= static_cast<uint16_t>(~(1U << slot));
  storageUsed = LittleFS.usedBytes();
  autoSleep.activity(millis());
  return nullptr;
}

const char *setRadarStandby(bool enabled, uint8_t wakeMode) {
  if (wakeMode > 2U) return "invalid_radar_arguments";
  if (!preferencesOk) return "preferences_unavailable";
  if (preferences.getBool("radar_sby", false) != enabled &&
      preferences.putBool("radar_sby", enabled) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  if (preferences.getUChar("radar_wake", 2) != wakeMode &&
      preferences.putUChar("radar_wake", wakeMode) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  radarStandbyEnabled = enabled;
  radarWakeMode = wakeMode;
  syncRadarStandbyPolicy();
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  return nullptr;
}

void dismissRadarAlert(bool restore) {
  if (!radarAlertActive) return;
  radarAlertActive = false;
  if (standbyPulseWake) {
    standbyPulseWake = false;
    if (restore && autoSleep.supply == AutoSleep::Supply::Battery && autoSleep.radarStandbyEnabled) {
      enterRadarStandby();
      return;
    }
  }
  if (restore && !sleeping && !menuOpen && !radarScopeOpen) {
    refreshGravity(true);
    restorePicture();
    animation.pauseClock();
    resetSlideshowTimer();
  }
}

void drawRadarScopeFrame(uint32_t nowMs) {
  if (!displayOk || !frame || sleeping || !radarScopeOpen) return;
  BadgeRadar::LivePeerTrack tracks[BadgeRadar::RadarEngine::kMaxTracks];
  const size_t count = radarEngine.copyActiveTracks(tracks, BadgeRadar::RadarEngine::kMaxTracks, nowMs);
  auto *pixels = reinterpret_cast<uint16_t *>(frame);
  BadgeRadar::renderRadarScope(pixels, nowMs, radarProfile, tracks, count, radarEngine.totalEncounters());
  gfx.draw16bitRGBBitmap(0, 0, pixels, LCD_WIDTH, LCD_HEIGHT);
  radarScopeLastFrame = nowMs;
}

const char *setRadarScope(bool open) {
  if (!displayOk) return "display_unavailable";
  if (open && !frame) return "psram_unavailable";
  clearGesture();
  autoSleep.activity(millis());
  resetSlideshowTimer();
  if (open) {
    wakePanel();
    animation.cancel(brightness);
    menuOpen = false;
    radarAlertActive = false;
    radarScopeOpen = true;
    refreshGravity();
    drawRadarScopeFrame(millis());
    return nullptr;
  }
  if (!radarScopeOpen) return nullptr;
  radarScopeOpen = false;
  refreshGravity(true);
  const char *error = restorePicture();
  animation.pauseClock();
  return error;
}

void triggerRadarAlert(const BadgeRadar::AlertEvent &event) {
  if (sleeping) {
    if (!radarStandbyActive) return;
    if (radarWakeMode == 0U) return; // Silent standby logging only
    if (radarWakeMode == 1U) {
      playMatchAudio(event.match);
      return;
    }
    // WakePulse: temporarily light up the circular AMOLED for 6s + play sound, then return to standby.
    if (!displayOk || !frame || radarAlertMode == BadgeRadar::AlertMode::Quiet) {
      playMatchAudio(event.match);
      return;
    }
    restoreActiveCpu();
    gfx.displayOn();
    enablePanelSync();
    gfx.setBrightness(brightness);
    sleeping = false;
    standbyPulseWake = true;
    radarAlert = event;
    radarAlertActive = true;
    radarAlertStarted = millis();
    radarAlertLastFrame = 0;
    playMatchAudio(event.match);
    return;
  }

  playMatchAudio(event.match);
  if (radarAlertMode == BadgeRadar::AlertMode::Quiet) return;
  if (menuOpen || radarScopeOpen || !displayOk || !frame) return;
  animation.cancel(brightness);
  radarAlert = event;
  radarAlertActive = true;
  radarAlertStarted = millis();
  radarAlertLastFrame = 0;
  refreshGravity();
}

const char *setRadar(bool enabled, uint8_t alertModeValue) {
  if (alertModeValue > 2U) return "invalid_radar_arguments";
  if (!preferencesOk) return "preferences_unavailable";
  const auto nextMode = static_cast<BadgeRadar::AlertMode>(alertModeValue);
  if (enabled && !radarBle.setEnabled(true, radarProfile, millis())) {
    radarEnabled = false;
    syncRadarStandbyPolicy();
    return "ble_unavailable";
  }
  if (!enabled) {
    radarBle.setEnabled(false, radarProfile, millis());
    radarAlertActive = false;
    radarStandbyActive = false;
    standbyPulseWake = false;
  }
  if (preferences.getBool("radar_en", false) != enabled &&
      preferences.putBool("radar_en", enabled) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  if (preferences.getUChar("radar_alert", 0) != alertModeValue &&
      preferences.putUChar("radar_alert", alertModeValue) != 1) {
    preferencesOk = false;
    return "preferences_write";
  }
  radarEnabled = enabled;
  radarAlertMode = nextMode;
  syncRadarStandbyPolicy();
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  return nullptr;
}

const char *setRadarProfile(uint64_t gameMask, const uint32_t customTags[BadgeRadar::kMaxCustomTags],
                            uint32_t accentRgb, const char *nickname) {
  if (!preferencesOk) return "preferences_unavailable";
  BadgeRadar::Profile updated = radarProfile;
  updated.gameMask = gameMask;
  for (size_t i = 0; i < BadgeRadar::kMaxCustomTags; ++i) {
    updated.customTags[i] = customTags[i] & 0xFFFFFFU;
  }
  updated.accentRgb = accentRgb & 0xFFFFFFU;
  if (nickname) {
    BadgeRadar::copyUtf8Bounded(updated.nickname, BadgeRadar::kMaxNicknameBytes, nickname);
  }
  if (preferences.putULong64("radar_gmask", updated.gameMask) != sizeof(uint64_t) ||
      preferences.putUInt("radar_c0", updated.customTags[0]) != sizeof(uint32_t) ||
      preferences.putUInt("radar_c1", updated.customTags[1]) != sizeof(uint32_t) ||
      preferences.putUInt("radar_c2", updated.customTags[2]) != sizeof(uint32_t) ||
      preferences.putUInt("radar_c3", updated.customTags[3]) != sizeof(uint32_t) ||
      preferences.putUInt("radar_acc", updated.accentRgb) != sizeof(uint32_t)) {
    preferencesOk = false;
    return "preferences_write";
  }
  preferences.putString("radar_nick", updated.nickname);
  radarProfile = updated;
  if (radarEnabled) radarBle.updateProfile(radarProfile, millis());
  autoSleep.activity(millis());
  if (menuOpen) drawMenu();
  else if (radarScopeOpen) drawRadarScopeFrame(millis());
  return nullptr;
}

const char *triggerDemoPulse() {
  if (!displayOk) return "display_unavailable";
  if (!frame) return "psram_unavailable";
  const uint32_t now = millis();
  BadgeRadar::PeerBeacon demo;
  demo.hasAdv = true;
  demo.hasScanResponse = true;
  demo.rollingId = 0x5000U + (++radarDemoStep);

  // Pick 1, 2, or 3 armed games cycling through Lv.1 -> Lv.2 -> Lv.3 so the user can preview every tier.
  const unsigned wantGames = (radarDemoStep % 3U) + 1U;
  uint64_t remaining = radarProfile.gameMask ? radarProfile.gameMask : BadgeRadar::kDefaultGameMask;
  uint64_t picked = 0;
  for (unsigned k = 0; k < wantGames && remaining; ++k) {
    const int bit = BadgeRadar::lowestBit64(remaining);
    if (bit < 0) break;
    picked |= (1ULL << bit);
    remaining &= ~(1ULL << bit);
  }
  demo.gameMask = picked;
  if (wantGames == 3U) {
    for (size_t i = 0; i < BadgeRadar::kMaxCustomTags; ++i) {
      if (radarProfile.customTags[i] != 0) {
        demo.customTags[0] = radarProfile.customTags[i];
        break;
      }
    }
    BadgeRadar::copyUtf8Bounded(demo.nickname, BadgeRadar::kMaxNicknameBytes, "Dr.Amiya");
  } else if (wantGames == 2U) {
    BadgeRadar::copyUtf8Bounded(demo.nickname, BadgeRadar::kMaxNicknameBytes, "Rover");
  } else {
    BadgeRadar::copyUtf8Bounded(demo.nickname, BadgeRadar::kMaxNicknameBytes, "Traveler");
  }
  const int8_t demoRssi = wantGames == 3U ? -50 : (wantGames == 2U ? -64 : -76);
  BadgeRadar::AlertEvent event;
  if (!radarEngine.ingest(radarProfile, demo, demoRssi, now, currentTimestampSec(), clockSynced, event, false)) {
    // Fallback if profile has 0 games armed: synthesize direct preview event.
    BadgeRadar::Profile previewLocal = radarProfile;
    previewLocal.gameMask = BadgeRadar::kDefaultGameMask;
    event.sequence = radarEngine.totalEncounters() + 1U;
    event.rollingId = demo.rollingId;
    event.match = BadgeRadar::evaluateMatch(previewLocal, demo);
    event.rssi = demoRssi;
    event.proximity = BadgeRadar::classifyProximity(demoRssi);
    BadgeRadar::copyUtf8Bounded(event.nickname, BadgeRadar::kMaxNicknameBytes, demo.nickname);
  }
  wakePanel();
  menuOpen = false;
  radarScopeOpen = false;
  clearGesture();
  if (radarAlertMode == BadgeRadar::AlertMode::Quiet) {
    // Preview explicitly shows Full card + sound even when quiet mode is selected.
    animation.cancel(brightness);
    radarAlert = event;
    radarAlertActive = true;
    radarAlertStarted = now;
    radarAlertLastFrame = 0;
    refreshGravity();
    playMatchAudio(event.match);
  } else {
    triggerRadarAlert(event);
  }
  return nullptr;
}

void pollRadar() {
  const uint32_t now = millis();
  if (radarEnabled && radarBle.active()) {
    radarBle.poll(now, [&](const BadgeRadar::PeerBeacon &peer, int8_t rssi) {
      BadgeRadar::AlertEvent event;
      if (radarEngine.ingest(radarProfile, peer, rssi, now, currentTimestampSec(), clockSynced, event, true)) {
        triggerRadarAlert(event);
      }
      if (radarEngine.consumePeerMemoryDirty()) saveRadarPeerMemory();
    });
  }
  if (sleeping || menuOpen || !displayOk || !frame) return;
  if (radarScopeOpen) {
    if (now - radarScopeLastFrame >= 70U) {
      drawRadarScopeFrame(now);
    }
    return;
  }
  if (radarAlertActive) {
    const uint32_t elapsed = now - radarAlertStarted;
    if (elapsed >= BadgeRadar::kAlertDurationMs) {
      dismissRadarAlert(true);
      return;
    }
    if (radarAlertLastFrame == 0 || now - radarAlertLastFrame >= 65U) {
      const uint16_t *base = current >= 0 ? animation.snapshot() : nullptr;
      auto *pixels = reinterpret_cast<uint16_t *>(frame);
      const auto renderMode = radarAlertMode == BadgeRadar::AlertMode::Rim
                                  ? BadgeRadar::AlertMode::Rim
                                  : BadgeRadar::AlertMode::Full;
      BadgeRadar::renderEncounterOverlay(base, pixels, radarAlert, renderMode,
                                         elapsed, BadgeRadar::kAlertDurationMs);
      gfx.draw16bitRGBBitmap(0, 0, pixels, LCD_WIDTH, LCD_HEIGHT);
      radarAlertLastFrame = now;
    }
  }
}

const char *menuAction(const char *action) {
  if (!menuOpen || sleeping) return "menu_closed";
  if (!menuActionAllowed(menuPage, action, animation.motion == 2)) return "invalid_menu_action";
  if (strcmp(action, "back") == 0 && menuPage == MenuPage::Main) return setMenu(false);
  if (strcmp(action, "playback") == 0 || strcmp(action, "display") == 0 ||
      strcmp(action, "radar") == 0 || strcmp(action, "timeout") == 0 ||
      strcmp(action, "animation") == 0 || strcmp(action, "main") == 0 ||
      strcmp(action, "back") == 0) {
    const MenuPage previousPage = menuPage;
    menuPage = strcmp(action, "playback") == 0 ? MenuPage::Playback
             : strcmp(action, "display") == 0 ? MenuPage::Display
             : strcmp(action, "radar") == 0 ? MenuPage::Radar
             : strcmp(action, "timeout") == 0 ? MenuPage::Timeout
             : strcmp(action, "animation") == 0 ? MenuPage::Animation
             : strcmp(action, "back") == 0 && previousPage == MenuPage::Animation ? MenuPage::Display
             : MenuPage::Main;
    clearGesture();
    autoSleep.activity(millis());
    drawMenu();
    return nullptr;
  }
  if (strcmp(action, "radar_toggle") == 0) {
    return setRadar(!radarEnabled, static_cast<uint8_t>(radarAlertMode));
  }
  if (strcmp(action, "radar_scope") == 0) {
    return setRadarScope(true);
  }
  if (strcmp(action, "radar_sound") == 0) {
    const char *err = setSfxConfig(!sfxEnabled, sfxVolume);
    if (!err && sfxEnabled && audio.ok && sfxVolume > 0) {
      restoreActiveCpu();
      audio.playChime(BadgeRadar::MatchTier::Signal);
    }
    return err;
  }
  if (strcmp(action, "radar_standby") == 0) {
    return setRadarStandby(!radarStandbyEnabled, radarWakeMode);
  }
  if (strcmp(action, "radar_alert") == 0) {
    return setRadar(radarEnabled, (static_cast<uint8_t>(radarAlertMode) + 1U) % 3U);
  }
  if (strcmp(action, "radar_demo") == 0) {
    return triggerDemoPulse();
  }
  if (strcmp(action, "power_off") == 0) {
    const char *err = requestPmicPowerOff(false);
    if (!err) {
      menuOpen = false;
      clearGesture();
    }
    return err;
  }
  if (strcmp(action, "transition_next") == 0) return setAnimation((animation.transition + 1) % 4, animation.motion, animation.rotationPeriod);
  if (strcmp(action, "motion_next") == 0) {
    uint8_t next = (animation.motion + 1) % 4;
    if (next == 3 && !gravity.ok) next = 0;
    return setAnimation(animation.transition, next, animation.rotationPeriod);
  }
  if (strcmp(action, "rotation_faster") == 0 || strcmp(action, "rotation_slower") == 0) {
    const bool slower = strcmp(action, "rotation_slower") == 0;
    uint16_t period = slower ? 120 : 8;
    for (uint16_t preset : kRotationPeriods) {
      if (slower && preset > animation.rotationPeriod) { period = preset; break; }
      if (!slower && preset < animation.rotationPeriod) period = preset;
    }
    return setAnimation(animation.transition, animation.motion, period);
  }
  if (strcmp(action, "usb_sleep_down") == 0 || strcmp(action, "usb_sleep_up") == 0 ||
      strcmp(action, "battery_sleep_down") == 0 || strcmp(action, "battery_sleep_up") == 0) {
    const bool usb = strncmp(action, "usb_", 4) == 0;
    const bool up = strstr(action, "_up") != nullptr;
    const uint32_t currentTimeout = usb ? autoSleep.usbSeconds : autoSleep.batterySeconds;
    uint32_t timeout = up ? 86400 : 0;
    for (uint32_t preset : kSleepIntervals) {
      if (up && preset > currentTimeout) {
        timeout = preset;
        break;
      }
      if (!up && preset < currentTimeout) timeout = preset;
    }
    return setAutoSleep(usb ? timeout : autoSleep.usbSeconds, usb ? autoSleep.batterySeconds : timeout);
  }
  if (strcmp(action, "slideshow") == 0) return setSlideshow(!slideshowEnabled, slideshowInterval);
  if (strcmp(action, "shuffle") == 0) return setShuffle(!player.shuffle());
  if (strcmp(action, "interval_down") == 0 || strcmp(action, "interval_up") == 0) {
    const bool up = strcmp(action, "interval_up") == 0;
    uint16_t interval = up ? kIntervals[sizeof(kIntervals) / sizeof(kIntervals[0]) - 1] : kIntervals[0];
    for (uint16_t preset : kIntervals) {
      if (up && preset > slideshowInterval) {
        interval = preset;
        break;
      }
      if (!up && preset < slideshowInterval) interval = preset;
    }
    return setSlideshow(slideshowEnabled, interval);
  }
  if (strcmp(action, "brightness_down") == 0) return setBrightness(brightness > 10 ? brightness - 10 : 1);
  if (strcmp(action, "brightness_up") == 0) return setBrightness(brightness < 170 ? brightness + 10 : 180);
  if (strcmp(action, "next") == 0) return nextPicture();
  if (strcmp(action, "previous") == 0) return previousPicture();
  if (strcmp(action, "sleep") == 0) return setSleeping(true);
  return "invalid_menu_action";
}

void pollSlideshow() {
  if (!slideshowEnabled || sleeping || menuOpen || radarScopeOpen || radarAlertActive) return;
  if (millis() - slideshowStarted < static_cast<uint32_t>(slideshowInterval) * 1000U) return;
  resetSlideshowTimer();
  if (catalog.size() < 2) return;
  const char *error = nextPicture(false);
  slideshowError = error ? error : "";
}

void reply(const char *error = nullptr) {
  if (error) {
    Serial.print("ERR ");
    Serial.print(error);
    Serial.print('\n');
  } else {
    Serial.print("OK\n");
  }
}

// Discard the remainder of an abandoned binary transfer, not as ASCII commands.
void drainAbandonedUpload() {
  const uint32_t started = millis();
  uint32_t lastByte = started;
  while (millis() - started < 1500 && millis() - lastByte < 150) {
    while (Serial.available()) {
      Serial.read();
      lastByte = millis();
    }
    delay(1);
  }
}

BadgeUpload::CommitResult receivePicture(unsigned slot, size_t length, uint32_t expectedCrc) {
  if (!storageOk) return {false, "storage_unavailable"};
  if (!frame || !animationOk) return {false, "psram_unavailable"};
  if (!displayOk) return {false, "display_unavailable"};
  if (!preferencesOk) return {false, "preferences_unavailable"};
  const size_t total = storageTotal, used = storageUsed;
  if (used > total || length > total - used || total - used - length < BadgeJpeg::kStorageReserve) {
    return {false, "storage_full"};
  }
  File file = LittleFS.open(kTemporary, FILE_WRITE);
  if (!file) return {false, "storage_open"};
  auto abort = [&](const char* error) -> BadgeUpload::CommitResult {
    file.close();
    LittleFS.remove(kTemporary);
    storageUsed = LittleFS.usedBytes();
    return {false, error};
  };
  Serial.print("READY\n");
  const uint32_t started = millis();
  uint32_t sum = 0xffffffffU;
  for (size_t offset = 0; offset < length;) {
    const size_t count = min(kChunkBytes, length - offset);
    const uint32_t chunkStarted = millis();
    size_t received = 0;
    while (received < count) {
      if (millis() - chunkStarted >= kChunkTimeout || millis() - started >= kTransferTimeout) {
        drainAbandonedUpload(); return abort("upload_timeout");
      }
      const int available = Serial.available();
      if (available > 0) {
        const size_t wanted = min(count - received, static_cast<size_t>(available));
        received += Serial.read(ioBuffer + received, wanted);
      } else delay(1);
    }
    sum = updateCrc(sum, ioBuffer, count);
    if (file.write(ioBuffer, count) != count) { drainAbandonedUpload(); return abort("storage_write"); }
    offset += count; Serial.print("ACK\n");
  }
  if ((sum ^ 0xffffffffU) != expectedCrc) return abort("upload_crc_mismatch");
  file.flush(); file.close();
  animation.cancel(brightness); // The inactive bank can still hold an outgoing slide.
  file = LittleFS.open(kTemporary, FILE_READ);
  uint32_t storedCrc = 0, transferCrc = 0;
  const char* error = loadJpeg(file, storedCrc, reinterpret_cast<uint8_t*>(animation.nextSource()), &transferCrc);
  if (error || transferCrc != expectedCrc) return abort(error ? error : "storage_verify");
  file.close();
  char path[24]; slotPath(slot, path, sizeof(path));
  const BadgeUpload::CommitResult result = BadgeUpload::commitVerifiedUpload(
      sleeping,
      [&]() {
        if (LittleFS.rename(kTemporary, path)) return true;
        LittleFS.remove(kTemporary);
        storageUsed = LittleFS.usedBytes();
        return false;
      },
      [&]() {
        auto entry = findSlot(slot);
        const SlotEntry updated{static_cast<int32_t>(slot), static_cast<uint32_t>(length), storedCrc, transferCrc};
        if (entry != catalog.end() && entry->slot == static_cast<int32_t>(slot)) {
          *entry = updated;
          player.invalidate(slot);
        } else {
          catalog.insert(entry, updated);
        }
        publishCatalog();
      },
      [&]() {
        restoreActiveCpu();
        gfx.displayOn();
        enablePanelSync();
        gfx.setBrightness(brightness);
      },
      [&]() { return animation.prepareImage(false, brightness); },
      [&]() { return rememberCurrent(slot); },
      [&]() { animation.rejectImage(!menuOpen); },
      [&]() {
        gfx.setBrightness(0);
        gfx.displayOff();
      },
      [&]() {
        animation.commitImage();
        current = slot;
        currentCrc = transferCrc;
        player.commitManual(slot);
        menuOpen = false;
        radarScopeOpen = false;
        radarAlertActive = false;
        clearGesture();
        wakePanel();
      });
  return result;
}

const char *receiveSfx(uint8_t slot, size_t length, uint32_t expectedCrc) {
  if (!storageOk) return "storage_unavailable";
  if (slot >= BadgeSfx::kMaxSlots) return "invalid_sfx_slot";
  if (length < BadgeSfx::kHeaderBytes || length > BadgeSfx::kMaxFileBytes) return "invalid_sfx_length";
  restoreActiveCpu();
  const size_t total = storageTotal, used = storageUsed;
  if (used > total || length > total - used || total - used - length < BadgeJpeg::kStorageReserve) return "storage_full";
  File file = LittleFS.open(kSfxTemporary, FILE_WRITE);
  if (!file) return "storage_open";
  auto abort = [&](const char *error) {
    file.close();
    LittleFS.remove(kSfxTemporary);
    storageUsed = LittleFS.usedBytes();
    return error;
  };
  Serial.print("READY\n");
  const uint32_t started = millis();
  uint32_t sum = 0xFFFFFFFFU;
  for (size_t offset = 0; offset < length;) {
    const size_t count = min(kChunkBytes, length - offset);
    const uint32_t chunkStarted = millis();
    size_t received = 0;
    while (received < count) {
      if (millis() - chunkStarted >= kChunkTimeout || millis() - started >= kTransferTimeout) {
        drainAbandonedUpload();
        return abort("upload_timeout");
      }
      const int available = Serial.available();
      if (available > 0) {
        const size_t wanted = min(count - received, static_cast<size_t>(available));
        received += Serial.read(ioBuffer + received, wanted);
      } else {
        delay(1);
      }
    }
    sum = updateCrc(sum, ioBuffer, count);
    if (file.write(ioBuffer, count) != count) {
      drainAbandonedUpload();
      return abort("storage_write");
    }
    offset += count;
    Serial.print("ACK\n");
  }
  if ((sum ^ 0xFFFFFFFFU) != expectedCrc) return abort("upload_crc_mismatch");
  file.flush();
  file.close();

  file = LittleFS.open(kSfxTemporary, FILE_READ);
  BadgeSfx::Header parsed;
  uint32_t verifiedCrc = 0;
  const bool valid = inspectSfxFile(file, parsed, verifiedCrc) && verifiedCrc == expectedCrc;
  file.close();
  if (!valid) return abort("invalid_sfx_format");

  char path[24];
  sfxPath(slot, path, sizeof(path));
  if (!LittleFS.rename(kSfxTemporary, path)) return abort("storage_commit");
  sfxCatalog[slot] = {true, static_cast<uint32_t>(length), verifiedCrc, parsed};
  sfxSlotMask |= static_cast<uint16_t>(1U << slot);
  storageUsed = LittleFS.usedBytes();
  autoSleep.activity(millis());
  return nullptr;
}

void sendSfxList() {
  if (!storageOk) return reply("storage_unavailable");
  String json;
  if (!json.reserve(1024U)) return reply("sfx_list_unavailable");
  char head[128];
  snprintf(head, sizeof(head),
           "{\"audio_ok\":%s,\"enabled\":%s,\"volume\":%u,\"max_slots\":%u,\"slots\":[",
           audio.ok ? "true" : "false", sfxEnabled ? "true" : "false",
           static_cast<unsigned>(sfxVolume), static_cast<unsigned>(BadgeSfx::kMaxSlots));
  json += head;
  bool first = true;
  for (uint8_t s = 0; s < BadgeSfx::kMaxSlots; ++s) {
    if (!sfxCatalog[s].occupied) continue;
    if (!first) json += ',';
    first = false;
    char item[160];
    snprintf(item, sizeof(item),
             "{\"slot\":%u,\"bytes\":%lu,\"crc32\":%lu,\"codec\":%u,\"rate\":%u,\"samples\":%lu}",
             static_cast<unsigned>(s),
             static_cast<unsigned long>(sfxCatalog[s].bytes),
             static_cast<unsigned long>(sfxCatalog[s].transferCrc),
             static_cast<unsigned>(sfxCatalog[s].header.codec),
             static_cast<unsigned>(sfxCatalog[s].header.sampleRate),
             static_cast<unsigned long>(sfxCatalog[s].header.sampleCount));
    json += item;
  }
  char bindHead[96];
  snprintf(bindHead, sizeof(bindHead),
           "],\"bindings\":{\"default\":%d,\"tiers\":[%d,%d,%d],\"games\":[",
           static_cast<int>(sfxBindings.defaultSlot),
           static_cast<int>(sfxBindings.tierSlots[0]),
           static_cast<int>(sfxBindings.tierSlots[1]),
           static_cast<int>(sfxBindings.tierSlots[2]));
  json += bindHead;
  for (size_t g = 0; g < BadgeRadar::kPresetGameCount; ++g) {
    if (g > 0) json += ',';
    json += String(static_cast<int>(sfxBindings.gameSlots[g]));
  }
  json += "]}}";
  const uint32_t crc = updateCrc(0xFFFFFFFFU, reinterpret_cast<const uint8_t *>(json.c_str()), json.length()) ^ 0xFFFFFFFFU;
  Serial.printf("DATA %u %lu\n", static_cast<unsigned>(json.length()), static_cast<unsigned long>(crc));
  const uint32_t started = millis();
  for (size_t offset = 0; offset < json.length();) {
    const size_t wanted = min(kChunkBytes, json.length() - offset);
    offset += Serial.write(reinterpret_cast<const uint8_t *>(json.c_str()) + offset, wanted);
    if (millis() - started >= kTransferTimeout || !Serial.isConnected()) return;
    delay(0);
  }
  Serial.print("\nOK\n");
}

void sendFrame(uint32_t crc, const uint8_t *pixels = frame) {
  Serial.printf("DATA %u %lu\n", static_cast<unsigned>(kFrameBytes), static_cast<unsigned long>(crc));
  const uint32_t started = millis();
  for (size_t offset = 0; offset < kFrameBytes;) {
    const size_t count = min(kChunkBytes, kFrameBytes - offset);
    const size_t sent = Serial.write(pixels + offset, count);
    offset += sent;
    if (millis() - started >= kTransferTimeout || (!sent && !Serial.isConnected())) {
      // A truncated DATA stream cannot carry a parseable error line. The host
      // times out and reconnects; no bytes are fabricated to fill the response.
      return;
    }
    delay(0);
  }
  Serial.print("\nOK\n");
}

void sendPicture(unsigned slot) {
  if (!storageOk) return reply("storage_unavailable");
  const auto entry = findSlot(slot);
  if (entry == catalog.end() || entry->slot != static_cast<int32_t>(slot)) return reply("empty_slot");
  char path[24]; slotPath(slot, path, sizeof(path));
  File file = LittleFS.open(path, FILE_READ);
  if (!file || file.size() != entry->bytes) return reply("storage_read");
  Serial.printf("DATA %lu %lu\n", static_cast<unsigned long>(entry->bytes), static_cast<unsigned long>(entry->transferCrc));
  uint32_t sum = 0xffffffffU;
  const uint32_t started = millis();
  for (size_t offset = 0; offset < file.size();) {
    const size_t wanted = min(sizeof(ioBuffer), file.size() - offset);
    if (file.read(ioBuffer, wanted) != wanted) return;
    sum = updateCrc(sum, ioBuffer, wanted);
    size_t sent = 0;
    while (sent < wanted) {
      sent += Serial.write(ioBuffer + sent, wanted - sent);
      if (millis() - started >= kTransferTimeout || !Serial.isConnected()) return;
      delay(0);
    }
    offset += wanted;
  }
  Serial.print("\n");
  reply((sum ^ 0xffffffffU) == entry->transferCrc ? nullptr : "stored_crc_mismatch");
  resetSlideshowTimer();
}

void sendCatalog() {
  if (!storageOk) return reply("storage_unavailable");
  if (!catalogOk) return reply("catalog_unavailable");
  Serial.printf("DATA %u %lu\n", static_cast<unsigned>(catalogJson.length()), static_cast<unsigned long>(catalogJsonCrc));
  const uint32_t started = millis();
  for (size_t offset = 0; offset < catalogJson.length();) {
    const size_t wanted = min(kChunkBytes, catalogJson.length() - offset);
    offset += Serial.write(reinterpret_cast<const uint8_t*>(catalogJson.c_str()) + offset, wanted);
    if (millis() - started >= kTransferTimeout || !Serial.isConnected()) return;
    delay(0);
  }
  Serial.print("\nOK\n");
}

void sendMenuFrame() {
  if (!menuOpen || sleeping) return reply("menu_closed");
  if (!displayOk) return reply("display_unavailable");
  if (!frame) return reply("psram_unavailable");
  sendFrame(updateCrc(0xFFFFFFFFU, frame, kFrameBytes) ^ 0xFFFFFFFFU);
}

void sendDisplayFrame() {
  if (sleeping || menuOpen) return reply("display_frame_unavailable");
  if ((radarScopeOpen || radarAlertActive) && frame) {
    sendFrame(updateCrc(0xFFFFFFFFU, frame, kFrameBytes) ^ 0xFFFFFFFFU, frame);
    return;
  }
  if (current < 0 || !animation.snapshot()) return reply("display_frame_unavailable");
  const auto *pixels = reinterpret_cast<const uint8_t *>(animation.snapshot());
  sendFrame(updateCrc(0xFFFFFFFFU, pixels, kFrameBytes) ^ 0xFFFFFFFFU, pixels);
  animation.pauseClock();
}

void appendJsonEscaped(String &out, const char *text) {
  out += '"';
  if (text) {
    for (const char *p = text; *p; ++p) {
      const unsigned char c = static_cast<unsigned char>(*p);
      if (c == '"' || c == '\\') {
        out += '\\';
        out += static_cast<char>(c);
      } else if (c >= 32) {
        out += static_cast<char>(c);
      }
    }
  }
  out += '"';
}

void sendRadarLog() {
  String json;
  const size_t count = radarEngine.historyCount();
  if (!json.reserve(64U + count * 240U)) return reply("radar_log_unavailable");
  json += "{\"total\":";
  json += String(static_cast<unsigned long>(radarEngine.totalEncounters()));
  json += ",\"entries\":[";
  for (size_t i = 0; i < count; ++i) {
    BadgeRadar::EncounterRecord rec;
    if (!radarEngine.getHistory(i, rec)) continue;
    if (i > 0) json += ',';
    BadgeRadar::PeerStatus peerStatus = BadgeRadar::PeerStatus::Normal;
    uint8_t peerStrikes = 0;
    radarEngine.getPeerStatus(rec.rollingId, peerStatus, peerStrikes);
    char head[272];
    snprintf(head, sizeof(head),
             "{\"seq\":%lu,\"peer\":\"%08lx\",\"games\":\"%016llx\",\"game_count\":%u,"
             "\"custom_count\":%u,\"match\":%u,\"tier\":%u,\"rssi\":%d,\"accent\":\"%06lx\","
             "\"ts\":%lu,\"ts_synced\":%s,\"strikes\":%u,\"peer_status\":\"%s\",\"nickname\":",
             static_cast<unsigned long>(rec.sequence),
             static_cast<unsigned long>(rec.rollingId),
             static_cast<unsigned long long>(rec.sharedGameMask),
             static_cast<unsigned>(rec.sharedGameCount),
             static_cast<unsigned>(rec.sharedCustomCount),
             static_cast<unsigned>(rec.matchPercent),
             static_cast<unsigned>(rec.tier),
             static_cast<int>(rec.bestRssi),
             static_cast<unsigned long>(rec.accentRgb & 0xFFFFFFU),
             static_cast<unsigned long>(rec.timestampSec),
             rec.timeSynced ? "true" : "false",
             static_cast<unsigned>(peerStrikes),
             BadgeRadar::peerStatusName(peerStatus));
    json += head;
    appendJsonEscaped(json, rec.nickname);
    json += '}';
  }
  json += "]}";
  const uint32_t crc = updateCrc(0xFFFFFFFFU, reinterpret_cast<const uint8_t *>(json.c_str()), json.length()) ^ 0xFFFFFFFFU;
  Serial.printf("DATA %u %lu\n", static_cast<unsigned>(json.length()), static_cast<unsigned long>(crc));
  const uint32_t started = millis();
  for (size_t offset = 0; offset < json.length();) {
    const size_t wanted = min(kChunkBytes, json.length() - offset);
    offset += Serial.write(reinterpret_cast<const uint8_t *>(json.c_str()) + offset, wanted);
    if (millis() - started >= kTransferTimeout || !Serial.isConnected()) return;
    delay(0);
  }
  Serial.print("\nOK\n");
}

void sendRadarPeers() {
  BadgeRadar::PeerMemoryEntry entries[BadgeRadar::kMaxPeerMemory];
  const size_t count = radarEngine.copyPeerMemory(entries, BadgeRadar::kMaxPeerMemory);
  String json;
  if (!json.reserve(96U + count * 128U)) return reply("radar_peers_unavailable");
  char top[96];
  snprintf(top, sizeof(top),
           "{\"uid\":\"%08lx\",\"strike_limit\":%u,\"max_peers\":%u,\"peers\":[",
           static_cast<unsigned long>(radarBadgeUid),
           static_cast<unsigned>(BadgeRadar::kDefaultStrikeLimit),
           static_cast<unsigned>(BadgeRadar::kMaxPeerMemory));
  json += top;
  for (size_t i = 0; i < count; ++i) {
    if (i > 0) json += ',';
    char head[128];
    snprintf(head, sizeof(head),
             "{\"uid\":\"%08lx\",\"strikes\":%u,\"status\":\"%s\",\"order\":%lu,\"nickname\":",
             static_cast<unsigned long>(entries[i].uid),
             static_cast<unsigned>(entries[i].strikes),
             BadgeRadar::peerStatusName(entries[i].status),
             static_cast<unsigned long>(entries[i].lastOrder));
    json += head;
    appendJsonEscaped(json, entries[i].nickname);
    json += '}';
  }
  json += "]}";
  const uint32_t crc = updateCrc(0xFFFFFFFFU, reinterpret_cast<const uint8_t *>(json.c_str()), json.length()) ^ 0xFFFFFFFFU;
  Serial.printf("DATA %u %lu\n", static_cast<unsigned>(json.length()), static_cast<unsigned long>(crc));
  const uint32_t started = millis();
  for (size_t offset = 0; offset < json.length();) {
    const size_t wanted = min(kChunkBytes, json.length() - offset);
    offset += Serial.write(reinterpret_cast<const uint8_t *>(json.c_str()) + offset, wanted);
    if (millis() - started >= kTransferTimeout || !Serial.isConnected()) return;
    delay(0);
  }
  Serial.print("\nOK\n");
}

bool hexArgument64(const char *text, uint64_t &value) {
  if (!text || !*text) return false;
  if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
  if (!*text || strlen(text) > 16U) return false;
  uint64_t result = 0;
  for (const char *p = text; *p; ++p) {
    uint8_t nibble = 0;
    if (*p >= '0' && *p <= '9') nibble = static_cast<uint8_t>(*p - '0');
    else if (*p >= 'a' && *p <= 'f') nibble = static_cast<uint8_t>(*p - 'a' + 10);
    else if (*p >= 'A' && *p <= 'F') nibble = static_cast<uint8_t>(*p - 'A' + 10);
    else return false;
    result = (result << 4) | nibble;
  }
  value = result;
  return true;
}

bool decodeNicknameToken(const char *token, char *out, size_t maxBytes) {
  if (!token || !*token) {
    out[0] = '\0';
    return true;
  }
  if (strncmp(token, "hex:", 4) == 0) {
    const char *hex = token + 4;
    const size_t len = strlen(hex);
    if ((len & 1U) != 0 || len / 2U > maxBytes) return false;
    char raw[BadgeRadar::kMaxNicknameBytes + 1] = {};
    for (size_t i = 0; i < len / 2U; ++i) {
      auto nibble = [](char c, uint8_t &v) -> bool {
        if (c >= '0' && c <= '9') { v = static_cast<uint8_t>(c - '0'); return true; }
        if (c >= 'a' && c <= 'f') { v = static_cast<uint8_t>(c - 'a' + 10); return true; }
        if (c >= 'A' && c <= 'F') { v = static_cast<uint8_t>(c - 'A' + 10); return true; }
        return false;
      };
      uint8_t hi = 0, lo = 0;
      if (!nibble(hex[i * 2], hi) || !nibble(hex[i * 2 + 1], lo)) return false;
      raw[i] = static_cast<char>((hi << 4) | lo);
    }
    BadgeRadar::copyUtf8Bounded(out, maxBytes, raw);
    return true;
  }
  BadgeRadar::copyUtf8Bounded(out, maxBytes, token);
  return true;
}

void status() {
  const BatteryStatus battery = readBatteryStatus(pmuOk ? power.readRegister(XPOWERS_AXP2101_STATUS1) : -1);
  const char *batteryCharging = battery.charging < 0 ? "null" : battery.charging ? "true" : "false";
  const size_t total = storageTotal, used = storageUsed;
  Serial.printf("{\"firmware\":\"picture-badge-2\",\"width\":466,\"height\":466,\"catalog_revision\":%lu,\"image_count\":%u,\"catalog_bytes\":%llu,\"next_slot\":",
                static_cast<unsigned long>(catalogRevision), static_cast<unsigned>(catalog.size()), static_cast<unsigned long long>(catalogBytes));
  const int64_t next = nextSlotId;
  if (next < 0) Serial.print("null"); else Serial.print(static_cast<unsigned long>(next));
  Serial.printf(",\"storage_total_bytes\":%u,\"storage_used_bytes\":%u,\"storage_free_bytes\":%u,\"storage_reserve_bytes\":%u,\"load_us\":%lu,\"decode_us\":%lu,",
                static_cast<unsigned>(total), static_cast<unsigned>(used), static_cast<unsigned>(total >= used ? total - used : 0),
                static_cast<unsigned>(BadgeJpeg::kStorageReserve), static_cast<unsigned long>(loadUs), static_cast<unsigned long>(decodeUs));
  Serial.printf("\"current\":%d,\"brightness\":%u,\"sleeping\":%s,\"touch_ok\":%s,\"display_ok\":%s,\"storage_ok\":%s,\"current_crc32\":%lu,\"battery_connected\":%s,\"battery_percent\":%d,\"pmu_ok\":%s,\"psram_ok\":%s,\"preferences_ok\":%s,\"slideshow_enabled\":%s,\"slideshow_interval\":%u,\"slideshow_error\":\"%s\",\"menu_open\":%s,\"menu_page\":\"%s\",\"power_source\":\"%s\",\"autosleep_usb_seconds\":%lu,\"autosleep_battery_seconds\":%lu,\"autosleep_active_seconds\":%lu,\"autosleep_remaining_seconds\":%lu,",
                current, brightness, sleeping ? "true" : "false", touchOk ? "true" : "false",
                displayOk ? "true" : "false", storageOk ? "true" : "false",
                static_cast<unsigned long>(currentCrc), battery.presence < 0 ? "null" : battery.presence ? "true" : "false", battery.percent,
                pmuOk ? "true" : "false", frame && animationOk ? "true" : "false", preferencesOk ? "true" : "false",
                slideshowEnabled ? "true" : "false", slideshowInterval, slideshowError,
                menuOpen ? "true" : "false", menuPageName(menuPage),
                autoSleep.supply == AutoSleep::Supply::Usb ? "usb" : autoSleep.supply == AutoSleep::Supply::Battery ? "battery" : "unknown",
                static_cast<unsigned long>(autoSleep.usbSeconds), static_cast<unsigned long>(autoSleep.batterySeconds),
                static_cast<unsigned long>(autoSleep.timeoutSeconds()),
                static_cast<unsigned long>(sleeping ? 0 : (autoSleep.remainingMs(millis()) + 999U) / 1000U));
  Serial.printf("\"pmic_poweroff_ready\":%s,\"pmic_on_hold_ms\":%u,",
                pmicPowerOffReady ? "true" : "false",
                pmicPowerOffReady ? PmicPowerOff::kPowerOnHoldMilliseconds : 0);
  Serial.printf("\"battery_charging\":%s,", batteryCharging);
  Serial.printf("\"shuffle_enabled\":%s,\"previous_available\":%s,",
                player.shuffle() ? "true" : "false", player.previousAvailable() ? "true" : "false");
  Serial.printf("\"display_clock_khz\":%d,\"display_pack_us\":%lu,", bus.clockKhz, static_cast<unsigned long>(bus.packUs));
  Serial.printf("\"imu_ok\":%s,\"gravity_valid\":%s,\"gravity_error\":\"%s\",",
                gravity.ok ? "true" : "false", gravity.pose.valid ? "true" : "false", gravity.pose.error);
  if (gravity.pose.hasSample) {
    Serial.printf("\"gravity_ax\":%.4f,\"gravity_ay\":%.4f,\"gravity_az\":%.4f,",
                  gravity.pose.ax, gravity.pose.ay, gravity.pose.az);
  }
  Serial.printf("\"transition_mode\":\"%s\",\"motion_mode\":\"%s\",\"rotation_period\":%u,\"animation_active\":%s,\"animation_angle\":%u,\"animation_frame_ms\":%lu,\"animation_error\":\"%s\",\"display_te_period_us\":%lu,\"display_transfer_us\":%lu,\"display_te_scans\":%lu,",
                kTransitions[animation.transition], kMotions[animation.motion], animation.rotationPeriod,
                !sleeping && !menuOpen && !radarScopeOpen && !radarAlertActive && current >= 0 && animation.active() ? "true" : "false",
                animation.angle(), static_cast<unsigned long>(animation.frameMs), animation.error,
                static_cast<unsigned long>(panelScan.periodUs), static_cast<unsigned long>(animation.transferUs),
                static_cast<unsigned long>(panelScan.scans));
  String nickJson;
  appendJsonEscaped(nickJson, radarProfile.nickname);
  uint8_t bleAddr[6] = {};
  radarBle.copyAddr(bleAddr);
  Serial.printf("\"radar_enabled\":%s,\"radar_ble_ok\":%s,\"radar_adv_active\":%s,\"radar_adv_rc\":%d,\"radar_scan_rc\":%d,\"radar_rx_raw\":%lu,\"radar_ble_addr\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"radar_uid\":\"%08lx\",\"radar_muted_count\":%u,\"radar_whitelist_count\":%u,\"radar_alert_mode\":\"%s\",\"radar_scope_open\":%s,\"radar_game_mask\":\"%016llx\",\"radar_custom_tags\":[\"%06lx\",\"%06lx\",\"%06lx\",\"%06lx\"],\"radar_accent\":\"%06lx\",\"radar_nickname\":%s,\"radar_nearby_count\":%u,\"radar_encounter_count\":%lu,\"radar_time_synced\":%s,\"radar_standby_enabled\":%s,\"radar_standby_active\":%s,\"radar_wake_mode\":\"%s\",\"sfx_ok\":%s,\"sfx_enabled\":%s,\"sfx_volume\":%u,\"sfx_slot_mask\":%u}\n",
                radarEnabled ? "true" : "false",
                radarBle.ok() ? "true" : "false",
                radarBle.advActive() ? "true" : "false",
                radarBle.lastAdvRc(),
                radarBle.lastScanRc(),
                static_cast<unsigned long>(radarBle.rawRxCount()),
                bleAddr[5], bleAddr[4], bleAddr[3], bleAddr[2], bleAddr[1], bleAddr[0],
                static_cast<unsigned long>(radarBadgeUid),
                static_cast<unsigned>(radarEngine.mutedPeerCount()),
                static_cast<unsigned>(radarEngine.whitelistedPeerCount()),
                BadgeRadar::alertModeName(radarAlertMode),
                radarScopeOpen ? "true" : "false",
                static_cast<unsigned long long>(radarProfile.gameMask),
                static_cast<unsigned long>(radarProfile.customTags[0] & 0xFFFFFFU),
                static_cast<unsigned long>(radarProfile.customTags[1] & 0xFFFFFFU),
                static_cast<unsigned long>(radarProfile.customTags[2] & 0xFFFFFFU),
                static_cast<unsigned long>(radarProfile.customTags[3] & 0xFFFFFFU),
                static_cast<unsigned long>(radarProfile.accentRgb & 0xFFFFFFU),
                nickJson.c_str(),
                static_cast<unsigned>(radarEngine.activeTrackCount(millis())),
                static_cast<unsigned long>(radarEngine.totalEncounters()),
                clockSynced ? "true" : "false",
                radarStandbyEnabled ? "true" : "false",
                radarStandbyActive ? "true" : "false",
                wakeModeName(radarWakeMode),
                audio.ok ? "true" : "false",
                sfxEnabled ? "true" : "false",
                static_cast<unsigned>(sfxVolume),
                static_cast<unsigned>(sfxSlotMask));
}

bool unsignedArgument(const char *text, uint32_t maximum, uint32_t &value) {
  if (!text || !*text) return false;
  for (const char *p = text; *p; ++p) if (*p < '0' || *p > '9') return false;
  errno = 0;
  char *end = nullptr;
  const unsigned long parsed = strtoul(text, &end, 10);
  if (errno == ERANGE || *end || parsed > maximum) return false;
  value = parsed;
  return true;
}

const char *deletePicture(unsigned slot) {
  if (!storageOk) return "storage_unavailable";
  if (!preferencesOk) return "preferences_unavailable";
  if (!hasSlot(slot)) return "empty_slot";
  char path[24];
  slotPath(slot, path, sizeof(path));
  if (!LittleFS.remove(path)) return "storage_delete";
  catalog.erase(findSlot(slot));
  publishCatalog();
  autoSleep.activity(millis());
  resetSlideshowTimer();
  if (current != static_cast<int>(slot)) {
    if (menuOpen) drawMenu();
    return nullptr;
  }
  current = -1;
  currentCrc = 0;
  animation.invalidate(brightness);
  if (!rememberCurrent(-1)) return "preferences_write";
  const bool wasSleeping = sleeping;
  const char *error = nullptr;
  if (!catalog.empty()) {
    auto entry = findSlot(slot);
    if (entry == catalog.end()) entry = catalog.begin();
    error = showPicture(entry->slot);
  }
  if (current < 0) {
    if (menuOpen) drawMenu();
    else drawWelcome();
  }
  if (wasSleeping && !sleeping) setSleeping(true);
  return error;
}

void dispatch(char *line) {
  char *tokens[10] = {};
  char *save = nullptr;
  unsigned count = 0;
  for (char *token = strtok_r(line, " \t\r", &save); token && count < 10;
       token = strtok_r(nullptr, " \t\r", &save)) tokens[count++] = token;
  if (!count) return;
  uint32_t n = 0;
  if (count == 1 && strcmp(tokens[0], "STATUS") == 0) {
    status();
  } else if (count == 1 && strcmp(tokens[0], "LIST") == 0) {
    sendCatalog();
  } else if (count == 1 && strcmp(tokens[0], "RADAR_LOG") == 0) {
    sendRadarLog();
  } else if (count == 1 && strcmp(tokens[0], "RADAR_PEERS") == 0) {
    sendRadarPeers();
  } else if ((count == 3 || count == 4) && strcmp(tokens[0], "RADAR_PEER_SET") == 0) {
    uint64_t uid64 = 0;
    char nick[BadgeRadar::kMaxNicknameBytes + 1] = {};
    BadgeRadar::PeerStatus nextStatus = BadgeRadar::PeerStatus::Normal;
    bool statusOk = true;
    if (strcmp(tokens[2], "normal") == 0) nextStatus = BadgeRadar::PeerStatus::Normal;
    else if (strcmp(tokens[2], "muted") == 0) nextStatus = BadgeRadar::PeerStatus::Muted;
    else if (strcmp(tokens[2], "whitelist") == 0) nextStatus = BadgeRadar::PeerStatus::Whitelisted;
    else statusOk = false;
    if (!statusOk || !hexArgument64(tokens[1], uid64) || uid64 == 0 || uid64 > 0xFFFFFFFFULL ||
        (count == 4 && !decodeNicknameToken(tokens[3], nick, BadgeRadar::kMaxNicknameBytes))) {
      return reply("invalid_radar_peer");
    }
    if (!radarEngine.setPeerStatus(static_cast<uint32_t>(uid64), nextStatus, count == 4 ? nick : nullptr)) {
      return reply("radar_peer_full");
    }
    if (radarEngine.consumePeerMemoryDirty() && !saveRadarPeerMemory()) {
      return reply("preferences_write");
    }
    reply();
  } else if (count == 2 && strcmp(tokens[0], "RADAR_PEER_DELETE") == 0) {
    uint64_t uid64 = 0;
    if (!hexArgument64(tokens[1], uid64) || uid64 == 0 || uid64 > 0xFFFFFFFFULL) {
      return reply("invalid_radar_peer");
    }
    radarEngine.deletePeerMemory(static_cast<uint32_t>(uid64));
    if (radarEngine.consumePeerMemoryDirty() && !saveRadarPeerMemory()) {
      return reply("preferences_write");
    }
    reply();
  } else if ((count == 1 || count == 2) && strcmp(tokens[0], "RADAR_PEER_CLEAR") == 0) {
    const bool includeWhitelist = (count == 2 && strcmp(tokens[1], "all") == 0);
    if (count == 2 && !includeWhitelist) return reply("invalid_radar_peer");
    radarEngine.clearPeerMemory(includeWhitelist);
    if (radarEngine.consumePeerMemoryDirty() && !saveRadarPeerMemory()) {
      return reply("preferences_write");
    }
    reply();
  } else if (count == 1 && strcmp(tokens[0], "RADAR_CLEAR") == 0) {
    radarEngine.clearHistory();
    reply();
  } else if (count == 2 && strcmp(tokens[0], "RADAR_SCOPE") == 0 && unsignedArgument(tokens[1], 1, n)) {
    reply(setRadarScope(n != 0));
  } else if (count == 3 && strcmp(tokens[0], "RADAR") == 0) {
    uint32_t mode = 0;
    if (!unsignedArgument(tokens[1], 1, n) || !unsignedArgument(tokens[2], 2, mode)) {
      return reply("invalid_radar_arguments");
    }
    reply(setRadar(n != 0, static_cast<uint8_t>(mode)));
  } else if ((count == 7 || count == 8) && strcmp(tokens[0], "RADAR_PROFILE") == 0) {
    uint64_t gmask = 0, c0 = 0, c1 = 0, c2 = 0, c3 = 0, acc = 0;
    char nick[BadgeRadar::kMaxNicknameBytes + 1] = {};
    if (!hexArgument64(tokens[1], gmask) || !hexArgument64(tokens[2], c0) || !hexArgument64(tokens[3], c1) ||
        !hexArgument64(tokens[4], c2) || !hexArgument64(tokens[5], c3) || !hexArgument64(tokens[6], acc) ||
        c0 > 0xFFFFFFULL || c1 > 0xFFFFFFULL || c2 > 0xFFFFFFULL || c3 > 0xFFFFFFULL || acc > 0xFFFFFFULL ||
        (count == 8 && !decodeNicknameToken(tokens[7], nick, BadgeRadar::kMaxNicknameBytes))) {
      return reply("invalid_radar_profile");
    }
    const uint32_t custom[BadgeRadar::kMaxCustomTags] = {
        static_cast<uint32_t>(c0), static_cast<uint32_t>(c1),
        static_cast<uint32_t>(c2), static_cast<uint32_t>(c3)};
    reply(setRadarProfile(gmask, custom, static_cast<uint32_t>(acc), count == 8 ? nick : radarProfile.nickname));
  } else if ((count == 4 || count == 5 || count == 6) && strcmp(tokens[0], "RADAR_SIM") == 0) {
    uint64_t gmask = 0, c0 = 0, uid64 = 0;
    char *end = nullptr;
    errno = 0;
    const long rssiVal = strtol(tokens[3], &end, 10);
    char nick[BadgeRadar::kMaxNicknameBytes + 1] = "SimPeer";
    const bool explicitUid = (count == 6);
    if (!hexArgument64(tokens[1], gmask) || !hexArgument64(tokens[2], c0) || c0 > 0xFFFFFFULL ||
        errno == ERANGE || !end || *end || rssiVal < -120 || rssiVal > 0 ||
        (count >= 5 && !decodeNicknameToken(tokens[4], nick, BadgeRadar::kMaxNicknameBytes)) ||
        (explicitUid && (!hexArgument64(tokens[5], uid64) || uid64 == 0 || uid64 > 0xFFFFFFFFULL))) {
      return reply("invalid_radar_sim");
    }
    BadgeRadar::PeerBeacon sim;
    sim.hasAdv = true;
    sim.hasScanResponse = true;
    sim.rollingId = explicitUid ? static_cast<uint32_t>(uid64) : (0x9000U + (++radarDemoStep));
    sim.gameMask = gmask;
    sim.customTags[0] = static_cast<uint32_t>(c0);
    BadgeRadar::copyUtf8Bounded(sim.nickname, BadgeRadar::kMaxNicknameBytes, nick);
    BadgeRadar::AlertEvent event;
    if (!radarEngine.ingest(radarProfile, sim, static_cast<int8_t>(rssiVal), millis(),
                            currentTimestampSec(), clockSynced, event, explicitUid)) {
      return reply("radar_no_match");
    }
    if (radarEngine.consumePeerMemoryDirty()) saveRadarPeerMemory();
    triggerRadarAlert(event);
    reply();
  } else if (count == 2 && strcmp(tokens[0], "TIME") == 0 && unsignedArgument(tokens[1], UINT32_MAX, n)) {
    clockBaseEpoch = n;
    clockBaseMillis = millis();
    clockSynced = (n != 0);
    reply();
  } else if (count == 3 && strcmp(tokens[0], "RADAR_STANDBY") == 0) {
    uint32_t wake = 0;
    if (!unsignedArgument(tokens[1], 1, n) || !unsignedArgument(tokens[2], 2, wake)) {
      return reply("invalid_radar_arguments");
    }
    reply(setRadarStandby(n != 0, static_cast<uint8_t>(wake)));
  } else if (count == 1 && strcmp(tokens[0], "POWEROFF") == 0) {
    reply(requestPmicPowerOff(false));
  } else if (count == 1 && strcmp(tokens[0], "SFX_LIST") == 0) {
    sendSfxList();
  } else if (count == 3 && strcmp(tokens[0], "SFX_CONFIG") == 0) {
    uint32_t vol = 0;
    if (!unsignedArgument(tokens[1], 1, n) || !unsignedArgument(tokens[2], 100, vol)) {
      return reply("invalid_sfx_arguments");
    }
    reply(setSfxConfig(n != 0, static_cast<uint8_t>(vol)));
  } else if (count == 2 && strcmp(tokens[0], "SFX_DELETE") == 0 && unsignedArgument(tokens[1], BadgeSfx::kMaxSlots - 1U, n)) {
    reply(deleteSfxSlot(static_cast<uint8_t>(n)));
  } else if (count == 3 && strcmp(tokens[0], "SFX_BIND") == 0) {
    char *end = nullptr;
    errno = 0;
    const long slotVal = strtol(tokens[2], &end, 10);
    if (errno == ERANGE || !end || *end || slotVal < -1 || slotVal >= static_cast<long>(BadgeSfx::kMaxSlots)) {
      return reply("invalid_sfx_slot");
    }
    reply(setSfxBind(tokens[1], static_cast<int>(slotVal)));
  } else if (count == 2 && strcmp(tokens[0], "SFX_PLAY") == 0) {
    if (!audio.ok) return reply("audio_unavailable");
    char *end = nullptr;
    errno = 0;
    const long slotVal = strtol(tokens[1], &end, 10);
    if (errno == ERANGE || !end || *end || slotVal < -3 || slotVal >= static_cast<long>(BadgeSfx::kMaxSlots)) {
      return reply("invalid_sfx_slot");
    }
    restoreActiveCpu();
    if (slotVal < 0) {
      const auto tier = slotVal == -3 ? BadgeRadar::MatchTier::Soulmate
                      : slotVal == -2 ? BadgeRadar::MatchTier::Resonance
                      : BadgeRadar::MatchTier::Signal;
      reply(audio.playChime(tier) ? nullptr : "audio_play_failed");
    } else {
      reply(playSfxSlotFile(static_cast<uint8_t>(slotVal)) ? nullptr : "audio_play_failed");
    }
  } else if (count == 4 && strcmp(tokens[0], "SFX_PUT") == 0) {
    uint32_t length = 0, crc = 0;
    if (!unsignedArgument(tokens[1], BadgeSfx::kMaxSlots - 1U, n) ||
        !unsignedArgument(tokens[2], BadgeSfx::kMaxFileBytes, length) || length < BadgeSfx::kHeaderBytes ||
        !unsignedArgument(tokens[3], UINT32_MAX, crc)) {
      return reply("invalid_sfx_upload");
    }
    const char *error = receiveSfx(static_cast<uint8_t>(n), length, crc);
    if (error) reply(error);
    else Serial.printf("OK %lu\n", static_cast<unsigned long>(n));
  } else if (count == 1 && strcmp(tokens[0], "NEXT") == 0) {
    reply(nextPicture());
  } else if (count == 1 && strcmp(tokens[0], "PREVIOUS") == 0) {
    reply(previousPicture());
  } else if (count == 2 && strcmp(tokens[0], "SHUFFLE") == 0 && unsignedArgument(tokens[1], 1, n)) {
    reply(setShuffle(n != 0));
  } else if (count == 1 && strcmp(tokens[0], "MENUFRAME") == 0) {
    sendMenuFrame();
  } else if (count == 1 && strcmp(tokens[0], "DISPLAYFRAME") == 0) {
    sendDisplayFrame();
  } else if (count == 2 && strcmp(tokens[0], "MENU") == 0 && unsignedArgument(tokens[1], 1, n)) {
    reply(setMenu(n != 0));
  } else if (count == 2 && strcmp(tokens[0], "MENUACT") == 0) {
    reply(menuAction(tokens[1]));
  } else if (count == 3 && strcmp(tokens[0], "SLIDESHOW") == 0) {
    uint32_t interval = 0;
    if (!unsignedArgument(tokens[1], 1, n) ||
        !unsignedArgument(tokens[2], 3600, interval) || interval < 2) {
      return reply("invalid_slideshow_arguments");
    }
    reply(setSlideshow(n != 0, interval));
  } else if (count == 4 && strcmp(tokens[0], "ANIMATION") == 0) {
    uint32_t motion = 0, period = 0;
    if (!unsignedArgument(tokens[1], 3, n) || !unsignedArgument(tokens[2], 3, motion) ||
        !unsignedArgument(tokens[3], 120, period) || period < 8) return reply("invalid_animation_arguments");
    reply(setAnimation(n, motion, period));
  } else if (count == 3 && strcmp(tokens[0], "AUTOSLEEP") == 0) {
    uint32_t batterySeconds = 0;
    if (!unsignedArgument(tokens[1], 86400, n) || !unsignedArgument(tokens[2], 86400, batterySeconds)) {
      return reply("invalid_autosleep_arguments");
    }
    reply(setAutoSleep(n, batterySeconds));
  } else if (count == 1 && strcmp(tokens[0], "REBOOT") == 0) {
    reply();
    Serial.flush();
    delay(100);
    ESP.restart();
  } else if (count == 2 && strcmp(tokens[0], "BRIGHT") == 0 && unsignedArgument(tokens[1], 180, n) && n >= 1) {
    reply(setBrightness(n));
  } else if (count == 2 && strcmp(tokens[0], "SLEEP") == 0 && unsignedArgument(tokens[1], 1, n)) {
    reply(setSleeping(n != 0));
  } else if (count == 2 && unsignedArgument(tokens[1], kMaxSlot, n)) {
    if (strcmp(tokens[0], "SHOW") == 0) reply(showPicture(n, true, true, true));
    else if (strcmp(tokens[0], "DELETE") == 0) reply(deletePicture(n));
    else if (strcmp(tokens[0], "GET") == 0) sendPicture(n);
    else reply("unknown_command");
  } else if (count == 4 && strcmp(tokens[0], "PUT") == 0) {
    uint32_t length = 0, crc = 0;
    const bool automatic = strcmp(tokens[1], "AUTO") == 0;
    if ((!automatic && !unsignedArgument(tokens[1], kMaxSlot, n)) ||
        !unsignedArgument(tokens[2], UINT32_MAX, length) || length < BadgeJpeg::kPrefixBytes + 2 ||
        !unsignedArgument(tokens[3], UINT32_MAX, crc)) return reply("invalid_upload_arguments");
    if (automatic) { if (nextSlotId < 0) return reply("slot_ids_exhausted"); n = nextSlotId; }
    const BadgeUpload::CommitResult upload = receivePicture(n, length, crc);
    if (menuOpen) drawMenu();
    clearGesture();
    resetSlideshowTimer();
    autoSleep.activity(millis());
    if (upload.error) {
      if (upload.saved) {
        Serial.printf("ERR %s %lu\n", upload.error, static_cast<unsigned long>(n));
      } else {
        reply(upload.error);
      }
    } else {
      Serial.printf("OK %lu\n", static_cast<unsigned long>(n));
    }
  } else {
    reply("invalid_command");
  }
  // Only bulk image I/O pauses motion. STATUS must not change its clock.
  if (strcmp(tokens[0], "GET") == 0 || strcmp(tokens[0], "PUT") == 0) animation.pauseClock();
}

void pollSerial() {
  // Bound work so a noisy USB host cannot starve physical controls indefinitely.
  for (unsigned budget = 0; budget < 512 && Serial.available(); ++budget) {
    const int value = Serial.read();
    if (value < 0) break;
    commandLastByte = millis();
    if (value == '\n') {
      commandLine[commandLength] = '\0';
      if (commandInvalid) reply("invalid_line");
      else dispatch(commandLine);
      commandLength = 0;
      commandInvalid = false;
    } else if (value == '\r' || value == '\t' || (value >= 32 && value <= 126)) {
      if (commandLength < sizeof(commandLine) - 1 && !commandInvalid) commandLine[commandLength++] = value;
      else commandInvalid = true;
    } else {
      commandInvalid = true;
    }
  }
  if ((commandLength || commandInvalid) && millis() - commandLastByte >= 2000) {
    commandLength = 0;
    commandInvalid = false;
    reply("command_timeout");
  }
}

void applyGesture(GestureAction action, int capturedButton = -1) {
  if (radarScopeOpen) {
    if (action == GestureAction::OpenMenu) { setRadarScope(false); setMenu(true); return; }
    if (action == GestureAction::Sleep) { setRadarScope(false); setSleeping(true); return; }
    if (action == GestureAction::Next || action == GestureAction::Previous ||
        action == GestureAction::Back || action == GestureAction::CloseMenu) {
      setRadarScope(false);
      return;
    }
  }
  if (radarAlertActive && (action == GestureAction::Next || action == GestureAction::Previous)) {
    standbyPulseWake = false;
    radarStandbyActive = false;
    radarBle.setScanTiming(BadgeRadar::BleRadio::kDefaultScanPeriodMs,
                           BadgeRadar::BleRadio::kDefaultScanDurationMs);
    dismissRadarAlert(true);
    return;
  }
  switch (action) {
    case GestureAction::Next: nextPicture(); break;
    case GestureAction::Previous: previousPicture(); break;
    case GestureAction::OpenMenu: setMenu(true); break;
    case GestureAction::CloseMenu: setMenu(false); break;
    case GestureAction::Back: menuAction("back"); break;
    case GestureAction::Sleep: setSleeping(true); break;
    case GestureAction::Button: {
      size_t count;
      const MenuButton *buttons = menuButtons(count);
      if (capturedButton >= 0 && static_cast<size_t>(capturedButton) < count)
        menuAction(buttons[capturedButton].action);
      break;
    }
    default: break;
  }
}

void pollControls() {
  const uint32_t now = millis();
  static uint32_t lastSleepTouchPoll = 0;
  if (touchOk) AutoSleep::pollTouchRelease(
      sleeping || pendingPowerOff != PowerOffReason::None, suppressTouch, now, lastSleepTouchPoll, [] {
    noInterrupts();
    touchInterrupt = false;
    interrupts();
    return touch.confirmedRelease();
  });
  if (touchOk && touchInterrupt && !(sleeping && suppressTouch)) {
    noInterrupts();
    touchInterrupt = false;
    interrupts();
    int16_t x[5] = {}, y[5] = {};
    const bool pressed = touch.getPoint(x, y, touch.getSupportTouchPoint()) != 0;
    fingerLastEvent = now;
    if (pressed || fingerDown) autoSleep.activity(now);
    if (suppressTouch) {
      if (!pressed) suppressTouch = false;
      else touchSuppressedAt = now;
    } else if (pressed) {
      fingerLastX = x[0];
      fingerLastY = y[0];
      if (!fingerDown) {
        fingerDown = true;
        gesture.begin(fingerLastX, fingerLastY, now, menuOpen,
                      menuOpen ? hitMenuButton(fingerLastX, fingerLastY) : -1, sleeping);
        if (sleeping) setSleeping(false);
      } else {
        gesture.move(fingerLastX, fingerLastY);
      }
    } else if (fingerDown) {
      // CST92xx release coordinates are not mirrored: use the last pressed
      // coordinate, but require the same captured control at both endpoints.
      const GestureAction action = gesture.release(now, menuOpen ? hitMenuButton(fingerLastX, fingerLastY) : -1);
      const int captured = gesture.button();
      fingerDown = false;
      applyGesture(action, captured);
    }
  }
  if (fingerDown) applyGesture(gesture.hold(now));
  if (fingerDown && now - fingerLastEvent > 2500) {
    fingerDown = false;
    gesture.cancel();
  }
  if (suppressTouch && !sleeping && pendingPowerOff == PowerOffReason::None &&
      now - touchSuppressedAt > 2500) suppressTouch = false;

  static bool bootRaw = digitalRead(kBootPin) == LOW;
  static bool bootStable = bootRaw;
  static bool bootArmed = false;
  static uint32_t bootChanged = now;
  const bool bootPressed = digitalRead(kBootPin) == LOW;
  if (bootPressed != bootRaw) {
    bootRaw = bootPressed;
    bootChanged = now;
  }
  if (bootRaw != bootStable && now - bootChanged >= 35) {
    bootStable = bootRaw;
    autoSleep.activity(now);
    if (bootStable) bootArmed = true;
    else if (bootArmed) {
      bootArmed = false;
      setMenu(!menuOpen);
    }
  }
  static uint32_t lastPowerPoll = 0;
  if (pmuOk && now - lastPowerPoll >= 100) {
    lastPowerPoll = now;
    power.getIrqStatus();
    const bool shortPress = power.isPekeyShortPressIrq();
    const bool keyPressEdge = power.isPekeyNegativeIrq();
    const bool keyReleaseEdge = power.isPekeyPositiveIrq();
    power.clearIrqStatus();
    if (keyPressEdge && !keyReleaseEdge) pmicPowerKeyActive = true;
    if (keyReleaseEdge) pmicPowerKeyActive = false;
    if (shortPress) setSleeping(!sleeping);
  }
}

void initStorage() {
  storageOk = LittleFS.begin(false, "/badge", 4, "badge");
  if (!storageOk) return; // Existing data is never automatically formatted.
  LittleFS.remove(kTemporary);
  LittleFS.remove(kSfxTemporary);
  catalogRevision = esp_random();
  for (auto &entry : sfxCatalog) entry = SfxSlotEntry{};
  sfxSlotMask = 0;
  File directory = LittleFS.open("/");
  if (!directory || !directory.isDirectory()) { storageOk = false; return; }
  for (File file = directory.openNextFile(); file; file = directory.openNextFile()) {
    uint32_t slot, storedCrc = 0, transferCrc = 0;
    uint8_t sfxSlot = 0;
    BadgeSfx::Header sfxHdr;
    if (!file.isDirectory() && BadgeJpeg::slotName(file.name(), slot) &&
        !inspectJpeg(file, storedCrc, transferCrc)) {
      catalog.push_back({static_cast<int32_t>(slot), static_cast<uint32_t>(file.size()), storedCrc, transferCrc});
    } else if (!file.isDirectory() && BadgeSfx::sfxSlotName(file.name(), sfxSlot) &&
               inspectSfxFile(file, sfxHdr, transferCrc)) {
      sfxCatalog[sfxSlot] = {true, static_cast<uint32_t>(file.size()), transferCrc, sfxHdr};
      sfxSlotMask |= static_cast<uint16_t>(1U << sfxSlot);
    }
    file.close(); delay(0); tickBootAnimation();
  }
  std::sort(catalog.begin(), catalog.end(), [](const SlotEntry& left, const SlotEntry& right) { return left.slot < right.slot; });
  publishCatalog();
}
} // namespace

void setup() {
  esp_log_level_set("*", ESP_LOG_NONE);
  Serial.setRxBufferSize(8192);
  Serial.setTxBufferSize(8192);
  Serial.setTxTimeoutMs(1000);
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  initCrc();
  preferencesOk = preferences.begin("picture-badge", false);
  if (preferencesOk) {
    brightness = preferences.getUChar("brightness", 80);
    if (brightness < 1 || brightness > 180) brightness = 80;
    const uint32_t packed = preferences.getUInt("slideshow", 10U << 1);
    const uint32_t interval = packed >> 1;
    if (interval >= 2 && interval <= 3600) {
      slideshowEnabled = (packed & 1U) != 0;
      slideshowInterval = interval;
    } else {
      slideshowError = "invalid_saved_slideshow";
    }
    const uint64_t sleepConfig = preferences.getULong64("auto_sleep", 15);
    const uint32_t usbSeconds = sleepConfig & 0x1FFFFU;
    const uint32_t batterySeconds = sleepConfig >> 17;
    if (AutoSleep::validTimeout(usbSeconds) && AutoSleep::validTimeout(batterySeconds) && (sleepConfig >> 34) == 0) {
      autoSleep.usbSeconds = usbSeconds;
      autoSleep.batterySeconds = batterySeconds;
    }
    const uint32_t savedAnimation = preferences.getUInt("animation", 1U | (2U << 2) | (24U << 4));
    const uint32_t period = savedAnimation >> 4;
    if ((savedAnimation & 3U) < 4U && period >= 8U && period <= 120U) {
      animation.transition = savedAnimation & 3U;
      animation.motion = (savedAnimation >> 2) & 3U;
      animation.rotationPeriod = period;
    } else {
      animation.error = "invalid_saved_animation";
    }
    radarEnabled = preferences.getBool("radar_en", false);
    const uint8_t savedAlert = preferences.getUChar("radar_alert", 0);
    radarAlertMode = savedAlert <= 2U ? static_cast<BadgeRadar::AlertMode>(savedAlert)
                                      : BadgeRadar::AlertMode::Full;
    radarStandbyEnabled = preferences.getBool("radar_sby", false);
    const uint8_t savedWake = preferences.getUChar("radar_wake", 2);
    radarWakeMode = savedWake <= 2U ? savedWake : 2U;
    sfxEnabled = preferences.getBool("sfx_en", false);
    sfxVolume = preferences.getUChar("sfx_vol", 75);
    if (sfxVolume > 100U) sfxVolume = 75U;
    if (preferences.getBytesLength("sfx_bind") == sizeof(sfxBindings)) {
      preferences.getBytes("sfx_bind", &sfxBindings, sizeof(sfxBindings));
    }
    radarProfile.gameMask = preferences.getULong64("radar_gmask", BadgeRadar::kDefaultGameMask);
    radarProfile.customTags[0] = preferences.getUInt("radar_c0", 0) & 0xFFFFFFU;
    radarProfile.customTags[1] = preferences.getUInt("radar_c1", 0) & 0xFFFFFFU;
    radarProfile.customTags[2] = preferences.getUInt("radar_c2", 0) & 0xFFFFFFU;
    radarProfile.customTags[3] = preferences.getUInt("radar_c3", 0) & 0xFFFFFFU;
    radarProfile.accentRgb = preferences.getUInt("radar_acc", 0) & 0xFFFFFFU;
    const String savedNick = preferences.getString("radar_nick", "Badge");
    BadgeRadar::copyUtf8Bounded(radarProfile.nickname, BadgeRadar::kMaxNicknameBytes, savedNick.c_str());
    const uint32_t derivedUid = BadgeRadar::deriveBadgeUid(ESP.getEfuseMac());
    radarBadgeUid = preferences.getUInt("radar_uid", 0);
    if (radarBadgeUid == 0) {
      radarBadgeUid = derivedUid;
      preferences.putUInt("radar_uid", radarBadgeUid);
    }
    radarBle.configureUid(radarBadgeUid);
    if (preferences.getBytesLength("radar_peers") == sizeof(BadgeRadar::PeerMemoryStore)) {
      BadgeRadar::PeerMemoryStore storedPeers;
      if (preferences.getBytes("radar_peers", &storedPeers, sizeof(storedPeers)) == sizeof(storedPeers)) {
        radarEngine.importPeerMemory(storedPeers);
      }
    }
  } else {
    radarBadgeUid = BadgeRadar::deriveBadgeUid(ESP.getEfuseMac());
    radarBle.configureUid(radarBadgeUid);
  }
  frame = static_cast<uint8_t *>(heap_caps_malloc(kFrameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  animationOk = animation.begin();
  pinMode(kTearingPin, INPUT);
  attachInterrupt(digitalPinToInterrupt(kTearingPin), onTearing, CHANGE);
  pinMode(kBootPin, INPUT_PULLUP);
  Wire.begin(IIC_SDA, IIC_SCL);
  Wire.setTimeOut(50);
  gravity.begin();
  audio.begin();
  audio.setVolume(sfxVolume);
  syncRadarStandbyPolicy();
  pmuOk = power.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);
  if (pmuOk) {
    pmicPowerOffReady = PmicPowerOff::configureOnLevel(
        power, XPOWERS_AXP2101_IRQ_OFF_ON_LEVEL_CTRL, XPOWERS_POWERON_2S);
    // Keep factory rail/charging settings; only enable measurement and key IRQ.
    power.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    power.clearIrqStatus();
    pmicPowerOffReady = power.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ |
                                        XPOWERS_AXP2101_PKEY_POSITIVE_IRQ |
                                        XPOWERS_AXP2101_PKEY_NEGATIVE_IRQ) &&
                        pmicPowerOffReady;
    power.enableBattDetection();
    power.enableBattVoltageMeasure();
  }
  pinMode(TP_RST, OUTPUT);
  digitalWrite(TP_RST, LOW);
  delay(30);
  digitalWrite(TP_RST, HIGH);
  delay(50);
  touch.setPins(TP_RST, TP_INT);
  touchOk = touch.begin(Wire, 0x5A, IIC_SDA, IIC_SCL);
  // Vendor CST92xx supports two contacts; reject unsupported larger reports
  // before ever passing our fixed five-element arrays to the driver.
  touchOk = touchOk && touch.getSupportTouchPoint() > 0 && touch.getSupportTouchPoint() <= 5;
  if (touchOk) {
    // begin() reads attributes in command mode; reset returns to touch reports.
    resetTouchReports();
  }
  displayOk = gfx.begin(40000000);
  if (displayOk) { gfx.setBrightness(brightness); enablePanelSync(); delay(50); }
  if (displayOk && frame) {
    bootAnimation.start(millis(), reinterpret_cast<uint16_t *>(frame));
    gfx.draw16bitRGBBitmap(0, 0, reinterpret_cast<uint16_t *>(frame), LCD_WIDTH, LCD_HEIGHT);
  }
  initStorage();
  player.reset(preferencesOk && preferences.getBool("shuffle", false), -1, catalogIds.data(), catalogIds.size(), esp_random());
  bool shown = false;
  const int remembered = preferencesOk ? preferences.getInt("current", -1) : -1;
  if (remembered >= 0 && hasSlot(remembered)) {
    shown = showPicture(remembered) == nullptr;
  }
  if (!shown) {
    for (const auto& entry : catalog) {
      if ((shown = showPicture(entry.slot) == nullptr)) break;
    }
  }
  bootAnimation.stop();
  if (!shown) drawWelcome();
  if (radarEnabled && !radarBle.setEnabled(true, radarProfile, millis())) {
    radarEnabled = false;
  }
  syncRadarStandbyPolicy();
  resetSlideshowTimer();
  autoSleep.activity(millis());
}

void loop() {
  pollSerial();
  executePmicPowerOff();
  pollControls();
  executePmicPowerOff();
  pollAutoSleep();
  executePmicPowerOff();
  audio.poll();
  pollRadar();
  applyStandbyCpuIfIdle();
  pollSlideshow();
  refreshGravity();
  animation.poll(!sleeping && !menuOpen && !radarScopeOpen && !radarAlertActive &&
                 current >= 0 && !commandLength && !fingerDown, brightness);
  delay(radarStandbyActive && sleeping && !standbyPulseWake ? 20 : 5);
}
