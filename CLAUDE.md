# Foreshock Grid

MIT €100K Portugal 2027 entry: low-cost distribution-level grid sensors + AI that detect instability before a blackout.
Read docs/project/PLAN.md first. Decisions: docs/project/DECISIONS.md (add one line per important decision). Every number: docs/research/SOURCES.md. Workflow: CONTRIBUTING.md.

## Rules
- Wording: "instability detection", never "blackout prediction". Never claim REN lacks this; REN is not a customer.
- Every figure has a source in docs/research/SOURCES.md; simulated data is always labelled simulation.
- All competition materials in English.
- Large data never in git: data/raw/, data/processed/; provenance in data/README.md.
- Safety: only the enclosed CE transformer touches 230 V.
- main is protected: changes go in by PR with one approval.
- Commits: author and committer are only the member who made the commit (their own git identity). No Co-Authored-By, Claude-Session or any other trailer; never another member's identity.

## Layout
See docs/architecture/OVERVIEW.md. firmware/sensor · hardware/sensor · services/ingest · services/engine · apps/dashboard · infra · data · scripts/data · brand · docs/{project,research,pitch,architecture,business}
