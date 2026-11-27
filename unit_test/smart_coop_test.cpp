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
#include "mock_system_metrics.hpp"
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
    auto metrics = std::make_unique<NiceMock<MockSystemMetrics>>();
    gpio_ = gpio.get();
    db_ = db.get();
    climate_ = climate.get();
    light_ = light.get();
    mqtt_ = mqtt.get();
    metrics_ = metrics.get();
    EXPECT_CALL(*mqtt_, publishActuatorState(_, _)).Times(AnyNumber());
    ON_CALL(*mqtt_, takeConfigUpdate()).WillByDefault(Return(std::nullopt));
    coop_ = std::make_unique<SmartCoop>(std::move(gpio), std::move(db), std::move(climate),
                                        std::move(light), std::move(mqtt), std::move(metrics),
                                        SmartCoop::Intervals{5s, 5s, 5s}, [] { CoopConfig c; c.temperatureInterval = 1s; return c; }());
  }

  // Tests that look at specific rows add their own, more specific expectations on top.
  void allowAnyActivity() {
    EXPECT_CALL(*climate_, isOn(_)).Times(AnyNumber());
    EXPECT_CALL(*gpio_, setLed(_)).Times(AnyNumber());
    EXPECT_CALL(*db_, setValue(_, _)).Times(AnyNumber());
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
  NiceMock<MockSystemMetrics>* metrics_;
  std::unique_ptr<SmartCoop> coop_;
};

// ---- actuators -----------------------------------------------------------------------

TEST_F(SmartCoopTest, EveryStepBuffersTheStateOfTheHeaterTheFanAndTheLed) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, isOn(Actuator::Heater)).WillRepeatedly(Return(true));
  EXPECT_CALL(*climate_, isOn(Actuator::Fan)).WillRepeatedly(Return(false));
  EXPECT_CALL(*db_, setValue("heater_on", 1)).Times(2);
  EXPECT_CALL(*db_, setValue("fan_on", 0)).Times(2);
  EXPECT_CALL(*db_, setValue("led_on", 0)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, ASwitchEventIsBufferedOnlyWhenADeviceChangesState) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, isOn(Actuator::Heater))
      .WillOnce(Return(false))
      .WillOnce(Return(true))
      .WillOnce(Return(true))
      .WillOnce(Return(false))
      .WillRepeatedly(Return(false));
  EXPECT_CALL(*db_, setValue("heater_switched", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("heater_switched", 0)).Times(1);
  EXPECT_CALL(*db_, setValue("fan_switched", _)).Times(0);
  EXPECT_CALL(*db_, setValue("led_switched", _)).Times(0);

  for (int i = 0; i < 5; ++i) coop_->step(t0 + std::chrono::seconds(i));
}

TEST_F(SmartCoopTest, AllActuatorStatesAreAlsoPublishedEveryStep) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, isOn(Actuator::Heater)).WillRepeatedly(Return(true));
  EXPECT_CALL(*climate_, isOn(Actuator::Fan)).WillRepeatedly(Return(false));
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Heater, true)).Times(2);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Fan, false)).Times(2);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, false)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, ALightOnCommandSwitchesTheLedOnUntilAnOffCommand) {
  allowAnyActivity();
  EXPECT_CALL(*mqtt_, step(_))
      .WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Light, true}}))
      .WillOnce(Return(std::vector<ActuatorCommand>{}))
      .WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Light, false}}));
  EXPECT_CALL(*gpio_, setLed(true)).Times(1);
  EXPECT_CALL(*gpio_, setLed(false)).Times(1);
  EXPECT_CALL(*db_, setValue("led_on", 1)).Times(2);  // steps 1 and 2
  EXPECT_CALL(*db_, setValue("led_on", 0)).Times(1);  // step 3
  EXPECT_CALL(*db_, setValue("led_switched", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("led_switched", 0)).Times(1);
  EXPECT_CALL(*db_, setValue("cmd_led", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("cmd_led", 0)).Times(1);

  coop_->step(t0);
  coop_->step(t0 + 1s);
  coop_->step(t0 + 2s);
}

TEST_F(SmartCoopTest, HeaterAndFanCommandsGoToTheClimateControllerAndAreBuffered) {
  allowAnyActivity();
  EXPECT_CALL(*mqtt_, step(t0)).WillOnce(Return(std::vector<ActuatorCommand>{
      {Actuator::Heater, true}, {Actuator::Fan, false}}));
  EXPECT_CALL(*climate_, command(Actuator::Heater, true, t0, std::chrono::duration_cast<SmartCoop::Clock::duration>(300s)));
  EXPECT_CALL(*climate_, command(Actuator::Fan, false, t0, SmartCoop::Clock::duration::zero()));
  EXPECT_CALL(*gpio_, setLed(_)).Times(0);
  EXPECT_CALL(*db_, setValue("cmd_heater", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("cmd_fan", 0)).Times(1);

  coop_->step(t0);
}

// ---- upload --------------------------------------------------------------------------

TEST_F(SmartCoopTest, HandsOffTheBufferOnlyOnceTheIntervalHasPassed) {
  allowAnyActivity();
  handOffReturns([this](int) { return pendingFuture(); });

  coop_->step(t0);
  coop_->step(t0 + 4s);
  EXPECT_EQ(handOffCalls_, 0);

  coop_->step(t0 + 5s);
  EXPECT_EQ(handOffCalls_, 1);
}

TEST_F(SmartCoopTest, DoesNotStartAnotherHandOffWhileTheLastOneIsStillRunning) {
  allowAnyActivity();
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
  allowAnyActivity();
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
  allowAnyActivity();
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
  allowAnyActivity();
  handOffReturns([](int) { return std::future<void>{}; });  // nothing was buffered

  coop_->step(t0);
  coop_->step(t0 + 5s);
  coop_->step(t0 + 6s);
  coop_->step(t0 + 9s);
  EXPECT_EQ(handOffCalls_, 1);
  coop_->step(t0 + 10s);
  EXPECT_EQ(handOffCalls_, 2);
}

// ---- temperature ---------------------------------------------------------------------

TEST_F(SmartCoopTest, EveryStepRunsTheClimateControlWithTheCurrentTime) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, step(t0)).Times(1);
  EXPECT_CALL(*climate_, step(t0 + 1s)).Times(1);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, BuffersTheTemperatureInDegreesCelsiusWhenItWasRead) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, step(_)).WillRepeatedly(Return(24.6));
  EXPECT_CALL(*db_, setValue("temperature_c", 24.6)).Times(2);
  EXPECT_CALL(*db_, setValue("temperature_read_ok", 1)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

TEST_F(SmartCoopTest, AFailedTemperatureReadIsBufferedAsAFailureWithoutAValue) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, step(_)).WillRepeatedly(Return(std::nullopt));
  EXPECT_CALL(*db_, setValue("temperature_c", _)).Times(0);
  EXPECT_CALL(*db_, setValue("temperature_read_ok", 0)).Times(1);

  coop_->step(t0);
}

TEST_F(SmartCoopTest, PublishesEachTemperatureReadingToMqtt) {
  allowAnyActivity();
  EXPECT_CALL(*climate_, step(_)).WillOnce(Return(23.4)).WillOnce(Return(std::nullopt));
  EXPECT_CALL(*mqtt_, publishTemperature(23.4)).Times(1);  // nothing for the failed read

  coop_->step(t0);
  coop_->step(t0 + 1s);
}

// ---- shutdown ------------------------------------------------------------------------

TEST_F(SmartCoopTest, WhenTheLoopIsStoppedTheLedHeaterAndFanAreSwitchedOffExplicitly) {
  std::atomic<bool> keepRunning{true};
  allowAnyActivity();
  EXPECT_CALL(*db_, handOff()).WillRepeatedly([] { return std::future<void>{}; });
  InSequence seq;
  EXPECT_CALL(*climate_, step(_)).WillOnce([&](SmartCoop::Clock::time_point) -> std::optional<double> {
    keepRunning = false;  // Ctrl+C
    return std::nullopt;
  });
  EXPECT_CALL(*gpio_, setLed(false));
  EXPECT_CALL(*climate_, shutdown());

  coop_->run(keepRunning);
}

TEST_F(SmartCoopTest, PublishesTheFinalOffStatesAtShutdown) {
  std::atomic<bool> keepRunning{false};
  allowAnyActivity();
  EXPECT_CALL(*db_, handOff()).WillRepeatedly([] { return std::future<void>{}; });
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Heater, false)).Times(1);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Fan, false)).Times(1);
  EXPECT_CALL(*mqtt_, publishActuatorState(Actuator::Light, false)).Times(1);

  coop_->run(keepRunning);
}

TEST_F(SmartCoopTest, ActuatorsAreSwitchedOffEvenWhenTheLoopEndsWithAnError) {
  std::atomic<bool> keepRunning{true};
  allowAnyActivity();
  EXPECT_CALL(*db_, handOff()).WillRepeatedly([] { return std::future<void>{}; });
  InSequence seq;
  EXPECT_CALL(*climate_, step(_)).WillOnce([](SmartCoop::Clock::time_point) -> std::optional<double> {
    throw std::runtime_error("sensor exploded");
  });
  EXPECT_CALL(*gpio_, setLed(false));
  EXPECT_CALL(*climate_, shutdown());

  EXPECT_THROW(coop_->run(keepRunning), std::runtime_error);
}

TEST_F(SmartCoopTest, TheHeaterAndFanAreStillSwitchedOffWhenTheLedCannotBe) {
  std::atomic<bool> keepRunning{false};  // stopped before the first step
  EXPECT_CALL(*db_, handOff()).WillRepeatedly([] { return std::future<void>{}; });
  EXPECT_CALL(*gpio_, setLed(false)).WillOnce([](bool) { throw std::runtime_error("gpio gone"); });
  EXPECT_CALL(*climate_, shutdown());

  ::testing::internal::CaptureStderr();
  coop_->run(keepRunning);
  EXPECT_THAT(::testing::internal::GetCapturedStderr(), HasSubstr("LED switch-off failed"));
}

// ---- light ---------------------------------------------------------------------------

TEST_F(SmartCoopTest, ReadsTheLightRightAwayAndThenOnlyEveryFiveSeconds) {
  allowAnyActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*light_, readLux()).Times(3).WillRepeatedly(Return(300.0));
  EXPECT_CALL(*db_, setValue("lux", 300.0)).Times(3);

  coop_->step(t0);       // first step reads
  coop_->step(t0 + 1s);
  coop_->step(t0 + 4s);
  coop_->step(t0 + 5s);  // 5 s later
  coop_->step(t0 + 7s);
  coop_->step(t0 + 10s);
}

TEST_F(SmartCoopTest, BuffersTheLightAsMeasuredWithoutRounding) {
  allowAnyActivity();
  EXPECT_CALL(*light_, readLux()).WillOnce(Return(1966.7));
  EXPECT_CALL(*db_, setValue("lux", 1966.7));
  EXPECT_CALL(*db_, setValue("lux_read_ok", 1));

  coop_->step(t0);
}

TEST_F(SmartCoopTest, AFailedLightReadIsBufferedAsAFailureAndNotRetriedBeforeTheInterval) {
  allowAnyActivity();
  EXPECT_CALL(*light_, readLux()).Times(1).WillOnce(Return(std::nullopt));
  EXPECT_CALL(*db_, setValue("lux", _)).Times(0);
  EXPECT_CALL(*db_, setValue("lux_read_ok", 0)).Times(1);

  ::testing::internal::CaptureStderr();
  coop_->step(t0);
  coop_->step(t0 + 1s);
  EXPECT_THAT(::testing::internal::GetCapturedStderr(), HasSubstr("Light read failed"));
}

TEST_F(SmartCoopTest, PublishesTheLightToMqttEveryTimeItIsRead) {
  allowAnyActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*light_, readLux()).WillRepeatedly(Return(300.0));
  EXPECT_CALL(*mqtt_, publishLux(300.0)).Times(2);

  coop_->step(t0);
  coop_->step(t0 + 1s);  // not due yet
  coop_->step(t0 + 5s);
}

// ---- system metrics ------------------------------------------------------------------

TEST_F(SmartCoopTest, BuffersEveryMetricOfTheSystemSnapshotUnderItsOwnName) {
  allowAnyActivity();
  EXPECT_CALL(*metrics_, read()).WillOnce(Return(std::vector<Metric>{
      {"cpu_usage_percent", 12.5}, {"cpu_temp_c", 47.2}, {"mem_used_percent", 11.0}}));
  EXPECT_CALL(*db_, setValue("cpu_usage_percent", 12.5)).Times(1);
  EXPECT_CALL(*db_, setValue("cpu_temp_c", 47.2)).Times(1);
  EXPECT_CALL(*db_, setValue("mem_used_percent", 11.0)).Times(1);

  coop_->step(t0);
}

TEST_F(SmartCoopTest, TakesTheSystemSnapshotRightAwayAndThenOnlyEveryFiveSeconds) {
  allowAnyActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*metrics_, read()).Times(3).WillRepeatedly(Return(std::vector<Metric>{}));

  coop_->step(t0);
  coop_->step(t0 + 4s);
  coop_->step(t0 + 5s);
  coop_->step(t0 + 9s);
  coop_->step(t0 + 10s);
}

// ---- no transition is lost -----------------------------------------------------------

TEST_F(SmartCoopTest, ASwitchCausedByACommandIsBufferedEvenWhenTheControlUndoesItInTheSameStep) {
  allowAnyActivity();
  EXPECT_CALL(*mqtt_, step(t0)).WillOnce(Return(std::vector<ActuatorCommand>{{Actuator::Heater, true}}));
  // isOn is checked after the command (on), after the control step (off) and for the state row (off)
  EXPECT_CALL(*climate_, isOn(Actuator::Heater))
      .WillOnce(Return(true))
      .WillRepeatedly(Return(false));
  EXPECT_CALL(*db_, setValue("heater_switched", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("heater_switched", 0)).Times(1);

  coop_->step(t0);
}

TEST_F(SmartCoopTest, TheSwitchOffAtShutdownIsBufferedAndEverythingBufferedIsUploadedBeforeExit) {
  std::atomic<bool> keepRunning{true};
  allowAnyActivity();
  EXPECT_CALL(*climate_, step(_)).WillOnce([&](SmartCoop::Clock::time_point) -> std::optional<double> {
    keepRunning = false;
    return std::nullopt;
  });
  // the heater is on during the step and off once the climate control has been shut down
  bool heaterOn = true;
  EXPECT_CALL(*climate_, isOn(Actuator::Heater)).WillRepeatedly([&](Actuator) { return heaterOn; });
  EXPECT_CALL(*climate_, shutdown()).WillOnce([&] { heaterOn = false; });
  EXPECT_CALL(*db_, setValue("heater_switched", 1)).Times(1);
  EXPECT_CALL(*db_, setValue("heater_switched", 0)).Times(1);
  bool uploaded = false;
  EXPECT_CALL(*db_, handOff()).WillOnce([&] {
    uploaded = true;
    return std::future<void>{};
  });

  coop_->run(keepRunning);
  EXPECT_TRUE(uploaded);
}


TEST_F(SmartCoopTest, TurnsTheLedOnBelowThreeLuxAndOffAtThreeLuxOrMore) {
  allowAnyActivity();
  handOffReturns([this](int) { return pendingFuture(); });
  EXPECT_CALL(*light_, readLux())
      .WillOnce(Return(2.9))
      .WillOnce(Return(3.0));
  EXPECT_CALL(*gpio_, setLed(true)).Times(1);
  EXPECT_CALL(*gpio_, setLed(false)).Times(1);

  coop_->step(t0);
  coop_->step(t0 + 5s);
}

TEST_F(SmartCoopTest, KeepsTheLedUnchangedWhenTheLightReadFails) {
  allowAnyActivity();
  EXPECT_CALL(*light_, readLux()).WillOnce(Return(std::nullopt));
  EXPECT_CALL(*gpio_, setLed(_)).Times(0);

  coop_->step(t0);
}

TEST_F(SmartCoopTest, AppliesMqttRuntimeConfiguration) {
  allowAnyActivity();
  CoopConfig config;
  config.luxLedThreshold = 7.5;
  config.lightInterval = 9s;
  EXPECT_CALL(*mqtt_, takeConfigUpdate()).WillOnce(Return(config));
  EXPECT_CALL(*climate_, setLimits(config.temperatureMinC, config.temperatureMaxC, std::chrono::duration_cast<SmartCoop::Clock::duration>(config.climateRunTime)));
  EXPECT_CALL(*mqtt_, publishConfig(_));
  coop_->step(t0);
}
