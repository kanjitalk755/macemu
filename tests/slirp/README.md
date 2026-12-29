# SheepShaver SLiRP experiments

Run `bash tests/slirp/test.sh` from the repository with a C99 compiler and C++17. The harness builds the bundled SLiRP sources in a temporary directory, extracts the production queue and worker helpers, and simulates Mach semaphore outcomes. It exercises frame boundaries, overflow recovery, read thresholds, timer wraparound, interrupt retries and concurrent PowerPC flag updates. It needs no guest image or network peer.

## macOS guest test

Use a private copy of a working guest disk and preferences with SLiRP enabled. Stop other instances before starting a guest. Set the paths below to the built executable and your preferences file.

```sh
SS_SLIRP_BATCH=1 SS_SLIRP_BIG=1 SS_SLIRP_RX=1 SS_SLIRP_HIGH=1 \
SS_SLIRP_DEEP=1 SS_SLIRP_WAKE=1 SS_SLIRP_TIMER=1 \
SS_SLIRP_EARLY=1 SS_SLIRP_250=1 SS_SLIRP_STATS=1 SS_SLIRP_PROFILE=1 \
"$exe" --config "$prefs"
```

These switches are enabled by presence. Unset them to disable them. The CPU flag fix is always active. The original network loop remains the default.

- BATCH combines host polling and guest input. BIG raises TCP buffers to 64 KiB. DEEP raises host-to-guest staging to 256 KiB. HIGH changes the socket read threshold from 50% to 87.5%.
- RX uses a ring of 256 frames with a 64-frame interrupt budget. WAKE adds a guarded 100 ms watchdog for SheepShaver on macOS. EARLY requests one additional CPU notification for an unclaimed interrupt when the first frame is at least 1,000 bytes. Remove SS_SLIRP_250 for 1 ms, or replace it with SS_SLIRP_500 for 500 µs.
- TIMER separates TCP slow ticks from the IP timer. STATS and PROFILE log interval counters and interrupt timing. Omit both for throughput tests without interval logging.
- SS_EXITTRACE=1 enables shutdown diagnostics. On macOS, also setting SS_EXITTRACE_SELFTEST=1 exercises stack capture and exits before guest startup. Treat the resulting addresses and paths as local diagnostics.

Record separate upload and reverse TCP runs. Compare matched durations and repeat with the same guest, host and server. Exclude startup and incomplete runs. Compare guest payload throughput separately from SLiRP byte counts. Check drops, watchdog expirations, retransmissions, CPU cost and unexpected exits.
