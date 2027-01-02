# Review gate fixtures

Synthetic snapshots used by `test/scripts/review_gates_self_test.py` to
exercise the pull-request acceptance mapping and review evidence gates
offline.

- `baseline.json` is a passing snapshot: a fully mapped pull request, a
  checked linked issue and a current-head approved formal review.

The self-test derives every negative case by mutating an in-memory copy of
this snapshot; do not add real repository or account data here.
