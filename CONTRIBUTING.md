# Contributing

## Flow

1. Branch from `main`: `feat/<topic>`, `fix/<topic>`, `docs/<topic>`, `data/<topic>`.
2. Commit small, self-contained steps. Messages in English, imperative ("Add mode estimator").
   Author and committer are only you (your own git identity). No Co-Authored-By or other trailers, no tool or AI attribution, never another member's identity.
3. Open a pull request using the template. `main` is protected: one approval needed.

## Rules

- Important decision → one line in [docs/project/DECISIONS.md](docs/project/DECISIONS.md).
- Any number for the pitch → a row in [docs/research/SOURCES.md](docs/research/SOURCES.md). Simulated data is always labelled simulation.
- Wording: "instability detection", never "blackout prediction".
- Never commit data files, secrets (`.env`) or build output. Record dataset provenance in [data/README.md](data/README.md).
- Hardware: only the enclosed, CE-marked transformer touches 230 V.
