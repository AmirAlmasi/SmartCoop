#include "paho_mqtt_client.hpp"

#include <chrono>

namespace {
constexpr int QOS = 1;
constexpr auto TIMEOUT = std::chrono::seconds(5);
}  // namespace

PahoMqttClient::PahoMqttClient(const std::string& serverUri, const std::string& clientId)
    : client_(serverUri, clientId) {
  client_.set_message_callback([this](mqtt::const_message_ptr msg) {
    if (handler_) handler_(msg->get_topic(), msg->to_string());
  });
}

PahoMqttClient::~PahoMqttClient() { disconnect(); }

bool PahoMqttClient::connect() {
  try {
    auto options = mqtt::connect_options_builder()
                       .clean_session(true)
                       .automatic_reconnect(true)
                       .connect_timeout(TIMEOUT)
                       .finalize();
    return client_.connect(options)->wait_for(TIMEOUT);
  } catch (const mqtt::exception&) {
    return false;
  }
}

void PahoMqttClient::disconnect() {
  if (!client_.is_connected()) return;
  try {
    client_.disconnect()->wait_for(TIMEOUT);
  } catch (const mqtt::exception&) {
  }
}

bool PahoMqttClient::isConnected() const { return client_.is_connected(); }

bool PahoMqttClient::publish(const std::string& topic, const std::string& payload) {
  if (!client_.is_connected()) return false;
  try {
    return client_.publish(topic, payload, QOS, false)->wait_for(TIMEOUT);
  } catch (const mqtt::exception&) {
    return false;
  }
}

bool PahoMqttClient::subscribe(const std::string& topic) {
  if (!client_.is_connected()) return false;
  try {
    return client_.subscribe(topic, QOS)->wait_for(TIMEOUT);
  } catch (const mqtt::exception&) {
    return false;
  }
}

void PahoMqttClient::setMessageHandler(MessageHandler handler) { handler_ = std::move(handler); }
