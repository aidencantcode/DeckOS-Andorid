# Decisions log

Format: `## YYYY-MM-DD — Title` · **Decision** · **Why** · **Alternatives considered** · **Revisit if**

## 2026-11-25 — Starter kit baseline
- **Decision:** Fork Pegasus Frontend (GPLv3) on Qt 5.15 as upstream does; DeckOS shell is a new built-in QML theme; new features are C++ services exposed as a `deckos` QML object; reference themes are study-only.
- **Why:** Upstream Android toolchain (prebuilt Qt 5.15.10, NDK r21e) already works; all reference themes target Qt 5; license separation (BigScreenFE is CC BY-NC-SA, StMini unlicensed with Valve assets).
- **Alternatives:** Qt 6 port (more work, breaks QtGraphicalEffects-based themes); keep everything in QML like BigScreenFE (insecure keys, no caching, no hashing).
- **Revisit if:** a Qt 5 limitation blocks a headline feature on Android.

## 2026-11-25 — Branch model and where the docs live
- **Decision:** In `./deckos`, branch `master` stays a pristine mirror of `upstream/master`; all DeckOS work happens on `main` (feature branches `feat/<area>-<thing>` off `main`). `docs/`, `catalog/` and `CHANGELOG.md` moved into the repo; the top-level `CLAUDE.md` stays outside (unversioned) and notes the new paths.
- **Why:** A clean `master` makes upstream syncs a plain fast-forward followed by `git merge master` into `main`, and keeps the diff against upstream easy to read. Versioning the docs keeps the roadmap/decisions in step with the code.
- **Alternatives:** Commit straight on `master` (muddles upstream syncs); keep docs outside the repo (unversioned, drift).
- **Revisit if:** the owner wants a different default branch name on GitHub.

## 2026-11-25 — Release flow, version numbers, GitHub presentation
- **Decision:** Windows PC build is the test gate; only builds that pass it are shipped. Shipping = `tools/ship.ps1` tags `v0.<phase>.<build>` and pushes; the tag triggers the Android workflow, which publishes a GitHub pre-release with the signed APK. `versionCode = major*1000000 + phase*1000 + build`. Full spec: `docs/13-release-flow.md`.
- **Why:** Owner wants to test on device only builds that already work on PC, and to grab APKs straight from the Releases page on the handheld (artifacts need a GitHub login and come zipped). A version-derived `versionCode` is reproducible and identical locally and in CI, unlike the CI run number (which differs per workflow and resets if workflows are renamed) or upstream's commit count (meaningless across forks).
- **Alternatives:** Build an APK on every push (wastes CI time, floods the owner with untested builds); CI run number as `versionCode` (the original `03-dev-loop.md` plan).
- **Also:** Upstream `.github/FUNDING.yml` and Pegasus issue templates replaced by DeckOS issue forms (upstream support is credited in the README instead). Upstream tags are not pushed to the DeckOS repo so its tag list shows only DeckOS versions. These files may conflict on upstream syncs — keep ours.
- **Revisit if:** the owner wants nightly builds of every push, or a Play Store/F-Droid channel.

## 2026-11-25 — Windows PC toolchain (verified: unmodified Pegasus builds, tests pass, theme loads)
- **Decision:** Qt **5.15.2** `win64_mingw81` + MinGW-w64 **GCC 8.1.0** (`qt.tools.win64_mingw810`), both installed with **aqtinstall 3.3.0** (standalone `aqt_x64.exe`) from download.qt.io; **SDL2 2.32.10** MinGW dev libs (libsdl-org release, same SDL version as upstream CI); **qmake** build with `USE_SDL_GAMEPAD=1 USE_SDL_POWER=1` and upstream's `-Wall -Wextra -pedantic`. Git for Windows 2.56.1. All of it lives in `../toolchain/` next to the repo (never committed; override with `DECKOS_TOOLCHAIN`). Scripts: `tools/env.ps1`, `build.ps1`, `test.ps1`, `check.ps1`.
- **Baseline (2026-11-25, upstream `3702598c`):** clean build 1.6 min at `-j12`, 0 warnings in `src/`/`tests/` (only Qt-header `-Wpedantic` and SortFilterProxyModel deprecation noise), **23 suites / 191 tests pass**, Pegasus Grid theme loads with a fixture library (5 games, 2 systems) in a portable config.
- **Why MinGW, not the MSVC 2026 already on this PC:** GCC's warnings/behaviour are closer to the Android NDK's clang than MSVC's; upstream's Windows releases are MinGW builds; the docs prescribe it; fully self-contained (no VS dependency).
- **Known version skew:** Android CI uses Qt **5.15.10**; 5.15.2 is the newest open-source 5.15 with official Windows binaries. Fine for development; if a bug only reproduces on one side, suspect this first.
- **Windows quirks found (workarounds are in the scripts):**
  - `sh.exe` on PATH (Git-bash) breaks qmake's MinGW makefiles → `env.ps1` builds a minimal PATH with `Git\cmd` only.
  - QTest output doesn't reach a redirected stdout here, so `make check` logs look empty → `test.ps1` runs each suite with `-o <file>,txt` and parses the totals.
  - `windeployqt` (default or `--release`) fails with "Unable to find the platform plugin": aqt's MinGW plugin DLLs carry a PE debug directory, so windeployqt classes them as *debug* and skips them all. **Fix:** `windeployqt --debug` — plugins are then accepted, and the Qt libraries still come from the exe's import table (release DLLs). Verified: the deployed folder runs with only `System32` on PATH. Used by `tools/deploy-windows.ps1`.
  - PowerShell 5.1 mis-binds positional `Set-Content` arguments next to the dynamic `-Encoding` parameter (path and value get swapped, a file named after the value appears in the working directory) and `-Encoding utf8` writes a BOM → scripts write files with a BOM-less `[IO.File]::WriteAllLines` helper.
  - Pegasus only reads `metadata.pegasus.txt` directly inside each `game_dirs.txt` entry (not recursively) — fixtures must list each system folder.
  - The `offscreen` platform has no system fonts (`QFontDatabase: Cannot find font directory`) → the DeckOS theme must bundle its fonts (planned anyway); the smoke test must not count this line as a theme warning.
  - No OpenSSL 1.1.1 DLLs yet → "SSL support not available" on PC. Add them (aqt `tools_openssl_x64`) before Phase 2 networking.
  - Pegasus's PC-only providers (Steam/GOG/…) scan this machine → smoke tests must disable them for deterministic results.
- **Alternatives:** MSVC 2019-ABI Qt build with VS 2026 (works, upstream AppVeyor uses it, but further from Android); official Qt online installer (needs a Qt account); building Qt 5.15.10 from source (hours, little gain).
- **Revisit if:** a Qt 5.15.2-vs-5.15.10 difference bites, or a later Qt 5.15.x MinGW binary becomes available.

## 2026-11-25 — `windows-build/`: a double-clickable Windows build for the owner
- **Decision:** `tools/deploy-windows.ps1` copies the exe + `windeployqt` runtime + `SDL2.dll` into `<DECKOS root>/windows-build/` (outside the repo, next to `toolchain/`), in portable mode with a tiny fake library and windowed, PC-importers-off settings. `tools/check.ps1` runs it as its **last** step, so the folder only ever holds a build that passed the gate. App files are overwritten each time; `config/` and `test-roms/` are created once and kept. Never deletes anything.
- **Why:** the owner asked for an easy way to try each Windows build themselves; the old `build/run/` only worked with the toolchain on PATH. Living outside the repo keeps 100 MB of Qt DLLs out of git, and `-Clean` builds can't wipe the owner's settings.
- **Alternatives:** a zip artifact from CI (slower loop, Linux CI doesn't build Windows); a static Qt build (hours of Qt compilation for a dev convenience).

## 2026-11-25 — Rebrand: what changed, and what deliberately didn't
- **Decision:**
  - Installed app ID `com.deckos.frontend` is set as `applicationId` in `build.gradle`. The manifest `package` (= Java namespace `org.pegasus_frontend.android`) and all Java/JNI class paths stay, so upstream Java/JNI changes still merge cleanly.
  - FileProvider authority → `${applicationId}.files` (Java builds it from `getPackageName()`). With upstream's fixed authority Android refuses to install DeckOS while Pegasus is installed (`INSTALL_FAILED_CONFLICTING_PROVIDER`).
  - Data dirs: app + org name `deckos` → Android config in `<shared storage>/deckos/` (Pegasus uses `/pegasus-frontend/`), PC `%LOCALAPPDATA%\deckos` or portable `config\`. DeckOS does not pick up an existing Pegasus config — clean separation.
  - Version: `GIT_REVISION` (qmake and CMake) = `git describe --tags --match v[0-9]*` without the `v`, so the log header, Help → About and Android `versionName` all show the DeckOS version. `versionCode` is computed in `.qmake.conf` (qmake can't multiply → zero-padded concatenation, tested on sample tags).
  - The build target stays `pegasus-fe` (the native lib name inside the APK; referenced by CMake, CI and packaging files across ~12 upstream files). Nobody sees it: CI names the APK, the Windows folder gets `DeckOS.exe`.
  - Icons: placeholder "D" mark from `tools/make-placeholder-icons.ps1` (shapes only, no fonts), written over upstream's icon files in place — same names, so no manifest/build changes. Final art is a Phase 7 item. Splash: Qt's `android.app.splash_screen_drawable` with a background-colour + icon layer-list (first checked on device with 0.0.1).
  - Help → About/Licenses credits Pegasus and every bundled library (SortFilterProxyModel MIT, QtApng BSD-3-Clause, SDL2 zlib — verified via GitHub API 2026-11-25; OpenSSL acknowledgment for Android). Every library added later goes there too.
  - Changed English UI strings lose their community translations (fall back to English). Acceptable: English first.
  - **Left alone on purpose:** upstream's misspelt `android.theme` manifest attribute (fixing it would apply a parent-less style — revisit with Phase 1 theming); `setOrganizationDomain("pegasus-frontend.org")` (invisible on our platforms); copyright headers; the `PEGASUS_HOME` env var.
- **Alternatives:** renaming the manifest package and moving the Java sources (large diff on every upstream merge for no user-visible gain); renaming the build target (same).

## 2026-11-25 — Direction change: private personal build on StMini + BigScreenFE
- **Owner decision:** no public release. DeckOS is the owner's own Steam Deck-style frontend for the Odin 3, so it is built directly **on StMini 0.3.1** (the UI, as-is, incl. its sounds and fonts) with **BigScreenFE's RetroAchievements panel** on the game page — instead of the "study, then rebuild" plan. The GitHub repo was switched to **private** the same day; APKs are for the owner's devices only. Golden rule 1 / `11-repos-and-licensing.md` are suspended for this personal build (root `CLAUDE.md` updated). Before anything could ever be published, `src/themes/deckos/` must be replaced with original work (`src/themes/deckos/CREDITS.md`).
- **How it's wired:** `src/themes/deckos/` is compiled into the app (`themes.qrc`) and is the default theme (`AppSettings.cpp`). Imported byte-for-byte first (commit "Import StMini … unmodified"), every change since is marked `DECKOS:`.
- **Scaling:** StMini uses fixed pixels for a 1920×1080 screen. `theme.qml` draws it on a 1920×1080 logical canvas scaled to the window (Odin 3 = ×1.0). Near-square screens keep at least 75% of the height-fit scale (Retroid Pocket Classic ×0.75 → 1653×1440 logical) instead of shrinking to ×0.65; some StMini top-bar items misplace there (known, Odin first). BigScreenFE's `vpx()` is shadowed inside the theme (×1.5 = Pegasus at 1080p) so it isn't scaled twice.
- **RetroAchievements:** game page tab 3 (was COMMUNITY) = ACHIEVEMENTS → `RAGameInfoSection` (title + console match against the user's RA history, fallback to the console's game list; `API_GetGameInfoAndUserProgress`). Down from the tab enters the badge rows, Up/B return. No account → "Connect account" → `RALogin` (BigScreenFE's credentials popup + controller keyboard; Android's own keyboard also works by tapping the field). Verified 2026-11-25 on PC with the owner's account (Chrono Trigger 2/76, DKC 0/71).
- **Credentials:** stored by BigScreenFE's code in Pegasus `api.memory` (`<config>/theme_settings/deckos.json`, plaintext — on Android in `/sdcard/deckos/`). Accepted for this private build (RA Web API key is read-only and regenerable); moving them to an encrypted store is a later item. The owner's keys are in `DECKOS\secrets\api-keys.env`, never in the repo or APK.
- **Bugs fixed in the imported code:** BigScreenFE's unqualified property writes inside XHR callbacks ("Invalid write to global property" → endless spinner, no results); callbacks after the page closed; StMini's double page creation on first navigation, out-of-scope `sideMargin`/`updateUnfilteredGames`, anchors in a Column, undefined bindings, an undefined `currentGame` in Game Info, "Freands" typo, and `Battery.png`/`battery.png` case mismatches (invisible on Windows, broken in the APK).
- **Windows HTTPS:** Qt 5.15 needs OpenSSL **1.1.1**; Qt's and MSYS2's repos only carry 3.x now. Used FireDaemon's `openssl-1.1.1w.zip` (no hash published any more) after checking both DLLs carry a **valid FireDaemon Technologies Authenticode signature**; installed to `toolchain/openssl-1.1.1w/`, copied next to `DeckOS.exe` by `deploy-windows.ps1`. Android keeps Pegasus's own bundled OpenSSL.

## 2026-11-25 — Repo temporarily public (owner decision)
- **Decision:** the owner made the GitHub repo **public** so test APKs download on several handhelds without signing in to GitHub; it goes private again when development ends. The builds stay for the owner's own devices (README asks visitors not to fork, mirror or share).
- **Accepted risks (owner informed first):** forks and clones made while public stay public after the repo goes private again; `src/themes/deckos/` (StMini — no license, Valve Deck sounds, Arial, Gilroy; BigScreenFE — CC BY-NC-SA) is publicly visible, so a DMCA takedown of the repo is possible.
- **Checked before flipping:** no API key or signing password in any commit (`git log --all -S` per secret), no key/credential files ever committed, DeckOS commits carry only the GitHub noreply address. `ci.yml` (runs on PRs) uses no secrets; `android.yml` (uses the signing key) runs only on tags and manual dispatch, which need write access.
- **Alternative offered:** keep it private and serve the newest APK on the home Wi-Fi from the PC (declined).

## 2026-11-25 — StMini 0.4 base, boot animation, Pegasus settings merged into the theme (build 0.0.3)
- **Owner request:** use StMini v0.4 (owner's zip), replace Pegasus's loading screen with the Steam Deck boot video, remove Pegasus's menu and show *every* Pegasus setting in the theme's Settings, add a user name/picture to the side menu ("a full merge, not a skin"). Owner also asked to treat this as a personal project: reusing original theme/reference code is fine (rule 1 stays suspended for `src/themes/deckos/`).
- **Re-apply, not re-implement:** v0.4.22 is ~33k QML lines (0.3.1: ~15k) with its own Settings (8 sections), a SteamGridDB picker, a game-properties screen and responsive layouts. Our 0.0.2 changes were small (ACHIEVEMENTS tab, vpx shadow, bug fixes), so v0.4 replaced 0.3.1 wholesale and those were re-applied (`DECKOS:` markers). Unmodified copy in `reference/stmini-0.4/`. Only the 26 assets the QML references were imported (5.6 MB of 25 MB; e.g. 11 MB of unused Noto JP fonts dropped). Case fixes again (`Battery.png`, `Bouncing.gif` vs the names the QML uses). `gamedata/files.qml` ("Local Files") was linked but missing — written new.
- **Scaling:** v0.4 lays itself out on a 1080-tall logical canvas whose width follows the screen (Retroid 1240×1080 → 1240 wide, verified), so the 0.0.2 `deckScale` workaround is gone. v0.4's Accessibility "interface scale" slider was saved but never applied; it now sets the canvas height (UI ×0.8–×1.2). Side-menu buttons follow the canvas height so larger scales still fit.
- **Boot:** `src/frontend/BootLayer.qml` replaces `SplashLayer.qml` (Pegasus logo + bar, deleted): black, plays `assets/boot.mp4` (owner's 4K H.264 clip re-encoded to 1080p Main@4.1 with ffmpeg 8.1 from BtbN — dev tool in `toolchain/ffmpeg/`, 350 KB → 178 KB), any button skips, waits for the library, fades out 600 ms. Video once per start; later reloads show a thin progress line. Android splash and window background are plain black so nothing flashes before it. On this Windows PC DirectShow has no H.264 decoder → the video is skipped after an error (falls straight to the fade); Android's MediaPlayer decodes it natively. v0.4's "Show Boot Animation" toggle is not wired yet.
- **Pegasus menu:** with the built-in theme, `main.qml` no longer opens Pegasus's menu (B/Start/right-edge swipe) nor its "no games" screen; third-party themes (no settings UI) still get it. v0.4 used `Qt.quit()` (not connected in Pegasus — Exit did nothing); now `Internal.system.quit()`.
- **Where each Pegasus setting went:** Settings > *General* (rebuilt): language (real list; v0.4's box was a placeholder), 24-h clock, fullscreen (PC), mouse/touch, hide-after-launch delay. *Library* (new): game folders (list, remove with a double press, add via a new controller folder browser `parts/FolderPicker.qml`), Android folder access (SAF), reload, scan on launch, validate files, show missing, data sources. *Controller*: real pad name; "Test and remap buttons" + "Button shortcuts" open Pegasus's gamepad/key editors as overlays (Pegasus look kept for these two advanced screens for now). *System* (rebuilt): version, build date, log path, theme picker (pick, then "Switch theme" — an accidental Left/Right must not swap the UI), open-source licenses (Pegasus's Help screen). *Profile* (new): name (BigScreenFE's controller keyboard), picture (image picker), RetroAchievements account, Steam profile placeholder. New pages share `parts/DeckSettingsPage.qml` (rows as data; StMini's look and settings.qml's navigation contract).
- **Profile:** stored in theme memory (`profileName`, `profilePicture`); shown in every side-menu copy (14 — StMini duplicates the menu per screen; edited by script) and in the top-bar avatar; falls back to the RA account, then "Player". StMini's sign-in page and the ACHIEVEMENTS tab now share one RA account (`ra_api_user`/`ra_api_key`).
- **Backend fixes:** `Memory::set` skips unchanged values; `api.memory`'s change signal is queued (StMini saves settings from change handlers → synchronous re-evaluation of every memory binding = binding loops + a disk write each). `FolderListModel` gained `count`/`get()` for QML pickers.
- **Bug found by the tour:** the settings row component first skipped headings recursively → stack overflow (0xC00000FD) when two headings met; now iterative. Lesson: a QML Repeater fed a JS array copies rows into QVariantMaps and drops their functions — feed it the length and index the array.

## 2026-11-25 — Scraper, game edits and the `deckos` backend module (build 0.0.4)
- **Owner request:** auto-scrape (Settings and per game), scrape **descriptions** for everything, SteamGridDB first plus ScreenScraper/"OpenGameDB" or whatever fits; rename games and edit descriptions in Properties.
- **Where data lives:** not in the user's `metadata.pegasus.txt` (other tools own those files) but in `<config>/deckos/game_overrides.json`, keyed by the game's first file ("file:<abs path>" / "uri:<uri>"), plus image files in `<config>/deckos/media/<system>/<rom>/`. A new internal provider (`providers/deckos_overrides`, not cacheable, runs last — also after a game-index cache restore) applies it on every load. The values a game had before are kept in `game.extra` (`deckos_original_*`) so "Undo" works without a reload.
- **Live updates:** `Game` metadata properties and all `Assets` properties were `CONSTANT` upstream; they now notify (`Game::metadataChanged`, `Assets::changed`). `Assets::set_first/remove_uri` added (scraped art is shown first; other sources' files stay listed).
- **Sources (verified 2026-11-25 with live calls):** TheGamesDB v1 `Games/ByGameName` (overview, release_date, players, ids; `include=boxart` → front box art, `base_url.large`); developer/publisher/genre names via `/v1/Developers|Publishers|Genres` fetched once and cached in `deckos/thegamesdb_names.json`. The owner's key showed **~1000 lookups/month**, so each game is looked up once (entry gets `scraped`), auto mode only covers games never tried, the remaining allowance is shown, and HTTP 403 stops further lookups. SteamGridDB v2 (`search/autocomplete`, then `grids?dimensions=600x900` → poster, `920x430,460x215` → steam, `heroes` → background, `logos` → logo; static, no NSFW/humor). libretro thumbnails: `thumbnails.libretro.com` served an empty index, so the GitHub mirror `raw.githubusercontent.com/libretro-thumbnails/<System_Name>/master/Named_{Boxarts,Snaps,Titles}/<No-Intro name>.png` (box art, screenshot, title screen; no key). Platform ids from `/v1/Platforms`.
- **Not used (yet):** ScreenScraper needs developer credentials (devid/devpassword) DeckOS doesn't have; IGDB needs a Twitch client id/secret. Both can slot in as further steps.
- **Matching:** search name = title without (tags)/[tags], ", The" moved to the front, " - " → ": "; exact normalised match preferred, TheGamesDB region USA/Japan from the ROM tag as tie-breaker; platform filter from the collection short name. Descriptions the user typed (`edited_description`) are never replaced by a scrape.
- **Keys:** scraper keys in `<config>/deckos/scraper.json` (plaintext, like the RA key — encrypted store is still a roadmap item). "Load keys from a file" reads `<config>/api-keys.env` (same KEY=VALUE format as `DECKOS\secrets\api-keys.env`) so each handheld is set up by copying one file; values are never logged.
- **Network etiquette:** one game at a time, requests in sequence, 400 ms between games, 20 s timeouts, User-Agent "DeckOS (Pegasus Frontend fork)", downloads verified as PNG/JPEG/WebP before saving, new file name per download (image caches show the new art).
- **Tested on PC** with the owner's keys: all 14 test games found (TheGamesDB + SteamGridDB + libretro), art on Home / game page / Game Info, names resolved, edits and undo live; 7 new unit tests (`tests/backend/deckos`).

## 2026-11-25 — Big libraries: cache-first starts, Refresh vs Full rescan (build 0.0.5)
- **Owner request:** cached loading for big libraries; a quick *Refresh* (new ROMs) and a *Rescan* (removes deleted ROMs, per platform).
- **What exists:** the fork already had a game index cache (`GameDataCache`, used when "scan on launch" is off) keyed by a fingerprint of metadata files only — new ROM files in an `extensions:` collection went unnoticed. Now the fingerprint also covers each game folder and its direct subfolders (their mtimes change when entries are added/removed), "scan on launch" defaults to off, and `deckos.refreshLibrary()` reloads without forcing (cache if nothing changed, full scan otherwise). Verified on PC: unchanged → "Skipping full scan…, restore took 0ms"; ROM added → fingerprint mismatch → full scan → found.
- **Not yet:** a true per-platform rescan needs DeckOS's own ROM scanner (Pegasus always rebuilds the whole list). Planned with the folder scanner: per-system generated metadata, so "Rescan SNES" rewrites one file. Folders nested deeper than one level below a game folder don't change the fingerprint (Full rescan covers them).
- **Boot animation:** v0.4's "Show Boot Animation" switch now controls the boot video (read from the theme's memory, which Pegasus loads before the window is created).

## 2026-11-25 — ROM folder scanner + emulator catalog from NeoStation (build 0.0.6)
- **Owner request:** iiSU/Daijishou-style "pick your ROM folder", auto emulator commands for recognised emulators, exposed/editable launch arguments, a generic start; owner pointed at `misobadev/neostation-frontend` for launch args.
- **Catalog source:** NeoStation (Dart/Flutter, **GPL-3.0** — compatible, credited in the licenses screen and `catalog/README.md`) has 127 per-system JSONs with folder aliases, extensions, RA console ids and Android `am start` arguments for ~1500 emulator variants (RetroArch cores, NetherSX2/ARMSX2, Eden/Sudachi forks, Azahar, Dolphin forks, Winlator variants…). Converted (not hand-copied) by `tools/import-neostation-catalog.ps1` into a compact `systems.json` (117 systems; store/meta systems and entries needing NeoStation-only `{tags.*}` dropped). Studied NeoStation's launcher: `{file.localuri}`/`{file.uri}` = content/file URIs → mapped to Pegasus's `{file.uri}` (FileProvider content URI); `{file.path}`/`{file.dir}` kept; RetroArch `LIBRETRO` short names are expanded by NeoStation at launch, DeckOS expands them when writing the command (`/data/data/<pkg>/cores/<core>_libretro_android.so`). Launch commands are editable per system, so a wrong guess is fixable on the device.
- **Design:** ROM folders are separate from Pegasus's game folders (`<config>/deckos/rom_library.json`); nothing is written into them. The scan (QtConcurrent) matches the picked folder or its subfolders against aliases, collects files (depth 4, skips media/BIOS/save folders and hidden files, hides parts referenced by `.m3u`/`.cue`/`.gdi`), and writes one `<config>/deckos/library/<system>.metadata.pegasus.txt` per system (`collection`, `shortname` = catalog id, `launch`, `x-deckos-emulator`, `x-ra-console`, then `game:`/`file:` with cleaned titles — tags kept only where two files would get the same name). Unchanged files are not rewritten (game index cache stays valid); only changed scans trigger a library reload. `SearchContext` always includes `deckos/library` as a game folder. "Rescan one system" = scan with a system scope; systems no longer found get their file removed.
- **Emulator choice:** automatic = installed + catalog default (RetroArch core marked default) → any installed → catalog default; installed apps from Pegasus's own `MainActivity.appList()`. Per-system override and custom command in `rom_library.json`. On PC nothing is "installed", so commands are Android ones (PC is only for testing the UI).
- **Not yet:** per-game "Launch with…", RetroArch core presence check (NeoStation's RetroArchCoreChecker), PS3 folder games, SAF-only folders (DeckOS uses All-files access paths), first-run wizard (the Library page does the job for now).

## 2026-11-25 — RetroAchievements by ROM hash, one keyboard everywhere (build 0.0.9)
- **RA matching:**
  - The RA tab matched games by fuzzy title. That can show the wrong set (hacks, regional versions, similar names), and it can't tell whether the emulator will actually unlock anything.
  - Now RetroArch's method is used: the ROM is hashed with **rcheevos** (the RA team's reference library, MIT) and looked up in RA's per-console hash list.
  - **rcheevos is vendored, not a submodule:** only the hashing files from v12.5.0, unmodified, in `thirdparty/rcheevos` (about 260 KB). This avoids pulling its whole repo and test data into every CI checkout; updating means copying the same files again. Built as C with `RC_NO_THREADS` (the hashing code takes no locks).
  - **Zips:** for cartridge systems, the largest file inside the zip is hashed, as RetroArch does. Arcade, DOS and Arduboy zips go to rcheevos as-is (arcade sets are hashed by name). Zips are read with **miniz** 3.0.2 (MIT, vendored unmodified in `thirdparty/miniz`), through `QFile`.
    - **Correction:** 0.0.9 first used Qt's private `QZipReader`. Its header ships in the Android and Linux Qt builds, but the class is compiled out there (it belongs to the disabled ODF-writer feature), so both CI builds failed and 0.0.9 has no APK. Lesson: a private header being present doesn't prove the feature is built — compile against the real target before relying on it.
  - **Not hashed:** CHD (needs a libchdr-backed reader for rcheevos — possible later) and 7z. Both fall back to the title match.
  - **RA API use:** `API_GetGameList` with `f=1&h=1`, 500 per page (checked live 2026-11-25).
    - Each console's list is cached for 7 days, then fetched again; it's also fetched again after a day when a hash isn't in it, since a set may have been added.
    - At most one download per console per run, even after a failure. The key is never logged.
  - Hashes are cached by path + size + mtime, so each ROM is read once.
  - A title match is now labelled "Matched by title". When the hash was computed but RA doesn't know it, a note says achievements may not unlock.
- **Keyboard:** the owner disliked the compact BigScreenFE keyboard, which had no paste key. StMini's full-width Customization keyboard became `SteamKeyboard.qml` and is used by every text entry, including RA login.
  - StMini's controller table for its last row was shifted: A on "Paste" typed a space. Every key's action is now read from the key itself.
  - Labels shrink on narrow screens.
- **Boot animation:** the boot layer's opacity was bound to keyboard focus. The theme takes focus as soon as it loads (about 1 s in on a cache-first start), which faded the animation out early. Not visible on PC, where the video can't play. It now has its own `shown` flag, the page below is disabled while it's up, and the video is dropped only after the fade.
- **Side menu double press:** StMini's close animation hides the panel 400 ms later without checking whether it was reopened, and each page's focus timer (50–100 ms after a close) took focus away from a reopened menu. Both are fixed in `theme.toggleLeftBar`, shared by all 14 screens.

## 2026-11-25 — Stable Alpha 0.1.0 plan: PServer for device control, ClusterTune without an API
- **ClusterTune** (github.com/AurelioB/ClusterTune, MIT, v1.3.0, read 2026-11-25) exposes nothing to other apps:
  - Its exported components are the launcher activity (no extras), a boot receiver, and a Quick Settings tile plus tile activity that only the system can bind.
  - Its profiles live in a private DataStore.
  - So DeckOS can't ask it to switch profiles. Instead DeckOS writes the same limits itself: `cpufreq/policyN/scaling_max_freq` and kgsl `max_gpuclk`.
  - It uses ClusterTune's bundled presets (credited).
  - "Custom" = the first profile of a ClusterTune export file (`{schemaVersion, socModel, profiles:[{id,name,maxFrequencies:{policy:kHz},gpuMaxFrequencyHz}]}`).
  - **Alternative:** ask ClusterTune's author for an intent API. That's the owner's call, and DeckOS would still need a fallback.
- **PServer** (`ServiceManager.checkService("PServerBinder")`, transact code 0, Parcel = int32 2, command string, `"0"`, no interface token) is the AYN/Retroid firmware's command runner. ClusterTune documents the protocol from the AYN Thor.
  - DeckOS uses it instead of Shizuku or root. It adds no permission and the user sets nothing up.
  - Commands are kept short: a script DeckOS writes to its private folder, run with `sh`.
  - Output comes back as a file in the same folder.
  - Absent → the features are hidden or fall back to Android settings.
  - **Risk:** it's an undocumented firmware interface and may change with updates. Every use is probed and fails soft.
- **Vendor modes** are read from `Settings.System` (`performance_mode`, `fan_mode`; mapping from ClusterTune's HUD code, *verify* on both handhelds) and written with `settings put system …` through PServer.
- **FPS:** SurfaceFlinger's frame counter, sampled through PServer only while the HUD shows FPS. Shizuku was considered and dropped: it needs a pairing step on every boot without root, and it's more code.
- **Lag:** the theme rebuilt whole screens on each navigation (one `Loader`).
  - Done in 0.0.11: Home and Library are kept alive once built (dropped when Settings opens). Going back costs 1 ms on PC instead of a rebuild.
  - Page build and re-show times are logged ("DeckOS: page N built in X ms").
  - `theme` is now an initial property, so pages' `onThemeChanged` runs during creation. `settings.qml` and `media.qml` defer their work with `Qt.callLater`.
- **Android play time and return from games (0.0.11):**
  - Upstream Pegasus tears down the whole QML engine at every launch on Android (`platform_requires_hiding`) and rebuilds it at once, because `am start` returns immediately. So the UI was rebuilt while the emulator started, and every session was saved as ~0 s of play time.
  - DeckOS now keeps the engine loaded. Qt doesn't render or run the event loop in the background (`background_running=false`).
  - The session ends when the app is active again after having left the front (`InGame::beginSession` / `sessionEnded`). If DeckOS never left the front within 15 s, the launch is treated as failed.
  - It can be turned off ("Keep DeckOS loaded while playing").
  - **Trade-off:** DeckOS's memory stays in use during games. A foreground service is already running then, so DeckOS is unlikely to be killed.
- **Quick Access without pausing:** the same panel view is hosted either by the activity or by a `TYPE_APPLICATION_OVERLAY` window, or a `TYPE_ACCESSIBILITY_OVERLAY` window when the controller shortcut opens it, which needs no permission. The notification now opens it through `SessionService` (`getService` PendingIntent), so no activity is involved.
- **Controller shortcut:** an `AccessibilityService` with `flagRequestFilterKeyEvents` is the only non-root way to see buttons while another app is in front. Only the completing button is consumed.

## 2026-11-25 — Launch cover: a snapshot of the launch screen in an overlay window
- **What:** the game page's launch screen stays over the game while the emulator starts, then fades away to the game. Emulator loading screens and pop-ups (Winlator's boot screen, splash screens) are never seen. Owner idea, 0.0.12.
- **How:**
  - Right before the launch, `InGame::showLaunchCover` grabs the Qt window (`QQuickWindow::grabWindow`) with the Steam logo GIF and the spinner made transparent, and hands the pixels to Java over JNI (an `int[]`, no file).
  - `LaunchCover` shows them 1:1 in a full-screen, non-focusable, non-touchable overlay window, and plays the GIF (`android.graphics.Movie`, the only player that can start mid-loop) and the 8-dot spinner on top, from where they were. So the hand-over can't be seen.
  - The game starts 200 ms later underneath. After the chosen time (2–20 s, default 5) the window fades out in 600 ms.
  - It goes at once if DeckOS comes back to the front, if the launch fails (`eventLaunchError`), or if DeckOS is still in front 8 s later. With the accessibility service on, any controller button ends it early.
  - The top and bottom bars fade before the snapshot, so no frozen clock or button hints sit over the game.
- **Needs** "Display over other apps" or DeckOS's accessibility service (`TYPE_ACCESSIBILITY_OVERLAY`, no permission). Without either, or with the launch animation off, launching works as before (3.2 s wait, then launch).
- **Alternatives:**
  - Redraw the launch screen natively in Java: two copies of one design that would drift apart.
  - Keep DeckOS's activity in front while the emulator loads behind it: Android pauses the activity behind, and many emulators stop loading when paused.
- **Limits:** an application overlay sits under the status bar, so a status bar the emulator shows while starting may appear over the cover. The accessibility overlay doesn't have that problem. While the cover is up, touches don't reach the game (Android 12+ blocks touches through opaque overlays); the controller does.
- **PC:** no cover. `DECKOS_COVER_DUMP=<file.png>` saves the snapshot and logs the rectangles, to test the hand-over math.

## 2026-11-25 — Performance overlay font; ScreenScraper status
- **Font:** the performance overlay (HudView) uses Unispace Regular and Bold (Ray Larabie / Typodermic, CC0 public domain, version 5.000). The owner supplied it for the Steam Deck overlay look. It is in `src/app/platform/android/assets/fonts/`; Android's own font is the fallback. Quick Access keeps the system font.
- **ScreenScraper (verified 2026-11-25):**
  - Every API call needs DeckOS developer credentials. `jeuInfos.php` without them: 403 "Erreur de login : Vérifier vos identifiants développeur !".
  - Only ScreenScraper can issue them (a request on their forum). Borrowing another project's credentials would break their terms.
  - The owner's account login (stored only in the local `secrets/api-keys.env`, never in the repo) was refused by `ssuserInfos.php`: 403 "Vérifier les identifiants utilisateurs". That is the same answer as with no login at all, so the account may not be activated yet. One request each; no retries, to avoid a lockout.
  - Trailer scraping stays blocked until both work.

## 2026-11-26 — Play time from usage stats; Steam menu highlight; root fallback (0.0.15)
- **Owner report:** play time ran whenever DeckOS wasn't in front, and the Steam menu's highlight sometimes vanished. Owner offered Magisk root.
- **The game's app:** `MainActivity.launchAmCommand` hands the `Intent` it starts to `Session.onGameIntent`, which takes its component or package, else what `PackageManager` resolves it to. Android's chooser (`android`) gives "", and then the first app in front is taken. This is exact, where `InGame::packageFromCommand` only parses the text; that stays as the first guess.
- **What's in front:** `UsageStatsManager.queryEvents` every 2 s (new `Foreground`). It gives every activity resume, pause and stop and the screen turning off, each with its time, so play time is exact between reads. A pause or stop ends the time only if it's the activity in front, matched by class: an app moving between its own screens reports the old one's stop after the new one's resume.
  - Usage access is an app-op. DeckOS runs `appops set <pkg> GET_USAGE_STATS allow` through PServer / root at the first launch. Settings › Overlay › *Play time* shows the state and opens Android's screen as a fallback.
  - The accessibility events and the PServer `dumpsys` poll stay as fallbacks and are ignored while the usage stats work. The `pidof` check that labels a session "closed" still runs every 6 s.
  - Settings, the file picker, permission and installer screens never count and are never taken for the game.
  - No game (DeckOS only left): no timer in the notification, Quick Access or the HUD.
- **Root:** `Privileged` uses PServer first. Without it, one long-lived `su` shell, each command in its own background subshell (fire-and-forget like PServer, so a looping script can't block the next). Two refusals or exits stop it until DeckOS restarts. The owner's handhelds have PServer, so Magisk isn't asked. Alternatives: Shizuku (another app to install and start), and `su` per command (a prompt or a toast each time on some root managers).
- **Steam menu highlight:** all 14 copies of the menu button now highlight `leftBar.isOpen && leftBar.currentIndex === buttonIndex` instead of `activeFocus`. The keys already moved by `currentIndex`, so the highlight now always matches what A will open.
- **Focus watchdog** (`theme.qml`, every 300 ms while active): with a menu open (tracked by `toggleLeftBar`), focus outside it is moved back into it. With no item focused (null, the content item, the theme root or the page host), the page's `resumeFocus()` or `forceActiveFocus()` runs. On PC it fired once, after the boot screen gave the focus up. Home's `focusTimer` no longer runs while the menu or the options are open.
- **Not reproduced on PC:** the exact Android case. Neither fix depends on finding it.

## 2026-11-26 — Running game like Steam; Home row scroll; 0.1.0 as the first stable build
- **Owner request:** with root, track the app DeckOS opened by its process; show it running on DeckOS while it's in the background, Play green again once it's killed; a Steam-style blue Stop on the game page; count play time while the game runs (focus-only counting stops whenever the game leaves the front, even though it's still being played). Keep focus-only counting as the option without root.
- **Process:** new `GameProcess` runs `pidof <package>` through PServer / root every 2 s while a session is open, also while DeckOS is in front (output through a file, like every PServer command). Android hides other apps' processes from normal apps (`hidepid`), so there's no root-free way to know the game still runs; without PServer / root, sessions end when DeckOS is back, as before. The process must be seen once before "gone" counts, since the first polls can run before the emulator has started.
- **Session lifecycle:** `Session.onFrontendResumed` keeps the session (`backgroundSession`) when the process is alive. C++ `InGame` then stays `playing`, sets `running`, restarts the gamepad (`returnedToFront`) and asks `Session.gameRunning()` every second; when it's false, it ends the session, Backend saves the play time and Java clears its state (`sessionFinished`).
  - Stop: `am force-stop`, then the session ends at once. Resume: the game's launcher intent with `FLAG_ACTIVITY_NEW_TASK`, which brings the running task back like its icon in Android's launcher does. Launching the game again would restart the content in most emulators.
  - Pegasus allows one launch at a time (`ApiObject::m_launch_game_file`). A launch while a game still runs now emits `launchWhileRunning`; Backend finishes that session (its play time is saved), then the launch goes on. Library reloads wait until the session ends, because the reload would delete the game file the session ends with. Quitting DeckOS finishes the session first.
- **Play time while running** (Settings › Overlay, on by default with PServer / root): counted from the launch until the process ends, paused while the screen is off (a handheld left asleep with a game open didn't play it). Usage-stats focus changes are ignored in that mode, but they still pick the game's package.
- **Home row:** reproduced on PC. When Settings rebuilt Home, the game row was laid out while its height was still -150, so the tiles had negative widths, and Qt then laid them out from a shifted origin. StMini's `animateToIndex` computed positions from 0 and only re-ran on width changes, so the row sat on empty space: icons "gone", no highlight, and a tap on *View more* scrolled instead of opening. Now `scrollTarget` uses the tiles' real positions (`itemAtIndex`, all ≤ 11 built through `cacheBuffer`). It snaps again on size, count and origin changes and when Home is shown again. ListView's own highlight range and arrow keys are off, because this `currentIndex` shadows ListView's. The tiles' game binding also follows re-sorts (`revision`), since after a played game moved first, the tiles showed the old order while A opened the new one.
- **Taps open directly** on Home's row and Library's grids (selected first, so B returns to them). It took two taps, three in the broken state.
- **The "blue tint" report:** the photos taken after a DeckOS launch show Among Us's own Announcements pop-up (its dimmed backdrop and its controller ring on the X). The AOSP-launch photos show the main menu without it. The HUD window can't take focus (`FLAG_NOT_FOCUSABLE | FLAG_NOT_TOUCHABLE`). A real DeckOS cause was fixed anyway: Quick Access's full-screen root is clickable, and Android 8+ makes clickable views focusable (`FOCUSABLE_AUTO`), so a new window in non-touch mode could give it the first focus and Android drew its default focus highlight over the whole screen. The root, the panel background and the dim layer are now non-focusable without the highlight.
- **Shortcut needing several presses:** the combo required Select held before Start. Pressed together, Start often arrives first. Either order now works.
- **0.1.0:** at the owner's request, this ships as 0.1.0, the first stable build (a normal GitHub release marked Latest, titled "DeckOS 0.1.0"), ahead of roadmap F's device checklist. `ship.ps1` now starts a new phase at build 0 (`x.y.0`), not 1.
- **Alternatives:** usage-stats-only "running" (Android reports no event when a process is killed); `ActivityManager.moveTaskToFront` for Resume (needs the task id, which apps can't list for other apps); polling `dumpsys activity processes` (heavier than `pidof`).

## 2026-11-26 — DeckOS folder, own artwork, keys.txt; Steam menu index (0.1.1)
- **Owner request:** a folder picked/named at the first start (like iiSU) for all media, keys and logs, sorted by system and game with readable names; set own pictures (hero, icon, logo, capsules, screenshots, trailer) by picking files with Android's file manager, without touching config files. Keys in a text file the owner copies over, so nothing is on GitHub.
- **Folder (new `MediaLibrary`):** its path is kept in `<config>/deckos/folder.txt`. `GameOverrides::mediaDir()` becomes `<folder>/media`, else the old `<config>/deckos/media`. `isOwnMedia` knows both, so what was saved before is still recognised and moves in when a folder is picked; picking the same folder again tidies names. The games already loaded get the new addresses directly: a library reload emptied Home for a moment. Android: the shared storage is writable through the "All files" access DeckOS already has.
- **Names:** `hero`, `logo`, `capsule` (600×900), `wide-capsule`, `boxart`, `trailer`, `screenshot-NN`; the user's own are `custom-<name>`. Files keep their name across rescrapes, so image URIs get `?v=<time>` so Qt's image cache reloads them (not for videos). The theme's `.gif` check uses `indexOf`, so the query doesn't hide animated covers.
- **Own artwork = `custom` in the overrides entry:** applied after `assets`, so it wins (`set_first`); screenshots list the user's before the scraped ones. A scrape only writes `assets` and only deletes its own stems, so the user's files survive it. Remove = delete the file, drop `custom.<asset>`, drop the URI (the scraped one is next in line).
- **Picking:** Android's `ACTION_OPEN_DOCUMENT` (`QtAndroid::startActivity`), and the content URI is copied by `com.deckos.media.MediaFiles` on a worker thread (trailers can be large). Also DeckOS's own `FolderPicker` in file mode (controller; the only picker on PC). A pick for the hero, logo or capsules clears an older SteamGridDB "online pick", which `getAssetSource` prefers over the game's files.
- **keys.txt:** the existing importer (`Scraper::importKeys`) reads `<folder>/keys.txt` first; a template is written with the folder. Read at start and on return to DeckOS when its mtime/size changed (`keys-read.txt`). Plain text on shared storage (CLAUDE.md asks for encrypted storage) at the owner's explicit request: it's their device and file. Values are never logged.
- **Log:** copied to `<folder>/logs/lastrun.log` when DeckOS goes to the background, every 5 minutes and at quit; Android can end a backgrounded app without warning.
- **Steam menu:** pages set the menu's selection from `theme.currentPage`, and pages past Settings (game page 8, Properties 14, search 9…) left it on no button. `theme.menuIndex()` maps them to Home, and `fixMenuIndex` runs when the menu opens and in the focus watchdog.
- **Customization's `theme`:** StMini declared its own `theme` property there, which nothing set, so it hid the Properties page's. Removed, as in details.qml.
- **Alternatives:** moving the whole config folder (Pegasus fixes it at start; settings and caches don't belong in a user folder); SAF tree URIs (Qt and Pegasus need paths; "All files" access is already there); a library reload after moving media (empties Home).

## 2026-11-26 — Your own collections; Android apps open like the home screen opens them (0.1.2)
- **Owner request:** put a game into a collection from the game page (an existing one, or a new one named there), like Add to favorites, so games can be kept apart from the other Android apps. And fix Android apps behaving oddly when opened from DeckOS (Pegasus does it too), after studying NeoStation.
- **Collections (new `UserCollections`, `deckos.collections`):** a list next to the library, like Pegasus's favorites: `<config>/deckos/collections.json`, one entry per collection with the games' `GameOverrides::keyFor` keys. Entries for games not found right now stay.
  - `Backend::onScanFinished` applies it right before `setGameData`, after `GameDataCache::save`, so the game index cache never holds the user's collections, and removing one can't be undone by a cache restore.
  - **Order matters:** DeckOS reads a game's *first* collection as its system (`GameOverrides::gameMediaDir`, the scraper, the play-time card, RetroAchievements fall back to the list). Pegasus sorts a game's collections by name, so a user collection called "Action" would have become the system. The user's are appended after the game's own and never sorted in (`Game::addCollection`).
  - **Live changes:** `Collection::addGames/removeGames`, `Game::addCollection/removeCollection` and `ApiObject::addCollection/removeCollection` update the models in place (same model objects, so bindings like a tile's game count follow). No library reload: that empties Home for a moment.
  - A name that matches an existing collection in any case adds to that one. Only memberships the user made can be taken out; a system's or a metadata file's collection shows as "From your library". An emptied user collection leaves the list (the object stays, a page may hold it).
  - **UI:** *Add to collection...* in the game page's options (⚙) and in the Library's Ⓧ menu, both opening the same full-page picker (`CollectionPicker.qml`) with ticks, then *New collection…* with the Steam keyboard. The Library hands over a sorted model's row, so the picker takes the game from its `modelData`. The Library's Collections tab lists `api.collections`, so new ones show there at once.
  - **Game index cache:** it stored games with DeckOS's artwork addresses already applied, so after 0.1.1 moved and renamed the files it still listed old ones (a "Cannot open …/screenshot-<number>.png" warning on the game page). `OverridesProvider` now clears DeckOS's addresses (`GameOverrides::dropOwnMedia`) before applying a game's whole entry.
- **Android apps (`AppLaunch.java`):** Pegasus opens apps with `am start -a MAIN -n <app>/<activity>`, without the launcher category. Before reusing a running app, Android compares the new intent with the one that started its task (`Intent.filterEquals`: action, categories, package, component, data). The home screen sends `Intent.makeMainActivity(component)` (MAIN + LAUNCHER, no package) with `NEW_TASK | RESET_TASK_IF_NEEDED`. Pegasus's intent never matched it, so an app already open from the home screen (or opened there after DeckOS) got a second copy of its first screen on top: games started over and showed their start-up pop-ups again. Among Us's Announcements pop-up over a dimmed screen in the owner's photos (0.1.0 notes) is exactly that.
  - `MainActivity.launchAmCommand` turns any command that only opens an app (MAIN or no action, a component or a package, no data/type/extras/other categories) into the home screen's intent. Emulator launches (data, extras, VIEW) are untouched. The Android app scan now writes `-c android.intent.category.LAUNCHER` and the launcher activity it found (`App.java`; `getLaunchIntentForPackage` prefers an INFO activity), so the command shown in DeckOS is the real one. Commands in the game index cache are fixed in Java anyway. An activity renamed by an app update falls back to the app's launcher entry.
  - **Resume** used `getLaunchIntentForPackage` (package set → no match with the home screen's task) without `RESET_TASK_IF_NEEDED`: for an emulator whose task was started on its game screen, Android then put the emulator's main menu on top instead of bringing the game back. It now uses the same home-screen intent.
  - **NeoStation** (GPLv3, studied in `third_party_refs/`, nothing copied) uses `getLaunchIntentForPackage` + `NEW_TASK`. That has the launcher category but also the package, so it still doesn't match a task the home screen started; DeckOS matches the home screen exactly instead. NeoStation also turns off Android's default focus highlight, in its own theme only.
  - **Not done:** opening the app in touch mode. After D-pad navigation Android is in keyboard mode, and the launched app starts there too; an app with no focus style of its own then shows Android's default focus highlight until the screen is touched. Leaving keyboard mode needs a real touch or hidden APIs, and nothing reported so far points to it.
- **Alternatives:** collections as a Pegasus provider (would be sorted in and cached); writing `collection:` entries into the metadata files (changes the user's files, not possible for Android apps); `LauncherApps.startMainActivity` (also sets the package).

## 2026-11-26 — Touch mode for app launches; Library focus; one power menu; collections settings (0.1.3)
- **Owner report:** the app-launch oddity was unchanged after 0.1.2 (the intent fix), the Library's controller highlight goes missing until a game is tapped, Properties has no way back, and renaming a game does nothing.
- **Touch mode (`TouchMode.java`):** the 0.1.2 note's "not done" is now done. Before `startActivity` for an app (only when `AppLaunch.asHomeScreen` matched, and only if DeckOS isn't already in touch mode), DeckOS adds an 8 × 8 px `TYPE_APPLICATION_PANEL` window to its activity and injects one tap on it with `Instrumentation.sendPointerSync` from Qt's thread.
  - An app may inject into its own windows without `INJECT_EVENTS`. On Android 13+ `Instrumentation` targets the caller's uid, and the touch-mode switch is allowed because DeckOS owns the focused window. The launch cover (also DeckOS's) may be the window on top; same effect.
  - Bounded: 0.4 s for the panel, 0.7 s for the tap on a worker thread; the app opens anyway. The result goes to DeckOS's log (`touch mode: …`, read by `ProcessLauncher` through `android::last_launch_note`), because the owner can send that log but not logcat.
  - Emulators opened with a game are left alone: some show touch controls depending on the mode, and none showed the problem.
  - **Alternatives:** `input tap` through PServer/root (a tap on DeckOS's Qt surface could press something; needs privileges); reflection on `ViewRootImpl.ensureTouchMode` (hidden API); the accessibility service's `dispatchGesture` (only when that service is on).
- **Library focus:** `getCurrentGridView()` took the first *visible* tab page. A tab switch changes `currentPage` 150 ms into its animation, so Down pressed in that window focused the old tab's grid, which was hidden right after: Qt keeps focus on hidden items, so no game was highlighted and the D-pad moved the hidden grid until a tap (reproduced on PC with LB + Down). It now uses the tab on screen, or the one a switch is going to. The new tab's grid takes the focus after the switch and when an async Loader finishes. A 400 ms watchdog returns focus lost inside the page to the grid, and the Library has `resumeFocus()` like Home.
- **Theme focus watchdog:** also recovers focus held by an invisible item, after two checks in a row so fading items aren't caught. It finishes a page change stuck for 2.5 s: `isTransitioning` stuck at true would block page changes and this check for good. Both log what they did.
- **Power menu:** the 9 per-page copies of StMini's Close menu became one in `theme.qml` (Exit, Restart DeckOS, Restart/Shut down device, Cancel). The device rows follow Pegasus's `allowReboot`/`allowShutdown`, so UI automation's `--disable-menu-*` flags still hide them. On Android they use `svc power reboot|shutdown` through PServer or root. Restart DeckOS starts `RestartActivity` in a `:restart` process, which waits for the old process to end and opens DeckOS again (Qt can't restart in place); on PC a detached copy starts on quit. The page under the menu is no longer disabled: that dropped its focus chain, and Home came back on its search bar.
- **`theme.currentGame` is always the game object:** Library, Home and Search handed over a `SortFilterProxyModel` row (a copy of the roles, the game in `modelData`). `deckos.setGameTitle(QObject*)` got null and did nothing, and the copy's fields never updated. The theme now unwraps `modelData` on assignment. A rename copies the game's `custom_assets_<title>` memory entry (SteamGridDB picks, custom titles) to the new name.
- **Custom SteamGridDB title:** it lived only in theme memory, read by the artwork browser. It's now also saved with the game's overrides (`sgdb_title`, `deckos.setGameSteamGridTitle`; titles saved before sync when Customization opens), and the scraper's SteamGridDB search uses it.
- **Collections settings:** hidden and renamed collections are part of `collections.json` (`hidden`, `renames`: original name → user name). `UserCollections::apply` renames (the short name, i.e. the system, stays) and takes hidden ones out of the list after the user's entries are applied; they stay parented to the API object so games keep them. Relinking a ROM system's folder is `RomLibrary::linkFolder` (`SystemState.link`, replacing the found targets for that system).
- **Notifications:** `SteamToasts.qml` over every page; `theme.notify({id, title, text, icon, progress, timeout})` updates in place by id. Used for scraping and ROM scans; ready for achievements.
- **Settings:** Power and Accessibility tabs removed (battery percent → General; accessibility → Customization); Scraping and Collections tabs added; StMini's theme switcher and second SteamGridDB key removed.

## 2026-11-27 — RetroArch's own config; one loading screen for scans; collection icons; catalog additions
- **Decision (RetroArch):** every RetroArch command gets `--es CONFIGFILE "/storage/emulated/0/Android/data/<package>/files/retroarch.cfg"` when it has none: in `deckos::launch_command` (catalog commands) and again at launch in `ProcessLauncher` for any `RetroActivityFuture` command (a game's saved "Launch with…" command, a system's custom command, hand-written metadata). Only 6 of ~1,268 RetroArch entries in the NeoStation-derived catalog passed it, so RetroArch started on a blank default config (owner report: no shaders, hotkeys, controller binds).
- **Why that path:** it is the config RetroArch's own launcher uses; ES-DE and Pegasus's metagen-android (app.js, checked 2026-11-27) pass the same one. Android 11+ hides other apps' `Android/data`, so DeckOS can't check that it exists; it is passed as is.
- **Not added:** metagen's `-e QUITFOCUS` (RetroArch quits when it loses focus, which would end the game when DeckOS's overlay shows) and `--activity-clear-task` (a behaviour change nobody asked for).
- **Decision (loading screen):** `frontend/LibraryLoading.qml` sits above everything in `main.qml`. It shows during a ROM scan the user started (`RomLibrary::scanForeground`) over the darkened interface, then during the library reload and while the theme is rebuilt (over the boot screen, after the first start). It has a progress bar, a running game count from the scan's thread (`ScanProgress`, atomics polled every 120 ms), the current system, tips with the StMini, BigScreenFE and Pegasus credits, and B to cancel the scan (nothing is written then). The start-up check (`scanInBackground`) stays quiet with its notification card.
- **Why:** the owner's ROM library "froze, went black": the scan already ran on a thread, but nothing showed, and the reload unloads the whole theme behind a black boot screen until it is rebuilt.
- **Alternatives:** keep the theme loaded through reloads (it holds pointers to the Game objects the reload deletes; too risky now).
- **Decision (collection icons):** `UserCollections` keeps a picture per collection (in `collections.json`, file copied into `<config>/deckos/collection-icons/`), with `custom` (in use) and `fit` (shown whole) flags, so switching back to the dynamic collage keeps the picture. A rename moves it. SteamGridDB is searched and the picture downloaded in C++ (`Scraper::findArtworkGames/findArtwork/saveArtwork`, its own requests, outside the scrape queue); QML loads only the CDN thumbnails.
- **Decision (catalog):** `catalog/deckos-systems.json` (hand-written) is merged on top of the generated `systems.json` (`Catalog::merge`), and a system can list `gameFolders` markers so a folder game (PS3 `PS3_GAME/USRDIR/EBOOT.BIN`, PS4/PS5 `eboot.bin`, Xbox `default.xbe`, Xbox 360 `default.xex`) is one game, listed by its folder. PS4 and PS5 are new systems without emulators until the owner sends the emulator repos. Names of existing systems are never changed there: a system's name is its collection's name.

## 2026-11-27 — Game records (game.txt); reload race; SteamGridDB picks as files; game page kept (0.1.5)
- **Decision (records):** `GameOverrides` writes `<media>/<system>/<rom>/game.txt` (Pegasus-style `key: value`, continuation lines, artwork paths relative to the folder) whenever an entry with DeckOS artwork changes, and deletes it on "reset". `OverridesProvider` reads records back for games that got no entry: it lists the media folder once per load (one listing per system), matches by ROM folder name, and checks the record's file name (and parent folder when two systems share a name). A match is saved under the game's current key.
- **Why:** the owner's scraped data "goes missing": entries are keyed by the ROM's full path, and the same folder can reach DeckOS by another path (`/sdcard` vs `/storage/emulated/0`, re-added folders, SD card names), and `game_overrides.json` lives in app-private config while the media lives in the DeckOS folder. The owner suggested per-game text files like Pegasus's metadata.
- **Caveat found while testing:** before `SearchContext::finalize` a game has no files model (null); providers must use `current_filepath_to_entry_map()`. The first version crashed on start without `game_overrides.json`.
- **Decision (reload race):** `GameOverrides` remembers keys changed since its last `reload()` (the provider's snapshot); `Scraper::onLibraryReady` applies them to the new game objects and re-binds queued jobs whose `QPointer` went null in the reload.
- **Decision (SteamGridDB picks):** the QML SteamGridDB page kept web URLs in theme memory (`custom_assets_<title>`), read first by six pages and loaded from the CDN every time (and bindings never re-read memory). `MediaLibrary::localizeWebPicks` downloads each pick, assigns it as the game's custom asset (the same path as a file picked from storage), then blanks that URL in memory, so every page falls through to the local file. It runs after each library load (migration) and right after a pick.
- **Decision (game page):** page 8 joins Home/Library in the page cache and is incubated asynchronously 1.5 s after start (`pageLoader.prebuild`); `resumePage()` resets it for a different game and keeps its state for the same one. Open time on PC went from 214-463 ms to 1 ms.

## 2026-11-28 — Stuck HUD, one game at a time, "running" = has an activity, thumbnail cache (0.1.6)
- **Stuck HUD (cause found):** `Session.onFrontendResumed` stopped `SessionService` and then, via `setGameFocused(false)`, posted one more `apply()` to the main looper. When the stop's `onDestroy` ran first, that `apply()` saw `hud == null` and added a new HUD that nothing owned. The stats loop had stopped, so it froze, and every later session drew another on top. It only happened when the game was still "focused" at that point, i.e. not closed through Quick Access (Exit game had already unfocused it).
  - **Fix:** `destroyed` guard, `main.removeCallbacksAndMessages` in `onDestroy`, one process-wide HUD (`sHud`, replaced and never doubled), and no HUD once the game's app has ended.
- **"Running" = process AND an activity in Android's task list** (`dumpsys activity activities`, "Hist #" rows), via PServer / root. An emulator closed from its own menu keeps a cached process for minutes, so `pidof` alone kept the session "running", and Resume opened the emulator's main menu. If firmware's dump has no "Hist" rows, the process alone counts as before.
  - Checked every 0.7 s while DeckOS is in front (2 s in game), and on demand (`checkNow`). The output file is polled every 100 ms. C++ reads `gameRunning()` every 250 ms.
- **One game at a time:** `ApiObject::launchWhileRunning(file)` now reaches `InGame`. With a game running behind DeckOS, the launch is dropped and `launchBlocked` asks the theme. The theme's `LaunchGuard` (all Play buttons go through `theme.playGame`) asks to close it. `InGame::closeRunning` force-stops it, re-sends the stop every 2 s, and ends the session only once Java's fresh check says it's gone (10 s timeout → "couldn't close"). Then it launches the waiting game.
  - Same-game Play: `checkRunning` → Resume if alive, else end the session and launch.
  - **Alternative rejected:** finishing the old session and launching on top (the old behaviour). The previous emulator kept running, and same-emulator launches resumed the wrong state.
- **Thumbnail cache (`ImageCache`, `image://deckthumb/`):** `QQuickAsyncImageProvider` on a 2-4 thread pool.
  - The requested size is rounded up to fixed buckets. Thumbnails are written as JPEG q88 (PNG if alpha) under the cache dir, keyed by SHA-1 of path + size + mtime + bucket. Memory LRU is 160 MB. `warmLibrary` pre-makes the whole library's covers on one low-priority thread.
  - Tiles were `AnimatedImage`s (QMovie, no shared pixmap cache, decoded at full size on the GUI thread) plus a second full-size synchronous `Image` per tile for the focus glow. GIFs still animate when animated covers are on.
  - **Alternatives:** plain `Image` + `sourceSize` only (no disk cache: every start decodes full PNGs again); QML's pixmap cache (2 MB of unreferenced images in Qt 5, too small).
- **Frosted bars:** each page's `globalBlurSource` (the whole page drawn again into an FBO every frame, only ever shown blurred) now renders at 1/3 resolution (`textureSize`).
- **Back from Change artwork:** pages read `steamGridSource` from theme memory and set it to `null` after use. The next visit read `null` and navigated to page `null`. Replaced by `theme.artworkReturnPage` / `propertiesReturnPage`, set in `openPage`. `finalizeNavigation` turns any non-number into Home.

## 2026-11-28 — What's New / Friends / Recommended, videos, updates, Store, Downloads (0.1.7)
- **Feeds (`deckos/Feeds`):** RSS/Atom through `QXmlStreamReader` in C++ (rule 5: no HTTP in QML for new features; StMini's GameSpot fetch went through the third-party rss2json proxy).
  - Sources live in `<DeckOS folder>/feeds.json` (written with defaults, user-editable); content is cached in `<config>/deckos/feeds-cache.json`.
  - Defaults, each checked 2026-11-28: retrohandhelds.gg/feed/, retroachievements.org/rss-news, gamespot.com/feeds/news, and YouTube channel feeds (`/feeds/videos.xml?channel_id=`, no API key) for Joey's Retro Handhelds (UCwUiHJUm1wpSaUXiQt_H12A), Retro Game Corps, Retro Handhelds, Taki Udon, ETA PRIME and Retro Dodo.
  - **Joey's own site (joeysretrohandhelds.com) is behind bot protection and has no feed.** His channel's Retro Newscast (each video lists its sources) is the honest source for his news; it isn't scraped.
  - YouTube's feeds sometimes answer 503: the cache stays, and a failed feed is retried after 5 min.
- **RetroAchievements:** endpoints checked in api-docs.retroachievements.org on 2026-11-28.
  - New sets: `API_GetClaims k=1`, SetType 0, one card per game. Community: `API_GetRecentGameAwards`. Achievement of the Week: `API_GetAchievementOfTheWeek` + `API_GetGame` for its pictures.
  - Friends: `API_GetUsersIFollow`, then `API_GetUserSummary` per user (Status, RichPresenceMsg, LastGame), one at a time 350 ms apart, every 2 min only while a Friends view is shown.
- **Discord:** reading a user's friends list or presences needs a user token (self-botting, against Discord's terms; it can get the account banned), so it isn't done (CLAUDE.md: nothing that can get the owner banned).
  - Instead: **Lanyard** (`api.lanyard.rest/v1/users/:id`, checked 2026-11-28). A bot in Lanyard's Discord server exposes the presence of members who joined, by user id, and friends are added by id. Rich presence *from* DeckOS (showing "Playing X" on Discord) isn't possible on Android without a token either.
- **Play-time stats:** "best of the week" reads Pegasus's `stats.db` (`plays`: one row per session with start time and duration). It uses its own read-only connection, because the play-time writer uses the default connection on a worker thread.
- **Videos (`VideoActivity`):** YouTube's official IFrame player in a WebView, driven by the controller (no stream extraction, which YouTube's terms forbid).
  - Error 153 in WebViews (2025+): the iframe is written with `referrerpolicy="strict-origin"` and the page is loaded from an https base URL, so a referrer is sent (iframely help page on the error, read 2026-11-28).
  - Embedding refused (101/150/152/153) or no load in 15 s: the YouTube app opens instead. Not verified on a device yet.
  - Rejected: QtWebView (a native view above the Qt surface, awkward focus); in-app stream extraction (terms).
- **Updates (`deckos/Updates`):** GitHub's REST API without auth (60 requests/hour/IP). Checks run at most every 12 h by themselves, every 10 min on demand, and ignore a second press within 15 s.
  - DeckOS reads its own repo's releases (pre-releases included), asset `*_arm64.apk`. **When the repo is made private again the check fails** and says so; a token would be needed then.
  - Emulator sources are in `catalog/emulator-sources.json`: a GitHub repo + asset regex, or a versioned URL template (RetroArch buildbot `stable/{version}/android/RetroArch_aarch64.apk`, ppsspp.org `files/{version_}/ppsspp.apk`). Each was checked 2026-11-28.
  - ARMSX2 publishes one APK per Android version (`sdkNN`): the highest one ≤ the device's SDK is picked.
  - Version compare: numbers left to right, missing = 0. Unparseable versions compare release date against the app's last update.
  - Play Store installs (`getInstallSourceInfo`) go to the Play Store page: different signing key, so an update would fail.
  - Install: `ACTION_VIEW` on a FileProvider URI (`REQUEST_INSTALL_PACKAGES`; "Install unknown apps" is opened when missing). Or, opt-in with PServer/root, `pm install -r` from Privileged's world-readable folder; for DeckOS itself that's followed by `am start` so it reopens.
- **Store:** StMini's store page was a mock (banners, fake sales). Page 2 now loads `pages/StoreContent.qml` inside the same chrome page as Friends and Chat (3) and Downloads (5). `nothing.qml` became that host; its old ReferenceErrors (`flick`, `cancelButton`, `topNavRow`, `focusTimer`) are fixed.
- **Downloads of other apps:** a `NotificationListenerService` keeps title, text, app and progress of notifications with a progress bar, in memory only. Access is granted with `cmd notification allow_listener` through PServer/root, or in Android's settings.
- **Shelves:** `ShelfView`/`ShelfCard` with explicit scrolling. ListView's highlight range did nothing without a highlight item: lower shelves were focused off-screen.

## 2026-11-25 — 0.0.13 report (Retroid Pocket Classic): presets, Quick Access focus, shortcut, screenshots
- **Underclock presets for every chip:** ClusterTune ships presets for CQ8725S and QCS8550 only. Elsewhere `bundledFor` makes DeckOS's own Small / Medium / Large: ~85 / 70 / 55 % of each cluster's top, snapped down to its table, ids `deckos_*`, tagged "DeckOS preset". The seeding key became `<soc>#2`, so devices that had already seeded zero presets get them once.
- **Quick Access blank rows (the "gaps"):** `Ui.settingRow` re-added the toggle with WRAP_CONTENT params, and `Toggle` had no `onMeasure`. As "wrap content", a plain View takes all the width it's offered, which squeezed the labels to zero. `Toggle` now measures itself, and `settingRow` keeps a child's own size.
- **Quick Access focus:**
  - Opened from the notification (a tap), the window is in touch mode, where `requestFocus()` does nothing. Opening now uses `requestFocusFromTouch()`, and a D-pad or A press with nothing focused lands on the current tab.
  - Focused items get a light 2 px outline on top of the fill.
  - Not confirmed on the device, because there's no way to see it from here.
- **Controller shortcut:** Android 13+ "restricted settings" can block a sideloaded app's accessibility service. On AYN / Retroid, *Turn on* adds the service to `enabled_accessibility_services` itself through PServer; the settings show enabled vs actually running.
  - **Alternative kept in reserve:** a PServer `getevent` loop for the combo. It works without accessibility, but can't swallow the buttons.
- **Home highlight after returning:** it didn't reproduce on PC (minimize / restore). On return to the front the theme calls the page's `resumeFocus()`; Home restarts the highlight animation (`highlightOn` off then on) and puts the focus back on its zone.
- **Screenshots:**
  - TheGamesDB `/v1/Games/Images?filter[type]=screenshot` (format verified 2026-11-25) plus libretro's Named_Snap, up to 5 per game, saved as a list (`assets.screenshot` may now be an array; `GameOverrides::apply` adds them all).
  - Games scraped before get one screenshot-only pass (`shots` marker). It keeps their date and sources, and stops asking TheGamesDB below 200 monthly lookups left (938 on 2026-11-25).
- **Local Android check:** `tools\check-android.ps1` (docs/03-dev-loop.md). Qt 5.15.2's Gradle wrapper (5.6.4) can't run on JDK 17 or with AGP 7.0.2, so for `-Apk` the script moves the generated wrapper to Gradle 7.3.3. The repo's Gradle files stay as CI needs them.

## 2026-11-25 — 0.0.12 report: cover opacity, play time in the game, Exit game, notification
- **Launch cover opacity:** Android 12+ caps an app overlay window that is `FLAG_NOT_TOUCHABLE` at the maximum obscuring opacity (0.8). The cover was see-through from the start.
  - The cover and Exit game's black window are now touchable (they block touches while up) and stay non-focusable, so the controller still reaches the game.
  - The HUD stays pass-through at 0.8 on purpose.
- **Play time counts only while the game is in front.**
  - The emulator package comes from the launch command (`-n` / `--component` / `-p`, `InGame::packageFromCommand`, unit-tested). Failing that, it's the first app in front after the launch that isn't DeckOS, System UI, a keyboard or the home screen.
  - Which app is in front:
    - the shortcut's accessibility service, which now also gets `typeWindowStateChanged` (package names only; no window content; its Android description says so);
    - otherwise PServer every 5 s: `dumpsys activity activities | grep ResumedActivity`, plus `pidof <package>` to tell when the emulator ends;
    - with neither, as before: until DeckOS is back.
  - Pegasus's PlaytimeStats takes the in-game seconds as the session length (`setNextDuration`, capped at launch-to-return). `onFrontendResumed` now runs before Qt's `onResume`, so the value is final when C++ reads it.
  - **Alternative not taken:** UsageStatsManager. It needs a special permission and has no live events.
- **Exit game:**
  - `am force-stop <package>` through PServer, like the Deck ending a game: unsaved progress is lost, and the dialog says so.
  - Without PServer: DeckOS comes to the front, then `killBackgroundProcesses` (new `KILL_BACKGROUND_PROCESSES` permission).
  - DeckOS opens on Home through `Session.takeExitToHome` → `InGame::exitedToHome`.
- **Notification:** Android 14+ lets users dismiss foreground-service notifications. A `deleteIntent` plus a 10 s check re-post it; Settings › Overlay detects blocked notifications. Swiping DeckOS out of recents still ends the process (Qt exits with its activity), so the notification goes too. Keeping it would need a separate process; not worth it.
- **Quick Access scrolling:** ScrollView's own D-pad handling jumps half a page when the next focusable view is far away. `FocusScrollView` turns that and its snap-into-view off, and glides to keep the focused view inside the middle 60%.

## 2026-11-25 — ClusterTune built in: ported, not embedded
- **Owner request:** bake ClusterTune into DeckOS as a Settings tab with its presets and custom profiles, and keep it updatable from upstream. It's a personal build, and ClusterTune is MIT, so including its code is fine with attribution: `src/backend/deckos/ClusterTune-LICENSE.txt` and the in-app "Based on ClusterTune" row.
- **Decision:** port its core instead of embedding the app.
  - ClusterTune is ~25k lines of Kotlin and Jetpack Compose. DeckOS's Qt 5.15 Gradle build has Java 8, `compileSdk` 30 and no Kotlin, so Compose would need a new build (a toolkit change). Its UI is also touch-first.
  - The detectors, the share-file codec, the presets, the import merge and the apply rules went into C++ (`UnderclockCore`, with unit tests on a fake `/sys` tree), plus a thin Java side for Quick Access and boot.
  - The map of upstream files to DeckOS files and the update steps are in `docs/clustertune-port.md`.
- **Applying:** one shell script per apply through PServer, built in C++. Java only runs it, so Quick Access and the boot receiver don't need Qt. C++ hands Java ready-made scripts for Quick Access's steps and for the applied profile.
  - Upstream's privileged host process with a journaled rollback was not ported. DeckOS reads the limits back 1.5 s later and says on the page if one didn't take.
  - Caps are made read-only as upstream does, so the vendor's performance modes can't raise them; Stock makes them writable again.
- **Quick Access keeps the owner's earlier rule:** Stock, the presets, and one profile shown as "Custom", chosen on the page.
- **Not ported yet:** Auto Tune, per-app automation (DeckOS will do per-game profiles), the sleep profile, history, root (`su`).
- **Replaced:** 0.0.11's single imported "Custom" profile (`DeviceControl` presets and import) is gone. Settings › Overlay now points to the new page.

## 2026-11-25 — Upstream bug fixed: PlaytimeStats use-after-free
- **Found:** Linux CI (qmake job) segfaulted after `test_Playtime` had passed all 7 cases; the same code had passed one push earlier and 300 local Windows runs → timing-dependent. Cause in upstream `PlaytimeStats`: the `QtConcurrent` writer captures `this` and emits `finishedWriting()` as its last step; whoever waits for that signal (the test; in the app, shutdown right after a game session is saved) can destroy the object while the worker is still inside the emit.
- **Fix:** writer futures are tracked in a `QFutureSynchronizer<void>`; `~PlaytimeStats()` waits for them. No deadlock risk: the writer never waits on the GUI thread. `// DECKOS:` marked; a candidate to offer upstream.

## 2026-11-25 — DeckOS `android.yml`, signing key, `ship.ps1`
- **Decision:** upstream's first run in the DeckOS repo was green (both ABIs, 4m40s), so `android.yml` is now DeckOS's: triggers on `v*` tags + manual runs only (ordinary pushes get the cheap Linux CI), **arm64-v8a only** (both target handhelds; halves build time), signed with the stable test key from repo secrets via `androiddeployqt --sign … --storetype pkcs12`, `apksigner verify` must show the DeckOS certificate digest, APK named `DeckOS_<version>_<sha>_arm64.apk`, tag builds become a GitHub **pre-release** whose notes are that version's CHANGELOG section. Upstream's master-only release/deploy steps (mmatyas's keystore and staging repo) are gone.
- **Key:** generated with OpenSSL 3.5 (no local JDK): RSA 4096, 30 years, PKCS#12 with `PBE-SHA1-3DES` + SHA-1 MAC — the PKCS#12 flavour every Java/apksigner version reads (OpenSSL 3's AES default needs a recent JDK). Uploaded with `gh secret set` from stdin; never printed.
- **`ship.ps1` runs the gate after tagging locally** (clean build of the exact release commit), not before: the Windows build then carries the release version, and the tested commit is exactly the shipped one. Failure undoes commit + tag.
- **Alternatives:** keytool-generated JKS (needs a JDK on the PC); signing in Gradle config (more upstream files touched); releases on every push to `main` (too noisy for the owner).

## 2026-11-25 — GitHub workflows: one lean Linux CI, Android unchanged for its first run
- **Decision:** Replace upstream `x11.yml` (3 jobs incl. Coveralls coverage upload, .deb/zip packaging, deploy to mmatyas's staging repo) and `macos.yml` with one `ci.yml`: Linux build + unit tests with qmake and CMake, on pushes to `main` and PRs. `android.yml` is left exactly as upstream for the first push, to prove the upstream Android build is green in the DeckOS repo before it is changed to the tag-driven release flow (`13-release-flow.md`).
- **Why:** Coveralls would fail on the DeckOS repo (red ✗ on every push); packaging/deploy steps target upstream infrastructure; DeckOS doesn't target macOS or desktop Linux distribution. Both build systems stay compiled so new DeckOS code can't silently break one.
- **Alternatives:** Keep upstream workflows and ignore failures (noisy, hides real failures).
- **Revisit if:** we ever ship desktop builds.

## 2026-11-30 — Emulator overhaul: checked launch intents, file types per emulator, ids in files
- **Owner request:** properly support every emulator they listed (RetroArch 64-bit, DuckStation, ARMSX2/3, NetherSX2, PS3Native, Bachata-S4(+), Lumen, CapyPS5, KytyPS5(+), Vita3K(-Plus), EmuCoreV, Mupen64Plus AE Turnip, gopher64, M64Plus FZ Pro, WatermelonDS, melonDS, SeedlessDS, AzaharPlus, Azahar, AzaharMMJ, Citra, Dolphin, Cemu, Fractal, Cemu Plus, Eden, Peanuts Native, Lemon, ScarletNX, Hokkaido, BananaNative, Eglantine, eden-nx2-android, Eden-NS2-Android, PPSSPP, hakuX, Xendroid+, XenDroid, X360 Mobile, aX360e, Winlator Ludashi, Bannerlator, WinHub, BannerHub(-Lite/ReVanced), GameHub Lite, GameNative, DroidDeck, EmuHub), accept `.steam` files, and make the Emulators tab less clunky.
- **How they were checked (2026-11-30):** each project's AndroidManifest and launch code read with `gh` (Forgejo API for git.eden-emu.dev / git.capyps5.org). Release-only projects had their APK downloaded and read with `aapt dump badging/xmltree`, then deleted. ES-DE's `es_systems.xml`/`es_find_rules.xml` were used as a cross-check, not a source. The results are in `catalog/deckos-systems.json`, as full entries, args-less relabels and a `remove` list.
- **Fixes found on the way:**
  - X360 Mobile's app id is `emu.x360mobile.com` (the generated entry had `emu.x360.mobile`).
  - WatermelonDS listens for `me.magnum.melondualds.LAUNCH_ROM`, not melonDS's action.
  - melonDS reads its game from the `uri` extra, and its LAUNCH_ROM filter has no data.
  - Dolphin starts a game from its `AutoStartFile` extra, not from VIEW data.
  - XenDroid needs its `xendroid.intent.action.xendroid` action.
  - Two duplicate ARMSX3 "PKG" entries and Lime3DS (same app id as AzaharPlus) were dropped.
- **`{file.id}`** (new placeholder, `ProcessLauncher.cpp`):
  - It is the id in a small text file, following ES-DE's `%INJECT%` convention: a Steam app id (also taken from `steam://rungameid/N`, `/app/N` and `droiddeck://game/N`) or a title id.
  - When the file is empty or binary, the id comes from its name: `[0100…]` / `(CUSA…)` in brackets, else the whole base name; a game folder gives its folder name.
  - `{file.content}` is the first line.
- **File types per emulator** (`extensions` in the catalog):
  - When the system's emulator doesn't take a game's type, that game gets its own `launch:` line in the generated metadata file, using the best installed emulator that takes it.
  - So one Windows/PC folder sends `.desktop` to Winlator and `.steam` to GameNative / GameHub / DroidDeck.
  - A custom command still covers every game.
- **Read access for URIs in extras:** Android grants `FLAG_GRANT_READ_URI_PERMISSION` only for data and ClipData. `ExtraUris.java` copies our FileProvider URIs found in string extras into the ClipData, so melonDS, NetherSX2, Dolphin, aX360e and Xendroid can open the game.
- **Updates/Store:**
  - `host` reads releases from a Forgejo/Gitea server (same JSON as GitHub).
  - `prerelease` follows nightly-only projects.
  - `id: <package>#<build>` lists another build that installs under the same app id; it is offered in the Store but never offers updates, because Android can't tell which build is installed.
  - Emulators that aren't installed are looked up at most once a day, and the time is saved across restarts. ~50 GitHub projects would otherwise spend GitHub's 60 unauthenticated requests an hour in one check.
- **Not possible, with the fallback used:**
  - KytyPS5 / KytyPS5 Plus / PS3Native / Lumen export no game screen (their game activity isn't exported), so DeckOS opens the app.
  - Bachata-S4+ 0.2.7 has no DirectLaunchActivity: `game_id` goes to its main screen.
  - Winlator, Bannerlator and WinHub only read `shortcut_path` (a `.desktop` file, which carries `steamAppId` itself). They can't take a bare Steam id, so `.steam` goes to the apps that do.
  - Builds sharing an app id can't be told apart: Vita3K/Vita3K-Plus, Eden/Eglantine/Eden-NS2, NetherSX2 patch/classic, and the GameHub family.
  - The GameHub family's Store rows open their release pages: which asset carries which app id wasn't checked.
- **Alternatives:** a per-game emulator picker (still wanted; later); reading PARAM.SFO for PS3/PS4 title ids; checking that an emulator's activity exists to tell same-id builds apart (PackageManager can't, the class names are the same).

## 2026-11-30 — Systems tab, GoldBerg offline Steam achievements, PlayStation trophies, permissions page

- **Owner request:**
  - A Systems tab to add systems (DeckOS presets or their own) and set each one's name, icon, folder, sub-folder depth, emulator, command and achievement type.
  - Offline Steam achievements through GoldBerg (fork recommended, the original as a fallback, both installable and removable per game and in every game at once), with popups and the Achievements tab.
  - PS3/Vita/PS4 trophies read from the emulators.
  - Every permission on one page, plus "run in background".
  - A scrolling settings list, and System renamed About.
- **The owner's position on GoldBerg (stated 2026-11-30):** local achievements only; nothing goes to Steam; for their own offline/repacked Windows games, to feel like a console.
  - DeckOS only swaps `steam_api(64).dll` and writes GoldBerg's settings. It strips no DRM (no Steamless), and it adds no DLC switches.
  - GoldBerg's builds are downloaded on request from their official sources (GitHub releases of Detanup01/gbe_fork; the original's last GitLab build, job 4247811310), never bundled.
- **Formats** (checked against the sources):
  - **gbe_fork:**
    - `steam_settings/configs.user.ini [user::saves] local_save_path` is relative to the DLL.
    - Unlocks go to `<saves>/<appid>/achievements.json` as `{ name: { earned, earned_time } }`.
    - The list is `steam_settings/achievements.json`, with icons in `steam_settings/achievement_images/`.
  - **The original:** `local_save.txt` sits beside the DLL and holds the save folder's name. Its 0.2.5 DLL doesn't hold "Goldberg SteamEmu Saves" as one string, so DeckOS tells the builds apart by `GSE Saves` / `configs.user.ini` (fork) versus `steam_settings` + `local_save.txt` / `force_account_name` (original).
  - **RPCS3 / ARMSX3 TROPUSR.DAT:** big-endian. The record stride is 16 + `entries_size` (ARMSX3's TrophyRepository.kt notes the same trap), and times are CellRtcTicks.
  - **Vita3K TROPUSR.DAT:** its own little-endian layout (np/trophy/context.cpp); names come from `TROP_01.SFM` / `TROP.SFM`.
  - **shadPS4:** `home/<user>/trophy/<NPCOMMID>.xml`, with `unlockstate`/`timestamp` attributes (np_trophy.cpp).
- **Why the save folder moves into the game's folder (`steam_saves/`):** DeckOS can read it there, while the Wine prefix's AppData sits inside Winlator's private data.
  - A repack that already sets a relative `local_save_path` keeps its own.
  - Saves a game kept in AppData under another emulator don't carry over (stated on the page).
  - Remove restores every file DeckOS replaced or changed (listed in `deckos_goldberg.json` in the game's folder) and keeps `steam_saves/`.
- **Achievement lists:**
  - The game's own `steam_settings/achievements.json` (repacks usually ship one).
  - Else Steam's `ISteamUserStats/GetSchemaForGame` with the owner's Steam Web API key. It's stored like the scraper keys and never logged; its URL holds the key, so failures log only the HTTP status.
  - There is no keyless official source for API names.
- **7z:** gbe_fork publishes Windows builds as `.7z` only, so DeckOS vendors the LZMA SDK's C decoder (`thirdparty/lzma`, tag 26.06, public domain; listed in the licenses screen).
  - It is tested with Copy and PPMd archives made by Windows' `tar.exe`, which can't write LZMA.
  - **Windows Defender quarantines gbe_fork's archive** (a Steam emulator: "hack tool"). The PC build can't download it, and the PC test used stand-in DLLs. Android has no such scanner.
- **Unlock popups:** Qt's event loop sleeps while a game is in front (`android.app.background_running=false`).
  - So `AchievementPopup.java` (session service side) polls the running game's unlock files every 2 s, only on change. It shows a card in an overlay window (or the accessibility service's), else a heads-up notification, plus a synthesized chime (`deckos_achievement.wav`, made for DeckOS).
  - On PC, C++ polls and the theme shows a toast.
- **Emulator folders hidden in Android/data:** PServer/root runs `find … -name trophy | tar` into a file DeckOS created. The privileged shell may only write into DeckOS's own files (Privileged.java). DeckOS unpacks the tar itself (`archive::untar`), at most once a minute per folder.
- **Custom systems** are kept in `rom_library.json` (`customSystems`, catalog format) and merged onto the built-in catalog.
  - `Catalog::instance()` now returns the newest merged generation; older ones stay alive so a scan thread's reference stays valid.
- **Windows renamed "Steam"** (owner calls it that; the id `windows` and its folder names stay).
- **PC test hook:** `DECKOS_OPEN_GAME=<title>[|achievements|goldberg]` opens a game page at start (PC only).
  - With the PC in use, the test window can't take keyboard focus, so `tools/drive-window.ps1` also got mouse-wheel steps.
- **Alternatives:**
  - Reading GoldBerg's default AppData saves inside Winlator with root: per-fork and per-container paths, fragile.
  - Bundling GoldBerg's DLLs in the APK: licensing obligations and staleness.
  - Generating lists through Steam's network login (gbe_fork's generate_emu_config): needs the owner's Steam account; not done.

## 2026-11-30 — Several folders per system, child systems, Delete / Hide (0.1.95)
- **Version:** the owner asked for this build to be **0.1.95**, with 0.2.0 next (themes and customization). `tools/ship.ps1` got `-Build N` to set the build number; it must be above the last one.
- **Folders:** a system's picked folder became a list (`links` in `rom_library.json`; the old `link` string is still read).
  - The first folder added keeps the folders found by name, as picked ones.
  - Removing the last folder leaves `"-"` ("no folder"), so the system doesn't fall back to finding folders by name. The scan skips it as a folder that doesn't exist.
- **Child systems:** a custom system with a `parent` field.
  - It starts with copies of the parent's file types and resolved emulators (so the user can pick among them), has no folder names of its own, and reads only its picked folders.
  - Its metadata file names the parent's collection (Pegasus merges collections that share a name). It writes no `shortname` or collection-wide `launch:`; every game gets its own `launch:` line, so the parent's command never applies to the child's games.
  - There are no grandchildren. Deleting a system deletes its children.
  - Alternative rejected: per-folder emulators on one system. That needs a new data model and a UI on every folder; a child reuses everything a system already has (emulator, file types, sub-folder depth, achievements).
- **Hidden games:** kept in `collections.json` (`hiddenGames`, by `GameOverrides::keyFor` with the title and collection for the list).
  - `UserCollections::apply` takes them out of the scanned games and every collection before the library reaches the theme, and deletes them (nothing else holds them yet). Collections left empty go too.
  - Hiding or showing a game again reloads the library from the cache.
- **Delete:**
  - An Android app gets `Intent.ACTION_DELETE` (Android's own confirm dialog; needs `REQUEST_DELETE_PACKAGES`), falling back to the app's settings page. The library reloads when DeckOS is back in front.
  - A ROM's files are deleted with `QFile::remove`. A game folder is deleted recursively, never when it is or holds a ROM folder or a system's folder, or is less than three levels deep. The game's system is then rescanned.
  - Delete needs a second press of A in the page.

## 2026-12-01 — Hidden collections hide their only games; background, accent, carousel (0.2.0)
- **A game leaves the library when every collection it is in is hidden** (`UserCollections::apply`, after the hidden collections are taken out). One visible collection keeps it. These games go to the UI thread, parented to the api object (like hidden collections), so they can be listed. `hiddenGames()` lists them with `byCollection`. Hiding or showing a collection now reloads the library, because games come and go. `showInCollection(key, name)` puts a hidden game into a visible collection by its key, since the game object is gone. Refusing a hidden target collection keeps it from vanishing again.
- **Background**: one layer in theme.qml under every page: Image, AnimatedImage for GIFs, Video for mp4/webm/mkv/mov (muted, looping, paused in the background), with a black dimming layer on top. With a custom background, the pages' opaque `#0F1318` fills turn transparent, and Home's per-game hero art is not drawn. The user's picture wins over the game art. The file is used where it is; it is not copied.
- **Accent**: `theme.accent` replaces the hard-coded Steam blue `#1a9fff`/`#1a9eff` across the theme. Auto mode uses `MediaLibrary::accentFrom`, which builds a 24-bucket hue histogram weighted by saturation²·value and then forces a minimum brightness and saturation. Videos use a grabToImage frame passed to `accentFromImage`. This is C++, because QML Canvas can't read video frames.
- **Carousel**: the same Home ListView with every tile wide (the steam/hero/poster art), 62 % height, header and footer spacers so the ends can reach the middle, and scrollTarget without clamping. This is not a second list, so focus, A and the title code stay shared.

## 2026-12-22 — Library filled on the UI thread, queued reloads, keyless GoldBerg lists, Delete with companions (0.2.1)
- **Library loading:**
  - `Backend` connected `ProviderManager::scanFinished` to a lambda with no context object. So `onScanFinished`, with `UserCollections::apply` and `ApiObject::setGameData`, ran on the QtConcurrent thread and reset QML-bound models from it.
  - With a cache load, that could happen before the queued `onScanStarted` had unloaded the theme. Lists then came up partly empty until a restart, and it could crash.
  - The connection now has `m_api_public` as its context (queued, UI thread). The worker moves the found games and collections to the UI thread before emitting, because `moveToThread` only works from the object's own thread.
- **Reloads:**
  - `ProviderManager::run` relied on a release-mode no-op `Q_ASSERT` against running twice, and cleared the result lists another run was filling.
  - `Backend` now has `m_scan_running`, true from `run` until the results are taken. A request in that window sets `m_pending_scan`, and requests merge into one run.
  - Each reload rebuilds the theme anyway (Pegasus unloads it while scanning).
  - Hidden collection objects are forgotten, not deleted, on a reload, as Pegasus does with its own objects.
- **GoldBerg lists without a key:**
  - gbe_fork refuses `SetAchievement` for names missing from `steam_settings/achievements.json` (`achievements_bypass` doesn't record anything), so without a Steam Web API key nothing ever unlocked.
  - `steamcommunity.com/stats/<appid>/achievements/?l=english` embeds the full list (`renderContext.queryData`: `api_name`, names, descriptions, hidden, icon file names on the community CDN). DeckOS reads it there first, and falls back to GetSchemaForGame when a key is set.
  - Verified 2026-12-22 with app 1145360: 49 entries, 97 icons.
  - Spacewar (480) has no public page; a key or another app id is needed.
  - Alternative rejected: Steam's network login (generate_emu_config), which needs the owner's account.
- **Test game:** `tools/goldberg-testgame/` builds a tiny console game (MinGW) that loads `steam_api64.dll`, starts the Steam API and sets one achievement. `--auto` exits 0 when it unlocked. The stand-in dll fails `SteamAPI_Init` like a missing Steam does.
- **Delete:**
  - `deckos::gamefiles` (unit-tested) collects a file's companions from cue/gdi/m3u sheets, and from ccd/mds by base name.
  - A game whose files are alone in their folder (OS clutter ignored) goes with the folder.
  - A Steam / Windows game goes with its GoldBerg-linked or name-matched folder.
  - Protected: ROM and system folders and their parents, GoldBerg's games folder, the config dir, home / phone storage and their standard folders, drive paths under 2 levels, others under 3.
  - After deleting, `ApiObject::removeGame` takes the game out of the models at once. The game index cache is cleared, because a deletion deep in a folder doesn't change its fingerprint, so a cached reload would bring the game back.
- **PC test hook:** `DECKOS_OPEN_GAME=@reload` asks for 8 reloads back to back (the log shows 7 queued, then one more reload). The hook now runs once per process (`testHookTake`), since every reload rebuilds the theme.

## 2026-12-22 — Delete doesn't trust the GoldBerg folder link (0.2.2)
- `Goldberg::autoLink` matched any folder name in the shortcut's `Exec` path, in directory order, so "Games" (every game) could be linked to one game. 0.2.1's Delete would have removed that folder whole. Its APK run was cancelled before a release existed; the tag stays.
- `autoLink` now tries names best first (title, then the path's folders from the deepest up) and skips generic ones.
- Delete also needs `gamefiles::is_titled_folder`: the folder's name equals the title, and no other game's folder is the same one or inside. Links saved by older builds or picked by hand can still be too wide, so the link alone is never enough. A folder that fails this is shown as staying.

## 2026-12-22 — Boot animation skip, shortcut service repairs, underclocking removed (0.2.3)
- **Boot animation:** `skip()` existed, but the theme takes the focus about a second in and buttons no longer reached it. `BootLayer` takes the focus back while the video plays. The video's `flushMode` is `LastFrame` (the default empties the picture at the end, leaving black to fade), and the fade starts 600 ms before the end.
- **Controller shortcut:** `Session.frontendInFront` started as true, so a process Android restarted only for the accessibility service ignored the combo. It starts as false now. The menu opens from a posted call, because `onKeyEvent` has a time limit. An enabled service that isn't running is taken off `enabled_accessibility_services` and put back through PServer / root; one the user turned off is left alone.
- **Underclocking:** removed whole (C++, Java, page, tests, boot receiver and permission) instead of hidden, since a new version should start from the updated ClusterTune. `Session.dropUnderclock` runs the saved stock script once if a profile was applied, then clears its settings. ClusterTune's license stays for the mode values and the PServer protocol.

## 2026-12-26 — ROM folders that aren't there, and the library cache
- **Decision:** a scan with a missing ROM folder keeps that folder's systems, marks the library incomplete, and never writes the cache. The last cache is shown meanwhile, even an outdated one. The folder is looked for every 3 s; then the library reloads.
- **Why:** the owner's collections vanished until a restart. Android mounts the SD card after DeckOS starts, so the scan saw an empty card.
- **Also:** the cache keeps a game's URI. Without it Android apps came back as files, with other keys for collections, hiding and play time.

## 2026-12-26 — PC keyboard over games: injected keys, uhid mouse
- **Decision:** a small helper process (`app_process`, root or PServer) injects key events and creates a mouse through `/dev/uhid`. The keyboard itself is an overlay window, touch only.
- **Why:** a virtual USB keyboard would change Android's configuration (keyboard attached) and restart emulators that don't handle it. A mouse needs a real device for the pointer to appear.
- **Right stick:** Android 14+: the accessibility service listens to the sticks while the keyboard is up; older: the helper reads `/dev/input`.

## 2026-12-26 — Immersive mode through the status bar's disable flags
- **Decision:** `cmd statusbar send-disable-flag recents notification-alerts statusbar-expansion` while DeckOS is in front, `none` when it isn't.
- **Why:** screen pinning also blocks Home, which the owner uses to leave. These flags leave Home alone and need no system app, only PServer or root.

## 2026-12-26 — Recomps in the Store: RecompLauncher's catalogue
- **Decision:** read `https://recomplauncher.com/pc-catalog.json` (public, robots.txt allows everything) at most once a day with its ETag, and keep only the Android entries. APKs come from each project's own GitHub release; the signing certificate must match the catalogue's `android_sig`.
- **Not used:** Quiver's API (its code and API package are "all rights reserved"); handheldports.com's downloads (robots.txt closes them to programs) — linked only.

## 2026-12-26 — Community tab from Steam's public hub, YouTube only with a key
- **Decision:** the tab reads the game's public Steam community hub, store, news and trailers without an account, matched by the game's name (exact, or the same name plus an edition). YouTube videos show inside the tab only with the owner's YouTube Data API key; otherwise the tab links to YouTube's search.
- **Why:** Steam's hub is open to everyone; YouTube's robots.txt closes its search page to programs.

## 2026-12-26 — One pace for held directions
- **Decision:** `KeyPacer` replaces Android's 50 ms key repeat for the D-pad: a pause, then an even, slightly faster repeat, and no new step before the last one was drawn.
- **Why:** on heavy pages the repeats piled up; the selection stuttered and ran on after the button was let go.

## 2026-12-26 — Unit tests run four at a time
- **Decision:** `tools/test.ps1` runs four suites side by side, each with its own process and result file. Same suites, same totals; about 2 s.

## 2026-12-26 — Background commands must let go of PServer's pipe
- **Decision:** `Privileged.runScript` starts scripts as `{ sh NAME </dev/null >/dev/null 2>&1 & }`, and commands asked for on Qt's thread run on the worker thread.
- **Why:** immersive mode froze DeckOS. `cd X && sh y >/dev/null 2>&1 &` leaves a subshell that still holds the pipe, and PServer answers only when every holder has ended. Immersive's watcher never ends. Qt's thread isn't Android's main thread, so the old "not on the main thread" check let it wait.
- **Checked:** on PC with a shell, the old form held the caller for the whole script (6.1 s of 6 s), the new one 0.05 s. The device itself is still to confirm.

## 2026-12-26 — Underclocking back, ported from ClusterTune 1.5.0
- **Decision:** the C++/Java port again, brought up to 1.5.0, rather than steering the ClusterTune app through its new external API.
- **Why:** it works without a second app, and Quick Access, the overlay and boot already use it. The likely reason the first port "didn't work well" is fixed upstream and here: the CPU minimums stayed writable, so the firmware raised them over the cap.
- **Alternatives:** the external API (`docs/clustertune-port.md`).

## 2026-12-26 — Apps join collections without a library reload
- **Decision:** Library › Other uses the app's library entry (`UserCollections::appGame`), also one that left the library because its collections are hidden; `add()` brings that one back in place (`ApiObject::addGame`). Only apps without an entry (hidden themselves, or just installed) need a reload, which comes back to the Other tab.

## 2026-12-26 — Opening a folder on Android
- **Decision:** `ACTION_VIEW` on the folder's `com.android.externalstorage.documents` address with the directory type. Android's Files app opens it; other file managers may offer themselves.
- **Limit:** a file can't be preselected, and a device without such an app gets a message with the path.

## 2026-12-26 — Settings pages load after a rest, in the background
- **Decision:** the section list moves at once. Its page is built 110 ms after the last step (at once for A, Right and a tap) by an asynchronous Loader, and slides in when ready. Keyboards and folder pickers are made on first use, a row makes only the control it has, and rows past the first 12 follow a few per frame. The log has each page's build time ("Settings page … in … ms").
- **Why:** every section passed was built with the interface standing still: 70–100 ms on the PC, 419 ms for Systems (seven full on-screen keyboards). Now 35–60 ms, spread over frames.
- **Alternatives:** keeping every visited page alive (hidden pages would go on rebuilding their rows, and their refresh on opening would be lost).

## 2026-12-26 — "Install GoldBerg in every game" skips games that have it
- **Decision:** a folder counts as having GoldBerg when a steam_api dll is a GoldBerg build, or there is a `steam_settings` folder or `ColdClientLoader.ini` DeckOS didn't put there (`goldberg::has_goldberg`). Nothing in it is touched. DeckOS's own installs are skipped too, unless a game update brought Steam's dll back.
- **Limit:** updating GoldBerg in games that have it is per game (Properties › GoldBerg). Another Steam emulator's dll still gets replaced, with a backup.

## 2026-12-26 — Game page: nothing slow on the interface's thread
- **Decision:** hero, logo and poster are `GameArt.qml` (an asynchronous `Image` through `theme.thumb`; `AnimatedImage` only for GIF / WebP with animated covers on). `theme.currentGame` drives the page itself; the tabs follow `settledGame`, set 260 ms after the page is shown. `Goldberg::loadAchievements`, `Goldberg::appIdOf` and `Trophies::loadForGame` read folders on a worker and answer by signal. Page 8 survives `dropCache()`. `Memory` keeps the "where was I" keys (`*ReturnContext`, `targetGameName`, `steamGridSource`, `returnToSettings`) without `dataChanged` and writes them with the next save, a theme change or when DeckOS leaves the front.
- **Why:** `AnimatedImage` ignores `asynchronous` for local files in Qt 5, so a 3840 px hero was decoded on the interface's thread. For a PC game the trailer lookup called `gameInfo()`, which walks the game's folder about four times and reads its Steam dlls. Each `api.memory.set()` re-ran every binding on `api.memory` (the artwork of every tile).
- **Alternatives:** a loading screen (hides it instead of fixing it); caching the app id only (the first opening would still wait).

## 2026-12-26 — Back in front seconds after a launch isn't a return yet
- **Decision:** when DeckOS resumes less than 20 s after a launch, `Session` holds back everything a return does (`returnPending`), and C++ calls `finishReturn()` after 0.9 s if DeckOS is still in front. Pausing again cancels it.
- **Why:** an emulator that finishes one activity before starting the next lets the activity below, DeckOS, resume for an instant. The cover was removed, the game page's rewind started and froze when Android stopped drawing, and the session ended. Found by reading the code after the owner's report; to be confirmed on the handheld.
- **Trade-off:** leaving a game within 20 s of starting it brings the page back 0.9 s later.

## 2026-12-26 — Quick Access inside DeckOS; Open Game Settings
- **Decision:** over DeckOS the panel is a `TYPE_APPLICATION` window of `MainActivity` (no permission, DeckOS isn't paused). `FrontendKeys` hears Select and the shortcut in the activity; the accessibility service's shortcut leads to the same place. Before the panel takes the focus, DeckOS gets a release for every button still held. Open Game Settings takes the package from the game's launch command and opens it with the home screen's intent (`AppLaunch`).
- **Why:** the translucent activity would pause DeckOS and run its "back in front" work on closing. Android has no common intent for an emulator's settings screen, so its main screen is the one that always works.

## 2026-12-26 — Settings › Storage off the interface's thread
- **Decision:** the `androidicons` provider hands over images instead of pixmaps; the page asks `deckos.storage` for sorted rows one at a time (`arrange()` / `row()`); reading the games is cut into 4 ms pieces; measuring starts 400 ms after the page opened and is skipped when the last one is under 2 minutes old and the library is the same.
- **Why:** Qt 5 loads pixmap providers on the interface's thread even with `asynchronous: true`, and this page starts with a screenful of app icons. It also searched each PC game's folder for an app id it didn't need, and copied and sorted the whole list in QML twice per visit.
