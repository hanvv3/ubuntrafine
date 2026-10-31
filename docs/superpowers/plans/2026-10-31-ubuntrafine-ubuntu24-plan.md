# Ubuntrafine Ubuntu 24.04 Quick Settings Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox syntax for tracking. 현재 문서는 제안 계획이며, 이번 분석에서 제품 코드·사용자 PC 설정은 변경하지 않았다.

**Goal:** Ubuntu 24.04의 기본 빠른 설정 메뉴에서 UltraFine의 실제 백라이트 밝기를 볼륨 출력 슬라이더 바로 위에서 안정적으로 조절한다.

**Architecture:** GNOME 46의 QuickSlider와 아이콘 없는 SystemIndicator를 사용한다. 먼저 기존 C++/libusb의 명령 실행·오류·자원 관리를 바로잡고, GJS에서 비동기 subprocess와 단일 요청 큐로 호출한다. 실제 PC에 이미 더 단순한 시스템 밝기 제어 경로가 있는지 먼저 확인하며, 상주 서비스·hidraw 전환은 측정 결과로 필요성을 판단한다.

**Tech Stack:** Ubuntu 24.04, 실제 설치된 GNOME Shell 46.x, GJS ES modules, Gio/GLib, C++17, libusb-1.0, libudev, CMake/CTest, udev/logind. ncurses는 기존 인터랙티브 모드에만 사용한다.

**Spec:** 이 파일의 `Design specification` 절. 실제 로컬 저장소와의 차이는 Task 0 결과로 반영한다.

**검토 기준:** GitHub `hanvv3/ubuntrafine`, `main`의 커밋 `6853df88f5bb820b27ed8ab9b1469f2684ecbf1a` (2024-05-09). 사용자가 지정한 `/home/seanhan/Git-Apps/ubuntrafine`는 이 분석 환경에서 접근할 수 없었다. 로컬의 미커밋 변경, 실제 설치된 ufctl 바이너리, 사용자 권한 및 장치 동작은 미확인이다.

**권장 저장 위치:** 로컬 검증 후 저장소의 `docs/superpowers/plans/2026-10-31-ubuntrafine-ubuntu24-plan.md`.

## Global Constraints

- 현재 단계는 분석과 계획이다. 이 문서는 구현 완료 또는 실기기 검증 결과가 아니다.
- 사용자 PC의 코드와 설정을 기준으로 작업한다. 원격 main으로 로컬 변경을 덮어쓰지 않는다.
- UI는 기본 빠른 설정 안의 볼륨 출력 슬라이더 바로 위, 가로 두 칸 전체 폭을 사용한다.
- 별도 상단바 밝기 아이콘과 별도 GTK/Qt/AppIndicator 앱을 기본 경로로 추가하지 않는다.
- 실제 하드웨어 밝기를 제어한다. xrandr gamma/brightness 같은 영상 보정을 백라이트 제어의 대체물로 쓰지 않는다.
- GNOME Shell의 메인 루프에서 USB 또는 동기 subprocess 대기를 하지 않는다.
- Shell과 ufctl은 일반 사용자로 실행한다. 필요한 시스템 변경은 대상 장치에 한정된 udev 규칙 설치로 분리한다.
- 기존 5K 해상도, 화면 배치, Thunderbolt 승인 상태, GPU 드라이버 및 커널 설정은 이번 밝기 UI 작업의 변경 대상이 아니다.
- 숫자 54000, 인터페이스 1, report ID 0은 기존 구현의 호환 가정이다. 모든 UltraFine에 공통인 검증된 사양으로 단정하지 않는다.
- 지원 버전은 실제 검증한 GNOME 46을 우선한다. metadata 버전만 늘려 호환성을 주장하지 않는다.
- 성능 목표와 실측값을 구분한다. 실제 장치가 없으면 하드웨어 항목은 미검증으로 남긴다.

## Review Focus

1. 쓰기 중 분리·절전·권한 상실: 성공으로 표시하지 않고, 이전 연결의 쓰기를 재연결 후 자동 재생하지 않는다. Task 1, 4, 6에서 확인한다.
2. enable/disable 반복 및 비동기 완료 경쟁: UI·메뉴 overlay·signal·timer·child process가 누적되지 않는다. Task 3, 4에서 확인한다.
3. 읽기 실패·지연된 응답: 실패를 0%/50%로 바꾸거나 오래된 읽기로 새 사용자 입력을 덮어쓰지 않는다. Task 1, 4에서 확인한다.
4. 키보드·외부 CLI와 UI 동시 조작: USB interface claim과 read-modify-write가 겹치지 않고 오류가 전달된다. Task 1, 4, 5에서 확인한다.
5. 다중 장치 및 5K 타일: 하나의 물리 모니터를 두 DP 출력이라는 이유로 두 장치로 취급하지 않는다. 대상이 모호하면 임의의 모니터에 쓰지 않는다. Task 0, 1, 6에서 확인한다.

## Design specification

### 사용자 요구와 권장 결정

사용자는 Ubuntu 24.04에 기존 프로젝트를 다시 적용하기 전에 동작을 이해하고, 더 깔끔하고 native한 방식과 최적화 방향을 정한 뒤 Codex에 구현을 맡기려 한다. 첨부 이미지의 위치는 GNOME Quick Settings이다. 목표 순서는 시스템 상단 버튼, UltraFine 밝기, 출력 볼륨, 그 아래 기존 항목이다.

권장 설계는 GNOME 기본 위젯을 쓰는 확장과 작고 신뢰할 수 있는 하드웨어 helper의 조합이다. UI의 native 통합과 커널의 backlight 지원은 별개의 문제다. 이 결정은 분석자의 제안이며 사용자가 별도의 서비스 구조나 하드웨어 경로를 승인했다는 뜻이 아니다.

### 검토한 대안

| 대안 | 장점 | 조건과 비용 | 판단 |
|---|---|---|---|
| 이미 존재하는 sysfs/GNOME 밝기 경로 활용 | 직접 USB 코드를 줄일 가능성 | 현재 UltraFine가 실제 backlight로 노출되어야 함. 다른 화면의 노드를 잘못 쓰면 안 됨 | Task 0에서 먼저 확인 |
| QuickSlider + 비동기 ufctl/libusb | 기존 제어 방식 재사용, 작은 변경 범위, 유휴 상주 helper 불필요 | 각 명령의 탐색/open/claim 비용이 남음 | 기본 구현안 |
| QuickSlider + hidraw 또는 D-Bus 사용자 서비스 | 조건에 따라 detach 또는 프로세스 생성 비용 감소, 상태 동기화 개선 가능 | 보고서 형식·권한·timeout·서비스 수명·실제 USB driver 점유 동작 검증 필요 | 프로파일링 후 별도 선택 |

DDC/CI도 검사 후보이다. ddcutil upstream에는 27MD5KL의 I2C 밝기 제어 성공 사례가 있다. 사용자의 NVIDIA/Thunderbolt/케이블 구성에서도 된다는 증거는 아니므로, 동작·지연·절전 복귀를 확인한 뒤 선택한다. 단순히 다른 도구를 설치했다는 이유로 기존 backend보다 우수하다고 판정하지 않는다.

### 현재 소스의 실행 흐름

1. `ubuntrafine@hanvv3.github.com/extension.js`가 `PanelMenu.Button`으로 독립 상단바 아이콘과 메뉴를 만든다.
2. 시작 및 메뉴 열기에서 `env TERM=xterm ufctl get`을 동기 실행하고, 사람이 읽는 문자열에서 정규식으로 밝기를 찾는다. 실패하면 50%를 사용한다.
3. 슬라이더 `notify::value`마다 `env TERM=xterm ufctl set 0 N`을 동기 실행한다.
4. `ufctl/main.cpp`는 모든 실행에서 ncurses를 초기화하고 USB 장치를 탐색한다.
5. `UltrafineDisplay`는 LG VID `043e` 및 PID `9a40`, `9a63`, `9a70`을 대상으로 libusb interface 1을 claim하고 HID feature report로 값을 읽거나 쓴다.
6. 별도 `KeyListener`는 입력 이벤트를 읽어 ufctl을 실행한다. CMake가 실제 빌드하는 파일과 `ufctl/ListenKeys.cpp`의 오래된 구현은 서로 다르다.

### 확인된 문제

| 우선순위 | 파일과 위치 | 소스에서 확인한 내용 | 조치 |
|---|---|---|---|
| P0 | `metadata.json`, `extension.js` | shell-version `42.9`, 구형 `imports.*` 및 전역 enable/disable | GNOME 46 ES modules/Extension 구조로 이식 |
| P0 | `extension.js`, `CLIHandler.cpp` | UI/README는 get/set/+/- 사용, 실제 CLI는 --get-brightness/--set-brightness/--brighten/--dim만 인식 | 계약 통일 및 명시적 alias |
| P0 | `extension.js`, `main.cpp`, `UltrafineDisplay.cpp` | 동기 spawn, 모든 명령의 curses 초기화, 오류 경로의 getch, USB timeout 0 | 비동기 실행과 유한 시간, noninteractive 분리 |
| P0 | `UltrafineDisplay.cpp` | GET 오류를 무시해 0처럼 읽고, SET 오류를 무시한 뒤 CLI가 성공 출력 | 실패 전달, 반환 byte 수 검증 |
| P0 | `get_lg_ultrafine_usb_devices()` | 개수 계산은 VID+PID, 배열 채우기는 PID만 비교 | 단일 필터·단일 순회 container로 변경 |
| P0 | `CLIHandler.cpp` | 음수 index 허용, stoi 오류/뒤따른 문자열 미검증, 밝기 정수 narrowing | 전체 문자열 파싱, 범위 검증 후 변환 |
| P0 | `UltrafineDisplay` | 빈 소멸자, raw handle 얕은 복사, 명령 경로의 미해제 | 복사 금지, 안전한 이동/RAII, 예외 경로 정리 |
| P1 | `main.cpp`, `CLIHandler.cpp` | 명시적으로 만든 ctx와 다른 nullptr context를 종료, lg_devs 할당 미해제 | 자원 소유권과 해제 순서 일원화 |
| P1 | `extension.js` | 읽은 값을 slider.value에 넣을 때 다시 write 가능 | 읽기 반영 시 signal 억제 |
| P1 | `KeyListener/listen_keys.cpp` | `py-evdev-uinput` 하드코딩, O_NONBLOCK 상태 무한 반복, 오류/재연결 미처리 | 실제 매핑 조사, 이벤트 대기 및 복구 |
| P2 | `KeyListener/build`, `trayapps` | 생성물 커밋, 존재하지 않는 Python 파일을 가리키는 desktop 템플릿 | 설치 경로 분리, 사용 여부 확인 후 정리 |

USB 배열 문제는 다른 제조사가 같은 PID 숫자를 사용하는 조건에서 메모리 범위를 벗어날 수 있다는 정적 분석이다. 현재 PC에서 이미 발생했다고 단정하지 않는다. 마찬가지로 리스너의 유휴 CPU 문제는 해당 프로세스가 실제 실행 중인지 확인해야 한다.

### CLI 계약

새 UI는 shell 문자열 및 TERM 우회 없이 argv 배열로 helper를 실행한다. 숫자 하나만 필요하므로 JSON 라이브러리를 새 런타임 의존성으로 추가하지 않는다.

| 호출 | 계약 |
|---|---|
| `ufctl --help` | USB/TTY 없이 도움말, exit 0 |
| `ufctl probe --raw` | 지원 장치가 정확히 하나일 때 `PERCENT<TAB>CONNECTION_TOKEN`과 개행. 밝기와 현재 USB 연결을 함께 식별 |
| `ufctl get --raw` | 대상 하나의 0~100 정수와 개행만 stdout, exit 0 |
| `ufctl get --raw --connection TOKEN` | 토큰에 해당하는 동일 연결만 읽고 0~100 정수 출력. 확장의 갱신 경로 |
| `ufctl set PERCENT` | 정수 0~100을 검증한 뒤 설정, 성공 시 stdout 비움 |
| `ufctl set PERCENT --connection TOKEN` | 동일 연결을 다시 검증한 뒤 설정. 확장은 이 보호된 쓰기 경로만 사용 |
| `ufctl +`, `ufctl -` | 현재값 기준 각각 5% 조절, 0~100 clamp; read와 write 전체를 같은 lock 안에서 수행 |
| `ufctl get`, `ufctl get INDEX` | 사람용 출력. index 없으면 기존 --get-brightness처럼 전체 지원 장치를 나열하고, 있으면 해당 장치만 출력 |
| `ufctl set INDEX PERCENT` | 기존 README 스타일의 명시적 index 호환. 음수·범위 밖은 거절 |
| `ufctl --get-brightness [INDEX]` | 위 사람용 get의 alias. 기존 다중 장치 나열 동작 보존 |
| `ufctl --set-brightness INDEX PERCENT` | 위 명시적 index set의 alias |
| `ufctl --brighten`, `ufctl --dim` | 각각 +와 -의 alias. 대상이 여러 개면 첫 장치에 임의로 쓰던 기존 동작은 의도적으로 거절하도록 변경 |

자동 선택이 필요한 probe, raw get, index 없는 set/+/-는 지원하는 물리 USB 장치가 정확히 하나일 때만 성공한다. 0대는 not-found, 2대 이상은 ambiguous이다. 사람용 전체 목록 get은 이 제한의 예외다. 확장은 probe로 대상을 확정하고 이후 get/set에는 연결 토큰을 전달한다. 처음부터 다중 장치가 있으면 비활성 상태를 보여준다. 다중 모니터 선택 UI는 현재 요청 밖의 확장 기능이다.

연결 토큰은 단순 serial 또는 현재 index가 아니라 VID/PID, 물리 장치 경로와 serial/port, 현재 bus/address, udev `USEC_INITIALIZED` 등 연결 세대를 포함한 ASCII opaque 값으로 만든다. libudev로 실제 USB 장치의 속성을 읽고, helper가 새로 연 대상과 토큰이 일치하는지 전송 전에 검사한다. 토큰을 신뢰할 수 없으면 보호된 쓰기는 실패시킨다. 동일 모니터라도 재접속한 세대에는 이전 pending 값을 적용하지 않는다. 이 경계는 실제 PC에서 빠른 재접속과 대체 모니터로 검증한다.

exit status는 0 성공, 2 잘못된 인자, 3 장치 없음/분리, 4 접근 거부, 5 사용 중/lock 실패, 6 전송·프로토콜·기타 I/O 실패, 7 모호한 다중 장치, 8 연결 토큰 불일치로 고정한다. 오류의 stdout은 비우고 stderr에 설명을 쓴다. help/잘못된 인자를 처리한 뒤 USB를 초기화한다.

`get --raw`가 실패하면 확장은 임의의 0% 또는 50%를 설정하지 않는다. 연결 없음은 숨김, 권한/통신 오류는 비활성 표시와 중복 억제된 진단으로 구분한다. 실제 장치의 0%가 꺼짐인지 최소 밝기인지 가정하지 않는다.

### USB와 권한

- C++17의 정수 파싱 등으로 인자 검증을 먼저 끝낸다. 작은 정수형으로 변환하기 전에 0~100을 확인한다.
- 장치 목록, context, handle, interface claim의 소유자를 명확히 한다. handle 복사는 삭제하고 필요한 이동만 구현한다.
- 정상 및 실패 경로 모두 interface release → handle close → device reference 정리 → 실제 ctx 종료 순서를 보장한다. RAII를 우회하는 내부 exit()를 제거한다.
- auto-detach를 사용할 때 정상 release에 따른 재부착을 활용한다. 무조건적인 추가 attach 호출은 제거하되 실제 장치에서 driver binding을 전후 비교한다.
- 초기 USB timeout은 각 전송 1000ms로 제안한다. 실측 후 조정하며 0 무제한은 사용하지 않는다.
- GET은 음수 및 최소 2바이트 미만을 거절한다. 8바이트를 요청했다고 무조건 8바이트 반환만 허용하지 않는다. 실제 report의 유효 길이를 확인한다. SET은 기존 6바이트 payload 전체의 성공을 확인한다.
- 기존 54000 scale을 우선 유지하되 단위 테스트와 실제 descriptor/readback으로 확인한다. 저휘도 맵핑이나 감마 곡선을 성능 최적화에 섞어 바꾸지 않는다.
- 같은 사용자의 UI와 CLI 충돌은 `$XDG_RUNTIME_DIR/ubuntrafine-usb.lock`의 비차단 lock으로 막는다. runtime directory의 소유권을 확인하고 lock 파일은 0600, symlink를 따라가지 않는 방식으로 연다. 짧은 명령 및 +/- 전체 동작을 보호한다.

권한 규칙 후보는 `packaging/70-ubuntrafine.rules`에 둔다. 아래는 실제 PC에서 검증할 초안이며 이번 분석에서 설치하지 않았다.

```udev
ACTION!="remove", SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="043e", ATTR{idProduct}=="9a40|9a63|9a70", MODE="0600", TAG+="uaccess"
```

systemd의 uaccess 처리가 있는 `73-seat-late.rules`보다 먼저 태그가 붙어야 한다. 단순 `99-...rules`로 같은 규칙을 옮기지 않는다. 대상 USB 노드의 ACL을 일반 로그인 사용자 기준으로 확인한다. 이 규칙은 지정된 USB 장치 접근을 허용하는 것이며, 하나의 밝기 명령만 허용하는 권한 모델은 아니다. 광범위한 USB/input 권한이나 sudoers NOPASSWD 우회는 기본안에 포함하지 않는다.

### Quick Settings UI와 수명

- `extension.js`를 ES modules와 `export default class ... extends Extension`으로 이식한다. UUID는 유지하고 검증 버전 `46`을 metadata에 기록한다.
- `QuickSettings.QuickSlider`를 사용하고 `display-brightness-symbolic`, 접근성 이름 `UltraFine Brightness`, 기본 테마 스타일을 사용한다.
- 아이콘 없는 `SystemIndicator`에 항목을 넣고 `addExternalIndicator(indicator, 2)`로 한 번 등록한다.
- `quickSettings._volumeOutput?.quickSettingsItems?.[0]`에서 볼륨 anchor를 찾는 코드를 `quickSettingsLayout.js`에 격리한다. 이것은 GNOME 내부 속성이므로 고정 인덱스처럼 영구 API라고 주장하지 않는다.
- 등록된 slider와 anchor의 부모가 같을 때 `parent.set_child_below_sibling(slider, anchor)`로 순서를 바꾼다. GNOME의 insertItemBefore가 같은 sibling 순서를 사용한다. 실제 화면과 actor 순서로 바로 위 배치를 검증한다.
- 이미 addExternalIndicator로 등록한 항목에 insertItemBefore를 다시 호출하지 않는다. 메뉴 overlay가 중복 등록될 수 있다.
- Shell 초기화 중 anchor가 없으면 일회성 지연 재시도와 메뉴 열기 시 확인을 사용한다. 예: 250ms 간격 최대 8회 후 종료; 메뉴 열기 때 다시 확인. 성공·disable 시 모든 source를 제거한다.
- readback 반영 시 notify handler를 차단한다. 단순히 `.value`를 넣어 쓰기가 재발하지 않게 한다.
- disable에서 외부 signal 및 UI/배치 재시도 timer를 해제하고 pending 요청을 무효화한다. indicator의 quickSettingsItems, QuickSlider의 별도 menu actor 및 자신이 만든 UI를 정확히 한 번 정리한다. 설치된 Ubuntu 빌드의 소유권 변경 여부를 먼저 확인한다. 자식 종료를 위한 watchdog은 UI 수명과 분리하고 reap 완료 시 제거한다.

### 비동기 요청과 최적화 기준

`ufctlClient.js`는 `Gio.Subprocess`의 비동기 통신을 사용한다. `async`라는 키워드만 붙여 동기 함수 호출을 남겨두지 않는다. helper의 절대 경로는 설치 manifest 또는 명시적 설정에서 얻고 argv 배열로 실행한다.

`brightnessController.js`는 화면 한 대에 대한 상태와 큐를 관리한다. get과 set을 포함하여 한 번에 helper 하나만 실행한다. pending 쓰기는 최신 정수값 하나만 보관한다. UI는 즉시 움직이고 초기 전송 간격은 75ms로 설정한다. 같은 정수값은 생략하며, drag 종료 시 마지막 값을 우선 처리한다. 이미 진행 중인 호출은 순서가 뒤집히지 않도록 마친 후 최신값을 처리한다.

읽기 갱신은 enable, 메뉴 열기, 절전 복귀 뒤 다음 표시 때 수행한다. 메뉴가 닫힌 평상시에는 반복 polling을 하지 않는다. 분리 후에는 다음 메뉴 열기에서 자동으로 재탐색한다. 즉시 USB 상태 감지를 위해 별도의 상주 감시 프로세스를 기본 설치하지 않는다.

read 결과에는 요청 generation을 적용한다. 사용자가 조작을 시작한 뒤 늦게 온 read와 disable 이전 callback은 UI에 적용하지 않는다. 각 쓰기는 현재 연결 토큰을 포함하며 helper가 실제 대상을 다시 검증한다. 연결 토큰 불일치 또는 연결/전송 오류가 나면 pending 쓰기를 버리고 다음 명시적 refresh/probe 후 새 입력만 받는다. 재연결 시 이전 밝기를 자동 복원하지 않는다.

helper watchdog은 초기 3000ms, 종료 정리 유예는 1500ms로 제안한다. cancellation만으로 child가 종료되는 것으로 가정하지 않는다. 시간 초과나 disable 시 새 요청을 막고 graceful 종료를 시도하며, 유예 후 종료되지 않으면 강제 종료와 비동기 reap을 수행한다. helper는 종료 요청을 안전한 종료 지점에서 처리해 release/close를 시도한다. 강제 종료의 장치 복구 동작은 실기기로 검증한다. stop은 cleanup Promise를 제공한다. GNOME disable 자체는 동기 UI 정리를 끝내되, 즉시 re-enable되어도 이전 cleanup이 완료될 때까지 새 helper를 시작하지 않는다.

75/1000/3000/1500ms는 구현 시작값이며 실측 또는 장치 사양이 아니다. 프로세스 실행 횟수, get/set 지연의 p50/p95, 최종값 반영, Shell 반응성, 유휴 작업을 측정해 조정한다. 상주 서비스 도입은 반복 open/claim이 실제 병목으로 확인될 때 검토한다. 메인 루프의 동기 대기 제거와 무한 입력 루프 수정이 첫 최적화이다.

## Task 0: 실제 로컬 상태와 backend 경로 확인

**Files:** 읽기 전용으로 전체 로컬 프로젝트, 설치된 동일 UUID 확장, 실제 ufctl 경로, 관련 autostart/user service를 조사한다. 결과는 계획의 검증 기록에 남긴다.

**Interfaces:** 이후 단계에 실제 git SHA/dirty 상태, GNOME/session/kernel, 물리 USB ID, 설치 바이너리, 현재 키 매핑, 채택 backend를 제공한다.

- [ ] 저장소의 AGENTS.md 등 지침을 읽고 `git status --short`, `git rev-parse HEAD`, 관련 diff로 원격 기준과 차이를 확인한다. 로컬 변경을 보존한다.
- [ ] `gnome-shell --version`, session type, kernel, `type -a ufctl`, 관련 실행 프로세스 및 현재 확장 상태를 기록한다. 명령어가 실제로 어떤 바이너리를 실행하는지 확인한다.
- [ ] `lsusb -d 043e:`와 USB topology/driver를 확인한다. `/sys/class/backlight`에 UltraFine에 속한 실제 노드가 있는지 조사한다.
- [ ] ddcutil이 이미 사용 가능하면 detect/getvcp 10으로 읽기 경로를 확인한다. 검사만으로 작동이 입증되지 않거나 권한이 없으면 그 상태를 기록한다. 새 모듈 설치나 드라이버 변경을 사전 조사에 섞지 않는다.
- [ ] 기존 바이너리를 호출하는 경우 잘못된 코드가 장시간 기다리지 않도록 외부 timeout과 비대화형 환경을 사용한다. 밝기를 변경하는 비교는 구현 검증 단계에 둔다.
- [ ] 더 단순한 backend가 현재 장치에서 충분히 검증되지 않으면 이 문서의 libusb 기본안을 적용한다. 이미 native 경로가 작동한다면 중복 USB backend를 구현하기 전에 해당 결과로 계획을 축소한다.

**완료 기준:** 로컬을 읽었다는 근거가 있으며, 로컬 변경과 설치된 프로그램의 불일치를 설명할 수 있다. 원격 코드만 보고 현재 PC가 고장났다고 단정하지 않는다.

## Task 1: ufctl 계약과 USB 안정성

**Modify:** `ufctl/main.cpp`, `CLIHandler.cpp`, `CLIHandler.h`, `UltrafineDisplay.cpp`, `UltrafineDisplay.h`, `Globals.h`, `ufctl/CMakeLists.txt`.

**Create:** `ufctl/tests/test_cli.cpp`, `ufctl/tests/test_usb.cpp`. USB 호출을 대체할 최소 테스트 경계를 두되 일반 장치 프레임워크를 만들지 않는다.

**Interfaces:** 위 CLI 계약과 exit code를 제공한다. display 객체는 복사 불가이며 안전하게 해제된다. invalid command는 USB 접근 전에 실패한다.

- [ ] CLI 회귀 테스트를 먼저 추가한다: 모든 canonical/alias, 잘못된 인자, -1/0/100/101/256, 너무 큰 숫자, 뒤따른 문자, 음수/범위 밖 index, help without device. 실패하는 기존 케이스를 확인한다.
- [ ] USB fake 테스트를 추가한다: 다른 VID의 동일 PID, descriptor 실패, open/claim 실패, GET 0/1/유효 길이, SET 실패/부족 byte, timeout/disconnect, 동일 모니터의 새 연결 세대 및 다른 모니터와의 토큰 불일치, move 후 단일 release/close, 실제 ctx 종료 순서. 원본에서 잘못되는 조건을 확인한다.
- [ ] 명령 파싱을 USB 및 curses 초기화보다 앞에 놓는다. get/set/+/-와 긴 옵션을 공통 구현에 연결하고 machine-readable 출력 계약을 적용한다.
- [ ] 장치 탐색을 단일 필터로 고치고 RAII를 적용한다. 얕은 복사를 유지한 채 소멸자만 추가하지 않는다. 종료 코드를 반환하는 경로로 정리한다.
- [ ] transfer timeout/반환값과 비차단 사용자 lock, libudev 기반 연결 토큰 검증을 적용한다. +/-는 같은 lock 안에서 read-modify-write한다. 보호된 set은 토큰의 연결이 없으면 다른 한 대를 자동 선택하지 않는다.
- [ ] 기존 TUI를 보존할 경우 TTY와 명시적 interactive 실행에서만 curses를 초기화한다. char 주소의 atoi, 범위 밖 선택, unbounded getstr, clamp 누락도 수정한다. 비TTY에서 입력을 기다리지 않는다.
- [ ] C++17, 명시적 Release/Debug 설정 및 필요한 경고를 사용한다. 기존 전역 `CMAKE_CXX_FLAGS=-g` 덮어쓰기를 제거하고 CTest를 연결한다.
- [ ] `cmake -S ufctl -B build/ufctl -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON`, `cmake --build build/ufctl`, `ctest --test-dir build/ufctl --output-on-failure`로 관련 테스트 통과를 확인한다. sanitizer 검사는 배열/소유권 회귀에 한정한다.

**완료 기준:** TTY 없는 환경에서도 정확한 출력/오류를 반환하며 USB 실패가 성공으로 바뀌지 않는다. hardware fake 통과를 실제 장치 성공으로 보고하지 않는다.

## Task 2: 권한과 설치 경로 확정

**Create:** `packaging/70-ubuntrafine.rules`, `scripts/install.sh`, `scripts/uninstall.sh`.

**Modify:** `README.md`, `.gitignore` 및 필요 시 CMake install target.

**Interfaces:** 확장은 설치된 helper의 정확한 절대 경로를 받는다. 설치와 제거는 자신이 관리하는 파일 manifest를 사용한다.

- [ ] 일반 사용자 helper 및 확장 설치 경로, 이전 파일 백업, 적용할 udev 규칙을 dry-run으로 먼저 출력하도록 한다. 배포판의 GNOME 원본 파일은 수정하지 않는다.
- [ ] udev rule의 실제 매칭, 73-seat-late 이전 순서, 대상 USB node ACL을 확인한다. 재접속 후 일반 사용자 get/set이 동작하는지 Task 6에서 검증한다.
- [ ] Shell/ufctl의 root 실행, setuid, 전체 USB MODE 0666, 전체 input 접근을 요구하지 않도록 한다.
- [ ] 설치를 두 번 실행해 중복 autostart/확장/규칙이 생기지 않는지 확인한다. 제거는 설치 manifest의 파일만 대상으로 한다. 기존 sudoers를 포괄적으로 수정하지 않는다.
- [ ] 생성 build 파일을 이후 커밋에서 제외한다. 이미 추적된 `KeyListener/build`는 로컬 사용 여부와 재빌드 경로를 확인한 뒤 버전관리에서 정리한다.

**완료 기준:** 정상 로그인 사용자가 필요한 장치에 접근하며, 어떤 파일을 설치/복구하는지 설명할 수 있다.

## Task 3: GNOME 46 native UI와 위치

**Modify:** `ubuntrafine@hanvv3.github.com/extension.js`, `metadata.json`, `stylesheet.css`.

**Create:** 동일 확장 폴더의 `quickSettingsLayout.js`.

**Interfaces:** `placeBeforeVolume(slider) -> boolean`은 등록된 slider를 기존 volume 앞에 재배치하고 성공 여부를 반환한다. 자신의 UI 외에는 생성·삭제하지 않는다.

- [ ] 실제 GNOME 46에서 가짜 밝기값으로 기본 QuickSlider와 iconless SystemIndicator를 등록한다. 아직 USB 쓰기와 연결하지 않는다.
- [ ] ESM/default Extension 전환, UUID 유지, `shell-version: ["46"]`, 접근성 이름과 두 칸 폭을 구현한다. 불필요한 별도 slider CSS를 제거한다.
- [ ] `placeBeforeVolume()`에 anchor 탐색/부모 확인/재배치를 모은다. anchor 지연 및 부재의 재시도는 상한을 두고 disable 시 취소한다.
- [ ] 정상 시작, 로그인 초기화 중 enable, 메뉴 반복 열기, enable/disable 10회에서 볼륨 바로 위 한 행만 존재하는지 확인한다. 재등록하지 않고 순서만 바뀌는지 확인한다.
- [ ] 밝은/어두운 테마, 실제 5K 배율, 키보드 focus/접근성 및 native volume 동작을 확인한다. 이 부분은 실제 Shell에서 검사한다.
- [ ] 자신의 slider, 별도 menu actor, indicator 및 외부 signal/source를 정리한다. Ubuntu 설치본이 이미 해제하는 객체를 이중 해제하지 않는다.

**완료 기준:** 이미지가 요구하는 위치에 native 행이 하나 표시되며 기존 볼륨·시스템 버튼이 정상 동작한다. 미지원 anchor이면 Shell을 망가뜨리지 않고 안전하게 진단한다.

## Task 4: 비동기 helper와 요청 병합

**Create:** 확장 폴더의 `ufctlClient.js`, `brightnessController.js`, `tests/test-controller.js`, `tests/fake-ufctl.py`.

**Modify:** `extension.js`.

**Interfaces:** `UfctlClient.probe(cancellable) -> Promise<{percent: number, connectionToken: string}>`, `getBrightness(connectionToken, cancellable) -> Promise<number>`, `setBrightness(percent, connectionToken, cancellable) -> Promise<void>`, `stop() -> Promise<void>`. Controller는 `refresh()`, `request(percent)`, `flush()`, `stop()`을 제공한다. controller의 stop도 cleanup Promise를 반환한다. client 오류는 exit code 또는 timeout/cancel 유형을 보존한다.

- [ ] fake helper 테스트를 먼저 만든다: 느린 get 뒤 새 입력, 연속 100개 value 변경, 동일 정수값 반복, 실패 stdout, timeout, disable 중 완료, 지연 종료 중 즉시 re-enable, 오류 없이 호출 사이에 연결 세대가 바뀌는 상황. 최대 동시 실행 1, 최종값 일치, stale UI 갱신 0, 새 연결로 이전 쓰기 전달 0을 검증한다.
- [ ] Gio.Subprocess argv 배열/비동기 communicate 및 정상·실패·timeout 결과 처리를 구현한다. get 출력은 전체가 단일 0~100 정수인지 검증하고 probe의 두 필드와 토큰 형식을 엄격히 파싱한다. 연결 토큰은 shell 문자열이 아닌 argv 값으로 전달한다.
- [ ] get/set 직렬화, 최신값 하나 병합, 75ms 시작 간격, 중복 정수값 생략, drag-end flush를 구현한다. 현재 write와 더 늦은 값을 거꾸로 적용하지 않는다.
- [ ] 프로그램이 slider에 반영하는 값은 notify write를 유발하지 않게 한다. read generation과 extension lifecycle generation을 검사한다.
- [ ] enable/메뉴 열기/복귀 후 표시에 refresh를 연결한다. 메뉴가 닫힌 안정 상태에서 반복 helper 호출이 없는지 확인한다.
- [ ] child 종료와 reap을 관리한다. cancellable만 취소하고 프로세스를 방치하지 않는다. graceful 정리, watchdog, 강제 종료 후 UI 상태를 fake와 실제 helper 각각 확인한다. re-enable의 하드웨어 초기화는 이전 cleanup Promise 뒤에 연결하고, 뒤늦은 초기화도 현재 lifecycle인지 확인한다.
- [ ] GNOME 리소스를 필요로 하지 않는 controller 로직은 GJS 모듈 테스트로 실행하고, native actor 연동은 Task 3의 실제 Shell 환경에서 검증한다.

**완료 기준:** 빠르게 움직여도 명령이 병렬 폭주하지 않고 마지막 값이 반영되며, 읽기·실패·비활성화가 새 쓰기를 만들지 않는다.

## Task 5: 키보드 경로와 기존 구성 정리

**Modify when needed:** `KeyListener/listen_keys.cpp`, `KeyListener/CMakeLists.txt`, README.

**Inspect before archival:** `ufctl/ListenKeys.cpp`, `trayapps/appindicator/ubuntrafinetray.desktop` 및 실제 설치된 관련 서비스.

**Interfaces:** 키보드와 UI는 동일한 CLI 계약을 사용한다. 기존 매핑을 임의로 덮어쓰지 않는다. slider는 키보드 리스너 없이도 동작한다.

- [ ] 실제 Magic Keyboard, key remapper, `py-evdev-uinput` 사용 여부와 GNOME media-key 충돌을 확인한다. 단순히 하드코딩을 다른 이름으로 교체하지 않는다.
- [ ] GNOME의 기존 단축키 경로로 충돌 없이 처리할 수 있으면 그 경로를 우선한다. 밝기 키가 이미 다른 구성에 연결되어 있다면 기능을 보존한다.
- [ ] evdev가 필요한 경우 별도 선택 구성으로 유지하고 poll/blocking wait, -EAGAIN/-ENODEV 처리, SYN_DROPPED 복구, 재탐색을 구현한다. 탐색 중 불필요한 exclusive grab을 제거한다.
- [ ] press/repeat는 처리하고 release는 다시 밝기를 바꾸지 않는지 검증한다. system() 문자열 대신 argv 실행과 명령 종료 상태를 다룬다. UI와의 동시 조작은 backend lock으로 보호한다.
- [ ] 사용하지 않는 구현과 없는 Python 파일을 가리키는 autostart 템플릿을 기본 설치에서 제외한다. 사용자의 현재 설치물은 확인·백업 없이 삭제하지 않는다.

**완료 기준:** 유지하는 키 기능은 실제 키보드에서 확인되고, 입력이 없을 때 리스너가 CPU를 태우지 않는다. 키보드 미검증을 slider 성공에 섞어 보고하지 않는다.

## Task 6: 실기기 검증과 성능 판단

**Create:** `docs/validation/ubuntu-24.04.md`에 실제 버전, 장치, 세션, 명령 결과 및 비교 측정을 기록한다.

- [ ] 일반 사용자로 read → 25/50/75 설정 → readback → 시작 밝기 복원을 수행한다. 경계 0/100도 제어 가능한 복구 경로를 확보하고 확인한다. 장치 quantization은 문서화한다.
- [ ] 빠른 드래그와 마지막 위치, 메뉴 열 때 실제값 동기화, helper 실패 시 오류 상태를 확인한다. 무기한 Shell 정지와 값 되돌아감을 확인한다.
- [ ] USB 분리/재접속, suspend/resume, extension enable/disable, helper 프로세스 중 종료를 확인한다. 원래 driver binding 및 모니터 USB 기능의 전후 상태를 관찰한다.
- [ ] Xorg/Wayland 중 실제 사용자 세션을 우선 검증한다. 다른 세션도 지원한다고 보고하려면 그 세션에서 추가 검증한다. GNOME 46의 코드 변경은 실제 Shell 재시작/새 세션에서 확인하며 단순 toggle을 새 코드 로딩의 증거로 쓰지 않는다.
- [ ] 안정적인 메뉴 닫힘 상태 60초 동안 반복 helper 0회, 확장 비활성화 뒤 자식 프로세스/타이머 잔류 없음, 가짜 부하 테스트 최대 동시 helper 1을 확인한다.
- [ ] get/set 전체 시간과 프로세스 초기화/장치 열기/전송/정리 시간을 구분해 p50/p95와 호출 횟수를 측정한다. 성능 향상 배수는 실측이 있을 때만 기록한다.
- [ ] 반복 open/claim이 체감 지연의 주원인이면 hidraw 또는 사용자 서비스 실험의 별도 설계를 제안한다. 현재 구현보다 더 나은 측정과 driver 복구 근거 없이 기본 backend를 교체하지 않는다.
- [ ] 설치/해제/이전 버전 복원 절차를 실제 적용 경로에 맞춰 확인하고 완료 보고에 변경 파일, 검증 결과, 남은 미검증 항목을 구분한다.

## Codex에게 전달할 지시

이 문서를 로컬 저장소에서 검토하고 Task 0부터 진행한다. 원격 커밋과 로컬 코드를 같은 것으로 가정하지 않는다. 원래 요청은 분석 후 계획이므로, 아직 구현 지시가 없다면 로컬 차이와 보정된 계획까지만 제시한다. 사용자가 구현을 맡긴 다음에는 이 계획을 단계별로 실행하고 실제 장치에서 검증한 범위만 완료로 보고한다.

native UI, 무블로킹 처리, 오류/자원 관리, 최종값 보장, 유휴 반복 작업 제거가 필수이다. 새로운 서비스·커널 모듈·자동 시스템 재설정을 성능 최적화라는 이유만으로 추가하지 않는다.

## Sources

- [검토 저장소와 고정 커밋](https://github.com/hanvv3/ubuntrafine/tree/6853df88f5bb820b27ed8ab9b1469f2684ecbf1a)
- [기존 확장](https://github.com/hanvv3/ubuntrafine/blob/6853df88f5bb820b27ed8ab9b1469f2684ecbf1a/ubuntrafine%40hanvv3.github.com/extension.js)
- [CLIHandler.cpp](https://github.com/hanvv3/ubuntrafine/blob/6853df88f5bb820b27ed8ab9b1469f2684ecbf1a/ufctl/CLIHandler.cpp)
- [UltrafineDisplay.cpp](https://github.com/hanvv3/ubuntrafine/blob/6853df88f5bb820b27ed8ab9b1469f2684ecbf1a/ufctl/UltrafineDisplay.cpp)
- [KeyListener](https://github.com/hanvv3/ubuntrafine/blob/6853df88f5bb820b27ed8ab9b1469f2684ecbf1a/KeyListener/listen_keys.cpp)
- [Ubuntu 24.04 공식 릴리스 노트](https://documentation.ubuntu.com/release-notes/24.04/)
- [GNOME 45 ESM 전환](https://gjs.guide/extensions/upgrading/gnome-shell-45.html)
- [Quick Settings 확장 가이드](https://gjs.guide/extensions/topics/quick-settings.html)
- [GNOME 46 panel.js](https://github.com/GNOME/gnome-shell/blob/46.0/js/ui/panel.js)
- [GNOME 46 quickSettings.js](https://github.com/GNOME/gnome-shell/blob/46.0/js/ui/quickSettings.js)
- [GNOME 46 기본 밝기 구현](https://github.com/GNOME/gnome-shell/blob/46.0/js/ui/status/brightness.js)
- [Gio 비동기 subprocess와 cancellation](https://gjs.guide/guides/gio/subprocesses.html)
- [libusb timeout과 전송 결과](https://libusb.sourceforge.io/api-1.0/group__libusb__syncio.html)
- [libusb 장치·interface 소유권](https://libusb.sourceforge.io/api-1.0/group__libusb__dev.html)
- [Linux 6.8 backlight](https://www.kernel.org/doc/html/v6.8/gpu/backlight.html)
- [Linux 6.8 hidraw](https://www.kernel.org/doc/html/v6.8/hid/hidraw.html)
- [systemd 255 udev](https://www.freedesktop.org/software/systemd/man/255/udev.html)
- [systemd 255 uaccess 처리 순서](https://github.com/systemd/systemd/blob/v255/rules.d/73-seat-late.rules.in)
- [systemd 255 USB 장치 초기화 시각 속성](https://github.com/systemd/systemd/blob/v255/src/libsystemd/sd-device/sd-device.c)
- [ddcutil 27MD5KL 사례와 실제 DDC 동작 보고](https://github.com/rockowitz/ddcutil/issues/123)
