#pragma once

#include <string>

namespace smartcoop {

struct MqttTopics {
    std::string base = "smartcoop/group11";

    struct Telemetry {
        std::string temperature = "smartcoop/group11/telemetry/temperature";
        std::string humidity    = "smartcoop/group11/telemetry/humidity";
        std::string light       = "smartcoop/group11/telemetry/light";
    } telemetry;

    struct Status {
        std::string fan    = "smartcoop/group11/status/fan";
        std::string heater = "smartcoop/group11/status/heater";
        std::string led    = "smartcoop/group11/status/led";
        std::string online = "smartcoop/group11/status/online";
    } status;

    struct Command {
        std::string wildcard = "smartcoop/group11/command/+";
        std::string fan      = "smartcoop/group11/command/fan";
        std::string heater   = "smartcoop/group11/command/heater";
        std::string led      = "smartcoop/group11/command/led";
        std::string setpoint = "smartcoop/group11/command/setpoint";
    } command;
};

} // namespace smartcoop