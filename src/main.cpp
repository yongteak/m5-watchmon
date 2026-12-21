#include <Arduino.h>
#include <LittleFS.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <math.h>

#include "audio.h"
#include "game_logic.h"
#include "roster.h"

// ============================================================================
// Apple Watch / HIG Minimalist Palette & Geometry (468x468 Circular OLED)
// ============================================================================
static constexpr int SCR_W = 468;
static constexpr int SCR_H = 468;
static constexpr int CX = SCR_W / 2;
static constexpr int CY = SCR_H / 2;

static constexpr int IMG_SZ     = 184;
static constexpr int THUMB_SZ   = 100;
static constexpr int MINI_SZ    = 64;
static constexpr int TRAINER_SZ = 224;

// Bezel-aligned tilted corner button geometry (10:30 Yellow / 1:30 Blue)
static constexpr int BTN_L_CX = 106;
static constexpr int BTN_L_CY = 102;
static constexpr int BTN_R_CX = 362;
static constexpr int BTN_R_CY = 102;

static constexpr int VOL_CX   = CX;
static constexpr int VOL_CY   = 58;

static constexpr int PARTNER_CX  = 346;
static constexpr int PARTNER_CY  = 294;
static constexpr int PARTNER_R   = 33;

static constexpr int SETTINGS_CX = 122;
static constexpr int SETTINGS_CY = 294;
static constexpr int SETTINGS_R  = 30;

// Apple System Dark Mode Palette
static constexpr uint32_t COL_BG       = 0x000000;
static constexpr uint32_t COL_SURFACE  = 0x161618;
static constexpr uint32_t COL_TRACK    = 0x242426;
static constexpr uint32_t COL_HAIRLINE = 0x38383A;
static constexpr uint32_t COL_TEXT     = 0xF5F5F7;
static constexpr uint32_t COL_MUTED    = 0x8E8E93;
static constexpr uint32_t COL_DIM      = 0x48484A;

static constexpr uint32_t COL_YELLOW   = 0xFFD60A;  // Hardware Yellow (BtnA)
static constexpr uint32_t COL_BLUE     = 0x64D2FF;  // Hardware Blue (BtnB)
static constexpr uint32_t COL_GREEN    = 0x30D158;  // Lv2 / Progress / Coop
static constexpr uint32_t COL_PURPLE   = 0xBF5AF2;  // Lv4 / Training
static constexpr uint32_t COL_RED      = 0xFF453A;  // Mute / Danger
static constexpr uint32_t COL_PINK     = 0xFF375F;  // Hearts / Affection
static constexpr uint32_t COL_GOLD     = 0xFF9F0A;  // Golden Boss (distinct from Lv5 Rainbow!)

// 5-segment Rainbow colors for Lv5
static constexpr uint32_t RAINBOW_5[5] = {
  0xFF453A, 0xFF9F0A, 0xFFD60A, 0x30D158, 0x64D2FF
};

static constexpr uint32_t IDLE_SLEEP_MS    = 60000;
static constexpr uint32_t PET_COOLDOWN_MS  = 2500;
static constexpr uint32_t REST_REMIND_MS   = 15UL * 60UL * 1000UL;  // 15 min gentle rest guard

static constexpr uint8_t GOAL_SWINGS = 8;
static constexpr uint8_t GOAL_PETS   = 2;
static constexpr uint8_t GOAL_COOP   = 1;

// ============================================================================
// Game States
// ============================================================================
enum class Screen : uint8_t {
  START,
  INTRO_SPIN,
  SCAN_MISS,
  ENCOUNTER,
  WOBBLE,
  ESCAPED,
  CAUGHT,
  DETAIL,
  LEVEL_UP,
  DEX,
  BATTLE,
  TRAIN,
  SETTINGS,
  REST,
  RESET_CONFIRM,
};

enum class BattlePhase : uint8_t {
  P1_READY,
  P1_SHAKE,
  P2_READY,
  P2_SHAKE,
  RESULT,
};

enum class TrainDir : uint8_t {
  LEFT = 0,
  RIGHT = 1,
  UP = 2,
};

struct HeartParticle {
  bool active;
  float x;
  float y;
  uint32_t birthMs;
};

// ============================================================================
// Globals
// ============================================================================
static LGFX_Sprite canvas(&M5.Display);
static LGFX_Sprite lblSpr(&canvas);
static lgfx::VLWfont font22;
static lgfx::VLWfont font32;
static lgfx::PointerWrapper fontWrap22;
static lgfx::PointerWrapper fontWrap32;
static uint8_t* fontBuf22 = nullptr;
static uint8_t* fontBuf32 = nullptr;
static bool fontsReady = false;

static SoundPlayer sfx;
static Preferences prefs;
static CaughtRecord records[ROSTER_COUNT];

static Screen curScreen = Screen::START;
static Screen returnScreen = Screen::START;

static int trainerIdx = 0;
static int partnerIdx = -1;
static uint8_t volLevel = 2;

// Balance & Progression (NVS persisted)
static uint8_t pityCount = 0;
static uint8_t missStreak = 0;    // Consecutive radar misses (>=2 guarantees next discovery)
static uint8_t escapeStreak = 0;  // Consecutive escapes (>=2 guarantees next capture!)
static uint16_t coopBest = 0;
static uint16_t trainBest = 0;
static uint8_t mSwings = 0;
static uint8_t mPets = 0;
static uint8_t mCoop = 0;
static uint8_t goldNext = 0;

// Apple Watch Settings & Debug Flags (NVS persisted)
static bool vibEnabled = true;
static bool restEnabled = true;
static bool dbgFastScan = false;
static bool dbgAlwaysFind = false;
static bool dbgForceGold = false;
static bool dbgHighLevel = false;
static int settingsPage = 0;  // 0 = General, 1 = Debug

// Active playtime tracking for 15-min gentle rest reminder
static uint32_t activePlayMs = 0;
static uint32_t lastLoopMs = 0;

// Non-blocking multi-step haptic pattern engine (up to 8 PWM steps, +15% silent-mode boost)
struct HapticStep {
  uint8_t intensity;  // 0 = pause gap
  uint16_t durMs;
};
static constexpr int MAX_VIB_STEPS = 8;
static HapticStep vibQueue[MAX_VIB_STEPS] = {};
static int vibCount = 0;
static int vibPos = 0;
static uint32_t vibNextMs = 0;

// Sleep / idle
static uint32_t lastActivityMs = 0;
static bool screenSleeping = false;

// Touch & drag tracking
static bool touchDown = false;
static int16_t touchStartX = 0;
static int16_t touchStartY = 0;
static int16_t touchLastX = 0;
static int16_t touchLastY = 0;
static float touchDragAccum = 0.0f;
static bool petTriggeredThisTouch = false;

// Home animations
static uint32_t partnerBounceMs = 0;
static uint32_t trainerFlashMs = 0;

// Blue 3s reset hold on START
static uint32_t blueHoldStartMs = 0;
static uint32_t resetEnterMs = 0;
static bool resetReleasedFirst = false;
static uint32_t resetBothStartMs = 0;
static bool resetFromDebug = false;

// 8.8s 5-stage Active Radar Discovery Model (ARDM v1.0, 0.86s when dbgFastScan is ON)
static uint32_t introSpinStartMs = 0;
static float radarBlipAngle = 0.0f;
static int radarBlipDist = 90;
static float radarBlip2Angle = 2.2f;
static int radarBlip2Dist = 115;
static int radarBuzzStep = 0;
static bool scanMovedBoost = false;
static bool scanResolved = false;
static bool scanFound = false;
static float scanPrevAccelMag = 1.0f;
static float scanShakeEnergy = 0.0f;
static int scanFindProb = 1;
static float scanDisplayProb = 1.0f;
static int scanCaughtSnapshot = 0;
static float scanSpamHeat = 0.0f;
static float scanFoundHeat = 0.0f;
static uint32_t lastScanStartMs = 0;
static uint32_t scanShakeFlashMs = 0;
static uint32_t lastRadarShakeFbMs = 0;
static uint8_t scanMissMsgIdx = 0;

// Encounter / Stat-Driven Vibe Power state
static int curIdx = 0;
static bool curGolden = false;
static uint8_t curWildLevel = 1;  // Level of the wild encounter (1..5)
static bool curFriendlyDiscount = false;
static float curEnergy = 0.0f;
static float targetEnergy = 160.0f;
static int superHits = 0;
static int tapCombo = 0;
static bool bossPhase2Triggered = false;
static const char* lastHitLabel = nullptr;
static uint32_t lastHitColor = COL_GREEN;
static uint32_t lastActionMs = 0;
static uint32_t lastDecayMs = 0;
static uint32_t actionFlashMs = 0;
static uint32_t bossHandoffUntilMs = 0;
static uint32_t encCancelHoldMs = 0;
static int encCancelTickStep = 0;
static int encMilestone = 0;
static uint32_t lastResistFbMs = 0;
static bool encHadAction = false;
static uint32_t encStartMs = 0;
static float prevAccelMag = 1.0f;

// 6.2s 4-Act Suspense Outcome Show & Caught state
static uint32_t wobbleStartMs = 0;
static int wobbleBuzzStep = 0;
static bool wobbleWillCatch = true;
static bool wobbleMiracle = false;
static bool wobbleOutcomeSfxPlayed = false;
static uint32_t caughtStartMs = 0;
static bool lastCaughtWasNew = false;
static uint8_t lastCaughtOldLevel = 0;
static bool lastCaughtStatUp = false;

// Detail, Level-Up (0.65s) & Lv5 Signature Dance state
static int detailTab = 0;
static uint32_t detailBounceMs = 0;
static uint32_t lastPetMs = 0;
static uint32_t danceUntilMs = 0;
static uint32_t levelUpStartMs = 0;
static uint8_t levelUpTargetLv = 2;
static HeartParticle heartsFx[6] = {};

// Dex state (unified caught-only list across all 110 species) & uncaught hint
static int dexPage = 0;
static const char* dexHintText = nullptr;
static uint32_t dexHintUntilMs = 0;

// Coop-First / VS Play state
static bool coopMode = true;
static BattlePhase battlePhase = BattlePhase::P1_READY;
static int battleP1Idx = 0;
static int battleP2Idx = 0;
static uint32_t battleTimerMs = 0;
static int battleP1Score = 0;
static int battleP2Score = 0;
static bool battleNewRecord = false;
static bool battleFeverCued = false;

// Lv4+ Fail-free Directional Training state
static int trainRound = 0;        // 0..4 (5 rounds)
static int trainScore = 0;
static bool trainDone = false;
static TrainDir trainTarget = TrainDir::LEFT;
static uint32_t trainFeedbackUntilMs = 0;
static bool trainLastExact = false;
static uint32_t lastTrainDetectMs = 0;
static float prevAx = 0.0f, prevAy = 0.0f, prevAz = 1.0f;

// 6-slot PSRAM LRU image cache (eliminates per-frame LittleFS open + malloc/free)
struct JpgCacheSlot {
  uint8_t* buf = nullptr;
  size_t len = 0;
  size_t cap = 0;
  uint32_t lastUse = 0;
  char path[64] = {0};
};
static constexpr int IMG_CACHE_SLOTS = 6;
static JpgCacheSlot imgSlots[IMG_CACHE_SLOTS];
static uint32_t imgCacheTick = 0;

// ============================================================================
// Helpers: Haptics, Level/Shard Math, Storage, Images
// ============================================================================
static bool hasAnyDebugActive() {
  return dbgFastScan || dbgAlwaysFind || dbgForceGold || dbgHighLevel;
}

static uint8_t scaleVibForSilent(uint8_t intensity) {
  if (intensity == 0) return 0;
  if (volLevel == 0) {
    int boosted = ((int)intensity * 115) / 100 + 8;
    return (uint8_t)(boosted > 255 ? 255 : boosted);
  }
  return intensity;
}

static void stopHaptics() {
  vibCount = 0;
  vibPos = 0;
  vibNextMs = 0;
  M5.Power.setVibration(0);
}

static void triggerHapticPattern(const HapticStep* steps, int count) {
  if (!vibEnabled || !steps || count <= 0) return;
  if (count > MAX_VIB_STEPS) count = MAX_VIB_STEPS;
  memcpy(vibQueue, steps, sizeof(HapticStep) * (size_t)count);
  vibCount = count;
  vibPos = 0;
  HapticStep s = vibQueue[vibPos++];
  M5.Power.setVibration(scaleVibForSilent(s.intensity));
  vibNextMs = millis() + s.durMs;
}

static void triggerBuzz(uint8_t intensity, uint32_t durationMs) {
  HapticStep seq[1] = {{intensity, (uint16_t)min((uint32_t)2000, durationMs)}};
  triggerHapticPattern(seq, 1);
}

static void triggerHeartbeatBuzz(uint8_t i1, uint32_t d1, uint32_t gapMs, uint8_t i2, uint32_t d2) {
  HapticStep seq[3] = {
    {i1, (uint16_t)d1},
    {0, (uint16_t)gapMs},
    {i2, (uint16_t)d2},
  };
  triggerHapticPattern(seq, 3);
}

static void triggerHapticBossAlarm() {
  static constexpr HapticStep seq[] = {{200, 90}, {0, 70}, {225, 90}, {0, 70}, {255, 150}};
  triggerHapticPattern(seq, 5);
}

static void triggerHapticCatchTriumph() {
  static constexpr HapticStep seq[] = {{130, 55}, {0, 45}, {185, 65}, {0, 45}, {250, 160}};
  triggerHapticPattern(seq, 5);
}

static void triggerHapticMiracleReversal() {
  static constexpr HapticStep seq[] = {{190, 60}, {0, 150}, {210, 65}, {0, 55}, {255, 165}};
  triggerHapticPattern(seq, 5);
}

static void triggerHapticEscapeFade() {
  static constexpr HapticStep seq[] = {{200, 75}, {0, 35}, {130, 65}, {0, 35}, {70, 70}};
  triggerHapticPattern(seq, 5);
}

static void triggerHapticPurr() {
  static constexpr HapticStep seq[] = {{75, 45}, {115, 65}, {75, 45}, {0, 45}, {95, 55}};
  triggerHapticPattern(seq, 5);
}

static void updateHaptics() {
  if (vibNextMs == 0) return;
  uint32_t now = millis();
  if ((int32_t)(now - vibNextMs) >= 0) {
    if (vibPos < vibCount) {
      HapticStep s = vibQueue[vibPos++];
      M5.Power.setVibration(scaleVibForSilent(s.intensity));
      vibNextMs = now + s.durMs;
    } else {
      stopHaptics();
    }
  }
}

static bool inCircle(int16_t x, int16_t y, int cx, int cy, int r) {
  int dx = x - cx;
  int dy = y - cy;
  return (dx * dx + dy * dy) <= (r * r);
}

static bool isTapLeftCorner(int16_t x, int16_t y) {
  return inCircle(x, y, BTN_L_CX, BTN_L_CY, 44);
}

static bool isTapRightCorner(int16_t x, int16_t y) {
  return inCircle(x, y, BTN_R_CX, BTN_R_CY, 44);
}

static bool isTapVolume(int16_t x, int16_t y) {
  return (x >= 190 && x <= 278 && y >= 24 && y <= 96);
}

static uint8_t getLevelColorIdx(uint8_t level) {
  return level > MAX_LEVEL ? MAX_LEVEL : level;
}

static uint32_t getLevelSolidColor(uint8_t level) {
  switch (getLevelColorIdx(level)) {
    case 2: return COL_GREEN;
    case 3: return COL_BLUE;
    case 4: return COL_PURPLE;
    case 5: return COL_YELLOW;
    default: return COL_DIM;
  }
}

static int calcCharBonus(int idx) {
  const auto& sp = ROSTER[idx];
  const auto& rec = records[idx];
  return game_logic::calcCharBonusPure(rec.statPower, rec.statSpeed,
                                       sp.basePower, sp.baseSpeed,
                                       rec.level, rec.hearts);
}

static int countCompletedStamps() {
  int n = 0;
  if (mSwings >= GOAL_SWINGS) n++;
  if (mPets >= GOAL_PETS) n++;
  if (mCoop >= GOAL_COOP) n++;
  return n;
}

static const char* uKey(const char* suffix, char* buf, size_t sz) {
  snprintf(buf, sz, "u%d_%s", trainerIdx, suffix);
  return buf;
}

static void saveMissions() {
  char k[16];
  prefs.putUChar(uKey("msw", k, sizeof(k)), mSwings);
  prefs.putUChar(uKey("mpt", k, sizeof(k)), mPets);
  prefs.putUChar(uKey("mcp", k, sizeof(k)), mCoop);
  prefs.putUChar(uKey("gld", k, sizeof(k)), goldNext);
}

static void savePartner()      { char k[16]; prefs.putInt(uKey("part", k, sizeof(k)), partnerIdx); }
static void savePity()         { char k[16]; prefs.putUChar(uKey("pity", k, sizeof(k)), pityCount); }
static void saveMissStreak()   { char k[16]; prefs.putUChar(uKey("miss", k, sizeof(k)), missStreak); }
static void saveEscapeStreak() { char k[16]; prefs.putUChar(uKey("esc", k, sizeof(k)), escapeStreak); }
static void saveFoundHeat()    {
  char k[16];
  uint8_t enc = (uint8_t)min(40, max(0, (int)lroundf(scanFoundHeat * 10.0f)));
  prefs.putUChar(uKey("fh", k, sizeof(k)), enc);
}
static void saveCoopBest()     { char k[16]; prefs.putUShort(uKey("coop", k, sizeof(k)), coopBest); }
static void saveTrainBest()    { char k[16]; prefs.putUShort(uKey("trn", k, sizeof(k)), trainBest); }

static void checkStampCompletion() {
  if (goldNext == 0 && countCompletedStamps() == 3) {
    goldNext = 1;
    saveMissions();
  }
}

static bool loadVlwFromFS(const char* path, uint8_t*& outBuf, lgfx::PointerWrapper& wrap, lgfx::VLWfont& font) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  size_t sz = f.size();
  outBuf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!outBuf) outBuf = (uint8_t*)malloc(sz);
  if (!outBuf) {
    f.close();
    return false;
  }
  size_t rd = f.read(outBuf, sz);
  f.close();
  if (rd != sz) return false;
  wrap = lgfx::PointerWrapper(outBuf, sz);
  bool ok = font.loadFont(&wrap);
  Serial.printf("[Font] %s (%u bytes) loaded=%d\n", path, (unsigned)sz, ok);
  return ok;
}

static void useFont22() {
  if (fontsReady) canvas.setFont(&font22);
}

static void useFont32() {
  if (fontsReady) canvas.setFont(&font32);
}

static int loadJpgToSlot(const char* path) {
  // 1) Fast hit check across 6 slots
  for (int i = 0; i < IMG_CACHE_SLOTS; i++) {
    if (imgSlots[i].len > 0 && strcmp(imgSlots[i].path, path) == 0) {
      imgSlots[i].lastUse = ++imgCacheTick;
      return i;
    }
  }
  // 2) Pick an empty slot or evict least-recently-used slot
  int slot = 0;
  for (int i = 0; i < IMG_CACHE_SLOTS; i++) {
    if (imgSlots[i].len == 0) {
      slot = i;
      break;
    }
    if (imgSlots[i].lastUse < imgSlots[slot].lastUse) {
      slot = i;
    }
  }
  File f = LittleFS.open(path, "r");
  if (!f) return -1;
  size_t sz = f.size();
  if (sz == 0 || sz > 256 * 1024) {
    f.close();
    return -1;
  }
  auto& s = imgSlots[slot];
  if (sz > s.cap) {
    if (s.buf) heap_caps_free(s.buf);
    s.buf = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s.buf) s.buf = (uint8_t*)malloc(sz);
    s.cap = s.buf ? sz : 0;
  }
  if (!s.buf) {
    s.len = 0;
    s.path[0] = '\0';
    f.close();
    return -1;
  }
  size_t rd = f.read(s.buf, sz);
  f.close();
  if (rd != sz) {
    s.len = 0;
    s.path[0] = '\0';
    return -1;
  }
  s.len = sz;
  s.lastUse = ++imgCacheTick;
  strncpy(s.path, path, sizeof(s.path) - 1);
  s.path[sizeof(s.path) - 1] = '\0';
  return slot;
}

static void drawCachedJpgCentered(const char* path, int cx, int cy, int w, int h) {
  int slot = loadJpgToSlot(path);
  if (slot >= 0) {
    canvas.drawJpg(imgSlots[slot].buf, imgSlots[slot].len, cx - w / 2, cy - h / 2);
  }
}

static void drawFileJpgCentered(const char* path, int cx, int cy, int w, int h) {
  drawCachedJpgCentered(path, cx, cy, w, h);
}

static int findFirstCaught() {
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (records[i].caught) return i;
  }
  return -1;
}

static int countCaughtSpecies();

static void saveRecords() {
  char k[16];
  prefs.putBytes(uKey("rec", k, sizeof(k)), records, sizeof(records));
}

static bool loadMigratedBlob(const char* key) {
  size_t len = prefs.getBytesLength(key);
  if (len == 0 || (len % sizeof(CaughtRecord) != 0)) return false;
  uint8_t* tmp = (uint8_t*)malloc(len);
  if (!tmp) return false;
  size_t rd = prefs.getBytes(key, tmp, len);
  int copied = (rd == len) ? game_logic::migrateRecordBuffer(tmp, len, records, ROSTER_COUNT) : -1;
  free(tmp);
  return copied >= 0;
}

// Load independent Dex + Partner + Missions + Streaks for selected user (0 or 1).
// Length-agnostic append-only migration: growing ROSTER_COUNT never wipes saved users!
static void loadUserProfile(int uid) {
  trainerIdx = uid % TRAINER_PHOTO_COUNT;
  dexPage = 0;
  dexHintText = nullptr;

  char k[16];
  const char* recKey = uKey("rec", k, sizeof(k));
  size_t lenU = prefs.getBytesLength(recKey);
  if (lenU > 0 && (lenU % sizeof(CaughtRecord) == 0) && loadMigratedBlob(recKey)) {
    partnerIdx   = prefs.getInt(uKey("part", k, sizeof(k)), -1);
    pityCount    = prefs.getUChar(uKey("pity", k, sizeof(k)), 0);
    missStreak   = prefs.getUChar(uKey("miss", k, sizeof(k)), 0);
    escapeStreak = prefs.getUChar(uKey("esc", k, sizeof(k)), 0);
    coopBest     = prefs.getUShort(uKey("coop", k, sizeof(k)), 0);
    trainBest    = prefs.getUShort(uKey("trn", k, sizeof(k)), 0);
    mSwings      = prefs.getUChar(uKey("msw", k, sizeof(k)), 0);
    mPets        = prefs.getUChar(uKey("mpt", k, sizeof(k)), 0);
    mCoop        = prefs.getUChar(uKey("mcp", k, sizeof(k)), 0);
    goldNext     = prefs.getUChar(uKey("gld", k, sizeof(k)), 0);
    scanFoundHeat = (float)prefs.getUChar(uKey("fh", k, sizeof(k)), 0) / 10.0f;
    scanSpamHeat = 0.0f;
    lastScanStartMs = 0;
    if (lenU != sizeof(records)) {
      Serial.printf("[NVS] Append-only migrated User %d (%u -> %u records, caught=%d/%d)\n",
                    trainerIdx + 1, (unsigned)(lenU / sizeof(CaughtRecord)),
                    (unsigned)ROSTER_COUNT, countCaughtSpecies(), ROSTER_COUNT);
      saveRecords();
    }
  } else {
    memset(records, 0, sizeof(records));
    partnerIdx = -1;
    pityCount = missStreak = escapeStreak = 0;
    coopBest = trainBest = 0;
    mSwings = mPets = mCoop = goldNext = 0;
    scanFoundHeat = 0.0f;
    scanSpamHeat = 0.0f;
    lastScanStartMs = 0;

    // One-time seamless migration of legacy single-user save -> User 1 (uid == 0)!
    if (trainerIdx == 0) {
      bool migratedLegacy = loadMigratedBlob("records5") || loadMigratedBlob("records4");
      if (migratedLegacy) {
        partnerIdx   = prefs.getInt("partner", -1);
        pityCount    = prefs.getUChar("pity", 0);
        missStreak   = prefs.getUChar("missStk", 0);
        escapeStreak = prefs.getUChar("escStk", 0);
        coopBest     = prefs.getUShort("coopBest", 0);
        trainBest    = prefs.getUShort("trainBest", 0);
        mSwings      = prefs.getUChar("mSwing", 0);
        mPets        = prefs.getUChar("mPet", 0);
        mCoop        = prefs.getUChar("mCoop", 0);
        goldNext     = prefs.getUChar("goldNext", 0);
        Serial.printf("[NVS] Migrated legacy save -> User 1 (u0_rec, caught=%d/%d)!\n",
                      countCaughtSpecies(), ROSTER_COUNT);
      }
    }

    saveRecords();
    savePartner();
    savePity();
    saveMissStreak();
    saveEscapeStreak();
    saveCoopBest();
    saveTrainBest();
    saveMissions();
    saveFoundHeat();
  }

  // Ensure every caught entry has level >= 1
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (records[i].caught && records[i].level == 0) records[i].level = 1;
  }

  if (partnerIdx < 0 || partnerIdx >= ROSTER_COUNT || !records[partnerIdx].caught) {
    partnerIdx = findFirstCaught();
    savePartner();
  }
}

// Device-global settings + active user profile loader
static void loadSaveData() {
  prefs.begin("watchmon", false);
  int savedTrainer = prefs.getInt("trainer", 0) % TRAINER_PHOTO_COUNT;
  volLevel      = (uint8_t)min(3, max(0, (int)prefs.getUChar("vol", 2)));
  vibEnabled    = prefs.getBool("vib", true);
  restEnabled   = prefs.getBool("restOn", true);
  dbgFastScan   = prefs.getBool("dbgFast", false);
  dbgAlwaysFind = prefs.getBool("dbgFind", false);
  dbgForceGold  = prefs.getBool("dbgGold", false);
  dbgHighLevel  = prefs.getBool("dbgHiLv", false);

  loadUserProfile(savedTrainer);
}

// Resets ONLY the currently selected user (trainerIdx) without touching the other user!
static void clearAllRecords() {
  memset(records, 0, sizeof(records));
  partnerIdx = -1;
  pityCount = 0;
  missStreak = 0;
  escapeStreak = 0;
  scanSpamHeat = 0.0f;
  scanFoundHeat = 0.0f;
  lastScanStartMs = 0;
  coopBest = 0;
  trainBest = 0;
  mSwings = mPets = mCoop = goldNext = 0;
  saveRecords();
  saveMissions();
  savePartner();
  savePity();
  saveMissStreak();
  saveEscapeStreak();
  saveFoundHeat();
  saveCoopBest();
  saveTrainBest();
  Serial.printf("[NVS] Cleared User %d (u%d_*) profile cleanly!\n", trainerIdx + 1, trainerIdx);
}

static int buildDexCaughtList(int* outIdx) {
  int caughtN = 0;
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (records[i].caught != 0) outIdx[caughtN++] = i;
  }
  return caughtN;
}

static const char* pickRandomUncaughtHint() {
  int pool[ROSTER_COUNT];
  int n = 0;
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (records[i].caught == 0) pool[n++] = i;
  }
  if (n == 0) return nullptr;
  return ROSTER[pool[esp_random() % n]].hint;
}

static int countCaughtSpecies() {
  int c = 0;
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (records[i].caught) c++;
  }
  return c;
}

// ============================================================================
// Apple HIG Minimalist UI Primitives & 5-Segment 72° Level Ring
// ============================================================================
static void clearCanvas() {
  canvas.fillScreen(COL_BG);
}

// 5-segment 72-degree arc ring (Lv1=Grey, Lv2=Green, Lv3=Blue, Lv4=Purple, Lv5=5-color Rainbow!)
static void drawLevelRing(int cx, int cy, int rInner, int rOuter, uint8_t level, float animFill = 1.0f) {
  uint8_t lv = min(MAX_LEVEL, max((uint8_t)1, level));
  for (int i = 0; i < 5; i++) {
    int aStart = (270 + i * 72 + 4) % 360;
    int aEnd   = (270 + (i + 1) * 72 - 4) % 360;
    bool lit = (i < lv);
    uint32_t col = COL_TRACK;
    if (lit) {
      col = (lv >= MAX_LEVEL) ? RAINBOW_5[i] : getLevelSolidColor(lv);
      // Optional animation sweep on the newly earned segment
      if (animFill < 1.0f && i == lv - 1) {
        int span = (int)(64.0f * animFill);
        if (span > 2) {
          int animEnd = (aStart + span) % 360;
          canvas.fillArc(cx, cy, rInner, rOuter, aStart, animEnd, col);
        }
        continue;
      }
    }
    canvas.fillArc(cx, cy, rInner, rOuter, aStart, aEnd, col);
  }
}

// Lv4+ Unlocked Minimal Vector Accessory drawn cleanly above character
static void drawAccessory(AccessoryKind kind, int cx, int topY) {
  switch (kind) {
    case AccessoryKind::CROWN: {
      canvas.fillTriangle(cx - 18, topY + 8, cx - 22, topY - 8, cx - 6, topY + 2, COL_GOLD);
      canvas.fillTriangle(cx - 8, topY + 8, cx, topY - 12, cx + 8, topY + 8, COL_YELLOW);
      canvas.fillTriangle(cx + 6, topY + 2, cx + 22, topY - 8, cx + 18, topY + 8, COL_GOLD);
      canvas.fillRect(cx - 18, topY + 4, 36, 6, COL_GOLD);
      break;
    }
    case AccessoryKind::STAR_HALO: {
      canvas.drawEllipse(cx, topY + 2, 24, 6, COL_YELLOW);
      canvas.drawEllipse(cx, topY + 1, 24, 6, COL_GOLD);
      canvas.fillCircle(cx, topY - 6, 4, COL_YELLOW);
      canvas.drawFastHLine(cx - 9, topY - 6, 19, COL_TEXT);
      canvas.drawFastVLine(cx, topY - 15, 19, COL_TEXT);
      break;
    }
    case AccessoryKind::RIBBON: {
      canvas.fillTriangle(cx, topY, cx - 18, topY - 10, cx - 18, topY + 10, COL_PINK);
      canvas.fillTriangle(cx, topY, cx + 18, topY - 10, cx + 18, topY + 10, COL_PINK);
      canvas.fillCircle(cx, topY, 6, 0xFF85A1);
      break;
    }
    case AccessoryKind::SUNGLASSES: {
      canvas.fillRoundRect(cx - 24, topY - 6, 20, 12, 4, 0x111113);
      canvas.fillRoundRect(cx + 4, topY - 6, 20, 12, 4, 0x111113);
      canvas.drawRoundRect(cx - 24, topY - 6, 20, 12, 4, COL_BLUE);
      canvas.drawRoundRect(cx + 4, topY - 6, 20, 12, 4, COL_BLUE);
      canvas.drawFastHLine(cx - 4, topY - 2, 8, COL_BLUE);
      break;
    }
  }
}

// Bezel-aligned tilted corner button labels matching physical 10:30 Yellow / 1:30 Blue buttons
static void drawTiltedCornerLabel(const char* label, int dstX, int dstY, float angleDeg, uint32_t color) {
  lblSpr.fillScreen(COL_BG);
  if (fontsReady) lblSpr.setFont(&font22);
  lblSpr.setTextDatum(MC_DATUM);
  lblSpr.setTextColor(color, COL_BG);
  lblSpr.drawString(label, lblSpr.width() / 2, lblSpr.height() / 2);
  lblSpr.pushRotateZoom(&canvas, (float)dstX, (float)dstY, angleDeg, 1.0f, 1.0f, (uint16_t)0x0000);
}

static void drawCornerNav(const char* leftLabel, const char* rightLabel) {
  if (leftLabel && leftLabel[0]) {
    canvas.fillArc(CX, CY, 214, 219, 211, 241, COL_YELLOW);
    drawTiltedCornerLabel(leftLabel, BTN_L_CX, BTN_L_CY, -44.0f, COL_YELLOW);
  }

  if (rightLabel && rightLabel[0]) {
    canvas.fillArc(CX, CY, 214, 219, 299, 329, COL_BLUE);
    drawTiltedCornerLabel(rightLabel, BTN_R_CX, BTN_R_CY, 44.0f, COL_BLUE);
  }
}

static void drawMinimalVolume() {
  int sx = VOL_CX - 18;
  int sy = VOL_CY;
  uint32_t iconCol = (volLevel == 0) ? COL_RED : COL_MUTED;

  canvas.fillRect(sx, sy - 4, 5, 8, iconCol);
  canvas.fillTriangle(sx + 4, sy - 4, sx + 12, sy - 9, sx + 12, sy + 9, iconCol);
  canvas.fillTriangle(sx + 4, sy - 4, sx + 4, sy + 4, sx + 12, sy + 9, iconCol);

  int bx = sx + 19;
  if (volLevel == 0) {
    canvas.drawLine(bx, sy - 5, bx + 10, sy + 5, COL_RED);
    canvas.drawLine(bx + 1, sy - 5, bx + 11, sy + 5, COL_RED);
    canvas.drawLine(bx + 10, sy - 5, bx, sy + 5, COL_RED);
    canvas.drawLine(bx + 11, sy - 5, bx + 1, sy + 5, COL_RED);
  } else {
    const int heights[3] = {6, 11, 16};
    for (int i = 0; i < 3; i++) {
      int h = heights[i];
      uint32_t c = (i < volLevel) ? COL_TEXT : COL_DIM;
      canvas.fillRoundRect(bx + i * 7, sy + 8 - h, 3, h, 1, c);
    }
  }
}

static void drawBottomCaption(const char* text, uint32_t color = COL_MUTED) {
  useFont22();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(color);
  canvas.drawString(text, CX, 408);
}

static void drawProgressBar(int cx, int y, int w, int h, float ratio, uint32_t fillCol) {
  int x0 = cx - w / 2;
  int r = h / 2;
  canvas.fillRoundRect(x0, y - r, w, h, r, COL_TRACK);
  int fw = (int)(w * max(0.0f, min(1.0f, ratio)));
  if (fw > 0) {
    canvas.fillRoundRect(x0, y - r, max(h, fw), h, r, fillCol);
  }
}

static void drawHeartIcon(int cx, int cy, int r, uint32_t color, bool filled) {
  if (filled) {
    canvas.fillCircle(cx - r / 2, cy - r / 3, r / 2 + 1, color);
    canvas.fillCircle(cx + r / 2, cy - r / 3, r / 2 + 1, color);
    canvas.fillTriangle(cx - r - 1, cy - 1, cx + r + 1, cy - 1, cx, cy + r + 1, color);
  } else {
    canvas.drawCircle(cx - r / 2, cy - r / 3, r / 2, color);
    canvas.drawCircle(cx + r / 2, cy - r / 3, r / 2, color);
    canvas.drawLine(cx - r, cy - 1, cx, cy + r, color);
    canvas.drawLine(cx + r, cy - 1, cx, cy + r, color);
  }
}

// ============================================================================
// Screen Renderers — Apple HIG Minimalist Watch Aesthetic
// ============================================================================
static void drawSettingsComplication(int cx, int cy, int r) {
  canvas.fillCircle(cx, cy, r, COL_SURFACE);
  canvas.drawCircle(cx, cy, r, COL_HAIRLINE);

  // Minimalist monochrome Apple Watch gear icon (8 crisp radial teeth + ring)
  uint32_t col = COL_MUTED;
  for (int i = 0; i < 8; i++) {
    float a = i * (M_PI / 4.0f);
    int tx = cx + (int)(cosf(a) * 11.5f);
    int ty = cy + (int)(sinf(a) * 11.5f);
    canvas.fillCircle(tx, ty, 3, col);
  }
  canvas.fillCircle(cx, cy, 10, col);
  canvas.fillCircle(cx, cy, 5, COL_SURFACE);

  // Quiet yellow indicator dot on rim when any Debug option is active
  if (hasAnyDebugActive()) {
    canvas.fillCircle(cx + 19, cy - 19, 4, COL_YELLOW);
  }
}

static void drawWatchSwitch(int rx, int cy, bool on) {
  const int sw = 46;
  const int sh = 26;
  const int sr = 13;
  uint32_t bg = on ? COL_GREEN : 0x3A3A3C;
  canvas.fillRoundRect(rx, cy - sr, sw, sh, sr, bg);
  int kx = on ? (rx + sw - sr) : (rx + sr);
  canvas.fillCircle(kx, cy, 10, COL_TEXT);
}

static void renderStart() {
  clearCanvas();

  // 1) Hero Photo FIRST (224x224 pure black feathering — zero neon rings!)
  int tBounce = (millis() - trainerFlashMs < 180) ? -5 : 0;
  char tpath[48];
  snprintf(tpath, sizeof(tpath), "/trainer/trainer_%d.jpg", trainerIdx + 1);
  drawCachedJpgCentered(tpath, CX, 232 + tBounce, TRAINER_SZ, TRAINER_SZ);

  // 2) Symmetrical bottom-left Settings complication (mirrors Partner badge!)
  drawSettingsComplication(SETTINGS_CX, SETTINGS_CY, SETTINGS_R);

  // 3) Subtle Partner mini-portrait with 5-segment Level Ring (Lv3+ gentle twinkle)
  if (partnerIdx >= 0 && partnerIdx < ROSTER_COUNT && records[partnerIdx].caught) {
    const auto& prec = records[partnerIdx];
    int pBounce = (millis() - partnerBounceMs < 280) ? -6 : 0;
    int px = PARTNER_CX;
    int py = PARTNER_CY + pBounce;
    canvas.fillCircle(px, py, PARTNER_R + 4, COL_BG);
    char mpath[48];
    snprintf(mpath, sizeof(mpath), "/mini/%s.jpg", ROSTER[partnerIdx].id);
    drawFileJpgCentered(mpath, px, py, MINI_SZ, MINI_SZ);
    drawLevelRing(px, py, PARTNER_R, PARTNER_R + 3, prec.level);

    if (prec.level >= 3) {
      float a = millis() / 360.0f;
      int sx = px + (int)(cosf(a) * (PARTNER_R + 7));
      int sy = py + (int)(sinf(a) * (PARTNER_R + 7));
      canvas.fillCircle(sx, sy, 2, (prec.level >= 5) ? COL_YELLOW : COL_BLUE);
    }
  }

  // 3) Quiet top navigation
  drawCornerNav("시작", "도감");
  drawMinimalVolume();

  // 4) Single calm bottom caption showing active user + their personal Dex count!
  int caught = countCaughtSpecies();
  char buf[40];
  if (goldNext) {
    snprintf(buf, sizeof(buf), "%d번 · 황금 보스 준비!", trainerIdx + 1);
    drawBottomCaption(buf, COL_GOLD);
  } else {
    snprintf(buf, sizeof(buf), "%d번 · 도감 %d / %d", trainerIdx + 1, caught, ROSTER_COUNT);
    drawBottomCaption(buf, COL_MUTED);
  }

  if (blueHoldStartMs != 0) {
    float prog = min(1.0f, (millis() - blueHoldStartMs) / 3000.0f);
    if (prog > 0.08f) {
      canvas.fillArc(CX, CY, 227, 232, 270, 270 + (int)(360.0f * prog), COL_RED);
    }
  }
  canvas.pushSprite(0, 0);
}

// Classic Big Green Sweeping Radar + Calm Percentage Fill & 2.4s Final Odds Hold
static void renderIntroSpin() {
  uint32_t now = millis();
  uint32_t elapsed = now - introSpinStartMs;
  uint32_t tP1      = dbgFastScan ? 160 : 2400;
  uint32_t tCharge  = dbgFastScan ? 420 : 5800;
  uint32_t tResolve = dbgFastScan ? 650 : 8200;
  uint32_t tLockEnd = dbgFastScan ? 850 : (curGolden ? 9800 : 9600);
  uint32_t tTotal   = dbgFastScan ? 980 : (curGolden ? 10200 : 10000);

  clearCanvas();

  if (!scanResolved) {
    drawCornerNav("", "취소");

    bool holdPhase = (elapsed >= tCharge);
    bool preBossTint = (dbgForceGold || goldNext != 0);
    int shownProb = holdPhase ? scanFindProb : max(1, min(game_logic::RADAR_MAX_PROB, (int)lroundf(scanDisplayProb)));
    float fillFrac = min(1.0f, max(0.01f, scanDisplayProb / (float)game_logic::RADAR_MAX_PROB));

    // Calm signal color for outer fill ring & percentage text
    uint32_t sigCol = COL_GREEN;
    if (shownProb >= 75) sigCol = preBossTint ? COL_GOLD : COL_YELLOW;
    else if (shownProb >= 55) sigCol = COL_GREEN;
    else if (shownProb >= 30) sigCol = COL_BLUE;
    else sigCol = 0x7A8C99;

    // 1) Classic Big Green Radar Scope (r = 134) with concentric rings & crosshairs!
    uint32_t scopeLine = preBossTint ? 0x2E2208 : 0x102818;
    canvas.drawCircle(CX, CY, 96, scopeLine);
    canvas.drawCircle(CX, CY, 134, scopeLine);
    canvas.drawFastHLine(CX - 134, CY, 268, scopeLine);
    canvas.drawFastVLine(CX, CY - 134, 268, scopeLine);

    // Big sweeping green radar beam (r = 60..134; slows to a dim calm drift during 2.4s final hold!)
    float sweepSpeed = holdPhase ? 0.045f : (0.19f + fillFrac * 0.16f);
    int headDeg = ((int)(270 + elapsed * sweepSpeed)) % 360;
    int baseTrail = holdPhase ? 26 : (38 + (int)(fillFrac * 24.0f));
    for (int layer = 0; layer < 3; layer++) {
      int trail = max(8, baseTrail - layer * (baseTrail / 3));
      int a0 = (headDeg - trail + 360) % 360;
      uint32_t col;
      if (preBossTint) {
        col = holdPhase ? ((layer == 2) ? 0x5C4008 : 0x221602)
                        : ((layer == 0) ? 0x241602 : (layer == 1) ? 0x5C3A04 : COL_GOLD);
      } else {
        col = holdPhase ? ((layer == 2) ? 0x164E28 : 0x061E10)
                        : ((layer == 0) ? 0x052010 : (layer == 1) ? 0x0D5026 : COL_GREEN);
      }
      canvas.fillArc(CX, CY, 60, 134, a0, headDeg, col);
    }
    float rad = headDeg * (M_PI / 180.0f);
    uint32_t rayCol = holdPhase ? (preBossTint ? 0x7A5A10 : 0x226838)
                                : (preBossTint ? COL_YELLOW : COL_TEXT);
    canvas.drawLine(CX + (int)(cosf(rad) * 60), CY + (int)(sinf(rad) * 60),
                    CX + (int)(cosf(rad) * 134), CY + (int)(sinf(rad) * 134), rayCol);

    // Classic glowing radar blips inside the green scope (calm during hold)
    if (!holdPhase) {
      if (elapsed >= 1000 || shownProb >= 25) {
        float bp = radarBlipAngle + (float)elapsed * 0.00018f;
        int bx = CX + (int)(cosf(bp) * 96.0f);
        int by = CY + (int)(sinf(bp) * 96.0f);
        int pr = 5 + (int)(fmodf((float)elapsed / 950.0f, 1.0f) * 18.0f);
        canvas.drawCircle(bx, by, pr, COL_GREEN);
        canvas.fillCircle(bx, by, 4 + (int)(fillFrac * 3.0f), preBossTint ? COL_GOLD : COL_GREEN);
      }
      if (elapsed >= 2800 || shownProb >= 55) {
        float bp2 = radarBlip2Angle - (float)elapsed * 0.00015f;
        int b2x = CX + (int)(cosf(bp2) * 116.0f);
        int b2y = CY + (int)(sinf(bp2) * 116.0f);
        canvas.fillCircle(b2x, b2y, 3 + (int)(fillFrac * 3.0f), sigCol);
      }
      // Subtle single outer shake ripple outside the ring
      uint32_t sinceShake = now - scanShakeFlashMs;
      if (scanShakeFlashMs != 0 && sinceShake < 250) {
        int ripR = 149 + (int)(sinceShake * 24 / 250);
        canvas.drawCircle(CX, CY, ripR, sigCol);
      }
    } else {
      // Calm slow breathing hairline outside the locked probability ring
      int breathe = 151 + (int)(sinf((float)(elapsed - tCharge) / 260.0f) * 2.5f);
      canvas.drawCircle(CX, CY, breathe, sigCol);
    }

    // 2) Smooth Outer Circular Percentage Fill Ring (r = 138..145) + bright leading cap!
    canvas.fillArc(CX, CY, 138, 145, 0, 360, COL_TRACK);
    int arcDeg = max(4, (int)(fillFrac * 359.0f));
    canvas.fillArc(CX, CY, 138, 145, 270, (270 + arcDeg) % 360, sigCol);
    float tipRad = (270.0f + (float)arcDeg) * (M_PI / 180.0f);
    int capX = CX + (int)(cosf(tipRad) * 141.5f);
    int capY = CY + (int)(sinf(tipRad) * 141.5f);
    canvas.fillCircle(capX, capY, 4, (shownProb >= 55) ? COL_TEXT : sigCol);

    // 3) Calm Pure-Black Center Hub (r = 60) -> keeps percentage 100% sharp over the green radar!
    canvas.fillCircle(CX, CY, 60, COL_BG);
    canvas.drawCircle(CX, CY, 60, holdPhase ? sigCol : COL_TRACK);
    if (holdPhase) canvas.drawCircle(CX, CY, 59, sigCol);

    useFont22();
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(holdPhase ? COL_TEXT : COL_MUTED);
    canvas.drawString(holdPhase ? "최종 확률" : "발견 확률", CX, 212);

    useFont32();
    canvas.setTextColor(sigCol);
    char pctBuf[16];
    snprintf(pctBuf, sizeof(pctBuf), "%d%%", shownProb);
    canvas.drawString(pctBuf, CX, 252);

    // 4) Single calm top cue (clear above r=145 ring)
    useFont22();
    if (!holdPhase) {
      if (scanSpamHeat >= 2.4f && shownProb < 55) {
        canvas.setTextColor(COL_MUTED);
        canvas.drawString("잠시 쉬면 잘 올라요", CX, 64);
      } else if (shownProb >= 75) {
        canvas.setTextColor(sigCol);
        canvas.drawString("최고 신호 도달!!", CX, 64);
      } else if (shownProb >= 35) {
        canvas.setTextColor(sigCol);
        canvas.drawString("좋아! 더 올라가요!", CX, 64);
      } else {
        canvas.setTextColor(COL_YELLOW);
        canvas.drawString("세게 흔들어 올려요!", CX, 64);
      }
    } else if (preBossTint) {
      canvas.setTextColor(COL_GOLD);
      canvas.drawString("황금 보스 파장!", CX, 64);
    }

    // 5) Calm bottom narrative + thin progress bar (clear below r=145 ring)
    if (!holdPhase) {
      canvas.setTextColor(elapsed < tP1 ? COL_MUTED : COL_TEXT);
      canvas.drawString(elapsed < tP1 ? "주변을 살피는 중..." : "신호가 모이고 있어요", CX, 402);
      drawProgressBar(CX, 428, 128, 5, (float)elapsed / (float)tCharge, sigCol);
    } else {
      canvas.setTextColor(COL_TEXT);
      canvas.drawString("과연 나올까...?", CX, 402);
      float holdProg = min(1.0f, (float)(elapsed - tCharge) / (float)max((uint32_t)1, tResolve - tCharge));
      drawProgressBar(CX, 428, 128, 5, holdProg, sigCol);
    }
  } else if (elapsed < tLockEnd) {
    // Stage 5: Boss WARNING Cut-In OR Rarity / Theme / Level Lock-On!
    bool higherWild = (records[curIdx].caught && curWildLevel > records[curIdx].level);
    ThemeKind th = ROSTER[curIdx].theme;

    if (curGolden) {
      // Dramatic Rotating Gold & Red Boss WARNING Stripe Bezel Cut-In!
      float bt = min(1.0f, (float)(elapsed - tResolve) / 600.0f);
      int rot = (int)((elapsed - tResolve) / 10);
      bool flashRed = (((elapsed - tResolve) / 140) % 2 == 0);
      for (int s = 0; s < 12; s++) {
        int a0 = (s * 30 + rot) % 360;
        int a1 = (a0 + 16) % 360;
        canvas.fillArc(CX, CY, 206, 224, a0, a1, (s % 2 == 0) ? COL_GOLD : (flashRed ? COL_RED : 0x3A2404));
      }
      int ringR = 138 - (int)(44.0f * (1.0f - powf(1.0f - bt, 3.0f)));
      canvas.drawCircle(CX, CY, ringR, COL_GOLD);
      canvas.drawCircle(CX, CY, ringR + 8, flashRed ? COL_RED : COL_YELLOW);

      drawAccessory(AccessoryKind::CROWN, CX, 198);
      useFont32();
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(flashRed ? COL_YELLOW : COL_GOLD);
      canvas.drawString("BOSS 등장!!", CX, 250);

      useFont22();
      canvas.setTextColor(COL_TEXT);
      canvas.drawString(ROSTER[curIdx].tag, CX, 316);
      drawBottomCaption("강력한 보스 파장!!", COL_RED);
    } else {
      uint32_t signalCol = COL_GREEN;
      char lockBuf[36];
      if (higherWild) {
        signalCol = (curWildLevel >= MAX_LEVEL) ? COL_YELLOW : getLevelSolidColor(curWildLevel);
        snprintf(lockBuf, sizeof(lockBuf), "Lv.%u 신호!!", (unsigned)curWildLevel);
      } else if (ROSTER[curIdx].rarity >= 3) {
        signalCol = COL_PURPLE;
        snprintf(lockBuf, sizeof(lockBuf), "전설 신호!!");
      } else if (ROSTER[curIdx].rarity == 2) {
        signalCol = COL_BLUE;
        snprintf(lockBuf, sizeof(lockBuf), "레어 신호!");
      } else if (th == ThemeKind::DINOSAUR) {
        signalCol = 0x4ADE80;
        snprintf(lockBuf, sizeof(lockBuf), "공룡 발자국!!");
      } else {
        snprintf(lockBuf, sizeof(lockBuf), "발견!");
      }

      float t = min(1.0f, (float)(elapsed - tResolve) / 520.0f);
      float ease = 1.0f - powf(1.0f - t, 3.0f);
      int r = 148 - (int)(56.0f * ease);
      int pulse = (int)(sinf((elapsed - tResolve) / 110.0f) * 3.0f);

      for (int k = 0; k < 4; k++) {
        int a0 = k * 90 + 22;
        int a1 = k * 90 + 68;
        canvas.fillArc(CX, CY, r - 4, r, a0, a1, signalCol);
      }
      if (higherWild || ROSTER[curIdx].rarity >= 2) {
        canvas.drawCircle(CX, CY, r + 14 + pulse, signalCol);
      }
      int coreR = 14 + (int)(ease * 20.0f) + pulse;
      canvas.fillCircle(CX, CY, coreR, signalCol);
      canvas.fillCircle(CX, CY, max(5, coreR - 6), COL_BG);
      canvas.fillCircle(CX, CY, 6, COL_TEXT);

      useFont32();
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(signalCol);
      canvas.drawString(lockBuf, CX, 114);

      useFont22();
      canvas.setTextColor(COL_TEXT);
      canvas.drawString(ROSTER[curIdx].tag, CX, 372);
      drawBottomCaption(higherWild ? "더 강한 친구가 나타나요!" : "곧 나타나요!", higherWild ? signalCol : COL_MUTED);
    }
  } else {
    // Crisp Aperture Flash Reveal into Encounter!
    uint32_t signalCol = curGolden ? COL_GOLD
                                   : (ROSTER[curIdx].rarity >= 3) ? COL_PURPLE
                                                                  : (ROSTER[curIdx].rarity == 2) ? COL_BLUE : COL_GREEN;
    float t = min(1.0f, (float)(elapsed - tLockEnd) / (float)max((uint32_t)1, tTotal - tLockEnd));
    int ringR = 30 + (int)(t * 170.0f);

    char path[48];
    snprintf(path, sizeof(path), "/img/%s.jpg", ROSTER[curIdx].id);
    drawCachedJpgCentered(path, CX, 224, IMG_SZ, IMG_SZ);

    canvas.drawCircle(CX, CY, ringR, signalCol);
    canvas.drawCircle(CX, CY, max(1, ringR - 2), COL_TEXT);
  }

  canvas.pushSprite(0, 0);
}

// Friendly zero-shame radar miss screen ("조용하네...")
static void renderScanMiss() {
  clearCanvas();

  // Calm fading concentric rings
  canvas.drawCircle(CX, CY, 52, COL_SURFACE);
  canvas.drawCircle(CX, CY, 104, COL_TRACK);
  canvas.drawCircle(CX, CY, 156, COL_SURFACE);

  drawCornerNav("다시", "홈");

  const char* titles[3] = {
    "조용하네...",
    "바람 소리만 들려요",
    "발자국만 남았어요",
  };
  useFont32();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(COL_TEXT);
  canvas.drawString(titles[scanMissMsgIdx % 3], CX, 214);

  useFont22();
  char pInfo[48];
  snprintf(pInfo, sizeof(pInfo), "방금 발견 확률 %d%%", scanFindProb);
  canvas.setTextColor(scanFindProb >= 60 ? COL_GREEN : COL_YELLOW);
  canvas.drawString(pInfo, CX, 262);

  canvas.setTextColor(COL_MUTED);
  if (scanFindProb < 40) {
    canvas.drawString("세게 흔들면 확률이 올라가요!", CX, 298);
  } else if (scanSpamHeat >= 2.2f) {
    canvas.drawString("조금 쉬었다 찾으면 잘 나와요!", CX, 298);
  } else {
    canvas.drawString("아깝다! 조금만 더 힘내봐요!", CX, 298);
  }

  drawBottomCaption("화면 톡 = 다시 탐색", COL_YELLOW);
  canvas.pushSprite(0, 0);
}

// Apple Watch Style Settings Screen (Page 0: General, Page 1: Debug/Test + User Reset)
static void renderSettings() {
  clearCanvas();
  drawCornerNav(settingsPage == 0 ? "디버그" : "일반", "홈");

  useFont22();
  canvas.setTextDatum(MC_DATUM);
  char hdrBuf[36];
  if (settingsPage == 0) {
    snprintf(hdrBuf, sizeof(hdrBuf), "설정 · %d번 유저", trainerIdx + 1);
    canvas.setTextColor(COL_TEXT);
  } else {
    snprintf(hdrBuf, sizeof(hdrBuf), "디버그 · %d번 유저", trainerIdx + 1);
    canvas.setTextColor(COL_YELLOW);
  }
  canvas.drawString(hdrBuf, CX, 114);

  const int rowX = 68;
  const int rowW = 332;
  const int rowH = 42;
  const int rowY[4] = {164, 214, 264, 314};
  const int swX = 338;

  for (int i = 0; i < 4; i++) {
    canvas.fillRoundRect(rowX, rowY[i] - rowH / 2, rowW, rowH, 16, COL_SURFACE);
  }

  if (settingsPage == 0) {
    // Row 0: Volume level
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("소리 크기", rowX + 18, rowY[0]);
    const char* volNames[4] = {"무음", "작게", "보통", "크게"};
    const uint32_t volCols[4] = {COL_RED, COL_MUTED, COL_TEXT, COL_GREEN};
    canvas.setTextDatum(MR_DATUM);
    canvas.setTextColor(volCols[volLevel]);
    canvas.drawString(volNames[volLevel], rowX + rowW - 18, rowY[0]);

    // Row 1: Vibration toggle
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("진동", rowX + 18, rowY[1]);
    drawWatchSwitch(swX, rowY[1], vibEnabled);

    // Row 2: 15-min rest reminder toggle
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("15분 휴식 알림", rowX + 18, rowY[2]);
    drawWatchSwitch(swX, rowY[2], restEnabled);

    // Row 3: Open Debug page
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("디버그 옵션", rowX + 18, rowY[3]);
    canvas.setTextDatum(MR_DATUM);
    canvas.setTextColor(COL_YELLOW);
    canvas.drawString("열기 >", rowX + rowW - 18, rowY[3]);

    drawBottomCaption(hasAnyDebugActive() ? "디버그 옵션 켜짐" : "항목을 톡 눌러 변경",
                      hasAnyDebugActive() ? COL_YELLOW : COL_MUTED);
  } else {
    // Row 0: Fast Scan & Result (0.7s)
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("빠른 탐색 (0.7초)", rowX + 18, rowY[0]);
    drawWatchSwitch(swX, rowY[0], dbgFastScan);

    // Row 1: Always Find & Catch (100%)
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("항상 발견·성공", rowX + 18, rowY[1]);
    drawWatchSwitch(swX, rowY[1], dbgAlwaysFind);

    // Row 2: Force Golden Boss
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("황금 보스 강제", rowX + 18, rowY[2]);
    drawWatchSwitch(swX, rowY[2], dbgForceGold);

    // Row 3: High Level Wild Spawn (+2Lv)
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("고레벨 출현 (+2Lv)", rowX + 18, rowY[3]);
    drawWatchSwitch(swX, rowY[3], dbgHighLevel);

    // Bottom red button: Reset ONLY the currently selected user's Dex & state!
    canvas.fillRoundRect(114, 354, 240, 42, 21, 0x381010);
    canvas.drawRoundRect(114, 354, 240, 42, 21, COL_RED);
    char rbuf[32];
    snprintf(rbuf, sizeof(rbuf), "%d번 유저 초기화", trainerIdx + 1);
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(COL_RED);
    canvas.drawString(rbuf, CX, 375);
  }

  canvas.pushSprite(0, 0);
}

static void renderEncounter() {
  const auto& sp = ROSTER[curIdx];
  uint32_t now = millis();
  bool inHandoff = (bossHandoffUntilMs != 0 && (int32_t)(bossHandoffUntilMs - now) > 0);
  uint32_t sinceFlash = now - actionFlashMs;
  bool flashing = (sinceFlash < 280);
  float ratio = max(0.0f, min(1.0f, curEnergy / max(1.0f, targetEnergy)));
  int pct = (int)(ratio * 100.0f);

  clearCanvas();

  // 1) Hero character FIRST
  bool isDraining = (!inHandoff && curEnergy > 0.0f && (now - lastActionMs > 1000));
  int bounceY = flashing ? -10 : (int)(sinf(now / 240.0f) * 3.0f);
  int resistX = isDraining ? (int)(sinf(now / 60.0f) * 4.0f) : 0;
  char path[48];
  snprintf(path, sizeof(path), "/img/%s.jpg", sp.id);
  drawCachedJpgCentered(path, CX + resistX, 224 + bounceY, IMG_SZ, IMG_SZ);

  // Smooth continuous 360-degree Vibe Energy Halo Ring (12 segments for crisp Tricolore/Gold/MC look)
  const int segs = 12;
  int litSegs = (int)(ratio * segs + 0.01f);
  for (int i = 0; i < segs; i++) {
    int aStart = (270 + i * 30 + 3) % 360;
    int aEnd   = (270 + (i + 1) * 30 - 3) % 360;
    uint32_t segCol = COL_TRACK;
    if (i < litSegs) {
      if (curGolden) {
        segCol = (i % 2 == 0) ? COL_GOLD : COL_YELLOW;
      } else {
        int tri = i % 3;
        segCol = (tri == 0) ? COL_GREEN : (tri == 1) ? COL_BLUE : COL_YELLOW;
      }
    }
    canvas.fillArc(CX + resistX, 224 + bounceY, 94, 100, aStart, aEnd, segCol);
  }

  // Soundwave ripple + floating power feedback on every hit!
  if (flashing) {
    int expand = (int)(sinceFlash / 6);
    canvas.drawCircle(CX, 224, 96 + expand, lastHitColor);
    canvas.drawCircle(CX, 224, 106 + expand / 2, curGolden ? COL_YELLOW : COL_TEXT);
  }
  if (curGolden) {
    // Orbiting golden flame/star sparks around Boss!
    canvas.drawCircle(CX, 224 + bounceY, 105, COL_GOLD);
    for (int k = 0; k < 4; k++) {
      float a = now / 320.0f + k * (M_PI * 0.5f);
      int ox = CX + (int)(cosf(a) * 112);
      int oy = 224 + (int)(sinf(a) * 112);
      canvas.fillCircle(ox, oy, (k % 2 == 0) ? 5 : 3, (k % 2 == 0) ? COL_YELLOW : COL_GOLD);
    }
    drawAccessory(AccessoryKind::CROWN, CX, 138 + bounceY);
  } else if (curWildLevel >= 4) {
    drawAccessory(sp.accessory, CX, 138 + bounceY);
  }

  // 2) Clean top corner labels
  const char* leftLbl = "흔들어!";
  if (sp.action == CaptureAction::DRUM_TAP) leftLbl = "톡톡!";
  else if (sp.action == CaptureAction::TWIRL) leftLbl = "빙글!";
  drawCornerNav(leftLbl, "다음에");

  bool higherWild = (records[curIdx].caught && curWildLevel > records[curIdx].level);
  useFont22();
  canvas.setTextDatum(MC_DATUM);

  // Floating Power Hit Label OR Top Encounter Header
  if (encCancelHoldMs != 0) {
    float holdProg = min(1.0f, (float)(now - encCancelHoldMs) / 700.0f);
    canvas.fillArc(CX, CY, 227, 232, 270, 270 + (int)(360.0f * holdProg), COL_BLUE);
    canvas.setTextColor(COL_BLUE);
    canvas.drawString("길게 누르면 나가기", CX, 104);
  } else if (flashing && lastHitLabel) {
    canvas.setTextColor(lastHitColor);
    canvas.drawString(lastHitLabel, CX, 104);
  } else if (isDraining) {
    canvas.setTextColor(COL_RED);
    canvas.drawString("도망가려 해요! 흔들어!", CX, 104);
  } else if (escapeStreak >= 1) {
    canvas.setTextColor(COL_YELLOW);
    canvas.drawString(curGolden ? "보스 · 분발 +20%!" : "분발 파워 +20%!", CX, 104);
  } else {
    char topBuf[40];
    if (curGolden) {
      snprintf(topBuf, sizeof(topBuf), "황금 보스 Lv.%u", (unsigned)curWildLevel);
      canvas.setTextColor(COL_GOLD);
      canvas.drawString(topBuf, CX, 104);
    } else if (higherWild) {
      snprintf(topBuf, sizeof(topBuf), "Lv.%u 더 강해졌다!", (unsigned)curWildLevel);
      canvas.setTextColor((curWildLevel >= MAX_LEVEL) ? COL_YELLOW : getLevelSolidColor(curWildLevel));
      canvas.drawString(topBuf, CX, 104);
    } else if (curFriendlyDiscount) {
      snprintf(topBuf, sizeof(topBuf), "친한 친구 · Lv.%u", (unsigned)curWildLevel);
      canvas.setTextColor(COL_GREEN);
      canvas.drawString(topBuf, CX, 104);
    } else if (!records[curIdx].caught) {
      snprintf(topBuf, sizeof(topBuf), "새 친구 · Lv.%u", (unsigned)curWildLevel);
      canvas.setTextColor(COL_MUTED);
      canvas.drawString(topBuf, CX, 104);
    }
  }

  if (inHandoff) {
    canvas.fillRoundRect(64, 198, SCR_W - 128, 68, 22, COL_SURFACE);
    canvas.drawRoundRect(64, 198, SCR_W - 128, 68, 22, COL_GOLD);
    useFont32();
    canvas.setTextColor(COL_YELLOW);
    canvas.drawString("친구 차례! 교대!", CX, 232);
    useFont22();
  }

  char nameBuf[64];
  snprintf(nameBuf, sizeof(nameBuf), "%s Lv.%u", sp.shortName, (unsigned)curWildLevel);
  canvas.setTextColor(curGolden ? COL_GOLD : COL_TEXT);
  canvas.drawString(nameBuf, CX, 338);

  char buf[48];
  if (curGolden && bossPhase2Triggered) {
    snprintf(buf, sizeof(buf), "친구랑 끝까지! · %d%%", pct);
  } else if (sp.action == CaptureAction::DRUM_TAP) {
    snprintf(buf, sizeof(buf), "빠르게 톡톡! · %d%%", pct);
  } else if (sp.action == CaptureAction::TWIRL) {
    snprintf(buf, sizeof(buf), "신나게 빙글! · %d%%", pct);
  } else if (curGolden) {
    snprintf(buf, sizeof(buf), "힘껏 흔들어! · %d%%", pct);
  } else {
    snprintf(buf, sizeof(buf), "세게 흔들어! · %d%%", pct);
  }
  canvas.setTextColor(flashing ? lastHitColor : COL_MUTED);
  canvas.drawString(buf, CX, 372);

  drawProgressBar(CX, 404, 172, 9, ratio,
                  isDraining ? COL_RED : (curGolden ? COL_GOLD : COL_GREEN));

  canvas.pushSprite(0, 0);
}

// 6.2-Second 4-Act Suspense Outcome Show (Catch Firework / Miracle Reversal / Ring-Break Escape!)
static void renderWobble() {
  uint32_t now = millis();
  uint32_t dur = dbgFastScan ? 1400 : 6200;
  uint32_t elapsed = now - wobbleStartMs;
  float t = min(1.0f, (float)elapsed / (float)dur);
  const auto& sp = ROSTER[curIdx];
  clearCanvas();

  // Act thresholds: Act1 0..0.29, Act2 0.29..0.58, Act3 0.58..0.84, Act4 0.84..1.00
  if (t < 0.84f) {
    // Acts 1~3: Character inside pulsing Vibe Sync Ring + Equalizer + Spiraling Particles!
    int shakeAmp = (t < 0.29f) ? 4 : (t < 0.58f) ? 8 : 14;
    float shakeFreq = (t < 0.29f) ? 140.0f : (t < 0.58f) ? 95.0f : 55.0f;
    int ox = (int)(sinf(now / shakeFreq) * shakeAmp);
    int oy = (t >= 0.58f) ? (int)(cosf(now / 65.0f) * 6.0f) : 0;

    // 1) Draw miniature character (thumb 100x100) inside the ring FIRST!
    char tpath[48];
    snprintf(tpath, sizeof(tpath), "/thumb/%s.jpg", sp.id);
    drawFileJpgCentered(tpath, CX + ox, 240 + oy, THUMB_SZ, THUMB_SZ);

    // 2) Radial equalizer bars around character (r = 60..104)
    const int bars = 24;
    int innerR = 58 - (int)(t * 4.0f);
    bool strobeRed = (t >= 0.58f && ((now / 130) % 2 == 0));
    for (int i = 0; i < bars; i++) {
      float a = (float)i * (2.0f * M_PI / bars) + t * 2.2f;
      float osc = 0.4f + 0.6f * fabsf(sinf(now / 75.0f + i * 0.7f));
      float len = (10.0f + 32.0f * t) * osc;
      int x0 = CX + (int)(cosf(a) * innerR);
      int y0 = 240 + (int)(sinf(a) * innerR);
      int x1 = CX + (int)(cosf(a) * (innerR + len));
      int y1 = 240 + (int)(sinf(a) * (innerR + len));
      uint32_t col;
      if (strobeRed) {
        col = (i % 2 == 0) ? COL_RED : COL_YELLOW;
      } else if (curGolden) {
        col = (i % 2 == 0) ? COL_GOLD : COL_YELLOW;
      } else {
        int tri = i % 3;
        col = (tri == 0) ? COL_GREEN : (tri == 1) ? COL_BLUE : COL_YELLOW;
      }
      canvas.drawLine(x0, y0, x1, y1, col);
      canvas.drawLine(x0 + 1, y0, x1 + 1, y1, col);
    }

    // 3) Act 2+: Spiraling star particles sucked into the ring!
    if (t >= 0.29f) {
      float pt = (t - 0.29f) / 0.55f;
      for (int p = 0; p < 10; p++) {
        float pa = p * (2.0f * M_PI / 10.0f) + pt * 5.0f;
        int pr = 158 - (int)(fmodf(pt * 2.0f + p * 0.1f, 1.0f) * 96.0f);
        int px = CX + (int)(cosf(pa) * pr);
        int py = 240 + (int)(sinf(pa) * pr);
        canvas.fillCircle(px, py, (p % 2 == 0) ? 4 : 3, (p % 2 == 0) ? COL_YELLOW : COL_BLUE);
      }
    }

    // Main energy ring outline
    uint32_t ringCol = strobeRed ? COL_RED : (curGolden ? COL_GOLD : (t >= 0.58f ? COL_GREEN : COL_BLUE));
    canvas.drawCircle(CX, 240, innerR, ringCol);
    canvas.drawCircle(CX, 240, innerR + 1, ringCol);

    // Readable 3-Act Drama Captions! (Repeat species can tap to skip after 1.2s)
    bool canSkipRepeat = (records[curIdx].caught != 0 && elapsed >= 1200);
    useFont32();
    canvas.setTextDatum(MC_DATUM);
    if (t < 0.29f) {
      canvas.setTextColor(curGolden ? COL_GOLD : COL_GREEN);
      canvas.drawString("주파수 맞추는 중...", CX, 108);
      drawBottomCaption(canSkipRepeat ? "톡 = 결과 바로 보기" : "조금만 기다려요!", COL_MUTED);
    } else if (t < 0.58f) {
      canvas.setTextColor(curGolden ? COL_YELLOW : COL_BLUE);
      canvas.drawString("파워가 모이고 있어!", CX, 108);
      drawBottomCaption(canSkipRepeat ? "톡 = 결과 바로 보기" : "두근두근! 힘이 모여요!",
                        canSkipRepeat ? COL_MUTED : COL_TEXT);
    } else {
      canvas.setTextColor(strobeRed ? COL_RED : COL_YELLOW);
      canvas.drawString("잡힐까?! 놓칠까?!", CX, 108);
      drawBottomCaption(canSkipRepeat ? "톡 = 결과 바로 보기" : "제발 잡혀라!!",
                        canSkipRepeat ? COL_MUTED : (strobeRed ? COL_RED : COL_YELLOW));
    }
    drawProgressBar(CX, 380, 168, 7, t / 0.84f, ringCol);
  } else {
    // Act 4 (0.84 .. 1.00): Dramatic Outcome Reveal!!
    float at = (t - 0.84f) / 0.16f;
    char tpath[48];
    snprintf(tpath, sizeof(tpath), "/thumb/%s.jpg", sp.id);

    if (wobbleWillCatch && wobbleMiracle && at < 0.46f) {
      // Miracle fake-out! Ring momentarily cracks red!
      drawFileJpgCentered(tpath, CX, 232 - (int)(at * 28.0f), THUMB_SZ, THUMB_SZ);
      canvas.fillArc(CX - 8, 240, 56, 61, 190, 350, COL_RED);
      canvas.fillArc(CX + 8, 240, 56, 61, 10, 170, COL_RED);
      useFont32();
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(COL_RED);
      canvas.drawString("어어?! 놓칠 뻔...", CX, 108);
      drawBottomCaption("위험해!!", COL_RED);
    } else if (wobbleWillCatch) {
      // SUCCESS!! 16-Ray Rainbow/Gold Firework Burst!
      float bt = wobbleMiracle ? ((at - 0.46f) / 0.54f) : at;
      drawFileJpgCentered(tpath, CX, 236 - (int)(sinf(bt * M_PI) * 18.0f), THUMB_SZ, THUMB_SZ);
      for (int k = 0; k < 16; k++) {
        float a = k * (2.0f * M_PI / 16.0f);
        int fr = 52 + (int)(bt * 126.0f);
        int fx = CX + (int)(cosf(a) * fr);
        int fy = 240 + (int)(sinf(a) * fr);
        canvas.fillCircle(fx, fy, (k % 2 == 0) ? 6 : 4, RAINBOW_5[k % 5]);
      }
      canvas.drawCircle(CX, 240, 58 + (int)(bt * 90.0f), COL_YELLOW);
      useFont32();
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(COL_YELLOW);
      canvas.drawString(wobbleMiracle ? "기적의 대역전!!" : "성공!! 친구 됐다!!", CX, 108);
      drawBottomCaption("야호! 대성공!!", COL_GREEN);
    } else {
      // ESCAPED!! Ring shatters into 2 flying halves + character shoots upward + puff clouds!
      int flyY = 236 - (int)(at * 150.0f);
      if (flyY > 70) {
        drawFileJpgCentered(tpath, CX + (int)(sinf(at * 14.0f) * 10.0f), flyY, THUMB_SZ, THUMB_SZ);
      }
      int split = 12 + (int)(at * 58.0f);
      canvas.fillArc(CX - split, 240 + split / 3, 56, 61, 140, 290, COL_RED);
      canvas.fillArc(CX + split, 240 + split / 3, 56, 61, 310, 100, COL_RED);
      // Cute white smoke puff clouds
      canvas.fillCircle(CX - 22, 248, max(2, 16 - (int)(at * 12)), COL_MUTED);
      canvas.fillCircle(CX + 20, 244, max(2, 14 - (int)(at * 10)), COL_MUTED);
      canvas.fillCircle(CX, 232, max(2, 18 - (int)(at * 14)), COL_TEXT);

      useFont32();
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(COL_RED);
      canvas.drawString("앗! 링이 깨졌어!", CX, 108);
      drawBottomCaption("슈웅~ 도망가 버렸다!", COL_MUTED);
    }
  }
  canvas.pushSprite(0, 0);
}

// Friendly zero-shame escape screen after ring breaks!
static void renderEscaped() {
  const auto& sp = ROSTER[curIdx];
  clearCanvas();

  // Cute fading smoke clouds & broken arcs
  canvas.drawCircle(CX - 28, 178, 16, COL_TRACK);
  canvas.drawCircle(CX + 24, 170, 20, COL_TRACK);
  canvas.drawCircle(CX, 162, 24, COL_SURFACE);

  drawCornerNav("다시", "홈");

  useFont32();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(COL_YELLOW);
  canvas.drawString("앗! 도망갔어!", CX, 212);

  useFont22();
  canvas.setTextColor(COL_TEXT);
  char buf[56];
  snprintf(buf, sizeof(buf), "%s(이)가 슝~ 사라졌어요", sp.shortName);
  canvas.drawString(buf, CX, 264);

  if (escapeStreak >= 1) {
    canvas.setTextColor(COL_GREEN);
    canvas.drawString("다음엔 꼭 잡아요! 파워 +20%", CX, 310);
  } else {
    canvas.setTextColor(COL_MUTED);
    canvas.drawString("더 세게 흔들면 잘 잡혀요!", CX, 310);
  }

  drawBottomCaption("화면 톡 = 다시 탐색", COL_YELLOW);
  canvas.pushSprite(0, 0);
}

static void renderCaught() {
  const auto& sp = ROSTER[curIdx];
  clearCanvas();

  int jump = (int)(fabsf(sinf(millis() / 170.0f)) * -9.0f);
  char path[48];
  snprintf(path, sizeof(path), "/img/%s.jpg", sp.id);
  drawCachedJpgCentered(path, CX, 228 + jump, IMG_SZ, IMG_SZ);

  if (curGolden) {
    drawAccessory(AccessoryKind::CROWN, CX, 136 + jump);
  }

  drawCornerNav("상세", "홈");

  useFont32();
  canvas.setTextDatum(MC_DATUM);
  if (lastCaughtWasNew) {
    canvas.setTextColor(curGolden ? COL_GOLD : COL_YELLOW);
    canvas.drawString(curGolden ? "황금 친구!!" : "친구 됐다!", CX, 114);
  } else {
    canvas.setTextColor(curGolden ? COL_GOLD : COL_BLUE);
    canvas.drawString(curGolden ? "황금 재회!" : "다시 만났어!", CX, 114);
  }

  useFont22();
  canvas.setTextColor(curGolden ? COL_GOLD : COL_TEXT);
  canvas.drawString(sp.name, CX, 344);

  char sbuf[48];
  if (lastCaughtWasNew) {
    snprintf(sbuf, sizeof(sbuf), "새로운 친구 · Lv.%u", (unsigned)records[curIdx].level);
    drawBottomCaption(sbuf, COL_GREEN);
  } else if (lastCaughtStatUp) {
    snprintf(sbuf, sizeof(sbuf), "능력치 UP! · 최고 Lv.%u", (unsigned)records[curIdx].level);
    drawBottomCaption(sbuf, COL_YELLOW);
  } else {
    snprintf(sbuf, sizeof(sbuf), "최고 레벨 유지 · Lv.%u", (unsigned)records[curIdx].level);
    drawBottomCaption(sbuf, COL_MUTED);
  }
  canvas.pushSprite(0, 0);
}

static void renderDetail() {
  const auto& sp = ROSTER[curIdx];
  const auto& rec = records[curIdx];
  uint32_t now = millis();
  bool dancing = (danceUntilMs != 0 && (int32_t)(danceUntilMs - now) > 0);
  clearCanvas();

  if (detailTab == 0) {
    // 1) Hero image FIRST (with Lv5 signature dance motion!)
    int bounce = (now - detailBounceMs < 320) ? -7 : 0;
    int danceX = 0;
    if (dancing) {
      danceX = (int)(sinf(now / 70.0f) * 14.0f);
      bounce = (int)(fabsf(sinf(now / 95.0f)) * -14.0f);
    }
    char path[48];
    snprintf(path, sizeof(path), "/img/%s.jpg", sp.id);
    drawCachedJpgCentered(path, CX + danceX, 214 + bounce, IMG_SZ, IMG_SZ);

    // 5-segment Level Ring subtly framing character
    drawLevelRing(CX + danceX, 214 + bounce, 92, 96, rec.level);

    // Lv4+ Unlocked Vector Accessory!
    if (rec.level >= 4) {
      drawAccessory(sp.accessory, CX + danceX, 132 + bounce);
    }

    // Lv5 Dance rainbow sparkles
    if (dancing) {
      for (int k = 0; k < 5; k++) {
        float a = now / 160.0f + k * (2.0f * M_PI / 5.0f);
        int sx = CX + (int)(cosf(a) * 110);
        int sy = 214 + (int)(sinf(a) * 90);
        canvas.fillCircle(sx, sy, 5, RAINBOW_5[k]);
      }
    }

    // Floating petting hearts
    for (int i = 0; i < 6; i++) {
      if (!heartsFx[i].active) continue;
      uint32_t age = now - heartsFx[i].birthMs;
      if (age > 900) {
        heartsFx[i].active = false;
        continue;
      }
      int hy = (int)(heartsFx[i].y - age * 0.09f);
      int hx = (int)(heartsFx[i].x + sinf(age * 0.015f + i) * 10.0f);
      drawHeartIcon(hx, hy, 8, COL_PINK, true);
    }

    // 2) Clean Typography
    drawCornerNav("능력치", "뒤로");

    useFont22();
    canvas.setTextDatum(MC_DATUM);
    char titleBuf[64];
    snprintf(titleBuf, sizeof(titleBuf), "%s Lv.%u", sp.shortName, (unsigned)max((uint8_t)1, rec.level));
    canvas.setTextColor(sp.isBoss ? COL_GOLD : COL_TEXT);
    canvas.drawString(titleBuf, CX, 108);

    // Lv2+ unlocks quote2!
    canvas.setTextColor(COL_MUTED);
    canvas.drawString((rec.level >= 2) ? sp.quote2 : sp.quote, CX, 332);

    // 3 Hearts row
    for (int h = 0; h < 3; h++) {
      int hx = CX + (h - 1) * 30;
      drawHeartIcon(hx, 368, 8, (h < rec.hearts) ? COL_PINK : COL_DIM, h < rec.hearts);
    }

    // Clean bottom hint: wild higher-level discovery (zero shard clutter!)
    if (rec.level >= MAX_LEVEL) {
      drawBottomCaption("최고 레벨 · 춤추기!", COL_GREEN);
    } else {
      char lbuf[48];
      snprintf(lbuf, sizeof(lbuf), "탐색에서 Lv.%u 만나기!", (unsigned)(rec.level + 1));
      drawBottomCaption(lbuf, COL_MUTED);
    }
  } else {
    // Tab 1: Stats + Partner toggle + Lv4+ Direction Training!
    drawCornerNav("같이놀기", "뒤로");

    useFont22();
    canvas.setTextDatum(MC_DATUM);
    char titleBuf[64];
    snprintf(titleBuf, sizeof(titleBuf), "%s Lv.%u", sp.shortName, (unsigned)max((uint8_t)1, rec.level));
    canvas.setTextColor(COL_TEXT);
    canvas.drawString(titleBuf, CX, 112);

    char sub[48];
    snprintf(sub, sizeof(sub), "%u번 잡음 · 보너스 +%d", (unsigned)rec.count, calcCharBonus(curIdx));
    canvas.setTextColor(COL_MUTED);
    canvas.drawString(sub, CX, 144);

    const char* labels[4] = {"힘", "속도", "웃김", "목소리"};
    uint8_t vals[4] = {
      rec.statPower ? rec.statPower : sp.basePower,
      rec.statSpeed ? rec.statSpeed : sp.baseSpeed,
      rec.statFunny ? rec.statFunny : sp.baseFunny,
      rec.statVoice ? rec.statVoice : sp.baseVoice
    };
    for (int i = 0; i < 4; i++) {
      int y = 190 + i * 44;
      canvas.setTextDatum(MR_DATUM);
      canvas.setTextColor(COL_MUTED);
      canvas.drawString(labels[i], 136, y);

      int barX = 152, barW = 196;
      canvas.fillRoundRect(barX, y - 6, barW, 12, 6, COL_TRACK);
      int fillW = (barW * vals[i]) / 10;
      canvas.fillRoundRect(barX, y - 6, max(12, fillW), 12, 6,
                           (rec.level >= 5) ? RAINBOW_5[i] : COL_YELLOW);

      canvas.setTextDatum(ML_DATUM);
      canvas.setTextColor(COL_TEXT);
      char num[8];
      snprintf(num, sizeof(num), "%d", vals[i]);
      canvas.drawString(num, barX + barW + 12, y);
    }

    // Bottom clean actions: Partner toggle (+ Direction Training when Lv >= 4!)
    bool isPartner = (partnerIdx == curIdx);
    canvas.setTextDatum(MC_DATUM);
    if (rec.level >= 4) {
      canvas.setTextColor(isPartner ? COL_PINK : COL_MUTED);
      canvas.drawString(isPartner ? "내 단짝" : "단짝 설정", 168, 404);
      canvas.setTextColor(COL_PURPLE);
      canvas.drawString("방향 훈련!", 308, 404);
    } else {
      drawBottomCaption(isPartner ? "내 단짝" : "단짝으로 설정", isPartner ? COL_PINK : COL_MUTED);
    }
  }
  canvas.pushSprite(0, 0);
}

// Wild Higher-Level Upgrade celebration (triggered when catching higher level than Dex record!)
static void renderLevelUp() {
  uint32_t elapsed = millis() - levelUpStartMs;
  float t = min(1.0f, elapsed / 700.0f);
  const auto& sp = ROSTER[curIdx];
  clearCanvas();

  int jump = (int)(fabsf(sinf(millis() / 160.0f)) * -10.0f);
  char path[48];
  snprintf(path, sizeof(path), "/img/%s.jpg", sp.id);
  drawCachedJpgCentered(path, CX, 224 + jump, IMG_SZ, IMG_SZ);

  drawLevelRing(CX, 224 + jump, 94, 102, levelUpTargetLv, t);
  if (levelUpTargetLv >= 4) {
    drawAccessory(sp.accessory, CX, 134 + jump);
  }

  drawCornerNav("상세", "홈");

  useFont32();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor((levelUpTargetLv >= 5) ? COL_YELLOW : getLevelSolidColor(levelUpTargetLv));
  char buf[32];
  snprintf(buf, sizeof(buf), "Lv.%u -> %u!", (unsigned)lastCaughtOldLevel, (unsigned)levelUpTargetLv);
  canvas.drawString(buf, CX, 108);

  useFont22();
  canvas.setTextColor(sp.isBoss ? COL_GOLD : COL_TEXT);
  canvas.drawString(sp.shortName, CX, 344);

  const char* rewardMsg = "새 대사 해금!";
  if (levelUpTargetLv == 3) rewardMsg = "파워 보너스 +2!";
  else if (levelUpTargetLv == 4) rewardMsg = "소품 & 훈련 해금!";
  else if (levelUpTargetLv == 5) rewardMsg = "무지개 춤 & 필살!";
  drawBottomCaption(rewardMsg, COL_GREEN);

  canvas.pushSprite(0, 0);
}

static void renderDex() {
  clearCanvas();
  int list[ROSTER_COUNT];
  int listN = buildDexCaughtList(list);
  int totalPages = max(1, (listN + 3) / 4);
  if (dexPage >= totalPages) dexPage = 0;
  uint32_t now = millis();

  const int gx[4] = {152, 316, 152, 316};
  const int gy[4] = {178, 178, 308, 308};

  // 1) Caught Thumbnails + 5-segment 72° Level Rings + Orbiting Boss Aura FIRST (unified caught-only dex)
  if (listN > 0) {
    for (int slot = 0; slot < 4; slot++) {
      int pos = dexPage * 4 + slot;
      if (pos >= listN) continue;
      int idx = list[pos];
      int x = gx[slot], y = gy[slot];
      char path[48];
      snprintf(path, sizeof(path), "/thumb/%s.jpg", ROSTER[idx].id);
      drawFileJpgCentered(path, x, y, THUMB_SZ, THUMB_SZ);
      drawLevelRing(x, y, 50, 53, records[idx].level);
      if (ROSTER[idx].isBoss) {
        // Orbiting golden star sparks + mini gold crown dot for Bosses!
        float a = now / 420.0f + slot;
        canvas.fillCircle(x + (int)(cosf(a) * 57), y + (int)(sinf(a) * 57), 3, COL_YELLOW);
        canvas.fillCircle(x - (int)(cosf(a) * 57), y - (int)(sinf(a) * 57), 3, COL_GOLD);
        canvas.fillTriangle(x - 8, y - 47, x, y - 55, x + 8, y - 47, COL_GOLD);
      } else if (records[idx].golden) {
        canvas.fillCircle(x - 36, y - 36, 5, COL_GOLD);
      }
    }
  } else {
    // Empty dex state: single clean mystery badge (tap for hint!)
    canvas.fillCircle(CX, 214, 48, COL_SURFACE);
    canvas.drawCircle(CX, 214, 48, COL_HAIRLINE);
  }

  // 2) Clean typography AFTER thumbnails
  drawCornerNav(totalPages > 1 ? "다음" : "", "홈");

  useFont22();
  canvas.setTextDatum(MC_DATUM);
  char hdr[48];
  snprintf(hdr, sizeof(hdr), "도감 %d / %d", listN, ROSTER_COUNT);
  canvas.setTextColor(COL_TEXT);
  canvas.drawString(hdr, CX, 106);

  if (listN > 0) {
    for (int slot = 0; slot < 4; slot++) {
      int pos = dexPage * 4 + slot;
      if (pos >= listN) continue;
      int idx = list[pos];
      int x = gx[slot], y = gy[slot];
      useFont22();
      uint32_t nameCol = COL_TEXT;
      if (ROSTER[idx].isBoss) nameCol = COL_GOLD;
      else if (ROSTER[idx].theme == ThemeKind::DINOSAUR) nameCol = 0x4ADE80;
      else nameCol = COL_BLUE;
      canvas.setTextColor(nameCol);
      canvas.drawString(ROSTER[idx].shortName, x, y + 62);
    }
  } else {
    useFont32();
    canvas.setTextColor(COL_DIM);
    canvas.drawString("?", CX, 214);
    useFont22();
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("아직 만난 친구가 없어요", CX, 294);
    canvas.setTextColor(COL_MUTED);
    canvas.drawString("시작을 눌러 찾아봐요!", CX, 330);
  }

  if (dexHintText && (int32_t)(dexHintUntilMs - now) > 0) {
    drawBottomCaption(dexHintText, COL_YELLOW);
  } else if (listN > 0 && totalPages > 1) {
    char pbuf[24];
    snprintf(pbuf, sizeof(pbuf), "%d / %d 쪽", dexPage + 1, totalPages);
    drawBottomCaption(pbuf, COL_MUTED);
  } else if (listN > 0) {
    drawBottomCaption("친구를 톡 눌러봐요!", COL_MUTED);
  }
  canvas.pushSprite(0, 0);
}

static void renderBattle() {
  clearCanvas();

  const auto& p1 = ROSTER[battleP1Idx];
  const auto& p2 = ROSTER[battleP2Idx];

  if (battlePhase == BattlePhase::P1_READY) {
    char path[48];
    snprintf(path, sizeof(path), "/img/%s.jpg", p1.id);
    drawCachedJpgCentered(path, CX, 224, IMG_SZ, IMG_SZ);

    drawCornerNav(coopMode ? "협동" : "대결", "뒤로");

    useFont22();
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString(coopMode ? "같이 최고점 깨기" : "1P 내 차례", CX, 114);

    canvas.setTextColor(COL_YELLOW);
    canvas.drawString("화면 톡 = 시작", CX, 354);
    drawBottomCaption("스트랩 꼭 끼워요", COL_MUTED);
  } else if (battlePhase == BattlePhase::P1_SHAKE || battlePhase == BattlePhase::P2_SHAKE) {
    bool isP1 = (battlePhase == BattlePhase::P1_SHAKE);
    int activeIdx = isP1 ? battleP1Idx : battleP2Idx;
    uint32_t elapsed = millis() - battleTimerMs;
    int remain = max(0, 3 - (int)(elapsed / 1000));
    int score = isP1 ? battleP1Score : battleP2Score;
    bool fever = (records[activeIdx].level >= MAX_LEVEL && elapsed >= 2000);

    drawCornerNav("", "뒤로");
    useFont32();
    canvas.setTextDatum(MC_DATUM);
    if (fever) {
      canvas.setTextColor(COL_YELLOW);
      canvas.drawString("필살 2배!", CX, 138);
    } else {
      canvas.setTextColor(isP1 ? COL_YELLOW : COL_BLUE);
      canvas.drawString(isP1 ? "나! 흔들어" : "친구! 흔들어", CX, 138);
    }

    char tbuf[16];
    snprintf(tbuf, sizeof(tbuf), "%d", remain + 1);
    canvas.setTextColor(fever ? COL_GOLD : COL_TEXT);
    canvas.drawString(tbuf, CX, 194);

    drawProgressBar(CX, 256, 260, 18, (float)score / 36.0f,
                    fever ? COL_GOLD : (isP1 ? COL_YELLOW : COL_BLUE));

    useFont22();
    char sbuf[32];
    snprintf(sbuf, sizeof(sbuf), "파워 %d", score);
    canvas.setTextColor(COL_MUTED);
    canvas.drawString(sbuf, CX, 312);
  } else if (battlePhase == BattlePhase::P2_READY) {
    char path[48];
    snprintf(path, sizeof(path), "/img/%s.jpg", p2.id);
    drawCachedJpgCentered(path, CX, 224, IMG_SZ, IMG_SZ);

    drawCornerNav("시작", "뒤로");
    useFont22();
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(COL_BLUE);
    canvas.drawString("친구 차례", CX, 114);

    char sbuf[48];
    snprintf(sbuf, sizeof(sbuf), "내 점수 %d · %s", battleP1Score, p2.shortName);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString(sbuf, CX, 350);

    drawBottomCaption("그림 톡 = 캐릭터 변경", COL_MUTED);
  } else {
    char path1[48], path2[48];
    snprintf(path1, sizeof(path1), "/thumb/%s.jpg", p1.id);
    snprintf(path2, sizeof(path2), "/thumb/%s.jpg", p2.id);
    drawFileJpgCentered(path1, 152, 240, THUMB_SZ, THUMB_SZ);
    drawFileJpgCentered(path2, 316, 240, THUMB_SZ, THUMB_SZ);

    drawCornerNav("다시", "뒤로");
    useFont32();
    canvas.setTextDatum(MC_DATUM);
    if (coopMode) {
      int total = battleP1Score + battleP2Score;
      canvas.setTextColor(battleNewRecord ? COL_YELLOW : COL_GREEN);
      canvas.drawString(battleNewRecord ? "최고 기록!" : "최고의 팀!", CX, 122);

      useFont22();
      char tbuf[48];
      snprintf(tbuf, sizeof(tbuf), "합계 %d · 최고 %u", total, (unsigned)coopBest);
      canvas.setTextColor(COL_MUTED);
      canvas.drawString(tbuf, CX, 162);
    } else {
      if (battleP1Score > battleP2Score) {
        canvas.setTextColor(COL_YELLOW);
        canvas.drawString("내 승리!", CX, 128);
      } else if (battleP2Score > battleP1Score) {
        canvas.setTextColor(COL_BLUE);
        canvas.drawString("친구 승리!", CX, 128);
      } else {
        canvas.setTextColor(COL_GREEN);
        canvas.drawString("무승부", CX, 128);
      }
    }

    useFont22();
    char b1[24], b2[24];
    snprintf(b1, sizeof(b1), "나 %d", battleP1Score);
    snprintf(b2, sizeof(b2), "친구 %d", battleP2Score);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString(b1, 152, 320);
    canvas.drawString(b2, 316, 320);
  }
  canvas.pushSprite(0, 0);
}

// Lv4+ Optional Directional Training Screen (Fail-free: +10 exact / +5 any swing)
static void renderTrain() {
  clearCanvas();
  uint32_t now = millis();
  bool showFb = (trainFeedbackUntilMs != 0 && (int32_t)(trainFeedbackUntilMs - now) > 0);

  if (trainDone) {
    drawCornerNav("다시", "뒤로");
    useFont32();
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(COL_PURPLE);
    canvas.drawString("훈련 완료!", CX, 148);

    char sbuf[32];
    snprintf(sbuf, sizeof(sbuf), "%d점", trainScore);
    canvas.setTextColor(COL_YELLOW);
    canvas.drawString(sbuf, CX, 232);

    useFont22();
    char bbuf[32];
    snprintf(bbuf, sizeof(bbuf), "최고 %u점", (unsigned)trainBest);
    canvas.setTextColor(COL_MUTED);
    canvas.drawString(bbuf, CX, 294);
    drawBottomCaption("멋지게 해냈어!", COL_GREEN);
  } else {
    drawCornerNav("", "뒤로");
    useFont22();
    canvas.setTextDatum(MC_DATUM);
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "훈련 %d / 5 · %d점", trainRound + 1, trainScore);
    canvas.setTextColor(COL_MUTED);
    canvas.drawString(hdr, CX, 118);

    if (showFb) {
      useFont32();
      canvas.setTextColor(trainLastExact ? COL_GREEN : COL_BLUE);
      canvas.drawString(trainLastExact ? "딱 맞았어! +10" : "좋아! +5", CX, 234);
    } else {
      // Big crisp vector arrow (← / → / ↑)
      uint32_t aCol = COL_PURPLE;
      if (trainTarget == TrainDir::LEFT) {
        canvas.fillTriangle(164, 230, 224, 184, 224, 276, aCol);
        canvas.fillRoundRect(220, 212, 82, 36, 10, aCol);
        drawBottomCaption("왼쪽으로 흔들기!", COL_TEXT);
      } else if (trainTarget == TrainDir::RIGHT) {
        canvas.fillTriangle(304, 230, 244, 184, 244, 276, aCol);
        canvas.fillRoundRect(166, 212, 82, 36, 10, aCol);
        drawBottomCaption("오른쪽으로 흔들기!", COL_TEXT);
      } else {
        canvas.fillTriangle(234, 162, 188, 222, 280, 222, aCol);
        canvas.fillRoundRect(216, 218, 36, 78, 10, aCol);
        drawBottomCaption("위로 흔들기!", COL_TEXT);
      }
    }
    drawProgressBar(CX, 356, 160, 8, (float)trainRound / 5.0f, COL_PURPLE);
  }
  canvas.pushSprite(0, 0);
}

static void renderRest() {
  clearCanvas();
  useFont32();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(COL_GREEN);
  canvas.drawString("잠깐 쉬어요", CX, 178);

  useFont22();
  canvas.setTextColor(COL_TEXT);
  canvas.drawString("눈을 쉬고 물 한 잔 어때요?", CX, 244);
  drawBottomCaption("화면 톡 = 계속하기", COL_MUTED);
  canvas.pushSprite(0, 0);
}

static void renderResetConfirm() {
  clearCanvas();
  drawCornerNav(resetFromDebug ? "초기화" : "같이1초", "취소");

  useFont32();
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(COL_RED);
  char titleBuf[32];
  snprintf(titleBuf, sizeof(titleBuf), "%d번 유저 초기화", trainerIdx + 1);
  canvas.drawString(titleBuf, CX, 162);

  useFont22();
  char infoBuf[48];
  snprintf(infoBuf, sizeof(infoBuf), "도감 %d/%d과 모든 기록을", countCaughtSpecies(), ROSTER_COUNT);
  canvas.setTextColor(COL_TEXT);
  canvas.drawString(infoBuf, CX, 222);
  canvas.setTextColor(COL_MUTED);
  canvas.drawString("처음부터 지울까요?", CX, 256);

  if (resetFromDebug) {
    canvas.fillRoundRect(124, 306, 220, 48, 24, COL_RED);
    canvas.setTextColor(COL_TEXT);
    canvas.drawString("네, 초기화", CX, 330);
    drawBottomCaption("다른 유저 도감은 유지돼요", COL_MUTED);
  } else {
    canvas.setTextColor(COL_YELLOW);
    canvas.drawString("노랑 + 파랑 함께 1초", CX, 316);
    if (resetBothStartMs != 0) {
      float prog = min(1.0f, (millis() - resetBothStartMs) / 1000.0f);
      canvas.fillArc(CX, CY, 227, 232, 270, 270 + (int)(360.0f * prog), COL_RED);
    }
    drawBottomCaption("화면 톡 = 취소", COL_MUTED);
  }
  canvas.pushSprite(0, 0);
}

// ============================================================================
// State Transitions & Game Logic
// ============================================================================
static void playCharacterVoice(int idx) {
  char path[48];
  snprintf(path, sizeof(path), "/sfx/v_%s.wav", ROSTER[idx].id);
  sfx.play(path);
}

static void goStart() {
  blueHoldStartMs = 0;
  curScreen = Screen::START;
}

static void prepareEncounter() {
  // Decide Golden Boss event FIRST: spawns exclusively from Custom Watch Bosses 10 (indices 40..49)!
  bool isBossEvent = false;
  if (dbgForceGold) {
    isBossEvent = true;
  } else if (goldNext != 0) {
    isBossEvent = true;
    goldNext = 0;
    mSwings = mPets = mCoop = 0;
    saveMissions();
  } else {
    isBossEvent = ((esp_random() % 100) < 18);
  }
  curGolden = isBossEvent;

  if (isBossEvent) {
    int allBoss[ROSTER_COUNT], allN = 0;
    int uncaughtBoss[ROSTER_COUNT], uncaughtN = 0;
    for (int i = 0; i < ROSTER_COUNT; i++) {
      if (ROSTER[i].isBoss) {
        allBoss[allN++] = i;
        if (!records[i].caught) uncaughtBoss[uncaughtN++] = i;
      }
    }
    if (allN > 0) {
      if (uncaughtN > 0 && (esp_random() % 100) < 75) {
        curIdx = uncaughtBoss[esp_random() % uncaughtN];
      } else {
        curIdx = allBoss[esp_random() % allN];
      }
    } else {
      curIdx = esp_random() % ROSTER_COUNT;
    }
    pityCount = 0;
    savePity();
  } else {
    // Normal encounter: pick from non-boss creatures
    uint8_t targetRarity = 1;
    if (pityCount >= 4) {
      targetRarity = ((esp_random() % 100) < 70) ? 2 : 3;
    } else {
      uint32_t r = esp_random() % 100;
      if (r < 60) targetRarity = 1;
      else if (r < 90) targetRarity = 2;
      else targetRarity = 3;
    }

    int allInTier[ROSTER_COUNT], allN = 0;
    int uncaughtInTier[ROSTER_COUNT], uncaughtN = 0;
    for (int i = 0; i < ROSTER_COUNT; i++) {
      if (!ROSTER[i].isBoss && ROSTER[i].rarity == targetRarity) {
        allInTier[allN++] = i;
        if (!records[i].caught) uncaughtInTier[uncaughtN++] = i;
      }
    }

    if (allN > 0) {
      if (uncaughtN > 0 && (esp_random() % 100) < 75) {
        curIdx = uncaughtInTier[esp_random() % uncaughtN];
      } else {
        curIdx = allInTier[esp_random() % allN];
      }
    } else {
      curIdx = esp_random() % REGULAR_COUNT;
    }

    if (ROSTER[curIdx].rarity >= 2) pityCount = 0;
    else if (pityCount < 250) pityCount++;
    savePity();
  }

  // Determine wild encounter level: already-caught species naturally spawn higher (+1 / lucky +2)!
  curWildLevel = game_logic::calcWildLevel(records[curIdx].caught != 0,
                                           records[curIdx].level,
                                           dbgHighLevel, esp_random());

  // Stat-driven Capture Difficulty Axiom Model (CDAM v1.0: Power + Rarity + WildLevel + Boss 1.9x!)
  const auto& sp = ROSTER[curIdx];
  curFriendlyDiscount = (!curGolden && records[curIdx].caught && curWildLevel <= records[curIdx].level);
  targetEnergy = game_logic::calcTargetEnergy(sp.basePower, sp.rarity, curWildLevel, curGolden, curFriendlyDiscount);
  curEnergy = 0.0f;
  superHits = 0;
  tapCombo = 0;
  bossPhase2Triggered = false;
  lastHitLabel = nullptr;
  lastHitColor = COL_GREEN;
  lastActionMs = 0;
  lastDecayMs = 0;
  actionFlashMs = 0;
  bossHandoffUntilMs = 0;
  encCancelHoldMs = 0;
}

static void beginHuntIntro() {
  uint32_t now = millis();
  float dtSec = (lastScanStartMs == 0) ? 999.0f : ((float)(now - lastScanStartMs) / 1000.0f);
  lastScanStartMs = now;
  scanSpamHeat = game_logic::advanceSpamHeatOnStart(scanSpamHeat, dtSec);
  scanFoundHeat = game_logic::decayRadarHeat(scanFoundHeat, dtSec, game_logic::RADAR_FOUND_TAU_SEC);
  saveFoundHeat();
  scanCaughtSnapshot = countCaughtSpecies();

  introSpinStartMs = now;
  radarBlipAngle = ((float)(esp_random() % 360)) * (M_PI / 180.0f);
  radarBlipDist = 64 + (int)(esp_random() % 72);
  radarBlip2Angle = radarBlipAngle + 2.1f;
  radarBlip2Dist = 80 + (int)(esp_random() % 64);
  radarBuzzStep = 0;
  scanMovedBoost = false;
  scanResolved = false;
  scanFound = false;
  scanShakeEnergy = 0.0f;
  scanShakeFlashMs = 0;
  lastRadarShakeFbMs = 0;
  scanFindProb = game_logic::calcRadarFindProb(0.0f, 0.0f, scanSpamHeat, scanFoundHeat,
                                               scanCaughtSnapshot, ROSTER_COUNT, missStreak);
  scanDisplayProb = (float)scanFindProb;
  float ax = 0, ay = 0, az = 1.0f;
  if (M5.Imu.getAccel(&ax, &ay, &az)) {
    scanPrevAccelMag = sqrtf(ax * ax + ay * ay + az * az);
  } else {
    scanPrevAccelMag = 1.0f;
  }
  curScreen = Screen::INTRO_SPIN;
  triggerBuzz(55, 20);
  sfx.playRadarPingProb(0, scanFindProb);
  Serial.printf("[RadarStart] dt=%.1fs spamH=%.2f foundH=%.2f caught=%d/%d env=%.2f\n",
                dtSec, scanSpamHeat, scanFoundHeat, scanCaughtSnapshot, ROSTER_COUNT,
                game_logic::calcRadarEnvironment(scanSpamHeat, scanFoundHeat, scanCaughtSnapshot, ROSTER_COUNT));
}

static void enterPreparedEncounter() {
  curScreen = Screen::ENCOUNTER;
  uint32_t now = millis();
  actionFlashMs = 0;
  encCancelHoldMs = 0;
  encCancelTickStep = 0;
  encMilestone = 0;
  lastResistFbMs = 0;
  encHadAction = false;
  encStartMs = now;
  lastActionMs = now;
  lastDecayMs = now;
  float ax = 0, ay = 0, az = 1.0f;
  if (M5.Imu.getAccel(&ax, &ay, &az)) {
    prevAccelMag = sqrtf(ax * ax + ay * ay + az * az);
  }
  triggerBuzz(curGolden ? 180 : 120, 50);
}

static void startOutcomeShow() {
  const auto& sp = ROSTER[curIdx];
  bool hasPartner = (partnerIdx >= 0 && records[partnerIdx].caught != 0);
  uint8_t pLv = hasPartner ? records[partnerIdx].level : 0;
  uint8_t pHt = hasPartner ? records[partnerIdx].hearts : 0;

  int esc = game_logic::calcEscapeChance(sp.rarity, curGolden, sp.baseSpeed,
                                         curWildLevel, superHits,
                                         hasPartner, pLv, pHt);

  if (game_logic::shouldGuaranteeCatch(dbgAlwaysFind, escapeStreak)) {
    wobbleWillCatch = true;
  } else {
    wobbleWillCatch = ((int)(esp_random() % 100) >= esc);
  }
  wobbleMiracle = (wobbleWillCatch && !dbgFastScan && (esp_random() % 100) < 12);
  wobbleOutcomeSfxPlayed = false;
  wobbleStartMs = millis();
  wobbleBuzzStep = 0;
  curScreen = Screen::WOBBLE;

  Serial.printf("[Outcome] id=%s lv=%u escChance=%d%% superHits=%d escStk=%u -> catch=%d miracle=%d\n",
                sp.id, (unsigned)curWildLevel, esc, superHits, (unsigned)escapeStreak,
                wobbleWillCatch, wobbleMiracle);
}

static void addCaptureEnergy(float rawGain, const char* hitLbl, uint32_t hitCol,
                             const char* sfxPath, uint8_t vibInt, uint32_t vibMs, bool isSuper) {
  // Home Partner Cheer Bonus (+5% per Lv above 1, +5% at ♥3) + +20% Revenge Power after an escape!
  bool hasPartner = (partnerIdx >= 0 && records[partnerIdx].caught != 0);
  uint8_t pLv = hasPartner ? records[partnerIdx].level : 0;
  uint8_t pHt = hasPartner ? records[partnerIdx].hearts : 0;
  float mult = game_logic::calcPowerMultiplier(hasPartner, pLv, pHt, escapeStreak >= 1);
  curEnergy += rawGain * mult;
  encHadAction = true;
  if (isSuper) superHits++;

  lastHitLabel = hitLbl;
  lastHitColor = hitCol;
  actionFlashMs = millis();
  lastDecayMs = actionFlashMs;

  if (mSwings < GOAL_SWINGS) {
    mSwings++;
    saveMissions();
    checkStampCompletion();
  }

  if (curEnergy >= targetEnergy) {
    curEnergy = targetEnergy;
    triggerBuzz(vibInt, vibMs);
    sfx.play(sfxPath);
    startOutcomeShow();
  } else if (curGolden && !bossPhase2Triggered && curEnergy >= targetEnergy * 0.5f) {
    bossPhase2Triggered = true;
    encMilestone = max(encMilestone, 2);
    bossHandoffUntilMs = millis() + 1600;
    triggerHapticCatchTriumph();
    sfx.play("/sfx/win.wav");
  } else {
    if (isSuper) triggerHeartbeatBuzz(160, 45, 55, 225, 70);
    else triggerBuzz(vibInt, vibMs);
    sfx.play(sfxPath);
    int newBucket = (int)((curEnergy / max(1.0f, targetEnergy)) * 4.0f);
    if (newBucket > encMilestone && newBucket <= 3) {
      encMilestone = newBucket;
      sfx.playMilestoneChime(newBucket);
    }
  }
}

static void enterCaught() {
  auto& rec = records[curIdx];
  const auto& sp = ROSTER[curIdx];

  int lvBoost = max(0, (int)curWildLevel - 1);
  auto roll = [&](uint8_t base) -> uint8_t {
    int v = (int)base + (int)(esp_random() % 3) - 1 + (curGolden ? 1 : 0) + (lvBoost / 2);
    return (uint8_t)max(3, min(10, v));
  };

  auto out = game_logic::applyCatchRecord(rec, curWildLevel, curGolden || sp.isBoss,
                                          roll(sp.basePower), roll(sp.baseSpeed),
                                          roll(sp.baseFunny), roll(sp.baseVoice));
  lastCaughtWasNew = out.wasNew;
  lastCaughtOldLevel = out.oldLevel;
  lastCaughtStatUp = out.statUp;
  bool leveledUp = out.leveledUp;
  uint8_t oldLv = out.oldLevel;

  saveRecords();

  if (partnerIdx < 0) {
    partnerIdx = curIdx;
    savePartner();
  }

  char vpath[48];
  snprintf(vpath, sizeof(vpath), "/sfx/v_%s.wav", sp.id);
  if (leveledUp) {
    levelUpTargetLv = rec.level;
    levelUpStartMs = millis();
    curScreen = Screen::LEVEL_UP;
    triggerHapticCatchTriumph();
    sfx.playSequence("/sfx/win.wav", vpath);
    Serial.printf("[WildLevelUp] %s Lv.%u -> Lv.%u!\n", sp.id, (unsigned)oldLv, (unsigned)rec.level);
  } else {
    curScreen = Screen::CAUGHT;
    caughtStartMs = millis();
    triggerHapticCatchTriumph();
    sfx.playSequence("/sfx/catch.wav", vpath);
  }
}

static void openDetail(int idx, Screen backTo, bool speakNow) {
  curIdx = idx;
  detailTab = 0;
  returnScreen = backTo;
  detailBounceMs = millis();
  danceUntilMs = 0;
  memset(heartsFx, 0, sizeof(heartsFx));
  curScreen = Screen::DETAIL;
  if (speakNow) {
    triggerBuzz(110, 45);
    playCharacterVoice(idx);
  }
}

static void spawnHeartBurst(int cx, int cy) {
  uint32_t now = millis();
  for (int i = 0; i < 6; i++) {
    heartsFx[i].active = true;
    heartsFx[i].x = cx + (int)(esp_random() % 110) - 55;
    heartsFx[i].y = cy + (int)(esp_random() % 60) - 30;
    heartsFx[i].birthMs = now + i * 55;
  }
}

static void startMiniBattle(int p1Idx) {
  battleP1Idx = p1Idx;
  battleP2Idx = (p1Idx + 1) % ROSTER_COUNT;
  battleP1Score = 0;
  battleP2Score = 0;
  battleNewRecord = false;
  battlePhase = BattlePhase::P1_READY;
  curScreen = Screen::BATTLE;
  triggerBuzz(130, 50);
}

static void startTraining() {
  trainRound = 0;
  trainScore = 0;
  trainDone = false;
  trainTarget = (TrainDir)(esp_random() % 3);
  trainFeedbackUntilMs = 0;
  lastTrainDetectMs = millis();
  M5.Imu.getAccel(&prevAx, &prevAy, &prevAz);
  curScreen = Screen::TRAIN;
  triggerBuzz(120, 50);
  sfx.play("/sfx/battle_go.wav");
}

// ============================================================================
// IMU Detectors (Swing, Twirl, Directional Training)
// ============================================================================
static float readSwingStrength(float minDelta = 1.12f, uint32_t cooldownMs = 340) {
  float ax = 0, ay = 0, az = 0;
  if (!M5.Imu.getAccel(&ax, &ay, &az)) return 0.0f;
  float mag = sqrtf(ax * ax + ay * ay + az * az);
  float delta = fabsf(mag - prevAccelMag);
  prevAccelMag = mag;

  uint32_t now = millis();
  float strength = max(delta, mag - 1.0f);
  if ((delta >= minDelta || mag >= 2.25f) && (now - lastActionMs > cooldownMs)) {
    lastActionMs = now;
    return strength;
  }
  return 0.0f;
}

static float readTwirlStrength(float minGyro = 145.0f, uint32_t cooldownMs = 360) {
  float gx = 0, gy = 0, gz = 0;
  if (!M5.Imu.getGyro(&gx, &gy, &gz)) return 0.0f;
  float spinRate = fabsf(gx) + fabsf(gy) + fabsf(gz);
  uint32_t now = millis();
  if (spinRate >= minGyro && (now - lastActionMs > cooldownMs)) {
    lastActionMs = now;
    return spinRate;
  }
  return 0.0f;
}

static bool detectBigSwing(float thresholdDelta = 1.10f, uint32_t cooldownMs = 420) {
  return readSwingStrength(thresholdDelta, cooldownMs) > 0.0f;
}

// Returns: 0 = no swing, 1 = wrong dir (+5), 2 = exact dir match (+10)
static int detectTrainingSwing(TrainDir target) {
  float ax = 0, ay = 0, az = 0;
  if (!M5.Imu.getAccel(&ax, &ay, &az)) return 0;
  float dax = ax - prevAx;
  float day = ay - prevAy;
  float daz = az - prevAz;
  prevAx = ax; prevAy = ay; prevAz = az;

  float magDelta = sqrtf(dax * dax + day * day + daz * daz);
  uint32_t now = millis();
  if (magDelta < 1.15f || (now - lastTrainDetectMs < 550)) return 0;
  lastTrainDetectMs = now;

  Serial.printf("[Train] target=%d dax=%.2f day=%.2f daz=%.2f\n", (int)target, dax, day, daz);

  bool exact = game_logic::isExactTrainingDirection((uint8_t)target, dax, day, daz);
  return exact ? 2 : 1;
}

// ============================================================================
// Setup & Main Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Display.setBrightness(185);

  bool fsOk = LittleFS.begin(true);
  Serial.printf("[Init] board=%d (%dx%d) imu=%d fs=%d\n",
                (int)M5.getBoard(), M5.Display.width(), M5.Display.height(),
                M5.Imu.isEnabled(), fsOk);

  canvas.setPsram(true);
  canvas.setColorDepth(16);
  canvas.createSprite(SCR_W, SCR_H);

  lblSpr.setColorDepth(16);
  lblSpr.createSprite(152, 36);
  lblSpr.setPivot(76.0f, 18.0f);

  if (fsOk) {
    bool f22 = loadVlwFromFS("/fonts/kr22.vlw", fontBuf22, fontWrap22, font22);
    bool f32 = loadVlwFromFS("/fonts/kr32.vlw", fontBuf32, fontWrap32, font32);
    fontsReady = (f22 && f32);
  }

  loadSaveData();
  sfx.begin(volLevel);

  lastActivityMs = millis();
  lastLoopMs = lastActivityMs;
  triggerBuzz(120, 50);
  sfx.play("/sfx/vol.wav");

  Serial.printf("[WatchMon] Ready! user=%d caught=%d/%d vol=%d vib=%d rest=%d partner=%d dbg=%d%d%d%d miss=%u fonts=%d\n",
                trainerIdx + 1, countCaughtSpecies(), ROSTER_COUNT, volLevel, vibEnabled, restEnabled, partnerIdx,
                dbgFastScan, dbgAlwaysFind, dbgForceGold, dbgHighLevel, (unsigned)missStreak, fontsReady);
}

void loop() {
  M5.update();
  sfx.update();
  updateHaptics();

  uint32_t now = millis();
  uint32_t dt = now - lastLoopMs;
  lastLoopMs = now;

  // Touch + Drag + Horizontal Swipe tracking
  bool shortTap = false;
  bool petGesture = false;
  int swipeDir = 0;  // -1 = swipe left (next page), +1 = swipe right (prev page)
  int16_t tapX = 0, tapY = 0;

  auto t = M5.Touch.getDetail();
  if (t.wasPressed()) {
    touchDown = true;
    touchStartX = touchLastX = t.x;
    touchStartY = touchLastY = t.y;
    touchDragAccum = 0.0f;
    petTriggeredThisTouch = false;
  } else if (t.isPressed() && touchDown) {
    float dx = (float)(t.x - touchLastX);
    float dy = (float)(t.y - touchLastY);
    touchDragAccum += sqrtf(dx * dx + dy * dy);
    touchLastX = t.x;
    touchLastY = t.y;
    if (!petTriggeredThisTouch && touchDragAccum >= 55.0f) {
      petTriggeredThisTouch = true;
      petGesture = true;
      tapX = t.x;
      tapY = t.y;
    }
  } else if (t.wasReleased() && touchDown) {
    int totalDx = touchLastX - touchStartX;
    int totalDy = touchLastY - touchStartY;
    if (!petTriggeredThisTouch && touchDragAccum < 36.0f) {
      shortTap = true;
      tapX = touchStartX;
      tapY = touchStartY;
    } else if (abs(totalDx) >= 52 && abs(totalDx) > abs(totalDy)) {
      swipeDir = (totalDx < 0) ? -1 : 1;
    }
    touchDown = false;
  }

  bool tapLeftBtn  = shortTap && isTapLeftCorner(tapX, tapY);
  bool tapRightBtn = shortTap && isTapRightCorner(tapX, tapY);

  bool anyInput = M5.BtnA.wasPressed() || M5.BtnB.wasPressed() || M5.BtnA.isPressed() ||
                  M5.BtnB.isPressed() || t.isPressed() || shortTap || petGesture;

  if (anyInput) {
    lastActivityMs = now;
    if (screenSleeping) {
      screenSleeping = false;
      activePlayMs = 0;
      M5.Display.setBrightness(185);
      return;
    }
  } else if (!screenSleeping && (now - lastActivityMs > IDLE_SLEEP_MS)) {
    screenSleeping = true;
    activePlayMs = 0;
    M5.Display.setBrightness(0);
    return;
  }
  if (screenSleeping) {
    delay(40);
    return;
  }

  // Gentle 15-min active playtime rest guard (triggers on calm START, SCAN_MISS, or ESCAPED screens)
  if (restEnabled && curScreen != Screen::REST) {
    activePlayMs += dt;
    bool isCalmScreen = (curScreen == Screen::START ||
                         curScreen == Screen::SCAN_MISS ||
                         curScreen == Screen::ESCAPED);
    if (isCalmScreen && activePlayMs >= REST_REMIND_MS) {
      activePlayMs = 0;
      curScreen = Screen::REST;
      triggerBuzz(100, 60);
    }
  }

  switch (curScreen) {
    case Screen::START: {
      if (M5.BtnA.wasPressed() || tapLeftBtn) {
        blueHoldStartMs = 0;
        beginHuntIntro();
        break;
      }
      if (tapRightBtn) {
        blueHoldStartMs = 0;
        dexPage = 0;
        dexHintText = nullptr;
        curScreen = Screen::DEX;
        triggerBuzz(90, 30);
        sfx.playUiConfirm();
        break;
      }
      if (M5.BtnB.wasPressed()) {
        blueHoldStartMs = now;
      } else if (M5.BtnB.isPressed() && blueHoldStartMs != 0) {
        if (now - blueHoldStartMs >= 3000) {
          blueHoldStartMs = 0;
          resetEnterMs = now;
          resetReleasedFirst = false;
          resetBothStartMs = 0;
          resetFromDebug = false;
          triggerBuzz(180, 100);
          sfx.playUiBack();
          curScreen = Screen::RESET_CONFIRM;
          break;
        }
      } else if (M5.BtnB.wasReleased()) {
        if (blueHoldStartMs != 0 && (now - blueHoldStartMs < 1200)) {
          dexPage = 0;
          dexHintText = nullptr;
          curScreen = Screen::DEX;
          triggerBuzz(90, 30);
          sfx.playUiConfirm();
        }
        blueHoldStartMs = 0;
      }

      if (shortTap) {
        if (isTapVolume(tapX, tapY)) {
          volLevel = (volLevel == 0) ? 3 : (volLevel - 1);
          sfx.setVolumeLevel(volLevel);
          prefs.putUChar("vol", volLevel);
          triggerBuzz(volLevel == 0 ? 140 : 85, volLevel == 0 ? 70 : 30);
          if (volLevel > 0) sfx.play("/sfx/vol.wav");
        } else if (inCircle(tapX, tapY, SETTINGS_CX, SETTINGS_CY, SETTINGS_R + 18)) {
          settingsPage = 0;
          curScreen = Screen::SETTINGS;
          triggerBuzz(85, 30);
          sfx.playUiConfirm();
        } else if (partnerIdx >= 0 && records[partnerIdx].caught &&
                   inCircle(tapX, tapY, PARTNER_CX, PARTNER_CY, PARTNER_R + 18)) {
          partnerBounceMs = now;
          triggerBuzz(110, 45);
          playCharacterVoice(partnerIdx);
        } else {
          int nextUser = (trainerIdx + 1) % TRAINER_PHOTO_COUNT;
          prefs.putInt("trainer", nextUser);
          loadUserProfile(nextUser);
          trainerFlashMs = now;
          triggerBuzz(85, 30);
          sfx.playUiConfirm();
          Serial.printf("[User] Switched to User %d (caught=%d/%d, partner=%d)\n",
                        trainerIdx + 1, countCaughtSpecies(), ROSTER_COUNT, partnerIdx);
        }
      }
      renderStart();
      break;
    }

    case Screen::INTRO_SPIN: {
      uint32_t el = now - introSpinStartMs;
      uint32_t tCharge  = dbgFastScan ? 420 : 5800;
      uint32_t tResolve = dbgFastScan ? 650 : 8200;
      uint32_t tTotal   = dbgFastScan ? 980 : (curGolden ? 10200 : 10000);

      // Cancel radar scan anytime with Blue button or top-right tap
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        sfx.stop();
        sfx.playUiBack();
        triggerBuzz(80, 30);
        goStart();
        break;
      }

      if (!scanResolved) {
        if (el < tCharge) {
          // Active Radar Charge (0..5.8s): passive <= 30%, vigorous shaking smoothly fills ring up to 90% max!
          float ax = 0, ay = 0, az = 1.0f;
          if (M5.Imu.getAccel(&ax, &ay, &az)) {
            float mag = sqrtf(ax * ax + ay * ay + az * az);
            float delta = fabsf(mag - scanPrevAccelMag);
            scanPrevAccelMag = mag;
            float eGain = game_logic::radarShakeDeltaToEnergy(delta);
            if (eGain > 0.0f) {
              scanShakeEnergy += eGain;
              if (!scanMovedBoost && scanShakeEnergy >= 2.5f) {
                scanMovedBoost = true;
                sfx.playRadarBoost();
              }
              if (delta >= 0.72f && (now - lastRadarShakeFbMs >= 240)) {
                lastRadarShakeFbMs = now;
                scanShakeFlashMs = now;
                uint8_t vibI = (uint8_t)min(225, 72 + scanFindProb * 3 / 2);
                triggerBuzz(vibI, 26);
                sfx.playRadarShakePulse(scanFindProb);
              }
            }
          }

          float tNorm = min(1.0f, (float)el / (float)max((uint32_t)1, tCharge));
          scanFindProb = game_logic::calcRadarFindProb(tNorm, scanShakeEnergy,
                                                       scanSpamHeat, scanFoundHeat,
                                                       scanCaughtSnapshot, ROSTER_COUNT,
                                                       missStreak);
          // Smooth Apple-Watch-style liquid fill interpolation!
          scanDisplayProb += ((float)scanFindProb - scanDisplayProb) * 0.14f;

          // 5 calm ascending sonar pings during active charge
          if (!dbgFastScan) {
            const uint32_t pingTimes[5] = {950, 2050, 3150, 4200, 5150};
            if (radarBuzzStep < 5 && el >= pingTimes[radarBuzzStep]) {
              uint8_t vibI = (uint8_t)min(225, 48 + radarBuzzStep * 14 + scanFindProb);
              triggerBuzz(vibI, 22 + radarBuzzStep * 3);
              sfx.playRadarPingProb(radarBuzzStep, scanFindProb);
              radarBuzzStep++;
            }
          }
        } else {
          // Calm Final Odds Hold (5.8..8.2s = full 2.4s readable suspense!)
          scanDisplayProb += ((float)scanFindProb - scanDisplayProb) * 0.35f;
          if (!dbgFastScan) {
            if (radarBuzzStep < 5) radarBuzzStep = 5;
            if (radarBuzzStep == 5) {
              // Crisp lock-in moment at 5.8s!
              radarBuzzStep = 6;
              triggerBuzz(125, 45);
              sfx.playRadarBoost();
            } else if (radarBuzzStep == 6 && el >= 6550) {
              radarBuzzStep = 7;
              triggerHeartbeatBuzz(115, 38, 65, 150, 52);
              sfx.playWobbleBeat(2);
            } else if (radarBuzzStep == 7 && el >= 7450) {
              radarBuzzStep = 8;
              triggerHeartbeatBuzz(145, 42, 65, 195, 60);
              sfx.playWobbleBeat(4);
            }
          }
        }

        // Resolve discovery roll at tResolve (8.2s normal / 0.65s fast; strictly max 90% in normal play!)
        if (el >= tResolve) {
          scanResolved = true;
          bool dbgBypass = (dbgAlwaysFind || dbgForceGold);
          scanFound = dbgBypass || ((int)(esp_random() % 100) < scanFindProb);
          scanFoundHeat = game_logic::updateFoundHeatOnResult(scanFoundHeat, scanFound);
          saveFoundHeat();

          Serial.printf("[Radar] resolved found=%d prob=%d%% E=%.1f spamH=%.2f foundH=%.2f missStk=%u dbg=%d\n",
                        scanFound, scanFindProb, scanShakeEnergy, scanSpamHeat, scanFoundHeat,
                        (unsigned)missStreak, dbgBypass);

          if (scanFound) {
            missStreak = 0;
            saveMissStreak();
            prepareEncounter();
            if (curGolden) {
              sfx.play("/sfx/boss_alarm.wav");
              triggerHapticBossAlarm();
            } else {
              bool exciting = (ROSTER[curIdx].rarity >= 2 || (records[curIdx].caught && curWildLevel > records[curIdx].level));
              sfx.play(exciting ? "/sfx/radar_rare.wav" : "/sfx/radar.wav");
              if (ROSTER[curIdx].rarity >= 3) triggerHeartbeatBuzz(165, 50, 75, 220, 80);
              else if (ROSTER[curIdx].rarity == 2) triggerHeartbeatBuzz(120, 40, 70, 160, 55);
              else triggerBuzz(130, 45);
            }
          } else {
            if (missStreak < 250) missStreak++;
            saveMissStreak();
            scanMissMsgIdx = (uint8_t)(esp_random() % 3);
            triggerBuzz(75, 45);
            sfx.play("/sfx/radar_miss.wav");
            curScreen = Screen::SCAN_MISS;
            break;
          }
        }
      } else {
        // After lock-on / boss cut-in: allow impatient skip after 650ms, or finish at tTotal
        if (el >= tTotal || (el >= tResolve + 650 && (shortTap || M5.BtnA.wasPressed()))) {
          enterPreparedEncounter();
          break;
        }
      }

      renderIntroSpin();
      break;
    }

    case Screen::SCAN_MISS: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        triggerBuzz(80, 30);
        sfx.playUiBack();
        goStart();
        break;
      }
      if (M5.BtnA.wasPressed() || tapLeftBtn || (shortTap && !tapRightBtn)) {
        beginHuntIntro();
        break;
      }
      renderScanMiss();
      break;
    }

    case Screen::ENCOUNTER: {
      // Top-right touch cancels intentionally; physical BtnB requires 0.7s long-press with progressive ticks!
      if (tapRightBtn) {
        encCancelHoldMs = 0;
        encCancelTickStep = 0;
        triggerBuzz(85, 35);
        sfx.playUiBack();
        goStart();
        break;
      }
      if (M5.BtnB.wasPressed()) {
        encCancelHoldMs = now;
        encCancelTickStep = 0;
        triggerBuzz(65, 20);
      } else if (M5.BtnB.isPressed() && encCancelHoldMs != 0) {
        uint32_t held = now - encCancelHoldMs;
        if (encCancelTickStep == 0 && held >= 250) {
          encCancelTickStep = 1;
          triggerBuzz(90, 24);
          sfx.playUiPage();
        } else if (encCancelTickStep == 1 && held >= 500) {
          encCancelTickStep = 2;
          triggerBuzz(130, 28);
          sfx.playUiPage();
        }
        if (held >= 700) {
          encCancelHoldMs = 0;
          encCancelTickStep = 0;
          triggerBuzz(85, 35);
          sfx.playUiBack();
          goStart();
          break;
        }
      } else if (M5.BtnB.wasReleased()) {
        encCancelHoldMs = 0;
        encCancelTickStep = 0;
      }
      bool inHandoff = (bossHandoffUntilMs != 0 && (int32_t)(bossHandoffUntilMs - now) > 0);
      if (inHandoff) {
        // Never drain while passing the watch to a friend during boss handoff!
        lastActionMs = now;
        lastDecayMs = now;
      } else {
        const auto& sp = ROSTER[curIdx];
        // Stop shaking > 1.0s -> energy smoothly drains back down; hitting 0 (or 7s idle) makes it escape!
        if (now - lastActionMs > 1000) {
          if (now - lastDecayMs >= 80) {
            float dtSec = (float)(now - lastDecayMs) / 1000.0f;
            lastDecayMs = now;
            if (curEnergy > 0.0f) {
              float drain = game_logic::calcEncounterDecayPerSec(sp.baseSpeed, curWildLevel, curGolden, bossPhase2Triggered);
              curEnergy = game_logic::stepEncounterDecay(curEnergy, drain, dtSec);
              if (now - lastResistFbMs >= 450) {
                lastResistFbMs = now;
                triggerBuzz(65, 18);
                sfx.playResistTick();
              }
            }
            if (game_logic::shouldEscapeFromInactivity(encHadAction, curEnergy, now - encStartMs)) {
              if (escapeStreak < 250) escapeStreak++;
              saveEscapeStreak();
              sfx.play("/sfx/escape.wav");
              triggerHapticEscapeFade();
              curScreen = Screen::ESCAPED;
              Serial.printf("[Encounter] Escaped from inactivity! id=%s hadAct=%d\n", sp.id, encHadAction);
              break;
            }
          }
        } else {
          lastDecayMs = now;
        }

        if (sp.action == CaptureAction::DRUM_TAP) {
          if ((shortTap && !tapRightBtn) || M5.BtnA.wasPressed()) {
            if (now - lastActionMs > 150) {
              tapCombo = (now - lastActionMs <= 550) ? (tapCombo + 1) : 1;
              lastActionMs = now;
              if (tapCombo >= 4) {
                addCaptureEnergy(30.0f, "피버 콤보!!", COL_YELLOW, "/sfx/super_hit.wav", 230, 95, true);
              } else if (tapCombo >= 2) {
                addCaptureEnergy(21.0f, "연속 톡톡!", COL_GREEN, "/sfx/drum.wav", 195, 75, false);
              } else {
                addCaptureEnergy(14.0f, "톡!", COL_BLUE, "/sfx/drum.wav", 160, 60, false);
              }
              if (curScreen != Screen::ENCOUNTER) break;
            }
          }
        } else if (sp.action == CaptureAction::TWIRL) {
          float spin = readTwirlStrength(145.0f, 340);
          if (spin > 0.0f) {
            if (spin >= 340.0f) {
              addCaptureEnergy(36.0f, "슈퍼 스핀!!", COL_YELLOW, "/sfx/super_hit.wav", 230, 95, true);
            } else if (spin >= 220.0f) {
              addCaptureEnergy(24.0f, "빙글빙글!", COL_GREEN, "/sfx/twirl.wav", 180, 75, false);
            } else {
              addCaptureEnergy(15.0f, "살짝 빙글!", COL_BLUE, "/sfx/twirl.wav", 130, 55, false);
            }
            if (curScreen != Screen::ENCOUNTER) break;
          } else {
            // Gentle swing fallback for 6-8yo
            float sw = readSwingStrength(1.35f, 380);
            if (sw > 0.0f) {
              addCaptureEnergy(18.0f, "좋아!", COL_GREEN, "/sfx/twirl.wav", 160, 65, false);
              if (curScreen != Screen::ENCOUNTER) break;
            }
          }
        } else {
          // Hands-free 3-Tier Power Shake!
          float sw = readSwingStrength(1.12f, 330);
          if (sw > 0.0f) {
            if (sw >= 2.60f) {
              addCaptureEnergy(36.0f, "슈퍼 파워!!", COL_YELLOW, "/sfx/super_hit.wav", 240, 110, true);
            } else if (sw >= 1.75f) {
              addCaptureEnergy(23.0f, "좋아!", COL_GREEN, "/sfx/shake.wav", 200, 85, false);
            } else {
              addCaptureEnergy(13.0f, "살짝!", COL_BLUE, "/sfx/shake.wav", 135, 55, false);
            }
            if (curScreen != Screen::ENCOUNTER) break;
          }
        }
      }
      renderEncounter();
      break;
    }

    case Screen::WOBBLE: {
      uint32_t dur = dbgFastScan ? 1400 : 6200;
      uint32_t elapsed = now - wobbleStartMs;
      float t = min(1.0f, (float)elapsed / (float)dur);

      // Allow tapping or BtnA after 1.2s to jump straight to Act 4 reveal on repeat species!
      if (records[curIdx].caught != 0 && elapsed >= 1200 && t < 0.84f &&
          (shortTap || M5.BtnA.wasPressed())) {
        wobbleStartMs = now - (uint32_t)(dur * 0.84f);
        elapsed = now - wobbleStartMs;
        t = 0.84f;
        triggerBuzz(90, 25);
        sfx.playUiConfirm();
      }

      // Synced 6-beat accelerating heartbeat haptics + rising suspense pulse audio across Acts 1~3!
      if (!dbgFastScan) {
        const uint32_t beats[6] = {500, 1900, 3000, 3800, 4400, 4900};
        if (wobbleBuzzStep < 6 && elapsed >= beats[wobbleBuzzStep]) {
          uint8_t i1 = (uint8_t)(120 + wobbleBuzzStep * 18);
          uint8_t i2 = (uint8_t)min(250, 150 + wobbleBuzzStep * 20);
          triggerHeartbeatBuzz(i1, 45, 75, i2, 65);
          sfx.playWobbleBeat(wobbleBuzzStep);
          wobbleBuzzStep++;
        }
      }

      // Act 4 outcome SFX + multi-step haptic trigger right at 84%
      if (!wobbleOutcomeSfxPlayed && t >= 0.84f) {
        wobbleOutcomeSfxPlayed = true;
        if (!wobbleWillCatch) {
          sfx.play("/sfx/escape.wav");
          triggerHapticEscapeFade();
        } else if (!wobbleMiracle) {
          sfx.play("/sfx/win.wav");
          triggerHapticCatchTriumph();
        } else {
          // Miracle fakeout crack audio + shock buzz, then triumphant reversal right after!
          sfx.playMiracleCrack();
          triggerBuzz(185, 65);
        }
      }
      if (wobbleWillCatch && wobbleMiracle && wobbleBuzzStep < 99 && t >= 0.915f) {
        wobbleBuzzStep = 99;
        sfx.play("/sfx/win.wav");
        triggerHapticMiracleReversal();
      }

      if (elapsed >= dur) {
        if (wobbleWillCatch) {
          escapeStreak = 0;
          saveEscapeStreak();
          enterCaught();
        } else {
          if (escapeStreak < 250) escapeStreak++;
          saveEscapeStreak();
          curScreen = Screen::ESCAPED;
        }
        break;
      }
      renderWobble();
      break;
    }

    case Screen::ESCAPED: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        triggerBuzz(80, 30);
        sfx.playUiBack();
        goStart();
        break;
      }
      if (M5.BtnA.wasPressed() || tapLeftBtn || (shortTap && !tapRightBtn)) {
        beginHuntIntro();
        break;
      }
      renderEscaped();
      break;
    }

    case Screen::CAUGHT: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        goStart();
        break;
      }
      if (M5.BtnA.wasPressed() || shortTap || (now - caughtStartMs >= 2600)) {
        openDetail(curIdx, Screen::START, false);
        break;
      }
      renderCaught();
      break;
    }

    case Screen::DETAIL: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        if (returnScreen == Screen::START) goStart();
        else curScreen = returnScreen;
        triggerBuzz(85, 30);
        sfx.playUiBack();
        break;
      }
      if (M5.BtnA.wasPressed() || tapLeftBtn) {
        if (detailTab == 0) {
          detailTab = 1;
          triggerBuzz(90, 30);
          sfx.playUiPage();
        } else {
          startMiniBattle(curIdx);
          break;
        }
      } else if (petGesture && detailTab == 0) {
        if (now - lastPetMs >= PET_COOLDOWN_MS) {
          lastPetMs = now;
          if (records[curIdx].hearts < 3) {
            records[curIdx].hearts++;
            saveRecords();
          }
          if (mPets < GOAL_PETS) {
            mPets++;
            saveMissions();
            checkStampCompletion();
          }
          detailBounceMs = now;
          spawnHeartBurst(CX, 214);
          triggerHapticPurr();
          sfx.play("/sfx/heart.wav");
        } else {
          detailBounceMs = now;
          triggerBuzz(75, 30);
        }
      } else if (shortTap) {
        if (detailTab == 0) {
          detailBounceMs = now;
          if (records[curIdx].level >= MAX_LEVEL) {
            danceUntilMs = now + 1800;
            triggerHapticCatchTriumph();
          } else {
            triggerBuzz(110, 45);
          }
          playCharacterVoice(curIdx);
        } else {
          // Tab 1 bottom actions: Partner toggle (left/center) & Lv4+ Direction Training (right)
          if (tapY >= 376) {
            if (records[curIdx].level >= 4 && tapX >= CX) {
              startTraining();
              break;
            } else {
              partnerIdx = curIdx;
              savePartner();
              triggerHapticCatchTriumph();
              sfx.play("/sfx/win.wav");
            }
          } else {
            detailTab = 0;
            triggerBuzz(85, 30);
            sfx.playUiPage();
          }
        }
      }
      renderDetail();
      break;
    }

    case Screen::LEVEL_UP: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        goStart();
        break;
      }
      if (M5.BtnA.wasPressed() || shortTap || (now - levelUpStartMs >= 2600)) {
        openDetail(curIdx, Screen::START, false);
        break;
      }
      renderLevelUp();
      break;
    }

    case Screen::DEX: {
      int list[ROSTER_COUNT];
      int listN = buildDexCaughtList(list);
      int totalPages = max(1, (listN + 3) / 4);
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        goStart();
        triggerBuzz(85, 30);
        sfx.playUiBack();
        break;
      }
      if ((M5.BtnA.wasPressed() || tapLeftBtn || swipeDir == -1) && totalPages > 1) {
        dexPage = (dexPage + 1) % totalPages;
        dexHintText = nullptr;
        triggerBuzz(85, 30);
        sfx.playUiPage();
        break;
      }
      if (swipeDir == 1 && totalPages > 1) {
        dexPage = (dexPage + totalPages - 1) % totalPages;
        dexHintText = nullptr;
        triggerBuzz(85, 30);
        sfx.playUiPage();
        break;
      }
      if (shortTap) {
        if (listN == 0) {
          if (inCircle(tapX, tapY, CX, 214, 58)) {
            const char* h = pickRandomUncaughtHint();
            if (h) {
              dexHintText = h;
              dexHintUntilMs = now + 2400;
              triggerBuzz(80, 30);
              sfx.playUiPage();
            }
          }
        } else {
          const int gx[4] = {152, 316, 152, 316};
          const int gy[4] = {178, 178, 308, 308};
          for (int slot = 0; slot < 4; slot++) {
            int pos = dexPage * 4 + slot;
            if (pos >= listN) continue;
            int idx = list[pos];
            if (abs(tapX - gx[slot]) < 68 && abs(tapY - gy[slot]) < 64) {
              openDetail(idx, Screen::DEX, true);
              break;
            }
          }
        }
      }
      renderDex();
      break;
    }

    case Screen::BATTLE: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        curScreen = Screen::DETAIL;
        triggerBuzz(85, 30);
        sfx.playUiBack();
        break;
      }
      if (battlePhase == BattlePhase::P1_READY) {
        if (M5.BtnA.wasPressed() || tapLeftBtn) {
          coopMode = !coopMode;
          triggerBuzz(85, 30);
          sfx.playUiToggle(coopMode);
        } else if (shortTap) {
          battleP1Score = calcCharBonus(battleP1Idx);
          battleTimerMs = now;
          battleFeverCued = false;
          battlePhase = BattlePhase::P1_SHAKE;
          sfx.play("/sfx/battle_go.wav");
          triggerBuzz(160, 80);
        }
      } else if (battlePhase == BattlePhase::P1_SHAKE) {
        uint32_t el = now - battleTimerMs;
        bool fever = (records[battleP1Idx].level >= MAX_LEVEL && el >= 2000);
        if (fever && !battleFeverCued) {
          battleFeverCued = true;
          sfx.playFeverCue();
          triggerHeartbeatBuzz(150, 45, 45, 220, 65);
        }
        if (detectBigSwing(0.85f, 130)) {
          int pts = fever ? 2 : 1;
          battleP1Score += pts;
          triggerBuzz(pts > 1 ? 210 : 150, 45);
          sfx.playBattlePop(battleP1Score, fever);
        }
        if (el >= 3000) {
          battlePhase = BattlePhase::P2_READY;
          triggerBuzz(200, 120);
          sfx.play("/sfx/shake.wav");
        }
      } else if (battlePhase == BattlePhase::P2_READY) {
        if (M5.BtnA.wasPressed() || tapLeftBtn) {
          battleP2Score = calcCharBonus(battleP2Idx);
          battleTimerMs = now;
          battleFeverCued = false;
          battlePhase = BattlePhase::P2_SHAKE;
          sfx.play("/sfx/battle_go.wav");
          triggerBuzz(160, 80);
        } else if (shortTap) {
          battleP2Idx = (battleP2Idx + 1) % ROSTER_COUNT;
          if (battleP2Idx == battleP1Idx) battleP2Idx = (battleP2Idx + 1) % ROSTER_COUNT;
          triggerBuzz(80, 30);
          sfx.playUiPage();
        }
      } else if (battlePhase == BattlePhase::P2_SHAKE) {
        uint32_t el = now - battleTimerMs;
        bool fever = (records[battleP2Idx].level >= MAX_LEVEL && el >= 2000);
        if (fever && !battleFeverCued) {
          battleFeverCued = true;
          sfx.playFeverCue();
          triggerHeartbeatBuzz(150, 45, 45, 220, 65);
        }
        if (detectBigSwing(0.85f, 130)) {
          int pts = fever ? 2 : 1;
          battleP2Score += pts;
          triggerBuzz(pts > 1 ? 210 : 150, 45);
          sfx.playBattlePop(battleP2Score, fever);
        }
        if (el >= 3000) {
          battlePhase = BattlePhase::RESULT;
          if (coopMode) {
            uint16_t total = (uint16_t)(battleP1Score + battleP2Score);
            if (total > coopBest) {
              coopBest = total;
              saveCoopBest();
              battleNewRecord = true;
            }
          }
          if (mCoop < GOAL_COOP) {
            mCoop++;
            saveMissions();
            checkStampCompletion();
          }
          triggerHapticCatchTriumph();
          sfx.play("/sfx/win.wav");
        }
      } else {
        if (M5.BtnA.wasPressed() || shortTap) {
          startMiniBattle(battleP1Idx);
        }
      }
      renderBattle();
      break;
    }

    case Screen::TRAIN: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        curScreen = Screen::DETAIL;
        triggerBuzz(85, 30);
        break;
      }
      if (trainDone) {
        if (M5.BtnA.wasPressed() || shortTap) {
          startTraining();
          break;
        }
      } else {
        bool inFb = (trainFeedbackUntilMs != 0 && (int32_t)(trainFeedbackUntilMs - now) > 0);
        if (!inFb) {
          if (trainFeedbackUntilMs != 0) {
            trainFeedbackUntilMs = 0;
            trainRound++;
            if (trainRound >= 5) {
              trainDone = true;
              if (trainScore > trainBest) {
                trainBest = (uint16_t)trainScore;
                saveTrainBest();
              }
              if (mCoop < GOAL_COOP) {
                mCoop++;
                saveMissions();
                checkStampCompletion();
              }
              triggerBuzz(210, 160);
              sfx.play("/sfx/win.wav");
            } else {
              trainTarget = (TrainDir)(esp_random() % 3);
            }
          } else {
            int res = detectTrainingSwing(trainTarget);
            if (res > 0) {
              trainLastExact = (res == 2);
              trainScore += trainLastExact ? 10 : 5;
              trainFeedbackUntilMs = now + 650;
              triggerBuzz(trainLastExact ? 200 : 120, 80);
              sfx.play(trainLastExact ? "/sfx/heart.wav" : "/sfx/shake.wav");
            }
          }
        }
      }
      renderTrain();
      break;
    }

    case Screen::SETTINGS: {
      if (M5.BtnB.wasPressed() || tapRightBtn) {
        triggerBuzz(85, 30);
        sfx.playUiBack();
        goStart();
        break;
      }
      if (M5.BtnA.wasPressed() || tapLeftBtn) {
        settingsPage = (settingsPage == 0) ? 1 : 0;
        triggerBuzz(85, 30);
        sfx.playUiPage();
        break;
      }
      if (shortTap && tapX >= 56 && tapX <= 412) {
        const int rowY[4] = {164, 214, 264, 314};
        int hitRow = -1;
        for (int r = 0; r < 4; r++) {
          if (abs(tapY - rowY[r]) <= 23) {
            hitRow = r;
            break;
          }
        }
        if (settingsPage == 1 && tapY >= 350 && tapY <= 404 && tapX >= 104 && tapX <= 364) {
          resetEnterMs = now;
          resetReleasedFirst = true;
          resetBothStartMs = 0;
          resetFromDebug = true;
          triggerBuzz(140, 60);
          sfx.playUiBack();
          curScreen = Screen::RESET_CONFIRM;
          break;
        }
        if (hitRow >= 0) {
          if (settingsPage == 0) {
            if (hitRow == 0) {
              volLevel = (volLevel == 0) ? 3 : (volLevel - 1);
              sfx.setVolumeLevel(volLevel);
              prefs.putUChar("vol", volLevel);
              triggerBuzz(volLevel == 0 ? 140 : 85, volLevel == 0 ? 60 : 30);
              if (volLevel > 0) sfx.play("/sfx/vol.wav");
            } else if (hitRow == 1) {
              vibEnabled = !vibEnabled;
              prefs.putBool("vib", vibEnabled);
              if (!vibEnabled) {
                stopHaptics();
              } else {
                triggerBuzz(110, 45);
              }
              sfx.playUiToggle(vibEnabled);
            } else if (hitRow == 2) {
              restEnabled = !restEnabled;
              prefs.putBool("restOn", restEnabled);
              activePlayMs = 0;
              triggerBuzz(85, 30);
              sfx.playUiToggle(restEnabled);
            } else if (hitRow == 3) {
              settingsPage = 1;
              triggerBuzz(85, 30);
              sfx.playUiPage();
            }
          } else {
            if (hitRow == 0) {
              dbgFastScan = !dbgFastScan;
              prefs.putBool("dbgFast", dbgFastScan);
              triggerBuzz(85, 30);
              sfx.playUiToggle(dbgFastScan);
            } else if (hitRow == 1) {
              dbgAlwaysFind = !dbgAlwaysFind;
              prefs.putBool("dbgFind", dbgAlwaysFind);
              triggerBuzz(85, 30);
              sfx.playUiToggle(dbgAlwaysFind);
            } else if (hitRow == 2) {
              dbgForceGold = !dbgForceGold;
              prefs.putBool("dbgGold", dbgForceGold);
              triggerBuzz(85, 30);
              sfx.playUiToggle(dbgForceGold);
            } else if (hitRow == 3) {
              dbgHighLevel = !dbgHighLevel;
              prefs.putBool("dbgHiLv", dbgHighLevel);
              triggerBuzz(85, 30);
              sfx.playUiToggle(dbgHighLevel);
            }
          }
        }
      }
      renderSettings();
      break;
    }

    case Screen::REST: {
      if (shortTap || M5.BtnA.wasPressed() || M5.BtnB.wasPressed()) {
        activePlayMs = 0;
        goStart();
        triggerBuzz(80, 30);
        break;
      }
      renderRest();
      break;
    }

    case Screen::RESET_CONFIRM: {
      if (resetFromDebug) {
        if (M5.BtnB.wasPressed() || tapRightBtn || (now - resetEnterMs > 20000)) {
          curScreen = Screen::SETTINGS;
          triggerBuzz(80, 30);
          break;
        }
        bool tapConfirm = (shortTap && tapX >= 114 && tapX <= 354 && tapY >= 296 && tapY <= 364);
        if (M5.BtnA.wasPressed() || tapLeftBtn || tapConfirm) {
          clearAllRecords();
          triggerBuzz(240, 220);
          sfx.play("/sfx/spin.wav");
          goStart();
          break;
        }
        if (shortTap) {
          curScreen = Screen::SETTINGS;
          triggerBuzz(80, 30);
          break;
        }
      } else {
        if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) {
          resetReleasedFirst = true;
        }
        if (shortTap || tapRightBtn || (now - resetEnterMs > 20000)) {
          goStart();
          break;
        }
        if (resetReleasedFirst) {
          if (M5.BtnA.isPressed() && M5.BtnB.isPressed()) {
            if (resetBothStartMs == 0) resetBothStartMs = now;
            if (now - resetBothStartMs >= 1000) {
              clearAllRecords();
              triggerBuzz(240, 220);
              sfx.play("/sfx/spin.wav");
              goStart();
              break;
            }
          } else {
            resetBothStartMs = 0;
            if (M5.BtnB.wasReleased()) {
              goStart();
              break;
            }
          }
        }
      }
      renderResetConfirm();
      break;
    }
  }

  delay(16);
}
