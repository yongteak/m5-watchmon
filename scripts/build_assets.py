#!/usr/bin/env python3
"""Build M5Stack StopWatch assets inside Docker:
1) Anti-aliased Korean + ASCII VLW fonts (kr22.vlw, kr32.vlw) from bundled OFL font (Pretendard-Bold.otf)
2) Pure-black AMOLED-optimized baseline JPEGs for creatures (img, thumb, mini) and trainers
"""
import glob
import os
import struct
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageOps

WORKSPACE = Path("/workspace")
RAW_DIR = WORKSPACE / "assets" / "raw"
DATA_DIR = WORKSPACE / "data"
FONT_OUT = DATA_DIR / "fonts"
IMG_OUT = DATA_DIR / "img"
THUMB_OUT = DATA_DIR / "thumb"
MINI_OUT = DATA_DIR / "mini"
TRAINER_OUT = DATA_DIR / "trainer"

# Base ASCII + common Korean UI syllables (all src/*.h and src/*.cpp glyphs are also auto-collected!)
BASE_TEXT = """
 !"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~
★☆▶◀▲▼♥♡!?~-+()[]/%:.,
시작도감잡기뒤로다음장도망처음으로능력치말풍선대결취소확인모두지우기
헌터볼탐색출현야생흔들어번횟수성공잡았다실패다시도전친구랑같이
힘속도웃김목소리별등급레전더리레어일반황금보스왕관종마리공룡
내꺼다와우최고승리무승부차례준비땅흔들기파워점수결과보기
화면을톡누르면돌아간다꾹사진바꾸기초안만지면꺼짐켜기끄기
저장기록초기화노랑파랑빨강버튼눌러주세요잠시만요소리재생
"""


def find_korean_font():
    candidates = [
        "/workspace/assets/fonts/Pretendard-Bold.otf",
        "/workspace/assets/fonts/Pretendard-Bold.ttf",
        "/workspace/assets/fonts/NotoSansKR-Bold.ttf",
        "/workspace/assets/fonts/NanumGothicBold.ttf",
    ]
    for path in candidates:
        if os.path.exists(path):
            return path
    # Fallback: any .otf/.ttf/.ttc placed in assets/fonts
    for ext in ("*.otf", "*.ttf", "*.ttc"):
        found = sorted(glob.glob(str(WORKSPACE / "assets" / "fonts" / ext)))
        if found:
            return found[0]
    raise FileNotFoundError("No Korean font found in /workspace/assets/fonts")


def generate_vlw(ttf_path: str, size: int, out_path: Path, chars: list[str], ttc_index: int = 0):
    try:
        font = ImageFont.truetype(ttf_path, size=size, index=ttc_index)
    except Exception:
        font = ImageFont.truetype(ttf_path, size=size, index=0)

    ascent, descent = font.getmetrics()
    glyphs = []

    unique_codes = sorted({ord(ch) for ch in chars if 0x20 <= ord(ch) <= 0xFFFF})
    for code in unique_codes:
        ch = chr(code)
        adv = max(1, int(round(font.getlength(ch))))
        if code == 0x20:
            glyphs.append((code, 0, 0, adv, 0, 0, b""))
            continue

        pad = size
        canvas_w = size * 3
        canvas_h = size * 3
        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)
        baseline_y = pad + ascent
        draw.text((pad, baseline_y), ch, fill=255, font=font, anchor="ls")
        bbox = img.getbbox()
        if bbox is None:
            glyphs.append((code, 0, 0, adv, 0, 0, b""))
            continue

        x0, y0, x1, y1 = bbox
        w = x1 - x0
        h = y1 - y0
        if w > 255 or h > 255:
            continue

        dx = max(-128, min(127, x0 - pad))
        dy = baseline_y - y0
        cropped = img.crop((x0, y0, x1, y1))
        bmp = cropped.tobytes()
        glyphs.append((code, h, w, min(255, adv), dy, dx, bmp))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(struct.pack(">6i", len(glyphs), 11, size, 0, ascent, descent))
        for code, h, w, adv, dy, dx, _ in glyphs:
            f.write(struct.pack(">7i", code, h, w, adv, dy, dx, 0))
        for _, _, _, _, _, _, bmp in glyphs:
            if bmp:
                f.write(bmp)

    print(f"[VLW] {out_path.name}: {len(glyphs)} glyphs, {out_path.stat().st_size / 1024:.1f} KB")


def crush_black_and_save(src: Path, dst: Path, size: int, quality: int = 86, circular_fade: bool = False):
    img = Image.open(src).convert("RGB")
    img = ImageOps.fit(img, (size, size), method=Image.Resampling.LANCZOS)

    px = img.load()
    cx = size / 2.0
    cy = size / 2.0
    r_inner = size * 0.43
    r_outer = size * 0.50

    for y in range(size):
        for x in range(size):
            r, g, b = px[x, y]
            if r < 14 and g < 14 and b < 14:
                r = g = b = 0
            if circular_fade:
                dist = ((x - cx) ** 2 + (y - cy) ** 2) ** 0.5
                if dist >= r_outer:
                    r = g = b = 0
                elif dist > r_inner:
                    t = 1.0 - (dist - r_inner) / (r_outer - r_inner)
                    r = int(r * t)
                    g = int(g * t)
                    b = int(b * t)
            px[x, y] = (r, g, b)

    dst.parent.mkdir(parents=True, exist_ok=True)
    img.save(dst, format="JPEG", quality=quality, progressive=False, optimize=True, subsampling="4:2:0")
    print(f"[IMG] {dst.relative_to(DATA_DIR)} ({size}x{size}, {dst.stat().st_size / 1024:.1f} KB)")


def main():
    font_path = find_korean_font()
    print(f"Using Korean font: {font_path}")

    extra_chars = []
    for src_file in sorted((WORKSPACE / "src").glob("*.*")):
        if src_file.suffix in (".h", ".hpp", ".c", ".cpp"):
            extra_chars.append(src_file.read_text(encoding="utf-8", errors="ignore"))
    chars = list(BASE_TEXT + "".join(extra_chars))

    ttc_idx = 6 if font_path.lower().endswith(".ttc") else 0
    generate_vlw(font_path, 22, FONT_OUT / "kr22.vlw", chars, ttc_index=ttc_idx)
    generate_vlw(font_path, 32, FONT_OUT / "kr32.vlw", chars, ttc_index=ttc_idx)

    raw_files = sorted(glob.glob(str(RAW_DIR / "*.*")))
    for fp in raw_files:
        src = Path(fp)
        stem = src.stem.lower()
        if stem.startswith("trainer_"):
            crush_black_and_save(src, TRAINER_OUT / f"{stem}.jpg", size=224, quality=88, circular_fade=True)
        else:
            crush_black_and_save(src, IMG_OUT / f"{stem}.jpg", size=184, quality=88, circular_fade=True)
            crush_black_and_save(src, THUMB_OUT / f"{stem}.jpg", size=100, quality=86, circular_fade=True)
            crush_black_and_save(src, MINI_OUT / f"{stem}.jpg", size=64, quality=86, circular_fade=True)


if __name__ == "__main__":
    main()
