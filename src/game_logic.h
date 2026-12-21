#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "roster.h"

namespace game_logic {

// Length-agnostic, append-only save migration for CaughtRecord arrays.
// Copies min(savedCount, dstCount) records without wiping existing data when ROSTER_COUNT grows.
// Returns number of migrated records, or -1 if byte length is invalid (0 or not a multiple of record size).
inline int migrateRecordBuffer(const uint8_t* srcBytes, size_t srcByteLen,
                               CaughtRecord* dst, int dstCount) {
  if (!dst || dstCount <= 0) return -1;
  memset(dst, 0, sizeof(CaughtRecord) * (size_t)dstCount);
  if (!srcBytes || srcByteLen == 0 || (srcByteLen % sizeof(CaughtRecord) != 0)) {
    return -1;
  }
  int savedCount = (int)(srcByteLen / sizeof(CaughtRecord));
  int copyCount = (savedCount < dstCount) ? savedCount : dstCount;
  memcpy(dst, srcBytes, sizeof(CaughtRecord) * (size_t)copyCount);
  for (int i = 0; i < copyCount; i++) {
    if (dst[i].caught && dst[i].level == 0) dst[i].level = 1;
    if (dst[i].level > MAX_LEVEL) dst[i].level = MAX_LEVEL;
  }
  return copyCount;
}

// ============================================================================
// Stat-Driven Capture Difficulty Axiom Model (CDAM v1.0) — Axioms C1..C6
// ============================================================================
static constexpr float CAPTURE_BOSS_MIN_ENERGY = 460.0f;
static constexpr float CAPTURE_BOSS_MAX_ENERGY = 660.0f;  // Axiom C6: completable by 6-8yo
static constexpr float CAPTURE_BOSS_MULT = 1.90f;         // Axiom C2: Boss >= 1.85x Normal

// Target Vibe Energy: scales monotonically with basePower, rarity, wildLevel, and Boss multiplier!
inline float calcTargetEnergy(uint8_t basePower, uint8_t rarity, uint8_t wildLevel,
                              bool isBossEvent, bool friendlyDiscount) {
  uint8_t lv = (wildLevel < 1) ? 1 : (wildLevel > MAX_LEVEL ? MAX_LEVEL : wildLevel);
  uint8_t r = (rarity < 1) ? 1 : (rarity > 3 ? 3 : rarity);
  uint8_t effR = isBossEvent ? 3 : r;
  float normalE = 95.0f + (float)basePower * 12.0f + (float)(effR - 1) * 22.0f + (float)(lv - 1) * 24.0f;
  if (isBossEvent) {
    float bossE = roundf(normalE * CAPTURE_BOSS_MULT);
    if (bossE < CAPTURE_BOSS_MIN_ENERGY) bossE = CAPTURE_BOSS_MIN_ENERGY;
    if (bossE > CAPTURE_BOSS_MAX_ENERGY) bossE = CAPTURE_BOSS_MAX_ENERGY;
    return bossE;
  }
  if (friendlyDiscount) {
    normalE *= 0.80f;
  }
  return normalE;
}

// Encounter energy drain rate (energy/sec) when player stops shaking for >1.0s.
// Axiom C3 (speed/level monotonic) & Axiom C4 (Boss Phase-2 escalation after 50% handoff).
inline float calcEncounterDecayPerSec(uint8_t baseSpeed, uint8_t wildLevel,
                                      bool isBossEvent, bool bossPhase2 = false) {
  uint8_t lv = (wildLevel < 1) ? 1 : (wildLevel > MAX_LEVEL ? MAX_LEVEL : wildLevel);
  float bossAdd = isBossEvent ? (bossPhase2 ? 22.0f : 10.0f) : 0.0f;
  return 14.0f + (float)baseSpeed * 2.6f + (float)(lv - 1) * 3.5f + bossAdd;
}

inline float stepEncounterDecay(float curEnergy, float drainPerSec, float dtSec) {
  if (curEnergy <= 0.0f || drainPerSec <= 0.0f || dtSec <= 0.0f) return (curEnergy < 0.0f ? 0.0f : curEnergy);
  float next = curEnergy - drainPerSec * dtSec;
  return (next < 0.0f) ? 0.0f : next;
}

inline bool shouldEscapeFromInactivity(bool hadAction, float curEnergy, uint32_t idleMs) {
  if (hadAction && curEnergy <= 0.0f) return true;
  if (!hadAction && idleMs >= 7000) return true;
  return false;
}

// Partner cheer multiplier (+5% per level above Lv1, +5% at ♥3, +20% revenge buff after escape).
inline float calcPowerMultiplier(bool hasPartner, uint8_t partnerLevel,
                                 uint8_t partnerHearts, bool escapeRevengeBuff) {
  float mult = 1.0f;
  if (hasPartner) {
    int lv = (partnerLevel < 1) ? 1 : (int)partnerLevel;
    mult += (float)(lv - 1) * 0.05f;
    if (partnerHearts >= 3) mult += 0.05f;
  }
  if (escapeRevengeBuff) {
    mult += 0.20f;
  }
  return mult;
}

// Escape probability (15%..52%) scaled by rarity, boss, speed, wild level, super hits, and home partner.
inline int calcEscapeChance(uint8_t rarity, bool isBossEvent, uint8_t baseSpeed,
                            uint8_t wildLevel, int superHits,
                            bool hasPartner, uint8_t partnerLevel, uint8_t partnerHearts) {
  int esc = (rarity == 1) ? 26 : (rarity == 2) ? 34 : 42;
  if (isBossEvent) esc = 46;
  if (baseSpeed >= 8) esc += 4;
  if (wildLevel >= 3) esc += 4;
  int hitCap = isBossEvent ? 18 : 14;
  int hitBonus = superHits * 4;
  if (hitBonus > hitCap) hitBonus = hitCap;
  esc -= hitBonus;
  if (hasPartner) {
    int pBonus = (int)partnerLevel + (int)partnerHearts;
    if (pBonus > 8) pBonus = 8;
    esc -= pBonus;
  }
  if (esc < 15) esc = 15;
  if (esc > 52) esc = 52;
  return esc;
}

// 1-escape pity: after 1 escape (escapeStreak >= 1), next encounter is guaranteed to succeed!
inline bool shouldGuaranteeCatch(bool dbgAlwaysFind, uint8_t escapeStreak) {
  return dbgAlwaysFind || (escapeStreak >= 1);
}

// Wild encounter level transition: uncaught=Lv1 (or Lv2 in dbg), caught=+1Lv(70%)/+2Lv(15%)/same(15%).
inline uint8_t calcWildLevel(bool isCaught, uint8_t curLevel, bool dbgHighLevel, uint32_t roll100) {
  if (!isCaught) {
    return dbgHighLevel ? 2 : 1;
  }
  uint8_t lv = (curLevel < 1) ? 1 : curLevel;
  if (lv >= MAX_LEVEL) return MAX_LEVEL;
  if (dbgHighLevel) {
    uint8_t next = (uint8_t)(lv + 2);
    return (next > MAX_LEVEL) ? MAX_LEVEL : next;
  }
  uint32_t r = roll100 % 100;
  if (r < 70) {
    uint8_t next = (uint8_t)(lv + 1);
    return (next > MAX_LEVEL) ? MAX_LEVEL : next;
  }
  if (r < 85) {
    uint8_t next = (uint8_t)(lv + 2);
    return (next > MAX_LEVEL) ? MAX_LEVEL : next;
  }
  return lv;
}

struct CatchOutcome {
  bool wasNew;
  bool leveledUp;
  bool statUp;
  uint8_t oldLevel;
  uint8_t newLevel;
};

// High-water-mark record updater: never downgrades level or stats!
inline CatchOutcome applyCatchRecord(CaughtRecord& rec, uint8_t wildLevel, bool markGolden,
                                     uint8_t rollP, uint8_t rollS, uint8_t rollF, uint8_t rollV) {
  CatchOutcome out{};
  out.wasNew = (rec.caught == 0);
  out.oldLevel = out.wasNew ? 0 : (rec.level < 1 ? 1 : rec.level);

  uint8_t wLv = (wildLevel < 1) ? 1 : (wildLevel > MAX_LEVEL ? MAX_LEVEL : wildLevel);
  rec.caught = 1;
  if (markGolden) rec.golden = 1;
  if (rec.count < 65535) rec.count++;

  if (out.wasNew) {
    rec.level = wLv;
    rec.hearts = 1;
    rec.shards = 0;
    rec.statPower = rollP;
    rec.statSpeed = rollS;
    rec.statFunny = rollF;
    rec.statVoice = rollV;
    out.leveledUp = false;
    out.statUp = false;
  } else {
    out.leveledUp = (wLv > out.oldLevel);
    if (out.leveledUp) {
      rec.level = wLv;
      if (rollP < 10) rollP++;
      if (rollS < 10) rollS++;
    }
    out.statUp = (rollP > rec.statPower || rollS > rec.statSpeed ||
                  rollF > rec.statFunny || rollV > rec.statVoice);
    if (rollP > rec.statPower) rec.statPower = rollP;
    if (rollS > rec.statSpeed) rec.statSpeed = rollS;
    if (rollF > rec.statFunny) rec.statFunny = rollF;
    if (rollV > rec.statVoice) rec.statVoice = rollV;
  }
  out.newLevel = rec.level;
  return out;
}

// Coop/Battle character bonus: floor((P+S)/4) + (Lv>=3 ? 2 : 0) + (♥3 ? 4 : ♥2 ? 2 : 0)
inline int calcCharBonusPure(uint8_t statPower, uint8_t statSpeed,
                             uint8_t basePower, uint8_t baseSpeed,
                             uint8_t level, uint8_t hearts) {
  int p = statPower ? statPower : basePower;
  int s = statSpeed ? statSpeed : baseSpeed;
  int lvBonus = (level >= 3) ? 2 : 0;
  int heartBonus = (hearts >= 3) ? 4 : ((hearts >= 2) ? 2 : 0);
  return ((p + s) / 4) + lvBonus + heartBonus;
}

// Strict axis match for Lv4+ Directional Training (target: 0=LEFT, 1=RIGHT, 2=UP).
// Removes overly loose |daz|>0.9 bypass; requires dominant axis magnitude > 0.65g.
inline bool isExactTrainingDirection(uint8_t targetDir, float dax, float day, float daz) {
  (void)daz;
  float ax = fabsf(dax);
  float ay = fabsf(day);
  if (targetDir == 0) return (ax > ay) && (dax < -0.65f);       // LEFT
  if (targetDir == 1) return (ax > ay) && (dax > 0.65f);        // RIGHT
  if (targetDir == 2) return (ay > ax) && (ay > 0.65f);         // UP (vertical dominant)
  return false;
}

// ============================================================================
// Active Radar Discovery Model (ARDM v1.0) — Formal Axioms A1..A6
// ============================================================================
static constexpr int RADAR_MIN_PROB = 1;
static constexpr int RADAR_PASSIVE_MAX_PROB = 30;  // Axiom 2: miss >= 70% if passive
static constexpr int RADAR_MAX_PROB = 90;          // Axiom 1: never 100% in normal play
static constexpr float RADAR_SPAM_TAU_SEC = 60.0f;
static constexpr float RADAR_FOUND_TAU_SEC = 150.0f;
static constexpr float RADAR_SHAKE_DEADZONE_G = 0.32f;
static constexpr float RADAR_SHAKE_SAT_K = 7.5f;

// Exponential heat decay: H(t+dt) = H(t) * exp(-dt / tau)
inline float decayRadarHeat(float heat, float dtSec, float tauSec) {
  if (heat <= 0.0f || tauSec <= 0.0f) return 0.0f;
  if (dtSec <= 0.0f) return heat;
  float d = heat * expf(-dtSec / tauSec);
  return (d < 0.001f) ? 0.0f : d;
}

// Deadzone-filtered shake energy increment per IMU sample (resting tremor -> 0)
inline float radarShakeDeltaToEnergy(float accelDeltaG) {
  if (accelDeltaG <= RADAR_SHAKE_DEADZONE_G) return 0.0f;
  float eff = accelDeltaG - RADAR_SHAKE_DEADZONE_G;
  // Cap per-sample spike so one freak impact cannot max out the radar instantly
  return (eff > 1.8f) ? 1.8f : eff;
}

// Update Spam Heat on scan start: H_s' = decay(H_s, dt, 60s) + 1.0 (excess load h_s = max(0, H_s' - 1))
inline float advanceSpamHeatOnStart(float prevSpamHeat, float dtSec) {
  float next = decayRadarHeat(prevSpamHeat, dtSec, RADAR_SPAM_TAU_SEC) + 1.0f;
  return (next > 8.0f) ? 8.0f : next;
}

// Update Post-Find Heat on scan result: +1.0 on find (capped 4.0), x0.5 on miss
inline float updateFoundHeatOnResult(float curFoundHeat, bool found) {
  if (found) {
    float next = curFoundHeat + 1.0f;
    return (next > 4.0f) ? 4.0f : next;
  }
  float cooled = curFoundHeat * 0.5f;
  return (cooled < 0.01f) ? 0.0f : cooled;
}

// Environment damping multipliers (all in (0, 1])
inline float calcSpamMultiplier(float spamHeat) {
  float excess = (spamHeat > 1.0f) ? (spamHeat - 1.0f) : 0.0f;
  float m = 1.0f / (1.0f + 0.30f * excess);
  return (m < 0.40f) ? 0.40f : m;
}

inline float calcFoundCooldownMultiplier(float foundHeat) {
  float hf = (foundHeat > 0.0f) ? foundHeat : 0.0f;
  float m = 1.0f / (1.0f + 0.25f * hf);
  return (m < 0.50f) ? 0.50f : m;
}

inline float calcProgressionMultiplier(int caughtSpecies, int totalSpecies) {
  if (totalSpecies <= 0 || caughtSpecies <= 0) return 1.0f;
  float frac = (float)caughtSpecies / (float)totalSpecies;
  if (frac > 1.0f) frac = 1.0f;
  float m = 1.0f - 0.30f * powf(frac, 0.85f);
  return (m < 0.70f) ? 0.70f : m;
}

inline float calcRadarEnvironment(float spamHeat, float foundHeat,
                                  int caughtSpecies, int totalSpecies) {
  return calcSpamMultiplier(spamHeat) *
         calcFoundCooldownMultiplier(foundHeat) *
         calcProgressionMultiplier(caughtSpecies, totalSpecies);
}

// Exact float probability before integer clamp (for smooth UI & concavity tests)
inline float calcRadarFindProbRaw(float tNorm, float shakeEnergy,
                                  float spamHeat, float foundHeat,
                                  int caughtSpecies, int totalSpecies,
                                  uint8_t missStreak) {
  float t = (tNorm < 0.0f) ? 0.0f : (tNorm > 1.0f ? 1.0f : tNorm);
  float E = (shakeEnergy < 0.0f) ? 0.0f : shakeEnergy;
  float env = calcRadarEnvironment(spamHeat, foundHeat, caughtSpecies, totalSpecies);

  // Passive drift: 1% at t=0 -> at most 28% at t=1 (strictly <= 30%, Axiom 2!)
  float pPassive = 1.0f + 27.0f * powf(t, 1.25f) * (0.35f + 0.65f * env);

  // Active shake boost: concave saturation 62 * env * (1 - exp(-E / K)) (Axiom 3!)
  float pActive = 62.0f * env * (1.0f - expf(-E / RADAR_SHAKE_SAT_K));

  // Bounded miss relief ONLY when actively shaking (never breaks passive <= 30% or cap <= 90%)
  float missMax = (float)((missStreak >= 2) ? 12 : (missStreak * 6));
  float shakeFactor = (E >= 6.0f) ? 1.0f : (E / 6.0f);
  float pMissRelief = missMax * shakeFactor;

  float total = pPassive + pActive + pMissRelief;
  if (total < (float)RADAR_MIN_PROB) total = (float)RADAR_MIN_PROB;
  if (total > (float)RADAR_MAX_PROB) total = (float)RADAR_MAX_PROB;
  return total;
}

inline int calcRadarFindProb(float tNorm, float shakeEnergy,
                             float spamHeat, float foundHeat,
                             int caughtSpecies, int totalSpecies,
                             uint8_t missStreak) {
  int p = (int)lroundf(calcRadarFindProbRaw(tNorm, shakeEnergy, spamHeat, foundHeat,
                                            caughtSpecies, totalSpecies, missStreak));
  if (p < RADAR_MIN_PROB) p = RADAR_MIN_PROB;
  if (p > RADAR_MAX_PROB) p = RADAR_MAX_PROB;
  return p;
}

}  // namespace game_logic
