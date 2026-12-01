#include <bg/decimal.hxx>

#include <array>
#include <cmath>
#include <doctest/doctest.h>
#include <format>
#include <limits>
#include <sstream>
#include <string_view>

namespace bg::decimal {
namespace {

void expect_value(const result& actual, std::string_view expected) {
  CHECK(actual.has_value());
  if (actual) CHECK(actual->to_string() == expected);
}

void expect_error(const result& actual, error expected) {
  CHECK_FALSE(actual);
  if (!actual) CHECK(actual.error() == expected);
}

TEST_CASE("integral and floating construction") {
  expect_value(decimal::from(0), "0");
  expect_value(decimal::from(-42), "-42");
  expect_value(decimal::from(std::int64_t{999999999999999999}),
               "999999999999999999");
  expect_error(decimal::from(std::int64_t{1000000000000000000}),
               error::overflow);
  expect_error(decimal::from(std::int64_t{-1000000000000000000}),
               error::overflow);

  expect_value(decimal::from(1.5), "1.5");
  expect_value(decimal::from(-1.5), "-1.5");
  expect_value(decimal::from(0x1p-61), "0");
  expect_value(decimal::from(0x1p-60), "0.000000000000000001");
  expect_error(decimal::from(std::numeric_limits<double>::quiet_NaN()),
               error::invalid);
  expect_error(decimal::from(std::numeric_limits<double>::infinity()),
               error::overflow);
}

TEST_CASE("parsing") {
  expect_value(decimal::parse("001.2300"), "1.23");
  expect_value(decimal::parse(".5"), "0.5");
  expect_value(decimal::parse("-1."), "-1");
  expect_value(decimal::parse("+1'234'567.89'01"), "1234567.8901");
  expect_value(decimal::parse("999999999999999999.999999999999999999"),
               "999999999999999999.999999999999999999");

  expect_error(decimal::parse(""), error::invalid);
  expect_error(decimal::parse("+"), error::invalid);
  expect_error(decimal::parse("."), error::invalid);
  expect_error(decimal::parse("1..0"), error::invalid);
  expect_error(decimal::parse("1'"), error::invalid);
  expect_error(decimal::parse("'1"), error::invalid);
  expect_error(decimal::parse("1.0000000000000000001"), error::invalid);
  expect_error(decimal::parse("1000000000000000000"), error::overflow);
}

TEST_CASE("formatting and interfaces") {
  const auto number = decimal::parse("-1.2300");
  REQUIRE(number.has_value());
  if (!number) return;

  CHECK(number->to_string() == "-1.23");
  CHECK(number->to_string(false) == "-1.230000000000000000");

  std::array<char, decimal::max_chars> buffer{};
  const auto converted =
      number->to_chars(buffer.data(), buffer.data() + buffer.size(), false);
  CHECK(converted.ec == std::errc{});
  const auto formatted = std::string_view{
      buffer.data(), static_cast<std::size_t>(converted.ptr - buffer.data())};
  CHECK(formatted == "-1.230000000000000000");

  std::array<char, 2> too_small{};
  const auto failed =
      number->to_chars(too_small.data(), too_small.data() + too_small.size());
  CHECK(failed.ec == std::errc::value_too_large);
  CHECK(failed.ptr == too_small.data() + too_small.size());

  using namespace bg::decimal;
  expect_value(1.25_d, "1.25");

  std::ostringstream stream;
  stream << *number;
  CHECK(stream.str() == "-1.23");
  CHECK(std::format("{}", *number) == "-1.23");
  CHECK(std::format("{}", decimal::parse("invalid")) == "invalid");
}

}  // namespace

}  // namespace bg::decimal
