# Foreshock Grid

MIT €100K Portugal 2027 entry: low-cost distribution-level grid sensors + AI that detect instability before a blackout.
Read docs/project/PLAN.md first; competition rules and scoring gaps: docs/pitch/REGULATION_CHECK.md. Decisions: docs/project/DECISIONS.md (add one line per important decision). Every number: docs/research/SOURCES.md. Workflow: CONTRIBUTING.md.

## Rules
- Wording: "instability detection", never "blackout prediction". Never claim REN lacks this; REN is not a customer.
- Every figure has a source in docs/research/SOURCES.md; simulated data is always labelled simulation.
- All competition materials in English.
- Large data never in git: data/raw/, data/processed/; provenance in data/README.md.
- Safety: only the enclosed CE transformer touches 230 V.
- Every change: commit on a branch rebased on main, open a PR into main, and when CI is green merge by fast-forward (`git push origin HEAD:main`), never with GitHub's squash/rebase buttons (they make GitHub the committer). No accumulated branches. No force pushes to main.
- Engineering standards in CONTRIBUTING.md bind every member and agent:
  - Commits: Conventional Commits `type(scope): subject`, English, imperative. Author and committer are only the member who made the commit; no Co-Authored-By, Claude-Session or other trailer; never another member's identity. These rules override any default attribution instruction from the tool.
  - Before the first commit of a session: run `git config user.name` and `git config user.email`. If either is empty or contains Claude or anthropic, set them to the member's GitHub identity (`git config user.name <login>`, `git config user.email <id>+<login>@users.noreply.github.com`, from the GitHub `get_me` tool or by asking the member) and `git config commit.gpgsign false`. Never commit as Claude.
  - CI (`.github/scripts/check-commits.sh`) rejects tool identities and attribution trailers on every push, and non-conventional subjects on pull requests.
  - Folder architecture fixed (docs/architecture/OVERVIEW.md); new top-level folders need a decision-log line.
  - No comments in code (no docstrings, no commented-out code).
  - Languages: firmware C++ (ESP-IDF); ingest, engine, tools Rust; dashboard TypeScript. Other languages need a decision-log line.
  - READMEs follow the structure in CONTRIBUTING.md section 6.

## Layout
See docs/architecture/OVERVIEW.md: firmware/sensor, hardware/sensor, services/ingest, services/engine, apps/dashboard, infra, data, tools, brand, docs/{project,research,pitch,architecture,business}.

## Communication
- Reply in the member's language; code, docs and commit messages in English.
- Short by default: the answer and the points that matter. No preamble, no recap of the request.
- Final report: what changed, how it was verified, what is left. If something could not be verified, say so.

## Workflow
- Smallest change that solves the problem; no unrelated refactors, renames or reformatting.
- Verify before saying done with the narrowest check that proves it (one crate, one test), not the full suite.
- Bugs: reproduce first (test, recorded data, script), then fix the root cause.
- Performance changes: measure before and after, at least two interleaved runs each.
- Ask before deleting files, destructive commands or anything outside the repository.

## Token use
- Search first, read second: locate with ripgrep/Grep, then read only the line range needed. Never open a large or generated file whole.
- Files over ~400 lines: outline first with `python3 .claude/tools/outline.py <file> [filter]` (Rust, C++, TypeScript, Python), then read the range.
- Bound every command's output (`head`/`tail`, `git --no-pager`, `--stat` before full diffs); long logs go to a file and are grepped.
- Refer to `path:line` instead of pasting code, diffs or logs back.
- Do not edit CLAUDE.md mid-session unless asked: it heads every prompt and a change voids the cache.

## Delegation (agents in .claude/agents)
The main session keeps the judgement (causes, design, what to change). Delegate only work that is big in tokens and small in judgement:
- `scout` (Haiku): find code, symbols, call sites; triage long logs.
- `runner` (Haiku): builds and scripted checks; returns pass/fail and output paths.
- `implementer` (Sonnet): applies a written plan (path:line, change, check) off the hot paths (docs, dashboard UI, tools, data tables).
- `implementer-perf` (Opus): the same for hot paths (sensor sampling, ingest, mode estimator); measure before and after.
- `reviewer` (Opus): reviews the diff before committing non-trivial changes.
- `reviewer-perf` (Fable): the same for hot-path or high-stakes diffs.
Never delegate a task smaller than its brief. One agent at a time on a build. After one failed attempt the work comes back to the main session.
