# Versions, tags and releases

Use this when the user asks for a version number, a tag, a pre-release, a release or its notes.

## Tag names

- Prefix the version with the letter `v`: `v1.0.0`, `v2.3.4`.
- Follow [semantic versioning](https://semver.org/): `vMAJOR.MINOR.PATCH`.
  - **MAJOR** — a change that breaks what users or callers rely on.
  - **MINOR** — new features that keep everything working. Before `1.0.0`, breaking changes also go here.
  - **PATCH** — only fixes.
- If the tag isn't meant for production use, add a pre-release version after the version: `v0.2.0-alpha`, `v5.9.0-beta.3`. Number the ones that will repeat: `-alpha.1`, `-alpha.2`.
- Order: `v1.0.0-alpha.1` < `v1.0.0-alpha.2` < `v1.0.0-beta.1` < `v1.0.0-rc.1` < `v1.0.0`.
- Never move or reuse a published tag. Publish the next version.
- Tags made before this rule keep their names.

The `v` belongs to the tag. Files that hold the version (`package.blood`, `VERSION`, `CHANGELOG.md`) leave it out: tag `v0.5.0-alpha.1`, version `0.5.0-alpha.1`.

## Choosing the version

1. Find the newest tag: `git tag --sort=-v:refname`. With no tag, start at `v0.1.0`.
2. Read what changed since then: `git log <tag>..HEAD` and `git diff <tag>..HEAD`.
3. Raise the number that matches the largest change, and set the lower ones to zero.
4. Add a pre-release version if it has not been tried enough for everyday use, or if it isn't on the main branch yet.

## Publishing on GitHub

- A new release is labelled as the latest one automatically. Mark every version with a `-` as **pre-release**, so that it never is.
- If "Set as the latest release" is unchecked, GitHub picks the latest by semantic version and creation date.
- With the GitHub CLI: `gh release create <tag> <files> --verify-tag --title "<name> <tag>" --notes-file <notes>`, plus `--prerelease` when the version has a `-`.
- Attach the built program and its SHA-256 checksum. Build them from the tagged commit.
- Take the notes from the version's entry in `CHANGELOG.md`. Say what was not tested.
- Push a tag or publish a release only when the user asks. Check first which workflows the tag starts.

## Quick checks before publishing

- [ ] The tag starts with `v` and is a semantic version
- [ ] The version is the same in every file that holds it
- [ ] A version with a `-` is marked as pre-release
- [ ] The tests pass on the tagged commit, and the built program was opened and used
- [ ] No co-author or AI footer in the tag, the title or the notes
