
import socket
import threading
import uuid
from concurrent.futures import ThreadPoolExecutor


HOST = "127.0.0.1"
PORT = 1234

CLIENTS = 50
OPS_PER_CLIENT = 100
SOCKET_TIMEOUT = 15

RUN_ID = uuid.uuid4().hex


def encode_command(*args):
    """Encode a command using RESP2 arrays of bulk strings."""
    parts = [f"*{len(args)}\r\n".encode()]

    for arg in args:
        data = str(arg).encode("utf-8")
        parts.append(f"${len(data)}\r\n".encode())
        parts.append(data)
        parts.append(b"\r\n")

    return b"".join(parts)


def read_line(reader):
    """Read one CRLF-terminated RESP line."""
    line = reader.readline()

    if not line:
        raise ConnectionError("Server closed the connection")

    if not line.endswith(b"\r\n"):
        raise ConnectionError("Invalid RESP line termination")

    return line[:-2]


def read_response(reader):
    """Read a RESP simple string, error, integer, or bulk string."""
    prefix = reader.read(1)

    if not prefix:
        raise ConnectionError("Server closed the connection")

    if prefix in (b"+", b"-", b":"):
        return prefix, read_line(reader)

    if prefix == b"$":
        length = int(read_line(reader))

        if length == -1:
            return prefix, None

        if length < -1:
            raise ValueError("Invalid bulk string length")

        payload = reader.read(length + 2)

        if len(payload) != length + 2:
            raise ConnectionError("Incomplete bulk string")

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

    try:
        reader = sock.makefile("rb")

        # Start all clients' workloads together.
        start_barrier.wait(timeout=20)

        for i in range(OPS_PER_CLIENT):
            key = f"stress:{RUN_ID}:{client_id}:{i}"
            value = f"value:{client_id}:{i}:{RUN_ID}"

            # SET
            attempted += 1

            try:
                sock.sendall(encode_command("SET", key, value))
                response = read_response(reader)

                if response == (b"+", b"OK"):
                    successful += 1
                else:
                    failed += 1
                    errors.append(
                        f"Client {client_id}: SET returned {response!r}"
                    )

            except Exception as exc:
                failed += 1
                errors.append(f"Client {client_id}: SET failed: {exc}")
                break

            # GET
            attempted += 1

            try:
                sock.sendall(encode_command("GET", key))
                response = read_response(reader)

                if response == (b"$", value.encode("utf-8")):
                    successful += 1
                else:
                    failed += 1
                    errors.append(
                        f"Client {client_id}: GET returned {response!r}, "
                        f"expected {value!r}"
                    )

            except Exception as exc:
                failed += 1
                errors.append(f"Client {client_id}: GET failed: {exc}")
                break

    except Exception as exc:
        failed += 1
        errors.append(f"Client {client_id}: Worker failed: {exc}")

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
        for i in range(CLIENTS):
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

    print(f"Successfully established {len(sockets)} connections.")
    print("Starting concurrent workload...")

    start_barrier = threading.Barrier(CLIENTS)

    results = []

    with ThreadPoolExecutor(max_workers=CLIENTS) as executor:
        futures = [
            executor.submit(worker, i, sock, start_barrier)
            for i, sock in enumerate(sockets)
        ]

        for future in futures:
            results.append(future.result())

    total_attempted = sum(r["attempted"] for r in results)
    total_successful = sum(r["successful"] for r in results)
    total_failed = sum(r["failed"] for r in results)

    all_errors = [
        error
        for result in results
        for error in result["errors"]
    ]

    print("\n========== STRESS TEST RESULTS ==========")

    print(f"Clients:             {CLIENTS}")
    print(f"Operations/client:   {OPS_PER_CLIENT} SET + {OPS_PER_CLIENT} GET")
    print(f"Expected operations: {CLIENTS * OPS_PER_CLIENT * 2}")
    print(f"Attempted:           {total_attempted}")
    print(f"Successful:          {total_successful}")
    print(f"Failed:              {total_failed}")

    print(
        f"Success rate:        "
        f"{(total_successful / total_attempted * 100):.2f}%"
        if total_attempted else "Success rate:        N/A"
    )

    if all_errors:
        print("\n========== ERRORS ==========")

        for error in all_errors[:20]:
            print(error)

        if len(all_errors) > 20:
            print(f"... and {len(all_errors) - 20} more errors")

    print("\n=========================================")

    if total_failed == 0 and total_attempted == CLIENTS * OPS_PER_CLIENT * 2:
        print("STRESS TEST PASSED")
    else:
        print("STRESS TEST FAILED")


if __name__ == "__main__":
    main()
