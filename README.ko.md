# WatchMon (`m5-watchmon`)

[English](README.md) | **한국어**

**M5Stack StopWatch**(`ESP32-S3`, 468x468 원형 AMOLED, 6축 IMU, 진동 모터, 스피커, 터치, 16MB Flash / 8MB PSRAM)를 위해 만든 **어린이 모션 기반 3D 크리처 레이더 및 수집 게임**입니다.

와이파이, 광고, 계정 없이 완전 오프라인으로 동작합니다. 시계를 힘차게 흔들고, 톡톡 두드리고, 손목을 빙글 돌려 3D 클레이 피규어 캐릭터와 거대 보스를 발견하고 친구로 만들어 보세요.

---

## 주요 특징

- **능동 레이더 발견 확률 공리 (`ARDM v1.0`)**: 6대 수학적 공리 모델([docs/RADAR-PROBABILITY-MODEL.md](docs/RADAR-PROBABILITY-MODEL.md))을 적용했습니다. 가만히 화면만 보면 발견 확률이 `30% 이하`(미발견 `70% 이상`)로 제한되고, 힘차게 흔들수록 클래식 녹색 레이더와 외곽 게이지가 차오르며 최대 `90%`까지 상승합니다. 연타 피로도, 발견 직후 쿨다운, 도감 진행도 감쇠를 모두 수식으로 제어합니다.
- **능력치 연동 포획 난이도 공리 (`CDAM v1.0`)**: 힘, 희귀도, 야생 레벨(`Lv.1~5`), 거대 보스 `1.9배` 내구도에 따라 필요한 에너지가 비례 증가합니다([docs/BALANCE.md](docs/BALANCE.md)). `1.0초` 이상 동작을 멈추면 게이지가 역감소해 도망가지만, 1회 도망 시 다음 판 확정 포획과 `+20%` 분발 파워로 6~8세 아이들의 좌절감을 방지합니다.
- **3가지 모션 및 터치 포획 액션**: 팔 흔들기(`SHAKE`), 화면 북 톡톡(`DRUM_TAP`), 손목 자이로 빙글 돌리기(`TWIRL`)를 지원합니다.
- **다층 오디오 및 햅틱 엔진**: 8슬롯 PSRAM LRU WAV 캐시([src/audio.h](src/audio.h)), M5Unified Ch1 비블로킹 실시간 신스 톤 시퀀서, 8단계 PWM 진동 패턴 큐(무음 모드 시 진동 강도 `+15%` 자동 보정)를 탑재했습니다.
- **2인 독립 프로필 저장**: 홈 화면 아바타를 한 번 탭하면 1번 유저와 2번 유저의 도감, 단짝, 천장, 최고 기록(`u0_*` / `u1_*`)이 즉시 전환됩니다. Append-only NVS 마이그레이션 덕분에 캐릭터를 추가해도 기존 저장 기록이 손실되지 않습니다.
- **어린이 안전 설계**: 15분 소프트 휴식 알림, 4단계 볼륨(`무음 / 작게 / 보통 / 크게`), 카테고리 전환 없이 잡은 캐릭터만 모아 보는 단순 통합 도감(`도감 X / N`)을 제공합니다.

---

## 하드웨어 및 파티션 구성

| 항목 | 사양 |
| :--- | :--- |
| 기기 | **M5Stack StopWatch** (`ESP32-S3`, 240MHz 듀얼코어) |
| 디스플레이 | 468x468 원형 AMOLED (순흑 `#000000` UI, 468x468 풀프레임 PSRAM 스프라이트) |
| 센서 및 입출력 | 6축 IMU(가속도/자이로), 정전식 터치, PWM 진동 모터, 스피커, 물리 버튼 2개(노랑 `BtnA` 10시 반 / 파랑 `BtnB` 1시 반) |
| 메모리 | 16MB Flash (`app0 3MB` + `LittleFS 12.9MB`, [partitions.csv](partitions.csv)), 8MB PSRAM |

---

## 빠른 시작

모든 펌웨어 빌드, 에셋 변환, 플래싱은 [dev.sh](dev.sh)를 통해 Docker 환경에서 재현 가능하게 실행됩니다.

### 1. Docker 개발 이미지 빌드
```bash
./dev.sh image
```

### 2. 이미지, 폰트, 오디오 에셋 생성 (`data/`)
```bash
./dev.sh assets
```
이 명령은 아래 두 스크립트를 자동으로 실행합니다.
- `scripts/build_assets.py`: 저장소에 포함된 SIL OFL 한글 폰트([Pretendard-Bold.otf](assets/fonts/Pretendard-Bold.otf))로 `src/` 내 모든 한글 문자를 자동 수집해 `kr22.vlw` / `kr32.vlw`를 생성하고, `assets/raw/*.jpg`를 원형 순흑 AMOLED 최적화 JPEG(`img` 184x184, `thumb` 100x100, `mini` 64x64, `trainer` 224x224)로 변환합니다.
- `scripts/build_audio.py`: 16종 시스템 효과음과 24종 크리처 사운드를 순수 Python 파형 합성으로 생성합니다(12kHz 16-bit 모노 PCM, Linux/macOS/Windows 공통 동작). macOS에서는 `python3 scripts/build_audio.py --ko-tts` 옵션으로 한국어 이름 음성까지 덧붙일 수 있습니다.

### 3. 네이티브 C++17 단위 테스트 및 펌웨어 컴파일
```bash
./dev.sh test
./dev.sh build
```

### 4. M5Stack StopWatch 플래싱 및 LittleFS 업로드
USB-C 데이터 케이블로 M5Stack StopWatch를 연결한 뒤 실행합니다.
```bash
# 선택: 순정 16MB 펌웨어 백업 (로컬 전용, git 제외됨)
./dev.sh backup

# 펌웨어 및 LittleFS 업로드
./dev.sh flash
./dev.sh uploadfs

# 시리얼 부팅 로그 확인
./dev.sh log 10
```

### 5. 선택: 로컬 브라우저 도감 미리보기
```bash
python3 scripts/build_pokedex_html.py
open docs/pokedex.html
```

---

## 저작권, 라이선스 및 공개 에셋 정책

이 공개 저장소는 **MIT 라이선스**([LICENSE](LICENSE))로 배포되며, **저작권과 재배포 권한이 안전한 자산만 포함**합니다.
- **선사시대 공룡 및 오리지널 크리처 24종**: 공공 영역의 실존 공룡 20종 + 거대 보스 4종(메가 티렉스, 기가노토사우루스, 자체 창작 크리스탈 렉스, 메갈로돈)
- **범용 3D 탐험가 아바타 2종**: `trainer_1.jpg`, `trainer_2.jpg`
- **SIL OFL 1.1 한글 폰트**: `Pretendard-Bold.otf` ([assets/fonts/OFL.txt](assets/fonts/OFL.txt))
- **순수 Python 합성 사운드**: 외부 샘플 없는 자체 파형 생성 오디오

### 공개 저장소에서 제외한 항목과 이유

가정 내 오프라인 개인 기기에서는 아이들이 좋아하는 유명 캐릭터나 가족 사진을 넣어 즐길 수 있지만, **공개 GitHub 저장소에 올리면 아래 이유로 저작권 및 개인정보 문제가 발생합니다.**

| 자산 유형 | 공개 저장소 제외 이유 | 공개 저장소 대체 방안 |
| :--- | :--- | :--- |
| **타사 저작권/상표권 캐릭터** (예: 포켓몬, 마인크래프트, 쥬라기 월드의 *인도미누스 렉스*, 상표 등록 밈 등) | AI로 3D 클레이 스타일을 새로 그려도 캐릭터 외형, 실루엣, 명칭 자체가 저작권과 상표권 보호 대상입니다. 비영리 오픈소스 저장소라도 DMCA 삭제 요청 대상이 됩니다. | 저작권이 없는 실존 공룡 20종 + 보스 4종으로 구성 (*인도미누스 렉스*는 자체 창작 **크리스탈 렉스**로 교체) |
| **상용 OS 기본 폰트** (예: macOS `AppleSDGothicNeo.ttc`) | 운영체제 내장 독점 폰트는 오픈소스 저장소 재배포가 금지되어 있습니다. | **Pretendard Bold** (`1.5MB`, SIL Open Font License 1.1) 내장 |
| **제조사 순정 펌웨어 덤프** (`backup/factory_16MB_*.bin`) | 제조사 독점 바이너리가 포함되어 재배포할 수 없습니다. | `.gitignore`(`backup/`)로 완전 제외, 로컬 PC에만 보관 |
| **가족 및 자녀 실제 사진 기반 아바타** | 아동 개인정보 및 초상권 보호 목적입니다. | 범용 3D 클레이 탐험가 캐릭터 2종(`trainer_1.jpg`, `trainer_2.jpg`)으로 교체 |
| **생성된 바이너리 에셋 (`data/`)** | 저장소 용량 절감 및 OS 종속 TTS 바이너리 제외 목적입니다. | `./dev.sh assets` 한 줄로 로컬에서 동일하게 재생성 |

---

## 커스텀 캐릭터 생성 파이프라인 및 AI 프롬프트 가이드

WatchMon 엔진은 [src/roster.h](src/roster.h) 중심의 데이터 기반 구조와 **길이 무관 Append-only NVS 세이브 마이그레이션**을 채택해, 원하시는 오리지널 캐릭터 팩이나 개인용 오프라인 팩을 손쉽게 확장할 수 있습니다.

### 원형 AMOLED 최적화 아트워크 규격

468x468 원형 AMOLED 화면에서 사각형 경계 없이 떠 있는 피규어처럼 보이게 하려면 아래 기준을 지킵니다.
- **화풍**: Pixar / Amiibo 느낌의 부드러운 무광 3D 클레이/비닐 수집용 피규어, 반짝이는 큰 눈
- **배경**: 가장자리까지 빈틈없는 완전 순흑(`#000000`) — `scripts/build_assets.py`가 어두운 압축 노이즈(`RGB < 14`)를 `#000000`으로 정리하고 원형 페이드(`r = 43%~50%`)를 자동 적용합니다.
- **조명**: 캐릭터 `accentColor`와 어울리는 컬러 스튜디오 림 라이트(역광 테두리 조명)로 순흑 배경과 또렷하게 분리합니다.
- **구도**: 원형 마스킹 시 잘리지 않도록 중앙에 12~15% 여유 여백을 두고, 텍스트, 워터마크, 받침대(스탠드), 원형 액자 테두리를 모두 금지합니다.
- **JPEG 포맷**: M5GFX의 `TJpgDec` 호환을 위해 반드시 Baseline JPEG(`progressive=False`, 4:2:0)로 변환합니다(`build_assets.py`가 자동 처리).

### 복붙해서 쓰는 AI 이미지 생성 프롬프트 템플릿

Gemini Nano Banana(`gemini-3.1-flash-image` / Imagen) 계열에서 검증된 프롬프트입니다.

#### 1. 일반 수집용 캐릭터 프롬프트
```text
Generate a single cute, vibrant 3D clay/vinyl collectible toy figurine of <CREATURE_NAME> (<VISUAL_TRAITS: body colors, signature features, playful kid-friendly pose, glossy big joyful eyes>, Pixar/Amiibo soft matte clay finish) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with soft <ACCENT_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

#### 2. 거대 보스 캐릭터 프롬프트
```text
Generate an epic, vibrant 3D clay/vinyl collectible GIANT BOSS toy figurine of <BOSS_NAME> (<EPIC_VISUAL_TRAITS: armor/aura/glowing accents>, roaring epic yet kid-friendly Pixar/Amiibo soft matte clay finish) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with dramatic <BOSS_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

#### 3. 홈 화면 커스텀 트레이너 아바타 프롬프트 (`224x224`)
```text
Generate a single cute, vibrant 3D clay/vinyl chibi explorer kid figurine (<HAIR/HAT/OUTFIT DETAILS>, holding up a glowing round smartwatch on wrist, joyful big smile and glossy eyes, Pixar/Amiibo soft matte clay finish, bust-to-waist framing) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with soft <WARM_OR_COOL_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

### 나만의 캐릭터 추가 파이프라인 (4단계)

1. **원본 이미지 배치 (`assets/raw/<id>.jpg`)**
   - 생성한 이미지를 `assets/raw/<id>.jpg`(예: `assets/raw/my_dragon.jpg`)에 저장합니다.
   - 만약 이미지 외곽 모서리에 회색/흰색이 남아 있다면 원형 검정 마스크로 모서리를 정리한 뒤 빌드합니다.
   - 홈 화면 1번/2번 아바타를 바꾸려면 `assets/raw/trainer_1.jpg`, `assets/raw/trainer_2.jpg`만 교체하면 됩니다.

2. **`src/roster.h`에 캐릭터 메타데이터 추가**
   - **중요 (세이브 무손실 규칙)**: 기존 기기 저장 데이터를 유지하려면 새 캐릭터는 반드시 `ROSTER[]` 배열의 **맨 끝에만 추가(Append-only)** 하세요. 앞쪽 순서를 바꾸거나 삭제하면 인덱스 매핑이 밀립니다.
   - 추가 예시:
     ```cpp
     {
       "my_dragon", "크리스탈 드래곤", "크리스탈용", "Crystal Dragon", "오리지널 / 얼음용",
       "반짝이는 날개로 날아보자!", "우리 단짝의 얼음 방패!",
       "푸른 수정 날개를 가진 전설의 용!",
       3, false, ThemeKind::ORIGINAL, CaptureAction::SHAKE, AccessoryKind::STAR_HALO,
       9, 8, 8, 9, 0x38BDF8
     },
     ```

3. **캐릭터 전용 사운드 추가 (`scripts/build_audio.py`)**
   - `CREATURES_24` 목록에 `("my_dragon", "크리스탈 드래곤!", lambda: crystal_shimmer() + dino_roar(130, 0.35))`를 추가하거나, 직접 만든 12kHz/16kHz 16-bit 모노 PCM WAV를 `data/sfx/v_my_dragon.wav`에 저장합니다.
   - 전체 `data/` 용량이 **`12.5 MB` 이하**(LittleFS 파티션 `12.9 MB`)가 되도록 유지하세요. 12kHz 모노 기준 100종 이상도 11MB 안에 여유롭게 들어갑니다.

4. **에셋 빌드, 테스트 및 실기기 반영**
   ```bash
   ./dev.sh assets      # 새 캐릭터 텍스트 폰트 글리프 자동 수집 + JPEG/WAV 생성
   ./dev.sh test        # 종 수를 늘린 경우 test_roster_integrity() 개수 업데이트 후 실행
   ./dev.sh flash       # 펌웨어 플래싱
   ./dev.sh uploadfs    # LittleFS 에셋 업로드
   ```

---

## 코드 구조 및 설계 문서

- [src/main.cpp](src/main.cpp): 게임 루프, 원형 AMOLED UI 렌더러, IMU 제스처 판정, 8단계 PWM 햅틱 큐, 2인 독립 NVS 저장, 6슬롯 PSRAM LRU JPEG 캐시
- [src/game_logic.h](src/game_logic.h): 순수 게임 로직 헤더 (`ARDM v1.0`, `CDAM v1.0`, NVS 마이그레이션, 레벨 전이, 포획 밸런스)
- [src/audio.h](src/audio.h): 8슬롯 PSRAM LRU WAV 캐시 + M5Unified Ch1 비블로킹 신스 톤 시퀀서
- [src/roster.h](src/roster.h): 전체 캐릭터 메타데이터 단일 진실 원천 (SSOT)
- [test/test_game_logic.cpp](test/test_game_logic.cpp): 호스트 C++17 네이티브 단위 테스트 10종 (`-Wall -Wextra -Werror`)
- [docs/RADAR-PROBABILITY-MODEL.md](docs/RADAR-PROBABILITY-MODEL.md): 능동 레이더 발견 확률 6대 수학 공리 명세
- [docs/BALANCE.md](docs/BALANCE.md): 능력치 연동 포획 난이도 6대 공리, 보스 체력, 도망률, 천장 설계서
- [docs/PLAYTEST-PROTOCOL.md](docs/PLAYTEST-PROTOCOL.md): 6~8세 대상 15분 관찰 및 안전 점검 프로토콜

---

## 라이선스

본 저장소의 소스 코드와 오리지널 에셋은 [MIT License](LICENSE)를 따릅니다.
내장 폰트 `Pretendard-Bold.otf`는 [SIL Open Font License 1.1](assets/fonts/OFL.txt)을 따릅니다.
