#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <memory>

#include "mock_mqtt_client.hpp"
#include "mqtt_gateway.hpp"

using namespace std::chrono_literals;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::StrictMock;

// Real gateway, mocked MQTT client. 'broker_' tells the mock whether the connection is up.
class MqttGatewayTest : public ::testing::Test {
 protected:
  MqttGatewayTest() {
    auto client = std::make_unique<StrictMock<MockMqttClient>>();
    client_ = client.get();
    EXPECT_CALL(*client_, setMessageHandler(_)).WillOnce([this](IMqttClient::MessageHandler h) {
      deliver_ = std::move(h);
    });
    EXPECT_CALL(*client_, isConnected()).WillRepeatedly([this] { return connected_; });
    EXPECT_CALL(*client_, disconnect()).Times(testing::AnyNumber());
    gateway_ = std::make_unique<MqttGateway>(
        std::move(client),
        MqttGateway::Topics{"t/temp", "t/light", "t/heater/set", "t/fan/set"}, 5s);
  }

  void connectedWithSubscriptions() {
    connected_ = true;
    EXPECT_CALL(*client_, subscribe("t/heater/set")).WillOnce(Return(true));
    EXPECT_CALL(*client_, subscribe("t/fan/set")).WillOnce(Return(true));
    gateway_->step(t0);
  }

  const MqttGateway::Clock::time_point t0 = MqttGateway::Clock::now();
  bool connected_ = false;
  IMqttClient::MessageHandler deliver_;
  StrictMock<MockMqttClient>* client_;
  std::unique_ptr<MqttGateway> gateway_;
};

TEST_F(MqttGatewayTest, PublishesTheTemperatureAndTheLightWithOneDecimal) {
  EXPECT_CALL(*client_, publish("t/temp", "24.5")).WillOnce(Return(true));
  EXPECT_CALL(*client_, publish("t/light", "10.8")).WillOnce(Return(true));

  gateway_->publishTemperature(24.5);
  gateway_->publishLight(10.8333);
}

TEST_F(MqttGatewayTest, ConnectsAndSubscribesToBothActuatorTopicsOnTheFirstStep) {
  EXPECT_CALL(*client_, connect()).WillOnce([this] { return connected_ = true; });
  EXPECT_CALL(*client_, subscribe("t/heater/set")).WillOnce(Return(true));
  EXPECT_CALL(*client_, subscribe("t/fan/set")).WillOnce(Return(true));

  EXPECT_TRUE(gateway_->step(t0).empty());
}

TEST_F(MqttGatewayTest, RetriesAnUnreachableBrokerOnlyEveryReconnectInterval) {
  EXPECT_CALL(*client_, connect()).Times(2).WillRepeatedly(Return(false));

  gateway_->step(t0);
  gateway_->step(t0 + 1s);
  gateway_->step(t0 + 4s);
  gateway_->step(t0 + 5s);  // second attempt
  gateway_->step(t0 + 7s);
}

TEST_F(MqttGatewayTest, SubscribesAgainAfterTheConnectionWasLost) {
  connectedWithSubscriptions();
  connected_ = false;
  EXPECT_CALL(*client_, connect()).WillOnce([this] { return connected_ = true; });
  EXPECT_CALL(*client_, subscribe("t/heater/set")).WillOnce(Return(true));
  EXPECT_CALL(*client_, subscribe("t/fan/set")).WillOnce(Return(true));

  gateway_->step(t0 + 10s);
}

TEST_F(MqttGatewayTest, HandsOutReceivedCommandsInOrderOnlyOnce) {
  connectedWithSubscriptions();
  deliver_("t/heater/set", "ON");
  deliver_("t/fan/set", "OFF");

  const auto commands = gateway_->step(t0 + 1s);
  ASSERT_EQ(commands.size(), 2u);
  EXPECT_EQ(commands[0].actuator, Actuator::Heater);
  EXPECT_TRUE(commands[0].on);
  EXPECT_EQ(commands[1].actuator, Actuator::Fan);
  EXPECT_FALSE(commands[1].on);
  EXPECT_TRUE(gateway_->step(t0 + 2s).empty());
}

TEST_F(MqttGatewayTest, IgnoresUnknownPayloadsAndUnknownTopics) {
  connectedWithSubscriptions();
  ::testing::internal::CaptureStderr();
  deliver_("t/heater/set", "on");
  deliver_("t/heater/set", "");
  deliver_("t/other", "ON");

  EXPECT_TRUE(gateway_->step(t0 + 1s).empty());
  EXPECT_THAT(::testing::internal::GetCapturedStderr(), testing::HasSubstr("Ignoring command"));
}
