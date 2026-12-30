#!/usr/bin/env python3
"""Async authenticated ChatServer scale test with optional message traffic."""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import struct
import sys
import time
import uuid
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import load_im

try:
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import padding
except ImportError:
    distro_packages = Path("/usr/lib/python3/dist-packages")
    if distro_packages.is_dir():
        sys.path.append(str(distro_packages))
    try:
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import padding
    except ImportError:
        hashes = serialization = padding = None

HEADER = struct.Struct("!hhi")


def mint_token(uid: int, kid: str, key_path: str, private_key=None) -> str:
    now = int(time.time())
    header = {"alg": "RS256", "kid": kid, "typ": "JWT"}
    payload = {
        "iss": "im-gate", "aud": "im-backend", "sub": str(uid),
        "iat": now, "exp": now + 7200, "jti": uuid.uuid4().hex,
        "scope": "im.friend im.message",
    }
    signing_input = (
        load_im.b64url(json.dumps(header, separators=(",", ":")).encode())
        + "."
        + load_im.b64url(json.dumps(payload, separators=(",", ":")).encode())
    )
    if private_key is None or hashes is None:
        return load_im.mint_token(key_path, uid, kid, ttl=7200)
    signature = private_key.sign(signing_input.encode(), padding.PKCS1v15(), hashes.SHA256())
    return signing_input + "." + load_im.b64url(signature)


async def read_packet(reader: asyncio.StreamReader) -> tuple[int, dict]:
    header = await reader.readexactly(HEADER.size)
    msg_id, _flags, length = HEADER.unpack(header)
    if length < 0 or length > 64 * 1024:
        raise ValueError(f"invalid frame length: {length}")
    return msg_id, json.loads((await reader.readexactly(length)).decode())


def write_packet(writer: asyncio.StreamWriter, msg_id: int, payload: dict) -> None:
    body = json.dumps(payload, separators=(",", ":")).encode()
    writer.write(HEADER.pack(msg_id, 0, len(body)) + body)


async def login_one(args, semaphore: asyncio.Semaphore, uid: int,
                    token: str):
    async with semaphore:
        try:
            reader, writer = await asyncio.wait_for(
                asyncio.open_connection(args.host, args.port), timeout=10)
            write_packet(writer, load_im.MSG_CHAT_LOGIN,
                         {"uid": uid, "access_token": token})
            msg_id, response = await asyncio.wait_for(read_packet(reader), timeout=10)
            if msg_id != load_im.MSG_CHAT_LOGIN_RSP or response.get("error") != 0:
                writer.close()
                await writer.wait_closed()
                return uid, None, f"login_rejected:{response.get('error')}"
            return uid, (reader, writer), ""
        except Exception as exc:  # noqa: BLE001
            return uid, None, type(exc).__name__


async def message_sender(args, uid: int, reader: asyncio.StreamReader,
                         writer: asyncio.StreamWriter, sender_count: int,
                         controller: dict) -> None:
    current_phase = None
    next_send = 0.0
    while True:
        phase = controller["phase"]
        if phase is None:
            await asyncio.sleep(0.01)
            continue
        if phase is not current_phase:
            current_phase = phase
            next_send = time.perf_counter()
        now = time.perf_counter()
        if now >= phase["stop_at"]:
            await asyncio.sleep(0.01)
            continue
        await asyncio.sleep(max(0.0, next_send - now))
        if time.perf_counter() >= phase["stop_at"]:
            continue
        next_send += sender_count / phase["rate"]
        client_msg_id = uuid.uuid4().hex
        started = time.perf_counter()
        phase["sent"] += 1
        phase["inflight"] += 1
        write_packet(writer, load_im.ID_TEXT_CHAT_MSG_REQ,
                     load_im.make_text_payload(uid, args.peer, "scale-load", client_msg_id))
        try:
            await writer.drain()
            msg_id, response = await asyncio.wait_for(read_packet(reader), timeout=10)
            if msg_id == load_im.ID_TEXT_CHAT_MSG_RSP and response.get("error") == 0:
                phase["acked"] += 1
                phase["latencies"].add_latency(time.perf_counter() - started)
            else:
                phase["errors"] += 1
        except Exception:
            phase["errors"] += 1
            return
        finally:
            phase["inflight"] -= 1


async def watch_idle(reader: asyncio.StreamReader) -> str:
    try:
        data = await reader.read(1)
        return "peer_closed" if not data else "unexpected_data"
    except Exception as exc:  # noqa: BLE001
        return type(exc).__name__


def mysql_snapshot() -> dict:
    connection = load_im.pymysql.connect(
        host=os.getenv("IM_DB_HOST", "127.0.0.1"),
        port=int(os.getenv("IM_DB_PORT", "13306")),
        user=os.getenv("IM_DB_USER", "chatuser"),
        password=os.getenv("IM_DB_PASSWORD", "test"),
        database=os.getenv("IM_DB_SCHEMA", "chat_system_test"),
        connect_timeout=3,
    )
    try:
        with connection.cursor() as cursor:
            cursor.execute(
                "SHOW GLOBAL STATUS WHERE Variable_name IN "
                "('Questions','Com_commit','Threads_connected',"
                "'Innodb_os_log_fsyncs','Innodb_log_waits')")
            status = {name: int(value) for name, value in cursor.fetchall()}
            cursor.execute("SELECT COUNT(*) FROM outbox WHERE status=0")
            status["outbox_pending"] = int(cursor.fetchone()[0])
            return status
    finally:
        connection.close()


def new_phase(rate: float, seconds: float, measured: bool) -> dict:
    return {
        "rate": rate,
        "stop_at": time.perf_counter() + seconds,
        "measured": measured,
        "sent": 0,
        "acked": 0,
        "errors": 0,
        "inflight": 0,
        "latencies": load_im.Stats(),
    }


async def drain_phase(phase: dict) -> None:
    while phase["inflight"]:
        await asyncio.sleep(0.001)


async def run_rate_stages(args, senders: int, established: list) -> list[dict]:
    controller = {"phase": None}
    tasks = [asyncio.create_task(message_sender(
        args, uid, reader, writer, senders, controller))
        for uid, (reader, writer) in established[:senders]]
    stages = []
    try:
        for rate in args.rates:
            warmup = new_phase(rate, args.warmup, False)
            controller["phase"] = warmup
            await asyncio.sleep(args.warmup)
            controller["phase"] = None
            await drain_phase(warmup)

            before = mysql_snapshot()
            chat_before = load_im.read_proc(args.pid) if args.pid else None
            client_before = load_im.read_proc(os.getpid())
            mysql_before = load_im.read_proc(args.mysql_pid) if args.mysql_pid else None
            measured_at = time.perf_counter()
            measurement = new_phase(rate, args.stage_duration, True)
            controller["phase"] = measurement
            await asyncio.sleep(args.stage_duration)
            controller["phase"] = None
            await drain_phase(measurement)
            measured_elapsed = time.perf_counter() - measured_at
            chat_after = load_im.read_proc(args.pid) if args.pid else None
            client_after = load_im.read_proc(os.getpid())
            mysql_after = load_im.read_proc(args.mysql_pid) if args.mysql_pid else None
            after = mysql_snapshot()
            latency = measurement["latencies"]
            resource_delta = {}
            if chat_before and chat_after:
                resource_delta = {
                    "chat_cpu_pct": round(
                        100 * (chat_after[0] - chat_before[0]) / measured_elapsed, 1),
                    "chat_rss_mb_end": round(chat_after[1] / 1024 / 1024, 1),
                }
            resource_delta["load_client_cpu_pct"] = round(
                100 * (client_after[0] - client_before[0]) / measured_elapsed, 1)
            if mysql_before and mysql_after:
                resource_delta["mysql_cpu_pct"] = round(
                    100 * (mysql_after[0] - mysql_before[0]) / measured_elapsed, 1)
                resource_delta["mysql_rss_mb_end"] = round(
                    mysql_after[1] / 1024 / 1024, 1)
            stages.append({
                "target_msg_s": rate,
                "duration_s": args.stage_duration,
                "sent": measurement["sent"],
                "acked": measurement["acked"],
                "actual_msg_s": round(measurement["acked"] / args.stage_duration, 2),
                "errors": measurement["errors"],
                "ack_p50_ms": round(load_im.percentile(latency.latencies, .50) * 1000, 2),
                "ack_p95_ms": round(load_im.percentile(latency.latencies, .95) * 1000, 2),
                "ack_p99_ms": round(load_im.percentile(latency.latencies, .99) * 1000, 2),
                "mysql_delta": {key: after.get(key, 0) - before.get(key, 0)
                                for key in ("Questions", "Com_commit",
                                            "Innodb_os_log_fsyncs", "Innodb_log_waits")},
                "mysql_threads_connected_end": after["Threads_connected"],
                "mysql_questions_per_message": round(
                    (after["Questions"] - before["Questions"])
                    / max(1, measurement["acked"]), 2),
                "outbox_pending_start": before["outbox_pending"],
                "outbox_pending_end": after["outbox_pending"],
                "resources": resource_delta,
            })
            print(json.dumps(stages[-1]), flush=True)
    finally:
        controller["phase"] = None
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
    return stages


async def run(args) -> dict:
    sampler = load_im.Sampler({"chat": args.pid} if args.pid else {})
    sampler.start()
    load_im.ensure_users(args.connections, args.start_uid, "scale", args.password)
    private_key = None
    if serialization is not None:
        private_key = serialization.load_pem_private_key(
            Path(args.key).read_bytes(), password=None)
    tokens = [mint_token(args.start_uid + i, args.kid, args.key, private_key)
              for i in range(args.connections)]
    semaphore = asyncio.Semaphore(args.connect_concurrency)
    started_connect = time.perf_counter()
    sessions = await asyncio.gather(*(
        login_one(args, semaphore, args.start_uid + i, tokens[i])
        for i in range(args.connections)))
    connect_elapsed = time.perf_counter() - started_connect
    established = [(uid, session) for uid, session, error in sessions if session]
    errors: dict[str, int] = {}
    for _uid, session, error in sessions:
        if error:
            errors[error] = errors.get(error, 0) + 1

    send_count = min(args.senders, len(established))
    idle_tasks = []
    active_senders = args.rates is not None or args.message_rate > 0
    for index, (_uid, (reader, _writer)) in enumerate(established):
        if not (active_senders and index < send_count):
            idle_tasks.append(asyncio.create_task(watch_idle(reader)))

    stages = []
    if args.rates:
        stages = await run_rate_stages(args, send_count, established)
        hold_duration = len(args.rates) * (args.warmup + args.stage_duration)
        message_errors = sum(stage["errors"] for stage in stages)
        messages_acked = sum(stage["acked"] for stage in stages)
    else:
        controller = {"phase": None}
        send_tasks = [asyncio.create_task(message_sender(
            args, uid, reader, writer, send_count, controller))
            for uid, (reader, writer) in established[:send_count]] if active_senders else []
        phase = new_phase(args.message_rate, args.duration, True)
        controller["phase"] = phase
        await asyncio.sleep(args.duration)
        controller["phase"] = None
        await drain_phase(phase)
        for task in send_tasks:
            task.cancel()
        await asyncio.gather(*send_tasks, return_exceptions=True)
        latency = phase["latencies"]
        stages = [{
            "target_msg_s": args.message_rate,
            "duration_s": args.duration,
            "sent": phase["sent"],
            "acked": phase["acked"],
            "actual_msg_s": round(phase["acked"] / args.duration, 2),
            "errors": phase["errors"],
            "ack_p50_ms": round(load_im.percentile(latency.latencies, .50) * 1000, 2),
            "ack_p95_ms": round(load_im.percentile(latency.latencies, .95) * 1000, 2),
            "ack_p99_ms": round(load_im.percentile(latency.latencies, .99) * 1000, 2),
        }]
        hold_duration = args.duration
        message_errors = phase["errors"]
        messages_acked = phase["acked"]

    idle_alive = sum(not task.done() for task in idle_tasks)
    idle_failures: dict[str, int] = {}
    for task in idle_tasks:
        if task.done() and not task.cancelled():
            failure = task.result()
            idle_failures[failure] = idle_failures.get(failure, 0) + 1
    senders_alive = max(0, send_count - message_errors)
    for task in idle_tasks:
        task.cancel()
    await asyncio.gather(*idle_tasks, return_exceptions=True)
    for _uid, (_reader, writer) in established:
        writer.close()
    await asyncio.gather(*(writer.wait_closed() for _uid, (_reader, writer) in established),
                         return_exceptions=True)
    resources = sampler.stop()

    result = {
        "mode": "scale_connections",
        "requested_connections": args.connections,
        "authenticated_connections": len(established),
        "idle_connections_alive_at_end": idle_alive,
        "senders_alive_at_end": senders_alive,
        "connections_alive_at_end": idle_alive + senders_alive,
        "idle_connection_failures": idle_failures,
        "senders": send_count,
        "message_rate_target_per_s": args.message_rate if not args.rates else None,
        "messages_acked": messages_acked,
        "message_ack_rate_per_s": round(messages_acked / hold_duration, 2),
        "message_errors": message_errors,
        "stages": stages,
        "connect_elapsed_s": round(connect_elapsed, 2),
        "hold_duration_s": hold_duration,
        "errors": errors,
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "host": args.host,
        "port": args.port,
        "resources": resources,
    }
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=18090)
    parser.add_argument("--connections", type=int, default=1000)
    parser.add_argument("--duration", type=float, default=60)
    parser.add_argument("--connect-concurrency", type=int, default=500)
    parser.add_argument("--pid", type=int, default=0)
    parser.add_argument("--mysql-pid", type=int, default=0)
    parser.add_argument("--senders", type=int, default=100)
    parser.add_argument("--message-rate", type=float, default=100)
    parser.add_argument("--rates", help="comma-separated aggregate rates for same-connection stages")
    parser.add_argument("--warmup", type=float, default=30)
    parser.add_argument("--stage-duration", type=float, default=120)
    parser.add_argument("--peer", type=int, default=2)
    parser.add_argument("--start-uid", type=int, default=100000)
    parser.add_argument("--password", default="LoadTest123!")
    parser.add_argument("--kid", default="test-key-1")
    parser.add_argument("--key", default=os.getenv("IM_JWT_KEY", ".run-test/keys/jwt_private.pem"))
    parser.add_argument("--output")
    args = parser.parse_args()
    args.rates = ([float(value) for value in args.rates.split(",")]
                  if args.rates else None)
    if args.connections < 1 or args.duration <= 0 or args.connect_concurrency < 1:
        parser.error("connections, duration and connect-concurrency must be positive")
    if args.senders < 0 or args.message_rate < 0:
        parser.error("senders and message-rate must be non-negative")
    if args.rates and (args.warmup < 0 or args.stage_duration <= 0
                       or not args.rates or min(args.rates) <= 0):
        parser.error("rates must be positive and stage durations valid")
    result = asyncio.run(run(args))
    if args.output:
        Path(args.output).write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False))
    if (result["authenticated_connections"] != args.connections
            or result["connections_alive_at_end"] != args.connections
            or result["message_errors"] or result["idle_connection_failures"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
