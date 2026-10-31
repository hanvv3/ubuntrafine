# Ubuntu 24.04 validation — 2026-10-31

## Machine and baseline

Checked on the user's host (Asia/Seoul), not inferred from the remote repository:

| Item | Observation |
|---|---|
| Local starting commit | `2470c5da9e1adfe44fcf4586cc02e5cc45e73109`, clean `main` |
| Plan's remote reference | `6853df88f5bb820b27ed8ab9b1469f2684ecbf1a`; different from local HEAD |
| OS | Ubuntu 24.04.5 LTS |
| GNOME Shell | 46.0 |
| Session / kernel | X11 / `6.8.0-147-generic` |
| Existing helper | `/usr/bin/ufctl` (`/bin/ufctl` same merged-usr path) |
| Existing helper SHA-256 | `616141877bcc5cc148a6595c72bbb5e9f54bf70da7efcc607ccf90bd90ef389a` |
| Existing extension | UUID `ubuntrafine@hanvv3.github.com`, version 1, metadata `42.9`; enabled but Shell reports `OUT OF DATE` |
| Existing key path | xkeysnail running with `~/.config/kinto/kinto.py`; `py-evdev-uinput` event23 present; no BrightnessKeyListener process observed |
| GNOME custom shortcuts | Empty list; existing Kinto files unchanged |
| Libraries | libusb 1.0.27, libudev 255, ncurses 6.4, libevdev 1.13.1 |
| Alternative backends | `/sys/class/backlight` empty; `ddcutil` not installed |
| Supported USB device | None: `lsusb -d 043e:` empty outside sandbox, no matching sysfs VID; full `lsusb` also has no 043e |

The sandbox's libusb initialization returns -99; a separate host read-only check was used to distinguish sandbox restrictions from hardware presence. The host has an SSI TBT4 KVM HUB (`2eb9:0123`), but this alone does not explain the missing display USB controller or authorize changing Thunderbolt/display configuration. No display resolution, layout, Thunderbolt authorization, GPU driver, kernel, or Kinto settings were changed.

The original C++ helper and optional listener both compiled before changes. There were no baseline tests. `/home/seanhan/.local/bin/cmake` and `ctest` fail due to a missing Python `cmake` package; verification uses `/usr/bin/cmake` and `/usr/bin/ctest` and does not alter PATH or that installation.

## Implementation and automated verification

Implementation commit: `78f35a2` on `codex/ubuntu24-quick-settings` (followed by this installation-evidence update).

A standalone noninteractive helper replaces the unsafe curses TUI. No-argument invocation displays help. USB-backed commands preserve the specified canonical commands and aliases. Historical `ufctl/ListenKeys.cpp` and tray template are not built or installed.

The extension uses GNOME 46 native Quick Settings widgets, an asynchronous helper client, a serialized request controller, and a guarded connection token. Constants 75 ms / 1000 ms / 3000 ms / 1500 ms are initial choices, not measured hardware performance guarantees.

The optional listener preserves the current virtual keyboard name as its default and accepts an explicit exact name; an absolute helper path is required. It does not install autostart, take exclusive input grabs, or modify permissions/mappings.

Final integrated run passed:

| Check | Result |
|---|---|
| Debug backend configure/build + CTest | 3/3 (`cli_help`, `cli`, `usb`) |
| Optional key listener build + CTest | 3/3; includes actual child argv/status, timeout and cancellation |
| Installer temporary-home/system-root roundtrip suite | 9/9; backups/restoration/idempotence, changed-file refusal, missing bundle and invalid metadata preflight |
| GJS real subprocess/controller suite | 17/17; serialized latest-value writes, stale-read/drag protection, connection fencing, timeout/stop/re-enable cleanup |
| Idle controller | Earlier 60-second observation: zero additional helper launches |
| Backend Release | 3/3 |
| Backend ASan/UBSan | 3/3 with `ASAN_OPTIONS=detect_leaks=0`; LeakSanitizer itself is unavailable under sandbox ptrace restrictions |
| Helper host smoke, normal user, no TERM/TTY | Help 0; get/probe 3 with empty stdout; invalid set/get arguments 2 with empty stdout |
| Optional listener idle / termination | 0 CPU ticks over a 1.2-second observation; SIGTERM exit 0 |
| Whitespace check | `git diff --check` clean |

The backend suites contain multiple contract and USB fault scenarios per CTest entry. These are fake USB tests, not hardware success measurements. Failed-then-passing regressions covered TTY help, one-byte USB reads, stale read/dedup, drag-start races, stalled listener termination, and incomplete extension installation.

### Isolated GNOME 46 actor verification

Started a separate `dbus-run-session` with temporary XDG config/data/cache/runtime directories and `gnome-shell --mode=user --headless --wayland --no-x11 --virtual-monitor=1280x720 --sm-disable`. The actual new extension was copied with a test wrapper and fake helper; no existing extension/session was replaced. The fake helper's 40% value appeared through the real actor callback.

Ten cycles verified: slider immediately precedes the native volume actor; layout column span is 2; exactly one added grid child and menu overlay exist while enabled; both return to baseline on disable; cleanup is awaited. The result was `ok: true`. The first harness attempt used an incorrect introspection method; using the installed layout manager's `get_child_meta` fixed the harness, without a production change.

This establishes native actor construction, order and cleanup in installed GNOME 46, not visual quality/accessibility on the user's 5K X11 session or physical USB behavior. The temporary headless Shell was terminated after testing. Background service warnings from the isolated desktop are not hardware-test results.

### Review and installation state

Independent review found and then verified fixes for indefinite listener child waits and false-success installation from an incomplete source bundle. No blocking implementation findings remain. Tracked `KeyListener/build` generated files were removed from Git's index; original local files are preserved, and new builds use `build/keylistener`.

Per-user installation was applied twice successfully after review and final tests. Eight installed files match the manifest at `~/.local/state/ubuntrafine/install-manifest.json`; the three preexisting extension files were backed up once and reinstall retained their backups. The installed helper is `~/.local/bin/ufctl`, and generated install.json points to that exact path. Installed help succeeds; uninstall dry-run lists the intended removals/restorations. Existing `/usr/bin/ufctl`, key mappings and the running desktop are unchanged; new extension modules need a fresh login.

The narrow udev rule passes `udevadm verify` (1/1). Its system installation/reload was rejected by automatic approval review because persistent privileged USB permission changes lacked explicit user approval. The user subsequently explicitly approved those three IDs and uaccess scope. A retry passed approval but sudo required a password, so no rule was installed by sudo. GNOME polkit authentication then succeeded: the scoped rule was installed at `/etc/udev/rules.d/70-ubuntrafine.rules` with manifest `/var/lib/ubuntrafine/udev-manifest.json`, and `udevadm control --reload-rules` exited 0. The installed rule matches the reviewed source byte-for-byte and passes `udevadm verify` (1/1). No broad device trigger, reauthorization or device reset was performed. Device ACL/readback still requires the USB controller to enumerate. The user confirmed the display is connected through a Thunderbolt KVM/dock. To continue the hardware checks, that path must expose the monitor's supported USB controller to this PC (or a separately verified alternate backend is needed). No firmware, Thunderbolt authorization, driver or display-layout changes were attempted.

## Hardware and live desktop validation still required

The user confirmed the monitor is already connected. Host read-only checks confirm an LG UltraFine EDID on the two DisplayPort tiles, with the same serial, and the current 5120×2880 desktop. The USB controller is still absent from lsusb/sysfs. `boltctl list` shows a stored LG UltraFine 5K record as disconnected (last connection in 2024). This distinguishes working video from an unavailable brightness-control path; it does not establish that a particular cable or KVM is faulty. No reauthorization or port reset was performed. I2C nodes exist but are root-only; ddcutil is not installed, so DDC/CI remains unverified.

No supported UltraFine USB controller was available during implementation. The following are **not verified** by fake tests:

- Normal-user probe/get/set; ACL granted by the device-specific udev rule.
- Read → 25/50/75 → readback → restoration of original brightness; safe 0/100 boundaries and quantization.
- USB report assumptions (scale 54000, interface 1, report ID 0), descriptor behavior, kernel driver release/rebind and other monitor USB features.
- Rapid reconnect, replaced physical monitor, suspend/resume, interrupted real helper.
- Visual placement in the user session, native focus/accessibility, light/dark themes, 5K scaling, and interaction with native volume. Actor order and ten lifecycle cycles passed only in the isolated Shell described above.
- Real keyboard press/repeat, unplug/replug and SYN_DROPPED recovery.
- Actual USB get/set p50/p95 and separate open/claim/transfer/cleanup timings. No speedup claims are made.
- Wayland behavior. Only the existing X11 session was inspected.

After staged installation, start a fresh Shell session (log out/in) to load the new extension modules. A toggle is not evidence that new module code loaded. Do not restart the current desktop automatically. Record the initial brightness before any writes and restore it afterward; stop on errors rather than forcing an assumed fallback value.

## Sources checked

- [GNOME Quick Settings guide](https://gjs.guide/extensions/topics/quick-settings.html)
- [libusb synchronous I/O return and timeout contract](https://libusb.sourceforge.io/api-1.0/group__libusb__syncio.html)
- Installed GNOME 46 resources are the authority for the private volume anchor and actor cleanup details.

A silent unplug/replug between refreshes can first invalidate the cached token (status 8); reopening the menu then probes the new connection. Pending writes are discarded, never restored automatically. This is a safe recovery behavior, with a possible extra menu opening.
