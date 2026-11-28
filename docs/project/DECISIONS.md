# Decision log

One line per important decision: date, decision, who, why (short). Newest at the bottom.
Reversing a decision is a new line, never an edit of an old one.

| Date | Decision | Who | Why |
|------|----------|-----|-----|
| 2026-11 | The project is about power-grid instability; no games or Roblox in the pitch. | Team | Focus and credibility with the jury. |
| 2026-11 | Name: Foreshock Grid (legal); short brand: Foreshock. Tagline "Every blackout has a foreshock." | Team | Seismic foreshock analogy. |
| 2026-11 | Target customers: critical sites (hospitals, data centres, telecoms, industry) and distribution (E-Redes, municipalities, energy communities). REN is not a target customer. | Team | REN already has PMUs and is implementing the ENTSO-E recommendations. |
| 2026-11 | Sensor measures frequency at least 10 times per second, target 50 (every mains cycle). | Team | 1 s public data cannot see the 0.63 Hz mode (Nyquist 0.5 Hz). |
| 2026-11 | Logo: three open concentric rings, each gap rotated a bit more (seismic wave). Rejected: circle with pulse line (reads as cardiology). | Team | Distinctive, no health connotation. |
| 2026-11 | Wording rule: "instability detection", never "blackout prediction". | Team | Avoid over-promising. |
| 2026-11 | Every number in the deck has a recorded source; every simulated figure is labelled as simulation. | Team | Scientific-basis criterion (20 %). |
| 2026-11-28 | Team-wide engineering standards in CONTRIBUTING.md: Conventional Commits with sole member authorship, fixed folder architecture, no code comments, fastest-language rule, standard README structure. | trick230 | Consistent, professional repository across all members and agents. |
| 2026-11-28 | Languages: firmware C++ (ESP-IDF); ingest, engine and tools Rust; dashboard TypeScript. | trick230 | Fastest practical language per part. |
| 2026-11-28 | Commits under a tool identity (Claude) or with attribution trailers are rejected by CI on every push; agents commit under the member's own GitHub identity. Test branch `claude/bold-curie-9wqko0` (commit authored as Claude) deleted. | trick230 | A test push appeared with Claude as author instead of the member. |
| 2026-11-28 | Every change goes in by pull request into `main`, squash-merged as soon as CI is green, branch deleted after merge; replaces "one approval" so changes never pile up in branches. All earlier commit messages rewritten to Conventional Commits. | trick230 | No accumulated branches; consistent history. |
| 2026-11-28 | Pull requests merge by fast-forward (`git push origin HEAD:main`), not squash, so every commit keeps the member as author and committer. | trick230 | GitHub's squash set GitHub as committer. |
| 2026-11-28 | Shared Claude Code setup in the repository for every member: `.claude/settings.json` (empty commit/PR attribution, unused skills off), `.claude/agents/` (scout, runner, implementer, implementer-perf, reviewer, reviewer-perf), `.claude/tools/outline.py`, token-use rules in CLAUDE.md. Agent tooling under `.claude/` may be Python. | trick230 | Same low-token workflow for everyone; no tool attribution in commits. |
| 2026-11-28 | Decision gate passed: the 0.2 Hz inter-area oscillation is visible in public 1 s Energy-Charts data (Freiburg). 10:15–10:25 UTC: 60 % of 0.05–0.5 Hz power in 0.15–0.25 Hz, peak 0.217 Hz, vs 7 % in 09:30–10:00 UTC (Hann-windowed FFT, detrended). The 28 April reconstruction uses real data, not a simulation. | trick230 | First check of the core evidence. |
