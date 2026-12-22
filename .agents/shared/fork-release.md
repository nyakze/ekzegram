# Fork release builds (ekzegram)

`ForkBuildNumber` in `Telegram/SourceFiles/core/version.h` is the release
number for the current `AppVersionStr`, not a commit counter. The release tag
is `v<AppVersionStr>-ekzegram<ForkBuildNumber>` and the release workflow
verifies the match.

- Each commit that changes the shipped application (`Telegram/`, `packaging/`,
  `snap/`, and build inputs) increments `ForkBuildNumber` by 1 relative to its
  parent, in that same commit. Docs, CI-workflow and `.agents/`-only commits
  leave it unchanged.
- When merging a new upstream `AppVersionStr`, resolve `version.h` with
  `ForkBuildNumber = 1`.
- Never move or reuse an existing release tag.
