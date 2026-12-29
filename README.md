# MyRedis

**A Redis-inspired, in-memory key-value database server built from scratch in C++20.**

MyRedis is a systems-programming project focused on understanding how network servers and in-memory databases work internally. It implements a non-blocking TCP server using Linux sockets and `epoll`, a RESP2 command parser, a modular database, key expiration, and custom snapshot persistence.

The project explores low-level networking, event-driven I/O, protocol design, database operations, buffer management, persistence, and Linux system programming without relying on an existing server framework.

MyRedis is a learning-oriented implementation of a Redis-like server. It supports a subset of Redis commands and RESP2 functionality. It is not a complete Redis implementation or a drop-in replacement.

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
- Graceful shutdown using Linux `signalfd` for `SIGINT` and `SIGTERM`.
- Periodic maintenance using Linux `timerfd`, integrated into the same `epoll` loop.

### RESP Protocol

- Implements a subset of RESP2 (Redis Serialization Protocol).
- Parses arrays containing bulk strings.
- Handles incomplete messages caused by partial TCP reads.
- Supports multiple commands received in a single buffer (pipelining).
- Distinguishes between complete, incomplete, and invalid requests.
- Generates RESP-formatted simple strings, bulk strings, integers, nil values, and errors.

### Supported Commands

| Command | Description |
|---|---|
| `PING` | Checks whether the server is responding. |
| `ECHO` | Returns a supplied message. |
| `SET` | Stores or overwrites a string value. |
| `GET` | Retrieves a stored value. |
| `DEL` | Deletes one or more keys. |
| `EXISTS` | Checks whether a key exists. |
| `TYPE` | Returns the type of a key. |
| `INCR` | Increments an integer stored at a key. |
| `DECR` | Decrements an integer stored at a key. |
| `MGET` | Retrieves multiple values. |
| `MSET` | Stores multiple key-value pairs. |
| `EXPIRE` | Sets a key's expiration time in seconds. |
| `TTL` | Returns the remaining lifetime of a key. |
| `PERSIST` | Removes a key's expiration while keeping the key. |
| `SAVE` | Writes the current database to a snapshot file. |

Command names are case-insensitive.

### Database

- In-memory string key-value storage using `std::unordered_map`.
- Shared database accessible by all connected clients.
- Key insertion, retrieval, overwriting, and deletion.
- Multi-key reads and writes.
- Integer increment and decrement using signed 64-bit values.
- Integer overflow and underflow protection.
- Validation of invalid and non-integer values.
- Failed arithmetic operations preserve the original stored value.
- Per-key expiration tracked using `std::chrono::steady_clock`.
- Lazy expiration: expired keys are removed when accessed.
- Active expiration: periodic bounded scans remove expired keys even when clients do not access them.

### Snapshot Persistence

- Custom binary snapshot format with a format identifier and validated entry data.
- `SAVE` writes the current database to `myredis.rdb`.
- Startup restores the snapshot when the file exists.
- Graceful shutdown saves a snapshot before releasing server resources.
- Snapshot saving writes to a temporary file before renaming it into place.
- Snapshot loading validates the file before replacing the in-memory database.
- Expiration deadlines are persisted and restored, with expired keys omitted during restoration.

**Compatibility note:** `myredis.rdb` uses a MyRedis-specific format. It is not compatible with Redis RDB files.

Snapshot saving uses a temporary file and rename to help prevent a partially written snapshot from replacing the previous snapshot. It does not, by itself, guarantee durability after sudden power loss. MyRedis does not currently implement append-only file (AOF) persistence.

## Architecture

MyRedis separates networking, protocol parsing, command dispatch, database operations, and persistence.

```text
                         Redis Clients
                              |
                              v
                        TCP Connections
                              |
                              v
                 +--------------------------+
                 |          Server          |
                 |                          |
                 | Non-blocking TCP sockets |
                 | epoll event loop         |
                 | signalfd / timerfd       |
                 | Per-client state         |
                 +--------------------------+
                              |
                              v
                 +--------------------------+
                 |       RESP Parser        |
                 |                          |
                 | Array / bulk-string      |
                 | request parsing          |
                 +--------------------------+
                              |
                              v
                 +--------------------------+
                 |    Command Dispatcher    |
                 |                          |
                 | Command validation       |
                 | Database operations      |
                 | RESP response generation |
                 +--------------------------+
                              |
                              v
                 +--------------------------+
                 |         Database         |
                 |                          |
                 | String key-value storage |
                 | Integer operations       |
                 | Lazy expiration          |
                 | Active expiration        |
                 +--------------------------+
                       |             ^
              SAVE / load            | periodic timer event
                       v             |
                 +--------------------------+
                 |   Snapshot Persistence  |
                 |       myredis.rdb       |
                 +--------------------------+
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

The server communicates with clients using a subset of RESP2.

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

It validates argument counts, invokes the appropriate database methods or persistence operations, and constructs the corresponding RESP response.

Database operations are kept separate from command parsing and networking.

### Database and Expiration

The database stores string values in an `std::unordered_map`. Expiration deadlines are maintained separately and use `std::chrono::steady_clock` for in-process time comparisons.

MyRedis supports two expiration mechanisms:

- **Lazy expiration:** Removes an expired key when an operation accesses it.
- **Active expiration:** Periodically inspects a bounded number of expiration entries and removes expired keys without requiring client access.

A Linux `timerfd` is registered with `epoll`. The current configuration generates a timer event every 100 milliseconds, and each event triggers a scan of up to 100 expiration entries.

These are initial tuning values, not performance guarantees.

### Persistence

The persistence component serializes database entries and optional expiration timestamps into a custom binary snapshot.

Loading validates the snapshot before restoring database state.

The default snapshot filename is `myredis.rdb`, relative to the server's current working directory.

## Requirements

MyRedis requires:

- Linux (Ubuntu recommended).
- A C++20-compatible compiler (G++).
- Linux system calls and headers for sockets, `epoll`, `signalfd`, and `timerfd`.
- `redis-cli` for connecting and testing.
- Python 3 for the Python-based networking tests.

The project can also be built and run using Ubuntu on WSL2.

## Getting Started

There are two ways to run MyRedis: compile it from source or download a precompiled Linux release.

### Option 1: Build from Source

**1. Install dependencies**

On Ubuntu:

```bash
sudo apt update
sudo apt install g++ redis-tools git python3
```

**2. Clone the repository**

```bash
git clone https://github.com/Bananayt294/My-Redis.git myredis
cd myredis
```

**3. Create the release directory**

```bash
mkdir -p release
```

**4. Compile the server**

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic \
    src/server.cpp \
    src/main.cpp \
    src/resp.cpp \
    src/database.cpp \
    src/dispatcher.cpp \
    src/persistence.cpp \
    -o release/myredis
```

For an optimized release build, `-DNDEBUG` can also be added to disable debug assertions. Do not use `-DNDEBUG` when compiling tests because they use `assert()`.

**5. Start MyRedis**

```bash
./release/myredis
```

You should see a message similar to:

```text
MyRedis listening on port 1234
```

The server listens on `127.0.0.1:1234` by default.

Keep this terminal running.

### Option 2: Download a Precompiled Release

Precompiled Linux x86-64 binaries, when published, are available on the [GitHub Releases page](https://github.com/Bananayt294/My-Redis/releases).

Download the Linux x86-64 archive and extract it:

```bash
tar -xzf MyRedis-V-2.0-linux-x86_64.tar.gz
```

Navigate into the extracted directory and start the executable included in the archive.

The precompiled executable is intended for compatible Linux x86-64 environments.

## Connecting with Redis CLI

MyRedis uses RESP2, allowing it to communicate with the standard `redis-cli` client.

**1. Start the MyRedis server.**

In your first terminal:

```bash
./release/myredis
```

**2. Open a second terminal.**

**3. Connect to MyRedis:**

```bash
redis-cli -h 127.0.0.1 -p 1234
```

You should see an interactive prompt similar to:

```text
127.0.0.1:1234>
```

You can now execute commands against your MyRedis database.

The following sections explain each supported command, its syntax, how it works, and when to use it.

### 1. PING — Test the server connection

**Syntax:**

```redis
PING
PING message
```

`PING` checks whether the server is responding.

It is useful when:
- Checking whether the server has started successfully.
- Testing a client connection.
- Verifying that the server is still responsive.

**Example:**

```redis
PING
```

Expected response:

```text
PONG
```

You can also provide a message:

```redis
PING "Hello MyRedis"
```

Expected response:

```text
"Hello MyRedis"
```

Without an argument, the server responds with `PONG`. With a message, it returns that message.

### 2. ECHO — Return a message

**Syntax:**

```redis
ECHO message
```

`ECHO` returns the message supplied by the client without modifying the database.

It is useful for checking request and response handling or verifying that string values containing spaces are transmitted correctly.

**Example:**

```redis
ECHO "Hello from MyRedis"
```

Expected response:

```text
"Hello from MyRedis"
```

### 3. SET — Store a key-value pair

**Syntax:**

```redis
SET key value
```

`SET` creates a key and associates it with a string value.

If the key already exists, its previous value is overwritten.

It is useful whenever you want to create or update data in the database.

**Example:**

```redis
SET username Akash
```

Expected response:

```text
OK
```

Retrieve the stored value:

```redis
GET username
```

Expected response:

```text
"Akash"
```

Values can also contain spaces:

```redis
SET project_name "My Redis Server"
```

```redis
GET project_name
```

Expected response:

```text
"My Redis Server"
```

**Important:** Setting an existing key with `SET` also removes its previous expiration.

### 4. GET — Retrieve a stored value

**Syntax:**

```redis
GET key
```

`GET` retrieves the string value associated with a key.

It is useful when you need to read previously stored data.

**Example:**

```redis
SET language C++
GET language
```

Expected response:

```text
"OK"
"C++"
```

If the key does not exist, `GET` returns a nil response:

```redis
GET nonexistent
```

Expected response:

```text
(nil)
```

An expired key also behaves as missing.

### 5. DEL — Delete keys

**Syntax:**

```redis
DEL key
DEL key1 key2 key3
```

`DEL` removes one or more keys from the database.

It is useful when stored data is no longer required.

**Example:**

```redis
SET user Akash
SET project MyRedis
DEL user project
```

Expected response for the deletion:

```text
(integer) 2
```

The returned integer indicates the number of keys actually deleted.

Deleting a nonexistent key does not increase the deletion count.

You can verify the deletion:

```redis
GET user
GET project
```

Both should return nil.

### 6. EXISTS — Check whether a key exists

**Syntax:**

```redis
EXISTS key
```

`EXISTS` checks whether a particular key is present in the database.

It is useful when you need to determine whether data has already been created before performing another operation.

**Example:**

```redis
SET username Akash
EXISTS username
```

Expected response:

```text
OK
(integer) 1
```

Check a missing key:

```redis
EXISTS nonexistent
```

Expected response:

```text
(integer) 0
```

The command returns `1` when the key exists and `0` when it does not.

An expired key is treated as nonexistent.

### 7. TYPE — Check the type of a key

**Syntax:**

```redis
TYPE key
```

`TYPE` reports the data type associated with a key.

This is useful when working with a database that supports multiple data structures.

Currently, MyRedis stores string values only.

**Example:**

```redis
SET username Akash
TYPE username
```

Expected response:

```text
string
```

For a missing key, the expected Redis-style type response is:

```text
none
```

### 8. INCR — Increment an integer

**Syntax:**

```redis
INCR key
```

`INCR` increments the integer value stored at a key by one.

It is useful for counters such as:
- Number of requests.
- Number of connected users.
- Event counts.
- Sequential identifiers.

**Example:**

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

If the key does not exist, `INCR` creates it with an initial value of `1`:

```redis
INCR new_counter
```

Expected response:

```text
(integer) 1
```

MyRedis validates the stored value before performing the operation. If the value is not a valid signed 64-bit integer, or incrementing it would cause overflow, an error is returned and the original value remains unchanged.

An existing active expiration is preserved.

### 9. DECR — Decrement an integer

**Syntax:**

```redis
DECR key
```

`DECR` decrements the integer value stored at a key by one.

It is useful for counters that need to decrease as operations occur.

**Example:**

```redis
SET inventory 10
DECR inventory
```

Expected response:

```text
OK
(integer) 9
```

Retrieve the updated value:

```redis
GET inventory
```

Expected response:

```text
"9"
```

If the key does not exist, `DECR` creates it with an initial value of `-1`:

```redis
DECR new_counter
```

Expected response:

```text
(integer) -1
```

Like `INCR`, it validates signed 64-bit integer values and checks underflow before modifying the database.

An existing active expiration is preserved.

### 10. MSET — Store multiple key-value pairs

**Syntax:**

```redis
MSET key1 value1 key2 value2 ...
```

`MSET` stores multiple key-value pairs in a single command.

It is useful when several values need to be inserted or updated together without sending a separate command for every pair.

**Example:**

```redis
MSET username Akash language C++ project MyRedis
```

Expected response:

```text
OK
```

Retrieve the individual values:

```redis
GET username
GET language
GET project
```

Expected responses:

```text
"Akash"
"C++"
"MyRedis"
```

`MSET` requires key-value pairs. Every key receiving a new value has its existing expiration cleared.

### 11. MGET — Retrieve multiple values

**Syntax:**

```redis
MGET key1 key2 key3 ...
```

`MGET` retrieves multiple values in one command.

It is useful when you need several values from the database and want to avoid issuing multiple separate `GET` requests.

**Example:**

```redis
MSET username Akash language C++ project MyRedis
MGET username language project
```

Expected response:

```text
1) "Akash"
2) "C++"
3) "MyRedis"
```

If a requested key does not exist, its corresponding result is nil.

```redis
MGET username nonexistent project
```

The result contains the existing values and a nil entry for the missing key, preserving the requested order.

### 12. EXPIRE — Set a key's expiration time

**Syntax:**

```redis
EXPIRE key seconds
```

`EXPIRE` assigns a lifetime to an existing key.

When the specified duration passes, the key becomes expired and is treated as nonexistent.

It is useful for temporary data such as:
- Session tokens.
- Temporary authentication state.
- Cached values.
- Short-lived records.

**Example:**

```redis
SET session_token abc123
EXPIRE session_token 60
```

The key is now scheduled to expire after 60 seconds.

Check its remaining lifetime:

```redis
TTL session_token
```

The result represents the remaining lifetime in seconds.

If the key does not exist, expiration cannot be assigned.

An expiration duration of zero or less deletes the key.

### 13. TTL — Check remaining key lifetime

**Syntax:**

```redis
TTL key
```

`TTL` returns the remaining lifetime of a key in seconds.

It is useful for checking how long temporary data will remain available.

**Example:**

```redis
SET temporary_key value
EXPIRE temporary_key 60
TTL temporary_key
```

The returned value indicates the remaining seconds.

MyRedis uses the following return conventions:

| Result | Meaning |
|---|---|
| Non-negative integer | Remaining lifetime in seconds |
| `-1` | Key exists without an expiration |
| `-2` | Key is missing or expired |

**Example:**

```redis
SET permanent_key value
TTL permanent_key
```

Expected result:

```text
(integer) -1
```

For a nonexistent key:

```redis
TTL nonexistent
```

Expected result:

```text
(integer) -2
```

### 14. PERSIST — Remove a key's expiration

**Syntax:**

```redis
PERSIST key
```

`PERSIST` removes the expiration associated with a key without deleting the key itself.

It is useful when temporary data needs to become permanent.

**Example:**

```redis
SET session_token abc123
EXPIRE session_token 60
TTL session_token
```

Remove the expiration:

```redis
PERSIST session_token
```

Expected response when the expiration is successfully removed:

```text
(integer) 1
```

Check the remaining lifetime:

```redis
TTL session_token
```

Expected response:

```text
(integer) -1
```

The value remains available:

```redis
GET session_token
```

Expected response:

```text
"abc123"
```

If the key does not exist or has no expiration, `PERSIST` returns `0`.

### 15. SAVE — Persist the database to disk

**Syntax:**

```redis
SAVE
```

`SAVE` writes the current in-memory database to a snapshot file named `myredis.rdb`.

It is useful when you want to explicitly save the current database state rather than relying only on graceful server shutdown.

**Example:**

```redis
SET username Akash
SET project MyRedis
SET language C++

SAVE
```

Expected response on success:

```text
OK
```

The snapshot contains the database entries and their expiration information.

To verify persistence:

**1. Save the database:**

```redis
SAVE
```

**2. Stop the server:**

```text
Ctrl + C
```

**3. Start it again from the same working directory:**

```bash
./release/myredis
```

**4. Reconnect:**

```bash
redis-cli -h 127.0.0.1 -p 1234
```

**5. Retrieve the previously stored values:**

```redis
GET username
GET project
GET language
```

The values should be restored from the snapshot.

The server also saves a snapshot during graceful shutdown and loads the snapshot during startup if it exists.

The snapshot filename is relative to the server's current working directory. Make sure you start the server from the same directory when testing persistence.

### Command Reference

The following table summarizes the commands and their main purposes.

| Command | Main purpose | Example |
|---|---|---|
| `PING` | Test server connectivity | `PING` |
| `ECHO` | Return a message | `ECHO hello` |
| `SET` | Store a value | `SET name Akash` |
| `GET` | Retrieve a value | `GET name` |
| `DEL` | Delete keys | `DEL name` |
| `EXISTS` | Check key existence | `EXISTS name` |
| `TYPE` | Check key type | `TYPE name` |
| `INCR` | Increment an integer | `INCR counter` |
| `DECR` | Decrement an integer | `DECR counter` |
| `MSET` | Store multiple pairs | `MSET a 1 b 2` |
| `MGET` | Retrieve multiple values | `MGET a b` |
| `EXPIRE` | Assign an expiration | `EXPIRE name 60` |
| `TTL` | Check remaining lifetime | `TTL name` |
| `PERSIST` | Remove expiration | `PERSIST name` |
| `SAVE` | Save a database snapshot | `SAVE` |

### Running Commands Without Interactive Mode

Commands can also be executed directly from your terminal without entering the interactive `redis-cli` prompt.

```bash
redis-cli -h 127.0.0.1 -p 1234 PING

redis-cli -h 127.0.0.1 -p 1234 SET name MyRedis

redis-cli -h 127.0.0.1 -p 1234 GET name

redis-cli -h 127.0.0.1 -p 1234 INCR counter

redis-cli -h 127.0.0.1 -p 1234 EXPIRE name 60

redis-cli -h 127.0.0.1 -p 1234 SAVE
```

This is useful for shell scripts, automated testing, and quickly interacting with the server.

## Shutting Down MyRedis

MyRedis supports graceful shutdown using Linux `signalfd`.

To stop the server interactively, press:

```text
Ctrl + C
```

The server handles `SIGINT`, exits its event loop, saves a snapshot, and releases its resources.

It also supports termination through `SIGTERM`:

```bash
kill -TERM <PID>
```

Replace `<PID>` with the process ID of the running MyRedis server.

After shutdown, the database snapshot can be restored when the server is started again from the same working directory.

## Testing

MyRedis contains standalone tests for its main components.

The following commands assume the test files are located in `tests/` and are run from the project root.

Tests should not be compiled with `-DNDEBUG`, because their checks use `assert()`.

### Database Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -Isrc \
    src/database.cpp tests/database-test.cpp \
    -o database_test

./database_test
```

### RESP Parser Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -Isrc \
    src/resp.cpp tests/resp_test.cpp \
    -o resp_test

./resp_test
```

### Dispatcher Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -Isrc \
    src/dispatcher.cpp src/database.cpp src/persistence.cpp \
    tests/dispatcher-test.cpp \
    -o dispatcher_test

./dispatcher_test
```

### Persistence Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -Isrc \
    src/database.cpp src/persistence.cpp \
    tests/persistence-test.cpp \
    -o persistence_test

./persistence_test
```

### Active Expiration Tests

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -pthread -Isrc \
    src/database.cpp tests/active-expire-test.cpp \
    -o active_expire_test

./active_expire_test
```

### Python Networking Tests

Start MyRedis in one terminal, then run the networking tests from the project root in another terminal.

```bash
python3 tests/stress_test.py
python3 tests/pipeline_test.py
python3 tests/large_payload_test.py
python3 tests/backpressure_test.py
```

These tests exercise multiple simultaneous clients, pipelined requests, large payload handling, and output backpressure. Use any additional command-line arguments required by your local test scripts.

## Project Structure

The following is a representative layout:

```text
myredis/
├── src/
│   ├── main.cpp
│   ├── server.hpp
│   ├── server.cpp
│   ├── resp.hpp
│   ├── resp.cpp
│   ├── database.hpp
│   ├── database.cpp
│   ├── dispatcher.hpp
│   ├── dispatcher.cpp
│   ├── persistence.hpp
│   └── persistence.cpp
│
├── tests/
│   ├── database-test.cpp
│   ├── resp_test.cpp
│   ├── dispatcher-test.cpp
│   ├── persistence-test.cpp
│   ├── active-expire-test.cpp
│   ├── stress_test.py
│   ├── pipeline_test.py
│   ├── large_payload_test.py
│   └── backpressure_test.py
│
├── release/
├── README.md
└── .gitignore
```

| Component | Responsibility |
|---|---|
| `main.cpp` | Application entry point. Creates, starts, and runs the server. |
| `server.hpp` / `server.cpp` | TCP networking, `epoll` event loop, client management, `signalfd`, `timerfd`, and connection lifecycle. |
| `resp.hpp` / `resp.cpp` | RESP request parsing and parsing status definitions. |
| `database.hpp` / `database.cpp` | In-memory storage, integer operations, key expiration, and active expiration. |
| `dispatcher.hpp` / `dispatcher.cpp` | Command recognition, argument validation, database interaction, and RESP response generation. |
| `persistence.hpp` / `persistence.cpp` | Snapshot serialization, validation, saving, and loading. |
| `tests/` | Standalone unit, persistence, active-expiration, and networking tests. |

## Current Limitations

MyRedis is an actively developed learning project, not a complete Redis implementation.

Current limitations include:

- Only string values are supported; lists, hashes, sets, and sorted sets are not implemented.
- Only a subset of RESP2 and Redis command behavior is supported.
- RESP3 is not implemented.
- The custom snapshot format is not Redis RDB compatible.
- Append-only file (AOF) persistence is not implemented.
- Transactions and Pub/Sub are not implemented.
- Authentication and encrypted connections are not implemented.
- Replication and clustering are not implemented.
- Request processing uses a single-threaded event loop.
- The server currently binds to loopback (`127.0.0.1`) by default.

## Roadmap

- [x] TCP server and socket communication.
- [x] Non-blocking socket I/O.
- [x] Multiple-client handling with `epoll`.
- [x] Per-client state and input/output buffering.
- [x] Partial read and write handling.
- [x] Output backpressure handling.
- [x] RESP2 array and bulk-string request parsing.
- [x] Modular server, protocol, command, and database components.
- [x] `PING` and `ECHO`.
- [x] `SET`, `GET`, and `DEL`.
- [x] `INCR` and `DECR` with overflow and underflow protection.
- [x] `EXISTS` and `TYPE`.
- [x] `MGET` and `MSET`.
- [x] Key expiration using `EXPIRE`, `TTL`, and `PERSIST`.
- [x] Lazy and active key expiration.
- [x] Graceful shutdown using `signalfd`.
- [x] Snapshot persistence using `SAVE` and startup restoration.
- [x] Database, dispatcher, persistence, and active-expiration tests.
- [x] Concurrent-client, pipelining, large-payload, and backpressure stress tests.
- [ ] Append-only file persistence.
- [ ] Lists, hashes, sets, and sorted sets.
- [ ] Additional Redis-compatible commands and protocol coverage.
- [ ] Profiling and further performance optimization.

## Motivation

MyRedis is being developed to understand the internal engineering behind Redis-like systems rather than relying on existing server frameworks or database implementations.

The main areas of learning include:

- Linux socket programming.
- TCP networking and protocol design.
- Non-blocking I/O and event-driven concurrency.
- `epoll`, `timerfd`, `signalfd`, and file descriptor management.
- RESP protocol parsing.
- C++ memory management and data structures.
- Database architecture, expiration, and persistence.
- Server reliability and resource lifecycle management.
- Performance testing and systems-level optimization.

The long-term goal is to develop a deeper understanding of how high-performance network servers and in-memory databases work internally.

---

**MyRedis — Built from scratch in C++20.**