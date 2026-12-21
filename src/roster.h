#pragma once
#include <stdint.h>

static constexpr int TRAINER_PHOTO_COUNT = 2;
static constexpr uint8_t MAX_LEVEL = 5;

enum class CaptureAction : uint8_t {
  SHAKE = 0,     // Energetic hands-free arm swing (IMU accelerometer)
  DRUM_TAP = 1,  // Rhythmic tap on screen drum (Touch)
  TWIRL = 2,     // Wrist twirl / spin (IMU gyroscope)
};

enum class AccessoryKind : uint8_t {
  CROWN = 0,      // Golden mini crown (Lv4+)
  STAR_HALO = 1,  // Floating star halo (Lv4+)
  RIBBON = 2,     // Cute pink bow ribbon (Lv4+)
  SUNGLASSES = 3, // Cool mini shades (Lv4+)
};

enum class ThemeKind : uint8_t {
  ORIGINAL = 0,
  DINOSAUR = 1,
};

struct BrainrotSpec {
  const char* id;
  const char* name;
  const char* shortName;
  const char* itName;      // English / scientific title (SSOT for pokedex.html)
  const char* tag;
  const char* quote;       // Lv1 quote
  const char* quote2;      // Lv2+ unlocked second quote
  const char* hint;        // Uncaught Dex '?' hint
  uint8_t rarity;          // 1 = ★, 2 = ★★, 3 = ★★★
  bool isBoss;             // true = Dedicated Giant Boss Pool
  ThemeKind theme;
  CaptureAction action;
  AccessoryKind accessory; // Lv4+ unlocked accessory
  uint8_t basePower;       // 힘 (1~10)
  uint8_t baseSpeed;       // 속도 (1~10)
  uint8_t baseFunny;       // 웃김 (1~10)
  uint8_t baseVoice;       // 목소리 (1~10)
  uint32_t accentColor;
};

// Public Open-Source Roster (100% IP-safe Public Domain Prehistoric & Original Creatures)
// Append new custom species ONLY at the end of ROSTER[] to keep NVS saves lossless!
// 0..19  = 20 Public-Domain Prehistoric Dinosaurs
// 20..23 = 4 Giant Prehistoric Bosses (Dedicated Boss Event Pool)
static constexpr BrainrotSpec ROSTER[] = {
  // =========================================================================
  // 0~19: Prehistoric Dinosaurs (20 Public-Domain Species)
  // =========================================================================
  {
    "dino_trex", "티라노사우루스", "티라노", "Tyrannosaurus Rex", "공룡 / 폭군왕",
    "크아앙! 공룡 왕이 나타났다!", "작은 앞발로 하이파이브!",
    "큰 입과 짧은 앞발의 공룡 왕!",
    3, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::CROWN, 10, 8, 8, 10, 0x22C55E
  },
  {
    "dino_triceratops", "트리케라톱스", "트리케라", "Triceratops", "공룡 / 세뿔전사",
    "쿵쿵! 튼튼한 세 뿔로 돌진!", "넓은 프릴 방패로 지켜줄게!",
    "머리에 뿔이 세 개 달린 초식 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::SUNGLASSES, 9, 6, 8, 8, 0x38BDF8
  },
  {
    "dino_brachiosaurus", "브라키오사우루스", "브라키오", "Brachiosaurus", "공룡 / 구름목",
    "우우웅~ 높은 나뭇잎 냠냠!", "구름까지 닿는 긴 목 친구!",
    "목이 아주 길고 온순한 거대 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::RIBBON, 8, 5, 8, 9, 0x4ADE80
  },
  {
    "dino_stegosaurus", "스테고사우루스", "스테고", "Stegosaurus", "공룡 / 등판가시",
    "등판이 반짝! 꼬리 가시 휙!", "멋진 등판으로 체온 조절 완료!",
    "등에 커다란 판이 줄지어 선 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::STAR_HALO, 8, 5, 8, 7, 0xF59E0B
  },
  {
    "dino_velociraptor", "벨로시랩터", "랩터", "Velociraptor", "공룡 / 번개사냥꾼",
    "키이이익! 바람보다 빠르게!", "똑똑하고 날렵한 달리기 선수!",
    "발톱이 날카롭고 엄청 빠른 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::SUNGLASSES, 7, 10, 8, 9, 0xFB923C
  },
  {
    "dino_ankylosaurus", "안킬로사우루스", "안킬로", "Ankylosaurus", "공룡 / 갑옷탱크",
    "철퇴 꼬리 쾅! 단단한 갑옷!", "어떤 공격도 끄떡없는 탱크!",
    "단단한 등갑옷과 몽둥이 꼬리 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::CROWN, 9, 5, 8, 8, 0xA8A29E
  },
  {
    "dino_pteranodon", "프테라노돈", "프테라", "Pteranodon", "공룡 / 하늘익룡",
    "끼야악! 넓은 날개로 활공!", "바다 위를 신나게 날아보자!",
    "긴 부리와 큰 날개의 하늘 익룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::SUNGLASSES, 6, 10, 8, 9, 0x60A5FA
  },
  {
    "dino_spinosaurus", "스피노사우루스", "스피노", "Spinosaurus", "공룡 / 돛지느러미",
    "크르릉! 강물도 땅도 내 무대!", "커다란 등 돛이 멋지지 않아?",
    "등에 커다란 부채 모양 돛이 있는 공룡!",
    3, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::CROWN, 10, 8, 7, 10, 0xEF4444
  },
  {
    "dino_mosasaurus", "모사사우루스", "모사", "Mosasaurus", "공룡 / 바다제왕",
    "첨벙! 백악기 바다의 왕자!", "거대한 지느러미로 파도 점프!",
    "깊은 바다를 누비는 거대 해양 공룡!",
    3, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::STAR_HALO, 10, 9, 7, 9, 0x0EA5E9
  },
  {
    "dino_pachycephalo", "파키케팔로사우루스", "파키케팔로", "Pachycephalosaurus", "공룡 / 박치기왕",
    "딱딱한 머리로 콩! 박치기!", "안전모 쓴 것처럼 튼튼해!",
    "둥글고 아주 두꺼운 머리 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::CROWN, 8, 7, 10, 8, 0xFACC15
  },
  {
    "dino_parasaurolophus", "파라사우롤로푸스", "파라사우로", "Parasaurolophus", "공룡 / 나팔머리",
    "뿌우~ 머리 볏으로 노래해!", "멀리 있는 친구도 부를 수 있어!",
    "뒤로 긴 나팔 모양 볏을 가진 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::RIBBON, 6, 8, 9, 10, 0x34D399
  },
  {
    "dino_diplodocus", "디플로도쿠스", "디플로", "Diplodocus", "공룡 / 채찍꼬리",
    "긴 꼬리 휙! 초원을 거닐자!", "머리부터 꼬리까지 엄청 길어!",
    "아주 긴 목과 채찍 꼬리를 가진 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::RIBBON, 7, 6, 8, 8, 0xA3E635
  },
  {
    "dino_allosaurus", "알로사우루스", "알로", "Allosaurus", "공룡 / 쥐라기사자",
    "크앙! 쥐라기 숲의 용감한 왕!", "눈 위 작은 뿔이 포인트야!",
    "눈 위에 작은 뿔이 있는 날렵한 육식 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::SUNGLASSES, 9, 8, 7, 9, 0xF97316
  },
  {
    "dino_carnotaurus", "카르노타우루스", "카르노", "Carnotaurus", "공룡 / 황소뿔",
    "황소 뿔 달고 맹렬히 달린다!", "빠른 발로 초원을 질주해!",
    "머리에 황소 같은 뿔 두 개가 난 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::SUNGLASSES, 9, 9, 8, 9, 0xDC2626
  },
  {
    "dino_dilophosaurus", "딜로포사우루스", "딜로포", "Dilophosaurus", "공룡 / 목도리볏",
    "짠! 화려한 목도리 펼쳐라!", "머리 위 쌍볏이 알록달록!",
    "목도리를 활짝 펼치는 신기한 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::RIBBON, 7, 9, 9, 9, 0xA855F7
  },
  {
    "dino_iguanodon", "이구아노돈", "이구아노돈", "Iguanodon", "공룡 / 엄지척",
    "엄지 발톱 척! 최고야 친구!", "네 발로도 두 발로도 척척!",
    "뾰족한 엄지손가락을 치켜든 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::STAR_HALO, 7, 7, 9, 8, 0x84CC16
  },
  {
    "dino_compsognathus", "콤프소그나투스", "콤피", "Compsognathus", "공룡 / 꼬마공룡",
    "찍찍! 작아도 엄청 재빨라!", "주머니에 쏙 들어올 만큼 귀엽지?",
    "강아지처럼 작고 귀여운 미니 공룡!",
    1, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::RIBBON, 4, 10, 10, 9, 0x4ADE80
  },
  {
    "dino_therizinosaurus", "테리지노사우루스", "테리지노", "Therizinosaurus", "공룡 / 긴발톱",
    "쉭쉭! 엄청 긴 발톱으로 열매 톡!", "멋진 깃털과 긴 발톱이 자랑!",
    "세상에서 가장 긴 발톱을 가진 깃털 공룡!",
    3, false, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::STAR_HALO, 9, 7, 8, 8, 0xF59E0B
  },
  {
    "dino_plesiosaurus", "플레시오사우루스", "플레시오", "Plesiosaurus", "공룡 / 바다목긴룡",
    "출렁출렁~ 호수의 신비 친구!", "물속에서 우아하게 헤엄치자!",
    "긴 목과 네 지느러미의 바다 공룡!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::TWIRL, AccessoryKind::RIBBON, 7, 8, 8, 8, 0x38BDF8
  },
  {
    "dino_mammoth", "맘모스", "맘모스", "Woolly Mammoth", "고대 / 털코끼리",
    "뿌우우! 눈보라도 따뜻해!", "커다란 상아로 친구를 지켜줘!",
    "긴 털과 휘어진 상아의 빙하기 거인!",
    2, false, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::CROWN, 9, 6, 9, 10, 0xD97706
  },

  // =========================================================================
  // 20~23: Prehistoric Giant Bosses (4 Dedicated Boss Pool)
  // =========================================================================
  {
    "dino_boss_megatrex", "메가 티렉스", "메가 티렉스", "Mega T-Rex", "공룡 보스 / 황금폭군",
    "땅이 울린다!! 크아아앙!!", "초거대 티렉스를 길들였구나!",
    "화염 무늬의 초거대 보스 메가 티렉스!",
    3, true, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::CROWN, 10, 9, 8, 10, 0xFF9F0A
  },
  {
    "dino_boss_giganoto", "기가노토사우루스", "기가노토", "Giganotosaurus", "공룡 보스 / 거대포식자",
    "티라노보다 더 크다! 쿠오오!", "남쪽 대륙의 전설 거대 공룡!",
    "등에 날카로운 돌기가 돋은 초거대 공룡!",
    3, true, ThemeKind::DINOSAUR, CaptureAction::DRUM_TAP, AccessoryKind::CROWN, 10, 9, 7, 10, 0xEF4444
  },
  {
    "dino_boss_crystal_rex", "크리스탈 렉스", "크리스탈 렉스", "Crystal Rex", "오리지널 보스 / 얼음수정",
    "수정 갑옷이 반짝! 최강 보스!", "얼음 수정의 힘으로 지켜줄게!",
    "푸른 수정 가시가 빛나는 전설 보스 공룡!",
    3, true, ThemeKind::ORIGINAL, CaptureAction::TWIRL, AccessoryKind::STAR_HALO, 10, 10, 8, 10, 0x38BDF8
  },
  {
    "dino_boss_megalodon", "메갈로돈", "메갈로돈", "Megalodon", "고대 보스 / 초거대상어",
    "바다를 삼키는 초거대 상어!!", "고대 바다 최강의 제왕 등장!",
    "버스를 삼킬 만큼 거대한 고대 상어 보스!",
    3, true, ThemeKind::DINOSAUR, CaptureAction::SHAKE, AccessoryKind::CROWN, 10, 10, 8, 10, 0x0EA5E9
  },
};

static constexpr int ROSTER_COUNT = sizeof(ROSTER) / sizeof(ROSTER[0]);
static constexpr int REGULAR_COUNT = 20;

// v2 struct (for legacy migration)
struct CaughtRecordV2 {
  uint8_t caught;
  uint8_t golden;
  uint16_t count;
  uint8_t statPower;
  uint8_t statSpeed;
  uint8_t statFunny;
  uint8_t statVoice;
  uint8_t hearts;
};

// v3/v4/v5 struct (level 1..5 and append-only species slots)
struct CaughtRecord {
  uint8_t caught;
  uint8_t golden;
  uint16_t count;
  uint8_t statPower;
  uint8_t statSpeed;
  uint8_t statFunny;
  uint8_t statVoice;
  uint8_t hearts;  // 0..3
  uint8_t level;   // 1..5 (0 if uncaught)
  uint8_t shards;  // legacy field kept for binary compatibility
};
