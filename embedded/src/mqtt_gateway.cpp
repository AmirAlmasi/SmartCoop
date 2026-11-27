#include "mqtt_gateway.hpp"

#include <iostream>
#include <sstream>
#include <utility>
#include <regex>
#include <cstdlib>

namespace {
std::string format(double value) {
  std::ostringstream out;
  out.precision(1);
  out << std::fixed << value;
  return out.str();
}
}  // namespace

MqttGateway::MqttGateway(std::unique_ptr<IMqttClient> client, Topics topics,
                         std::chrono::seconds reconnectInterval)
    : client_(std::move(client)), topics_(std::move(topics)), reconnectInterval_(reconnectInterval) {
  client_->setMessageHandler(
      [this](const std::string& topic, const std::string& payload) { onMessage(topic, payload); });
}

MqttGateway::~MqttGateway() { client_->disconnect(); }

bool MqttGateway::ensureConnected(Clock::time_point now) {
  if (client_->isConnected()) return true;
  subscribed_ = false;  // a new session has no subscriptions
  if (nextAttempt_ && now < *nextAttempt_) return false;
  nextAttempt_ = now + reconnectInterval_;
  if (!client_->connect()) {
    std::cerr << "MQTT connect failed" << std::endl;
    return false;
  }
  return true;
}

std::vector<ActuatorCommand> MqttGateway::step(Clock::time_point now) {
  if (ensureConnected(now) && !subscribed_) {
    subscribed_ = client_->subscribe(topics_.heaterSet) && client_->subscribe(topics_.fanSet) &&
                  client_->subscribe(topics_.lightSet) && client_->subscribe(topics_.configSet);
    if (!subscribed_) std::cerr << "MQTT subscribe failed" << std::endl;
    else configPublished_ = true;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return std::exchange(pending_, {});
}

void MqttGateway::publishTemperature(double celsius) {
  client_->publish(topics_.temperature, format(celsius));
}

void MqttGateway::publishLux(double lux) { client_->publish(topics_.lux, format(lux)); }

void MqttGateway::publishActuatorState(Actuator actuator, bool on) {
  const std::string& topic = actuator == Actuator::Heater ? topics_.heaterState
                             : actuator == Actuator::Fan  ? topics_.fanState
                                                          : topics_.lightState;
  client_->publish(topic, on ? "ON" : "OFF");
}

std::optional<CoopConfig> MqttGateway::takeConfigUpdate() { std::lock_guard<std::mutex> lock(mutex_); return std::exchange(configUpdate_, std::nullopt); }
void MqttGateway::publishConfig(const CoopConfig& c) {
  { std::lock_guard<std::mutex> lock(mutex_); currentConfig_ = c; }
  std::ostringstream o; o << "{\"temp_min_c\":" << c.temperatureMinC << ",\"temp_max_c\":" << c.temperatureMaxC << ",\"lux_led_threshold\":" << c.luxLedThreshold << ",\"climate_run_time_s\":" << c.climateRunTime.count() << ",\"manual_override_s\":" << c.manualOverride.count() << ",\"temperature_interval_s\":" << c.temperatureInterval.count() << ",\"light_interval_s\":" << c.lightInterval.count() << ",\"metrics_interval_s\":" << c.metricsInterval.count() << ",\"upload_interval_s\":" << c.uploadInterval.count() << "}"; client_->publish(topics_.configState, o.str());
}
void MqttGateway::onMessage(const std::string& topic, const std::string& payload) {
  if (topic == topics_.configSet) {
    static const std::regex pair(R"json("([a-z_]+)"\s*:\s*(-?[0-9]+(?:\.[0-9]+)?))json");
    CoopConfig candidate; std::smatch m; auto begin=payload.cbegin(); bool any=false;
    { std::lock_guard<std::mutex> lock(mutex_); candidate = currentConfig_; }
    try {
      while (std::regex_search(begin,payload.cend(),m,pair)) { double v=std::stod(m[2]); const auto k=m[1].str(); any=true;
        if(k=="temp_min_c") candidate.temperatureMinC=v; else if(k=="temp_max_c") candidate.temperatureMaxC=v;
        else if(k=="lux_led_threshold") candidate.luxLedThreshold=v; else if(k=="climate_run_time_s") candidate.climateRunTime=std::chrono::seconds((long)v);
        else if(k=="manual_override_s") candidate.manualOverride=std::chrono::seconds((long)v); else if(k=="temperature_interval_s") candidate.temperatureInterval=std::chrono::seconds((long)v);
        else if(k=="light_interval_s") candidate.lightInterval=std::chrono::seconds((long)v); else if(k=="metrics_interval_s") candidate.metricsInterval=std::chrono::seconds((long)v);
        else if(k=="upload_interval_s") candidate.uploadInterval=std::chrono::seconds((long)v); else { any=false; break; }
        begin=m.suffix().first;
      }
      if(any && candidate.temperatureMinC<candidate.temperatureMaxC && candidate.luxLedThreshold>=0 && candidate.climateRunTime.count()>0 && candidate.manualOverride.count()>0 && candidate.temperatureInterval.count()>0 && candidate.lightInterval.count()>0 && candidate.metricsInterval.count()>0 && candidate.uploadInterval.count()>0) { std::lock_guard<std::mutex> lock(mutex_); currentConfig_=candidate; configUpdate_=candidate; }
    } catch (...) { std::cerr << "Ignoring invalid config JSON" << std::endl; }
    return;
  }
  Actuator actuator;
  if (topic == topics_.heaterSet) {
    actuator = Actuator::Heater;
  } else if (topic == topics_.fanSet) {
    actuator = Actuator::Fan;
  } else if (topic == topics_.lightSet) {
    actuator = Actuator::Light;
  } else {
    return;
  }
  const bool on = payload == "ON" || payload.rfind("ON:",0)==0;
  if (!on && payload != "OFF") {
    std::cerr << "Ignoring command '" << payload << "' on " << topic << std::endl;
    return;
  }
  long seconds=0; if(on && payload.size()>3) { try { seconds=std::stol(payload.substr(3)); } catch (...) { return; } }
  std::lock_guard<std::mutex> lock(mutex_);
  pending_.push_back({actuator, on, std::chrono::seconds(seconds)});
}
