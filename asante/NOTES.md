# Asante EN/SC: reverse-engineering notes

Source: Asante EtherTalk Installer 5.2.9 (1994), downloaded from
https://vintageapple.org/macdrivers/nic/asant-installer-529.hqx.
The 5.6.1 installer on the same page comes back as 0 bytes.

How it was unpacked:
- download/: the original .hqx
- extracted/: decoded with Python binhex to a StuffIt file, unstuffed with The Unarchiver.app,
  giving a DiskCopy 4.2 800K image
- hfs/: extracted by tools/dump_hfs.py (machfs, from ../.venv). Every resource is in
  hfs/<file>/res/TYPE_ID.bin
- dis/: m68k-linux-gnu-objdump -D -b binary -m m68k:68000, run in the macplus-build:kernel image

The code that matters:
| resource | file | what it is |
|---|---|---|
| DRVR 28 `.ENET0` (15890 B) | Network Folder/Resources 2 | "MacCon ENSC, Driver v5.2.8", the real driver. dis/ensc-drvr28.dis |
| INIT 128 (1634 B) | Network Folder/ Asanté EN/SC | finds the device at boot. dis/ensc-init128.dis |
| infn 1500 | Asanté Install | the installer's checkMacConENSC, the same probe as the INIT |

## Hardware model

A National **DP8390** (8390 NIC, the NE2000 family core) behind a target-only SCSI interface.
The host drives the 8390's registers and its remote-DMA data port over SCSI, one transaction
per access. The adapter never raises an interrupt, so the Mac driver polls it.

**8390 register numbers go on the wire inverted: wire = 15 − reg (reg ^ 0xF).**
The init sequence confirms the mapping (word = wire<<8 | value):

| word | 8390 reg | meaning |
|---|---|---|
| 0x0f21 / 0x0f22 / 0x0f26 | CR (0) | STP\|RD2 / STA\|RD2 / STA\|TXP\|RD2 |
| 0x0f61 / 0x0f62 | CR | page 1 + STP / STA |
| 0x0148 | DCR (14) | 0x48 (byte-wide, FIFO threshold) |
| 0x030c | RCR (12) | 0x0c (accept broadcast and multicast) |
| 0x0202 | TCR (13) | 0x02 (internal loopback during init) |
| 0x0e00 / 0x0d80 / 0x0c7f | PSTART/PSTOP/BNRY (1/2/3) | 0x00 / 0x80 / 0x7f: RX ring is pages 0x00–0x7f (32 KB) |
| 0x08ff | ISR (7) | clear all |
| 0x0040 | IMR (15) | 0x40 |
| page 1: 0x0e..0x09 | PAR0–5 | station address |
| page 1: 0x07..0x00 | MAR0–7 | multicast filter |
| page 1: 0x0800 | CURR (7) | 0x00 |
| TX list: 0x0b.., 0x0a.., 0x09.., 0x0f26 | TPSR, TBCR0, TBCR1, CR | transmit (values filled in at run time) |

## SCSI-level protocol (5380 driven directly, not through the SCSI Manager)

5380 on the Plus: read reg n at 0x580000 + 16n, write at 0x580001 + 16n. Pseudo-DMA (DACK):
read at 0x580200, write at 0x580201. The driver chooses this when the ROM version word
at ROMBase+8 is 0x0075 (the Plus ROM).

Each transaction (DRVR 0x2500, 0x28b4; Plus variant 0x2ca8):
1. Arbitrate: ODR=0x80 (host ID 7), MR=0 then MR=1. Abort if ICR.AIP=0 or ICR.LA=1.
   Also set bit 0 of (SCSIGlobals+0x61), which locks the SCSI Manager out.
2. Select: SER=0, TCR=0, ICR=BSY|SEL (0x0c), ODR=0x80|(1<<id), ICR=0x0d, MR=0,
   ICR=SEL|DBUS (0x05), wait for CSB.BSY, ICR=0.
3. One opcode byte in "command" phase: TCR=C/D (2), ODR=opcode, ICR=DBUS, wait REQ,
   ICR=ACK|DBUS (0x11), wait !REQ, ICR=0.
4. Data:
   - **0xC0 | wire_reg**: write a register. Wait REQ, TCR=0, ODR=value, ICR=DBUS then ICR=0x19, wait !REQ.
   - **0xD0 | wire_reg**: read a register. Wait REQ, read CSD, ICR=ACK (0x10), wait !REQ.
   - **0xE8**: block read (RX) from the 8390 data port. TCR=I/O (1), MR=DMA (2), write SIDR (reg 7)=0,
     then for each byte wait BSR.DRQ (bit 6 of reg 5) and read the DACK address.
   - **0xE0**: block write (TX). TCR=0, MR=DMA, ICR=DBUS, write SDS (reg 5)=0,
     then for each byte wait DRQ and write the DACK address. Source is a WDS list
     (len.w, ptr.l entries) plus an optional pad buffer.
   The host programs the 8390 remote DMA (RSAR/RBCR/CR) with register writes first,
   then streams the bytes with 0xE8 or 0xE0.
5. Release: ICR=0, MR=0. Register writes can be batched (a list at driver+602, count at +624),
   with BSY held and the device reselected for each one.

The Plus variant (0x2ca8) polls DRQ before every byte. The SE/II variant (0x28b4) does blind
movep.l transfers behind a bus-error handler, which is not safe on a Plus.
Timeouts are 60 ticks, then a SCSIReset through the SCSI Manager.

## Device identification (INIT, and DRVR 0x2036)

SCSIReset once, then for each ID from 6 down to 0, use the SCSI Manager: Get, Select(id),
Cmd `08 00 00 00 01 00` (a standard READ(6) of LBA 0, 1 block), Read 512 bytes
(TIB: scNoInc 512, scLoop, scStop), Complete (30 ticks). Then check the block:
- offset 0x150: Pascal-string compare with "Asante Technologies, Inc."
- offset 0x17F: "ENSC-02". A match means model 2, otherwise model 1.
- offset 0x100: 6-byte Ethernet address. Fix-up: if byte[3]==0x40 and byte[4]>0xDF, set byte[3]=0x43.
- 12 bytes from offset 0x16C, and 256 bytes from offset 0x100, are copied into the driver globals.

## Still to work out
- Run-time TX/RX logic: TPSR value, how a received packet is fetched (RSAR=BNRY page,
  the 4-byte 8390 header, RBCR), and how BNRY is advanced.
- The poll mechanism and interval: Time Manager or VBL task, around DRVR 0x2476 (_InsTime A058-ish
  0xa28a/0xa48a calls) and 0x242c.
- What differs between model 1 and model 2 (ENSC-02), seen as different init lists around DRVR 0x8a8–0xa64.
- The meaning of IMR=0x40 (RDC) with no interrupt line: probably used to poll remote-DMA completion.
