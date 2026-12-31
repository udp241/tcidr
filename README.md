# tcidr

Live TCP port monitor for a whole IP range on Windows and Linux. Give it a subnet and a port and it keeps checking every host, showing which ones have the port open.

It's the TCP-only version of cidr. `cidr -p <port>` from [Multi-IP-Monitor](https://github.com/udp241/Multi-IP-Monitor) does the same scan if you want one tool for both.

## Usage

```
tcidr [range] [port] [-i seconds] [-t ms] [-a]
```

| Option | Description | Default |
|---|---|---|
| `range` | `192.168.1.0/24`, `10.0.0.1-10.0.0.50`, `10.0.0.1-50` or a single IP | asks for one |
| `port` | TCP port to scan, 1-65535 (`-p <port>` also works) | asks for one |
| `-i <sec>` | Seconds between checks of each host | `4` |
| `-t <ms>` | Timeout per check | `1000` |
| `-a` | Only show hosts with the port open | off |

With no arguments it asks for the range and port. Press ESC or q to stop.

```
tcidr 192.168.1.0/24 22
tcidr 10.0.0.0/24 -p 443
tcidr 10.0.0.1-50 3389 -a -i 2
```

```
  [*] Rhino's TCP Monitor v1.1 [*]
  10.0.0.0/24  |  254 hosts  |  TCP port 22  |  every 4s  |  ESC to quit
  Open: 3   Closed: 251   00:00:21

  [OPEN]    10.0.0.1          2ms    [CLOSED]  10.0.0.65        ----
  [CLOSED]  10.0.0.2          ----   [CLOSED]  10.0.0.66        ----
  [OPEN]    10.0.0.3          4ms    [OPEN]    10.0.0.67        1ms
  ...
```

Latency shows green under 50 ms, yellow under 150 ms, orange above that.

## Build

`make` on Linux, `mingw32-make` on Windows. Or by hand:

Linux:
```
gcc tcidr.c -o tcidr -O2 -s -pthread
```

MinGW:
```
windres tcidr.rc -O coff -o tcidr.res
gcc tcidr.c tcidr.res -o tcidr.exe -O2 -s -static -lws2_32
```

Visual Studio (x64 Native Tools Command Prompt):
```
rc tcidr.rc
cl /O2 tcidr.c tcidr.res /Fe:tcidr.exe
```

CMake:
```
cmake -B build
cmake --build build --config Release
```

Windows and Linux builds are on the [releases page](https://github.com/udp241/tcidr/releases).

discord.gg/icmp | t.me/ncahq
