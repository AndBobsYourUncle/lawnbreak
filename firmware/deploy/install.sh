#!/usr/bin/env bash
# Build and install rbmod on the Pi as a service that starts at boot. Run from firmware/ on the Pi.
# Stops anything else using the port (sniff.py, talk.py) first: only one program may talk to the controller.
set -euo pipefail
cd "$(dirname "$0")/.."
make
pkill -f "[s]niff.py|[t]alk.py|[t]ap_edges" || true
sudo install -m 755 build/rbmod /usr/local/bin/rbmod
sudo install -m 644 deploy/rbmod.service /etc/systemd/system/rbmod.service
sudo install -m 644 deploy/rbmod.avahi.service /etc/avahi/services/rbmod.service
sudo systemctl daemon-reload
sudo systemctl enable rbmod
sudo systemctl restart rbmod
sudo systemctl reload avahi-daemon || sudo systemctl restart avahi-daemon
sleep 4
systemctl --no-pager --lines=8 status rbmod
