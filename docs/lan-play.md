# LAN play

What the game's LAN Mode needs, for `GTEE01` revision 0, and how far it works. The findings come from reading the
translated code, from headless runs and from frames saved on Linux. Addresses are guest addresses. "High", "medium" and
"own name" mean the same as in [startup.md](startup.md#functions); function names are proposals.

## Result

- **With `--lan`, the game finds a broadband adapter and its LAN menu opens.** Two copies on one PC find each other,
  connect and reach the multiplayer set-up screen, exchanging controller input for every frame. They also
  start a race together: a headless run held both there for 34 guest seconds without a network error. Frames
  saved from one of the two show its own player on the full screen, the other rider, and "Please wait for player 2" when
  the other one pauses.
- Without `--lan` there is no adapter, and LAN Mode is refused as before.
- The adapter's driver, a complete TCP/IP library and the game's network code are all in `main.dol`. They run unchanged;
  only the adapter itself is ours.
- The game sends controller input, not positions. Every console waits for everyone's input before each game update, and
  random checks catch copies that have drifted apart.

## How to use it

Two copies on one PC, each with its own port, memory card and settings:

```sh
gtee01 --lan 127.0.0.1:10801 --card a.raw --settings a.bin --iso game.iso main.dol
gtee01 --lan-port 10801 --lan 127.0.0.1 --card b.raw --settings b.bin --iso game.iso main.dol
```

On two PCs (**not tried yet**) each names the other: `--lan 192.168.1.20`. Up to three addresses go in one list,
separated by commas. The port is UDP 10800 unless `--lan-port` says otherwise. Then choose LAN in the main menu, the number
of consoles, and Yes. Finding each other takes about half a minute, because the game first waits for a DHCP server.

`GAME_LOG_NET=1` prints every frame that is sent or received.

## How the game finds the adapter

| Address | Name | Confidence | What it does |
| --- | --- | --- | --- |
| `0x80097830` | `game_boot` | own name | At `0x80097C50`, asks EXI channel 0, device 2 for its type. Starts the network only for `0x04020200`, the broadband adapter. |
| `0x800EEBF0` | `main_menu_choose` | own name | At `0x800EEFC8`, asks again when LAN Mode (menu entry 5) is picked. Any other type leads to the refusal. |
| `0x8013D0EC` | `EXIGetType` | medium | Used by both checks |
| `0x8010584C` | `net_boot` | own name | Starts the socket library, the UPnP threads and the device description |

Without an adapter, a 32-second headless run that picked LAN Mode never printed the network libraries' version banners
and did not enter `net_boot`. With one, both banners appear at boot and the menu entry leads to screen 10 (`menu_lan`).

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
installs its handler there (`0x80177C2C`, handler `0x801764B8`).

A transfer starts with a command: 2 bytes for the adapter's EXI registers (`0x4000` set means write), 4 bytes for the
network chip's registers and memory (`0x80000000`, plus `0x40000000` for a write). The register number is in bits 8 and
up. Multi-byte chip registers are little-endian.

| Where | Register | How the driver uses it |
| --- | --- | --- |
| EXI | `0x00` | Type, `0x04020200` |
| EXI | `0x01`, `0x04`, `0x05` | Reads the revision; writes a device ID and a start byte |
| EXI | `0x02` | Interrupt mask. `0xF8` when ready, 0 inside the handler |
| EXI | `0x03` | Interrupt cause, cleared by writing the bit back. `0x80` means "look at the chip", and so does a value without any of the upper five bits. `0x40` and `0x20` are only cleared; `0x10` and `0x08` have their own branches |
| EXI | `0x08`, `0x09` | Challenge and answer, only after cause `0x10` |
| EXI | `0x0B` | Status byte, only after cause `0x08` |
| Chip | `0x00` | Reset (1, then 0), start receiving (8), send |
| Chip | `0x01` | Receive filter. The driver clears bits 0 and 1 and sets bit 4 when it starts receiving, and sets bit 2 when asked for the broadcast address. Multicast is left to the hash below. Our model accepts broadcast with either bit. |
| Chip | `0x08`, `0x09` | Interrupt mask and cause (2 = received, 4 = sent) |
| Chip | `0x0A`, `0x1A` | First and last page of the receive ring: 1 and 15, 256 bytes each |
| Chip | `0x16`, `0x18` | Write page (chip) and read page (game) |
| Chip | `0x20` to `0x25` | MAC address, read at start |
| Chip | `0x26` to `0x2D` | Multicast hash, 64 bits; the index is the top 6 bits of the Ethernet CRC |
| Chip | `0x31` | Link state: up when bit 0 or 1 is set |
| Chip | `0x48` | Send FIFO. Whole 32-byte blocks go by DMA, the rest by immediate writes |

Received frames sit in the ring behind a 4-byte header: 12 bits next page, 12 bits length, 8 bits status, little-endian.
The driver copies that many bytes **after** the header, so the length does not count the header. We count the frame's
4-byte Ethernet checksum in it, as such chips usually do (an inference; the game accepts it). The driver reads them by
DMA, in two parts when a frame wraps from page 15 to page 1. Frames shorter than 60 bytes are padded by the driver
before sending.

The game works without cause `0x10`, the challenge, and without `0x08`. `src/game/net_adapter.c` was written from the
driver's code alone; no other emulator's code was used, and the chip's data sheet was not available.

## How consoles find each other

1. **Address.** The game asks for DHCP. If that fails with error −100, it picks a random 169.254.x.x address, seeded
   from its MAC address, and tries DHCP again after 80 seconds without one. So no DHCP server is needed, but **every
   copy needs its own MAC address**. Seen in a run: three DHCP requests, then ARP probes, then a 169.254 address.
2. **Discovery.** Each console announces itself by UPnP: SSDP messages to `239.255.255.250:1900`, joined with IGMP. The
   `SERVER` text, `Nintendo-GameCube/1.0 UPnP/1.0` followed by the maker and game code, picks out the same game. The
   `USN` field carries an ID built from the console's address.
3. **Hello.** The game then sends its own hello (type 0) straight to each console found, on **UDP port 1080**. It holds
  the video rate (50 or 60), a setting chosen in the LAN menu (probably the number of consoles, the only choice there)
  and the consoles already known. Both values must match.
4. **Order.** Players are sorted by IP address, so all consoles agree on who is player 1.

A small web server on TCP port 1900 serves the device description. No code was found that fetches it from another
console, so the game itself probably does not need it.

A console is identified by its IP address alone. Two copies behind the same address cannot both take part.

## Presses for a test

`--press "8:START 12:START 16:A 18:A 20.3:SDOWN 21:SDOWN 21.7:SRIGHT 24:A 28:A 31:A 34:A"` on both copies, with fresh memory
cards, leads to "Connecting via LAN". They are connected after about 72 guest seconds. Pressing Start and A in turn
every few seconds from then until about 130 seconds goes through the player, board and course screens (screens 5 and 3)
into the race, which began at 101 seconds.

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

**Built-in check for drift:** during a race, input messages for one frame in 256 carry one byte per player from the
game's own state. If a console disagrees, all of them stop with error 9.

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

## Design

- **`src/game/net_adapter.c`**: the registers above, the receive ring, the send buffer and the interrupt line. It hands
  over and takes whole Ethernet frames and knows nothing about sockets. When the ring is full, frames wait outside.
- **`src/game/exi.c`**: connects the adapter to the bus and delivers frames from `exi_update`, about 4,000 times per guest
  second. Everything happens on the game's thread, so no second thread is needed.
- **`src/game/net_link.c`**: carries the frames in UDP packets. Every frame goes to every copy, and each adapter picks
  out its own, as on an old Ethernet hub. It also holds the game to real time, because the game's time-outs count guest
  time.
- **Off by default.** Only `--lan` opens a port. If all addresses are on this PC, the port cannot be reached from outside.
  Addresses outside the private ranges (RFC 1918, RFC 3927) are refused.
- **Packets are not trusted.** Only the named addresses and ports count; the mark and the size are checked before
  anything is copied, and at most 32 frames are taken at a time. Guest traffic never goes to the real network.
- **MAC address.** Nintendo's prefix `00:09:BF` and three random bytes, new at every start.
- **Tunnel packet.** The 7 letters `1080LAN`, a format version byte (1) and the frame.

`tests/net_adapter_test.c` drives the registers as the driver does: every frame size, wrapping from page 15 to page 1, a
full ring, wrong sizes, nonsense in the ring registers, interrupts while masked, the multicast hash, and two UDP links.

## Steps

| Step | Work | State |
| --- | --- | --- |
| 1 | Adapter type, registers and MAC | Done. The adapter is found and LAN Mode opens. Without `--lan`, a 55-second run with a race has the same full trace, sound, RAM and memory card as a build without the adapter. |
| 2 | Send, receive ring, interrupt, link up | Done, with unit tests |
| 3 | Two adapters in one process | Done, with unit tests |
| 4 | UDP link between two processes on one PC | Done: different addresses, both connect and reach the multiplayer set-up |
| 5 | A race with two copies | Started: both copies load the course and stay in the race for 34 guest seconds, with pauses because the test kept pressing Start. Open: finish it, and compare the state that decides it. |
| 6 | Bad networks: delay, loss and reordering added in the link | Open. 1% loss and 5 ms delay: the race should go on. A copy that is stopped should give error 6 on the other. |
| 7 | Linux against Windows, then two PCs over cable and Wi-Fi | Open. The Windows build compiles but has not been run. Four copies are untested as well. |
| 8 | Refuse a copy built from other code, with a clear message | Open. The packet has room for it through its version byte. |
| 9 | Finding PCs automatically, and a way to turn it on without the command line | Open |

## Risks

- **Guest time against real time.** Time-outs count guest time, and the idle skip jumps ahead whenever the game waits for a
  packet. `--lan` therefore holds guest time to real time, also without a window. A copy that falls more than 0.1 seconds
  behind does not catch up.
- **Drift.** Input-only play needs every copy to calculate the same results. The same build on two PCs should; Linux
  against Windows has to be proven, because compilers may round differently. A real GameCube or Dolphin will probably
  drift apart, since some of our floating-point helpers are approximations of the console's. The built-in check ends such a
  race but does not say where it went wrong.
- **Pace.** All copies run at the speed of the slowest. A PC that falls below full speed slows everyone down.
- **Delay.** The input for a frame has to arrive before that frame can start. A home network is quick enough. Over the
  internet every race would stutter, so that is not a goal.
- **An open port.** The game's network code dates from 2003 and was never meant for hostile traffic. The rules under
  "Design" keep requests from the network away from its old TCP and HTTP code, but a PC named with `--lan` is trusted,
  and UDP sender addresses can be forged on a local network.
- **Reset.** The adapter is reset with the console. Leaving LAN Mode by an error goes through a console restart. The
  runner now restarts the game for that, but it has not been tried from LAN Mode.

## Open questions

- What do message types 3 and 4 carry exactly, and is the number of consoles really the setting in the hello?
- What does the screen look like with two players on one console?
