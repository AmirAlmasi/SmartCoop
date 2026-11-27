from fastapi import FastAPI, HTTPException, UploadFile, File
import paho.mqtt.client as mqtt
import sqlite3
import shutil
import os

app = FastAPI()

# Ensure an uploads folder exists on your laptop
os.makedirs("received_dbs", exist_ok=True)

# Shared MQTT contract: telemetry is sensors/{temp,lux}; commands are
# actuators/{heater,fan,led}; controller-confirmed states are actuators/{device}/state.
sensor_data = {"temp": None, "lux": None, "heater": "OFF", "fan": "OFF", "led": "OFF"}
ALLOWED_DEVICES = {"heater", "fan", "led"}

def on_connect(client, userdata, flags, rc, properties=None):
    client.subscribe("sensors/#")
    client.subscribe("actuators/+/state")

def on_message(client, userdata, msg):
    parts = msg.topic.split("/")
    if len(parts) == 2 and parts[0] == "sensors":
        sensor_data[parts[1]] = msg.payload.decode()
    elif len(parts) == 3 and parts[0] == "actuators" and parts[2] == "state":
        sensor_data[parts[1]] = msg.payload.decode()

mqtt_client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
mqtt_client.on_connect = on_connect
mqtt_client.on_message = on_message
mqtt_client.connect("localhost", 1883, 60)
mqtt_client.loop_start()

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
def control_device(device: str, state: str):
    if device not in ALLOWED_DEVICES or state.upper() not in {"ON", "OFF"}:
        raise HTTPException(status_code=400, detail="device must be heater, fan, or led and state must be ON or OFF")
    mqtt_client.publish(f"actuators/{device}", state.upper())
    return {"device": device, "requested_state": state.upper()}
