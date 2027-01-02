# Changelog

Format based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow
[SemVer](https://semver.org/). References like B1, S4 or F2 point to the findings about v1.1.2
(audit not yet published in the repo).

## [Unreleased]

### Pending
- 48 h soak against PrusaConnect on hardware.
- Hardware validation of SD timelapse, MQTT, GPIO12 factory reset, QXGA and
  OV2640 framing.

## [1.2.1] - 2027-01-01

### Added
- LED protection: the white LED stays on 5 seconds at most, for the light and for the flash, and
  then rests twice as long as it was lit (up to 10 s). The web UI says so, and when it is still
  resting. An LED melted on a board after long use.

### Fixed
- The camera could reset while flash was being written, most often around an update: during it, or
  a minute later, which rolled it back to the previous version (3 of 7 on a test board). The camera
  driver's interrupt printed a warning stored in flash while flash was busy; the third reset was
  recorded over serial, the first two fit. The version that receives an update still matters:
  1.2.0 and older can reset while receiving this one. The camera then comes back on its previous
  version, so just try again.

### Changed
- A crash while flash is being written can now leave a crash dump, and the log shows the raw reset
  codes of both cores.

## [1.2.0] - 2027-01-01

### Added
- *PrusaConnect → Report rotation to PrusaConnect* (off by default): sends the rotation chosen in
  *Camera* with the camera info. Switching it off removes the value.
- *System → Date and time*: NTP server (default `pool.ntp.org`), time zone (default GMT-3, fixed
  offset without daylight saving), current camera time and last synchronization.
- Every log line carries the local date and time with milliseconds, in the web UI and on the SD
  card. Lines from before the first synchronization after a power cut show the uptime in
  milliseconds instead.
- *Storage*: a "Last modified" column.
- The log says when PrusaConnect accepted the camera info, and names the rejected field and the
  request id when it did not.
- `tools/ota.py`: installs a firmware image from the command line and waits until it is confirmed.

### Changed
- Newest first: the log in *System*, and the SD card folders in *Storage* (sorted by the camera, so
  it also holds across pages). `sd/list` pages with a cursor (`after`, `next`) instead of `offset`.
- *Network* shows five scanned networks, strongest first, and the rest by scrolling.
- SD card logs, timelapse and crash dump names and the photos' EXIF date use the configured time
  zone instead of UTC: a new log file starts at local midnight.
- Snapshots and camera info go through the Prusa Camera Service
  (`camera-service.prusa3d.com/v1`), which replaces the deprecated `connect.prusa3d.com/c/*` API
  (ADR-0018). Token and fingerprint stay the same. A custom *Server* set in 1.1.0 or earlier is
  not carried over.
- The camera name set in PrusaConnect is kept instead of being overwritten with the network name.
- The log says when PrusaConnect uploads start working, not only when they fail.
- HTTP 429 (too many uploads per minute) is reported as a server error to wait out, not as a
  rejected request.

### Fixed
- One open browser could use up every network connection: the printer became "unreachable" and
  MQTT could not connect. Seen on hardware.
- The camera and the uploads stop while an update is written. An update on hardware ended in an
  interrupt watchdog reset; the cause is not proven, this removes the likeliest one.
- PrusaConnect gets a new resolution or network address at once instead of within the hour, and
  the sensor actually fitted instead of always OV2640.
- Repeated *Take and send snapshot* no longer exceeds the service's 6 uploads per minute.
- Failed camera info updates are retried with growing waits instead of every minute.
- A PrusaLink warning about "qop" no longer fills the log every 10 seconds.
- PrusaLink never authenticated: HTTP Digest support was not compiled in. Seen on hardware.
- A rejected PrusaLink login was reported as "printer unreachable"; it now says the user or
  password is wrong.

## [1.1.0] - 2026-11-11

### Added
- Status LED: the red LED on the back blinks once a minute (half a second) when all is well,
  blinks slowly without WiFi and double-blinks when PrusaConnect uploads fail. Can be switched
  off in *System*.
- Sharpness and noise reduction (OV3660/OV5640) and a fixed white balance preset (all sensors)
  in *Camera*.
- The last 6 KB of log survive crashes, watchdogs and software reboots (RTC memory, not power
  loss): *System → Before the last reboot* shows them with the reset reason (ADR-0017).
- Read-only API token (*System*): snapshot, live stream and status for integrations without
  logging in, via `Authorization: Bearer` or `?token=`; it cannot change anything (ADR-0016).

### Fixed
- Opening a big SD folder (e.g. a timelapse folder left by v1.1.2) exhausted internal RAM: WiFi
  could not allocate buffers and the page failed with "Failed to fetch". Listings are now
  streamed straight from FATFS in pages of 100 (◀ ▶ pager), with constant memory. Seen on
  hardware.
- Downloads from the SD card and the crash dump announced no size (they were sent "chunked"),
  so browsers could not show the total or progress: they now carry `Content-Length`.

## [1.0.0] - 2026-11-10

### Added
- Light intensity slider (1–100 %, *Camera → Light and flash*) for the Light button and the flash
  on capture, applied at once; the LED PWM went from 8 to 10 bits for fine low-end steps.
- *System* shows total internal RAM and PSRAM with the free percentage.
- Framing: digital zoom (up to the sensor's limit, e.g. 2.56× at 800×600 with the OV3660) and
  pan, done by the sensor's windowing so zoomed frames keep real detail and cost nothing extra.
  Adjusted live from *Camera → Framing* while watching the live view (ADR-0015).
- Separate JPEG quality for the live view (default 30, snapshots keep theirs): the sensor
  encodes in hardware, so lighter live frames cost nothing and leave WiFi room for the rest.
- Configurable WiFi transmit power (*Network*), applied at once. Lower peaks help marginal
  5 V supplies, where heavy traffic made the router drop the camera (reason 34, missing ACKs).

### Fixed
- An upload on a keep-alive connection the server had already closed counted as a failure and
  waited 11–45 s; it is now retried at once on a fresh connection. Seen on hardware.
- The live view saturated the camera's WiFi (frames sent back to back), stalling Refresh, Light
  and page loads: it now paces itself to at most half the link and 4 fps, captures frames on
  demand, and TCP buffers doubled. Seen on hardware.

## [0.2.0] - 2026-11-10

First tagged release. Runs on an AI Thinker board with OV3660 (web UI, login, WiFi, fallback AP,
PrusaConnect uploads, SD mount verified on hardware).

### Added
- On-device web server with the embedded UI (gzip, ~22 KB, served with an ETag).
- Login without a factory password: the first user is created from the web UI during the first
  15 minutes after power-on. PBKDF2-SHA256, `HttpOnly; SameSite=Strict` cookie, 30 s lockout
  after 5 failed attempts (S1, S2, S5).
- REST API `/api/v1`: status, snapshot, light, reboot, logs, camera, PrusaConnect and network
  settings, WiFi scan. It never returns the token or passwords (S6).
- Diagnostics without a serial cable: live log in the web UI and history of the last 8 reboots
  with how long the camera had been running.
- Configurable gain ceiling, night exposure (AEC2) and flash intensity/lead time (F2: dark image).
- The snapshot interval is taken from the one chosen in the PrusaConnect web UI (`trigger_scheme`).
- Setup AP `PrusaCam-XXXX` at 192.168.4.1 with a per-device password (B12, S2).
- Fallback setup AP: if the configured WiFi cannot be reached for 3 minutes, the setup AP comes
  up alongside the station so the camera can be fixed without a serial cable. The station keeps
  retrying every 30 s and the AP closes once WiFi is back and nobody is using it. The
  connectivity-lost reboot is postponed while someone is connected to the AP (ADR-0009).
- WiFi diagnostics in the log: RSSI on every connection (warning below −75 dBm) and the
  disconnect reason by name on the first failure and every 10th.
- Creating the user asks to repeat the password. The login password fields have an eye button
  to show or hide what was typed.
- OV3660/OV5640 support: the sensor is detected at boot, reported in the Camera tab and written
  to the EXIF model (it was hard-coded "OV2640"). OV3660 adds 2048×1536 (QXGA); the UI only
  offers resolutions the sensor can deliver and the API rejects the rest.
- Factory reset: hold GPIO12 to GND for 10 s at power-on (same gesture as v1.1.2; the red LED
  blinks, then stays on until the jumper is removed), or *System → Factory reset* in the web UI.
  It forgets the web user, WiFi, token and camera settings; the setup AP password stays.
- Saving the WiFi settings while the camera has no working station (setup or fallback AP)
  reboots it straight away to join the new network.
- Support for BOYA flash chips found on some AI Thinker clones.
- Firmware update from the web UI (*System → Firmware*), with upload progress. The image is
  checked (same project, SHA-256) and installed in the other slot; it must run 60 s with the
  network up or the previous version comes back on the next reset. A rollback is reported in
  the UI (ADR-0010).
- Crash dumps: after a panic the *System* tab shows the task, PC and reason, and the ELF can be
  downloaded for `idf.py coredump-info` or erased.
  With an SD card the dump is moved to `/coredumps/` at boot, keeping a history.
- SD card support (1-bit mode, FAT32): the log is kept in one file per day with 14-day rotation
  (F6), and a timelapse can record always or only while printing (one folder per print). New
  *Storage* tab with the settings and a file browser to open, download and delete files
  (ADR-0011).
- PrusaLink: with the printer address and its PrusaLink password (*Printer* tab), the camera
  shows the printer state, progress and file, records the timelapse per print and can upload to
  PrusaConnect only while printing (and 5 min after). An unreachable printer never stops the
  uploads (ADR-0012).
- MQTT / Home Assistant (*MQTT* tab): the camera shows up through MQTT discovery with a camera
  entity fed by every snapshot, a light switch, a snapshot button and sensors for PrusaConnect,
  the printer, WiFi signal and uploads (ADR-0013).
- Live view: an MJPEG stream (up to 5 fps, one viewer) from the *Live view* button, served
  without blocking the rest of the web UI. Live frames never fire the flash or get uploaded
  (ADR-0014).
- `tools/soak.py`: long-running reliability check against a real camera (upload success
  rate, reboots, RSSI, minimum heap) with a PASS/FAIL verdict.
- Portable core with 64 tests on the Mac (GoogleTest + AddressSanitizer/UBSan).
- `AGENTS.md` (and `CLAUDE.md`, which imports it) with architecture invariants, commands and
  conventions for AI agents and contributors; ADR index and template.

### Changed
- Complete rewrite on ESP-IDF 5.5.5 and C++23, without Arduino (ADR-0001).
- One owner per resource and reference-counted frames: the races between the web server, the
  stream and the uploads are gone (B4, B7–B10).
- TLS with the ESP-IDF CA bundle and buffers in PSRAM, over a persistent connection (S7, B6).
- A PrusaConnect error no longer drops WiFi: retries with backoff and staged recovery only when
  the network is really failing (B1, B2).
- The brownout detector stays enabled and low-voltage reboots are recorded.
- Code, docs, ADRs, web UI and changelog are now in English.

### Fixed
- *Refresh* now takes a fresh local frame (not uploaded) and shows it within a second; before
  it only re-read the last scheduled capture, up to one interval old.
- OV3660 frames overflowed the camera driver's default JPEG buffer (`FB-OVF`, frames dropped):
  the buffer is now sized explicitly per resolution. Seen on hardware.
- The web UI was shown as raw HTML: the `Content-Type` of the UI files pointed to memory that
  had already been freed. Tested on hardware (board with OV3660).
- The UI ETag now includes the firmware hash, so an update that changes headers is not hidden
  behind a stale response in the browser cache.

### Compatibility
- The v1.1.2 *fingerprint* is reproduced: with the same token, PrusaConnect keeps recognising the
  migrated camera.

[Unreleased]: https://github.com/inieto/prusa-mini-esp32cam/compare/v1.2.1...HEAD
[1.2.1]: https://github.com/inieto/prusa-mini-esp32cam/compare/v1.2.0...v1.2.1
[1.2.0]: https://github.com/inieto/prusa-mini-esp32cam/compare/v1.1.0...v1.2.0
[1.1.0]: https://github.com/inieto/prusa-mini-esp32cam/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/inieto/prusa-mini-esp32cam/compare/v0.2.0...v1.0.0
[0.2.0]: https://github.com/inieto/prusa-mini-esp32cam/releases/tag/v0.2.0
