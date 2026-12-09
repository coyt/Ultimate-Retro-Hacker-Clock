# Six-panel control protocol

Each control message is a UTF-8 JSON datagram from and to UDP port **45260**. The master contacts the five IPv4 addresses on its settings page. Each slave accepts its configured master IP and port. Positions 1–6 run from left to right, with the master in position 1. A unit's permanent device ID is its station MAC. The wire fields `client` and `master` identify temporary sessions.

| Message | Direction | Purpose |
|---|---|---|
| `hello` | Slave to master | Sends the client session and a fresh challenge every 1.5 seconds. V2.4 advertises `sections`, `show23` and `show24` as true. |
| `welcome` | Master to slave | Echoes the challenge and selects the mutually supported settings format. V2.3 and newer include `masterMs`, the master uptime when replying. |
| `configPart` | Master to slave | Sends one section of a settings snapshot with both sessions, revision and slot. |
| `config` | Master to slave | Supplies the V2.0-compatible assignment in one datagram when communicating with a V2.0 peer. |
| `ack` | Slave to master | Confirms that the slave has validated and saved the complete assignment for this revision. |
| `state` | Master to slave | Names the active scene, its age, seed and revision. Includes master UTC when valid. |

### Settings propagation

A master edit increments the revision and immediately starts distributing seven JSON sections to each online V2.4 slave. Each `configPart` contains the same `master`, `client`, `revision` and `slot`, plus a `section` name and a `data` value.

| Section | Contents of `data` |
|---|---|
| `base` | All scalar show settings and the six display masks |
| `timings1` | First four objects of the `demos` array |
| `timings2` | Demo schedules five through eight |
| `tickers` | Ten market and ten crypto symbol/enable rows |
| `names` | Separate arrays of ten optional market and ten optional crypto display names, in matching order |
| `dharma` | Ninth demo schedule, shared by participating positions |
| `woprCommand` | Tenth demo schedule, shared by participating positions |

Each section fits in a single UDP datagram on a 1500-byte IPv4 LAN. The master spaces sections by at least 12 ms and retries an unacknowledged revision after 850 ms. Slaves accept reordered sections, ignore duplicates and discard superseded partial revisions. They validate the reconstructed show and commit the whole assignment before acknowledging it. A storage failure leaves the prior settings active and the master retries. Peer status then shows **Applied** once the acknowledgment arrives.

The reassembled show matches the `show` object in the master's **GET /api/config** response. The six masks use bits 0–10 for the visible scene codes below. `forceFrame` is -1 for normal scheduling, or one frame code. The master schedules ordinary scenes independently by position. Each DHARMA or WOPR Command event shares timing and a seed across the checked positions. Each position receives state immediately when its scene changes. All artwork and external feed rendering happens on the individual panels. Wi-Fi and OTA passwords stay on each unit.

### Scene state

The following datagram starts Gallery playback on digit 5.

```json
{"v":2,"op":"state","master":101,"client":408,"revision":12,"slot":5,"seq":1421,"kind":5,"ageMs":1200,"start":55000,"seed":184321,"utcMs":1795651201200}
```

Codes are 0 clock, 1 Matrix, 2 WarGames, 3 market, 4 Life, 5 gallery, 6 crypto, 7 weather, 8 news, 9 DHARMA, 10 WOPR Command and 11 blank. `ageMs` measures elapsed scene time. `start` identifies the transition in the master's uptime domain. Each slave calculates its own local monotonic start. `utcMs` is Unix time in milliseconds. A slave using its own NTP still follows the master's scene selection.

The master refreshes state approximately every 500 ms. After about 5.5 seconds without fresh state a slave uses its last persisted program and keeps trying to rejoin. Session, revision and sequence checks reject stale traffic after restarts.

### DHARMA and WOPR Command timing

Each checked position receives the same master `start`, `seed` and `durationMs`. Its 1-based `slot` selects its DHARMA tile or its individual WOPR Command sequence. WOPR Command reconstructs each panel’s scenarios from the seed, position and elapsed time. A reconnecting panel can resume mid-scenario without exchanging map images. `start` is the time the master issued the cue. The visible sequence begins 250 ms later, giving the panels time to receive it before the first frame. During that lead the master repeats the cue at roughly 60 ms intervals. Afterward the usual 500 ms heartbeat carries the complete event.

Slaves estimate the difference between their own monotonic clock and the master's using the midpoint of a hello/welcome exchange. They retain a low-latency sample and refresh it periodically. This also works when the unit has no valid wall-clock time. Wi-Fi loss and asymmetric latency can affect visible onset. A scheduled panel stops at the common cue plus 250 ms plus `durationMs`, including when it misses the exit packet. A manual preview has zero duration and runs until released or superseded. A slave in holdover waits for the master to cue another group event.

### Rolling firmware updates

The wire version stays at `v:2`. Peers select their newest shared format during hello/welcome. The master removes unsupported mask bits and clears holds on unavailable scenes. During an unsupported cue the panel shows its clock if enabled, otherwise it blanks. Both ends translate the blank code for the negotiated format.

| Firmware | Assignment | Latest available group scene | Wire code for blank |
|---|---|---|---|
| V2.0 | One `config` packet | — | 6 |
| V2.1–2.2 | Four sections through `tickers` | — | 9 |
| V2.3 | Six sections through `dharma` | DHARMA | 10 |
| V2.4 | Seven sections through `woprCommand` | WOPR Command | 11 |
