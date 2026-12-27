import socket
import threading
import time
import secrets
import uuid
from concurrent.futures import ThreadPoolExecutor
import math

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

def benchmark_pipeline_phase(name, socket, reader, commands, validator, size):
    latencies = []
    errors = []

    attempted = 0
    completed = 0
    successful = 0
    failed = 0

    phase_start = time.perf_counter_ns()

    for i in range (0, commands.size(), 100):
        