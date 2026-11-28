# Contributing

These standards apply to every member and every change. A change that breaks them is not merged.

## 1. Flow

1. Branch from `main`: `<type>/<short-topic>`, e.g. `feat/mode-estimator`, `fix/zero-crossing-jitter`, `docs/deck-outline`.
2. Commit small, self-contained, working steps.
3. Rebase on `main`, open a pull request into `main` using the template and, as soon as CI is green, merge it by fast-forward: `git push origin HEAD:main`. GitHub marks the pull request as merged and the commits stay exactly as their author made them. Do not use the squash or rebase buttons: they make GitHub the committer.
4. Delete the branch after the merge and start the next change from the updated `main`. No long-lived or stale branches.
5. No force-pushes to `main`.

## 2. Commits

[Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/), in English:

```
<type>(<scope>): <subject>

<body: what and why, wrapped at 72 columns>
```

- **type:** `feat`, `fix`, `perf`, `refactor`, `test`, `docs`, `build`, `ci`, `chore`, `data`.
- **scope:** the area, e.g. `firmware`, `hardware`, `ingest`, `engine`, `dashboard`, `infra`, `tools`, `docs`, `pitch`.
- **subject:** imperative, lowercase, no final full stop, at most 72 characters.
- Breaking change: `!` after the scope and a `BREAKING CHANGE:` line in the body.

Examples: `feat(engine): estimate mode damping with Prony`, `fix(firmware): debounce zero crossings`, `docs(pitch): add slide sources`.

**Authorship:** author and committer are only the member who made the commit, with their own git identity. No `Co-Authored-By`, no tool or AI attribution, no other trailer, never another member's identity. This applies to commits made by AI agents too: they commit under the member's identity.

Set your identity once per machine or cloud session:

```bash
git config user.name "<github-login>"
git config user.email "<github-id>+<github-login>@users.noreply.github.com"
```

CI ([check-commits.sh](.github/scripts/check-commits.sh)) fails any push with a tool identity (Claude, Anthropic) or an attribution trailer, and any pull request whose title or commits are not Conventional Commits.

## 3. Folder architecture

The layout in [docs/architecture/OVERVIEW.md](docs/architecture/OVERVIEW.md) is fixed. A new top-level folder, or moving an existing one, needs a line in [docs/project/DECISIONS.md](docs/project/DECISIONS.md) first.

- Deployable units: `services/<name>/` (backend), `apps/<name>/` (user-facing), `firmware/<device>/`.
- Developer tools: `tools/<name>/`.
- Each unit has its own `README.md`, build file and tests.

## 4. Code

- **No comments in code**, including docstrings and commented-out code. Names, types and small functions carry the meaning; explanations belong in the unit's README or in `docs/`.
- Formatter and linter clean, enforced in CI: `cargo fmt` and `cargo clippy -D warnings` (Rust), `clang-format` (C++), `prettier` and `eslint` (TypeScript).
- Tests next to the code they cover; every `fix` adds a test that fails without it.
- Performance claims are measured (before and after, at least two interleaved runs) and stated in the pull request.

## 5. Languages

The fastest practical language for each part. A different language needs a decision-log line.

| Part | Language | Why |
|------|----------|-----|
| `firmware/` | C++ (ESP-IDF) | native on the ESP32, deterministic timing for zero crossings |
| `services/ingest` | Rust | zero-cost abstractions, no GC pauses on the hot path |
| `services/engine` | Rust | numerical hot loops (Prony / ARMA) at native speed |
| `tools/` | Rust | one toolchain with the services |
| `apps/dashboard` | TypeScript | the only native language of the browser; heavy compute stays in Rust (server or WebAssembly) |
| Database | SQL (TimescaleDB or ClickHouse) | |

## 6. READMEs

Every README follows this order; sections that do not apply are left out, never left empty:

1. Centred header: name, one-line tagline, short description.
2. Highlights: 3–5 bullets with concrete facts.
3. Measured proof: real numbers with their source; "not measured yet" until they exist.
4. Quick start: install, build and run commands that work as written.
5. Usage.
6. Architecture or layout.
7. Links to deeper docs in `docs/`.
8. Contributing and licence.

Facts are checked against the code before merge.

## 7. Project rules

- Important decision → one line in [docs/project/DECISIONS.md](docs/project/DECISIONS.md).
- Any number for the pitch → a row in [docs/research/SOURCES.md](docs/research/SOURCES.md). Simulated data is always labelled simulation.
- Wording: "instability detection", never "blackout prediction".
- Never commit data files, secrets (`.env`) or build output. Record dataset provenance in [data/README.md](data/README.md).
- Hardware: only the enclosed, CE-marked transformer touches 230 V.
