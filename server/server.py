from fastapi import FastAPI, HTTPException, UploadFile, File
import paho.mqtt.client as mqtt
import sqlite3
import shutil
import os
import json
import threading

app = FastAPI()

# Ensure an uploads folder exists on your laptop
os.makedirs("received_dbs", exist_ok=True)

# Shared MQTT contract: telemetry is sensors/{temp,lux}; commands are
# actuators/{heater,fan,led}; controller-confirmed states are actuators/{device}/state.
sensor_data = {"temp": None, "lux": None, "heater": "OFF", "fan": "OFF", "led": "OFF"}
ALLOWED_DEVICES = {"heater", "fan", "led"}
DEFAULT_CONFIG = {"temp_min_c": 24.0, "temp_max_c": 25.0, "lux_led_threshold": 3.0,
                  "climate_run_time_s": 5, "manual_override_s": 300,
                  "temperature_interval_s": 2, "light_interval_s": 5,
                  "metrics_interval_s": 5, "upload_interval_s": 10}
config_state = DEFAULT_CONFIG.copy()
config_lock = threading.Lock()

def on_connect(client, userdata, flags, rc, properties=None):
    client.subscribe("sensors/#")
    client.subscribe("actuators/+/state")
    client.subscribe("smartcoop/config/state")

def on_message(client, userdata, msg):
    parts = msg.topic.split("/")
    if len(parts) == 2 and parts[0] == "sensors":
        sensor_data[parts[1]] = msg.payload.decode()
    elif len(parts) == 3 and parts[0] == "actuators" and parts[2] == "state":
        sensor_data[parts[1]] = msg.payload.decode()
    elif msg.topic == "smartcoop/config/state":
        try:
            values = json.loads(msg.payload.decode())
            if isinstance(values, dict) and not (set(values) - set(DEFAULT_CONFIG)):
                with config_lock:
                    candidate = config_state.copy()
                    candidate.update(values)
                    if (candidate["temp_min_c"] < candidate["temp_max_c"] and
                        candidate["lux_led_threshold"] >= 0 and
                        all(candidate[k] > 0 for k in DEFAULT_CONFIG if k not in {"temp_min_c", "temp_max_c", "lux_led_threshold"})):
                        config_state.update(values)
        except (ValueError, TypeError):
            pass

mqtt_client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
mqtt_client.on_connect = on_connect
mqtt_client.on_message = on_message
mqtt_client.connect("localhost", 1883, 60)
mqtt_client.loop_start()
mqtt_client.publish("smartcoop/config/set", json.dumps(config_state))

# HTTP Endpoint to receive SQLite files from Raspberry Pi FileSender
@app.post("/upload")
async def receive_database(file: UploadFile = File(...)):
    save_path = os.path.join("received_dbs", file.filename)
    with open(save_path, "wb") as buffer:
        shutil.copyfileobj(file.file, buffer)
    
    # Read the rows sent by SmartCoop's 'test' table
    conn = sqlite3.connect(save_path)
    cursor = conn.cursor()
    cursor.execute("SELECT id, name, value, recorded_at_ms FROM test")
    rows = cursor.fetchall()
    conn.close()
    
    print(f"Received {file.filename} with {len(rows)} rows:", rows)
    return {"status": "ok", "filename": file.filename, "rows_received": len(rows)}

@app.get("/status")
def get_status():
    return sensor_data

@app.post("/control/{device}/{state}")
def control_device(device: str, state: str, duration_s: int | None = None):
    if device not in ALLOWED_DEVICES or state.upper() not in {"ON", "OFF"}:
        raise HTTPException(status_code=400, detail="device must be heater, fan, or led and state must be ON or OFF")
    if duration_s is not None and (state.upper() != "ON" or duration_s <= 0):
        raise HTTPException(status_code=400, detail="duration_s must be positive and only applies to ON")
    payload = f"ON:{duration_s}" if duration_s is not None else state.upper()
    mqtt_client.publish(f"actuators/{device}", payload)
    return {"device": device, "requested_state": payload}


@app.get("/config")
def get_config():
    with config_lock:
        return config_state.copy()

@app.post("/config")
def set_config(values: dict):
    allowed = set(DEFAULT_CONFIG)
    if not values or set(values) - allowed:
        raise HTTPException(status_code=400, detail="unknown or empty configuration")
    with config_lock:
        candidate = config_state.copy()
        for key, value in values.items():
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                raise HTTPException(status_code=400, detail=f"{key} must be numeric")
            if key in {"climate_run_time_s", "manual_override_s", "temperature_interval_s", "light_interval_s", "metrics_interval_s", "upload_interval_s"} and (not isinstance(value, int) or value <= 0):
                raise HTTPException(status_code=400, detail=f"{key} must be a positive integer")
            candidate[key] = value
        if candidate["temp_min_c"] >= candidate["temp_max_c"] or candidate["lux_led_threshold"] < 0 or any(candidate[k] <= 0 for k in allowed if k not in {"temp_min_c", "temp_max_c", "lux_led_threshold"}):
            raise HTTPException(status_code=400, detail="invalid configuration values")
        config_state.update(values)
    mqtt_client.publish("smartcoop/config/set", json.dumps(values))
    return config_state.copy()
