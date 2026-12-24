# Changelog

## [2.0.1](https://github.com/kanjieater/OmniSaveSwitch/compare/v2.0.0...v2.0.1) (2026-12-24)


### Bug Fixes

* **sysmodule:** drain all root entries in clear_save_root and harden inbound save restore ([#20](https://github.com/kanjieater/OmniSaveSwitch/issues/20), [#21](https://github.com/kanjieater/OmniSaveSwitch/issues/21)) ([61ae37a](https://github.com/kanjieater/OmniSaveSwitch/commit/61ae37a0775a11523bc8d3041ea67cf8393cd9d2))
* **sysmodule:** drain all save root entries and validate/rollback inbound save restores ([b63fbec](https://github.com/kanjieater/OmniSaveSwitch/commit/b63fbeccef8f6f22f7d91dfd842b8eacfa15728e))

## [2.0.0](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.4.0...v2.0.0) (2026-12-02)


### ⚠ BREAKING CHANGES

* **tls:** verify_tls=0 no longer disables HTTPS verification.

### Bug Fixes

* **ci:** restore token-safe versioned releases ([6ac50ad](https://github.com/kanjieater/OmniSaveSwitch/commit/6ac50ad3325f79e24aa93f351404e094c86ffa52))
* **ci:** restore token-safe versioned releases ([e7a42ee](https://github.com/kanjieater/OmniSaveSwitch/commit/e7a42ee9162defcea08de1aef74700ed3dde4c20))
* **tls:** initialize the certificate clock ([4616af5](https://github.com/kanjieater/OmniSaveSwitch/commit/4616af52a92387874d87ec8597a4e693cdf3ed77))
* **tls:** recover preparation at quiescent points ([548e805](https://github.com/kanjieater/OmniSaveSwitch/commit/548e805889bc578ef394121a5e13ccb57939ef75))
* **tls:** use verified mbedTLS with Nintendo CAs ([ed3dbac](https://github.com/kanjieater/OmniSaveSwitch/commit/ed3dbaca044667e2011da58b9e88124c5cb4ef0c))
* **tls:** use verified mbedTLS with system CAs ([2db0e12](https://github.com/kanjieater/OmniSaveSwitch/commit/2db0e127232898a5456f5b82fbe6bb51a577c828))

## [1.4.0](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.3.3...v1.4.0) (2026-07-03)


### Features

* query server offset on init; include next_offset in event POST ([0750ffe](https://github.com/kanjieater/OmniSaveSwitch/commit/0750ffeb590e93abacb8389515e05b8d1d438c68))
* read pdm:qry play events and POST to server activity endpoint ([a0daa6b](https://github.com/kanjieater/OmniSaveSwitch/commit/a0daa6bbf8b6df7d730c2e6666fbb27124aa3a45))
* read pdm:qry play events and POST to server activity endpoint ([52d533f](https://github.com/kanjieater/OmniSaveSwitch/commit/52d533f273a7c6f7eacb5437081fcbec2a62ba6d))
* server-driven PDM offset — query on init, send next_offset on flush ([7cc2e52](https://github.com/kanjieater/OmniSaveSwitch/commit/7cc2e526db4007f058ac01764893ea4d610b1ccb))


### Bug Fixes

* address PR [#13](https://github.com/kanjieater/OmniSaveSwitch/issues/13) review — flush timing, offset safety, constant size ([751e5e0](https://github.com/kanjieater/OmniSaveSwitch/commit/751e5e07db496a8606d7dda2784083961b45cdd5))
* check fsFsCommit result in save_offset; simplify dead branch ([9f25ec8](https://github.com/kanjieater/OmniSaveSwitch/commit/9f25ec8b04f72d6a9b64e1b797a4882fbda5e453))
* defer PDM offset sync until server responds 200 ([113ff0a](https://github.com/kanjieater/OmniSaveSwitch/commit/113ff0a8f6d0e93c91e95aef5156e73f3da8a8d0))
* defer PDM offset sync until server responds 200 ([5e51b93](https://github.com/kanjieater/OmniSaveSwitch/commit/5e51b935d4ee321cce0812a5cfb7f90aa99c7978))
* drain full PDM buffer per flush trigger ([f7e62bc](https://github.com/kanjieater/OmniSaveSwitch/commit/f7e62bcbb60ac6545c9f42a79015d9da00ca6361))
* drain full PDM buffer per flush trigger with idempotency-safe offset ([afa547e](https://github.com/kanjieater/OmniSaveSwitch/commit/afa547e99a81c9858c07dd6cf5fcc9f58a43041c))
* re-query server offset on every flush; untrack committed binaries ([c88b807](https://github.com/kanjieater/OmniSaveSwitch/commit/c88b80713f3ff657e82023523867cbe0d8a8caac))
* remove save_offset; server endpoint is now authoritative for offset ([2b905a7](https://github.com/kanjieater/OmniSaveSwitch/commit/2b905a75fed7918b111bb9ab3d100408e306fbb4))
* treat missing key on 200 as failure; reflow header comment ([d6544ab](https://github.com/kanjieater/OmniSaveSwitch/commit/d6544ab3a4348bb204762563f699143bbb70cfc8))
* update pre-flight guard for longer next_offset closing string ([a632de6](https://github.com/kanjieater/OmniSaveSwitch/commit/a632de6d3649658f456328ba834219de615c5d37))

## [1.3.3](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.3.2...v1.3.3) (2026-06-23)


### Bug Fixes

* remove tracked build artifacts and add gitignores ([600b277](https://github.com/kanjieater/OmniSaveSwitch/commit/600b277f01407a237644b031fefeca87c76113b7))

## [1.3.2](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.3.1...v1.3.2) (2026-06-23)


### Bug Fixes

* annotate version files for release-please and fix extra-files config ([e2a0023](https://github.com/kanjieater/OmniSaveSwitch/commit/e2a0023304e0d20925762d1cf44eb44a35a95696))

## [1.3.1](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.3.0...v1.3.1) (2026-06-23)


### Bug Fixes

* resolve user_key from key filename, not stale global ([#10](https://github.com/kanjieater/OmniSaveSwitch/issues/10)) ([95e5149](https://github.com/kanjieater/OmniSaveSwitch/commit/95e5149d45aced6f4fec09d6344636a4f42a8f47))
* resume upload offset from manifest re-post response ([0bd3d26](https://github.com/kanjieater/OmniSaveSwitch/commit/0bd3d265e0568510ce4e53d9f44621c35cd6f7e6))
* **tests:** stub svcExitProcess and omni_is_disabled for x86 test build ([5b35727](https://github.com/kanjieater/OmniSaveSwitch/commit/5b35727291b6b505b3ddcca77b21a6995ec581e2))

## [1.3.0](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.2.0...v1.3.0) (2026-06-16)


### Features

* **overlay:** display server address from config.ini ([47df98a](https://github.com/kanjieater/OmniSaveSwitch/commit/47df98ac621ace118a01c27ec461256021465a6d))


### Bug Fixes

* convert stateDiagram-v2 to flowchart TD for reliable GitHub rendering ([2ab171d](https://github.com/kanjieater/OmniSaveSwitch/commit/2ab171d8781cee954c23526206cef40929b9751a))
* remove slash and special chars from stateDiagram-v2 labels ([118e97b](https://github.com/kanjieater/OmniSaveSwitch/commit/118e97bbe5876bf601fdf1ebb480970e98313f37))
* replace mermaid block with mermaid.ink pre-rendered image ([86079e8](https://github.com/kanjieater/OmniSaveSwitch/commit/86079e8637fb6d98298a2d3f97a58002cb103125))
* **sysmodule:** revert 256KB buffer to 64KB; add overflow sentinel and explicit log ([562771e](https://github.com/kanjieater/OmniSaveSwitch/commit/562771ea24d418957efd2bea32707e1e5caf8f26))

## [1.2.0](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.1.0...v1.2.0) (2026-06-09)


### Features

* add demo video to README above What You Get section ([0fda385](https://github.com/kanjieater/OmniSaveSwitch/commit/0fda385119cbf0c18ffbec7a44ef90ca84eb6e01))
* include default config.ini in release zip ([422522c](https://github.com/kanjieater/OmniSaveSwitch/commit/422522c33424d35836fa9b1730ef967c072cc286))
* raise save size limit from 1 GB to 5 GB (MAX_CHECKPOINTS 256→1280) ([7435c76](https://github.com/kanjieater/OmniSaveSwitch/commit/7435c7690c6c603142fd5f501078c8bcfc379dcd))


### Bug Fixes

* full-length demo GIF covering complete 24s video ([8c94e38](https://github.com/kanjieater/OmniSaveSwitch/commit/8c94e381d00271394fc6fcb78357a20b2154dee3))
* replace video tag with animated GIF for GitHub README inline playback ([d67baac](https://github.com/kanjieater/OmniSaveSwitch/commit/d67baac0ccccbe752b4e8e8437a9c0fb820a1e00))
* trigger release-build on tag push via PAT; add workflow_dispatch ([473d154](https://github.com/kanjieater/OmniSaveSwitch/commit/473d154920e32e78b3b726729d2012daf3426e1f))
* use --clobber on release upload to allow re-runs ([ebd9819](https://github.com/kanjieater/OmniSaveSwitch/commit/ebd9819e2c23de8c1bfba720688b3e1069fadc5d))
* use release CDN URL for demo video to enable GitHub README playback ([620799e](https://github.com/kanjieater/OmniSaveSwitch/commit/620799ea5da0841fa550f91c6453f1292d71804c))

## [1.1.0](https://github.com/kanjieater/OmniSaveSwitch/compare/v1.0.0...v1.1.0) (2026-06-09)


### Features

* package release as SD card-ready zip archive ([27924d6](https://github.com/kanjieater/OmniSaveSwitch/commit/27924d60adc2cc208d5e7f3dd689692bb9ae3dcd))
* populate client repository from OmniSave monorepo split ([bd29bc0](https://github.com/kanjieater/OmniSaveSwitch/commit/bd29bc07ef43c7275f3110ca585b0142b2870ec6))
* populate client repository from OmniSave monorepo split ([d6c357e](https://github.com/kanjieater/OmniSaveSwitch/commit/d6c357edcfccf3bd00b1252937b657c8fc176a80))

## Changelog

All notable changes to this project will be documented in this file.

See [Conventional Commits](https://conventionalcommits.org) for commit guidelines.
