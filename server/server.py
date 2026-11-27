from fastapi import FastAPI, UploadFile, File
import paho.mqtt.client as mqtt
import sqlite3
import shutil
import os

app = FastAPI()

# Ensure an uploads folder exists on your laptop
os.makedirs("received_dbs", exist_ok=True)

# In-memory storage for latest values & MQTT states
sensor_data = {"temp": None, "humidity": None, "fan": "OFF", "led": "OFF"}

# MQTT Setup
def on_connect(client, userdata, flags, rc, properties=None):
    client.subscribe("sensors/#")

def on_message(client, userdata, msg):
    topic = msg.topic.split("/")[-1]
    sensor_data[topic] = msg.payload.decode()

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

# Existing HTTP Endpoints
@app.get("/status")
def get_status():
    return sensor_data

@app.post("/control/{device}/{state}")
def control_device(device: str, state: str):
    mqtt_client.publish(f"actuators/{device}", state.upper())
    sensor_data[device] = state.upper()
    return {"device": device, "new_state": state.upper()}
