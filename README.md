# Ubuntrafine

LG UltraFine hardware brightness control for Ubuntu 24.04 and GNOME Shell 46.
A full-width native slider sits directly above output volume in Quick Settings.
The extension invokes an ordinary-user `ufctl` helper asynchronously, without a
separate brightness tray application or resident USB service.

GNOME 46 actor placement and cleanup passed isolated Shell tests. On 2026-11-25,
the installed extension was also verified on the user's Wayland desktop, above
volume, with real USB brightness write/readback/restoration (24% → 25% → 24%).
Unplug/replug, suspend/resume and all theme/keyboard combinations remain separate
validation tasks. See [validation evidence](docs/validation/ubuntu-24.04.md).

## 켜기·끄기와 로그인 시 자동 실행

**매번 부팅할 때 수동으로 켤 필요는 없습니다.** 설치 후 한 번 활성화하면
GNOME이 사용자 설정에 기억하고 다음 로그인에도 자동으로 불러옵니다.
로그인 전 부팅 화면에서 실행되는 서비스는 아닙니다. 별도 autostart 파일이나
systemd 사용자 서비스를 추가할 필요가 없습니다.

표시 위치는 **오른쪽 위 빠른 설정 메뉴 안, 출력 볼륨 슬라이더 바로 위**입니다.
별도 상단바 밝기 아이콘은 만들지 않습니다. USB 제어 장치가 인식되지 않으면
확장이 켜져 있어도 밝기 행은 숨겨집니다.

아래 명령은 설치 후 **현재 데스크톱에 로그인한 일반 사용자**의 터미널에서
실행합니다. `sudo`를 붙이지 않습니다.

### 켜기 / 자동 활성화 설정

```sh
/usr/bin/gnome-extensions enable ubuntrafine@hanvv3.github.com
/usr/bin/gnome-extensions info ubuntrafine@hanvv3.github.com
```

`Enabled: Yes`, `State: ACTIVE`인지 확인합니다. 명령을 다시 실행해도 중복
설치되지 않습니다. 정상 로딩된 확장을 켜는 데 재로그인은 필요 없습니다.
최초 설치 직후 확장을 찾지 못하거나 확장 소스를 업데이트한 경우에는
로그아웃 후 다시 로그인해 새 코드를 로드합니다. Wayland에서는 Alt+F2의 `r`로
Shell을 재시작할 수 없습니다.

### 끄기

```sh
/usr/bin/gnome-extensions disable ubuntrafine@hanvv3.github.com
```

빠른 설정의 밝기 행이 제거되고 비활성화 상태도 저장됩니다. 다음 로그인에도
꺼진 상태를 유지하므로, 다시 사용하려면 위 `enable` 명령을 실행합니다.
이 동작은 모니터 전원을 끄거나 현재 하드웨어 밝기를 초기화하지 않습니다.
확장을 켰을 때도 현재 모니터 밝기를 읽으며, 이전 세션의 밝기를 자동 복원하는
기능은 아닙니다.

### 껐다 켜기 / GUI에서 조작하기

```sh
/usr/bin/gnome-extensions disable ubuntrafine@hanvv3.github.com
/usr/bin/gnome-extensions enable ubuntrafine@hanvv3.github.com
```

이 명령은 현재 로드된 확장의 동작을 다시 시작합니다. **업데이트된 JavaScript를
새로 로드하는 방법은 로그아웃·로그인**입니다.

GNOME **확장(Extensions)** 앱이 설치돼 있다면 앱 목록에서 열고 `Ubuntrafine`
스위치로 켜거나 끌 수도 있습니다. 앱 상단의 전체 확장 스위치가 꺼져 있으면
개별 확장도 실행되지 않습니다.

### 재로그인 후 안 보일 때 확인 순서

1. 확장 상태와 GNOME 버전을 확인합니다. 이 버전은 GNOME Shell 46 대상입니다.

   ```sh
   /usr/bin/gnome-shell --version
   /usr/bin/gnome-extensions info ubuntrafine@hanvv3.github.com
   /usr/bin/gsettings get org.gnome.shell enabled-extensions
   /usr/bin/gsettings get org.gnome.shell disabled-extensions
   /usr/bin/gsettings get org.gnome.shell disable-user-extensions
   ```

   자동 활성화 조건은 `enabled-extensions`에 UUID가 있고,
   `disabled-extensions`에는 없으며, `disable-user-extensions`가 `false`인
   것입니다. 개별 확장이 꺼져 있으면 `gnome-extensions enable`을 실행합니다.
   `enabled-extensions` 배열 전체를 덮어쓰면 다른 확장 설정을 잃을 수 있으므로
   목록을 직접 교체하지 않습니다. 이 PC에서는 Conda의 `gsettings`가 PATH 앞에
   있어 잘못된 빈 목록을 보인 적이 있으므로 `/usr/bin/gsettings`를 사용합니다.

   전체 사용자 확장이 꺼져 있고 다시 사용하려는 경우에만 다음을 실행합니다.
   이 설정은 Ubuntrafine뿐 아니라 다른 활성 사용자 확장에도 적용됩니다.

   ```sh
   /usr/bin/gsettings set org.gnome.shell disable-user-extensions false
   /usr/bin/gnome-extensions enable ubuntrafine@hanvv3.github.com
   ```

2. 확장이 `ACTIVE`인데 행이 없으면 USB 제어 경로를 확인합니다.

   ```sh
   lsusb -d 043e:
   "$HOME/.local/bin/ufctl" get --raw
   ```

   5K 영상이 출력돼도 KVM/독을 통한 USB 밝기 제어 경로가 없을 수 있습니다.
   지원하는 제어 장치 ID는 `043e:9a40`, `043e:9a63`, `043e:9a70`입니다.
   `get --raw`가 종료 코드 3이면 장치 미인식, 4이면 접근 권한 문제입니다.
   권한 문제는 아래 장치별 udev 설치 절차를 확인합니다. USB 연결 복구 후
   빠른 설정 메뉴를 닫았다 다시 열어 갱신합니다. 이전 연결 토큰이 만료된
   경우 한 번 더 열어야 재탐색될 수 있습니다. 메뉴를 열어 둔 동안 상시 USB
   연결을 감시하지는 않습니다.

3. `ERROR` / `OUT OF DATE`이거나 다시 꺼지면 상태와 로그를 확인합니다.

   ```sh
   journalctl --user -b --no-pager -o cat | rg -i 'ubuntrafine|ufctl'
   ```

   `rg`가 없다면 `grep -Ei`로 대체합니다. 버전 불일치나 로딩 오류는 원인을
   해결해야 하며, 부팅마다 강제로 켜는 스크립트로 우회하지 않습니다.
   2026-11-29에는 활성화 목록 저장과 `ACTIVE` 상태를 확인했으며, 검증을 위해
   사용 중인 PC를 재부팅하지는 않았습니다.

[GNOME 공식 확장 개발 안내](https://gjs.guide/extensions/development/creating.html)는
활성화 명령과 새 코드 로딩 시 Shell 세션 갱신 방법을 설명합니다.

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
brightness and readback. ACL access and real get/set passed on the tested setup; matching on other
models, driver reattachment, reconnect and suspend recovery still require
hardware validation. Do not run Shell or ufctl as root.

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
