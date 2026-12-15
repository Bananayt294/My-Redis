#!/usr/bin/env python3

from __future__ import annotations

import argparse
import select
import socket
import sys
import time

HOST = "127.0.0.1"
PORT = 1234

PING_REQUEST = b"*1\r\n$4\r\nPING\r\n"
PING_RESPONSE = b"+PONG\r\n"


def recv_exact(sock: socket.socket, size: int, timeout: float) -> bytes:
    deadline = time.monotonic() + timeout
    data = bytearray()

    while len(data) < size:
        remaining = deadline - time.monotonic()

        if remaining <= 0:
            raise TimeoutError(
                f"Timed out after receiving {len(data)}/{size} bytes"
            )

        sock.settimeout(remaining)
        chunk = sock.recv(size - len(data))

        if not chunk:
            raise ConnectionError("Server closed the connection")

        data.extend(chunk)

    return bytes(data)


def create_slow_client() -> socket.socket:
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)

    # Keep Client A's receive buffer relatively small.
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 64 * 1024)

    sock.settimeout(5.0)
    sock.connect((HOST, PORT))
    sock.setblocking(False)

    return sock


def send_until_stalled(
    sock: socket.socket,
    payload: bytes,
    stall_seconds: float,
    total_seconds: float,
) -> int:

    view = memoryview(payload)
    offset = 0

    started = time.monotonic()
    last_progress = started
    last_reported_mb = 0

    while offset < len(view):

        now = time.monotonic()

        if now - started >= total_seconds:
            print("Client A: reached the initial-send time limit.")
            break

        wait_for = min(0.2, total_seconds - (now - started))

        _, writable, exceptional = select.select(
            [], [sock], [sock], wait_for
        )

        if exceptional:
            raise ConnectionError("Client A socket became exceptional")

        if not writable:

            if time.monotonic() - last_progress >= stall_seconds:
                print("Client A: sending stalled while not reading responses.")
                break

            continue

        try:
            sent = sock.send(view[offset:offset + 256 * 1024])

        except BlockingIOError:
            continue

        except OSError as exc:
            raise ConnectionError(f"Client A send failed: {exc}") from exc

        if sent == 0:
            raise ConnectionError("Client A connection closed")

        offset += sent
        last_progress = time.monotonic()

        sent_mb = offset // (1024 * 1024)

        if sent_mb > last_reported_mb:
            last_reported_mb = sent_mb

            print(
                f"Client A: submitted {sent_mb} MiB "
                "without reading responses."
            )

    return offset


def test_healthy_client() -> None:
    print("\nTesting Client B...")

    with socket.create_connection((HOST, PORT), timeout=5.0) as sock:

        sock.settimeout(5.0)
        sock.sendall(PING_REQUEST)

        reply = recv_exact(
            sock,
            len(PING_RESPONSE),
            timeout=5.0
        )

    if reply != PING_RESPONSE:
        raise AssertionError(
            f"Client B expected {PING_RESPONSE!r}, received {reply!r}"
        )

    print("Client B: received PONG while Client A was not reading. PASS")


def resume_client_a_and_verify(
    sock: socket.socket,
    payload: bytes,
    already_sent: int,
    expected_responses: int,
    timeout_seconds: float,
) -> None:

    view = memoryview(payload)
    offset = already_sent

    response_buffer = bytearray()
    response_count = 0

    deadline = time.monotonic() + timeout_seconds
    last_reported = 0

    print("\nClient A: starting to read responses...")
    print("Client A: finishing any requests that were not sent earlier.")

    while response_count < expected_responses:

        remaining = deadline - time.monotonic()

        if remaining <= 0:
            raise TimeoutError(
                f"Timed out: received {response_count}/{expected_responses} "
                f"responses; submitted {offset}/{len(payload)} request bytes"
            )

        readable, writable, exceptional = select.select(
            [sock],
            [sock] if offset < len(view) else [],
            [sock],
            min(0.2, remaining),
        )

        if exceptional:
            raise ConnectionError("Client A socket became exceptional")

        # Finish sending any remaining requests.
        if writable:

            try:
                sent = sock.send(view[offset:offset + 256 * 1024])

                if sent == 0:
                    raise ConnectionError("Client A connection closed")

                offset += sent

            except BlockingIOError:
                pass

        # Read available responses.
        if readable:

            chunk = sock.recv(64 * 1024)

            if not chunk:
                raise ConnectionError(
                    f"Client A disconnected after "
                    f"{response_count}/{expected_responses} responses"
                )

            response_buffer.extend(chunk)

            while len(response_buffer) >= len(PING_RESPONSE):

                actual = bytes(
                    response_buffer[:len(PING_RESPONSE)]
                )

                if actual != PING_RESPONSE:
                    preview = bytes(
                        response_buffer[:min(80, len(response_buffer))]
                    )

                    raise AssertionError(
                        f"Unexpected response: {preview!r}"
                    )

                del response_buffer[:len(PING_RESPONSE)]

                response_count += 1

                if response_count - last_reported >= 100_000:
                    last_reported = response_count

                    print(
                        f"Client A: received "
                        f"{response_count:,}/{expected_responses:,} PONGs"
                    )

    if offset != len(view):
        raise AssertionError(
            f"Only submitted {offset}/{len(view)} request bytes"
        )

    if response_buffer:
        raise AssertionError(
            f"Unexpected trailing response bytes: {bytes(response_buffer)!r}"
        )

    print(
        f"Client A: received all {response_count:,} PONG responses. PASS"
    )


def main() -> int:

    parser = argparse.ArgumentParser(
        description="MyRedis backpressure and multi-client stress test"
    )

    parser.add_argument(
        "--commands",
        type=int,
        default=1_000_000,
        help="Number of PING commands (default: 1,000,000)",
    )

    parser.add_argument(
        "--stall-seconds",
        type=float,
        default=2.0,
        help="Seconds without send progress before stopping initial sending",
    )

    parser.add_argument(
        "--send-seconds",
        type=float,
        default=15.0,
        help="Maximum initial sending duration",
    )

    parser.add_argument(
        "--response-seconds",
        type=float,
        default=120.0,
        help="Maximum time to receive all responses",
    )

    args = parser.parse_args()

    if args.commands <= 0:
        parser.error("--commands must be positive")

    if args.stall_seconds <= 0 or args.send_seconds <= 0:
        parser.error("Sending time limits must be positive")

    if args.response_seconds <= 0:
        parser.error("--response-seconds must be positive")

    payload = PING_REQUEST * args.commands

    print("=" * 55)
    print("             MyRedis Stress Test")
    print("=" * 55)

    print(f"Target: {HOST}:{PORT}")
    print(f"Client A commands: {args.commands:,}")
    print(f"Request payload: {len(payload):,} bytes")

    print("\nTest plan:")
    print("1. Client A sends requests without reading responses.")
    print("2. Client B connects and sends PING.")
    print("3. Client A starts reading responses.")
    print("4. Verify all responses from Client A.")

    print("\nStarting test...\n")

    client_a = None

    try:

        # Phase 1: Connect Client A.
        print("[1/3] Connecting Client A...")

        client_a = create_slow_client()

        print("Client A connected.")

        # Phase 2: Send requests without reading.
        print("\n[2/3] Flooding Client A without reading responses...")

        sent = send_until_stalled(
            client_a,
            payload,
            stall_seconds=args.stall_seconds,
            total_seconds=args.send_seconds,
        )

        print(
            f"\nClient A submitted {sent:,}/{len(payload):,} bytes."
        )

        print(
            f"Approximately {sent // len(PING_REQUEST):,} "
            "complete request lengths were submitted."
        )

        # Let the server process incoming data.
        time.sleep(0.5)

        # Phase 3: Verify Client B.
        test_healthy_client()

        # Phase 4: Resume Client A.
        print("\n[3/3] Resuming Client A...")

        resume_client_a_and_verify(
            client_a,
            payload,
            already_sent=sent,
            expected_responses=args.commands,
            timeout_seconds=args.response_seconds,
        )

        print("\n" + "=" * 55)
        print("       BACKPRESSURE TEST PASSED")
        print("=" * 55)

        print("Client B remained responsive.")
        print("Client A received every expected response.")

        print(
            "\nCheck your server's PAUSED and RESUMED logs "
            "to confirm watermark transitions."
        )

        return 0

    except (
        OSError,
        TimeoutError,
        ConnectionError,
        AssertionError,
    ) as exc:

        print(f"\nTEST FAILED: {exc}", file=sys.stderr)
        return 1

    finally:

        if client_a is not None:
            client_a.close()


if __name__ == "__main__":
    raise SystemExit(main())