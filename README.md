# 🧠 Phantom Browser

<p align="center">
  <img src="./assets/logo.svg" width="120" />
</p>

<p align="center">
  <b>Experimental Chromium-based browser powered by CEF</b><br>
  Fast • Native • Secure • Pre-Beta
</p>

---

<p align="center">
  <img src="https://img.shields.io/github/v/release/boberchuckkk/Phantom-browser?style=for-the-badge" />
  <img src="https://img.shields.io/github/last-commit/boberchuckkk/Phantom-browser?style=for-the-badge" />
  <img src="https://img.shields.io/github/commit-activity/m/boberchuckkk/Phantom-browser?style=for-the-badge" />
  <img src="https://img.shields.io/github/languages/top/boberchuckkk/Phantom-browser?style=for-the-badge" />
  <img src="https://img.shields.io/badge/engine-CEF%20144-blue?style=for-the-badge" />
  <img src="https://img.shields.io/badge/status-Pre--Beta-orange?style=for-the-badge" />
  <img src="https://img.shields.io/badge/platform-Windows-black?style=for-the-badge&logo=windows" />
</p>

---

## 🌍 Language

* 🇷🇺 [Русская версия](#-русский)
* 🇺🇸 [English version](#-english)

---

# 🇷🇺 Русский

## ⚡ О проекте

**Phantom Browser** — экспериментальный браузер на базе **CEF (Chromium Embedded Framework)**, создаваемый как альтернатива Electron-решениям.

Главная цель:

> создать быстрый, нативный и полностью контролируемый браузер без лишнего overhead.

---

## 🧠 Особенности

### 🌐 Core

* Нативное окно на C++ + CEF
* Вкладки и адресная строка
* Внутренние страницы `phantom://`
* Внешние поисковики (без собственного поиска)

### 📰 Контент

* Мировые новости (RSS)
* Региональные источники (RU):

  * Mediazona
  * Important Stories
  * Verstka
  * Meduza (зеркала)
  * The Moscow Times

### 🔐 Безопасность

* Блокировка рекламы и трекеров
* Шифрование данных (cookies, local storage)
* Подготовка к VirusTotal API

---

## 🧪 Статус

> 🚧 **Pre-Beta**

Сделано:

* UI и основной движок
* История, загрузки, закладки
* Internal pages

В разработке:

* Полная система настроек
* Архитектура вкладок
* Sandbox и безопасность
* Pixel-perfect перенос дизайна из Electron

---

## 🏗️ Структура

```
src/                — C++ ядро браузера
assets/internal/    — внутренние страницы
third_party/cef/    — CEF SDK
docs/               — документация
```

---

## ⚙️ Сборка

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

---

## 🤖 AI в разработке

Проект активно разрабатывается с использованием:

* Claude — архитектура, UX
* OpenAI Codex — генерация кода

---

## 💰 Поддержка

```
BTC: bc1qcgrsx348j2nxl0y83snqn229u8w3yqt6smy5y7
ETH: 0xcd7cC1B34cEF9fCBeDbB9Ab9e6114EaF6CC84f0E
USDT(TRC20): TBURxyEjYnYWxWTG2Cy1qRsw2DE3j7sXoj
SOL: 3VzRiN2gokNtX2MiSr4Yhgf7GGHVknikg5KzhM9r8S8K
```

---

# 🇺🇸 English

## ⚡ About

Phantom Browser is an experimental browser built on **CEF (Chromium Embedded Framework)** as a native alternative to Electron-based solutions.

Goal:

> build a fast, minimal-overhead, fully controllable browser.

---

## 🧠 Features

### 🌐 Core

* Native C++ window with CEF
* Tabs and navigation
* Internal `phantom://` pages
* External search engines only

### 📰 Content

* Global RSS-based news
* Regional independent sources

### 🔐 Security

* Ad & tracker blocking
* Local data encryption
* VirusTotal API (planned)

---

## 🧪 Status

🚧 **Pre-Beta**

**Done:**

* Core engine
* UI base
* History / bookmarks / downloads

**In progress:**

* Settings system
* Tab architecture
* Security & sandboxing
* Electron design parity

---

## 🏗️ Structure

```
src/                — core browser logic
assets/internal/    — internal UI pages
third_party/cef/    — CEF SDK
docs/               — documentation
```

---

## ⚙️ Build

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

---

## 🤖 AI-assisted Development

Built with support of:

* Claude
* OpenAI Codex

---

## 💰 Support

```
BTC: bc1qcgrsx348j2nxl0y83snqn229u8w3yqt6smy5y7
ETH: 0xcd7cC1B34cEF9fCBeDbB9Ab9e6114EaF6CC84f0E
USDT(TRC20): TBURxyEjYnYWxWTG2Cy1qRsw2DE3j7sXoj
SOL: 3VzRiN2gokNtX2MiSr4Yhgf7GGHVknikg5KzhM9r8S8K
```

---

## ⚠️ Disclaimer

This project is experimental.
Use at your own risk.
