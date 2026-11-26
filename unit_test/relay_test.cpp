#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>

#include "mock_lgpio.hpp"
#include "relay.hpp"

using ::testing::HasSubstr;
using ::testing::InSequence;
using ::testing::Return;
using ::testing::StrictMock;

class RelayTest : public ::testing::Test {
 protected:
  static constexpr int CHIP = 5;
  static constexpr int PIN = 18;

  RelayTest() {
    auto lgpio = std::make_unique<StrictMock<MockLgpio>>();
    lgpio_ = lgpio.get();
    lgpioOwner_ = std::move(lgpio);
  }

  std::unique_ptr<StrictMock<MockLgpio>> lgpioOwner_;
  StrictMock<MockLgpio>* lgpio_;
};

TEST_F(RelayTest, StartsSwitchedOffAndSwitchesOffAgainWhenDestroyed) {
  InSequence seq;
  EXPECT_CALL(*lgpio_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lgpio_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(0));  // claimed LOW
  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 0)).WillOnce(Return(0));
  EXPECT_CALL(*lgpio_, gpiochipClose(CHIP)).WillOnce(Return(0));

  { Relay relay(std::move(lgpioOwner_), PIN); }
}

TEST_F(RelayTest, OnDrivesThePinHighAndOffDrivesItLow) {
  EXPECT_CALL(*lgpio_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lgpio_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(0));
  Relay relay(std::move(lgpioOwner_), PIN);

  InSequence seq;
  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 1)).WillOnce(Return(0));
  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 0)).WillOnce(Return(0));
  relay.setOn(true);
  relay.setOn(false);

  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 0)).WillOnce(Return(0));  // destructor
  EXPECT_CALL(*lgpio_, gpiochipClose(CHIP)).WillOnce(Return(0));
}

TEST_F(RelayTest, ALowTriggerRelayIsOffWhenThePinIsHigh) {
  EXPECT_CALL(*lgpio_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lgpio_, gpioClaimOutput(CHIP, 0, PIN, 1)).WillOnce(Return(0));  // claimed HIGH = off
  Relay relay(std::move(lgpioOwner_), PIN, /*activeHigh=*/false);

  InSequence seq;
  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 0)).WillOnce(Return(0));  // on
  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 1)).WillOnce(Return(0));  // off
  relay.setOn(true);
  relay.setOn(false);

  EXPECT_CALL(*lgpio_, gpioWrite(CHIP, PIN, 1)).WillOnce(Return(0));  // destructor: off
  EXPECT_CALL(*lgpio_, gpiochipClose(CHIP)).WillOnce(Return(0));
}

TEST_F(RelayTest, ThrowsWhenTheChipCannotBeOpened) {
  EXPECT_CALL(*lgpio_, gpiochipOpen(0)).WillOnce(Return(-1));
  EXPECT_CALL(*lgpio_, errorText(-1)).WillOnce(Return("no chip"));

  try {
    Relay relay(std::move(lgpioOwner_), PIN);
    FAIL() << "expected an exception";
  } catch (const std::runtime_error& e) {
    EXPECT_THAT(e.what(), HasSubstr("no chip"));
  }
}

TEST_F(RelayTest, ClosesTheChipAndThrowsWhenThePinIsBusy) {
  InSequence seq;
  EXPECT_CALL(*lgpio_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lgpio_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(-2));
  EXPECT_CALL(*lgpio_, gpiochipClose(CHIP)).WillOnce(Return(0));
  EXPECT_CALL(*lgpio_, errorText(-2)).WillOnce(Return("GPIO busy"));

  try {
    Relay relay(std::move(lgpioOwner_), PIN);
    FAIL() << "expected an exception";
  } catch (const std::runtime_error& e) {
    EXPECT_THAT(e.what(), HasSubstr("GPIO18"));
    EXPECT_THAT(e.what(), HasSubstr("GPIO busy"));
  }
}
