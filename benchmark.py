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

def benchmark_phase(name, sock, reader, commands, validate_response):
    latencies = []
    errors = []

    attempted = 0
    completed = 0
    successful = 0
    failed = 0

    phase_start = time.perf_counter_ns()

    for i, command in enumerate(commands):
        attempted += 1
        command_start = time.perf_counter_ns()

        try:
            sock.sendall(command)
            response = read_response(reader)

        except Exception as exc:
            failed += 1
            errors.append(f"Command {i}: {exc}")
            break

        command_end = time.perf_counter_ns()

        latency = command_end - command_start
        latencies.append(latency)
        completed += 1

        try:
            if validate_response(response):
                successful += 1
            else:
                failed += 1
                errors.append(
                    f"Command {i}: Unexpected response: {response!r}"
                )

        except Exception as exc:
            failed += 1
            errors.append(f"Command {i}: Validation error: {exc}")

    phase_end = time.perf_counter_ns()

    elapsed_ns = phase_end - phase_start
    elapsed_seconds = elapsed_ns / 1_000_000_000

    sorted_latencies = sorted(latencies)

    def percentile(p):
        if not sorted_latencies:
            return None

        index = math.ceil(p * len(sorted_latencies)) - 1
        return sorted_latencies[index] / 1000

    average_latency = (
        sum(latencies) / len(latencies) / 1000
        if latencies else None
    )

    throughput = (
        completed / elapsed_seconds
        if elapsed_seconds > 0 else 0
    )

    results = {
        "name": name,
        "attempted": attempted,
        "completed": completed,
        "successful": successful,
        "failed": failed,
        "elapsed_seconds": elapsed_seconds,
        "throughput": throughput,
        "average_latency_us": average_latency,
        "p50_us": percentile(0.50),
        "p95_us": percentile(0.95),
        "p99_us": percentile(0.99),
        "errors": errors
    }

    print(f"\n========== {name} ==========")
    print(f"Attempted:   {attempted}")
    print(f"Completed:   {completed}")
    print(f"Successful:  {successful}")
    print(f"Failed:      {failed}")
    print(f"Elapsed:     {elapsed_seconds:.4f} seconds")
    print(f"Throughput:  {throughput:.2f} ops/sec")

    if average_latency is not None:
        print(f"Average:     {average_latency:.2f} us")
        print(f"p50:         {percentile(0.50):.2f} us")
        print(f"p95:         {percentile(0.95):.2f} us")
        print(f"p99:         {percentile(0.99):.2f} us")

    for error in errors[:10]:
        print(f"ERROR: {error}")

    return results



def benchmark_pipeline_phase(name, sock, reader, commands, validate_response, batch_size=100):
    if batch_size <= 0:
        raise ValueError("batch_size must be positive")

    batches = []

    for i in range(0, len(commands), batch_size):
        batch_commands = commands[i:i + batch_size]
        batch_data = b"".join(batch_commands)
        batches.append((batch_commands, batch_data))

    batch_latencies = []
    amortized_latencies = []
    errors = []

    attempted = 0
    completed = 0
    successful = 0
    failed = 0

    phase_start = time.perf_counter_ns()

    for batch_index, (batch_commands, batch_data) in enumerate(batches):
        current_batch_size = len(batch_commands)

        attempted += current_batch_size
        batch_start = time.perf_counter_ns()

        try:
            sock.sendall(batch_data)

        except Exception as exc:
            failed += current_batch_size
            errors.append(
                f"Batch {batch_index}: Send failed: {exc}"
            )
            break

        batch_completed = 0

        try:
            for command_index in range(current_batch_size):
                response = read_response(reader)
                batch_completed += 1
                completed += 1

                try:
                    if validate_response(response):
                        successful += 1
                    else:
                        failed += 1
                        errors.append(
                            f"Batch {batch_index}, command {command_index}: "
                            f"Unexpected response: {response!r}"
                        )

                except Exception as exc:
                    failed += 1
                    errors.append(
                        f"Batch {batch_index}, command {command_index}: "
                        f"Validation failed: {exc}"
                    )

        except Exception as exc:
            missing = current_batch_size - batch_completed
            failed += missing

            errors.append(
                f"Batch {batch_index}: Response reading failed: {exc}"
            )
            break

        batch_end = time.perf_counter_ns()

        batch_latency = batch_end - batch_start

        batch_latencies.append(batch_latency / 1000)

        amortized_latencies.append(
            batch_latency / current_batch_size / 1000
        )

    phase_end = time.perf_counter_ns()

    elapsed_ns = phase_end - phase_start
    elapsed_seconds = elapsed_ns / 1_000_000_000

    def percentile(values, p):
        if not values:
            return None

        sorted_values = sorted(values)

        index = math.ceil(p * len(sorted_values)) - 1

        return sorted_values[index]

    average_batch_latency = (
        sum(batch_latencies) / len(batch_latencies)
        if batch_latencies else None
    )

    average_amortized_latency = (
        sum(
            latency * len(batch_commands)
            for latency, (batch_commands, _) in zip(
                amortized_latencies,
                batches
            )
        ) / sum(
            len(batch_commands)
            for batch_commands, _ in batches[:len(amortized_latencies)]
        )
        if amortized_latencies else None
    )

    throughput = (
        successful / elapsed_seconds
        if elapsed_seconds > 0 else 0
    )

    results = {
        "name": name,
        "attempted": attempted,
        "completed": completed,
        "successful": successful,
        "failed": failed,
        "elapsed_seconds": elapsed_seconds,
        "throughput": throughput,
        "average_batch_latency_us": average_batch_latency,
        "p50_batch_us": percentile(batch_latencies, 0.50),
        "p95_batch_us": percentile(batch_latencies, 0.95),
        "p99_batch_us": percentile(batch_latencies, 0.99),
        "average_amortized_latency_us": average_amortized_latency,
        "p50_amortized_us": percentile(amortized_latencies, 0.50),
        "p95_amortized_us": percentile(amortized_latencies, 0.95),
        "p99_amortized_us": percentile(amortized_latencies, 0.99),
        "errors": errors
    }

    print(f"\n========== PIPELINED {name} ==========")
    print(f"Batch size:              {batch_size}")
    print(f"Batches completed:       {len(batch_latencies)}")
    print(f"Attempted commands:      {attempted}")
    print(f"Completed commands:      {completed}")
    print(f"Successful commands:     {successful}")
    print(f"Failed commands:         {failed}")
    print(f"Elapsed:                 {elapsed_seconds:.4f} seconds")
    print(f"Throughput:              {throughput:.2f} ops/sec")

    if average_batch_latency is not None:
        print(f"Average batch latency:   {average_batch_latency:.2f} us")
        print(f"Batch p50:               {results['p50_batch_us']:.2f} us")
        print(f"Batch p95:               {results['p95_batch_us']:.2f} us")
        print(f"Batch p99:               {results['p99_batch_us']:.2f} us")

        print(
            f"Amortized command latency: "
            f"{average_amortized_latency:.2f} us"
        )

    for error in errors[:10]:
        print(f"ERROR: {error}")

    return results


def main():
    HOST = "127.0.0.1"
    PORT = 1234

    NUM_COMMANDS = 10_000
    BATCH_SIZE = 100
    SOCKET_TIMEOUT = 30

    run_id = uuid.uuid4().hex

    # Generate unique keys and values.
    keys = [
        f"pipeline_benchmark:{run_id}:{i}"
        for i in range(NUM_COMMANDS)
    ]

    values = [
        f"value:{run_id}:{i}"
        for i in range(NUM_COMMANDS)
    ]

    # Prepare commands before benchmarking.
    ping_commands = [
        encode_command("PING")
        for _ in range(NUM_COMMANDS)
    ]

    set_commands = [
        encode_command("SET", key, value)
        for key, value in zip(keys, values)
    ]

    get_commands = [
        encode_command("GET", key)
        for key in keys
    ]

    # Response validators.
    validate_ping = lambda response: response == (b"+", b"PONG")
    validate_set = lambda response: response == (b"+", b"OK")

    get_index = 0

    def validate_get(response):
        nonlocal get_index

        expected = values[get_index].encode("utf-8")
        get_index += 1

        return response == (b"$", expected)

    results = []

    sock = None
    reader = None

    try:
        print("Connecting to MyRedis...")

        sock = socket.create_connection(
            (HOST, PORT),
            timeout=SOCKET_TIMEOUT
        )

        sock.settimeout(SOCKET_TIMEOUT)
        reader = sock.makefile("rb")

        print("Connected successfully.")
        print(f"Commands per workload: {NUM_COMMANDS:,}")
        print(f"Batch size: {BATCH_SIZE}")
        print(f"Total batches per workload: {NUM_COMMANDS // BATCH_SIZE}")

        # Workload 1: PING
        ping_result = benchmark_pipeline_phase(
            "PING",
            sock,
            reader,
            ping_commands,
            validate_ping,
            batch_size=BATCH_SIZE
        )

        results.append(ping_result)

        if ping_result["completed"] != NUM_COMMANDS:
            raise RuntimeError("PING workload terminated prematurely")

        # Workload 2: SET
        set_result = benchmark_pipeline_phase(
            "SET",
            sock,
            reader,
            set_commands,
            validate_set,
            batch_size=BATCH_SIZE
        )

        results.append(set_result)

        if set_result["completed"] != NUM_COMMANDS:
            raise RuntimeError("SET workload terminated prematurely")

        # Workload 3: GET
        get_result = benchmark_pipeline_phase(
            "GET",
            sock,
            reader,
            get_commands,
            validate_get,
            batch_size=BATCH_SIZE
        )

        results.append(get_result)

        if get_result["completed"] != NUM_COMMANDS:
            raise RuntimeError("GET workload terminated prematurely")

    except Exception as exc:
        print(f"\nBenchmark failed: {exc}")

    finally:
        if reader is not None:
            reader.close()

        if sock is not None:
            sock.close()

    # Final summary.
    print("\n========== PIPELINED BENCHMARK SUMMARY ==========")

    total_attempted = sum(r["attempted"] for r in results)
    total_successful = sum(r["successful"] for r in results)
    total_failed = sum(r["failed"] for r in results)

    for result in results:
        print(
            f"{result['name']}: "
            f"{result['successful']:,}/{result['attempted']:,} successful"
        )

        print(f"  Throughput: {result['throughput']:.2f} ops/sec")

        if result["average_amortized_latency_us"] is not None:
            print(
                f"  Amortized latency: "
                f"{result['average_amortized_latency_us']:.2f} us"
            )

    print("-----------------------------------------------")
    print(f"Total attempted:  {total_attempted:,}")
    print(f"Total successful: {total_successful:,}")
    print(f"Total failed:     {total_failed:,}")
    print("================================================")

    if (
        len(results) == 3
        and total_attempted == NUM_COMMANDS * 3
        and total_successful == NUM_COMMANDS * 3
        and total_failed == 0
    ):
        print("PIPELINED BENCHMARK COMPLETED SUCCESSFULLY")
        return 0

    print("PIPELINED BENCHMARK FAILED")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())