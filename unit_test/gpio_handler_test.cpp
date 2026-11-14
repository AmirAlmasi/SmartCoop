#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>

#include "gpio_handler.hpp"
#include "mock_lgpio.hpp"

using ::testing::InSequence;
using ::testing::Return;
using ::testing::StrictMock;

namespace {
constexpr int CHIP = 3;
constexpr int PIN = 17;
}  // namespace

class GpioHandlerTest : public ::testing::Test {
 protected:
  GpioHandlerTest() {
    auto mock = std::make_unique<StrictMock<MockLgpio>>();
    lg_ = mock.get();
    lgpio_ = std::move(mock);
  }

  StrictMock<MockLgpio>* lg_;
  std::unique_ptr<ILgpio> lgpio_;  // handed to the object under test
};

TEST_F(GpioHandlerTest, ClaimsPinAsOutputAndReleasesOnDestruction) {
  InSequence seq;
  EXPECT_CALL(*lg_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lg_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(0));
  EXPECT_CALL(*lg_, gpioWrite(CHIP, PIN, 0)).WillOnce(Return(0));
  EXPECT_CALL(*lg_, gpiochipClose(CHIP)).WillOnce(Return(0));

  GpioHandler gpio(std::move(lgpio_), PIN);
}

TEST_F(GpioHandlerTest, SetLedWritesLevel) {
  EXPECT_CALL(*lg_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lg_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(0));
  EXPECT_CALL(*lg_, gpiochipClose(CHIP)).WillOnce(Return(0));
  {
    InSequence seq;
    EXPECT_CALL(*lg_, gpioWrite(CHIP, PIN, 1)).WillOnce(Return(0));
    EXPECT_CALL(*lg_, gpioWrite(CHIP, PIN, 0)).Times(2).WillRepeatedly(Return(0));  // off + dtor
  }

  GpioHandler gpio(std::move(lgpio_), PIN);
  gpio.setLed(true);
  gpio.setLed(false);
}

TEST_F(GpioHandlerTest, ThrowsWhenChipCannotBeOpened) {
  EXPECT_CALL(*lg_, gpiochipOpen(0)).WillOnce(Return(-1));
  EXPECT_CALL(*lg_, errorText(-1)).WillOnce(Return("open failed"));

  EXPECT_THROW(GpioHandler(std::move(lgpio_), PIN), std::runtime_error);
}

TEST_F(GpioHandlerTest, ErrorMessageContainsTheLgpioReason) {
  EXPECT_CALL(*lg_, gpiochipOpen(0)).WillOnce(Return(-1));
  EXPECT_CALL(*lg_, errorText(-1)).WillOnce(Return("no such device"));

  try {
    GpioHandler gpio(std::move(lgpio_), PIN);
    FAIL() << "expected an exception";
  } catch (const std::runtime_error& e) {
    EXPECT_THAT(e.what(), ::testing::HasSubstr("no such device"));
  }
}

TEST_F(GpioHandlerTest, ClosesChipAndThrowsWhenClaimFails) {
  EXPECT_CALL(*lg_, gpiochipOpen(0)).WillOnce(Return(CHIP));
  EXPECT_CALL(*lg_, gpioClaimOutput(CHIP, 0, PIN, 0)).WillOnce(Return(-2));
  EXPECT_CALL(*lg_, errorText(-2)).WillOnce(Return("GPIO busy"));
  EXPECT_CALL(*lg_, gpiochipClose(CHIP)).WillOnce(Return(0));

  EXPECT_THROW(GpioHandler(std::move(lgpio_), PIN), std::runtime_error);
}
