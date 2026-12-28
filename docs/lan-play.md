# LAN play

What the game's LAN Mode needs, for `GTEE01` revision 0. This is a plan: **none of it is built yet, and no LAN game has
been run.** The findings come from reading the translated code, plus one headless run without an adapter. Addresses are
guest addresses. "High", "medium" and "own name" mean the same as in [startup.md](startup.md#functions); function names
are proposals.

## Result

- LAN Mode is locked because the runner has no broadband adapter. The game checks for one twice, and both checks fail.
- The adapter's driver, a complete TCP/IP library and the game's network code are all in `main.dol`. They have been
  translated like everything else, so only the adapter itself is missing.
- The game sends controller input, not positions. Every console waits for everyone's input before each game update, and
  random checks catch copies that have drifted apart.
- **Recommended design:** emulate the adapter's registers and carry its Ethernet frames between PCs inside UDP packets.

## How the game finds the adapter

| Address | Name | Confidence | What it does |
| --- | --- | --- | --- |
| `0x80097830` | `game_boot` | own name | At `0x80097C50`, asks EXI channel 0, device 2 for its type. Starts the network only for `0x04020200`, the broadband adapter. |
| `0x800EEBF0` | `main_menu_choose` | own name | At `0x800EEFC8`, asks again when LAN Mode (menu entry 5) is picked. Any other type leads to the refusal. |
| `0x8013D0EC` | `EXIGetType` | medium | Used by both checks |
| `0x8010584C` | `net_boot` | own name | Starts the socket library, the UPnP threads and the device description |

In a 32-second headless run that picked LAN Mode, the network libraries never printed their version banners and
`net_boot` was not entered. Nothing crashes; the menu entry is refused.

The first check happens once, at boot. An adapter therefore has to be there from the start.

## The pieces in the game

| Range | Part | Evidence |
| --- | --- | --- |
| `0x801773F0` to `0x80179324` | ETH, the adapter driver | version string of Aug 5 2003 |
| about `0x8015AE00` to `0x80176000` | IP library: ARP, IPv4, ICMP, IGMP, UDP, TCP, DHCP, sockets | version string of Sep 29 2003 |
| `0x8017A49C` to `0x8017F234` | HTTP server and UPnP discovery | their text |
| `0x80103134` to `0x80105AF0` | The game's own protocol | calls the socket functions |

Socket functions, all medium except where noted:

| Address | Name | Address | Name |
| --- | --- | --- | --- |
| `0x8016C454` | `SOInit` | `0x8016E29C` | `SORecvFrom` |
| `0x8016C4D4` | `SOStartup` | `0x8016E4FC` | `SOSendTo` |
| `0x8016C9D0` | `SOCleanup` | `0x8016EE34` | `SOSetSockOpt` |
| `0x8016CD18` | `SOSocket` | `0x8016EE68` | `SOFcntl` |
| `0x8016D848` | `SOClose` | `0x8016F020` | `SOPoll` |
| `0x8016DC60` | `SOListen` | `0x8016BA2C` | `SOInetNtoP` (high) |
| `0x8016DD8C` | `SOAccept` | `0x8015DF88` | `IPGetAddr` |
| `0x8016E04C` | `SOBind` | `0x8015E0C0` | `IPGetLinkState` |

## What the adapter has to do

It answers on EXI channel 0, device 2 (chip select value 4), but **raises its interrupt on channel 2**: the driver
installs its handler there (`0x80177C2C`). GXRuntime's `dol_exi_set_device_interrupt` accepts channel 2.

A transfer starts with a command: 2 bytes for the adapter's EXI registers (`0x4000` set means write), 4 bytes for the
network chip's registers and memory (`0x80000000`, plus `0x40000000` for a write). The register number is in bits 8 and
up. Multi-byte chip registers are little-endian.

| Where | Register | How the driver uses it |
| --- | --- | --- |
| EXI | `0x00` | Type, `0x04020200` |
| EXI | `0x01`, `0x04`, `0x05` | Reads the revision; writes a device ID and a start byte |
| EXI | `0x02` | Interrupt mask. `0xF8` when ready, 0 inside the handler |
| EXI | `0x03` | Interrupt cause, cleared by writing the bit back. `0x80`, `0x40`, `0x20`, `0x10` and `0x08` have their own branches; anything else means "look at the chip" |
| EXI | `0x08`, `0x09` | Challenge and answer, only after cause `0x10` |
| EXI | `0x0B` | Status byte, only after cause `0x08` |
| Chip | `0x00` | Reset (1, then 0), start receiving (8), send |
| Chip | `0x01` | Receive filter: the driver accepts broadcast, switches off "accept everything" and leaves multicast to the hash below |
| Chip | `0x08`, `0x09` | Interrupt mask and cause (2 = received, 4 = sent) |
| Chip | `0x0A`, `0x1A` | First and last page of the receive ring: 1 and 15, 256 bytes each |
| Chip | `0x16`, `0x18` | Write page (chip) and read page (game) |
| Chip | `0x20` to `0x25` | MAC address, read at start |
| Chip | `0x26` to `0x2D` | Multicast hash, 64 bits; the index is the top 6 bits of the Ethernet CRC |
| Chip | `0x31` | Link state |
| Chip | `0x48` | Send FIFO. Whole 32-byte blocks go by DMA, the rest by immediate writes |

Received frames sit in the ring behind a 4-byte header: 12 bits next page, 12 bits length including the header, 8 bits
status. The driver reads them by DMA, in two parts when a frame wraps from page 15 to page 1. Frames shorter than
60 bytes are padded by the driver before sending.

Dolphin's
[EXI_DeviceEthernet.cpp](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/Core/HW/EXI/EXI_DeviceEthernet.cpp)
(GPL-2.0-or-later, so it may be reused with credit) models the same registers in about 700 lines. It never raises
cause `0x10`, so the challenge can stay out of a first version. That this driver works without it is an inference.

## How consoles find each other

1. **Address.** The game asks for DHCP. If that fails with error −100, it picks a random 169.254.x.x address, seeded
   from its MAC address, and tries DHCP again after 80 seconds without one. So no DHCP server is needed, but **every
   copy needs its own MAC address**. That −100 means "no DHCP answer" is an inference.
2. **Discovery.** Each console announces itself by UPnP: SSDP messages to `239.255.255.250:1900`, joined with IGMP. The
   `SERVER` text, `Nintendo-GameCube/1.0 UPnP/1.0` followed by the maker and game code, picks out the same game. The
   `USN` field carries an ID built from the console's address.
3. **Hello.** The game then sends its own hello (type 0) straight to each console found, on **UDP port 1080**. It holds
   the video rate (50 or 60), a setting chosen in the LAN menu and the consoles already known. Both values must match.
4. **Order.** Players are sorted by IP address, so all consoles agree on who is player 1.

A small web server on TCP port 1900 serves the device description. No code was found that fetches it from another
console, so the game itself probably does not need it.

A console is identified by its IP address alone. Two copies behind the same address cannot both take part.

## The game's protocol

Every message is one UDP packet: a 2-byte length, a type byte and the data. The code allows for a text tag before the
type, but the tag is empty in the disc's data.

| Type | Meaning | Confidence |
| --- | --- | --- |
| 0 | Hello | high |
| 2 | "Send that frame again" | high |
| 3 | A 4-byte value from player 1, which the others copy. Answered with type 8. | medium |
| 4 | Unlocked items and progress, merged | medium |
| 5 | Controller input for one frame | high |
| 6, 8 | Ready, and its answer | medium |
| 7 | A console leaves | medium |
| 9 | Too many consoles | high |
| 10, 11 | Stop with an error | medium |

An input message is 11 bytes: frame number, a frame-rate value and 9 bytes for one controller. With two consoles, a
second controller adds 9 bytes, which allows two players on each. The frame number is a single byte.

The game's update (`0x800697C4`) sleeps until the receive thread (`0x801040F4`) has everyone's input for the current
frame. While waiting, the thread asks again after two fields. After **2.5 seconds**
it gives up on the console that is late, which leads to error 6. While loading a course, 3 seconds without everyone being
ready leads to error 5.

**Built-in check for drift:** during a race, input messages for one frame in 256 carry one byte per player from the game's own state. If a
console disagrees, all of them stop with error 9.

| Error | Message on screen |
| --- | --- |
| 5 | Disconnected, check cables |
| 6 | Lost connection with an opponent |
| 7 | More than 4 consoles |
| 8 | Address conflict |
| 9 | Network error |

Each of these restarts the console, so the runner's soft reset has to work as well.

## Ways to carry the packets

| | Adapter and a real network (TAP) | **Adapter and a UDP tunnel** | Replace the socket functions |
| --- | --- | --- | --- |
| Game code used | All | All | Without IP and ETH |
| Needs | A virtual network driver and administrator rights | One UDP port and a firewall prompt | Nothing extra |
| Wi-Fi | Bridging often fails | Works | Works |
| Real GameCubes, Dolphin | Could join, but would drift apart | No | Could join, but would drift apart |
| Work | Adapter, then a driver per system | Adapter, then a small relay | About 16 blocking functions plus address, link and thread behaviour |
| Main risk | Setup on the player's PC | Our own packet format | Subtle differences in waiting and errors |

The tunnel wins: it needs no setup, and the game's own code does the difficult part. Replacing the socket functions looks
shorter, but the game also reads the library's link state, addresses and errors, and discovery needs multicast.

## Recommended design

- **`src/game/net_adapter.c`**: the registers above, a receive ring, a send buffer and the interrupt. It hands over and
  takes whole Ethernet frames and knows nothing about sockets.
- **`src/game/net_link.c`**: moves frames between copies. Broadcast and multicast frames go to every peer, others to the
  peer that owns the MAC address. A host thread fills a queue, and the game's thread empties it at a fixed point in
  `exi_update`, so that guest memory is only touched by one thread.
- **Off by default.** `--lan` turns the adapter on. Without it the runner behaves exactly as now.
- **Finding PCs.** Start with `--lan ADDRESS` to name the other PC. Later, broadcast a small "I am here" packet on the
  home network, only while `--lan` is on.
- **MAC address.** Random per installation with Nintendo's prefix `00:09:BF`, stored beside the memory card. A second
  copy on the same PC needs another one.
- **Tunnel packet.** A magic number, a format version, a hash of the build and the frame. Different builds refuse each
  other with a clear message.

## Steps

| Step | Work | Test that it is done |
| --- | --- | --- |
| 1 | Adapter type, registers and MAC, link down | Headless: the IP and ETH banners appear and LAN Mode opens. Without `--lan`, the full trace is identical to today's. |
| 2 | Send, receive ring, interrupt, link up | Unit test without game code: drive the registers as the driver does, including a frame that wraps from page 15 to page 1, a full ring and a frame that is too long |
| 3 | A loopback link between two adapters in one process | Unit test: broadcast, multicast filter and direct frames arrive once, at the right adapter |
| 4 | UDP link between two processes on one PC | Headless with `--press`: both copies get different addresses and see each other in the LAN menu |
| 5 | A race with two copies | Both finish the same race, neither shows error 9, and the game state that decides the race is equal at the end |
| 6 | Bad networks: delay, loss and reordering added in the link | 1% loss and 5 ms delay: the race goes on. A copy that is stopped gives error 6 on the other. |
| 7 | Linux against Windows, then two PCs over cable and Wi-Fi | As step 5, with four copies as well |
| 8 | Finding PCs automatically, and a way to turn it on without the command line | Two PCs find each other with no address typed in |

Steps 1 to 3 need no second PC and no network access.

## Risks

- **Guest time against real time.** Time-outs count guest time. Headless runs go faster than real time, and the idle
  skip jumps ahead whenever the game waits, which is exactly what it does while waiting for a packet. With `--lan`, guest
  time has to be held to real time, or the two copies run in step with each other. Otherwise 2.5 guest seconds can
  pass in a moment and the game drops its opponent.
- **Drift.** Input-only play needs every copy to calculate the same results. The same build on two PCs should; Linux
  against Windows has to be proven, because compilers may round differently. A real GameCube or Dolphin will probably
  drift apart, since some of our floating-point helpers are approximations of the console's. The built-in check ends such a
  race but does not say where it went wrong.
- **Pace.** All copies run at the speed of the slowest. A PC that falls below full speed slows everyone down.
- **Delay.** The input for a frame has to arrive before that frame can start. A home network is quick enough. Over the
  internet every race would stutter, so that is not a goal.
- **An open port.** The game's network code dates from 2003 and was never meant for hostile traffic. Listen only with `--lan`, accept frames only from known peers, check the
  size before anything is copied, limit the queue and never forward guest traffic to the real network. That keeps web and
  other requests from the network away from the game's old TCP and HTTP code.
- **Reset.** Leaving LAN Mode by an error goes through a console restart. The runner now restarts the game for that, but it has
  not been tried from LAN Mode.

## Open questions

- What do message types 3 and 4 carry exactly, and which setting is in the hello?
- Does the driver wait for the challenge (cause `0x10`) in any situation?
- Does LAN Mode show each player a full screen, and does the renderer cope with those camera settings?
