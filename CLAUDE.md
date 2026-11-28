# Foreshock Grid

MIT €100K Portugal 2027 entry: low-cost distribution-level grid sensors + AI that detect instability before a blackout.
Read docs/project/PLAN.md first. Decisions: docs/project/DECISIONS.md (add one line per important decision). Every number: docs/research/SOURCES.md. Workflow: CONTRIBUTING.md.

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
See docs/architecture/OVERVIEW.md. firmware/sensor · hardware/sensor · services/ingest · services/engine · apps/dashboard · infra · data · tools · brand · docs/{project,research,pitch,architecture,business}
