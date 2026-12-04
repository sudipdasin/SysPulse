# Native R28 GUI hardening

Base: exact R27 tree `51647a2b7326070b624e02a717eb4396d9b0b467`. R28 adds to the existing C++17 native application; it does not replace the framework or change the reviewed privileged operation catalogue.

## Implementation

- RandR 1.5 monitor enumeration, change events, overlap-based monitor selection and per-monitor DPI estimates. Auto mode uses plausible physical measurements for multi-monitor displays; invalid measurements and single-display layouts fall back to desktop Xft.dpi. Full-frame synthetic aggregates are ignored when at least two explicit valid monitor geometries exist. Manual and temporary scale settings continue to override estimates. Fit bounds respect selected monitor geometry. Display changes invalidate review state; automatic mode never writes a manual preference. Actual physical monitors, XFCE window-manager decorations, mirrored layouts and cross-display drag behavior still require target-system acceptance.
- Pango grapheme boundaries for native text editing and display truncation, bounded editor with logical cursor, range selection, Home/End, Backspace, Delete and select-all. Native shaped caret and selection rendering with clipping and automatic caret visibility. Recovery paths remain byte-exact; no normalization, shell interpretation, new privileged input path, or weakening of existing review gates. Task search uses GLib Unicode case folding; case-folded values never replace real names or identities. Logical-order keyboard navigation is not full visual bidi editing, and clipboard/IME coverage and AT-SPI/Orca remain outstanding.
- Package version floor now rejects reuse of R27. Native XRandR and GLib dependencies are declared for the AMD64 Debian package; the exact package layout and original pinned trust anchor remain unchanged.

## Reference APIs

Pango public cursor-boundary contract: https://docs.gtk.org/Pango/struct.LogAttr.html and https://gnome.pages.gitlab.gnome.org/pango/Pango/func.get_log_attrs.html . Runtime-only build hosts use the public C ABI (Linux amd64). XRandR monitor API uses the public RandR 1.5 interface; no shell invocation.

## Tests

`native-gui-edit` and `native-gui-monitor` are registered in CTest. `native-task-view` includes Unicode filter coverage. Run the manual Python X11 tests in `native-core/tests/gui/test_r28_editor_x11.py` and `test_r28_monitors_x11.py` **only** as disposable ordinary accounts on isolated Xvfb displays with fresh synthetic homes (the editor harness expects a home basename starting with sp28home). Use 3000x1700x24 for the editor, 4480x1440x24 for the virtual monitor test. The monitor fixture modifies only the disposable X server's synthetic topology. Tests never install the package or apply system maintenance.

## Source intake

Reviewed the supplied health/log diagnostic and filesystem repair scripts against the existing native mount-safety reporting and offline-repair workflow. Do not execute or embed the originals: forced unmount, global cache drop, recursive ownership changes, fixed personal mount paths and unconditional success reporting are incompatible with the approved safety model. Existing native safe mount/loop/exFAT evidence is retained. No new script-derived privileged operation is admitted in this GUI-focused checkpoint. Source intake and full legacy parity remain open.

## Release hold

This is an internal engineering candidate, not a production release. No changes to production signing, trust, repository synchronization, installation or PolicyKit acceptance. Keep the previous installed application until the existing owner acceptance gates are met.
