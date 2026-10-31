# Ubuntrafine

LG UltraFine hardware brightness control for Ubuntu 24.04 and GNOME Shell 46.
A full-width native slider sits directly above output volume in Quick Settings.
The extension invokes an ordinary-user `ufctl` helper asynchronously, without a
separate brightness tray application or resident USB service.

GNOME 46 actor placement, two-column width, and cleanup over ten enable/disable
cycles passed in an isolated headless Shell with a fake helper. The connected LG
UltraFine's 5K video/EDID is present through a Thunderbolt KVM/dock, but its USB
brightness controller is not enumerated on this PC. Physical brightness,
USB report behavior, reconnect/sleep recovery, device ACLs, and visual checks on
the user's desktop remain unverified. See [validation evidence](docs/validation/ubuntu-24.04.md).
The old GNOME 42.9 extension is not the new implementation.

## Build and test

```sh
sudo apt install build-essential cmake pkg-config libusb-1.0-0-dev libudev-dev python3 acl
/usr/bin/cmake -S ufctl -B build/ufctl -DCMAKE_BUILD_TYPE=Release
/usr/bin/cmake --build build/ufctl -j
/usr/bin/ctest --test-dir build/ufctl --output-on-failure
python3 scripts/test_install.py
gjs -m ubuntrafine@hanvv3.github.com/tests/test-controller.js
build/ufctl/ufctl --help
```

C++17, libusb and libudev are required. The explicit `/usr/bin/cmake` and
`/usr/bin/ctest` paths avoid broken Python wrappers earlier in this development
host's `PATH`. The old interactive ncurses TUI is unsupported; invocation without
arguments prints usage instead of opening a TUI or waiting for keyboard input.
Automated helper tests use test doubles and cannot establish hardware support.
The controller/client harness requires GJS (`sudo apt install gjs`).

## Per-user installation

Run as your normal login user. All four install/uninstall scripts default to a
dry-run; inspect the output before adding `--apply`:

```sh
scripts/install.sh
scripts/install.sh --apply
```

The helper source defaults to `build/ufctl/ufctl`. Select a different build with
`--helper /absolute/path/to/ufctl`. Installation does not execute the helper,
enable the extension, start a listener, or install udev rules.
The installer checks the complete production extension bundle and its GNOME 46
metadata before creating installation state or changing destination files.

| Item | Destination |
| --- | --- |
| Helper | `$HOME/.local/bin/ufctl` |
| Extension | `${XDG_DATA_HOME:-$HOME/.local/share}/gnome-shell/extensions/ubuntrafine@hanvv3.github.com/` |
| Manifest/backups | `${XDG_STATE_HOME:-$HOME/.local/state}/ubuntrafine/` |

The installed extension's generated `install.json` has `version: 1` and an
absolute `helperPath`. The extension executes that exact path independently of
`PATH`. An existing `/usr/bin/ufctl` remains untouched; check the new helper using
its full path:

```sh
"$HOME/.local/bin/ufctl" --help
gnome-extensions enable ubuntrafine@hanvv3.github.com
```

Log out and back in after replacing an extension already loaded by Shell.
On Wayland, Alt+F2 `r` cannot restart Shell.

`install-manifest.json` records individual managed files. Existing destination
files or symlinks are backed up once; reinstall preserves those originals and
does not duplicate extension copies or autostart entries. Unmanaged files in the
extension directory are preserved. Files managed by a previous release remain
recorded until uninstall, even when absent from the new source tree.

A changed managed file blocks reinstall/uninstall before destination changes.
Preserve your edit separately and restore the installed version before retrying.
Symlink parent directories are rejected. Keep the manifest/backups until removal;
deleting them loses restoration information. Ordinary operation errors roll back
affected destination files. Avoid interrupting installation or deleting its state.
The installer changes no GNOME distribution files, sudoers, resolution/layout,
Thunderbolt approval, GPU configuration, or existing keyboard/autostart setup.

## Device permission: separate privileged step

The proposed `packaging/70-ubuntrafine.rules` matches USB vendor `043e`, products
`9a40`, `9a63`, and `9a70` only. Mode `0600` plus `uaccess` grants the active local
session access to those USB devices. This allows USB device access, not solely
brightness commands. The `70-` ordering sets the tag before systemd's
`73-seat-late.rules`; keep that ordering. There is no global USB/input grant,
setuid helper, or passwordless sudo configuration.

```sh
scripts/install-udev.sh
sudo scripts/install-udev.sh --apply
sudo udevadm control --reload-rules
# Physically reconnect the monitor; continue as your normal login user:
lsusb -d 043e:
# Substitute the actual bus/device numbers printed by lsusb:
udevadm info --query=property --name=/dev/bus/usb/BBB/DDD
getfacl /dev/bus/usb/BBB/DDD
"$HOME/.local/bin/ufctl" get --raw
```

The scripts never invoke sudo, reload rules, or trigger devices themselves.
Check the actual node's VID/PID, `uaccess` tag and read/write ACL for your active
login user. Reconnection may change bus/device numbers. After inspecting the
node and a successful read, set a percentage you choose and confirm both physical
brightness and readback. Matching, ACL assignment, driver reattachment, and real
get/set remain hardware validation tasks. Do not run Shell or ufctl as root.

The udev manifest/backups are separate, under `/var/lib/ubuntrafine/`.
The udev scripts accept `--system-root /temporary/staging/root` to verify install,
repeat install and uninstall without modifying the real system.

## Helper contract

`PERCENT` is an integer 0–100; `INDEX` is a nonnegative device index. Errors leave
stdout empty and write an explanation to stderr. Raw outputs end in a newline.
Successful writes leave stdout empty. Commands need neither `TERM` nor a TTY.

| Command | Behavior |
| --- | --- |
| `ufctl --help` | Usage without USB initialization; exit 0 |
| `ufctl probe --raw` | Exactly one device: `PERCENT<TAB>CONNECTION_TOKEN` |
| `ufctl get --raw` | Exactly one device: integer percentage |
| `ufctl get --raw --connection TOKEN` | Read only the same verified connection |
| `ufctl set PERCENT` | Set the only supported device |
| `ufctl set PERCENT --connection TOKEN` | Set only the same verified connection; extension write path |
| `ufctl +` / `ufctl -` | Read and adjust by 5%, clamped to 0–100, under one lock |
| `ufctl get` / `ufctl get INDEX` | Human-readable supported-device list / selected device |
| `ufctl set INDEX PERCENT` | Explicit-index compatibility form |
| `ufctl --get-brightness [INDEX]` | Alias for human-readable get |
| `ufctl --set-brightness INDEX PERCENT` | Alias for indexed set |
| `ufctl --brighten` / `ufctl --dim` | Aliases for + / - |

Automatic selection fails for zero devices or multiple supported physical USB
devices. DisplayPort tiles do not count as separate USB monitors. Tokens identify
one connection generation and are opaque: do not invent or persist them. After
separation, token mismatch or transfer failure, the extension discards pending
writes; a new probe and fresh user input are required. Reconnection never replays
an old queued brightness.

| Exit | Meaning |
| --- | --- |
| 0 | Success |
| 2 | Invalid arguments |
| 3 | No device / disconnected |
| 4 | Permission denied |
| 5 | Busy / lock unavailable |
| 6 | Transfer, protocol or other I/O failure |
| 7 | Ambiguous multiple devices |
| 8 | Connection token mismatch |

UI and CLI share `$XDG_RUNTIME_DIR/ubuntrafine-usb.lock`; use a normal login session
with a valid runtime directory. The legacy scale 54000, interface 1, and report
ID 0 remain compatibility assumptions rather than specifications for all models.
Initial settings of 75ms UI coalescing, 1000ms USB timeout, 3000ms helper watchdog,
and 1500ms termination grace are starting points, not measured latency guarantees.

## Optional existing keyboard listener

The listener is separate and never installed or started automatically. Its
default exact device name preserves the existing `py-evdev-uinput` mapping.
Identify the intended input device and existing permissions before using it:

```sh
sudo apt install libevdev-dev
/usr/bin/cmake -S KeyListener -B build/keylistener
/usr/bin/cmake --build build/keylistener -j
/usr/bin/ctest --test-dir build/keylistener --output-on-failure
build/keylistener/BrightnessKeyListener --helper "$HOME/.local/bin/ufctl"
# Optional: --device-name 'exact existing input device name'
```

The brightness installation requires no broad input permission grant and adds no
keyboard autostart file. Generated `KeyListener/build` files have been removed
from version control while existing local copies are preserved; use
`build/keylistener` for new builds.

## Uninstall and restore

Disable the extension before removal. Uninstall removes only manifest-owned
files and restores backed-up originals. Unmanaged files remain. Only empty
directories originally created by the installer are removed; an installer lock
and small state directory may remain.

```sh
gnome-extensions disable ubuntrafine@hanvv3.github.com
scripts/uninstall.sh
scripts/uninstall.sh --apply
# Only if you installed the separate udev rule with these scripts:
scripts/uninstall-udev.sh
sudo scripts/uninstall-udev.sh --apply
sudo udevadm control --reload-rules
# Reconnect the monitor to apply the restored permission policy.
```

Without a manifest, uninstall does nothing. The legacy `/usr/bin/ufctl`, other
input rules, autostart files and sudoers entries are unmanaged. Assess those
independently before changing them.

Inspired by [LG-ultrafine-brightness](https://github.com/ycsos/LG-ultrafine-brightness).
