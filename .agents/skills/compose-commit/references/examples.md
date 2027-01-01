# Compose Commit examples

## Staged tokenizer change

**diff (summary):** new generated token type tables; tokenizer port; token-by-token comparison harness

**subject:**

```text
feat(tokenizer): port the tokenizer with token-by-token parity
```

**body (only if needed):**

```text
Token types and dialect tables are generated from SQLGlot.
Comparison fails the build when a token stream diverges.
```

## Empty stage

```text
Nothing is staged. Stage the paths you want described, then ask again.
```

## PR from a commit list

**commits (abbrev):**

- feat(frontend): add the Blood workspace on top of VenaQLGlot
- docs: record the parser decision
- feat(frontend): read syntax trees through VenaQLGlot's parser

**title:**

```text
Add the Blood workspace and wire it to VenaQLGlot's parser
```

**changelog:**

```markdown
## Summary

This PR adds the Blood frontend workspace on top of VenaQLGlot and reads syntax trees through its parser. The parser decision is recorded in the docs.

## Features

- Add the Blood workspace on top of VenaQLGlot
- Read syntax trees through VenaQLGlot's parser

## Docs

- Record the parser decision
```

## Bad vs good subjects

| Avoid | Prefer |
| --- | --- |
| `Update files` | `fix(parser): match SQLGlot trees on operator pairs` |
| `feat: improvements to MCP` | `feat(mcp): add catalog mutation tools` |
| `Fixed the bug in assets.` | `fix(assets): advance Continue when the server accepts the step` |
| `WIP stuff` | (refuse until the staged outcome is clear) |
