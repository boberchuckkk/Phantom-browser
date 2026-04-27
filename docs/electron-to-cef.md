# Electron To CEF Mapping

## Core Mapping

| Electron side | CEF side |
|---|---|
| `BrowserWindow` | native Win32 top-level window |
| `BrowserView` | embedded CEF browser instance |
| preload bridge | direct native event/command handling first, CEF JS bridge later |
| `protocol.registerFileProtocol` | custom scheme handler later |
| `session.fromPartition` | `CefRequestContext` per tab later |
| `ipcMain` | native controller layer / CEF process messaging later |

## Migration Stages

### Stage 1

Minimal working browser:

- launch
- window
- embedded CEF browser
- address bar
- back/forward/reload/home
- start page

### Stage 2

Window/controller cleanup:

- separate app/bootstrap/window/client modules
- route navigation through a controller boundary
- prepare service layout for settings/history/bookmarks

### Stage 3

Single-profile browser services:

- settings storage
- history storage
- bookmarks storage
- downloads handling

### Stage 4

Internal Phantom pages:

- internal page router
- `phantom://` scheme
- ported start/settings/project pages

### Stage 5

Project features:

- request filtering
- privacy headers
- tracker blocking
- permission UI
- project-specific security flows

## Current Decision

The first CEF version intentionally uses native controls for the browser shell.

Reason:

- it keeps the first step small
- it avoids depending on a JS bridge before the browser host exists
- it gives a working executable baseline before feature migration starts
