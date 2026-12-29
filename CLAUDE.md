# CLAUDE.md

## Code comments

Do not write comments. Add one only when the code is not clear enough to explain itself, which should be rare.

## Testing

Test as little and as late as possible without putting the software at risk.

- While working, only build. Test when a piece of work is finished, not after each edit.
- Then run only the tests of what changed, chosen with `ctest -R` or `--gtest_filter`.
- Do not run a test again that passed, unless code it covers has changed since. This also holds for tests that an agent has run.
- Changes to documents, comments and texts need no tests, except the check of the language files when those change.
- Compare the reference images only when the picture calculation changed (kernels, `render`, `napalm`, `color`, `rawio`), once at the end of the package.
- Run all tests once before a release, not for each commit.
- Measure speed only when a decision depends on it or the change is about speed.
- Scripted window checks (`--check-...`) cost far more time than unit tests: run only the part of what changed, once, when the work is finished.
- If something else breaks, it is investigated when it shows. Do not search for it with more test runs.
- Write few new tests: for a fixed bug, for calculations, and for code that could lose or damage the user's photos or edits.
- Never skip the related tests for code that writes, moves or deletes files. Say what was not tested.
- Give these rules to every agent you start.

## Building in parallel

The computer has 32 GB of memory, and too many compilers at once have probably crashed it. All builds that run at the same time may use about 20 jobs together:
with several agents at most 4 each.

## Includes

Always write `#include <...>`, never `#include "..."`, also for our own and private headers. This is for new and changed lines. Do not convert
other lines along the way. When a module's private header is not found, add its `src` folder with `target_include_directories(... PRIVATE src)`.

## Git

Keep the history a straight line. Rebase a branch onto `devel` and take it over with `git merge --ff-only`. Make a merge commit only when a rebase is
not possible or would do harm. Never rebase commits that are already pushed.
