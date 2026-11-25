# SIUDI Art-Net bridge

A small Linux Art-Net node that forwards one Art-Net universe to a Nicolaudie
SIUDI USB-DMX interface. The default USB target is the SIUDI8C
(`6244:0431`). It listens on UDP port 6454, replies to ArtPoll discovery, and
forwards ArtDMX for the configured universe to the interface.

This is a community interoperability project, not Nicolaudie software. The
SIUDI8C USB initialization sequence is based on the public
[artnet-siudi](https://github.com/jduepmeier/artnet-siudi) project. That
project documented a closely related SIUDI family, but this bridge has not yet
been validated against every SIUDI8C firmware. In particular, this is not a
firmware updater and does not change the interface's stored scenes or settings.

## Supported systems and build

The source is designed for Linux, macOS, and Windows. It uses libusb for the
interface and the platform's standard UDP sockets for Art-Net. The USB driver
setup differs by operating system; this has only been compiled and smoke-tested
on Linux so far.

### Linux (CachyOS / Arch)

```bash
sudo pacman -S --needed base-devel pkgconf libusb
make
```

Alternatively, build with CMake:

```bash
cmake -S . -B build
cmake --build build
```

### macOS

Install `libusb` (for example with Homebrew), then build with CMake:

```bash
brew install libusb cmake
cmake -S . -B build
cmake --build build
```

### Windows

Install CMake, a C11 compiler, and libusb through vcpkg:

```powershell
vcpkg install libusb:x64-windows
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build --config Release
```

libusb on Windows generally needs a WinUSB-compatible driver for the SIUDI8C.
Replacing the current Nicolaudie driver may stop Nicolaudie software from
accessing it until that driver is restored. Make that change only if you are
comfortable switching the device driver.

## Linux USB permissions

Install the provided udev rule, then unplug and reconnect the interface:

```bash
sudo install -m 0644 99-siudi-artnet.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

If access still fails, use `sudo ./siudi-artnet` once as a diagnostic. If that
works, it confirms a permissions issue; fix the udev rule rather than running
the bridge as root. The program now distinguishes “device not found” from
“device found but cannot be opened.”

## Run

```bash
./siudi-artnet
```

This exposes one output port on Art-Net Net 0 / SubUni 0. Configure QLC+ or
another controller to send Art-Net to this computer on UDP 6454, with the same
universe. To test only the network side without touching the USB device:

```bash
./siudi-artnet --dry-run
```

Select another Art-Net address with `--net N` and `--subuni N`. `--bind`
defaults to `0.0.0.0`, listening on all IPv4 interfaces, including loopback.
For remote use, allow UDP 6454 through the host firewall and use the machine's
LAN address in the lighting software.

ArtDMX frames are padded to 512 slots and replayed at up to 30 frames/second,
which keeps the USB device in its live streaming mode. The bridge does not
create a virtual USB device: software talks to it using its Art-Net output.

## Validation notes

- `make` (Linux) or CMake builds the program. `--dry-run` exercises Art-Net
  receive/discovery without USB writes.
- Run the loopback smoke test with `python3 tests/test_dry_run.py`.
- Real output depends on the specific interface firmware and USB permissions.
- If startup reports an initialization failure, capture the full output of
  `sudo lsusb -v -d 6244:0431` and report the exact message; do not repeatedly
  power-cycle the device while a show is running.
