#include <gtest/gtest.h>

#include "paho_mqtt_client.hpp"

// No broker listens on port 1, so these cover how the real client behaves when the
// broker is unreachable; nothing here needs a running Mosquitto.
class PahoMqttClientTest : public ::testing::Test {
 protected:
  PahoMqttClient client_{"tcp://127.0.0.1:1", "smartcoop-unit-test"};
};

TEST_F(PahoMqttClientTest, ConnectFailsWhenTheBrokerIsUnreachable) {
  EXPECT_FALSE(client_.connect());
  EXPECT_FALSE(client_.isConnected());
}

TEST_F(PahoMqttClientTest, PublishAndSubscribeFailWhenNotConnected) {
  EXPECT_FALSE(client_.publish("smartcoop/test", "hello"));
  EXPECT_FALSE(client_.subscribe("smartcoop/test"));
}

TEST_F(PahoMqttClientTest, DisconnectWhenNeverConnectedIsHarmless) {
  client_.disconnect();
  EXPECT_FALSE(client_.isConnected());
}
