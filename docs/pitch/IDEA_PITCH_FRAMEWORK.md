# Idea Pitch Framework (draft)

Written in English by the whole team, final pass Thu 3 Dec 2026. Mark each section **Public** or **Confidential** before submitting (regulation Art. 11.3). Follow the official template's headings when available; until then the sections map to the scoring criteria in [REGULATION_CHECK.md](REGULATION_CHECK.md).

Every figure below must have a row in [SOURCES.md](../research/SOURCES.md); `[to verify]` marks a claim still to check against the primary source.

| Section | Criterion (weight) | Visibility | Owner | Status |
|---------|--------------------|------------|-------|--------|
| Problem and evidence | a. Scientific basis (20) | Public | Risk | draft below |
| Strategic area | a. Scientific basis (20) | Public | All | draft below |
| Solution and technology | b. Innovation (20) | Public | CTO | draft below |
| Impact | c. Impact (15) | Public | Risk | draft below |
| Current stage and results | d. Maturity (15) | Public / Confidential | Data | after Wed 2 Dec |
| Plan and milestones | e. Plan (15) | Public | All | |
| Team | f. Team (15) | Public | All | |

## Problem and evidence

On 28 April 2025 at 11:33 (Portugal), the Iberian power system collapsed and about 60 million people lost power. The ENTSO-E expert panel's final report (March 2026) attributes the blackout to a combination of interlinked factors, with voltage and reactive-power control at its core. In the half hour before, the grid showed two episodes of poorly damped oscillations: a local forced oscillation at about 0.63 Hz and an inter-area oscillation at about 0.2 Hz. The signals were there. What was missing was dense, fast measurement close to where power is consumed, and someone at the distribution level able to act on it.

## Strategic area

Energy security and the resilience of critical infrastructure in the energy transition. As inverter-based renewables replace synchronous generators, grids lose natural damping and new oscillation and voltage risks appear. Foreshock contributes low-cost, distribution-level observability and an interpretable early-warning score to that transition, for a peninsula that is weakly interconnected with the rest of Europe.

## Solution and technology

A network of €30–40 sensors (ESP32, enclosed CE transformer, GPS PPS timing) measures frequency every mains cycle (~50 Hz) and RMS voltage. Public frequency data is sampled once per second and cannot show oscillations above 0.5 Hz (Nyquist), so the 0.63 Hz mode of 28 April is invisible in it; per-cycle sampling makes it visible. A stability engine estimates the frequency and damping of each oscillation mode over sliding windows (Prony / ARMA), and a risk model combines change detection with a learned model into a 0–100 score that explains what raised it. Novelty: GPS-synchronised per-cycle measurement at the distribution level, turned into an actionable alert for the sites with the most to lose, tuned to the Iberian grid.

## Impact

The blackout cost Portuguese companies more than €2 billion by their own estimate (AIP survey of 1,710 companies; 99 % affected), and Spanish estimates range from €0.8 billion (government, preliminary) to several billion. Hospitals ran in contingency mode with generator fuel shortages, and the outage cascaded into mobile and fixed networks, affecting access to emergency services (ANACOM). Minutes of warning let a hospital, data centre or telecom operator start generators, shed non-critical load and secure systems before the voltage collapse, and let distribution operators see their part of the grid in real time.

## Team

(Three Iscte students: CTO, data lead, risk lead. Regulation Art. 2.4 allows faculty, researchers or professionals on the team: add one with power-systems expertise if confirmed. The lead promoter, first on the form, must not be an FCT grant holder.)
