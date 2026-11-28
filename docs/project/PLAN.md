# Foreshock Grid: project plan

> Every blackout has a foreshock.

Status: living document. Change it by pull request; record important decisions in [DECISIONS.md](DECISIONS.md) and every number's origin in [SOURCES.md](../research/SOURCES.md).

## 1. What it is

Foreshock Grid is the entry of a team of three Iscte students to the **MIT €100K Portugal 2027** competition.

A network of low-cost sensors installed at the distribution level of the power grid, combined with AI that detects signs of grid instability before they turn into a blackout. Alerts go to two audiences:

- **Critical sites:** hospitals, data centres, telecom operators, industry.
- **Distribution operators:** E-Redes, municipalities, energy communities.

Legal name **Foreshock Grid**, short brand **Foreshock**. A foreshock is the small tremor that comes before a large earthquake.

## 2. The problem and the evidence

- Iberian blackout, **28 April 2025, 11:33 (Portugal)**: the most severe failure of the European power system in two decades, about 60 million people affected.
- ENTSO-E final report (20 March 2026): a systemic failure of voltage control.
- Before the event: a local oscillation at **0.63 Hz** (11:03–11:08), then a large inter-area oscillation at **0.2 Hz** (11:19–11:22), Portugal time.
- INESC TEC PMUs (Porto, Málaga) recorded poorly damped frequency oscillations.
- The oscillations did not directly cause the blackout; they shaped the system state in which the voltage collapse happened. The pitch says so.
- The signals existed. What was missing was visibility and someone acting on them at the distribution level: PMU coverage was too sparse to fully reconstruct the minutes before, and distribution operators had no real-time view of small solar installations.

That gap is what Foreshock fills. Sources for every figure: [SOURCES.md](../research/SOURCES.md).

## 3. Pitch rules (never break)

- The product **detects instability and buys time to react**. It never "predicts blackouts".
- Never claim REN lacks this technology. REN has PMUs and says most expert recommendations are implemented or under way. REN is not a target customer.
- Competitors are shown honestly: Whisker Labs (US, home sensors, works with insurers, saw signals in Madrid hours before the blackout), Gridradar (Germany), FNET/GridEye (US academic network).
- Our difference: turning the signals into an actionable alert for those with most to lose on the Iberian Peninsula, a weakly interconnected grid with its own dynamics.
- Every number in the deck has a recorded source. Every simulated figure is labelled as simulation.

## 4. The competition

| Item | Detail |
|------|--------|
| Submission deadline | Sunday 6 Dec 2026, 23:59 |
| Internal target | Saturday 5 Dec 2026, evening |
| Selection notice | by 21 Dec 2026 |
| Semi-final | date not yet announced |
| Final | April 2027 (winners go to Boston in May) |
| Language | everything in English (Idea Pitch Framework, deck, video); in-person pitch |
| Enrolment certificate | each member: Iscte certificate as PDF with mobile digital signature. **Request on Monday 30 Nov.** |
| Lead promoter | first member registered on the form; receives the prize and must issue a one-off invoice: **must not be an FCT grant holder** (Art. 5.7) |
| Prizes | 1st: invited pitch at MIT $100K in Boston (travel covered) + €5,000; 2nd €3,000; 3rd €2,000 |
| Bonus | prior semi-final/final/win in a Portuguese business-idea competition (2025 to 6 Dec 2026) counts in our favour |

Scoring: 75 % idea (scientific basis 20, innovation 20, impact 15, maturity 15, plan 15, team 15) and 25 % pitch, each scored 0–5 per jury member. No external mentor, so the entry's strength is proof with public data and a working prototype. Criterion-by-criterion gaps: [REGULATION_CHECK.md](../pitch/REGULATION_CHECK.md).

## 5. Team and roles

| Role | Owns | Pitch |
|------|------|-------|
| **CTO** | sensor, firmware, real-time ingestion, overall architecture | technical part |
| **Data lead** | database, historical data pipeline, dashboard, demo video, deck design | |
| **Risk lead** | stability engine, risk model, evaluation (lead time, false alarms), business model, market figures | |

## 6. The sensor

About €30–40 per unit:

- ESP32 (Wi-Fi).
- Enclosed, CE-marked commercial 230 V → 9 V AC transformer.
- Biased voltage divider into the ADC.
- GPS module with PPS output (e.g. NEO-6M) for time sync between sensors.
- Closed enclosure.

**Safety rule (absolute):** the only thing plugged into the socket is the enclosed transformer. Nobody touches 230 V directly.

Measures frequency every mains cycle (~50 per second, from zero crossings, GPS-timestamped) and RMS voltage.

**Why 50 per second.** Public frequency data has one sample per second, so it only shows oscillations up to 0.5 Hz (Nyquist). The 0.63 Hz oscillation of 28 April is invisible in it. Voltage is measured too because the final collapse was a voltage collapse lasting about 90 seconds; frequency alone is not enough.

## 7. The software

```
sensors --MQTT--> ingest (Rust) --> time-series DB (TimescaleDB or ClickHouse)
                                                  |
                         stability engine (sliding windows 5-20 min, Prony / ARMA:
                         frequency and damping of each oscillation mode)
                                                  |
                         risk model (CUSUM / regime models + learned model)
                         -> score 0-100 with an explanation of what raised it
                                                  |
                         dashboard: sensor map, live score, alerts, "28 April reconstruction" mode
```

Jury analogy: before a stock-market crash volatility spikes; before a blackout, oscillation damping drops.

Repository layout: see [architecture overview](../architecture/OVERVIEW.md).

## 8. Data

| Use | Source | Notes |
|-----|--------|-------|
| 28 April 2025 frequency | Energy-Charts API (Fraunhofer ISE) | CC BY 4.0, measured in Germany |
| 28 April 2025 (backup) | Gridradar | request by email for academic use |
| Normal behaviour, false alarms | KIT open frequency database | 2017–2020, 1 s, includes Portugal |
| Normal behaviour, false alarms | NESO (GB) historic frequency | 1 s |
| Calibration | ENTSO-E reports | |
| Second test event | Iberian system separation, 24 July 2021 | |

Large data files never go into version control; their origin is recorded in [`data/README.md`](../../data/README.md).

**The three numbers to present:**

1. Minutes before the blackout that the score crosses the threshold.
2. False alarms per month on normal data.
3. Known events detected.

## 9. Submission week

| Day | Risk lead | Data lead | CTO |
|-----|-----------|-----------|-----|
| **Sun 29 Nov (decision day)** | Fetch 28 April frequency from Energy-Charts; check whether the 0.2 Hz oscillation shows | Download KIT and NESO; get the DB running | Order parts (Portuguese shop, fast delivery); sensor schematic; email Gridradar |
| **Mon 30 Nov** | **All three request the enrolment certificate.** First mode estimator | Load history | MQTT ingestion writing to the DB |
| **Tue 1 – Wed 2 Dec** | Finish score; measure false alarms; test 2021 event | Dashboard with 28 April reconstruction | Build sensor and firmware |
| **Thu 3 Dec** | | | Live sensor → dashboard |
| | Team writes the Idea Pitch Framework in English, separating public from confidential information | | |
| **Fri 4 Dec** | 12-slide deck and 60–90 s demo video. Internal drill: each member explains the idea in one minute | | |
| **Sat 5 Dec** | Full review and **submission** | | |
| **Sun 6 Dec** | Emergency reserve only | | |

**Sunday decision gate:** if by end of day there is no raw 28 April data, the reconstruction becomes a simulation calibrated on published figures, clearly labelled as such, or the idea changes that same day, not mid-week.

**Submission checklist (Sat 5 Dec):**

- [ ] Form
- [ ] Three enrolment certificates (PDF, mobile digital signature)
- [ ] Idea Pitch Framework
- [ ] Deck
- [ ] Video
- [ ] Funding declaration (none)
- [ ] Lead promoter (first on the form) is not an FCT grant holder
- [ ] Public and confidential information marked
- [ ] Data licences credited (Energy-Charts CC BY 4.0, KIT, NESO)
- [ ] Video only if the form asks for it (the regulation does not)
- [ ] Everything in English

## 10. Deck (12 slides)

Slide-by-slide outline with sources: [DECK.md](../pitch/DECK.md).

## 11. Hard questions

Prepared answers before the semi-final: [QA.md](../pitch/QA.md).

## 12. After submission

**7–21 Dec (waiting for selection):**

- Build 4–9 more sensors and spread them across the country with family and friends (Lisbon, Porto, Coimbra, Algarve).
- Put the public dashboard online.
- Publish a short technical report on the 28 April reconstruction (arXiv or GitHub).

**Until the semi-final:**

- Talk to 5–10 potential customers (private hospitals, data centres, energy communities, municipalities).
- Get 2–3 letters of interest (an email saying "we are interested in a pilot" counts).
- Weekly timed pitch rehearsal in English, with hard-question sessions.

**Until the April final:**

- 10+ sensors with months of data and stable numbers.
- A pilot at a real site.
- A full public rehearsal.
- If we win: passport and visa/ESTA for Boston early.

## 13. Risks

| Risk | Mitigation |
|------|------------|
| No raw 28 April data | Labelled calibrated simulation, or change idea on Sunday |
| Parts arrive late | Order placed on Sunday |
| Sensor not ready | Main demo is the reconstruction; sensor moves to the April plan |
| Over-promising | Always "instability detection" |
| Missing certificate | Requested on Monday |

## 14. Budget

- Phase 1: about €100–150 (three sensors and spare parts).
- To ten sensors by April: about €200–300 more.
- Server and software: free tiers.

## 15. Brand

- Symbol: three open concentric rings, each gap rotated slightly more than the previous, like a spreading seismic wave. Black on white or white on black.
- Wordmark: "foreshock", lowercase, Outfit 600, tight letter-spacing.
- Rejected: circle with a pulse line (cardiology cliché, makes the jury think of health).
- At 16 px the rings merge: the favicon uses only the two outer rings.
- PNG icon and light, dark and size-test versions are on the logo canvas (to be copied into [`brand/`](../../brand/README.md)).

## 16. Ways of working

- GitHub organisation `foreshock-grid`, private repository of the same name. All three members are owners.
- `main` is protected: everything goes in by pull request with green CI, merged right away by fast-forward; branches are deleted after merge.
- Shared context for Claude lives in the repository: `CLAUDE.md` and `docs/` (plan, decision log, sources). Workflow: [CONTRIBUTING.md](../../CONTRIBUTING.md). Whoever decides something important adds one line to [DECISIONS.md](DECISIONS.md).
- claude.ai memory is per account and not shared; Claude Code context is shared through these files.
