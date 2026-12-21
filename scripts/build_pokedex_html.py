#!/usr/bin/env python3
"""Generate an interactive, self-contained HTML Pokedex (docs/pokedex.html) directly from src/roster.h (SSOT)."""
import html
import json
import re
from pathlib import Path

PROJECT_DIR = Path(__file__).resolve().parent.parent
ROSTER_H = PROJECT_DIR / "src" / "roster.h"
OUT_HTML = PROJECT_DIR / "docs" / "pokedex.html"


def parse_roster(path: Path) -> list[dict]:
    src = path.read_text(encoding="utf-8")
    m = re.search(r"static constexpr BrainrotSpec ROSTER\[\] = \{(.*?)\n\};", src, re.S)
    if not m:
        raise RuntimeError("Could not find ROSTER[] in src/roster.h")
    body = m.group(1)

    entry_re = re.compile(
        r'\{\s*'
        r'"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*'
        r'"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*'
        r'"([^"]+)"\s*,\s*'
        r'(\d+)\s*,\s*(true|false)\s*,\s*ThemeKind::(\w+)\s*,\s*CaptureAction::(\w+)\s*,\s*AccessoryKind::(\w+)\s*,\s*'
        r'(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*0x([0-9A-Fa-f]+)\s*'
        r'\}',
        re.S,
    )

    items = []
    for idx, em in enumerate(entry_re.finditer(body), start=1):
        items.append({
            "num": idx,
            "id": em.group(1),
            "name": em.group(2),
            "shortName": em.group(3),
            "itName": em.group(4),
            "tag": em.group(5),
            "quote": em.group(6),
            "quote2": em.group(7),
            "hint": em.group(8),
            "rarity": int(em.group(9)),
            "isBoss": em.group(10) == "true",
            "theme": em.group(11),
            "action": em.group(12),
            "accessory": em.group(13),
            "power": int(em.group(14)),
            "speed": int(em.group(15)),
            "funny": int(em.group(16)),
            "voice": int(em.group(17)),
            "accent": f"#{em.group(18)}",
        })
    return items


def build_html(items: list[dict]) -> str:
    reg_n = sum(1 for x in items if not x["isBoss"])
    boss_n = sum(1 for x in items if x["isBoss"])
    shake_n = sum(1 for x in items if x["action"] == "SHAKE")
    drum_n = sum(1 for x in items if x["action"] == "DRUM_TAP")
    twirl_n = sum(1 for x in items if x["action"] == "TWIRL")

    data_json = json.dumps(items, ensure_ascii=False)

    return f"""<!DOCTYPE html>
<html lang="ko">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0" />
<title>WatchMon 도감 (일반 {reg_n} + 거대 보스 {boss_n} = 총 {len(items)}종)</title>
<style>
  :root {{
    --bg: #000000;
    --surface: #161618;
    --surface-2: #1f1f23;
    --border: #2c2c30;
    --text: #f5f5f7;
    --muted: #8e8e93;
    --yellow: #ffd60a;
    --blue: #64d2ff;
    --green: #30d158;
    --purple: #bf5af2;
    --gold: #ff9f0a;
    --red: #ff453a;
  }}
  * {{ box-sizing: border-box; margin: 0; padding: 0; }}
  body {{
    background: var(--bg);
    color: var(--text);
    font-family: -apple-system, BlinkMacSystemFont, "Apple SD Gothic Neo", "Pretendard", sans-serif;
    line-height: 1.5;
    padding: 32px 20px 64px;
  }}
  .wrap {{ max-width: 1240px; margin: 0 auto; }}
  header {{
    display: flex;
    flex-wrap: wrap;
    align-items: flex-end;
    justify-content: space-between;
    gap: 16px;
    padding-bottom: 24px;
    border-bottom: 1px solid var(--border);
    margin-bottom: 24px;
  }}
  .title-block h1 {{
    font-size: 28px;
    font-weight: 700;
    letter-spacing: -0.02em;
  }}
  .title-block p {{
    color: var(--muted);
    font-size: 14px;
    margin-top: 6px;
  }}
  .stats-row {{
    display: flex;
    flex-wrap: wrap;
    gap: 10px;
  }}
  .stat-pill {{
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 14px;
    padding: 8px 14px;
    font-size: 13px;
    color: var(--muted);
  }}
  .stat-pill strong {{ color: var(--text); font-weight: 600; }}
  .stat-pill.boss strong {{ color: var(--gold); }}

  .controls {{
    display: flex;
    flex-wrap: wrap;
    gap: 10px;
    align-items: center;
    margin-bottom: 24px;
  }}
  .search {{
    flex: 1 1 240px;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 14px;
    color: var(--text);
    font-size: 14px;
    padding: 10px 14px;
    outline: none;
  }}
  .search:focus {{ border-color: var(--blue); }}
  .chips {{
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
  }}
  .chip {{
    background: var(--surface);
    border: 1px solid var(--border);
    color: var(--muted);
    border-radius: 999px;
    padding: 8px 14px;
    font-size: 13px;
    cursor: pointer;
    transition: 0.15s ease;
  }}
  .chip:hover {{ color: var(--text); border-color: #48484a; }}
  .chip.active {{
    background: var(--text);
    color: #000;
    border-color: var(--text);
    font-weight: 600;
  }}
  .chip.boss.active {{
    background: var(--gold);
    color: #000;
    border-color: var(--gold);
  }}
  .chip.mc.active {{
    background: var(--green);
    color: #000;
    border-color: var(--green);
  }}
  .card.mc {{
    border-color: rgba(48, 209, 88, 0.40);
    background: linear-gradient(180deg, #0d1d13 0%, #161618 55%);
  }}
  .badge.mc {{ background: rgba(48, 209, 88, 0.18); color: var(--green); }}

  .count-line {{
    font-size: 13px;
    color: var(--muted);
    margin-bottom: 16px;
  }}

  .grid {{
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(268px, 1fr));
    gap: 16px;
  }}
  .card {{
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 22px;
    padding: 18px;
    display: flex;
    flex-direction: column;
    gap: 12px;
    transition: transform 0.16s ease, border-color 0.16s ease;
  }}
  .card:hover {{
    transform: translateY(-2px);
    border-color: #48484a;
  }}
  .card.boss {{
    border-color: rgba(255, 159, 10, 0.45);
    background: linear-gradient(180deg, #1d170c 0%, #161618 55%);
  }}
  .card-top {{
    display: flex;
    align-items: center;
    justify-content: space-between;
    font-size: 12px;
  }}
  .num {{
    color: var(--muted);
    font-variant-numeric: tabular-nums;
    font-weight: 600;
  }}
  .badges {{
    display: flex;
    gap: 6px;
    align-items: center;
  }}
  .badge {{
    padding: 3px 8px;
    border-radius: 999px;
    font-size: 11px;
    font-weight: 600;
    background: var(--surface-2);
    color: var(--text);
  }}
  .badge.boss {{ background: rgba(255, 159, 10, 0.2); color: var(--gold); }}
  .badge.r3 {{ color: var(--purple); }}
  .badge.r2 {{ color: var(--blue); }}
  .badge.r1 {{ color: var(--green); }}

  .portrait-wrap {{
    display: flex;
    justify-content: center;
    align-items: center;
    background: #000;
    border-radius: 18px;
    padding: 12px;
    position: relative;
  }}
  .portrait-wrap img {{
    width: 156px;
    height: 156px;
    object-fit: contain;
    border-radius: 50%;
    display: block;
  }}
  .voice-btn {{
    position: absolute;
    right: 10px;
    bottom: 10px;
    background: rgba(28, 28, 30, 0.9);
    border: 1px solid var(--border);
    color: var(--text);
    border-radius: 999px;
    padding: 5px 10px;
    font-size: 12px;
    cursor: pointer;
  }}
  .voice-btn:hover {{ border-color: var(--yellow); color: var(--yellow); }}
  .voice-btn.playing {{ border-color: var(--green); color: var(--green); }}

  .names h2 {{
    font-size: 16px;
    font-weight: 700;
    color: var(--text);
  }}
  .card.boss .names h2 {{ color: var(--gold); }}
  .it-name {{
    font-size: 12px;
    color: var(--muted);
    margin-top: 2px;
  }}
  .meta-line {{
    display: flex;
    justify-content: space-between;
    font-size: 12px;
    color: var(--muted);
    margin-top: 6px;
  }}

  .quotes {{
    background: rgba(255,255,255,0.03);
    border-radius: 12px;
    padding: 10px 12px;
    font-size: 12px;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }}
  .q1 {{ color: var(--text); }}
  .q2 {{ color: var(--green); }}
  .hint {{ color: var(--muted); font-size: 11px; margin-top: 2px; }}

  .stats {{
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 6px 12px;
    font-size: 11px;
  }}
  .srow {{
    display: flex;
    align-items: center;
    gap: 6px;
  }}
  .srow span.lbl {{ width: 32px; color: var(--muted); }}
  .sbar {{
    flex: 1;
    height: 6px;
    background: #242426;
    border-radius: 99px;
    overflow: hidden;
  }}
  .sfill {{
    height: 100%;
    border-radius: 99px;
    background: var(--yellow);
  }}
  .card.boss .sfill {{ background: var(--gold); }}
  .sval {{ width: 16px; text-align: right; color: var(--text); font-variant-numeric: tabular-nums; }}
  .notice-banner {{
    background: rgba(255, 214, 10, 0.08);
    border: 1px solid rgba(255, 214, 10, 0.28);
    border-radius: 12px;
    padding: 10px 14px;
    margin-bottom: 18px;
    font-size: 12px;
    color: var(--muted);
    display: flex;
    align-items: center;
    gap: 8px;
  }}
  .notice-banner strong {{ color: var(--yellow); font-weight: 600; }}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div class="title-block">
      <h1>WatchMon 통합 도감 (총 {len(items)}종)</h1>
      <p>일반 {reg_n}종 / 거대 보스 {boss_n}종 | <code>src/roster.h</code> 자동 생성 (SSOT)</p>
    </div>
    <div class="stats-row">
      <div class="stat-pill">일반 <strong>{reg_n}</strong></div>
      <div class="stat-pill boss">전용 보스 <strong>{boss_n}</strong></div>
      <div class="stat-pill">흔들기 <strong>{shake_n}</strong> | 톡톡 <strong>{drum_n}</strong> | 빙글 <strong>{twirl_n}</strong></div>
    </div>
  </header>

  <div class="controls">
    <input id="search" class="search" type="search" placeholder="이름, 영문명, 태그, 힌트 검색..." />
    <div class="chips" id="chips">
      <button class="chip active" data-filter="all">전체 ({len(items)})</button>
      <button class="chip" data-filter="regular">일반 ({reg_n})</button>
      <button class="chip boss" data-filter="boss">전용 보스 ({boss_n})</button>
      <button class="chip" data-filter="r3">★★★</button>
      <button class="chip" data-filter="r2">★★</button>
      <button class="chip" data-filter="r1">★</button>
      <button class="chip" data-filter="SHAKE">흔들기</button>
      <button class="chip" data-filter="DRUM_TAP">북 톡톡</button>
      <button class="chip" data-filter="TWIRL">빙글 돌리기</button>
    </div>
  </div>

  <div class="count-line" id="countLine"></div>
  <main class="grid" id="grid"></main>
</div>

<script>
const ROSTER = {data_json};
const ACTION_KO = {{ SHAKE: "흔들기", DRUM_TAP: "북 톡톡", TWIRL: "빙글 돌리기" }};
const ACC_KO = {{ CROWN: "왕관", STAR_HALO: "별링", RIBBON: "리본", SUNGLASSES: "선글라스" }};

let activeFilter = "all";
let currentAudio = null;
let currentBtn = null;

function stars(n) {{ return "★".repeat(n); }}

function playVoice(id, btn) {{
  if (currentAudio) {{
    currentAudio.pause();
    if (currentBtn) currentBtn.classList.remove("playing");
  }}
  const audio = new Audio(`../data/sfx/v_${{id}}.wav`);
  currentAudio = audio;
  currentBtn = btn;
  btn.classList.add("playing");
  audio.onended = () => btn.classList.remove("playing");
  audio.onerror = () => {{ btn.classList.remove("playing"); alert("WAV 파일을 찾을 수 없습니다: data/sfx/v_" + id + ".wav"); }};
  audio.play();
}}

function matches(item, q) {{
  if (activeFilter === "regular" && item.isBoss) return false;
  if (activeFilter === "boss" && !item.isBoss) return false;
  if (activeFilter === "r3" && item.rarity !== 3) return false;
  if (activeFilter === "r2" && item.rarity !== 2) return false;
  if (activeFilter === "r1" && item.rarity !== 1) return false;
  if (["SHAKE", "DRUM_TAP", "TWIRL"].includes(activeFilter) && item.action !== activeFilter) return false;
  if (!q) return true;
  const hay = `${{item.num}} ${{item.id}} ${{item.name}} ${{item.shortName}} ${{item.itName}} ${{item.tag}} ${{item.hint}}`.toLowerCase();
  return hay.includes(q);
}}

function render() {{
  const q = document.getElementById("search").value.trim().toLowerCase();
  const list = ROSTER.filter(it => matches(it, q));
  document.getElementById("countLine").textContent = `표시 중: ${{list.length}} / ${{ROSTER.length}}종 (카드 내 🔊 버튼으로 사운드 재생)`;

  const grid = document.getElementById("grid");
  grid.innerHTML = list.map(it => `
    <article class="card ${{it.isBoss ? "boss" : ""}}">
      <div class="card-top">
        <span class="num">#${{String(it.num).padStart(2, "0")}} | ${{it.id}}</span>
        <div class="badges">
          ${{it.isBoss ? '<span class="badge boss">BOSS</span>' : ''}}
          <span class="badge r${{it.rarity}}">${{stars(it.rarity)}}</span>
          <span class="badge">${{ACTION_KO[it.action]}}</span>
        </div>
      </div>
      <div class="portrait-wrap">
        <img src="../data/img/${{it.id}}.jpg" alt="${{it.name}}" loading="lazy" />
        <button class="voice-btn" onclick="playVoice('${{it.id}}', this)">🔊 보이스</button>
      </div>
      <div class="names">
        <h2>${{it.name}}</h2>
        <div class="it-name">${{it.itName}}</div>
        <div class="meta-line">
          <span>${{it.tag}}</span>
          <span>Lv4 소품: ${{ACC_KO[it.accessory]}}</span>
        </div>
      </div>
      <div class="quotes">
        <div class="q1">Lv1: “${{it.quote}}”</div>
        <div class="q2">Lv2: “${{it.quote2}}”</div>
        <div class="hint">도감 힌트: ${{it.hint}}</div>
      </div>
      <div class="stats">
        <div class="srow"><span class="lbl">힘</span><div class="sbar"><div class="sfill" style="width:${{it.power*10}}%"></div></div><span class="sval">${{it.power}}</span></div>
        <div class="srow"><span class="lbl">속도</span><div class="sbar"><div class="sfill" style="width:${{it.speed*10}}%"></div></div><span class="sval">${{it.speed}}</span></div>
        <div class="srow"><span class="lbl">웃김</span><div class="sbar"><div class="sfill" style="width:${{it.funny*10}}%"></div></div><span class="sval">${{it.funny}}</span></div>
        <div class="srow"><span class="lbl">목소리</span><div class="sbar"><div class="sfill" style="width:${{it.voice*10}}%"></div></div><span class="sval">${{it.voice}}</span></div>
      </div>
    </article>
  `).join("");
}}

document.getElementById("chips").addEventListener("click", (e) => {{
  const btn = e.target.closest(".chip");
  if (!btn) return;
  document.querySelectorAll(".chip").forEach(c => c.classList.remove("active"));
  btn.classList.add("active");
  activeFilter = btn.dataset.filter;
  render();
}});
document.getElementById("search").addEventListener("input", render);
render();
</script>
</body>
</html>
"""


def main():
    items = parse_roster(ROSTER_H)
    OUT_HTML.write_text(build_html(items), encoding="utf-8")
    print(f"[Pokedex] Generated {OUT_HTML} ({len(items)} species)")


if __name__ == "__main__":
    main()
