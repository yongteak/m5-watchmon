# 능동 레이더 발견 확률 수학적 공리 명세 (`ARDM v1.0`)

- **문서 위치**: `docs/RADAR-PROBABILITY-MODEL.md`
- **기준 구현**: [`src/game_logic.h`](../src/game_logic.h) · [`src/main.cpp`](../src/main.cpp)
- **자동 검증**: [`test/test_game_logic.cpp`](../test/test_game_logic.cpp) (`./dev.sh test`, 공리 단위 테스트 2종 포함 10/10 PASS)
- **작성일**: 2026-12-07

---

## 1. 설계 목적
기존 고정 확률(65% / 움직임 85% / 2회 꽝 100%) 방식에서는 화면만 쳐다보고 있어도 65%로 쉽게 발견되어 **레이더 구간이 지루해지고**, `시작` 연타만으로 도감이 빠르게 소진되는 문제가 있었다.

**능동 레이더 발견 모델(Active Radar Discovery Model, `ARDM v1.0`)**은 다음 6가지 수학적 공리(Axiom)를 엄격히 만족하는 폐형식(closed-form) 확률 함수를 정의한다.

---

## 2. 상태 변수 정의

| 기호 | 코드 변수 | 정의 및 범위 |
| :---: | :--- | :--- |
| $t$ | `tNorm` | 정규화된 레이더 탐색 진행도, $t = \text{clamp}(\text{elapsed} / T_{\text{resolve}},\ 0,\ 1)$ ($T_{\text{resolve}} = 7.0\text{ s}$) |
| $E$ | `scanShakeEnergy` | 현재 탐색 중 데드존($\theta_0 = 0.32g$)을 초과한 누적 흔들기 에너지, $E \ge 0$ |
| $H_s$ | `scanSpamHeat` | 연타 피로도(Spam Heat), 탐색 시작 시 $H_s' = \min(8.0,\ H_s e^{-\Delta t / 60} + 1.0)$ |
| $h_s$ | `excess` | 초과 연타 부하, $h_s = \max(0,\ H_s - 1.0)$ *(휴식 후 첫 탐색은 $h_s = 0$)* |
| $H_f$ | `scanFoundHeat` | 발견 직후 쿨다운 열(Post-Find Heat), NVS(`u{n}_fh`) 영속 저장, $H_f \in [0,\ 4.0]$ |
| $c$ | `scanCaughtSnapshot` | 현재 유저의 도감 수집 종 수, $c \in [0,\ N]$ ($N = \text{ROSTER\_COUNT} = 62$) |
| $m$ | `missStreak` | 연속 미발견 횟수, $m \in \mathbb{Z}_{\ge 0}$ |

---

## 3. 수학적 공리 (Formal Axioms A1–A6)

### 공리 1 (절대 유계 · 90% 상한 공리 — Strict Open-Topped Bounds)
$$\forall (t, E, H_s, H_f, c, m),\qquad 1\% \le P_{\text{find}} \le 90\%$$
* 일반 플레이에서 **100% 확정 발견은 존재하지 않으며**, 최대 도달 확률은 엄격히 **`90%`**로 제한된다 *(개발자 디버그 토글 `항상 발견` / `황금 보스 강제` ON 시에만 예외)*.

### 공리 2 (무동작 저확률 공리 — Passive Starvation)
$$E = 0 \implies P_{\text{find}}(t, 0, \dots) \le 30\% \quad (\text{즉, } P_{\text{miss}} \ge 70\%)$$
* 시작 시점($t=0, E=0$)에는 **`1%`**에서 출발해 $t \to 1$로 천천히 흐르며, 화면만 보고 흔들지 않으면 최대 `28%`(미발견 확률 $\ge 72\%$)를 넘지 못한다.

### 공리 3 (능동 흔들기 단조 증가 및 수확 체감 공리 — Concave Active Gain)
$$\frac{\partial P}{\partial E} > 0, \qquad \frac{\partial^2 P}{\partial E^2} < 0 \quad (\forall E \ge 0)$$
* 데드존($\theta_0 = 0.32g$) 이상의 힘찬 흔들기는 확률을 단조 증가시키되, 지수 포화($1 - e^{-E/K}$)를 따라 초반 반응은 시원하고 후반에는 `90%` 상한에 부드럽게 수렴한다.

### 공리 4 (연타 감쇠 공리 — Anti-Spam Fatigue)
$$\frac{\partial P}{\partial h_s} < 0$$
* 짧은 간격($\Delta t \ll 60\text{ s}$)으로 `시작`을 반복하면 초과 부하 $h_s$가 누적되어 **기본 드리프트와 흔들기 최대 도달 높이 모두가 낮아진다**. 약 1~3분 쉬면 지수 감쇠($\tau_s = 60\text{ s}$)로 자연 회복된다.

### 공리 5 (발견 직후 감쇠 공리 — Post-Find Cooldown)
$$\frac{\partial P}{\partial H_f} < 0$$
* 캐릭터를 한 번 발견하면 $H_f \leftarrow \min(4.0,\ H_f + 1.0)$이 올라 직후 탐색의 확률이 낮아진다. 시간이 지나거나($\tau_f = 150\text{ s}$) 미발견 시($H_f \leftarrow 0.5 H_f$) 점차 회복된다.

### 공리 6 (도감 진행 난이도 공리 — Collection Progression Scaling)
$$\frac{\partial P}{\partial c} < 0$$
* 수집한 종 수 $c$가 늘어날수록 남은 캐릭터를 찾기가 점진적으로 어려워져 전체 62종 완성까지의 장기 재미와 수명을 확보한다.

---

## 4. 폐형식 방정식 (Closed-Form Derivation)

### 4.1 IMU 흔들기 에너지 누적
매 IMU 샘플의 가속도 크기 변화량 $\Delta a = \left|\|\vec{a}_k\| - \|\vec{a}_{k-1}\|\right|$에 대해:
$$\Delta E = \min\!\big(1.8,\ \max(0,\ \Delta a - 0.32)\big), \qquad E \leftarrow E + \Delta E$$
* 정지 상태 손떨림($\Delta a \le 0.32g$)은 $0$으로 차단되며, 단일 충격 스파이크는 $1.8$로 상한을 둔다.

### 4.2 3중 환경 감쇠 계수 ($M_{\text{env}} \in [0.14,\ 1.00]$)
$$M_{\text{spam}}(h_s) = \max\!\left(0.40,\ \frac{1}{1 + 0.30\, h_s}\right)$$
$$M_{\text{found}}(H_f) = \max\!\left(0.50,\ \frac{1}{1 + 0.25\, H_f}\right)$$
$$M_{\text{prog}}(c) = \max\!\left(0.70,\ 1 - 0.30 \left(\frac{c}{N}\right)^{0.85}\right)$$
$$M_{\text{env}} = M_{\text{spam}}(h_s) \cdot M_{\text{found}}(H_f) \cdot M_{\text{prog}}(c)$$

### 4.3 최종 실시간 발견 확률 $P_{\text{find}}(t, E)$
$$P_{\text{passive}}(t) = 1 + 27 \cdot t^{1.25} \cdot \left(0.35 + 0.65\, M_{\text{env}}\right)$$
$$P_{\text{active}}(E) = 62 \cdot M_{\text{env}} \cdot \left(1 - e^{-E / 7.5}\right)$$
$$B_{\text{miss}}(m, E) = \min(12,\ 6m) \cdot \min\!\left(1,\ \frac{E}{6.0}\right)$$
$$P_{\text{find}} = \text{clamp}\!\Big(\operatorname{round}\!\big(P_{\text{passive}}(t) + P_{\text{active}}(E) + B_{\text{miss}}(m, E)\big),\ 1,\ 90\Big)$$

### 4.4 공리 충족 증명 요약
1. **A1 충족:** 최종 $\text{clamp}(\cdot, 1, 90)$으로 모든 입력에서 $1 \le P_{\text{find}} \le 90$.
2. **A2 충족:** $E = 0 \implies P_{\text{active}} = 0,\ B_{\text{miss}} = 0$. $M_{\text{env}} \le 1, t \le 1$이므로 $P_{\text{passive}}(t) \le 1 + 27 = 28\% \le 30\%$.
3. **A3 충족:** $P_{\text{active}}'(E) = \frac{62 M_{\text{env}}}{7.5} e^{-E/7.5} > 0$, $P_{\text{active}}''(E) = -\frac{62 M_{\text{env}}}{56.25} e^{-E/7.5} < 0$.
4. **A4·A5·A6 충족:** $M_{\text{spam}}, M_{\text{found}}, M_{\text{prog}}$ 각각이 $h_s, H_f, c$에 대해 단조 감소하고, $P_{\text{passive}}$와 $P_{\text{active}}$ 모두 $M_{\text{env}}$의 증가 함수이므로 성립.

---

## 5. 시나리오별 실측 수치표 ($t = 1.0$, 7.0초 도달 시점)

| 플레이 시나리오 | 환경 계수 $M_{\text{env}}$ | 가만히 보기 ($E=0$) | 가볍게 ($E=5$) | 활발히 ($E=12$) | 전력 흔들기 ($E=24$) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **초반 첫 탐색** (`0/62`, 휴식 후) | `1.00` | **28%** *(미발견 72%)* | 58% | 77% | **87%** *(상한 90%)* |
| **초반 발견 직후 재탐색** (`1/62`, 15초 후) | `0.64` | **22%** | 41% | 54% | **60%** |
| **중반 일반 탐색** (`25/62`, 휴식 후) | `0.86` | **26%** | 52% | 68% | **77%** |
| **중반 연타 스팸 4회** (`25/62`, 15초 간격) | `0.42` | **18%** | 30% | 38% | **42%** |
| **후반 완성 임박** (`55/62`, 휴식 후) | `0.73` | **23%** | 45% | 59% | **67%** |
| **후반 2연속 꽝 후 재도전** (`55/62`) | `0.63` | **21%** | 50% | 65% | **71%** |

---

## 6. UI · 오디오 · 햅틱 연동 규칙 (`src/main.cpp`, `src/audio.h`)
- **클래식 녹색 스윕 레이더 + 차분한 외곽 확률 채움 (`0.0 ~ 5.8s` 충전 구간):**
  - 기존처럼 크게 도는 녹색 원형 레이더 스코프(`r=60..134`, 동심원·십자선·3중 에메랄드 스윕 빔·블립)를 유지하면서, 바깥쪽 원형 충전 링(`r=138..145`)과 끝단 캡이 실시간 `scanDisplayProb` 보간으로 부드럽게 차오른다.
  - 중앙 순흑 허브(`r=60`)가 레이더 빔과 텍스트를 깔끔히 분리해 **`발견 확률` / `XX%`** 가독성을 100% 보장한다.
  - 힘차게 흔들 때마다(`Δa ≥ 0.72g`, 240ms) 링 바깥으로 얇은 파동 1겹 + 스파클 사운드(`playRadarShakePulse`) + 비례 진동이 즉각 반응한다.
- **차분한 최종 확률 홀드 (`5.8 ~ 8.2s`, 총 2.4초 읽기 여유):**
  - `5.8s`에 레이더 스윕이 어둡고 느리게 감속하며 흔들기 입력이 고정되어, 깜빡임 없는 중앙 허브에서 아이가 **`최종 확률` / `XX%` / `과연 나올까...?`**를 여유롭게 읽고 기대할 수 있다(부드러운 호흡 링 + 심장박동 2박자 후 `8.2s` 판정).
