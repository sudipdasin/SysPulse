# R34 Task Manager navigation and process tree

R33 baseline exact tree: `8c3c9901649eee49883ac2d5d333eb2400a0602c`.

- Tree search retains readable ancestors of matching rows as `[parent]` context. Context-only rows cannot be selected for actions. The tree rejects cyclic/ambiguous inventories and detaches impossible parent relationships where a known parent's start time exceeds the child's.
- Stable selection uses `(PID, startTicks)` against the filtered rows, not row position. Refresh follows an existing selection to its new page, drops vanished/reused/context-only targets and clamps an unselected page to bounds.
- Up/Down, Page Up/Down and Home/End select only matching identity-bearing rows; they never trigger the termination route. Review and explicit confirmation remain required. Clicking a blank/context row clears selection. The query persists on reopening the editor; Clear removes it. Tab returns focus to Search.
- Name sorting caches casefolded strings once per row. No privilege escalation, process termination or data collection beyond the previous inventory scope was added. Parent context is bounded to the existing readable inventory; it is not a complete OS process census.
- This is keyboard usability, not an AT-SPI or Orca bridge. Full screen-reader support requires actual accessibility integration and real client verification.

Tests: `native-task-navigation` mandatory in package gate; old maintenance tree regression now asserts context rows while still rejecting cycles. `tests/gui/test_r34_task_navigation_x11.py` exercises the actual X11 application with disposable same-user processes and never confirms termination.
