#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <string.h>

struct ToneStep {
  uint16_t freq;   // 0 = silence gap
  uint16_t durMs;
};

class SoundPlayer {
 public:
  void begin(uint8_t initialLevel = 2) {
    M5.Speaker.begin();
    M5.Speaker.setChannelVolume(0, 255);
    M5.Speaker.setChannelVolume(1, 165);  // Warm, non-piercing synth level for 6-8yo ears
    setVolumeLevel(initialLevel);
  }

  void setVolumeLevel(uint8_t level) {
    static constexpr uint8_t VOL_MAP[4] = {0, 65, 135, 220};
    if (level > 3) level = 3;
    _volLevel = level;
    M5.Speaker.setVolume(VOL_MAP[_volLevel]);
    if (_volLevel == 0) {
      stop();
    }
  }

  uint8_t getVolumeLevel() const {
    return _volLevel;
  }

  void stop() {
    M5.Speaker.stop();
    _queuedPath[0] = '\0';
    _toneCount = 0;
    _tonePos = 0;
    _toneNextMs = 0;
  }

  bool isPlaying() const {
    return M5.Speaker.isPlaying(0) > 0;
  }

  bool play(const char* path) {
    _queuedPath[0] = '\0';
    if (_volLevel == 0) return true;
    return playNow(path);
  }

  bool playSequence(const char* firstPath, const char* secondPath) {
    if (_volLevel == 0) return true;
    if (!playNow(firstPath)) {
      return playNow(secondPath);
    }
    strncpy(_queuedPath, secondPath, sizeof(_queuedPath) - 1);
    _queuedPath[sizeof(_queuedPath) - 1] = '\0';
    return true;
  }

  // Real-time non-blocking synth tone pattern on Channel 1 (zero flash I/O)
  void playTonePattern(const ToneStep* steps, int count) {
    if (_volLevel == 0 || !steps || count <= 0) return;
    if (count > MAX_TONE_STEPS) count = MAX_TONE_STEPS;
    memcpy(_toneQueue, steps, sizeof(ToneStep) * (size_t)count);
    _toneCount = count;
    _tonePos = 0;
    _toneNextMs = 0;
    stepTone(millis());
  }

  // ---- Differentiated Lightweight UI Feedback ----
  void playUiConfirm() {
    static constexpr ToneStep seq[] = {{784, 34}, {1175, 52}};
    playTonePattern(seq, 2);
  }

  void playUiBack() {
    static constexpr ToneStep seq[] = {{659, 34}, {440, 52}};
    playTonePattern(seq, 2);
  }

  void playUiToggle(bool on) {
    static constexpr ToneStep seqOn[]  = {{880, 32}, {1319, 48}};
    static constexpr ToneStep seqOff[] = {{659, 32}, {494, 48}};
    playTonePattern(on ? seqOn : seqOff, 2);
  }

  void playUiPage() {
    static constexpr ToneStep seq[] = {{740, 28}};
    playTonePattern(seq, 1);
  }

  // ---- Gameplay Escalation Audio ----
  void playRadarPingStep(int step) {
    playRadarPingProb(step, 40);
  }

  // Pitch scales dynamically with both scan climax step (0..6) AND live discovery probability (1..90%)!
  void playRadarPingProb(int step, int prob) {
    int s = (step < 0) ? 0 : (step > 6 ? 6 : step);
    int p = (prob < 1) ? 1 : (prob > 90 ? 90 : prob);
    uint16_t f = (uint16_t)(660 + s * 95 + p * 6);
    if (p >= 60) {
      uint16_t hi = (uint16_t)(f * 5 / 4);
      ToneStep seq[2] = {{f, 42}, {hi, 40}};
      playTonePattern(seq, 2);
    } else {
      ToneStep seq[1] = {{f, 44}};
      playTonePattern(seq, 1);
    }
  }

  // Crisp reactive sparkle pulse when shaking vigorously during radar scan!
  void playRadarShakePulse(int prob) {
    int p = (prob < 1) ? 1 : (prob > 90 ? 90 : prob);
    uint16_t f1 = (uint16_t)(520 + p * 9);
    uint16_t f2 = (uint16_t)(f1 + 220);
    ToneStep seq[2] = {{f1, 26}, {f2, 34}};
    playTonePattern(seq, 2);
  }

  void playRadarBoost() {
    static constexpr ToneStep seq[] = {{1047, 45}, {1568, 75}};
    playTonePattern(seq, 2);
  }

  // 6-beat escalating suspense double-pulse during WOBBLE (fills the silent 5.2s!)
  void playWobbleBeat(int step) {
    static constexpr uint16_t LOW_F[6]  = {196, 220, 247, 277, 311, 349};
    static constexpr uint16_t HIGH_F[6] = {247, 277, 311, 349, 392, 466};
    int idx = (step < 0) ? 0 : (step > 5 ? 5 : step);
    ToneStep seq[3] = {{LOW_F[idx], 45}, {0, 65}, {HIGH_F[idx], 65}};
    playTonePattern(seq, 3);
  }

  // Dramatic suspense crack right before Miracle Reversal triumph!
  void playMiracleCrack() {
    static constexpr ToneStep seq[] = {{523, 45}, {311, 85}, {0, 45}, {247, 75}};
    playTonePattern(seq, 4);
  }

  // Subtle harmonic chime on 25% / 50% / 75% energy milestones during ENCOUNTER
  void playMilestoneChime(int bucket) {
    static constexpr ToneStep s25[] = {{880, 35}, {1109, 48}};
    static constexpr ToneStep s50[] = {{1047, 35}, {1319, 52}};
    static constexpr ToneStep s75[] = {{1319, 35}, {1760, 60}};
    if (bucket == 1) playTonePattern(s25, 2);
    else if (bucket == 2) playTonePattern(s50, 2);
    else if (bucket >= 3) playTonePattern(s75, 2);
  }

  void playResistTick() {
    static constexpr ToneStep seq[] = {{240, 26}};
    playTonePattern(seq, 1);
  }

  void playBattlePop(int score, bool fever) {
    uint16_t base = (uint16_t)(520 + (score % 16) * 42);
    if (fever) {
      ToneStep seq[2] = {{base, 30}, {(uint16_t)(base + 280), 42}};
      playTonePattern(seq, 2);
    } else {
      ToneStep seq[1] = {{base, 32}};
      playTonePattern(seq, 1);
    }
  }

  void playFeverCue() {
    static constexpr ToneStep seq[] = {{1047, 38}, {1319, 38}, {1760, 70}};
    playTonePattern(seq, 3);
  }

  void update() {
    if (_volLevel == 0) return;
    if (_queuedPath[0] != '\0' && M5.Speaker.isPlaying(0) == 0) {
      char nextPath[64];
      strncpy(nextPath, _queuedPath, sizeof(nextPath) - 1);
      nextPath[sizeof(nextPath) - 1] = '\0';
      _queuedPath[0] = '\0';
      playNow(nextPath);
    }
    if (_tonePos < _toneCount) {
      uint32_t now = millis();
      if (_toneNextMs == 0 || (int32_t)(now - _toneNextMs) >= 0) {
        stepTone(now);
      }
    }
  }

 private:
  static constexpr int WAV_CACHE_SLOTS = 8;
  static constexpr size_t WAV_CACHE_MAX_BYTES = 96 * 1024;
  static constexpr int MAX_TONE_STEPS = 8;

  struct WavCacheSlot {
    uint8_t* buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    uint32_t lastUse = 0;
    char path[48] = {0};
  };

  uint8_t _volLevel = 2;
  WavCacheSlot _cache[WAV_CACHE_SLOTS];
  uint32_t _cacheTick = 0;
  uint8_t* _streamBuf = nullptr;
  size_t _streamCap = 0;
  char _queuedPath[64] = {0};

  ToneStep _toneQueue[MAX_TONE_STEPS] = {};
  int _toneCount = 0;
  int _tonePos = 0;
  uint32_t _toneNextMs = 0;

  void stepTone(uint32_t now) {
    if (_tonePos >= _toneCount) return;
    ToneStep s = _toneQueue[_tonePos++];
    if (s.freq > 0) {
      M5.Speaker.tone((float)s.freq, s.durMs, 1, true);
    }
    _toneNextMs = now + s.durMs;
  }

  bool playNow(const char* path) {
    if (!path || !path[0] || _volLevel == 0) return false;

    // 1) Fast PSRAM LRU cache hit (zero LittleFS I/O on frequent SFX!)
    for (int i = 0; i < WAV_CACHE_SLOTS; i++) {
      if (_cache[i].len > 0 && strcmp(_cache[i].path, path) == 0) {
        _cache[i].lastUse = ++_cacheTick;
        M5.Speaker.stop(0);
        return M5.Speaker.playWav(_cache[i].buf, _cache[i].len, 1, 0, true);
      }
    }

    File f = LittleFS.open(path, "r");
    if (!f) {
      Serial.printf("[Audio] Missing file: %s\n", path);
      return false;
    }
    size_t sz = f.size();
    if (sz == 0 || sz > 512 * 1024) {
      f.close();
      return false;
    }

    // Stop channel 0 before reusing or evicting any WAV buffer
    M5.Speaker.stop(0);

    // 2) Small/medium WAVs go into 8-slot PSRAM LRU cache
    if (sz <= WAV_CACHE_MAX_BYTES) {
      int slot = 0;
      for (int i = 0; i < WAV_CACHE_SLOTS; i++) {
        if (_cache[i].len == 0) {
          slot = i;
          break;
        }
        if (_cache[i].lastUse < _cache[slot].lastUse) {
          slot = i;
        }
      }
      auto& c = _cache[slot];
      if (sz > c.cap) {
        if (c.buf) heap_caps_free(c.buf);
        c.buf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!c.buf) c.buf = (uint8_t*)malloc(sz);
        c.cap = c.buf ? sz : 0;
      }
      if (!c.buf) {
        c.len = 0;
        c.path[0] = '\0';
        f.close();
        return false;
      }
      size_t rd = f.read(c.buf, sz);
      f.close();
      if (rd != sz) {
        c.len = 0;
        c.path[0] = '\0';
        return false;
      }
      c.len = sz;
      c.lastUse = ++_cacheTick;
      strncpy(c.path, path, sizeof(c.path) - 1);
      c.path[sizeof(c.path) - 1] = '\0';
      return M5.Speaker.playWav(c.buf, c.len, 1, 0, true);
    }

    // 3) Large character voice WAVs use dedicated PSRAM stream buffer
    if (sz > _streamCap) {
      if (_streamBuf) heap_caps_free(_streamBuf);
      _streamBuf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!_streamBuf) _streamBuf = (uint8_t*)malloc(sz);
      _streamCap = _streamBuf ? sz : 0;
    }
    if (!_streamBuf) {
      f.close();
      return false;
    }
    size_t rd = f.read(_streamBuf, sz);
    f.close();
    if (rd != sz) return false;
    return M5.Speaker.playWav(_streamBuf, sz, 1, 0, true);
  }
};
