# Changelog

## 0.1.5-cef - 2026-04-22

- Moved `History` and `Bookmarks` to the same compact classic visual style as the old Phantom settings page.
- Repacked the portable and installer artifacts again under `0.1.5-cef` so no stale `PortableRuntime` from older builds is reused.

## 0.1.4-cef - 2026-04-22

- Repacked the portable and installer artifacts under a new version so the portable runtime no longer reuses the stale `0.1.3-cef` extraction directory.
- Rebuilt the internal `Settings`, `History`, and `Bookmarks` pages into the refreshed `v44` packages.

## 0.1.3-cef - 2026-04-20

- Restyled internal `History` and `Bookmarks` pages so they now match the Phantom browser shell more closely.
- Added automatic GitHub release detection and in-browser prompts to open the latest release page.
- Expanded customization with:
  - news theme selection
  - world source mix presets
  - Russia feed source presets
  - safe search level
  - reduced motion mode for internal pages
- Expanded first-run setup so users can configure search safety, news theme, source mix, and motion level on first launch.
- Refreshed packaging metadata for the new `0.1.3-cef` portable and installer artifacts.

## 0.1.2-cef - 2026-04-18

- Moved new-tab news loading to a background cache so onboarding and extra tabs no longer freeze while feeds load.
- Simplified the start page layout and delayed heavier rendering until after the onboarding/update overlay closes.
- Hardened onboarding interactions with explicit overlay event delegation and pointer handling.
- Moved the blocked counter into the top bar and restored a green `Pre Beta` status badge beside the browser title.
- Removed Yandex from the available search engines and normalized older settings back to supported engines.
- Added a browser-styled context menu for internal `phantom://` pages.
- Fixed packaging metadata so the portable and installer builds target the correct versioned folder and artifact names.

## 0.3.0-cef - 2026-04-18

- Added a real first-run setup overlay on the new tab page.
- Added persistent version acknowledgement for one-time "What's new" updates.
- Optimized the new tab page by removing remote search suggestions and simplifying heavy effects.
- Switched the Russian regional news feed to curated independent outlets and mirrors:
  - Mediazona
  - Important Stories
  - Verstka
  - The Moscow Times
  - Meduza
  - Fontanka
- Kept a curated world news feed separate from regional news.
- Cleaned up the project structure for GitHub preparation:
  - removed legacy duplicate assets from `assets/`
  - added `.gitignore`
  - updated `README.md`
  - added `docs/project-layout.md`

## 0.2.7-cef

- Previous CEF pre-beta state before onboarding, curated feeds, and new-tab optimization.
