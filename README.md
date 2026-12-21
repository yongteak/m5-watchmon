# WatchMon (`m5-watchmon`)

**English** | [한국어](README.ko.md)

A kid-friendly, motion-driven 3D creature radar and collection handheld game built for the **M5Stack StopWatch** (`ESP32-S3`, 468x468 circular AMOLED, 6-axis IMU, haptic motor, speaker, capacitive touch, 16MB Flash / 8MB PSRAM).

Shake, tap, and twirl your StopWatch to boost radar signals, encounter 3D clay collectible creatures and giant bosses, level them up through wild encounters, pet your partner, and play 2-player cooperative or versus mini-games — completely offline with zero Wi-Fi, ads, or accounts.

---

## Highlights

- **Active Radar Discovery Model (`ARDM v1.0`)**: Formally defined 6-axiom probability engine ([docs/RADAR-PROBABILITY-MODEL.md](docs/RADAR-PROBABILITY-MODEL.md)). Watching passively caps discovery at `<= 30%`; energetic shaking drives the classic green radar sweep and outer ring up to a strict `90%` cap with anti-spam fatigue, post-find cooldown, and collection progression damping.
- **Stat-Driven Capture Difficulty (`CDAM v1.0`)**: Monotonic capture energy scaled by power, rarity, wild level (`Lv.1..5`), and `1.9x` giant boss durability ([docs/BALANCE.md](docs/BALANCE.md)). Pausing for `> 1.0s` drains energy so fast creatures can escape, while a 1-escape pity rule and `+20%` comeback power prevent frustration for 6-8 year olds.
- **3 Motion & Touch Capture Styles**: Hands-free arm shake (`SHAKE`), rhythmic screen drum tap (`DRUM_TAP`), and wrist gyroscope spin (`TWIRL`).
- **Multi-Layer Audio & Haptic Engine**: 8-slot PSRAM LRU WAV cache (`src/audio.h`), M5Unified Ch1 non-blocking real-time synth tone sequencer, and 8-step PWM haptic pattern queue (with automatic `+15%` vibration boost in silent mode).
- **2 Independent Player Profiles**: One tap on the home avatar switches between Player 1 and Player 2 with completely isolated NVS saves (`u0_*` / `u1_*`), partners, records, and append-only lossless migration when you expand the roster.
- **100% Offline & Kid-Safe**: Built-in 15-minute soft rest reminder, 4-level volume (`Off / Low / Med / High`), unified caught-only collection view (`Dex X / N`), and zero network connectivity.

---

## Hardware & Partition Layout

| Component | Specification |
| :--- | :--- |
| Device | **M5Stack StopWatch** (`ESP32-S3`, 240MHz dual-core) |
| Display | 468x468 circular AMOLED (pure `#000000` UI, 468x468 full-frame PSRAM sprite) |
| Sensors & IO | 6-axis IMU (accel + gyro), capacitive touch, PWM haptic motor, speaker, Yellow (`BtnA`, 10:30) and Blue (`BtnB`, 1:30) physical buttons |
| Memory | 16MB Flash (`3MB app0` + `12.9MB LittleFS` via [partitions.csv](partitions.csv)), 8MB PSRAM |

---

## Quick Start

All firmware builds, asset conversions, and flashing run reproducibly inside Docker via [dev.sh](dev.sh).

### 1. Build the Docker Dev Image
```bash
./dev.sh image
```

### 2. Generate Visual, Font, and Audio Assets (`data/`)
```bash
./dev.sh assets
```
This runs:
- `scripts/build_assets.py`: Compiles `kr22.vlw` and `kr32.vlw` from the bundled SIL OFL font ([Pretendard-Bold.otf](assets/fonts/Pretendard-Bold.otf)), auto-collecting every glyph used in `src/`, and converts `assets/raw/*.jpg` into circular pure-black AMOLED baseline JPEGs (`img` 184x184, `thumb` 100x100, `mini` 64x64, `trainer` 224x224).
- `scripts/build_audio.py`: Synthesizes all 16 system SFX WAVs and 24 creature calls in pure Python (12kHz 16-bit mono PCM — works on Linux, macOS, and Windows). On macOS, you can optionally run `python3 scripts/build_audio.py --ko-tts` to append spoken Korean names.

### 3. Run Native C++17 Unit Tests & Compile Firmware
```bash
./dev.sh test
./dev.sh build
```

### 4. Flash Firmware & Upload LittleFS to M5Stack StopWatch
Connect M5Stack StopWatch over a USB-C data cable, then:
```bash
# Optional: Back up your original 16MB factory ROM first (kept locally, gitignored)
./dev.sh backup

# Flash firmware and upload LittleFS filesystem
./dev.sh flash
./dev.sh uploadfs

# Verify serial boot output
./dev.sh log 10
```

### 5. Optional: Local Browser Roster Viewer
```bash
python3 scripts/build_pokedex_html.py
open docs/pokedex.html
```

---

## Copyright, Licensing & Open-Source Asset Policy

This public repository is licensed under the **MIT License** ([LICENSE](LICENSE)) and intentionally includes **only copyright-safe, redistributable assets**:
- **24 Prehistoric & Original Creatures** (`20` public-domain prehistoric dinosaurs + `4` giant prehistoric/original bosses: Mega T-Rex, Giganotosaurus, original Crystal Rex, and Megalodon)
- **2 Generic 3D Explorer Avatars** (`trainer_1.jpg`, `trainer_2.jpg`)
- **SIL OFL 1.1 Font**: `Pretendard-Bold.otf` ([assets/fonts/OFL.txt](assets/fonts/OFL.txt))
- **Pure-Python Synthesized Audio**: 100% procedural waveform SFX with zero third-party samples

### What Is Excluded from This Public Repo (and Why)

When building a private family edition at home, many parents like adding their kids' favorite franchises, system fonts, or family portraits. **Do not commit those to a public GitHub repository:**

| Asset Category | Why It Is Excluded from Public GitHub | Safe Alternative Used Here |
| :--- | :--- | :--- |
| **Third-party game / anime / movie IPs** (e.g., Pokemon, Minecraft mobs, Jurassic World's *Indominus Rex*, trademarked meme brands) | Even if newly generated as 3D AI art, character likenesses, silhouettes, and names remain protected by copyright and trademark law. Non-commercial open-source repos regularly receive DMCA takedowns. | 20 public-domain prehistoric dinosaurs + 4 prehistoric/original bosses (replaced *Indominus Rex* with original **Crystal Rex**). |
| **Proprietary OS Fonts** (e.g., macOS `AppleSDGothicNeo.ttc`) | System fonts bundled with macOS/Windows cannot be redistributed in open-source repositories. | Bundled **Pretendard Bold** (`1.5MB`, SIL Open Font License 1.1). |
| **Factory Flash ROM Dumps** (`backup/factory_16MB_*.bin`) | Contains proprietary manufacturer firmware binaries. | Ignored via `.gitignore` (`backup/`); keep strictly on your local machine. |
| **Personal Family Photos / Likenesses** | Privacy protection for children. | 2 generic 3D clay chibi explorer characters (`trainer_1.jpg`, `trainer_2.jpg`). |
| **Generated Binary Assets (`data/`)** | Keeps the Git repository small and avoids committing OS-specific TTS outputs. | Reproducible locally via `./dev.sh assets`. |

---

## Custom Character Creation Pipeline & AI Prompts

Because the firmware engine is completely data-driven via [src/roster.h](src/roster.h) and uses **length-agnostic append-only NVS save migration**, you can easily create your own private local character packs (for personal offline device use) without breaking existing saves.

### Art & Technical Specification (Circular AMOLED)

To look crisp on the 468x468 circular AMOLED screen with zero rectangular borders:
- **Style**: Soft matte Pixar / Amiibo-like 3D clay/vinyl collectible figurine with glossy eyes.
- **Background**: Edge-to-edge solid pure black (`#000000`) — `scripts/build_assets.py` crushes near-black pixels (`RGB < 14`) to `#000000` and applies a soft circular radial fade (`r = 43%..50%`).
- **Lighting**: Colored studio rim light matching the creature's `accentColor` so silhouettes pop against pure black OLED pixels.
- **Framing**: Centered with generous outer margin (~12-15%) so nothing clips inside the circular mask; no text, no watermark, no display stand/base, no circular frame borders.
- **Output JPEG Format**: Baseline (non-progressive) 4:2:0 JPEG (`progressive=False` is mandatory for M5GFX's `TJpgDec`).

### Copy-Paste AI Image Prompt Templates

These prompts were tuned for Gemini Nano Banana (`gemini-3.1-flash-image` / Imagen) and work well on modern image generators:

#### 1. Regular Collectible Creature Prompt
```text
Generate a single cute, vibrant 3D clay/vinyl collectible toy figurine of <CREATURE_NAME> (<VISUAL_TRAITS: body colors, signature features, playful kid-friendly pose, glossy big joyful eyes>, Pixar/Amiibo soft matte clay finish) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with soft <ACCENT_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

#### 2. Giant Boss Creature Prompt
```text
Generate an epic, vibrant 3D clay/vinyl collectible GIANT BOSS toy figurine of <BOSS_NAME> (<EPIC_VISUAL_TRAITS: armor/aura/glowing accents>, roaring epic yet kid-friendly Pixar/Amiibo soft matte clay finish) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with dramatic <BOSS_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

#### 3. Custom Trainer Avatar Prompt (224x224 Home Portrait)
```text
Generate a single cute, vibrant 3D clay/vinyl chibi explorer kid figurine (<HAIR/HAT/OUTFIT DETAILS>, holding up a glowing round smartwatch on wrist, joyful big smile and glossy eyes, Pixar/Amiibo soft matte clay finish, bust-to-waist framing) centered with generous margin on an edge-to-edge full-bleed SOLID PURE BLACK (#000000) background with soft <WARM_OR_COOL_COLOR> studio rim lighting, NO circular frame, NO borders, NO display stand/base, zero text, zero watermark.
```

### Step-by-Step Pipeline to Add Your Own Creatures

1. **Save Raw Artwork (`assets/raw/<id>.jpg`)**
   - Place each generated image at `assets/raw/<id>.jpg` (e.g., `assets/raw/my_dragon.jpg`).
   - If the generator drew a gray/white corner outside a circle, run a quick radial black-mask cleanup before building.
   - To replace Player 1 / Player 2 home portraits locally, overwrite `assets/raw/trainer_1.jpg` and `assets/raw/trainer_2.jpg`.

2. **Append Metadata to `src/roster.h`**
   - **Important (Lossless NVS Rule)**: Always **append** new species at the end of `ROSTER[]`. Never reorder or delete earlier indices if you want to preserve saved progress on your watch.
   - Example entry:
     ```cpp
     {
       "my_dragon", "크리스탈 드래곤", "크리스탈용", "Crystal Dragon", "오리지널 / 얼음용",
       "반짝이는 날개로 날아보자!", "우리 단짝의 얼음 방패!",
       "푸른 수정 날개를 가진 전설의 용!",
       3, false, ThemeKind::ORIGINAL, CaptureAction::SHAKE, AccessoryKind::STAR_HALO,
       9, 8, 8, 9, 0x38BDF8
     },
     ```

3. **Add Matching Creature Audio (`scripts/build_audio.py`)**
   - Add `("my_dragon", "크리스탈 드래곤!", lambda: crystal_shimmer() + dino_roar(130, 0.35))` to `CREATURES_24` (or place a custom 12kHz/16kHz 16-bit mono PCM WAV directly at `data/sfx/v_my_dragon.wav`).
   - Keep total `data/` size under **`12.5 MB`** (LittleFS partition is `12.9 MB`). At 12kHz mono, 100+ species fit comfortably inside 11MB.

4. **Rebuild, Test & Flash**
   ```bash
   ./dev.sh assets      # Rebuilds VLW fonts (auto-scans new text!), JPEGs, and WAVs
   ./dev.sh test        # Update test_roster_integrity() count if you added species
   ./dev.sh flash       # Flash updated firmware
   ./dev.sh uploadfs    # Upload updated LittleFS assets
   ```

---

## Architecture & Documentation

- [src/main.cpp](src/main.cpp): Complete game loop, Apple-HIG circular AMOLED renderer, IMU gesture detection, 8-step PWM haptic queue, NVS multi-user persistence, and 6-slot PSRAM LRU JPEG cache.
- [src/game_logic.h](src/game_logic.h): Pure header-only algorithms (`ARDM v1.0`, `CDAM v1.0`, NVS migration, level progression, capture balance) tested natively on host C++17.
- [src/audio.h](src/audio.h): 8-slot PSRAM LRU WAV cache + M5Unified Ch1 non-blocking synth tone sequencer.
- [src/roster.h](src/roster.h): Single source of truth (SSOT) for all species metadata.
- [test/test_game_logic.cpp](test/test_game_logic.cpp): 10 native C++17 unit tests (`-Wall -Wextra -Werror`).
- [docs/RADAR-PROBABILITY-MODEL.md](docs/RADAR-PROBABILITY-MODEL.md): Mathematical axioms (A1-A6) for the active radar discovery system.
- [docs/BALANCE.md](docs/BALANCE.md): Capture difficulty axioms (C1-C6), boss durability, escape rates, and pity curve.
- [docs/PLAYTEST-PROTOCOL.md](docs/PLAYTEST-PROTOCOL.md): 15-minute observation and hardware safety protocol for kids aged 6-8.

---

## License

Code and original assets in this repository are licensed under the [MIT License](LICENSE).
The bundled font `Pretendard-Bold.otf` is licensed under the [SIL Open Font License 1.1](assets/fonts/OFL.txt).
