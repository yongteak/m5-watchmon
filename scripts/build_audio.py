#!/usr/bin/env python3
"""Cross-platform pure-Python audio generator for m5-watchmon.
Generates all 16 system SFX WAVs + 24 prehistoric creature audio WAVs into data/sfx/*.wav.
Works on Linux, macOS, Windows, and inside Docker without proprietary TTS dependencies!

Optional: pass --ko-tts on macOS to append spoken Korean names using macOS `say`.
"""
import argparse
import math
import random
import shutil
import struct
import subprocess
import tempfile
import wave
from pathlib import Path

PROJECT_DIR = Path(__file__).resolve().parent.parent
SFX_DIR = PROJECT_DIR / "data" / "sfx"
SFX_DIR.mkdir(parents=True, exist_ok=True)
SR = 12000


def write_wav(path: Path, samples: list[float]):
    peak = max((abs(s) for s in samples), default=1.0)
    scale = 0.88 / peak if peak > 0.88 else 1.0
    data = bytearray()
    for s in samples:
        v = max(-1.0, min(1.0, s * scale))
        data.extend(struct.pack("<h", int(v * 32767)))
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(bytes(data))


def read_wav_samples(path: Path) -> list[float]:
    with wave.open(str(path), "rb") as wf:
        raw = wf.readframes(wf.getnframes())
    n = len(raw) // 2
    vals = struct.unpack(f"<{n}h", raw)
    return [v / 32768.0 for v in vals]


def trim_silence(samples: list[float], thresh: float = 0.015, pad_ms: int = 30) -> list[float]:
    pad = int(SR * pad_ms / 1000)
    start = 0
    for i, s in enumerate(samples):
        if abs(s) > thresh:
            start = max(0, i - pad)
            break
    end = len(samples)
    for i in range(len(samples) - 1, -1, -1):
        if abs(samples[i]) > thresh:
            end = min(len(samples), i + pad)
            break
    return samples[start:end]


def say_ko_macos(text: str, rate: int = 200) -> list[float]:
    if not (shutil.which("say") and shutil.which("afconvert")):
        return []
    with tempfile.TemporaryDirectory() as td:
        aiff = Path(td) / "out.aiff"
        wav = Path(td) / "out.wav"
        subprocess.run(["say", "-v", "Yuna", "-r", str(rate), "-o", str(aiff), text], check=True)
        subprocess.run(
            ["afconvert", "-f", "WAVE", "-d", f"LEI16@{SR}", "-c", "1", str(aiff), str(wav)],
            check=True,
        )
        return trim_silence(read_wav_samples(wav))


def silence(dur: float) -> list[float]:
    return [0.0] * int(SR * dur)


def tone(freq: float, dur: float, amp: float = 0.55, kind: str = "tri") -> list[float]:
    n = int(SR * dur)
    out = []
    for i in range(n):
        t = i / SR
        env = min(1.0, i / max(1, int(SR * 0.01))) * min(1.0, (n - i) / max(1, int(SR * 0.025)))
        if kind == "sine":
            w = math.sin(2 * math.pi * freq * t)
        elif kind == "square":
            w = 0.65 if math.sin(2 * math.pi * freq * t) >= 0 else -0.65
        else:
            p = (t * freq) % 1.0
            w = 4 * abs(p - 0.5) - 1
        out.append(w * amp * env)
    return out


def chirp(f0: float, f1: float, dur: float, amp: float = 0.58) -> list[float]:
    n = int(SR * dur)
    out = []
    phase = 0.0
    for i in range(n):
        u = i / max(1, n - 1)
        f = f0 + (f1 - f0) * u
        phase += 2 * math.pi * f / SR
        env = min(1.0, i / max(1, int(SR * 0.01))) * min(1.0, (n - i) / max(1, int(SR * 0.03)))
        out.append(math.sin(phase) * amp * env)
    return out


def drum_hit(base_freq: float = 190.0, dur: float = 0.14, amp: float = 0.75) -> list[float]:
    n = int(SR * dur)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / SR
        f = base_freq * math.exp(-t * 14.0) + 65.0
        phase += 2 * math.pi * f / SR
        env = math.exp(-t * 18.0)
        out.append(math.sin(phase) * amp * env)
    return out


def dino_roar(base_f: float = 135.0, dur: float = 0.42, growl: float = 0.32) -> list[float]:
    rng = random.Random(int(base_f * 100))
    n = int(SR * dur)
    out = []
    phase = 0.0
    sub_phase = 0.0
    for i in range(n):
        u = i / max(1, n - 1)
        f = base_f * (1.25 - 0.55 * u) + 18.0 * math.sin(2 * math.pi * 16.0 * (i / SR))
        phase += 2 * math.pi * f / SR
        sub_phase += 2 * math.pi * (f * 0.52) / SR
        env = min(1.0, u / 0.10) * math.exp(-max(0.0, u - 0.35) * 2.8)
        raw = 0.55 * math.sin(phase) + 0.35 * math.sin(sub_phase) + growl * (rng.uniform(-1, 1))
        out.append(max(-1.0, min(1.0, raw * 0.78 * env)))
    return out


def water_splash() -> list[float]:
    return chirp(340, 880, 0.09) + silence(0.02) + chirp(480, 1180, 0.09) + tone(1320, 0.07, 0.45, "sine")


def wing_screech() -> list[float]:
    return chirp(950, 1780, 0.14, 0.52) + chirp(1780, 840, 0.18, 0.48)


def crystal_shimmer() -> list[float]:
    return tone(1046, 0.06, 0.48, "sine") + tone(1318, 0.06, 0.52, "sine") + tone(1760, 0.08, 0.55, "sine") + tone(2093, 0.14, 0.58, "sine")


def make_system_sfx():
    system = {
        "shake.wav": chirp(260, 740, 0.11, 0.55) + tone(880, 0.07, 0.45, "tri"),
        "catch.wav": tone(523.25, 0.09, 0.5) + tone(659.25, 0.09, 0.5) + tone(783.99, 0.09, 0.55) + tone(1046.5, 0.24, 0.65),
        "spin.wav": chirp(420, 960, 0.16, 0.45) + chirp(960, 520, 0.14, 0.40) + chirp(520, 1240, 0.20, 0.55),
        "battle_go.wav": tone(440, 0.09, 0.45, "square") + silence(0.06) + tone(440, 0.09, 0.45, "square") + silence(0.06) + tone(880, 0.22, 0.6),
        "win.wav": tone(587.33, 0.09, 0.5) + tone(739.99, 0.09, 0.5) + tone(880.0, 0.09, 0.55) + tone(1174.66, 0.28, 0.65),
        "vol.wav": tone(880.0, 0.07, 0.55),
        "drum.wav": drum_hit(240.0, 0.14, 0.8) + tone(523.25, 0.05, 0.35),
        "twirl.wav": chirp(600, 1320, 0.14, 0.5) + tone(1318.5, 0.09, 0.45, "sine"),
        "heart.wav": tone(659.25, 0.07, 0.45, "sine") + tone(880.0, 0.07, 0.5, "sine") + tone(1174.66, 0.14, 0.55, "sine"),
        "radar.wav": tone(880.0, 0.06, 0.40, "sine") + silence(0.18) + tone(1174.66, 0.06, 0.45, "sine") + silence(0.14) + chirp(900, 1480, 0.14, 0.55),
        "radar_rare.wav": tone(880.0, 0.06, 0.42, "sine") + silence(0.15) + tone(1174.66, 0.06, 0.48) + silence(0.12) + tone(1318.5, 0.07, 0.52) + tone(1567.98, 0.07, 0.55) + tone(2093.0, 0.16, 0.60, "sine"),
        "radar_ping.wav": tone(987.77, 0.055, 0.36, "sine") + tone(1318.5, 0.045, 0.22, "sine"),
        "radar_miss.wav": tone(523.25, 0.09, 0.40, "sine") + silence(0.03) + chirp(466.16, 349.23, 0.18, 0.38),
        "escape.wav": chirp(660, 1240, 0.11, 0.42) + chirp(1240, 280, 0.24, 0.48) + silence(0.04) + tone(330.0, 0.08, 0.35, "sine"),
        "boss_alarm.wav": chirp(440, 680, 0.14, 0.55) + silence(0.06) + chirp(520, 820, 0.14, 0.60) + silence(0.06) + chirp(660, 1180, 0.22, 0.65),
        "super_hit.wav": chirp(360, 1280, 0.11, 0.60) + tone(1046.5, 0.06, 0.52) + tone(1567.98, 0.10, 0.58, "sine"),
    }
    for name, samples in system.items():
        p = SFX_DIR / name
        write_wav(p, samples)
        print(f"[SFX] {name}: {len(samples) / SR:.2f}s ({p.stat().st_size / 1024:.1f} KB)")


CREATURES_24 = [
    ("dino_trex",             "티라노사우루스! 크아앙!",      lambda: dino_roar(128, 0.44, 0.35)),
    ("dino_triceratops",      "트리케라톱스! 쿵쿵 돌진!",     lambda: drum_hit(150, 0.14) + dino_roar(142, 0.34, 0.25)),
    ("dino_brachiosaurus",    "브라키오사우루스! 우우웅!",    lambda: chirp(150, 240, 0.24, 0.55) + chirp(240, 140, 0.24, 0.50)),
    ("dino_stegosaurus",      "스테고사우루스! 꼬리 팍!",     lambda: dino_roar(165, 0.32, 0.22) + chirp(320, 680, 0.10)),
    ("dino_velociraptor",     "벨로시랩터! 키이이익!",        lambda: chirp(680, 1480, 0.14) + chirp(1280, 620, 0.16)),
    ("dino_ankylosaurus",     "안킬로사우루스! 철퇴 쾅!",     lambda: drum_hit(130, 0.16) + dino_roar(120, 0.30, 0.28)),
    ("dino_pteranodon",       "프테라노돈! 끼야악!",          wing_screech),
    ("dino_spinosaurus",      "스피노사우루스! 크르릉!",      lambda: dino_roar(132, 0.40, 0.32)),
    ("dino_mosasaurus",       "모사사우루스! 첨벙!",          lambda: water_splash() + dino_roar(125, 0.28, 0.25)),
    ("dino_pachycephalo",     "파키케팔로! 박치기 탕!",       lambda: drum_hit(210, 0.12) + dino_roar(180, 0.26, 0.24)),
    ("dino_parasaurolophus",  "파라사우롤로푸스! 뿌우!",      lambda: tone(293, 0.18, 0.55) + tone(349, 0.22, 0.52, "sine")),
    ("dino_diplodocus",       "디플로도쿠스! 긴 꼬리 휙!",    lambda: chirp(220, 520, 0.16) + dino_roar(155, 0.24, 0.18)),
    ("dino_allosaurus",       "알로사우루스! 크앙!",          lambda: dino_roar(148, 0.36, 0.30)),
    ("dino_carnotaurus",      "카르노타우루스! 황소 돌진!",   lambda: dino_roar(136, 0.36, 0.30)),
    ("dino_dilophosaurus",    "딜로포사우루스! 목도리 짠!",   lambda: chirp(560, 1280, 0.14) + chirp(920, 460, 0.16)),
    ("dino_iguanodon",        "이구아노돈! 엄지 척!",         lambda: dino_roar(170, 0.28, 0.20) + tone(880, 0.09, 0.48)),
    ("dino_compsognathus",    "콤프소그나투스! 찍찍!",        lambda: chirp(980, 1680, 0.09) + silence(0.03) + chirp(1020, 1740, 0.09)),
    ("dino_therizinosaurus",  "테리지노사우루스! 쉭쉭!",      lambda: chirp(1200, 380, 0.13) + silence(0.03) + chirp(1320, 420, 0.13)),
    ("dino_plesiosaurus",     "플레시오사우루스! 출렁!",      lambda: water_splash() + tone(523, 0.14, 0.45, "sine")),
    ("dino_mammoth",          "맘모스! 뿌우우!",              lambda: chirp(240, 680, 0.20, 0.6) + chirp(680, 480, 0.18, 0.55)),
    ("dino_boss_megatrex",    "거대 보스! 메가 티렉스!",      lambda: dino_roar(102, 0.48, 0.38)),
    ("dino_boss_giganoto",    "거대 보스! 기가노토사우루스!", lambda: dino_roar(110, 0.46, 0.36)),
    ("dino_boss_crystal_rex", "거대 보스! 크리스탈 렉스!",    lambda: crystal_shimmer() + dino_roar(114, 0.42, 0.34)),
    ("dino_boss_megalodon",   "바다 보스! 메갈로돈!",         lambda: water_splash() + dino_roar(98, 0.44, 0.34)),
]


def main():
    parser = argparse.ArgumentParser(description="Build WatchMon WAV SFX & creature calls")
    parser.add_argument("--ko-tts", action="store_true", help="Append macOS Korean TTS voice (macOS only)")
    args = parser.parse_args()

    make_system_sfx()
    total_kb = 0.0
    for rid, ko_text, sfx_fn in CREATURES_24:
        samples = sfx_fn()
        if args.ko_tts:
            tts = say_ko_macos(ko_text)
            if tts:
                samples = samples + silence(0.05) + tts
        out_path = SFX_DIR / f"v_{rid}.wav"
        write_wav(out_path, samples)
        kb = out_path.stat().st_size / 1024.0
        total_kb += kb
        print(f"[VOICE] {out_path.name}: {len(samples) / SR:.2f}s ({kb:.1f} KB)")
    print(f"Done! Generated 16 system SFX + {len(CREATURES_24)} creature WAVs ({total_kb / 1024.0:.2f} MB)")


if __name__ == "__main__":
    main()
