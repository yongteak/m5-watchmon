#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../src/game_logic.h"

using namespace game_logic;

static int testsPassed = 0;

#define RUN_TEST(fn)                     \
  do {                                   \
    fn();                                \
    testsPassed++;                       \
    printf("[PASS] %s\n", #fn);          \
  } while (0)

static void test_migration_append_only_expansion() {
  // Simulate an older save with 12 species expanding into ROSTER_COUNT (24)
  CaughtRecord old12[12];
  memset(old12, 0, sizeof(old12));
  old12[3].caught = 1;
  old12[3].level = 4;
  old12[3].hearts = 3;
  old12[3].statPower = 9;
  old12[11].caught = 1;
  old12[11].golden = 1;
  old12[11].level = 2;

  CaughtRecord migrated[ROSTER_COUNT];
  int copied = migrateRecordBuffer(reinterpret_cast<const uint8_t*>(old12),
                                   sizeof(old12), migrated, ROSTER_COUNT);
  assert(copied == 12);
  assert(migrated[3].caught == 1 && migrated[3].level == 4 && migrated[3].hearts == 3);
  assert(migrated[11].caught == 1 && migrated[11].golden == 1 && migrated[11].level == 2);
  for (int i = 12; i < ROSTER_COUNT; i++) {
    assert(migrated[i].caught == 0 && migrated[i].level == 0);
  }
}

static void test_migration_future_growth_and_truncation() {
  // Simulate growth from ROSTER_COUNT (24) -> 48 species (preserves all 24 existing species!)
  CaughtRecord cur24[ROSTER_COUNT];
  memset(cur24, 0, sizeof(cur24));
  cur24[4].caught = 1;
  cur24[4].level = 3;
  cur24[ROSTER_COUNT - 1].caught = 1;
  cur24[ROSTER_COUNT - 1].level = 5;
  cur24[ROSTER_COUNT - 1].count = 7;

  CaughtRecord migrated48[48];
  int copied = migrateRecordBuffer(reinterpret_cast<const uint8_t*>(cur24),
                                   sizeof(cur24), migrated48, 48);
  assert(copied == ROSTER_COUNT);
  assert(migrated48[4].caught == 1 && migrated48[4].level == 3);
  assert(migrated48[ROSTER_COUNT - 1].caught == 1 && migrated48[ROSTER_COUNT - 1].level == 5);
  assert(migrated48[ROSTER_COUNT].caught == 0 && migrated48[47].caught == 0);

  // Reject corrupt byte length (not multiple of sizeof(CaughtRecord))
  uint8_t corrupt[13] = {1, 2, 3};
  assert(migrateRecordBuffer(corrupt, sizeof(corrupt), migrated48, 48) == -1);
  assert(migrated48[0].caught == 0);
}

static void test_wild_level_transitions() {
  assert(calcWildLevel(false, 0, false, 10) == 1);
  assert(calcWildLevel(false, 0, true, 10) == 2);
  // Already caught Lv1: 0..69 -> +1, 70..84 -> +2, 85..99 -> same
  assert(calcWildLevel(true, 1, false, 0) == 2);
  assert(calcWildLevel(true, 1, false, 69) == 2);
  assert(calcWildLevel(true, 1, false, 70) == 3);
  assert(calcWildLevel(true, 1, false, 84) == 3);
  assert(calcWildLevel(true, 1, false, 85) == 1);
  assert(calcWildLevel(true, 1, false, 99) == 1);
  // Capped at MAX_LEVEL (5)
  assert(calcWildLevel(true, 4, false, 75) == 5);
  assert(calcWildLevel(true, 5, false, 10) == 5);
  assert(calcWildLevel(true, 3, true, 99) == 5);
}

static void test_high_water_mark_catch_record() {
  CaughtRecord rec{};
  // First catch Lv1
  auto o1 = applyCatchRecord(rec, 1, false, 6, 7, 8, 9);
  assert(o1.wasNew && !o1.leveledUp && rec.level == 1 && rec.hearts == 1 && rec.count == 1);

  // Catch higher wild Lv3 -> level upgrades and stats keep max
  auto o2 = applyCatchRecord(rec, 3, false, 5, 8, 7, 9);
  assert(!o2.wasNew && o2.leveledUp && o2.oldLevel == 1 && o2.newLevel == 3);
  assert(rec.level == 3 && rec.statPower == 6 && rec.statSpeed == 9 && rec.count == 2);

  // Catch lower/same Lv2 -> MUST NEVER downgrade Lv3 or lower stats!
  auto o3 = applyCatchRecord(rec, 2, false, 3, 3, 10, 4);
  assert(!o3.wasNew && !o3.leveledUp && o3.statUp);
  assert(rec.level == 3 && rec.statPower == 6 && rec.statSpeed == 9 && rec.statFunny == 10 && rec.statVoice == 9);
}

static void test_escape_chance_and_one_escape_pity() {
  // Base escape rates (CDAM v1.0)
  assert(calcEscapeChance(1, false, 6, 1, 0, false, 0, 0) == 26);
  assert(calcEscapeChance(2, false, 6, 1, 0, false, 0, 0) == 34);
  assert(calcEscapeChance(3, false, 6, 1, 0, false, 0, 0) == 42);
  assert(calcEscapeChance(3, true, 6, 1, 0, false, 0, 0) == 46);
  // Fast + Lv3 Boss adds +8 -> clamped at 52
  assert(calcEscapeChance(3, true, 9, 4, 0, false, 0, 0) == 52);
  // Super hits & strong partner lower escape rate down to floor 15
  assert(calcEscapeChance(1, false, 5, 1, 5, true, 5, 3) == 15);
  // 1-escape pity guarantee!
  assert(!shouldGuaranteeCatch(false, 0));
  assert(shouldGuaranteeCatch(false, 1));
  assert(shouldGuaranteeCatch(true, 0));
}

static void test_energy_and_bonuses() {
  // Axiom C1: Monotonic in Power, Rarity, Level
  float eStar1 = calcTargetEnergy(5, 1, 1, false, false);  // 95 + 60 = 155
  float eStar2 = calcTargetEnergy(7, 2, 1, false, false);  // 95 + 84 + 22 = 201
  float eStar3 = calcTargetEnergy(9, 3, 1, false, false);  // 95 + 108 + 44 = 247
  float eLv4   = calcTargetEnergy(9, 3, 4, false, false);  // 247 + 72 = 319
  assert(fabsf(eStar1 - 155.0f) < 0.01f);
  assert(eStar1 < eStar2 && eStar2 < eStar3 && eStar3 < eLv4);

  // Axiom C2: Boss Dominance (>= 1.85x normal with same stats & level)
  float eBoss1 = calcTargetEnergy(9, 3, 1, true, false);   // 247 * 1.9 = 469
  float eBoss5 = calcTargetEnergy(10, 3, 5, true, false);  // clamped at 660
  assert(eBoss1 >= eStar3 * 1.85f && eBoss1 >= 460.0f);
  assert(eBoss5 <= 660.0f && eBoss5 > eBoss1);  // Axiom C6 upper bound

  // Friendly discount = x0.80
  assert(fabsf(calcTargetEnergy(5, 1, 1, false, true) - 124.0f) < 0.05f);
  // Partner Lv5 + ♥3 + Revenge buff = 1.0 + 0.20 + 0.05 + 0.20 = 1.45
  assert(fabsf(calcPowerMultiplier(true, 5, 3, true) - 1.45f) < 0.001f);
  // Battle bonus: P=8, S=8 -> 16/4=4, Lv3=+2, ♥2=+2, ♥3=+4
  assert(calcCharBonusPure(8, 8, 8, 8, 1, 1) == 4);
  assert(calcCharBonusPure(8, 8, 8, 8, 3, 2) == 8);
  assert(calcCharBonusPure(8, 8, 8, 8, 5, 3) == 10);

  // Axiom C3 & C4: Speed/Level monotonic drain + Boss Phase-2 escalation
  float dSlow   = calcEncounterDecayPerSec(4, 1, false, false);
  float dFast   = calcEncounterDecayPerSec(9, 3, false, false);
  float dBossP1 = calcEncounterDecayPerSec(8, 1, true, false);
  float dBossP2 = calcEncounterDecayPerSec(8, 1, true, true);
  assert(dSlow > 20.0f && dFast > dSlow);
  assert(dBossP2 > dBossP1);
  assert(fabsf(stepEncounterDecay(50.0f, 25.0f, 1.0f) - 25.0f) < 0.01f);
  assert(stepEncounterDecay(10.0f, 25.0f, 1.0f) == 0.0f);
  assert(!shouldEscapeFromInactivity(true, 15.0f, 2000));
  assert(shouldEscapeFromInactivity(true, 0.0f, 2000));
  assert(!shouldEscapeFromInactivity(false, 0.0f, 3000));
  assert(shouldEscapeFromInactivity(false, 0.0f, 7000));
}

static void test_training_direction_strict() {
  assert(isExactTrainingDirection(0, -1.2f, 0.2f, 0.1f));   // LEFT
  assert(!isExactTrainingDirection(0, 1.2f, 0.2f, 0.1f));   // wrong sign
  assert(isExactTrainingDirection(1, 1.1f, -0.3f, 0.0f));   // RIGHT
  assert(isExactTrainingDirection(2, 0.2f, 1.1f, 0.0f));    // UP (vertical dominant)
  assert(!isExactTrainingDirection(2, 1.2f, 0.2f, 1.5f));   // Z alone no longer bypasses UP!
}

static void test_roster_integrity() {
  assert(ROSTER_COUNT == 24);
  int regular = 0, boss = 0;
  int r1 = 0, r2 = 0, r3 = 0;
  for (int i = 0; i < ROSTER_COUNT; i++) {
    if (ROSTER[i].isBoss) {
      boss++;
    } else {
      regular++;
      if (ROSTER[i].rarity == 1) r1++;
      else if (ROSTER[i].rarity == 2) r2++;
      else r3++;
    }
  }
  assert(regular == 20 && boss == 4);
  assert(r1 == 8 && r2 == 8 && r3 == 4);
}

static void test_radar_axioms_bounds_and_passive() {
  // Axiom 1: 1% <= P <= 90% ALWAYS (never 100%, even with huge shake + misses)
  assert(calcRadarFindProb(0.0f, 0.0f, 1.0f, 0.0f, 0, 62, 0) == 1);
  assert(calcRadarFindProb(1.0f, 500.0f, 1.0f, 0.0f, 0, 62, 10) == 90);
  assert(calcRadarFindProb(1.0f, 500.0f, 1.0f, 0.0f, 0, 62, 0) <= 90);

  // Axiom 2: Passive (E == 0) is ALWAYS <= 30% (miss probability >= 70%), even with misses!
  int pPassiveMax = calcRadarFindProb(1.0f, 0.0f, 1.0f, 0.0f, 0, 62, 5);
  assert(pPassiveMax >= 1 && pPassiveMax <= 30);
  // Slow drift over time: t=0 -> 1%, t=0.5 -> mid, t=1.0 -> <= 30%
  int pT0 = calcRadarFindProb(0.0f, 0.0f, 1.0f, 0.0f, 0, 62, 0);
  int pT5 = calcRadarFindProb(0.5f, 0.0f, 1.0f, 0.0f, 0, 62, 0);
  int pT1 = calcRadarFindProb(1.0f, 0.0f, 1.0f, 0.0f, 0, 62, 0);
  assert(pT0 == 1 && pT0 < pT5 && pT5 < pT1 && pT1 <= 30);

  // Resting tremor deadzone produces zero energy
  assert(radarShakeDeltaToEnergy(0.20f) == 0.0f);
  assert(radarShakeDeltaToEnergy(0.82f) > 0.45f);
}

static void test_radar_axioms_shake_spam_found_progression() {
  // Axiom 3: Strictly increasing & concave (diminishing returns) in shake energy E
  float e0 = calcRadarFindProbRaw(1.0f, 0.0f, 1.0f, 0.0f, 0, 62, 0);
  float e5 = calcRadarFindProbRaw(1.0f, 5.0f, 1.0f, 0.0f, 0, 62, 0);
  float e10 = calcRadarFindProbRaw(1.0f, 10.0f, 1.0f, 0.0f, 0, 62, 0);
  float e20 = calcRadarFindProbRaw(1.0f, 20.0f, 1.0f, 0.0f, 0, 62, 0);
  assert(e0 < e5 && e5 < e10 && e10 < e20);
  assert((e5 - e0) > (e10 - e5));  // concave diminishing returns!

  // Axiom 4: Anti-spam fatigue strictly lowers probability (even with strong shaking!)
  float fresh = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 0.0f, 10, 62, 0);
  float spam2 = calcRadarFindProbRaw(1.0f, 18.0f, 2.0f, 0.0f, 10, 62, 0);
  float spam4 = calcRadarFindProbRaw(1.0f, 18.0f, 4.0f, 0.0f, 10, 62, 0);
  assert(fresh > spam2 && spam2 > spam4);
  // Waiting 5 minutes decays spam heat back near 0
  float cooledSpam = advanceSpamHeatOnStart(4.0f, 300.0f);
  assert(cooledSpam < 1.05f);

  // Axiom 5: Post-find cooldown lowers probability right after finding a character
  float beforeFind = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 0.0f, 10, 62, 0);
  float afterFind1 = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 1.0f, 10, 62, 0);
  float afterFind2 = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 2.0f, 10, 62, 0);
  assert(beforeFind > afterFind1 && afterFind1 > afterFind2);
  // Miss cools foundHeat by half
  assert(fabsf(updateFoundHeatOnResult(2.0f, false) - 1.0f) < 0.01f);

  // Axiom 6: Collection progression damping — more caught species makes finding harder
  float c0  = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 0.0f, 0, 62, 0);
  float c30 = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 0.0f, 30, 62, 0);
  float c60 = calcRadarFindProbRaw(1.0f, 18.0f, 1.0f, 0.0f, 60, 62, 0);
  assert(c0 > c30 && c30 > c60);
}

int main() {
  RUN_TEST(test_migration_append_only_expansion);
  RUN_TEST(test_migration_future_growth_and_truncation);
  RUN_TEST(test_wild_level_transitions);
  RUN_TEST(test_high_water_mark_catch_record);
  RUN_TEST(test_escape_chance_and_one_escape_pity);
  RUN_TEST(test_energy_and_bonuses);
  RUN_TEST(test_training_direction_strict);
  RUN_TEST(test_roster_integrity);
  RUN_TEST(test_radar_axioms_bounds_and_passive);
  RUN_TEST(test_radar_axioms_shake_spam_found_progression);
  printf("\nAll %d unit tests passed!\n", testsPassed);
  return 0;
}
