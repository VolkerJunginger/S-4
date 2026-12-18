# Direct OP-1 Link Audio over USB

Requested behavior: select the S-4 USB host role in the Link Launcher app,
connect an original OP-1 running SYNC, then choose its advertised Link Audio
stream in the Receiver060. No computer provides routing or IP service.
Link itself is peer-to-peer; USB host is the physical bus role.

Status:0.2.14 test candidate implemented. Actual firmware2.2.0 inventory
confirms xHCI/usbnet built in, cdc_ether module/aliases and the pinned role helper.
No IPv4LL daemon exists on the device; a private Avahi autoipd runtime is
packaged from the existing signed Debian snapshot with corresponding sources.
Host, ARM repeat/ABI, isolated IPv4LL conflict/cleanup and four-page UI checks pass.
Physical OP-1 acceptance remains pending; details are in the validation report.

Evidence:
- Pinned S-4 launcher usbmode.sh provides xHCI host/device boot configuration,
  card-number protection, backup and its shared USB-mass-storage hook. Its
  `status` command mounts the boot filesystem read-write, so the read-only
  capability probe deliberately does NOT call it.
- Active OP-1 index selects devices/sync/usbnet/r246 (SYNC2.5/core2.69).
  Its CDC-ECM device and lwIP options enable IPv4/ARP/AutoIP and disable DHCP
  and IPv6. A DHCP server or IPv6-only configuration cannot serve this peer.
- Before this candidate the S-4 Link scanner explicitly recognized only gadget interface usb0.
  A USB host CDC network adapter needs discovery by actual USB/driver identity,
  not guessed interface names such as eth1, usb1 or enx*. Link readiness needs
  carrier, IPv4LL and a real peer/source; cable detection alone is insufficient.

Implemented from the capability inventory:
1. Loader/Link UI role selection with real runtime/pending state and a clear
   restart explanation. Host mode uses the USB-C port for the OP-1, so that
   port is not simultaneously a USB gadget connection to the Mac. Device mode
   remains selectable from the physical panel, independently of a peer/IP.
2. Reuse/verify the installed pinned host-mode helper and shared mass-storage
   ownership; avoid competing boot edits or replacing unknown helper versions.
   Changing role is a user action; no automatic role switch during install,
   Link startup, source selection or capability inspection.
3. Detect the actual attached USB CDC-ECM adapter, configure IPv4 Link-Local
   with conflict detection/defense, and manage only addresses/processes owned
   by this feature. No fixed blind169.254 address or global default-route/Wi-Fi
   changes. Check for avahi-autoipd or BusyBox zcip before choosing the method.
4. Extend the service's USB gateway selection to the observed host interface.
   Keep management I/O off JACK callbacks and avoid introducing blocking
   module/interface lookups back into the Link network thread.
5. Reuse the current independent Source selector and audio bus. Verify hotplug,
   peer loss/reconnection, source discovery, MIDI-clock ownership, reboot and
   return to computer/device mode on hardware. Host tests cannot prove these.

User-terminal inventory: python3 tools/s4/probe_usb_host.py.
Keep S-4 connected to the Mac for this step; no role switch/module load/network
configuration/service/boot changes are executed. Output reports kernel CDC-ECM
and host support, module indexes, registered drivers, helper hashes, available
IPv4LL tools and current interfaces. Missing evidence remains unknown. Network
credentials are excluded. The report was read before implementing the candidate.

## Using the candidate after installation

In Link, open Connection and set USB port to Host. Accept the role change,
save your project, then use Apply at restart. This is a full S-4 reboot.
Connect the OP-1 directly with a suitable USB host/data connection; enable
SYNC Link Audio there. Enable Link and Audio sharing on S-4. Host connection
shows IPv4LL readiness, while Link peers/source availability are shown by the
existing Link status and Receiver. Choose the OP-1 stream on Receiver Source.
Return USB port to Computer on Connection and restart to reconnect the Mac.
Keep current does not change the physical USB role; it disables this app's
host-network management. Existing Audio Routing USB-role settings are shared.

One CDC-ECM peer is managed. Discovery uses actual USB driver identity,
ifindex and MAC, so interface names may differ. The app owns only its IPv4LL
lease. Existing foreign IPv4LL addresses are left unmanaged; other addresses,
Wi-Fi and default routes are preserved. Avahi probes/defends address conflicts.
The foreground client receives SIGTERM automatically if its supervisor dies.
State transitions are retained in data/link/usb-host-history.json (16 entries).

The role helper pin is checked before use. Unknown helpers refuse the change.
Settings-write/helper errors attempt rollback. Installer copies the private
runtime, never starts host mode or reboots. The original40/50ms MIDI/SDK logic
is unchanged; no USB note routing or raw-MIDI host remapping is added. In USB
host mode the f_midi gadget disappears: if Link Sync to the Factory app is
needed, use the existing MIDI Routing DIN injection target and enable the
corresponding S-4 clock input. This clock path remains a hardware test item.

The isolated runtime test uses veth and synthetic CDC identity: it proves real
ARP conflict resolution/owned-address cleanup and parent-death cleanup, not
physical USB enumeration, VBUS, OP-1 streaming, or live S-4 CPU performance.

Receiver060 adds15ms, sorts explicit choices10..500ms and uses DEF100ms as
the initial state. Launcher default is100ms; saved existing values remain.
User confirmed10ms and20ms in the existing setup on12December2026.
