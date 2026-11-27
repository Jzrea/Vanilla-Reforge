# Graphify corpus (Vanilla-Reforge)

Agents: follow `~/.cursor/skills/docs-retrieval/SKILL.md` where it applies, and this file for corpus policy.

## Corpus policy

[`.graphifyignore`](../.graphifyignore):

- **Includes:** `docs/**` (bugfix, porting, root docs), `Generals/`, `GeneralsMD/` source, `Tools/`, top-level `*.md`
- **Excludes:** CMake build trees (`build*`), binary game assets under `**/Code/Data/{Art,Audio,...}/`, `graphify-out/`, secrets, media/binaries listed in the ignore file

**Stale graph ⇒ wrong agent answers.** Before trusting Graphify for current behavior:

1. Compare `graphify-out/GRAPH_REPORT.md` build commit to `git rev-parse HEAD` (if report missing, treat graph as absent)
2. On mismatch or missing: rebuild (see below), then re-check
3. Current source + live docs win over Graphify for locked behavior

### Rebuild commands

- Code graph (no API key): `graphify extract . --code-only`
- Incremental code refresh after edits: `graphify update .`
- Optional HTML skip on huge graphs: `graphify cluster-only . --no-viz`

Until a graph exists (or after a stale mismatch), prefer disk Read/Grep of source and `docs/` over Graphify.

## Global agent memory (not Graphify)

Graphify stays **project-local** (`graphify-out/`). Cross-session / cross-harness notes use the **user-scope** ECC Memory Vault:

- Skill: `~/.cursor/skills/unified-memory/SKILL.md`
- Vault: `~/.ecc/memory/` (`ecc memory search|read|save … --scope user`)
- Rule: `~/.cursor/rules/ecc-agent-data-home.mdc`

Do **not** create project-scope `.ecc/memory/` in this repo. Do not treat ECC memories as product authority over source or docs.
