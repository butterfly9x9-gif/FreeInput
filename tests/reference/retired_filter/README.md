# Frozen filter comparison reference — 2026-12-05

This snapshot preserves the old algorithm and the current path immediately
before retirement. Only `tests/filter_dual_version_tests.cpp` includes it.
It uses `mapper::test_reference::retired_filter`, separate from production Core.
No production target may include or link this directory. It is not staged in
the player runtime. Legacy field names/numbers are retained for reproducibility.

Do not improve the archived algorithms in place. New experiments belong in a
separate reference. The comparison test checks that removing old production
state did not change current output; the older formula tests still run here.

See [design history](../../../docs/FILTER_DESIGN_HISTORY.md) and
[中文说明](../../../docs/FILTER_DESIGN_HISTORY.zh-CN.md).
