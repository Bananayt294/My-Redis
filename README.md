# MyRedis

A Redis-like server built from scratch in C++20.

MyRedis is a learning project focused on understanding how network servers work internally. It implements a TCP server with non-blocking I/O, Linux `epoll` for handling multiple clients, and RESP2 parsing for communicating with Redis clients.

The goal is to build a functional, lightweight Redis-compatible key-value server while exploring networking, concurrency, protocol design, and memory management in C++.

## Features

### Networking
- TCP server using Linux sockets.
- Non-blocking socket I/O using `fcntl()` and `O_NONBLOCK`.
- Event-driven client handling using `epoll`.
- Supports multiple simultaneous client connections without creating a separate thread for each client.
- Handles partial reads and writes.
- Per-client input and output buffering.
- Uses `EPOLLIN` and conditionally enables `EPOLLOUT` when responses are waiting to be sent.

### RESP Protocol
- Implements a basic RESP2 parser.
- Parses arrays containing bulk strings.
- Handles incomplete messages caused by partial TCP reads.
- Supports multiple commands received in a single buffer.
- Constructs RESP-formatted responses.

### Supported Commands

| Command | Description | Status |
|---|---|---|
| `PING` | Checks whether the server is responding. | Implemented |
| `ECHO` | Returns the supplied message. | Implemented |
| `SET` | Stores a key-value pair in memory. | Implemented |
| `GET` | Retrieves the value associated with a key. | Planned |
| `DEL` | Deletes a key. | Planned |

### Storage
- Uses `std::unordered_map<std::string, std::string>` for in-memory key-value storage.
- The database is shared between connected clients.
- Data remains available across client disconnections while the server is running.

**Note:** Data is currently stored only in memory. Restarting the server clears the database.

## Architecture

The server is divided into several logical components:

```text
                    Redis Clients
                          |
                          |
                    TCP Connection
                          |
                          v
                +-------------------+
                |   Networking     |
                | Sockets + epoll  |
                +-------------------+
                          |
                          v
                +-------------------+
                |   Client State   |
                | Input / Output   |
                | Buffers          |
                +-------------------+
                          |
                          v
                +-------------------+
                |    RESP Parser   |
                | Request Parsing  |
                +-------------------+
                          |
                          v
                +-------------------+
                | Command Dispatcher|
                | PING / ECHO / SET |
                +-------------------+
                          |
                          v
                +-------------------+
                | In-Memory Database|
                | unordered_map    |
                +-------------------+
                          |
                          v
                    RESP Response
                          |
                          v
                    TCP Client
```

### Networking and Event Loop

The server uses Linux TCP sockets to accept incoming connections.

Instead of blocking while waiting for individual clients, it uses non-blocking sockets and `epoll` to monitor multiple file descriptors.

The main event loop uses `epoll_wait()` to identify sockets ready for reading or writing.

Each connected client has its own `ClientState`:

- `input_buffer`: Stores received bytes until complete requests can be parsed.
- `output_buffer`: Stores responses waiting to be sent.
- `output_offset`: Tracks how much of the pending response has already been transmitted.

This allows the server to handle incomplete messages and partial writes without losing data.

### RESP Parsing

The server uses RESP2 (REdis Serialization Protocol) to communicate with Redis clients.

For example, a `PING` request is represented as:

```text
*1\r\n
$4\r\n
PING\r\n
```

The parser is separated into reusable functions:

- `find_crlf()`: Locates CRLF delimiters.
- `parse_array_header()`: Reads the number of elements in a RESP array.
- `parse_bulk_string()`: Extracts a bulk string.
- `parse_command()`: Combines the parsing functions to extract an entire command into a `std::vector<std::string>`.

The parser distinguishes between complete, incomplete, and invalid requests, which is important when dealing with non-blocking network I/O.

### Command Execution and Storage

After a request is parsed, the command dispatcher determines which operation to execute.

The database is maintained in a shared `ServerState` structure using:

```cpp
std::unordered_map<std::string, std::string>
```

This allows clients to access the same in-memory key-value store.

## Requirements

- Linux (Ubuntu recommended).
- C++20-compatible compiler (G++).
- `redis-cli` for testing.

The project can also be developed and run using Ubuntu on WSL2.

## Building

Clone the repository:

```bash
git clone <repository-url>
cd myredis
```

Navigate to the source directory:

```bash
cd src
```

Compile the server:

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g epoll-server.cpp resp.cpp -o redis_server
```

## Running

Start the server:

```bash
./redis_server
```

The server currently listens on:

```text
127.0.0.1:1234
```

Keep this terminal running.

## Testing with redis-cli

Install Redis CLI tools on Ubuntu if they are not already installed:

```bash
sudo apt update
sudo apt install redis-tools
```

Open another terminal and connect to the server.

### PING

```bash
redis-cli -h 127.0.0.1 -p 1234 PING
```

Expected output:

```text
PONG
```

### ECHO

```bash
redis-cli -h 127.0.0.1 -p 1234 ECHO "Hello World"
```

Expected output:

```text
Hello World
```

### SET

```bash
redis-cli -h 127.0.0.1 -p 1234 SET name Banana
```

Expected output:

```text
OK
```

The key-value pair is now stored in the server's in-memory database.

### Unknown Commands

```bash
redis-cli -h 127.0.0.1 -p 1234 UNKNOWN
```

Expected output:

```text
ERR unknown command
```

## Project Structure

```text
myredis/
│
├── src/
│   ├── epoll-server.cpp
│   ├── resp.cpp
│   ├── resp.hpp
│   └── resp_test.cpp
│
└── README.md
```

| File | Responsibility |
|---|---|
| `epoll-server.cpp` | TCP networking, event loop, client management, command execution and database storage. |
| `resp.hpp` | RESP parser declarations and parsing status definitions. |
| `resp.cpp` | RESP parsing implementation. |
| `resp_test.cpp` | Standalone tests for the RESP parser. |

## Current Limitations

This is an actively developed learning project, not a complete Redis implementation.

Currently, it does not support:

- Persistent storage (RDB or AOF).
- Key expiration and TTL.
- Data structures beyond basic string key-value pairs.
- Transactions and Pub/Sub.
- Authentication or encryption.
- Replication or clustering.
- The complete RESP2 protocol or RESP3.

The current parser supports command requests encoded as arrays of bulk strings. Additional RESP types and protocol validation will be implemented as development continues.

## Roadmap

- [x] TCP server and socket communication.
- [x] Non-blocking socket I/O.
- [x] Multiple-client handling with `epoll`.
- [x] Per-client state and input/output buffering.
- [x] RESP2 array and bulk-string request parsing.
- [x] RESP-formatted responses.
- [x] `PING` command.
- [x] `ECHO` command.
- [x] `SET` command.
- [ ] `GET` command.
- [ ] `DEL` and `EXISTS` commands.
- [ ] Separate networking, protocol, command, and database modules.
- [ ] Key expiration and TTL.
- [ ] Persistent storage.
- [ ] Additional Redis-compatible commands.
- [ ] More comprehensive protocol and networking tests.

## Motivation

This project is being developed to understand the internals of Redis-like systems rather than relying on existing server frameworks.

The main areas of learning include:

- Linux socket programming.
- TCP and network protocols.
- Non-blocking I/O and event-driven concurrency.
- `epoll` and file descriptor management.
- Binary and text protocol parsing.
- Efficient C++ data structures.
- Designing modular server architecture.

The long-term goal is to develop a deeper understanding of how high-performance network servers and in-memory databases work internally.

---

**MyRedis — Built from scratch in C++20.**
