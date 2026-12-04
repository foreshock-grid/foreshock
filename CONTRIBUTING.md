# Contributing

These standards apply to every member and every change. A change that breaks them is not merged.

## 1. Flow

1. Branch from `main`: `<type>/<short-topic>`, e.g. `feat/mode-estimator`, `fix/zero-crossing-jitter`, `docs/sensor-schematic`.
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
- **scope:** the area, e.g. `firmware`, `hardware`, `ingest`, `engine`, `dashboard`, `infra`, `tools`, `ci`, `docs`.
- **subject:** imperative, lowercase, no final full stop, at most 72 characters.
- Breaking change: `!` after the scope and a `BREAKING CHANGE:` line in the body.

Examples: `feat(engine): estimate mode damping with Prony`, `fix(firmware): debounce zero crossings`, `docs(hardware): add sensor schematic`.

**Authorship:** author and committer are only the member who made the commit, under their GitHub noreply identity. One author per commit: no `Co-Authored-By` or other trailers, never another member's identity.

Set your identity once per machine:

```bash
git config user.name "<github-login>"
git config user.email "<github-id>+<github-login>@users.noreply.github.com"
```

CI ([check-commits.sh](.github/scripts/check-commits.sh)) fails any push whose author or committer is not a GitHub noreply identity or that carries a trailer, and any pull request whose title or commits are not Conventional Commits.

## 3. Folder architecture

The layout in [ARCHITECTURE.md](ARCHITECTURE.md) is fixed. A new top-level folder, or moving an existing one, is a team decision taken before the change.

- Deployable units: `services/<name>/` (backend), `apps/<name>/` (user-facing), `sensor/` (hardware and, in `sensor/firmware/`, its firmware).
- Developer tools: `tools/<name>/`.
- Code shared by services and tools: `libs/<name>/`.
- Each unit has its own build file and tests. Documentation: one `README.md` per top-level folder (`services/README.md` and `tools/README.md` have one section per program), and the interfaces and datasets in `ARCHITECTURE.md`.

## 4. Code

- **No comments in code**, including docstrings and commented-out code. Names, types and small functions carry the meaning; explanations belong in the unit's README or in `docs/`.
- Formatter and linter clean, enforced in CI: `clang-format` and `clang-tidy` with warnings as errors (C and C++; `.clang-format`, `.clang-tidy`), `prettier` and `eslint` (TypeScript).
- Tests next to the code they cover; every `fix` adds a test that fails without it.
- Performance claims are measured (before and after, at least two interleaved runs) and stated in the pull request.

## 5. Languages

The fastest practical language for each part: C++20 by default, C where C++ adds nothing in speed, size, safety or stability. Build: CMake (`CMakePresets.json`), binaries in `build/bin/`; every test also passes under the `asan` preset (AddressSanitizer, UBSan). A different language is a team decision.

| Part | Language | Why |
|------|----------|-----|
| `sensor/firmware/` | C (ESP-IDF) | ESP-IDF is a C framework; deterministic timing for zero crossings |
| `services/ingest` | C++20 | MQTT and untrusted input parsed into typed, bounded structs; no GC pauses |
| `services/engine` | C++20 | numerical hot loops (Prony / ARMA) at native speed |
| `services/api` | C++20 | one toolchain and one database client (libpq) with the engine |
| `tools/sensor-sim` | C++20 | one toolchain with the services |
| `tools/fetch-energy-charts` | C17 | one HTTP request and a CSV; C++ adds nothing |
| `apps/dashboard` | TypeScript | the only native language of the browser; heavy compute stays on the server |
| `infra/` | Bash, Docker Compose | glue only: start the stack and chain the native tools, no logic of its own |
| Database | SQL (TimescaleDB or ClickHouse) | |

## 6. READMEs

Modelled on the best-presented READMEs (uv, ripgrep, bun, tauri, ollama). A reader understands the value in 10 seconds and how to use it in one minute; every line earns its place.

Order (sections without content are dropped, never left empty):

1. Centred header: logo, name, one-line value proposition (one plain sentence), 3–5 flat badges.
2. Hero: screenshot, GIF or a real abridged terminal run, with a `<sub>` caption saying what it shows.
3. One short paragraph: what it is, for whom, what makes it different.
4. Highlights: 4–6 bullets, lead in bold, one sentence of concrete value each.
5. Measured results: a table of real numbers with the method in one line; "not measured yet" until they exist.
6. Installation and usage: the shortest working commands.
7. How it works: 3–6 one-line steps.
8. Development: test, lint and build commands; layout table.
9. Limitations, acknowledgements, licence.

Rules: at most ~150 lines per part (depth goes to `ARCHITECTURE.md`); no `·` separators anywhere (use `/`); no emoji; every number measured or sourced; facts checked against the code before merge; same skeleton across units, wording fitted to each.

## 7. Project rules

- Every number in documentation or results has a recorded source. Simulated data is always labelled as simulation.
- Wording: "instability detection", never "blackout prediction".
- Never commit data files, secrets (`.env`) or build output. Record dataset provenance in [ARCHITECTURE.md](ARCHITECTURE.md#data).
- Hardware: only the enclosed, CE-marked transformer touches 230 V.
