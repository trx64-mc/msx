# Contributing to MSX

- Open an issue first for anything larger than a fix, in the [issues of TRX64U MultiCore](https://github.com/Jondalar/TRX64U-MultiCore/issues) and not in this repository, then a pull request against `main`.
- A pull request runs lint, the app, the `.cor` (with a bitstream this repository has published) and the emulator round on GitHub's
  runners. It never reaches this repository's Vivado machines; a change of the gateware gets its bitstream after the merge.
- Change files of this core (`cores/msx/`) and this repository's documents. Files that came from
  [trx64-mc/core-example](https://github.com/trx64-mc/core-example) (`ci/upstream.toml` names them) are changed there: send the pull request upstream.
- Never commit a ROM, a disk image, firmware or any file you may not distribute. A file from elsewhere keeps its notice and goes into
  [PROVENANCE.md](PROVENANCE.md).
- Commits in English, small, one change each.

By sending a pull request you license your contribution under the GPL-3.0 ([LICENSING.md](LICENSING.md)).
