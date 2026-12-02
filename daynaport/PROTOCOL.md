# DaynaPORT SCSI/Link: the SCSI protocol

The DaynaPORT SCSI/Link is an Ethernet adapter that talks ordinary SCSI
commands, unlike the Asante EN/SC (`../asante/NOTES.md`), whose host drives an
8390 register by register. The host sends whole frames with WRITE(6) and polls
for received ones with READ(6). The adapter never disconnects, never interrupts,
and has no buffer the host has to manage.

No Dayna document has turned up. This is put together from three
implementations of the device side, each written to work with Dayna's own Mac
driver (SCSI/Link 1.2.5, from the 7.5.3 package):

| | where | cited as |
|---|---|---|
| BlueSCSI v2 firmware | `BlueSCSI-v2/lib/SCSI2SD/src/firmware/network.c`, `inquiry.c`, `src/BlueSCSI_config.h` | [fw] |
| Snow (emulator) | `snow/core/src/mac/scsi/ethernet.rs` | [snow] |
| MoofPort (a Mac driver for it) | https://github.com/matthewmrichter/moofport, `core/mp_dev.h`, `docs/dev/*.md`; its traces of Dayna's driver | [moof] |

The details where they differ are given below. Where only the emulations say
something, real hardware may behave differently; those points are marked
**unconfirmed**.

## Identification

INQUIRY (`12 00 00 00 LL 00`) returns a processor device (type 3) with:

| bytes | value |
|---|---|
| 0 | `0x03` (processor) |
| 2 / 3 | `0x01` / `0x02` (SCSI-1, response format 2) [snow]; [fw] says version 1 |
| 4 | 31 (additional length) |
| 8..15 | `Dayna   ` (vendor) |
| 16..31 | `SCSI/Link       ` (product) |
| 32..35 | `2.0f` (revision) |

Snow returns up to 37 bytes, more than byte 4 describes: Dayna's driver asks
for 37 and skips a device that returns fewer [snow]. SCSI2Pi notes Dayna's
driver also sends 17-byte INQUIRYs [moof RESEARCH.md]. Matching vendor `Dayna`
and product `SCSI/Link` is enough to find the adapter.

The Mac ROM reads block 0 of every device at boot with READ(6), 1 block. With an
allocation length of 1 the adapter answers CHECK CONDITION [fw, snow] (see
READ below). This is also what keeps the Asante driver's probe, which does the
same read, from taking it for an EN/SC.

## Commands

All are 6-byte CDBs. "Length" is CDB bytes 3 (high) and 4 (low), as
`(cdb[3] << 8) | cdb[4]`; byte 2 isn't used.

| opcode | name | CDB | data | notes |
|---|---|---|---|---|
| `0x00` | TEST UNIT READY | `00 00 00 00 00 00` | none | GOOD |
| `0x08` | READ (receive) | `08 00 00 LL LL MM` | in: packets | below |
| `0x09` | address and statistics | `09 00 00 00 12 00` | in: 18 bytes | MAC (6), then three 32-bit counters (zero in [fw]) |
| `0x0A` | WRITE (send) | `0A 00 00 LL LL MM` | out: packets | below |
| `0x0C` | set interface mode | | none | ignored [fw]; CHECK CONDITION [snow]. Not needed |
| `0x0D` | add multicast address | `0D 00 00 00 06 00` | out: 6 bytes | [fw, snow] |
| `0x0E` | enable / disable | `0E 00 00 00 00 80` | none | byte 5 bit 7: 1 enable, 0 disable. Enabling empties the receive queue |
| `0x12` | INQUIRY | `12 00 00 00 LL 00` | in | above |
| `0x1A`, `0x40`, `0x80` | mode sense, set MAC, set mode | | | ignored [fw]; CHECK CONDITION [snow] |
| `0x1C` | BlueSCSI Wi-Fi | subcommand in byte 1 | | BlueSCSI only: scan, results, join |

Received packets are queued only while the interface is enabled [fw, snow].

### READ (`0x08`): receive

`08 00 00 LL LL MM`: LL is the allocation length. MM is `0xC0` or `0x80` from
Dayna's driver. Bit 6 (`0xC0`) allows several packets per READ; BlueSCSI sends
one at a time without it [fw]. Dayna's driver sends `08 00 00 05 F4 C0`: 1,524
bytes, one maximum frame with its CRC plus the 6-byte header [moof
DAYNAPORT-REPLY-PATH.md].

The data is a sequence of packets, each a 6-byte header and its bytes:

```
 0   1   2   3   4   5
[len_hi len_lo 0  0  0  flags] [len bytes: the frame, its padding, 4 CRC bytes] ...
```

- `len` includes the 4-byte Ethernet CRC (FCS) at the end. Short frames are
  padded to 60 bytes before the CRC, so `len` is at least 64. The CRC byte order
  differs ([fw] little-endian, as on the wire; [snow] big-endian): drop the
  4 bytes, don't check them.
- `flags` `0x10`: another packet follows in this READ. Bytes 2..4 are 0.
- With nothing queued, the response is 6 bytes of zero (`len` 0), then status.
- An allocation length of 1 gets CHECK CONDITION and no data (the ROM's boot
  probe) [fw, snow].
- How many packets come per READ differs:
  - [fw] with bit 6 set: more packets while the total stays under the
    allocation length less 1,530, and under 2 × 1,530. With 1,524, that's one.
  - [snow]: up to 8, whatever the allocation length. It only checks each packet
    against it (CHECK CONDITION if a single packet doesn't fit).
  - [moof]: old BlueSCSI firmware cut a packet to the allocation length less 6,
    and could set `flags` 0x10 on the last packet with more still queued.

  So a host should be ready for more than it asked, and decide whether another
  packet follows by the bus phase: still DATA IN means another header comes;
  STATUS means the READ is over. Don't rely on `flags`.
- Timing: [fw] waits 75 µs after each header and 300 µs between packets,
  "matching real DaynaPORT SCSI/Link-3 behavior observed on a SCSI bus
  analyzer". Dayna's driver needs those pauses. A host that handshakes every
  byte, or waits for DRQ on each, isn't affected.

### WRITE (`0x0A`): send

Two forms, chosen by CDB byte 5:

- `0A 00 00 LL LL 00`: one frame of LL bytes, no header [fw, snow].
- `0A 00 00 LL LL 80`: the form Dayna's driver uses [moof]: LL is the frame's
  length, and the data is the frame with a 4-byte header, ended by a header of
  length 0:

  ```
  [len_hi len_lo 0 0] [len bytes of frame] [0 0 0 0]
  ```

  (len + 8 bytes in all.) Old BlueSCSI firmware reads exactly LL + 8 bytes.
  Current firmware and Snow read header, frame, header... until a length of 0,
  so several frames can go in one WRITE there [fw, snow, moof]; one frame per
  WRITE works everywhere.

The frame is the Ethernet header and payload, with no CRC (the adapter adds it).
Pad frames shorter than 60 bytes to 60 [moof INTERFACE.md]; Dayna's driver
does. The source address is whatever the host puts there; Dayna's driver writes
the adapter's address [moof].

## Bus behaviour

- Every command is an ordinary SCSI transaction: arbitration, selection
  (without attention), command, data, status, message in (COMMAND COMPLETE).
  The adapter never disconnects.
- No UNIT ATTENTION is reported unless BlueSCSI is configured to send one.
- A bus reset may clear the enable [moof RESEARCH.md]. Enable again after one.
- An emulated adapter's link may be down: READ then returns 6 zero bytes, as if
  nothing had come.

## Unconfirmed on real hardware

- Whether the real SCSI/Link accepts WRITE with byte 5 = 0 (the header-less
  form). The Linux driver uses `0x80`, as Dayna's driver does.
- How many packets the real adapter returns per READ with `0xC0`, and whether
  its `flags` byte is reliable.
- Whether the real adapter needs `0x0C` (set interface mode) before it passes
  broadcasts: [fw] has a comment suggesting byte 4 = 0x04 means "broadcasts".
  BlueSCSI and Snow pass everything without it.
- Its behaviour after a bus reset and on a READ while not enabled.

## How the Linux driver uses it (`arch/m68k/68000/macplus/dayna.c`)

- Probe: INQUIRY (36 bytes) at each ID from 6 down to 0, looking for
  `Dayna` / `SCSI/Link`. Then `0x09` for the Ethernet address.
- Open: `0x0E` enable. Stop: `0x0E` disable.
- Receive: READ `08 00 00 05 F4 C0`, polled every tick, at once again while
  packets keep coming, and at each vertical blank while there's traffic (as the
  EN/SC driver does). The header is read by handshake, the frame by the 5380's
  pseudo-DMA. After each frame it checks the phase for another header.
- Send: WRITE `0A 00 00 LL LL 80`, header and trailer by handshake, the frame
  by pseudo-DMA, padded to 60.
- After a SCSI bus reset (from any driver) it enables the adapter again.
- Multicast: not set up. IPv4 unicast and broadcast don't need it.
