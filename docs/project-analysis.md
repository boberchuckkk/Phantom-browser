# Project Analysis

## Current Base

Latest source base used for analysis: `Phantom-v20`.

## What The Electron Project Does Today

Main files:

- `main.js`: main process, windows, tabs, sessions, permissions, downloads, protocol handling
- `src/chrome.html`: browser shell UI with tabs, navigation, address bar, status widgets
- `src/newtab.html`: branded start page
- `src/settings.html`, `src/whereis.html`, `src/context-menu.html`: secondary UI surfaces
- `preload/chrome.js`: bridge between UI and Electron main process
- `security/*`, `engine/*`: project-specific services

## Important Behavior To Preserve

- custom Phantom look and branding
- browser shell separated from web content
- startup page
- navigation model centered on tabs
- internal pages under project control
- project-specific privacy/security features

## Minimal Browser Slice Needed First

Before porting project features, the CEF branch must first own the fundamentals:

- app process startup
- native main window
- embedded browser instance
- native controls for navigation
- stable startup page

This is the scope implemented in `Phantom-v21-CEF`.
