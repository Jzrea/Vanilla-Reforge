## Project configuration

- **Language**: C++ (Command & Conquer Generals / Zero Hour reforge)
- **Build**: CMake via `build.bat` / platform scripts — see [README.md](README.md) and [CONTRIBUTING.md](CONTRIBUTING.md)
- **Layout**: `Generals/`, `GeneralsMD/`, `Tools/`, `docs/`

## Project conventions

Follow [CONTRIBUTING.md](CONTRIBUTING.md) for contributor gates and local workflow.

For **orchestration constraints** (spawn-only orchestrator including follow-ups/revisions; locked plan is law; plan fidelity over green tests; 3-cycle budget, handoffs, scoped verification), follow **global User Rules**, `~/.cursor/RULES.md`, and skill `agent-orchestration`. Chat command `execute order 66` runs skill `execute-order-66` (trigger only — never use Order 66 for doc/task/chat naming).

For **docs / before Graphify**: see [docs/GRAPHIFY.md](docs/GRAPHIFY.md). Live `docs/` and current source win over stale `graphify-out`. Before `graphify query`, compare graph build commit in `graphify-out/GRAPH_REPORT.md` to `git rev-parse HEAD` — mismatch or missing report → `graphify update .` / rebuild, or use disk Read/Grep.

For **codebase orientation**: use Graphify when `graphify-out/graph.json` exists (`graphify query`, `path`, `explain`) per global rule `~/.cursor/rules/graphify.mdc`. Paste that rule into subagent prompts that explore code.

## Global memory (ECC user vault)

Agents in this project **must** use the **user-scope** Memory Vault for durable cross-session notes and handoffs — not a project `.ecc/` tree.

- Skill: `~/.cursor/skills/unified-memory/SKILL.md`
- Recall: `ecc memory search "<topic>" --scope user` (then `ecc memory read <id>` when needed)
- Save: `ecc memory save … --scope user` for decisions, lessons, and handoffs worth keeping across repos/sessions
- Rule: `~/.cursor/rules/ecc-agent-data-home.mdc`

Memories are evidence, not authority. Confirm important claims against source, docs, and tests. Do **not** create `.ecc/memory/` inside this repository.
