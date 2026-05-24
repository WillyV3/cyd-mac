# cyd-mac

A Macintosh Plus that fits in your pocket.

![open](./docs/images/mini_deck_open.png)

`cyd-mac` is a portable handheld running System 3.2 on an ESP32 (the
"Cheap Yellow Display" board), with a Raspberry Pi Zero 2W as a wireless
input bridge. A Joy Bonnet provides the cursor + buttons, a Bluetooth
keyboard handles text. Custom Mac apps cover note-taking, file sync,
fleet monitoring, and a few games. The disk image updates over WiFi.

Closed envelope is 150 × 80 × 49.5 mm — pocket-sized when shut,
laptop-pose when open.

This repo is the full stack — emulator firmware, chip-side bridge,
homebrew Mac apps, helper tools, and the enclosure.

## Hardware

| Part | Role |
| --- | --- |
| CYD2USB (ESP32-2432S028) | Mac Plus emulator + 320×240 display |
| Raspberry Pi Zero 2W | Input bridge — runs `bridge.py` |
| Adafruit Joy Bonnet | Analog stick + GPIO buttons |
| Bluetooth keyboard | Text input (paired to chip via bluez) |
| PiSugar 3 (optional) | 1200 mAh battery + UPS for the Pi. CYD is fed from PiSugar 5V via the same harness. |
| 3D-printed case | bifold clamshell — see [`case/`](./case) |

## What's in here

```
firmware/cydintosh/        ESP32 firmware. Forked from likeablob/cydintosh
                           (Mac Plus emulator port using umac + Musashi)
                           with added IPC, OTA, and joystick wiring.
bridge/                    Python bridge for the Pi Zero 2W. Reads Joy
                           Bonnet + Bluetooth keyboard, ships UDP packets
                           to the CYD. Also hosts file storage and OTA
                           file serve for the Mac apps.
firmware/cydintosh/mac-app/  Homebrew System 3 apps built with Retro68:
  WriterApp       Plain-text editor with chip-side storage
  ScratchApp      Quick-capture notes (Cmd-S names + saves, Cmd-O opens)
  PongApp         Pong vs. AI, joystick paddle
  SnakeApp        Snake, joystick steering
  BreakoutApp     Breakout, joystick paddle
  FleetStatusApp  Live fleet status — pings hosts you configure
tools/cyd-push-disk        Push a new LittleFS disk image over WiFi
case/                      STL + source files for the enclosure
docs/                      Screenshots, architecture notes
```

## How it works

```
 ┌─────────────────────────┐                ┌──────────────────────────┐
 │  CYD (ESP32-2432S028)   │                │  chip (Pi Zero 2W)       │
 │                         │                │                          │
 │  umac → Mac Plus        │   UDP 5005     │  bridge.py:              │
 │  → 320×240 LCD          │ ◄──────────────┤   Joy Bonnet (ADS1015)   │
 │  → joins chip's AP      │                │   Bluetooth keyboard     │
 │    (static IP)          │                │   File server (UDP 5006) │
 │                         │   UDP 5006     │   OTA file serve (TCP    │
 │  HTTP server on :80     │ ◄──────────────┤    8000, /disk.bin)      │
 │  → /ota/pull?url=…      │                │                          │
 │                         │   HTTP GET     │  hostapd: cyd-mac AP     │
 │                         │ ──────────────►│   on ap0 (10.42.0.1)     │
 └─────────────────────────┘                └──────────────────────────┘
```

The CYD has a static IP (10.42.0.50) on the chip's private AP. No DHCP
to race. The bridge ships keystrokes / stick deltas as plain UDP text
("K D 32", "M D -5 3"). The Mac apps reach back to the chip for file
storage via an IPC bridge mapped into Mac memory at 0xF00000, which
the ESP32 catches and forwards as UDP to chip's file server.

The disk image lives on the ESP32's LittleFS partition. Updating
("wireless disk pushes") is done via HTTP device-pull: the CYD streams
a new `littlefs.bin` from the chip and reboots itself. See
[Wireless disk updates](#wireless-disk-updates).

## Building

### Prerequisites

- PlatformIO Core (`pip install platformio`) for the ESP32 firmware
- Docker for the Mac app build (uses the [Retro68](https://github.com/autc04/Retro68) image)
- `hfsutils` (`hmount`, `hcopy`) to inject apps into the disk image
- A Pi (or any Linux box) on the chip side with Python 3, `adafruit-circuitpython-ads1x15`, `evdev`, `RPi.GPIO`
- Mac Plus ROM dump — bring your own; place at `firmware/cydintosh/roms/rom.bin`. See cydintosh's [own README](./firmware/cydintosh/README.md) for ROM patching to land it in landscape orientation.

### Firmware

```sh
cd firmware/cydintosh
pio run -e cyd2usb                # build
pio run -e cyd2usb -t buildfs     # build the disk image
pio run -e cyd2usb -t upload      # flash app partition over USB
```

For the first flash you'll want the full thing — bootloader, partitions,
app, LittleFS — see [`firmware/cydintosh/README.md`](./firmware/cydintosh/README.md).

### Mac apps

Each app has its own `build.sh`:

```sh
cd firmware/cydintosh/mac-app/ScratchApp
bash build.sh                     # builds Scratch.bin in ./build/
```

Then inject into the disk image:

```sh
cd firmware/cydintosh
hmount data/disk.img
hdel Scratch                      # remove the old one if present
hcopy -m mac-app/ScratchApp/build/Scratch.bin :
humount
pio run -e cyd2usb -t buildfs     # rebuild LittleFS image
```

### chip-side bridge

Copy `bridge/bridge.py` to the Pi, install the systemd units in
`bridge/systemd/` (one for `bt-agent`, one for the bridge itself).
The bridge needs:

- ADS1015 ADC at I2C 0x48 (Joy Bonnet stick)
- GPIO inputs for the Joy Bonnet buttons
- A working hostapd + ap0 interface (see [Network setup](#network-setup))

## Wireless disk updates

After a new disk image is built:

```sh
./tools/cyd-push-disk firmware/cydintosh/.pio/build/cyd2usb/littlefs.bin
```

The script scp's the file to the chip's staging dir, then hits
`POST /ota/pull?url=…` on the CYD. The CYD streams the file in via
`esp_http_client`, writes to its LittleFS partition, reboots. ~60s
end-to-end.

Tune via env vars (`CHIP_HOST`, `CYD_IP`, `CHIP_STAGING`, etc.) — see the
header comment in [`tools/cyd-push-disk`](./tools/cyd-push-disk).

**Known limit:** the OTA endpoint works once per CYD power-on. A second
push on the same boot returns `task-spawn-failed-power-cycle-cyd` because
`xTaskCreate` runs out of contiguous heap after umac has been running.
Cure: power-cycle the CYD (most OTAs reboot it anyway, so this only bites
back-to-back pushes). A proper fix would pre-allocate the OTA worker in
`app_main` before WiFi/MQTT/umac consume heap, or use `xTaskCreateStatic`
with a BSS-reserved stack — left as a TODO.

## Network setup

The chip runs hostapd on a virtual `ap0` interface, broadcasting an open
AP named `cyd-mac` on whatever channel its `wlan0` is currently using
(BCM43436 is same-channel-only for dual STA+AP). The CYD has a static
IP (10.42.0.50) and joins automatically. No DHCP server runs on the
chip — see the lesson in `bridge/systemd/README.md`.

To set this up from scratch on a fresh Pi:

```sh
# Install hostapd
sudo apt install hostapd

# Drop /etc/hostapd/cyd-mac.conf — see bridge/systemd/README.md for the contents
# Drop /usr/local/bin/cyd-mac-bringup — creates ap0, assigns 10.42.0.1, starts hostapd
# Install cyd-mac-ap.service + cyd-mac-ip-keeper.service from bridge/systemd/

sudo systemctl enable --now cyd-mac-ap cyd-mac-ip-keeper chip-bridge
```

## Status & limits

What works:

- Mac Plus boots, System 3.2 + Finder
- Joystick → cursor (~33 Hz, smooth after hostapd `beacon_int=50 dtim_period=1`)
- Bluetooth keyboard → Mac keystrokes
- All 6 custom apps run cleanly
- Wireless disk updates (with the once-per-boot caveat above)

What doesn't:

- Mac apps can't be launched programmatically — tried building a launcher app that used the `_Launch` trap; umac's Segment Loader path produced a System Error. So apps live at the disk root and you double-click them in the volume window like a 1986 Mac. The "Desktop ricing" thread is documented in the git history if anyone wants to pick it up.
- The CYD has no battery. It needs a powered USB source to be on.

## Attribution & licensing

- [`firmware/cydintosh/`](./firmware/cydintosh) is a fork of [likeablob/cydintosh](https://github.com/likeablob/cydintosh) (MIT). See its own LICENSE.
- [`firmware/cydintosh/external/umac/`](./firmware/cydintosh/external/umac) is upstream [evansm7/umac](https://github.com/evansm7/umac) by Matt Evans.
- Musashi 68k emulator under `external/umac/external/Musashi/` is by Karl Stenerud.
- The chip-side bridge, custom Mac apps (Scratch, Pong, Snake, Breakout, Writer, FleetStatus), OTA infrastructure, and case design (in [`case/`](./case)) are added on top. MIT — see [LICENSE](./LICENSE).

## Credits

Built by [Willy](https://github.com/willyvonsickle) + the Human Frontier
Labs fleet (Corn on case CAD, the rest mostly Claude pair-programming).
