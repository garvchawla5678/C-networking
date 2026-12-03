# C-Networking

Two network programs written from scratch in C over raw BSD sockets — no
networking libraries, just `socket()`, `bind()`, `sendto()`/`recvfrom()`,
`connect()`, and `recv()`/`send()`.

1. **`tempest`** — a minimal HTTP/1.1 client that fetches the weather for a city
   from [wttr.in](https://wttr.in), parsing status lines, headers, chunked
   transfer encoding, and `Content-Length` bodies by hand.
2. **`mastermind`** — a LAN multiplayer [Mastermind](https://en.wikipedia.org/wiki/Mastermind_(board_game))
   game: peers discover each other with UDP broadcasts, then play over TCP or
   over a hand-rolled **reliable-UDP** protocol with sequencing, ACKs, and
   retransmission.

Linux (or WSL). No external dependencies beyond the C standard library and the
POSIX sockets API.

---

## Quick start (cloning and running)

```bash
git clone https://github.com/garvchawla5678/C-networking.git
cd C-networking/networking
make all        # builds tempest/tempest and mastermind/mastermind
```

Requirements: a Linux environment (native or **WSL**), `gcc`, and `make`.

```bash
sudo apt update && sudo apt install build-essential
```

`make clean` removes the binaries and object files.

---

## Project structure

```text
C-networking/
├── readme.md
└── networking/
    ├── Makefile              builds both programs
    ├── tempest/              HTTP/1.1 weather client
    │   ├── main.c            entry point, argument parsing
    │   ├── url.h/.c          URL percent-encoding
    │   ├── socket.h/.c       TCP connection handling
    │   └── http.h/.c         HTTP/1.1 request building + response parsing
    └── mastermind/           LAN multiplayer Mastermind
        ├── main.c            event loop, game flow
        ├── protocol.h        message types, packet structures, constants
        ├── discovery.h/.c    UDP broadcast player discovery
        ├── player_list.h/.c  tracking discovered peers, stale-entry removal
        ├── tcp.h/.c          TCP connection + message exchange
        ├── reliable_udp.h/.c reliable-UDP game mode
        ├── game.h/.c         Mastermind logic + feedback calculation
        ├── logger.h/.c       event logging to log.txt
        ├── Dockerfile        containerised build
        └── compose.yaml      multi-peer demo with Docker Compose
```

---

## tempest — HTTP/1.1 weather client

```bash
./tempest/tempest <city>
./tempest/tempest <city> --raw      # print the raw HTTP response body
./tempest/tempest "New York"        # quote multi-word city names
```

**How it works.** It opens a TCP connection to `wttr.in:80`, percent-encodes the
city into a request path, writes a hand-built `GET` request, then parses the
response: the status line, the headers, and the body. If the response carries
`Transfer-Encoding: chunked`, the hex chunk sizes are parsed and the chunks are
reassembled into the full body; otherwise `Content-Length` determines the body
size.

| Module | Responsibility |
|--------|----------------|
| `main.c` | Entry point, argument parsing, orchestrating the request |
| `url.h/.c` | URL percent-encoding |
| `socket.h/.c` | TCP connection handling |
| `http.h/.c` | HTTP/1.1 request building and response parsing (status line, headers, chunked decoding) |

Assumptions: `wttr.in` always responds with either a `Content-Length` header or
`Transfer-Encoding: chunked`; the request timeout is 10 s.

---

## mastermind — LAN multiplayer Mastermind

```bash
./mastermind/mastermind                   # TCP game mode
./mastermind/mastermind --cost-cutting    # play over reliable-UDP
./mastermind/mastermind --log             # log events to log.txt
```

Run two or more instances on the same LAN; each broadcasts its presence, finds
the others, and can challenge a discovered peer to a game.

### Discovery

Every peer broadcasts a 38-byte packet on UDP port `9999` every 2 seconds:

```text
[ 4 bytes ] magic            PROTOCOL_MAGIC = 0x4D415354 ("MAST")
[32 bytes ] player name      null-padded, MAX_NAME_LEN = 32
[ 2 bytes ] TCP game port
```

The peer's IP address is **not** in the payload — it's taken from the
`recvfrom()` source address. Up to `MAX_PLAYERS = 16` peers are tracked, and
stale entries (peers that stop broadcasting) are aged out.

### Protocol verbs

Message types are the `mssg_type_t` enum in `protocol.h`:

| Verb | Value | When sent |
|------|-------|-----------|
| `MSG_DISCOVERY` | 0 | Broadcast every 2 s on UDP :9999 |
| `MSG_CHALLENGE` | 1 | Initiate a challenge (TCP) |
| `MSG_ACCEPT` / `MSG_REJECT` | 2 / 3 | Respond to a challenge |
| `MSG_GUESS` | 4 | Codebreaker's 5-digit guess |
| `MSG_FEEDBACK` | 5 | Setter's response (5 chars `x`/`o`/`-`) |
| `MSG_GAME_OVER` | 6 | End of game, reveals the master sequence |
| `MSG_DISCONNECT` | 7 | Leave the game |
| `MSG_CHUNK` / `MSG_ACK` | 8 / 9 | Reliable-UDP data chunk + acknowledgement |
| `MSG_RUDP_CHALLENGE/ACCEPT/REJECT` | 10–12 | Challenge handshake over UDP |
| `MSG_HEARTBEAT` | 13 | Keep-alive (UDP mode) |

### Reliable transfer over UDP (`--cost-cutting`)

When a game runs over UDP, each message is split into fixed-size chunks and
delivered reliably. Each chunk packet (`CHUNK_PACKET_SIZE`):

```text
[ 4 bytes ] magic            PROTOCOL_MAGIC
[ 1 byte  ] msg_type         MSG_CHUNK
[ 4 bytes ] seq_num          0 .. total_chunks-1
[ 4 bytes ] total_chunks     chunks that make up this message
[ 1 byte  ] payload_type     the original verb
[ 2 bytes ] data_len         bytes in this chunk (<= 64)
[64 bytes ] data             DATA_CHUNK_SIZE = 64
```

- **Sequencing:** chunks are numbered `0 .. total_chunks-1`, and every chunk
  carries `total_chunks` so the receiver knows how many to expect.
- **ACK / retransmit:** the receiver ACKs each chunk by `seq_num`; the sender
  retransmits any chunk not ACKed within `ACK_TIMEOUT_MS = 100` ms and gives up
  after `MAX_RETRIES = 5` attempts.

### Disconnection handling

- **TCP:** detected when `recv()` returns `0` (peer closed) or `-1` (error).
- **UDP:** detected when no heartbeat arrives within the heartbeat window, or
  when a send fails after `MAX_RETRIES` retransmits.

### Running peers in Docker

The `mastermind/` directory ships a `Dockerfile` and `compose.yaml` to spin up
several containerised peers on one host for testing discovery and gameplay:

```bash
cd networking/mastermind
docker compose up --build
```

Assumptions: peers are on the same LAN and can receive `255.255.255.255`
broadcasts; the discovery UDP port `9999` is free to bind.

---

## Notes

- Both programs are POSIX / Linux only (they use BSD sockets and POSIX APIs).
- The `networking/Makefile` builds both programs; each subdirectory also has its
  own `Makefile`.
- Build artifacts (`*.o`, the `tempest` and `mastermind` binaries, `log.txt`)
  are git-ignored.
