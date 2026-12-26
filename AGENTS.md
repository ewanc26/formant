# AGENTS.md

Guidance for AI coding agents working in **formant**.

## Project overview

A customisable C++20 voice synthesis engine that produces speech from sine waves only.

- Language: C++
- Default branch: main
- No third-party dependencies

## Working rules

- Inspect the README, `docs/design.md`, CMakeLists.txt and nearby code before editing.
- Preserve the text → phonemes → formant targets → sine rendering → PCM pipeline.
- Keep rendering deterministic: no random seeds from time, no global mutable state.
- Keep formant data in the phoneme table rather than in the synthesiser.
- Update tests and documentation when behaviour changes.
- Use feature branches and pull requests.
- Verify with `cmake --build build -j` and `ctest --test-dir build --output-on-failure`.
- Build incrementally: keep the build directory and its caches so only what changed is rebuilt. A failed step never restarts the whole build from scratch: fix that step and resume.
- Treat generated audio, credentials and local configuration as untracked.

## Allowed agents

Only **Claude** (Anthropic) and **Mistral** (Mistral AI) may be used as coding agents in this repository. This rule supersedes any earlier agent-attribution guidance in this file. This limit keeps the repository's contributor list clean: every agent credited in a commit trailer appears as a contributor. It governs commit metadata only, so outside contributors may use any tool, as long as their commits credit only the agents listed here.

- Agent-assisted commits must credit only one of those agents:
  - `Co-Authored-By: Claude <noreply@anthropic.com>`
  - `Co-Authored-By: Mistral Vibe <vibe@mistral.ai>`
- Allowed agent footers are `🤖 Generated with [Claude Code](https://claude.com/claude-code)` and `🤖 Generated with [Mistral Vibe](https://mistral.ai)`.
- Do not add `Co-Authored-By:` trailers, `Generated with` footers, author names, or committer identities for any other agent or AI tool.
- Do not credit another agent in commit metadata.

## Recent history

Initial implementation: additive sine synthesis with formant shaping, six voice presets, a small English lexicon, direct phoneme input and WAV output.
