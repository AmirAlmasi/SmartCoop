#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>

#include "mock_climate_controller.hpp"
#include "mock_database_handler.hpp"
#include "mock_gpio_handler.hpp"
#include "mock_light_sensor.hpp"
#include "mock_mqtt_gateway.hpp"
#include "smart_coop.hpp"

using namespace std::chrono_literals;
using ::testing::_;
using ::testing::AnyNumber;
using ::testing::HasSubstr;
using ::testing::InSequence;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::StrictMock;

class SmartCoopTest : public ::testing::Test {
 protected:
  SmartCoopTest() {
    auto gpio = std::make_unique<StrictMock<MockGpioHandler>>();
    auto db = std::make_unique<StrictMock<MockDatabaseHandler>>();
    auto climate = std::make_unique<NiceMock<MockClimateController>>();
    auto light = std::make_unique<NiceMock<MockLightSensor>>();
    auto mqtt = std::make_unique<NiceMock<MockMqttGateway>>();
    gpio_ = gpio.get();
    db_ = db.get();
    climate_ = climate.get();
    light_ = light.get();
    mqtt_ = mqtt.get();
    EXPECT_CALL(*mqtt_, publishActuatorState(_, _)).Times(AnyNumber());
    coop_ = std::make_unique<SmartCoop>(std::move(gpio), std::move(db), std::move(climate), std::move(light), std::move(mqtt), 5s, 5s);
  }

  void allowLedActivity() {
    EXPECT_CALL(*gpio_, setLed(_)).Times(AnyNumber());
    EXPECT_CALL(*db_, setValue("led", _)).Times(AnyNumber());
  }

  // Every handOff() call is counted and answered by 'makeFuture(callIndex)'.
  void handOffReturns(std::function<std::future<void>(int)> makeFuture) {
    EXPECT_CALL(*db_, handOff())
        .WillRepeatedly([this, makeFuture]() { return makeFuture(handOffCalls_++); });
  }

  std::future<void> pendingFuture() {
    promises_.emplace_back();
    return promises_.back().get_future();
  }

  const SmartCoop::Clock::time_point t0 = SmartCoop::Clock::now();
  int handOffCalls_ = 0;
  std::deque<std::promise<void>> promises_;  // outlives coop_ (declared before it)
  StrictMock<MockGpioHandler>* gpio_;
  StrictMock<MockDatabaseHandler>* db_;
  NiceMock<MockClimateController>* climate_;
  NiceMock<MockLightSensor>* light_;
  NiceMock<MockMqttGateway>* mqtt_;
  std::unique_ptr<SmartCoop> coop_;
};

TEST_F(SmartCoopTest, TheLedStaysOffAndItsStateIsBufferedAndPublishedEveryStep) {
  EXPECT_CALL(*db_, setValue("led", 0)).Times(3);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, false)).Times(3);

  coop_->step(t0);
  coop_->step(t0 + 1s);
  coop_->step(t0 + 2s);  // no setLed, no handOff(): the StrictMocks fail the test if called
}

TEST_F(SmartCoopTest, ALightOnCommandSwitchesTheLedOnAndTheStateFollowsUntilAnOffCommand) {
  EXPECT_CALL(*mqtt_, step(_))
      .WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Light, true}}))
      .WillOnce(Return(std::vector<ActuatorCommand>{}))
      .WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Light, false}}));
  EXPECT_CALL(*gpio_, setLed(true)).Times(1);
  EXPECT_CALL(*gpio_, setLed(false)).Times(1);
  EXPECT_CALL(*db_, setValue("led", 1)).Times(2);  // steps 1 and 2
  EXPECT_CALL(*db_, setValue("led", 0)).Times(1);  // step 3
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, true)).Times(2);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, false)).Times(1);

  coop_->step(t0);
  coop_->step(t0 + 1s);
  coop_->step(t0 + 2s);
}

TEST_F(SmartCoopTest, HeaterAndFanCommandsGoToTheClimateControllerNotToTheLed) {
  allowLedActivity();
  EXPECT_CALL(*mqtt_, step(t0)).WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Heater, true}}));
  EXPECT_CALL(*climate_, command(Actuator::Heater, true, t0));
  EXPECT_CALL(*gpio_, setLed(_)).Times(0);

  coop_->step(t0);
}

TEST_F(SmartCoopTest, HandsOffTheBufferOnlyOnceTheIntervalHasPassed) {
  allowLedActivity();
  handOffReturns([this](int) { return pendingFuture(); });

  coop_->step(t0);
  coop_->step(t0 + 4s);
  EXPECT_EQ(handOffCalls_, 0);

  coop_->step(t0 + 5s);
  EXPECT_EQ(handOffCalls_, 1);
}

TEST_F(SmartCoopTest, DoesNotStartAnotherHandOffWhileTheLastOneIsStillRunning) {
  allowLedActivity();
  handOffReturns([this](int) { return pendingFuture(); });

  coop_->step(t0);
  coop_->step(t0 + 5s);
  coop_->step(t0 + 10s);  // interval has passed again but the first upload is not finished
  EXPECT_EQ(handOffCalls_, 1);

  promises_[0].set_value();
  coop_->step(t0 + 11s);
  EXPECT_EQ(handOffCalls_, 2);
}

TEST_F(SmartCoopTest, MeasuresTheIntervalFromTheLastHandOff) {
  allowLedActivity();
  handOffReturns([this](int) {
    auto f = pendingFuture();
    promises_.back().set_value();
    return f;
  });

  coop_->step(t0);
  coop_->step(t0 + 7s);  // late step: hand-off at 7 s
  EXPECT_EQ(handOffCalls_, 1);
  coop_->step(t0 + 11s);  // only 4 s since the last one
  EXPECT_EQ(handOffCalls_, 1);
  coop_->step(t0 + 12s);
  EXPECT_EQ(handOffCalls_, 2);
}

TEST_F(SmartCoopTest, ReportsAFailedUploadAndKeepsRunning) {
  allowLedActivity();
  handOffReturns([this](int call) {
    auto f = pendingFuture();
    if (call == 0) promises_.back().set_exception(std::make_exception_ptr(std::runtime_error("disk full")));
    return f;
  });

  coop_->step(t0);
  coop_->step(t0 + 5s);
  ::testing::internal::CaptureStderr();
  EXPECT_NO_THROW(coop_->step(t0 + 6s));
  const std::string err = ::testing::internal::GetCapturedStderr();
  EXPECT_THAT(err, HasSubstr("Database upload failed"));
  EXPECT_THAT(err, HasSubstr("disk full"));

  coop_->step(t0 + 10s);
  EXPECT_EQ(handOffCalls_, 2);  // loop carried on and handed off again
}

TEST_F(SmartCoopTest, AnEmptyHandOffDoesNotMakeTheLoopHandOffOnEveryStep) {
  allowLedActivity();
  handOffReturns([](int) { return std::future<void>{}; });  // nothing was buffered

  coop_->step(t0);
  coop_->step(t0 + 5s);
  coop_->step(t0 + 6s);
  coop_->step(t0 + 9s);
  EXPECT_EQ(handOffCalls_, 1);
  coop_->step(t0 + 10s);
  EXPECT_EQ(handOffCalls_, 2);
}

TEST_F(SmartCoopTest, EveryStepRunsTheClimateControlWithTheCurrentTime) {
  allowLedActivity();
  EXPECT_CALL(*climate_, step(t0)).Times(1);
  EXPECT_CALL(*climate_, step(t0 + 1s)).Times(1);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, BuffersTheTemperatureInTenthsOfADegreeWhenItWasRead) {
  allowLedActivity();
  EXPECT_CALL(*climate_, step(_)).WillRepeatedly(Return(24.6));
  EXPECT_CALL(*db_, setValue("temperature_x10", 246)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, BuffersNoTemperatureWhenTheSensorCouldNotBeRead) {
  allowLedActivity();  // StrictMock db: a temperature value would fail the test
  EXPECT_CALL(*climate_, step(_)).WillRepeatedly(Return(std::nullopt));

  coop_->step(t0);
}

TEST_F(SmartCoopTest, WhenTheLoopIsStoppedTheLedHeaterAndFanAreSwitchedOffExplicitly) {
  std::atomic<bool> keepRunning{true};
  InSequence seq;
  EXPECT_CALL(*db_, setValue("led", 0));
  EXPECT_CALL(*climate_, step(_)).WillOnce([&](SmartCoop::Clock::time_point) -> std::optional<double> {
    keepRunning = false;  // Ctrl+C
    return std::nullopt;
  });
  EXPECT_CALL(*gpio_, setLed(false));
  EXPECT_CALL(*climate_, shutdown());

  coop_->run(keepRunning);
}

TEST_F(SmartCoopTest, ActuatorsAreSwitchedOffEvenWhenTheLoopEndsWithAnError) {
  std::atomic<bool> keepRunning{true};
  InSequence seq;
  EXPECT_CALL(*db_, setValue("led", 0));
  EXPECT_CALL(*climate_, step(_)).WillOnce([](SmartCoop::Clock::time_point) -> std::optional<double> {
    throw std::runtime_error("sensor exploded");
  });
  EXPECT_CALL(*gpio_, setLed(false));
  EXPECT_CALL(*climate_, shutdown());

  EXPECT_THROW(coop_->run(keepRunning), std::runtime_error);
}

TEST_F(SmartCoopTest, TheHeaterAndFanAreStillSwitchedOffWhenTheLedCannotBe) {
  std::atomic<bool> keepRunning{false};  // stopped before the first step
  EXPECT_CALL(*gpio_, setLed(false)).WillOnce([](bool) { throw std::runtime_error("gpio gone"); });
  EXPECT_CALL(*climate_, shutdown());

  ::testing::internal::CaptureStderr();
  coop_->run(keepRunning);
  EXPECT_THAT(::testing::internal::GetCapturedStderr(), HasSubstr("LED switch-off failed"));
}

TEST_F(SmartCoopTest, ReadsTheLightRightAwayAndThenOnlyEveryFiveSeconds) {
  allowLedActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*light_, readLux()).Times(3).WillRepeatedly(Return(300.0));
  EXPECT_CALL(*db_, setValue("lux", 300)).Times(3);

  coop_->step(t0);       // first step reads
  coop_->step(t0 + 1s);
  coop_->step(t0 + 4s);
  coop_->step(t0 + 5s);  // 5 s later
  coop_->step(t0 + 7s);
  coop_->step(t0 + 10s);
}

TEST_F(SmartCoopTest, BuffersTheLightRoundedToWholeLux) {
  allowLedActivity();
  EXPECT_CALL(*light_, readLux()).WillOnce(Return(1966.7));
  EXPECT_CALL(*db_, setValue("lux", 1967));

  coop_->step(t0);
}

TEST_F(SmartCoopTest, AFailedLightReadBuffersNothingAndIsNotRetriedBeforeTheInterval) {
  allowLedActivity();  // StrictMock db: a lux value would fail the test
  EXPECT_CALL(*light_, readLux()).Times(1).WillOnce(Return(std::nullopt));

  ::testing::internal::CaptureStderr();
  coop_->step(t0);
  coop_->step(t0 + 1s);
  EXPECT_THAT(::testing::internal::GetCapturedStderr(), HasSubstr("Light read failed"));
}

TEST_F(SmartCoopTest, PublishesEachTemperatureReadingToMqtt) {
  allowLedActivity();
  EXPECT_CALL(*db_, setValue("temperature_x10", _)).Times(AnyNumber());
  EXPECT_CALL(*climate_, step(_)).WillOnce(Return(23.4)).WillOnce(Return(std::nullopt));
  EXPECT_CALL(*mqtt_, publishTemperature(23.4)).Times(1);  // nothing for the failed read

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, PublishesTheLightToMqttEveryTimeItIsRead) {
  allowLedActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*light_, readLux()).WillRepeatedly(Return(300.0));
  EXPECT_CALL(*db_, setValue("lux", 300)).Times(AnyNumber());
  EXPECT_CALL(*mqtt_, publishLux(300.0)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);  // not due yet
  coop_->step(t0 + 5s);
}

TEST_F(SmartCoopTest, AppliesReceivedActuatorCommandsToTheClimateController) {
  allowLedActivity();
  EXPECT_CALL(*mqtt_, step(t0)).WillOnce(Return(std::vector<ActuatorCommand>{
      {Actuator::Heater, true}, {Actuator::Fan, false}}));
  EXPECT_CALL(*climate_, command(Actuator::Heater, true, t0));
  EXPECT_CALL(*climate_, command(Actuator::Fan, false, t0));

  coop_->step(t0);
}

TEST_F(SmartCoopTest, PublishesTheStateOfTheHeaterTheFanAndTheLedEveryStep) {
  allowLedActivity();
  EXPECT_CALL(*climate_, isOn(Actuator::Heater)).WillRepeatedly(Return(true));
  EXPECT_CALL(*climate_, isOn(Actuator::Fan)).WillRepeatedly(Return(false));
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Heater, true)).Times(2);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Fan, false)).Times(2);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, false)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}
