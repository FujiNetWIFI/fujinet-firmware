# tests/highscore

Every test of high-score writes to read-only disk images, so a change to that behavior's tests
shows up here.

## How it fits
Each file tests one platform's disk or media class, using the support header that platform's tests
in [tests/](../) share.

## Build
PC only, included by `tests/CMakeLists.txt`. A test builds only where its platform's disk test
does. `ctest -L highscore`, from `build/`, runs those of the configured target.
