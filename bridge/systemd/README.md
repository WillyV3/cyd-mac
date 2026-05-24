# chip systemd units

Source of truth for the two systemd units that live on `chip` (Pi Zero
2W). The unit files in this directory are the deployed copies — pulled
from `/etc/systemd/system/` on chip. Re-deploy after edits with:

```bash
scp bt-agent.service chip:/tmp/ && ssh chip 'sudo mv /tmp/bt-agent.service /etc/systemd/system/ && sudo systemctl daemon-reload && sudo systemctl restart bt-agent'
scp chip-bridge.service chip:/tmp/ && ssh chip 'sudo mv /tmp/chip-bridge.service /etc/systemd/system/ && sudo systemctl daemon-reload && sudo systemctl restart chip-bridge'
```

## What they do

- **bt-agent.service** — runs `bt-agent -c NoInputNoOutput` so trusted
  BT devices auto-reconnect on wakeup without prompts. Also unblocks
  rfkill and powers the adapter on at boot. Requires `bluez-tools`.
- **chip-bridge.service** — runs `bridge.py` so the Mac Plus emulator
  on the CYD gets keyboard + Joy Bonnet input over UDP. Depends on
  `bt-agent.service` so the BT keyboard is reachable when evdev scans.

## First-time setup on a fresh chip

```bash
sudo apt-get install -y bluez-tools python3-evdev python3-rpi.gpio \
    python3-adafruit-circuitpython-ads1x15
sudo cp bt-agent.service chip-bridge.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now bt-agent.service chip-bridge.service
```

Then pair the BT keyboard once (see [[../BACKLOG.md]] "Done" section
for the pairing flow that worked). After that, reboots are zero-touch.
