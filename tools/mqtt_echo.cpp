// Subscribes to a topic, publishes one message to it and waits for it to come back.
// Usage: mqtt_echo [serverUri] [topic]
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "paho_mqtt_client.hpp"

int main(int argc, char** argv) {
  const std::string uri = argc > 1 ? argv[1] : "tcp://127.0.0.1:1883";
  const std::string topic = argc > 2 ? argv[2] : "smartcoop/echo";

  PahoMqttClient client(uri, "smartcoop-mqtt-echo");
  std::atomic<bool> received{false};
  client.setMessageHandler([&](const std::string& t, const std::string& payload) {
    std::cout << "Received " << t << ": " << payload << std::endl;
    received = true;
  });

  if (!client.connect()) { std::cerr << "Connect failed" << std::endl; return 1; }
  if (!client.subscribe(topic)) { std::cerr << "Subscribe failed" << std::endl; return 1; }
  if (!client.publish(topic, "hello from smart_coop")) { std::cerr << "Publish failed" << std::endl; return 1; }

  for (int i = 0; i < 50 && !received; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  return received ? 0 : 2;
}
