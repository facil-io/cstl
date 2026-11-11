# IO2 development sandbox

IO2 is unfinished and lives here until there is a working implementation ready
for integration. The existing production IO implementation remains unchanged.

- `fio-stl/`: draft API (`020 io api.h`) and state/helpers (`021 io state.h`).
- `tests/`: focused draft tests and explicit runtime/link stubs.
- `notes/`: local development ledgers moved from root `AI-IO2-*.md` (not versioned).
- Historical design and proof artifacts remain under root `ai-research/` and
  `ai-tasks/`; paths in historical ledgers describe their original locations.

From the repository root, run all six draft tests explicitly:

```sh
make experimental/io2/tests
```

Or run one test:

```sh
make experimental/io2/tests/io2-attach
```

These targets reuse the repository makefile and production prerequisites.
IO2 is excluded from `make tests`, `make test-all`, the amalgamated production
header and generated production API reference. Draft headers must be selected
explicitly, as demonstrated in the tests. Passing helper tests is not proof of
a working reactor: close/defer/file-worker boundaries still have test stubs.

Keep new IO2 implementation and tests inside this folder until integration is
approved. Do not wire the draft into production includes or default suites yet.
