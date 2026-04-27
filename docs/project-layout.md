# Project Layout

`Phantom-v42-CEF` keeps the runtime files separated from the native code and bundled CEF SDK.

## Top Level

- `src/`
  Native C++ application code, windowing, bridge handlers, browser tabs, data storage, downloads, and news loading.
- `assets/internal/`
  Internal `phantom://` pages and shared JavaScript bridge used by the browser UI.
- `docs/`
  Migration notes and project documentation.
- `third_party/cef/`
  Local CEF SDK used for Windows builds.
- `CMakeLists.txt`
  Main build entry for the CEF desktop app.
- `cef-project-CMakeLists.txt`
  Upstream reference CMake file kept for SDK parity checks.

## Internal Pages

- `assets/internal/newtab.html`
  Start page, onboarding overlay, changelog overlay, and curated news UI.
- `assets/internal/settings.html`
  Browser settings page for privacy, language, search, and startup preferences.
- `assets/internal/bridge.js`
  JS bridge that forwards internal page actions into the native C++ layer.

## Notes

- Legacy duplicate HTML files were removed from the root `assets/` folder in `0.3.0-cef`.
- `0.1.2-cef` keeps news fetching off the UI path, tightens onboarding behavior, and refreshes packaging metadata for the current pre-beta branch.
- Generated build folders should stay outside versioned source control.
