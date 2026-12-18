#!/bin/sh
# === LAUNCHER APP ===
# id: link
# name: Link
# version: 0.2.27-dev.1
# author: ESC_CODE
# description: Share tempo and audio with Link peers over Wi-Fi or USB networking.
# exec: ./link-ui
# mode: foreground
# requires: launcher>=1.4.2, audio-routing
# services: S33link
# install: python3 ./link-ctl install
# uninstall: python3 ./link-ctl uninstall
# action: on | Link on | python3 ./link-ctl set enabled on | always
# action: off | Link off | python3 ./link-ctl set enabled off | always
# action: audio-on | Audio on | python3 ./link-ctl set audio on | always
# action: audio-off | Audio off | python3 ./link-ctl set audio off | always
# action: sync-on | Sync on | python3 ./link-ctl set sync on | always
# action: sync-off | Sync off | python3 ./link-ctl set sync off | always
# action: status | Show status | python3 ./link-ctl status | always
# === END ===
exit 0
