from contextlib import closing
from pathlib import Path
import json
import os
import shutil
import sqlite3
import time
import uuid

from fastapi import FastAPI, File, Header, HTTPException, UploadFile
import paho.mqtt.client as mqtt

app = FastAPI(title="SmartCoop Ingestion & Telemetry Server")

BASE_DIR = Path(__file__).resolve().parent
INCOMING_DIR = BASE_DIR / "incoming"
ARCHIVE_DIR = BASE_DIR / "archive"
TELEMETRY_DB = BASE_DIR / "telemetry.db"

INCOMING_DIR.mkdir(parents=True, exist_ok=True)
ARCHIVE_DIR.mkdir(parents=True, exist_ok=True)

# --- In-memory live MQTT state ---
latest_state: dict = {
    "sensors": {},
    "actuators": {},
    "config": {},
}


def init_telemetry_db() -> None:
    with closing(sqlite3.connect(TELEMETRY_DB, timeout=10)) as conn:
        conn.execute("PRAGMA journal_mode=WAL;")
        conn.execute("PRAGMA synchronous=NORMAL;")
        conn.execute(
            """
            CREATE TABLE IF NOT EXISTS telemetry (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                device_id TEXT NOT NULL,
                metric TEXT NOT NULL,
                value REAL NOT NULL,
                recorded_at_ms INTEGER NOT NULL,
                batch_id TEXT NOT NULL,
                received_at_ms INTEGER NOT NULL,
                UNIQUE (device_id, metric, recorded_at_ms, batch_id)
            );
            """
        )
        conn.execute(
            "CREATE INDEX IF NOT EXISTS idx_telemetry_device_time ON telemetry (device_id, recorded_at_ms);"
        )
        conn.execute(
            "CREATE INDEX IF NOT EXISTS idx_telemetry_metric_time ON telemetry (metric, recorded_at_ms);"
        )
        conn.commit()


init_telemetry_db()


def on_connect(client, userdata, flags, rc, properties=None):
    client.subscribe("sensors/#")
    client.subscribe("actuators/+/state")
    client.subscribe("smartcoop/config/state")


def on_message(client, userdata, msg):
    payload_str = msg.payload.decode("utf-8", errors="replace")
    try:
        data = json.loads(payload_str)
    except json.JSONDecodeError:
        data = payload_str

    if msg.topic.startswith("sensors/"):
        latest_state["sensors"][msg.topic] = data
    elif msg.topic.startswith("actuators/"):
        latest_state["actuators"][msg.topic] = data
    elif msg.topic == "smartcoop/config/state":
        latest_state["config"] = data


mqtt_client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
mqtt_client.on_connect = on_connect
mqtt_client.on_message = on_message
mqtt_client.connect("localhost", 1883, 60)
mqtt_client.loop_start()


def merge_batch_into_telemetry(batch_path: Path, device_id: str, batch_id: str) -> int:
    received_at_ms = int(time.time() * 1000)
    source_uri = f"file:{batch_path.resolve().as_posix()}?mode=ro"

    with closing(sqlite3.connect(source_uri, uri=True)) as source_conn:
        rows = source_conn.execute(
            "SELECT name, value, recorded_at_ms FROM test ORDER BY recorded_at_ms;"
        ).fetchall()

    with closing(sqlite3.connect(TELEMETRY_DB, timeout=10)) as dest_conn:
        dest_conn.execute("PRAGMA journal_mode=WAL;")
        dest_conn.execute("PRAGMA busy_timeout=5000;")
        dest_conn.execute("PRAGMA synchronous=NORMAL;")
        dest_conn.executemany(
            """
            INSERT OR IGNORE INTO telemetry (
                device_id, metric, value, recorded_at_ms, batch_id, received_at_ms
            ) VALUES (?, ?, ?, ?, ?, ?);
            """,
            [
                (device_id, metric, float(value), int(recorded_at_ms), batch_id, received_at_ms)
                for metric, value, recorded_at_ms in rows
            ],
        )
        dest_conn.commit()

    return len(rows)


@app.get("/status")
def get_status():
    return latest_state


@app.post("/upload", status_code=201)
async def upload_batch(
    file: UploadFile = File(...),
    x_device_id: str = Header(default="group11"),
    x_batch_id: str | None = Header(default=None),
):
    batch_id = x_batch_id or str(uuid.uuid4())
    part_path = INCOMING_DIR / f"{batch_id}.part"
    temp_db_path = INCOMING_DIR / f"{batch_id}.db"

    try:
        # 1. Save uploaded batch to temporary file
        with part_path.open("wb") as target:
            while chunk := await file.read(1024 * 1024):
                target.write(chunk)
            target.flush()
            os.fsync(target.fileno())

        os.replace(part_path, temp_db_path)

        # 2. Open read-only, copy rows into telemetry.db, commit, and close handle
        imported_rows = merge_batch_into_telemetry(temp_db_path, x_device_id, batch_id)

        # 3. Archive processed batch
        archive_name = f"{int(time.time())}_{x_device_id}_{batch_id}.db"
        shutil.move(str(temp_db_path), str(ARCHIVE_DIR / archive_name))

        return {
            "status": "imported",
            "device_id": x_device_id,
            "batch_id": batch_id,
            "imported_rows": imported_rows,
        }

    except Exception as exc:
        for leftover in (part_path, temp_db_path):
            try:
                leftover.unlink(missing_ok=True)
            except OSError:
                pass
        raise HTTPException(status_code=400, detail=f"Batch import failed: {exc}")