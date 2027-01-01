# ADR-0018: Publish through the Prusa Camera Service

- Status: accepted · 2027-01-01

## Context
PrusaConnect marks `PUT /c/info` and `PUT /c/snapshot` on `connect.prusa3d.com` as deprecated in
favour of the Prusa Camera Service (`camera-service.prusa3d.com/docs`). The old paths still work and
no end date is announced. The new API differs in ways that matter here:

- `PUT /v1/camera-info` replaces the whole `config`, unknown keys are rejected (422), and an omitted
  `trigger_scheme` defaults to `THIRTY_SEC`. The old API let us leave it out and kept the user's choice.
- Hardware and firmware data move to a `device` object with length limits.
- `User-Agent` is mandatory, snapshots are capped at 1 MB and at 6 uploads per minute (429).

## Decision
Use only the new API: `GET` then `PUT /v1/camera-info`, and `PUT /v1/snapshot`.

- The name, `trigger_scheme` and `rotation` read by the `GET` are echoed in the `PUT`. Without a
  successful `GET` there is no `PUT`.
- `rotation` can be ours instead, if the user switches on *Report rotation* (off by default). The
  docs only say it is stored as sent; the photo already carries an EXIF orientation, so a viewer
  applying both would rotate it twice. Switching it off omits the field once, which removes it.
- Token and fingerprint are unchanged, including `legacy_fingerprint()`.
- 429 is classified with the 5xx errors: back off, never touch WiFi (ADR-0004).
- The server is stored under a new NVS key (`svc_host`). The old `host` key stays as it was, so a
  rollback (ADR-0010) to 1.1.0 or earlier still finds the server that speaks its protocol.

Rejected: falling back to the old API when the new one fails (two protocols to maintain, and it would
hide problems); moving the old `host` value over (a custom server speaks the old protocol).

## Consequences
+ Off a deprecated API, and a 422 names the offending field in the log.
+ A camera renamed in PrusaConnect keeps its name.
− One extra request per hourly sync, over the same TLS session.
− A choice made in PrusaConnect between the `GET` and the `PUT` (well under a second) is lost.
+ A camera registered through the old API keeps working with the same token and fingerprint
  (confirmed on hardware, 2027-01-01).
