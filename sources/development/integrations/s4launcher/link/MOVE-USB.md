# Move over USB — Link0.2.22

Move2.0+ supports Link Audio over its USB-C network connection. The S-4 remains
USB host; use a USB data cable to Move's USB-C port, not Move's USB-A port.
Only one USB network peer at a time is supported. Disconnect OP-1 for this test.
Wi-Fi can stay active with `Link network = USB + Wi-Fi`.

The host loads `cdc_ncm` as well as `cdc_ether`. NCM devices are accepted only
when their USB product identifies Move and their manufacturer/product identifies
Ableton (or the Ableton vendor ID2982). Other NCM modems/tethering devices are
ignored. An ECM OP-1 keeps its existing IPv4LL/ARP-conflict handling.

Move uses a foreground `udhcpc` guarded by the existing parent-death helper.
The custom `link-dhcp-action` applies only its assigned IPv4 address/netmask.
It does not apply DHCP routers, DNS servers, domains or hostname changes.
An overlapping Wi-Fi subnet or an address owned by another service is rejected.
Interface index/MAC plus the private lease token guard callbacks and cleanup.

Status: `None` without a peer, `Move: waiting for DHCP`, then `Move ready <IP>`.
Read `/tmp/s4-link.usb-host.json`, `/tmp/s4-link-usb-host.log` and
`/opt/launcher/data/link/usb-host-history.json` if discovery/addressing fails.
No fixed host address is guessed. The user confirmed Move USB on0.2.22; new audit failure-path changes
still need physical regression confirmation. Ableton documents Move's USB endpoint at172.16.254.1.

The prior physical S-4 inventory (OS2.2.0, kernel6.1.77-rt24-v8) includes
`cdc_ncm.ko` and `/sbin/udhcpc`; no kernel or firmware replacement is needed.
The installer checks these prerequisites and preserves the existing Bridge UI.

References:

- https://help.ableton.com/hc/en-us/articles/14645140037788-Troubleshooting-Move-network-connections
- https://www.ableton.com/en/release-notes/move-1/
- https://github.com/mirror/busybox/blob/master/networking/udhcp/dhcpc.c
