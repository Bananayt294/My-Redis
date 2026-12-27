
import socket
import threading
import time
import secrets
import uuid
from concurrent.futures import ThreadPoolExecutor

HOST = "127.0.0.1"
PORT = 1234

SOCKET_TIMEOUT = 60

PAYLOAD_SIZES = {
    "1 KB": 1 * 1024,
    "64 KB": 64 * 1024,
    "1 MB": 1 * 1024 * 1024,
    "3 MB": 3 * 1024 * 1024,
}

CONCURRENT_CLIENTS = 10
CONCURRENT_PAYLOAD_SIZE = 3 * 1024 * 1024

RUN_ID = uuid.uuid4().hex


def encode_command(*args):
    parts = [f"*{len(args)}\r\n".encode()]

    for arg in args:
        if isinstance(arg, str):
            arg = arg.encode("utf-8")

        parts.append(f"${len(arg)}\r\n".encode())
        parts.append(arg)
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


def connect():
    sock = socket.create_connection(
        (HOST, PORT),
        timeout=SOCKET_TIMEOUT
    )

    sock.settimeout(SOCKET_TIMEOUT)

    return sock, sock.makefile("rb")


def test_payload(label, size):
    key = f"large_payload:{RUN_ID}:{label}"
    value = secrets.token_bytes(size)

    sock = None
    reader = None
    start = time.perf_counter()

    try:
        sock, reader = connect()

        # SET
        sock.sendall(encode_command("SET", key, value))

        response = read_response(reader)

        if response != (b"+", b"OK"):
            raise AssertionError(f"Unexpected SET response: {response!r}")

        # GET
        sock.sendall(encode_command("GET", key))

        response = read_response(reader)

        if response[0] != b"$":
            raise AssertionError(f"Unexpected GET response: {response!r}")

        if response[1] != value:
            raise AssertionError("Retrieved payload does not match original")

        elapsed = time.perf_counter() - start

        return {
            "success": True,
            "size": size,
            "elapsed": elapsed,
            "throughput": (size * 2) / elapsed
        }

    except Exception as exc:
        return {
            "success": False,
            "size": size,
            "error": str(exc)
        }

    finally:
        if reader is not None:
            reader.close()

        if sock is not None:
            sock.close()


def concurrent_worker(client_id, barrier):
    key = f"large_payload:{RUN_ID}:client:{client_id}"
    value = secrets.token_bytes(CONCURRENT_PAYLOAD_SIZE)

    sock = None
    reader = None
    start = time.perf_counter()

    try:
        sock, reader = connect()

        # Synchronize clients before starting their workloads.
        barrier.wait(timeout=30)

        # SET
        sock.sendall(encode_command("SET", key, value))

        response = read_response(reader)

        if response != (b"+", b"OK"):
            raise AssertionError(f"Unexpected SET response: {response!r}")

        # GET
        sock.sendall(encode_command("GET", key))

        response = read_response(reader)

        if response[0] != b"$":
            raise AssertionError(f"Unexpected GET response: {response!r}")

        if response[1] != value:
            raise AssertionError("Retrieved payload does not match original")

        elapsed = time.perf_counter() - start

        return {
            "client_id": client_id,
            "success": True,
            "elapsed": elapsed
        }

    except Exception as exc:
        return {
            "client_id": client_id,
            "success": False,
            "error": str(exc)
        }

    finally:
        if reader is not None:
            reader.close()

        if sock is not None:
            sock.close()


def main():
    print("========== LARGE PAYLOAD TEST ==========")

    successful = 0
    failed = 0

    for label, size in PAYLOAD_SIZES.items():
        print(f"\nTesting {label} payload...")

        result = test_payload(label, size)

        if result["success"]:
            successful += 1

            print("[PASS]")
            print(f"Payload size: {result['size']:,} bytes")
            print(f"Time:         {result['elapsed']:.4f} seconds")
            print(
                f"Throughput:   "
                f"{result['throughput'] / (1024 * 1024):.2f} MB/s"
            )
        else:
            failed += 1
            print("[FAIL]")
            print(result["error"])

    print("\n========== CONCURRENT LARGE PAYLOAD TEST ==========")

    print(f"Clients:       {CONCURRENT_CLIENTS}")
    print(
        f"Payload/client: "
        f"{CONCURRENT_PAYLOAD_SIZE / (1024 * 1024):.2f} MB"
    )

    barrier = threading.Barrier(CONCURRENT_CLIENTS)

    concurrent_start = time.perf_counter()

    with ThreadPoolExecutor(max_workers=CONCURRENT_CLIENTS) as executor:
        futures = [
            executor.submit(concurrent_worker, i, barrier)
            for i in range(CONCURRENT_CLIENTS)
        ]

        concurrent_results = [
            future.result() for future in futures
        ]

    concurrent_elapsed = time.perf_counter() - concurrent_start

    concurrent_success = sum(
        1 for result in concurrent_results if result["success"]
    )

    concurrent_failed = CONCURRENT_CLIENTS - concurrent_success

    successful += concurrent_success
    failed += concurrent_failed

    for result in concurrent_results:
        if result["success"]:
            print(
                f"[PASS] Client {result['client_id']}: "
                f"{result['elapsed']:.3f}s"
            )
        else:
            print(
                f"[FAIL] Client {result['client_id']}: "
                f"{result['error']}"
            )

    total_payload = (
        CONCURRENT_CLIENTS * CONCURRENT_PAYLOAD_SIZE * 2
    )

    print("\n========== RESULTS ==========")

    print(f"Single-client tests passed: {successful - concurrent_success}")
    print(f"Single-client tests failed: {failed - concurrent_failed}")

    print(f"Concurrent clients passed:  {concurrent_success}")
    print(f"Concurrent clients failed:  {concurrent_failed}")

    print(f"Total tests passed:         {successful}")
    print(f"Total tests failed:         {failed}")

    print(f"Concurrent elapsed time:    {concurrent_elapsed:.3f}s")

    print(
        f"Concurrent throughput:     "
        f"{total_payload / concurrent_elapsed / (1024 * 1024):.2f} MB/s"
    )

    print("=============================")

    if failed == 0:
        print("LARGE PAYLOAD TEST PASSED")
    else:
        print("LARGE PAYLOAD TEST FAILED")


if __name__ == "__main__":
    main()
