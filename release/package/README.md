# MyRedis

**A Redis-inspired, in-memory key-value database server built from scratch in C++20.**

MyRedis is a systems-programming project focused on understanding how network servers and in-memory databases work internally. It implements a non-blocking TCP server using Linux sockets and `epoll`, a RESP2 command parser, and a modular database architecture.

The project explores low-level networking, event-driven I/O, protocol design, database operations, buffer management, and Linux system programming without relying on an existing server framework.

MyRedis is designed as a learning-oriented implementation of a Redis-like server. It currently supports a subset of Redis commands and RESP2 functionality.

## Features

### Networking and Event Loop

- TCP server implemented using Linux sockets.
- Non-blocking socket I/O using `fcntl()` and `O_NONBLOCK`.
- Event-driven connection handling using Linux `epoll`.
- Handles multiple simultaneous client connections in a single-threaded event loop.
- Handles partial socket reads and writes.
- Per-client input and output buffering.
- Conditional `EPOLLOUT` registration when responses are waiting to be transmitted.
- Client-side backpressure handling using high and low watermarks.
- Input and output buffer size limits.
- Connection cleanup and socket error handling.

### RESP Protocol

- Implements a subset of the RESP2 protocol.
- Parses arrays containing bulk strings.
- Handles incomplete messages caused by partial TCP reads.
- Supports multiple commands received in a single buffer.
- Distinguishes between complete, incomplete, and invalid requests.
- Generates RESP-formatted responses, including simple strings, bulk strings, integers, and errors.

### Supported Commands

| Command | Description | Status |
|---|---|---|
| `PING` | Checks whether the server is responding. | Implemented |
| `ECHO` | Returns the supplied message. | Implemented |
| `SET` | Stores a key-value pair in memory. | Implemented |
| `GET` | Retrieves the value associated with a key. | Implemented |
| `DEL` | Deletes one or more keys. | Implemented |
| `INCR` | Increments an integer stored at a key. | Implemented |
| `DECR` | Decrements an integer stored at a key. | Implemented |

Command names are case-insensitive.

### Database

- In-memory key-value storage using `std::unordered_map<std::string, std::string>`.
- Shared database accessible by all connected clients.
- Key insertion, retrieval, overwriting, and deletion.
- Integer increment and decrement operations.
- Signed 64-bit integer parsing.
- Integer overflow and underflow protection.
- Validation of invalid and non-integer values.
- Failed arithmetic operations preserve the original stored value.

### Server Reliability

- Graceful shutdown using Linux `signalfd`.
- Handles `SIGINT` and `SIGTERM`.
- Integrates signal notifications into the existing `epoll` event loop.
- Cleans up client sockets, server sockets, and event descriptors.
- Restores the previous signal mask during shutdown.

**Storage note:** MyRedis currently stores data only in memory. Data survives client disconnections but is lost when the server process terminates.

## Architecture

MyRedis is divided into separate components, each responsible for a specific part of the request-processing pipeline.

```text
                         Redis Clients
                              |
                              |
                         TCP Connection
                              |
                              v
                    +-------------------+
                    |      Server       |
                    |                   |
                    | Sockets + epoll   |
                    | Client Management |
                    +-------------------+
                              |
                              v
                    +-------------------+
                    |    RESP Parser    |
                    |                   |
                    | Request Parsing  |
                    +-------------------+
                              |
                              v
                    +-------------------+
                    | Command Dispatcher|
                    |                   |
                    | PING / ECHO       |
                    | SET / GET / DEL   |
                    | INCR / DECR       |
                    +-------------------+
                              |
                              v
                    +-------------------+
                    |      Database     |
                    |                   |
                    | unordered_map     |
                    | Key-Value Storage |
                    +-------------------+
                              |
                              v
                       RESP Response
                              |
                              v
                       TCP Connection
                              |
                              v
                         Redis Client
```

### Networking and Event Loop

The `Server` component manages TCP connections and client communication.

It creates a non-blocking listening socket and registers it with an `epoll` instance. The event loop uses `epoll_wait()` to identify file descriptors ready for reading or writing.

Instead of creating a separate thread for every client, the server processes connections through a single event loop.

Each connected client maintains its own `ClientState`:

- `input_buffer`: Stores received bytes until complete requests can be parsed.
- `output_buffer`: Stores responses waiting to be transmitted.
- `output_offset`: Tracks how much of the pending response has already been sent.
- `readPaused`: Tracks whether reading has been paused because of output backpressure.

This allows the server to handle partial reads, partial writes, multiple commands in a single read, and clients that consume responses slowly.

### RESP Parsing

The server communicates with Redis clients using a subset of RESP2 (REdis Serialization Protocol).

For example, a `PING` request is encoded as:

```text
*1\r\n
$4\r\n
PING\r\n
```

The parser is implemented separately in `resp.cpp` and `resp.hpp`.

Its main parsing functions include:

- `find_crlf()`: Locates CRLF delimiters.
- `parse_array_header()`: Reads the number of elements in a RESP array.
- `parse_bulk_string()`: Extracts a bulk string.
- `parse_command()`: Combines the parsing functions to extract a complete command into a `std::vector<std::string>`.

The parser distinguishes between complete, incomplete, and invalid requests, which is essential when working with non-blocking TCP connections.

### Command Dispatcher

The dispatcher receives parsed command arguments and determines which operation should be executed.

It validates argument counts, invokes the appropriate database methods, and constructs the corresponding RESP response.

Database operations are kept separate from command parsing and networking.

### Database

The database is implemented as an independent component using:

```cpp
std::unordered_map<std::string, std::string>
```

It provides methods for inserting, retrieving, deleting, incrementing, and decrementing values.

The `INCR` and `DECR` operations parse stored strings as signed 64-bit integers and check their boundaries before modifying the database.

## Requirements

MyRedis currently requires:

- Linux (Ubuntu recommended).
- A C++20-compatible compiler (G++).
- Linux system calls and headers for sockets, `epoll`, and `signalfd`.
- `redis-cli` for connecting and testing.
- Python 3 for the optional stress test.

The project can also be built and run using Ubuntu on WSL2.

## Getting Started

There are two ways to run MyRedis: compile it from source or use a precompiled Linux release.

### Option 1: Build from Source

**1. Install the dependencies**

On Ubuntu:

```bash
sudo apt update
sudo apt install g++ redis-tools git
```

**2. Clone the repository**

```bash
git clone https://github.com/Bananayt294/My-Redis.git myredis
```

**3. Navigate to the source directory**

```bash
cd myredis/src
```

**4. Compile the server**

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic \
    server.cpp main.cpp resp.cpp database.cpp dispatcher.cpp \
    -o redis_server
```

**5. Start MyRedis**

```bash
./redis_server
```

You should see:

```text
MyRedis listening on port 1234
```

The server listens on:

```text
127.0.0.1:1234
```

Keep this terminal running.

### Option 2: Download a Precompiled Release

Precompiled Linux x86_64 binaries are available on the GitHub Releases page:

https://github.com/Bananayt294/My-Redis/releases

Download the Linux x86_64 archive and extract it:

```bash
tar -xzf MyRedis-V-2.0-linux-x86_64.tar.gz
```

Navigate into the extracted directory:

```bash
cd myredis-linux-x86_64
```

Start the server:

```bash
./redis_server
```

The server will listen on `127.0.0.1:1234`.

The precompiled executable is intended for compatible Linux x86_64 environments.

## Connecting with Redis CLI

MyRedis uses the Redis Serialization Protocol, so you can interact with it using the standard `redis-cli` client.

**1. Keep the MyRedis server running in your first terminal.**

**2. Open a second terminal.**

**3. Connect to MyRedis:**

```bash
redis-cli -h 127.0.0.1 -p 1234
```

You should see an interactive prompt:

```text
127.0.0.1:1234>
```

You are now connected to your MyRedis server.

### Trying the Commands

The following examples demonstrate the currently implemented commands.

#### PING

Check whether the server is responding:

```redis
PING
```

Expected response:

```text
PONG
```

You can also supply a message:

```redis
PING hello
```

Expected response:

```text
"hello"
```

#### ECHO

Return a message:

```redis
ECHO "Hello from MyRedis"
```

Expected response:

```text
"Hello from MyRedis"
```

#### SET

Store a key-value pair:

```redis
SET username Akash
```

Expected response:

```text
OK
```

#### GET

Retrieve a stored value:

```redis
GET username
```

Expected response:

```text
"Akash"
```

Trying to retrieve a nonexistent key:

```redis
GET nonexistent
```

Expected response:

```text
(nil)
```

#### Overwriting Existing Values

Existing keys can be overwritten using `SET`:

```redis
SET username Banana
GET username
```

Expected response:

```text
OK
"Banana"
```

#### DEL

Delete a key:

```redis
DEL username
```

Expected response:

```text
(integer) 1
```

Retrieving the deleted key:

```redis
GET username
```

Expected response:

```text
(nil)
```

You can also delete multiple keys:

```redis
SET key1 value1
SET key2 value2
DEL key1 key2
```

Expected response:

```text
OK
OK
(integer) 2
```

#### INCR

Increment an integer value:

```redis
SET requests 10
INCR requests
```

Expected response:

```text
OK
(integer) 11
```

Retrieve the updated value:

```redis
GET requests
```

Expected response:

```text
"11"
```

If the key doesn't exist, `INCR` creates it with the value `1`:

```redis
INCR new_counter
```

Expected response:

```text
(integer) 1
```

#### DECR

Decrement an integer value:

```redis
SET requests 10
DECR requests
```

Expected response:

```text
OK
(integer) 9
```

If the key doesn't exist, `DECR` creates it with the value `-1`:

```redis
DECR new_counter
```

Expected response:

```text
(integer) -1
```

#### Error Handling

MyRedis validates integer values before performing arithmetic operations.

For example:

```redis
SET score hello
INCR score
```

Expected response:

```text
OK
(error) ERR value is not an integer or out of range
```

The original value remains unchanged.

Integer overflow and underflow are also detected.

#### Unknown Commands

Try an unsupported command:

```redis
UNKNOWN
```

Expected response:

```text
(error) ERR unknown command
```

### Running Commands Without Interactive Mode

You can also execute individual commands directly from your terminal:

```bash
redis-cli -h 127.0.0.1 -p 1234 PING
redis-cli -h 127.0.0.1 -p 1234 SET name Banana
redis-cli -h 127.0.0.1 -p 1234 GET name
redis-cli -h 127.0.0.1 -p 1234 INCR counter
```

This is useful for shell scripts and automated testing.

## Shutting Down MyRedis

MyRedis supports graceful shutdown using Linux `signalfd`.

To stop the server, press:

```text
Ctrl + C
```

The server handles `SIGINT`, exits its event loop, and releases its resources.

It also supports termination through `SIGTERM`:

```bash
kill -TERM <PID>
```

Replace `<PID>` with the process ID of the running MyRedis server.

## Testing

MyRedis contains standalone tests for its main components.

Tests can be compiled independently from the `src` directory.

### Database Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    database.cpp database-test.cpp \
    -o database_test

./database_test
```

### Dispatcher Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    dispatcher.cpp database.cpp dispatcher-test.cpp \
    -o dispatcher_test

./dispatcher_test
```

### RESP Parser Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    resp.cpp resp_test.cpp \
    -o resp_test

./resp_test
```

### Networking Stress Test

An optional Python stress test is provided to exercise multiple simultaneous clients and output backpressure.

Start MyRedis in one terminal, then run the stress test from the source directory in another:

```bash
python3 -u stress_test.py --commands 500000
```

The test exercises concurrent client activity and verifies that a client with a large amount of pending output does not prevent another client from receiving a response.

## Project Structure

```text
myredis/
│
├── src/
│   ├── main.cpp
│   ├── server.hpp
│   ├── server.cpp
│   │
│   ├── resp.hpp
│   ├── resp.cpp
│   ├── resp_test.cpp
│   │
│   ├── database.hpp
│   ├── database.cpp
│   ├── database-test.cpp
│   │
│   ├── dispatcher.hpp
│   ├── dispatcher.cpp
│   ├── dispatcher-test.cpp
│   │
│   └── stress_test.py
│
├── README.md
└── .gitignore
```

| File | Responsibility |
|---|---|
| `main.cpp` | Application entry point. Creates, starts, and runs the server. |
| `server.hpp` | Server class declarations, client state, and server configuration. |
| `server.cpp` | TCP networking, `epoll` event loop, client management, signal handling, and connection lifecycle. |
| `resp.hpp` | RESP parser declarations and parsing status definitions. |
| `resp.cpp` | RESP request parsing implementation. |
| `resp_test.cpp` | Standalone tests for RESP parsing. |
| `database.hpp` | Database interface and integer-operation result types. |
| `database.cpp` | In-memory key-value storage and database operations. |
| `database-test.cpp` | Tests for database functionality. |
| `dispatcher.hpp` | Command dispatcher interface. |
| `dispatcher.cpp` | Command recognition, argument validation, database interaction, and RESP response generation. |
| `dispatcher-test.cpp` | Tests for command execution and response formatting. |
| `stress_test.py` | Networking and backpressure stress testing. |

## Current Limitations

MyRedis is an actively developed learning project, not a complete Redis implementation or a drop-in replacement for Redis.

Current limitations include:

- No persistent storage (RDB or AOF).
- Only string-based key-value storage is supported.
- No key expiration or TTL.
- No lists, hashes, sets, or sorted sets.
- No transactions or Pub/Sub.
- No authentication or encrypted connections.
- No replication or clustering.
- No multithreaded request processing.
- Only a subset of RESP2 is supported.
- RESP3 is not implemented.

Data is held entirely in memory and is lost when the server process terminates.

## Roadmap

- [x] TCP server and socket communication.
- [x] Non-blocking socket I/O.
- [x] Multiple-client handling with `epoll`.
- [x] Per-client state and input/output buffering.
- [x] Partial read and write handling.
- [x] Output backpressure handling.
- [x] RESP2 array and bulk-string request parsing.
- [x] Modular server architecture.
- [x] Separate networking, protocol, command, and database components.
- [x] `PING` command.
- [x] `ECHO` command.
- [x] `SET` command.
- [x] `GET` command.
- [x] `DEL` command.
- [x] `INCR` command.
- [x] `DECR` command.
- [x] Integer overflow and underflow protection.
- [x] Graceful shutdown using `signalfd`.
- [x] Database and dispatcher unit tests.
- [ ] `EXISTS` and `TYPE` commands.
- [ ] Key expiration and TTL.
- [ ] Persistent storage.
- [ ] Additional Redis-compatible commands.
- [ ] More comprehensive protocol and networking tests.

## Motivation

MyRedis is being developed to understand the internal engineering behind Redis-like systems rather than relying on existing server frameworks or database implementations.

The main areas of learning include:

- Linux socket programming.
- TCP networking and protocol design.
- Non-blocking I/O and event-driven concurrency.
- `epoll` and file descriptor management.
- RESP protocol parsing.
- C++ memory management and data structures.
- Database architecture and integer operations.
- Server reliability and resource lifecycle management.
- Performance testing and systems-level optimisation.

The long-term goal is to develop a deeper understanding of how high-performance network servers and in-memory databases work internally.

---

**MyRedis — Built from scratch in C++20.**