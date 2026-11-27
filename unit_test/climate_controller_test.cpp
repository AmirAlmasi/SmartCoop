#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>

#include "climate_controller.hpp"
#include "mock_relay.hpp"
#include "mock_temperature_sensor.hpp"

using namespace std::chrono_literals;
using ::testing::_;
using ::testing::InSequence;
using ::testing::StrictMock;

// The object under test is real; sensor and both relays are mocks. The room temperature is
// whatever 'temperature_' says at the moment of each step.
class ClimateControllerTest : public ::testing::Test {
 protected:
  ClimateControllerTest() {
    auto sensor = std::make_unique<StrictMock<MockTemperatureSensor>>();
    auto heater = std::make_unique<StrictMock<MockRelay>>();
    auto fan = std::make_unique<StrictMock<MockRelay>>();
    heater_ = heater.get();
    fan_ = fan.get();
    EXPECT_CALL(*sensor, readCelsius()).WillRepeatedly([this] { return temperature_; });
    controller_ = std::make_unique<ClimateController>(
        std::move(sensor), std::move(heater), std::move(fan),
        ClimateController::Limits{24.0, 25.0, 5s});
  }

  std::optional<double> step(std::chrono::seconds at, std::optional<double> temperature) {
    temperature_ = temperature;
    return controller_->step(t0 + at);
  }

  const ClimateController::Clock::time_point t0 = ClimateController::Clock::now();
  std::optional<double> temperature_;
  StrictMock<MockRelay>* heater_;
  StrictMock<MockRelay>* fan_;
  std::unique_ptr<ClimateController> controller_;
};

TEST_F(ClimateControllerTest, DoesNothingWhileTheTemperatureIsWithinTheLimits) {
  step(0s, 24.0);
  step(1s, 24.5);
  step(2s, 25.0);  // StrictMock: any relay call would fail the test
}

TEST_F(ClimateControllerTest, ReturnsTheTemperatureItRead) {
  EXPECT_EQ(step(0s, 24.5), std::optional<double>(24.5));
  EXPECT_EQ(step(1s, std::nullopt), std::nullopt);
}

TEST_F(ClimateControllerTest, ColdRoomTurnsTheHeaterOnForFiveSecondsThenOff) {
  EXPECT_CALL(*heater_, setOn(true)).Times(1);
  step(0s, 23.5);
  step(1s, 23.6);  // still running: no extra switching
  step(4s, 23.9);

  EXPECT_CALL(*heater_, setOn(false)).Times(1);
  step(5s, 24.5);  // 5 s passed and the room is warm enough
}

TEST_F(ClimateControllerTest, HotRoomTurnsTheFanOnForFiveSecondsThenOff) {
  EXPECT_CALL(*fan_, setOn(true)).Times(1);
  step(0s, 25.5);
  step(3s, 25.4);

  EXPECT_CALL(*fan_, setOn(false)).Times(1);
  step(5s, 24.5);
}

TEST_F(ClimateControllerTest, HeaterIsNotCutEarlyJustBecauseTheRoomIsBackInRange) {
  EXPECT_CALL(*heater_, setOn(true)).Times(1);
  step(0s, 23.0);
  step(1s, 24.2);  // in range after one second, but it was asked to run 5 s
  step(4s, 24.4);
}

TEST_F(ClimateControllerTest, KeepsTheHeaterRunningWithoutSwitchingWhileItIsStillCold) {
  EXPECT_CALL(*heater_, setOn(true)).Times(1);  // one switch-on for the whole cold period
  step(0s, 23.0);
  step(5s, 23.2);   // deadline: still cold, renewed
  step(9s, 23.4);
  step(10s, 23.6);  // renewed again

  EXPECT_CALL(*heater_, setOn(false)).Times(1);
  step(15s, 24.5);
}

TEST_F(ClimateControllerTest, NeverRunsTheHeaterAndTheFanAtTheSameTime) {
  // Overshoot while the heater is on: the heater is switched off before the fan starts.
  EXPECT_CALL(*heater_, setOn(true));
  step(0s, 23.0);

  InSequence seq;
  EXPECT_CALL(*heater_, setOn(false));
  EXPECT_CALL(*fan_, setOn(true));
  step(1s, 25.6);
}

TEST_F(ClimateControllerTest, FanIsSwitchedOffAndHeaterStartsWhenTheRoomTurnsCold) {
  EXPECT_CALL(*fan_, setOn(true));
  step(0s, 25.6);

  InSequence seq;
  EXPECT_CALL(*fan_, setOn(false));
  EXPECT_CALL(*heater_, setOn(true));
  step(1s, 23.5);
}

TEST_F(ClimateControllerTest, AFailedReadNeverStartsADevice) {
  step(0s, std::nullopt);
  step(1s, std::nullopt);
}

TEST_F(ClimateControllerTest, ARunningDeviceStillStopsOnTimeWhenTheSensorFails) {
  EXPECT_CALL(*heater_, setOn(true));
  step(0s, 23.0);
  step(2s, std::nullopt);

  EXPECT_CALL(*heater_, setOn(false));
  step(5s, std::nullopt);  // bounded run time: no reading needed to stop it
}

TEST_F(ClimateControllerTest, ShutdownSwitchesBothDevicesOffEvenWhenNeitherIsRunning) {
  EXPECT_CALL(*heater_, setOn(false)).Times(1);
  EXPECT_CALL(*fan_, setOn(false)).Times(1);
  controller_->shutdown();
}

TEST_F(ClimateControllerTest, ShutdownStopsARunningHeaterAndStartsNothingAfterwards) {
  EXPECT_CALL(*heater_, setOn(true));
  step(0s, 23.0);

  EXPECT_CALL(*heater_, setOn(false)).Times(1);
  EXPECT_CALL(*fan_, setOn(false)).Times(1);
  controller_->shutdown();

  EXPECT_CALL(*heater_, setOn(true));  // the controller knows it is off: a cold reading restarts it
  step(1s, 23.0);
}

TEST_F(ClimateControllerTest, ManualOnKeepsTheHeaterRunningPastTheAutomaticRunTime) {
  EXPECT_CALL(*heater_, setOn(true)).Times(1);
  controller_->command(Actuator::Heater, true, t0);
  step(1s, 24.5);
  step(60s, 24.5);  // would be off by now under automatic control; no relay call expected
}

TEST_F(ClimateControllerTest, ManualOffStopsTheDeviceAndHandsItBackToAutomaticControl) {
  InSequence seq;
  EXPECT_CALL(*fan_, setOn(true));
  EXPECT_CALL(*fan_, setOn(false));
  EXPECT_CALL(*heater_, setOn(true));
  controller_->command(Actuator::Fan, true, t0);
  controller_->command(Actuator::Fan, false, t0 + 1s);
  step(2s, 20.0);  // cold again: automatic control starts the heater
}

TEST_F(ClimateControllerTest, ManualOnSwitchesTheOtherDeviceOffFirst) {
  InSequence seq;
  EXPECT_CALL(*heater_, setOn(true));
  EXPECT_CALL(*heater_, setOn(false));
  EXPECT_CALL(*fan_, setOn(true));
  controller_->command(Actuator::Heater, true, t0);
  controller_->command(Actuator::Fan, true, t0 + 1s);
}

TEST_F(ClimateControllerTest, AutomaticControlDoesNotCutOrBlockAManuallyStartedDevice) {
  EXPECT_CALL(*fan_, setOn(true)).Times(1);
  controller_->command(Actuator::Fan, true, t0);
  step(1s, 20.0);  // cold: the heater must not start while the fan is on, the fan stays on
  step(10s, 20.0);
}

TEST_F(ClimateControllerTest, ManualOffForADeviceThatIsAlreadyOffDoesNothing) {
  controller_->command(Actuator::Heater, false, t0);  // StrictMock: no relay call
}

TEST_F(ClimateControllerTest, ShutdownSwitchesAManuallyStartedDeviceOff) {
  EXPECT_CALL(*heater_, setOn(true));
  controller_->command(Actuator::Heater, true, t0);
  EXPECT_CALL(*heater_, setOn(false));
  EXPECT_CALL(*fan_, setOn(false));
  controller_->shutdown();
}

TEST_F(ClimateControllerTest, ReportsWhichDeviceIsOn) {
  EXPECT_CALL(*heater_, setOn(true));
  EXPECT_CALL(*heater_, setOn(false));
  EXPECT_FALSE(controller_->isOn(Actuator::Heater));

  step(0s, 20.0);
  EXPECT_TRUE(controller_->isOn(Actuator::Heater));
  EXPECT_FALSE(controller_->isOn(Actuator::Fan));
  EXPECT_FALSE(controller_->isOn(Actuator::Light));

  step(6s, 24.5);
  EXPECT_FALSE(controller_->isOn(Actuator::Heater));
}
