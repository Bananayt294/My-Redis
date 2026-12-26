
import socket
import threading
import time
import sys
from concurrent.futures import ThreadPoolExecutor

HOST = "127.0.0.1"
PORT = 1234

SLOW_PAYLOAD_SIZE = 1 * 1024 * 1024
SLOW_COMMANDS = 3
SLOW_RECEIVE_BUFFER = 64 * 1024

SOCKET_TIMEOUT = 60
FAST_CLIENT_TIMEOUT = 10


def encode_command(*args):
    parts = [f"*{len(args)}\r\n".encode()]

    for arg in args:
        if isinstance(arg, str):
            arg = arg.encode()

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


def create_slow_client():
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)

    sock.setsockopt(
        socket.SOL_SOCKET,
        socket.SO_RCVBUF,
        SLOW_RECEIVE_BUFFER
    )

    sock.settimeout(SOCKET_TIMEOUT)
    sock.connect((HOST, PORT))

    return sock, sock.makefile("rb")


def create_fast_client():
    sock = socket.create_connection(
        (HOST, PORT),
        timeout=FAST_CLIENT_TIMEOUT
    )

    sock.settimeout(FAST_CLIENT_TIMEOUT)

    return sock, sock.makefile("rb")


def send_slow_batch(sock, commands, completed, errors):
    try:
        sock.sendall(commands)
    except Exception as exc:
        errors.append(exc)
    finally:
        completed.set()


def test_fast_client():
    sock = None
    reader = None

    try:
        sock, reader = create_fast_client()

        start = time.perf_counter()

        sock.sendall(encode_command("PING"))

        response = read_response(reader)

        assert response == (b"+", b"PONG"), response

        sock.sendall(encode_command("SET", "backpressure:fast", "working"))

        response = read_response(reader)

        assert response == (b"+", b"OK"), response

        sock.sendall(encode_command("GET", "backpressure:fast"))

        response = read_response(reader)

        assert response == (b"$", b"working"), response

        elapsed = time.perf_counter() - start

        return True, elapsed, None

    except Exception as exc:
        return False, 0, str(exc)

    finally:
        if reader is not None:
            reader.close()

        if sock is not None:
            sock.close()


def test_slow_client():
    sock = None
    reader = None

    send_done = threading.Event()
    send_errors = []

    payloads = [
        bytes([65 + i]) * SLOW_PAYLOAD_SIZE
        for i in range(SLOW_COMMANDS)
    ]

    try:
        sock, reader = create_slow_client()

        commands = b"".join(
            encode_command("ECHO", payload)
            for payload in payloads
        )

        sender = threading.Thread(
            target=send_slow_batch,
            args=(sock, commands, send_done, send_errors)
        )

        sender.start()

        time.sleep(1)

        print("Slow client is not reading responses.")

        print("Testing fast client while slow client is stalled...")

        fast_success, fast_elapsed, fast_error = test_fast_client()

        if fast_success:
            print(f"[PASS] Fast client completed in {fast_elapsed:.3f}s")
        else:
            print(f"[FAIL] Fast client: {fast_error}")

        # Resume reading from the slow client.
        print("Slow client is now reading responses...")

        for i, expected in enumerate(payloads):
            response = read_response(reader)

            if response[0] != b"$":
                raise AssertionError(
                    f"Unexpected response for ECHO {i}: {response!r}"
                )

            if response[1] != expected:
                raise AssertionError(
                    f"Payload mismatch for ECHO {i}"
                )

        sender.join(timeout=10)

        if sender.is_alive():
            raise TimeoutError("Slow client sender did not finish")

        if send_errors:
            raise send_errors[0]

        return fast_success, fast_error

    finally:
        if sock is not None:
            sock.close()

        if reader is not None:
            reader.close()


def main():
    print("========== BACKPRESSURE TEST ==========")
    print(f"Slow payloads:       {SLOW_COMMANDS}")
    print(f"Payload size:        {SLOW_PAYLOAD_SIZE // 1024} KB each")
    print(f"Total response data: "
          f"{SLOW_COMMANDS * SLOW_PAYLOAD_SIZE // (1024 * 1024)} MB")
    print(f"Client receive buf:  {SLOW_RECEIVE_BUFFER} bytes")

    try:
        slow_success, fast_error = test_slow_client()

        print("\n========== RESULTS ==========")

        if slow_success:
            print("[PASS] Fast client remained responsive")
        else:
            print(f"[FAIL] Fast client: {fast_error}")

        print("[PASS] Slow client received all responses")
        print("[PASS] Slow client payload integrity")
        print("[PASS] All ECHO responses were complete")

        if slow_success:
            print("\nBACKPRESSURE TEST PASSED")
            return 0

        print("\nBACKPRESSURE TEST FAILED")
        return 1

    except Exception as exc:
        print(f"\n[FAIL] Backpressure test: {exc}")
        print("\nBACKPRESSURE TEST FAILED")
        return 1


if __name__ == "__main__":
    sys.exit(main())
