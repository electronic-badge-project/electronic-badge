#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <ESP_I2S.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>
#include <string.h>
#include "pin_config.h"
#include "sfx_format.h"

namespace BadgeSfx {

// Non-blocking ES8311 + I2S + GPIO46 PA audio playback engine.
// All I2C register traffic stays strictly on Core 1 (same bus as touch/PMU/IMU),
// while the Core 0 worker streams decoded PCM frames from a PSRAM staging buffer.
class AudioEngine {
 public:
  bool ok = false;

  bool begin() {
    pinMode(PA, OUTPUT);
    digitalWrite(PA, LOW);

    if (!probeChip()) return false;

    staging_ = static_cast<uint8_t *>(
        heap_caps_malloc(kMaxFileBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!staging_) return false;

    i2s_.setPins(PIN_ES7210_BCLK, PIN_ES7210_LRCK, PIN_ES8311_DOUT, PIN_ES7210_DIN, PIN_ES7210_MCLK);
    if (!i2s_.begin(I2S_MODE_STD, kStandardSampleRate, I2S_DATA_BIT_WIDTH_16BIT,
                    I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
      return false;
    }

    if (!configureCodec16k()) return false;
    muteCodec(true);
    setCodecVolume(volume_);

    if (xTaskCreatePinnedToCore(workerEntry, "badge_audio", 4096, this, 1, &task_, 0) != pdPASS) {
      task_ = nullptr;
      return false;
    }

    ok = true;
    return true;
  }

  void setVolume(uint8_t percent) {
    if (percent > 100U) percent = 100U;
    volume_ = percent;
    if (ok) setCodecVolume(volume_);
  }

  uint8_t volume() const { return volume_; }
  bool playing() const { return playing_.load(std::memory_order_acquire); }

  // Core 1 cooperative maintenance: re-mutes ES8311 DAC after Core 0 finishes playback.
  void poll() {
    if (!ok) return;
    if (needsMute_.exchange(false, std::memory_order_acq_rel)) {
      muteCodec(true);
    }
  }

  void stop() {
    if (!ok) return;
    abortRequested_.store(true, std::memory_order_release);
    const uint32_t started = millis();
    while (playing_.load(std::memory_order_acquire) && millis() - started < 120U) {
      delay(2);
    }
    digitalWrite(PA, LOW);
    muteCodec(true);
    needsMute_.store(false, std::memory_order_release);
  }

  bool playChime(BadgeRadar::MatchTier tier) {
    if (!ok || !task_ || volume_ == 0) return false;
    cancelPending();
    jobKind_ = JobKind::Chime;
    jobTier_ = tier;
    return launchJob();
  }

  // Copies a validated .bsfx file buffer into PSRAM staging and begins non-blocking playback.
  bool playBsfx(const Header &header, const uint8_t *payload, size_t payloadLength) {
    if (!ok || !task_ || !staging_ || !payload || volume_ == 0) return false;
    if (payloadLength > kMaxFileBytes - kHeaderBytes || payloadLength != header.payloadBytes) return false;
    cancelPending();
    memcpy(staging_, payload, payloadLength);
    jobKind_ = JobKind::Bsfx;
    jobHeader_ = header;
    return launchJob();
  }

  void shutdown() {
    stop();
    if (ok) {
      writeReg(0x12, 0x02); // Power down DAC
      writeReg(0x0D, 0xFC); // Power down analog rails
    }
    digitalWrite(PA, LOW);
  }

 private:
  static constexpr uint8_t kEs8311Addr = 0x18U;
  enum class JobKind : uint8_t { None, Chime, Bsfx };

  bool writeReg(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(kEs8311Addr);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
  }

  bool readReg(uint8_t reg, uint8_t &value) {
    Wire.beginTransmission(kEs8311Addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<int>(kEs8311Addr), 1) != 1) return false;
    value = static_cast<uint8_t>(Wire.read());
    return true;
  }

  bool probeChip() {
    uint8_t id1 = 0, id2 = 0;
    return readReg(0xFD, id1) && readReg(0xFE, id2) && id1 == 0x83U && id2 == 0x11U;
  }

  // Matches vendor Waveshare 07_ES8311 setup for 16 kHz / 16-bit I2S with 4.096 MHz MCLK.
  bool configureCodec16k() {
    if (!writeReg(0x00, 0x1F) || !writeReg(0x00, 0x00) || !writeReg(0x00, 0x80)) return false;
    if (!writeReg(0x01, 0x3F)) return false; // Enable all clocks from MCLK pin
    // 16 kHz @ 4.096 MHz MCLK: pre_div=1, pre_multi=0, adc_div=1, dac_div=1, bclk_div=4, lrck=0x00FF
    if (!writeReg(0x02, 0x00) || !writeReg(0x03, 0x10) || !writeReg(0x04, 0x10) ||
        !writeReg(0x05, 0x00) || !writeReg(0x06, 0x03) || !writeReg(0x07, 0x00) ||
        !writeReg(0x08, 0xFF)) {
      return false;
    }
    // Slave I2S, 16-bit resolution on SDP In & Out
    if (!writeReg(0x09, 0x0C) || !writeReg(0x0A, 0x0C)) return false;
    // Analog power-up, DAC on, HP drive on, bypass equalizers
    if (!writeReg(0x0D, 0x01) || !writeReg(0x0E, 0x02) || !writeReg(0x12, 0x00) ||
        !writeReg(0x13, 0x10) || !writeReg(0x1C, 0x6A) || !writeReg(0x37, 0x08)) {
      return false;
    }
    return true;
  }

  void setCodecVolume(uint8_t percent) {
    const uint8_t reg32 = percent == 0 ? 0U : static_cast<uint8_t>((static_cast<uint32_t>(percent) * 256U / 100U) - 1U);
    writeReg(0x32, reg32);
  }

  void muteCodec(bool muted) {
    uint8_t reg31 = 0;
    if (!readReg(0x31, reg31)) return;
    if (muted) reg31 |= (1U << 6) | (1U << 5);
    else reg31 &= static_cast<uint8_t>(~((1U << 6) | (1U << 5)));
    writeReg(0x31, reg31);
  }

  void cancelPending() {
    if (playing_.load(std::memory_order_acquire)) {
      abortRequested_.store(true, std::memory_order_release);
      const uint32_t started = millis();
      while (playing_.load(std::memory_order_acquire) && millis() - started < 120U) {
        delay(2);
      }
    }
    abortRequested_.store(false, std::memory_order_release);
    needsMute_.store(false, std::memory_order_release);
  }

  bool launchJob() {
    setCodecVolume(volume_);
    muteCodec(false);
    playing_.store(true, std::memory_order_release);
    xTaskNotifyGive(task_);
    return true;
  }

  static void workerEntry(void *param) {
    static_cast<AudioEngine *>(param)->workerLoop();
  }

  void writeMonoChunk(const int16_t *mono, size_t count) {
    int16_t stereo[256]; // 128 stereo frames
    size_t offset = 0;
    while (offset < count && !abortRequested_.load(std::memory_order_acquire)) {
      const size_t n = (count - offset) < 128U ? (count - offset) : 128U;
      for (size_t i = 0; i < n; ++i) {
        stereo[i * 2U] = mono[offset + i];
        stereo[i * 2U + 1U] = mono[offset + i];
      }
      i2s_.write(reinterpret_cast<const uint8_t *>(stereo), n * 4U);
      offset += n;
    }
  }

  void writeSilenceMs(uint32_t ms) {
    int16_t zeros[128] = {};
    uint32_t frames = (kStandardSampleRate * ms) / 1000U;
    while (frames > 0) {
      const size_t n = frames < 64U ? frames : 64U;
      i2s_.write(reinterpret_cast<const uint8_t *>(zeros), n * 4U);
      frames -= static_cast<uint32_t>(n);
    }
  }

  void playJobBsfx() {
    const Header h = jobHeader_;
    ImaAdpcmDecoder adpcm;
    if (h.codec == Codec::ImaAdpcm) {
      adpcm.reset(h.initialPredictor, h.initialStepIndex);
    }

    auto readSourceSample = [&](uint32_t idx) -> int16_t {
      if (idx >= h.sampleCount) return 0;
      if (h.codec == Codec::Pcm16Le) {
        return static_cast<int16_t>(readLe16(staging_ + idx * 2U));
      }
      if (idx == 0) return h.initialPredictor;
      const uint32_t nibIdx = idx - 1U;
      const uint8_t byte = staging_[nibIdx / 2U];
      const uint8_t nib = (nibIdx & 1U) == 0U ? (byte & 0x0FU) : (byte >> 4);
      return adpcm.decodeNibble(nib);
    };

    const uint32_t outSamples =
        h.sampleRate == kStandardSampleRate
            ? h.sampleCount
            : static_cast<uint32_t>((static_cast<uint64_t>(h.sampleCount) * kStandardSampleRate) / h.sampleRate);
    const uint32_t fadeSamples = 128U; // 8 ms anti-pop ramp
    int16_t mono[128];

    if (h.sampleRate == kStandardSampleRate) {
      uint32_t pos = 0;
      while (pos < outSamples && !abortRequested_.load(std::memory_order_acquire)) {
        const size_t n = (outSamples - pos) < 128U ? static_cast<size_t>(outSamples - pos) : 128U;
        for (size_t i = 0; i < n; ++i) {
          int32_t s = readSourceSample(pos + static_cast<uint32_t>(i));
          const uint32_t cur = pos + static_cast<uint32_t>(i);
          if (cur < fadeSamples) s = (s * static_cast<int32_t>(cur)) / static_cast<int32_t>(fadeSamples);
          else if (cur + fadeSamples > outSamples) {
            s = (s * static_cast<int32_t>(outSamples - cur)) / static_cast<int32_t>(fadeSamples);
          }
          mono[i] = static_cast<int16_t>(s);
        }
        writeMonoChunk(mono, n);
        pos += static_cast<uint32_t>(n);
      }
      return;
    }

    // Sequential linear resampler for non-16kHz clips (8k / 22.05k / 24k -> 16k).
    const uint32_t stepFp = static_cast<uint32_t>((static_cast<uint64_t>(h.sampleRate) << 16) / kStandardSampleRate);
    uint32_t srcPosFp = 0;
    uint32_t decodedSrc = 0;
    int16_t curSample = readSourceSample(0);
    int16_t nextSample = h.sampleCount > 1U ? readSourceSample(1) : curSample;
    decodedSrc = h.sampleCount > 1U ? 1U : 0U;

    uint32_t outPos = 0;
    while (outPos < outSamples && !abortRequested_.load(std::memory_order_acquire)) {
      const size_t n = (outSamples - outPos) < 128U ? static_cast<size_t>(outSamples - outPos) : 128U;
      for (size_t i = 0; i < n; ++i) {
        const uint32_t whole = srcPosFp >> 16;
        const uint32_t frac = srcPosFp & 0xFFFFU;
        while (decodedSrc < whole + 1U && decodedSrc + 1U < h.sampleCount) {
          curSample = nextSample;
          ++decodedSrc;
          nextSample = readSourceSample(decodedSrc);
        }
        int32_t s = curSample + ((static_cast<int32_t>(nextSample - curSample) * static_cast<int32_t>(frac)) >> 16);
        const uint32_t cur = outPos + static_cast<uint32_t>(i);
        if (cur < fadeSamples) s = (s * static_cast<int32_t>(cur)) / static_cast<int32_t>(fadeSamples);
        else if (cur + fadeSamples > outSamples) {
          s = (s * static_cast<int32_t>(outSamples - cur)) / static_cast<int32_t>(fadeSamples);
        }
        mono[i] = static_cast<int16_t>(s);
        srcPosFp += stepFp;
      }
      writeMonoChunk(mono, n);
      outPos += static_cast<uint32_t>(n);
    }
  }

  void workerLoop() {
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      digitalWrite(PA, HIGH);
      writeSilenceMs(14U); // Let class-D amplifier bias settle cleanly before signal

      if (jobKind_ == JobKind::Chime) {
        SynthChime chime;
        chime.start(jobTier_);
        int16_t mono[128];
        while (!chime.done() && !abortRequested_.load(std::memory_order_acquire)) {
          const size_t n = chime.render(mono, 128U);
          if (n > 0) writeMonoChunk(mono, n);
        }
      } else if (jobKind_ == JobKind::Bsfx) {
        playJobBsfx();
      }

      writeSilenceMs(28U);
      digitalWrite(PA, LOW);
      jobKind_ = JobKind::None;
      needsMute_.store(true, std::memory_order_release);
      playing_.store(false, std::memory_order_release);
    }
  }

  I2SClass i2s_;
  TaskHandle_t task_ = nullptr;
  uint8_t *staging_ = nullptr;
  uint8_t volume_ = 75U;
  JobKind jobKind_ = JobKind::None;
  BadgeRadar::MatchTier jobTier_ = BadgeRadar::MatchTier::Signal;
  Header jobHeader_;
  std::atomic<bool> playing_{false};
  std::atomic<bool> abortRequested_{false};
  std::atomic<bool> needsMute_{false};
};

}  // namespace BadgeSfx
