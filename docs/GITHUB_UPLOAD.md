# Upload this repository

1. Extract `SEC_Standalone_GitHub.zip`.
2. Open the extracted `sec-stack` folder.
3. Run `make test` in Linux or Ubuntu/WSL if you want to verify locally.
4. Create an empty GitHub repository, for example `sec-stack`.
5. Upload this folder's contents, preserving the directories and dotfiles.

Upload `include/`, `examples/`, `tests/`, `benchmarks/`, `docs/`, `.github/`, `README.md`, `Makefile`, `.gitignore`, `CITATION.cff`, and `LICENSE`. The MIT license is included for this standalone implementation; review it before publishing.

Do not upload `build/`, compiled binaries, this ZIP as the only content, or the old escaped Markdown as C++ source. This package replaces the earlier test-manager-only package; do not merge its `tests/support/record_manager.h` into this one. No external record manager is needed here.

Suggested GitHub description:

> Standalone C++17 implementation of the SEC concurrent stack from PPoPP 2026, with sharded elimination, batch combining, epoch reclamation, correctness tests, and benchmarks.

Suggested topics: `cpp`, `concurrency`, `stack`, `data-structures`, `epoch-based-reclamation`, `research`.

For a new local repository and an empty GitHub repository:

```bash
git init
git add .
git status
git commit -m "Add standalone SEC stack implementation and tests"
git branch -M main
git remote add origin https://github.com/YOUR_USERNAME/sec-stack.git
git push -u origin main
```

Replace the remote URL before running it. Existing repositories should preserve their history and configured remote. No repository has been created or published for you by preparing this ZIP.

The README credits the original paper. Describe your contribution as implementing and studying SEC, unless you later develop and validate a distinct extension. Use the authors' official artifact if your goal is reproducing their exact DEBRA/mimalloc experiment setup.
