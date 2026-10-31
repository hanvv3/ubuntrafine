# ufctl

A noninteractive USB brightness helper for supported LG UltraFine devices
(043e:9a40, 043e:9a63, 043e:9a70). Build with a C++17 compiler, CMake,
pkg-config, libusb-1.0 development headers, and libudev development headers:

```sh
cmake -S ufctl -B build/ufctl -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/ufctl
ctest --test-dir build/ufctl --output-on-failure
```

No arguments and `--help` show help without opening USB or requiring a terminal.
The legacy ncurses TUI has been removed. Commands run as the logged-in user;
USB access is provided separately by the targeted udev rules.

- `probe --raw`: print `PERCENT<TAB>CONNECTION_TOKEN` and one newline.
- `get --raw [--connection TOKEN]`: print an integer 0–100 and one newline.
- `get [INDEX]`: human-readable list, or one indexed display.
- `set PERCENT [--connection TOKEN]` and `set INDEX PERCENT`: set 0–100;
  successful writes leave stdout empty.
- `+` and `-`: adjust by 5 percentage points with clamping.
- Legacy aliases: `--get-brightness [INDEX]`,
  `--set-brightness INDEX PERCENT`, `--brighten`, `--dim`.

Automatic selection requires exactly one supported physical USB device.
Guarded commands select the supplied connection identity and never fall back to
another device. Tokens include physical topology, VID/PID, optional serial,
bus/address, and udev's connection initialization timestamp. If that timestamp
or other required identity fields are unavailable, probe and guarded commands
fail. Treat tokens as opaque ASCII values valid only for that connection.

Every USB command takes a nonblocking lock at
`$XDG_RUNTIME_DIR/ubuntrafine-usb.lock`. The runtime directory must be private
and owned by the current user; the lock is a regular, single-link, 0600 file.
The lock spans the whole read-modify-write operation for `+` and `-`.
USB transfers use a 1000 ms timeout. SIGTERM is handled at safe points and
resource cleanup releases the interface, closes the handle, drops device
references, frees the device list, and exits its actual libusb context.

Exit codes: 0 success; 2 invalid arguments/index; 3 no device/disconnected;
4 permission denied; 5 busy or lock failure; 6 I/O, timeout, protocol, or
termination; 7 ambiguous automatic selection; 8 connection identity mismatch
or unavailable trusted identity. Errors leave stdout empty and explain the
failure on stderr.

The existing interface 1, HID report ID 0, 6-byte SET payload, and 54000 raw
scale remain compatibility assumptions. The fake USB tests verify software
behavior, including valid GET lengths of 2 through 8 bytes, and do not establish
hardware compatibility. Validate actual readback, disconnect/reconnect,
suspend/resume, kernel-driver reattachment, and latency on the target monitor.
