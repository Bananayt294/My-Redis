
import socket
import threading
import uuid
from concurrent.futures import ThreadPoolExecutor

HOST = "127.0.0.1"
PORT = 1234

CLIENTS = 50
OPS_PER_CLIENT = 100
SOCKET_TIMEOUT = 20

RUN_ID = uuid.uuid4().hex


def encode_command(*args):
    parts = [f"*{len(args)}\r\n".encode()]

    for arg in args:
        data = str(arg).encode("utf-8")
        parts.append(f"${len(data)}\r\n".encode())
        parts.append(data)
        parts.append(b"\r\n")

    return b"".join(parts)


def read_line(reader):
    line = reader.readline()

    if not line:
        raise ConnectionError("Server closed connection")

    if not line.endswith(b"\r\n"):
        raise ValueError("Invalid RESP line termination")

    return line[:-2]


def read_exact(reader, size):
    result = bytearray()

    while len(result) < size:
        chunk = reader.read(size - len(result))

        if not chunk:
            raise ConnectionError("Incomplete RESP payload")

        result.extend(chunk)

    return bytes(result)


def read_response(reader):
    prefix = reader.read(1)

    if not prefix:
        raise ConnectionError("Server closed connection")

    if prefix in (b"+", b"-", b":"):
        return prefix, read_line(reader)

    if prefix == b"$":
        length = int(read_line(reader))

        if length == -1:
            return prefix, None

        if length < -1:
            raise ValueError("Invalid bulk string length")

        payload = read_exact(reader, length + 2)

        if payload[-2:] != b"\r\n":
            raise ValueError("Invalid bulk string termination")

        return prefix, payload[:-2]

    raise ValueError(f"Unexpected RESP prefix: {prefix!r}")


def worker(client_id, sock, start_barrier):
    successful = 0
    failed = 0
    attempted = 0
    errors = []

    reader = None

    keys = [
        f"pipeline:{RUN_ID}:{client_id}:{i}"
        for i in range(OPS_PER_CLIENT)
    ]

    values = [
        f"value:{client_id}:{i}:{RUN_ID}"
        for i in range(OPS_PER_CLIENT)
    ]

    try:
        reader = sock.makefile("rb")

        start_barrier.wait(timeout=30)

        # Phase 1: Pipeline all SET commands.
        set_commands = b"".join(
            encode_command("SET", key, value)
            for key, value in zip(keys, values)
        )

        sock.sendall(set_commands)
        attempted += OPS_PER_CLIENT

        for i in range(OPS_PER_CLIENT):
            response = read_response(reader)

            if response == (b"+", b"OK"):
                successful += 1
            else:
                failed += 1
                errors.append(
                    f"Client {client_id}: SET {i} returned {response!r}"
                )

        # Phase 2: Pipeline all GET commands.
        get_commands = b"".join(
            encode_command("GET", key)
            for key in keys
        )

        sock.sendall(get_commands)
        attempted += OPS_PER_CLIENT

        for i in range(OPS_PER_CLIENT):
            response = read_response(reader)

            expected = values[i].encode("utf-8")

            if response == (b"$", expected):
                successful += 1
            else:
                failed += 1
                errors.append(
                    f"Client {client_id}: GET {i} returned "
                    f"{response!r}, expected {expected!r}"
                )

    except Exception as exc:
        errors.append(f"Client {client_id}: {exc}")

        # Count commands whose responses were not verified.
        outstanding = attempted - successful - failed
        if outstanding > 0:
            failed += outstanding

        # If a batch was never sent, it wasn't attempted.

    finally:
        if reader is not None:
            reader.close()

        sock.close()

    return {
        "client_id": client_id,
        "attempted": attempted,
        "successful": successful,
        "failed": failed,
        "errors": errors
    }


def main():
    sockets = []

    print(f"Connecting {CLIENTS} clients to {HOST}:{PORT}...")

    try:
        # Establish all connections before starting the workload.
        for _ in range(CLIENTS):
            sock = socket.create_connection(
                (HOST, PORT),
                timeout=SOCKET_TIMEOUT
            )

            sock.settimeout(SOCKET_TIMEOUT)
            sockets.append(sock)

    except OSError as exc:
        print(f"Connection failed: {exc}")

        for sock in sockets:
            sock.close()

        return

    print(f"Established {len(sockets)} connections.")
    print("Starting pipelined workload...")

    start_barrier = threading.Barrier(CLIENTS)

    with ThreadPoolExecutor(max_workers=CLIENTS) as executor:
        futures = [
            executor.submit(worker, i, sock, start_barrier)
            for i, sock in enumerate(sockets)
        ]

        results = [future.result() for future in futures]

    total_attempted = sum(r["attempted"] for r in results)
    total_successful = sum(r["successful"] for r in results)
    total_failed = sum(r["failed"] for r in results)

    errors = [
        error
        for result in results
        for error in result["errors"]
    ]

    expected = CLIENTS * OPS_PER_CLIENT * 2

    print("\n========== PIPELINE TEST RESULTS ==========")
    print(f"Clients:             {CLIENTS}")
    print(f"SET commands/client:{OPS_PER_CLIENT:>5}")
    print(f"GET commands/client:{OPS_PER_CLIENT:>5}")
    print(f"Expected commands:   {expected}")
    print(f"Attempted:           {total_attempted}")
    print(f"Successful:          {total_successful}")
    print(f"Failed:              {total_failed}")

    if total_attempted:
        print(
            f"Success rate:        "
            f"{total_successful / total_attempted * 100:.2f}%"
        )

    if errors:
        print("\n========== ERRORS ==========")

        for error in errors[:20]:
            print(error)

        if len(errors) > 20:
            print(f"... and {len(errors) - 20} more errors")

    print("\n===========================================")

    if total_attempted == expected and total_failed == 0:
        print("PIPELINE TEST PASSED")
    else:
        print("PIPELINE TEST FAILED")


if __name__ == "__main__":
    main()
