#include <doctest/doctest.h>

#include <bg/decimal.hxx>
#include <compare>
#include <string_view>

namespace bg::decimal {
namespace {

auto value(std::string_view text) {
  const auto result = decimal::parse(text);
  return *result;
}

void expect_value(const result& actual, std::string_view expected) {
  CHECK(actual.has_value());
  if (actual) CHECK(actual->to_string() == expected);
}

TEST_CASE("comparison and negation") {
  const auto negative = value("-1");
  const auto zero = value("0");
  const auto positive = value("1");

  CHECK(negative < zero);
  CHECK(zero < positive);
  CHECK(negative != positive);
  CHECK((-decimal::parse("1"))->to_string() == "-1");

  const auto overflow = decimal::parse("1000000000000000000");
  CHECK_FALSE(-overflow);
  CHECK((-overflow).error() == error::overflow);

  const auto invalid = decimal::parse(".");
  CHECK((overflow <=> invalid) == std::partial_ordering::unordered);
  CHECK((invalid <=> invalid) == std::partial_ordering::equivalent);
}

TEST_CASE("addition and subtraction") {
  expect_value(decimal::parse("1.25") + decimal::parse("2.75"), "4");
  expect_value(decimal::parse("1") - decimal::parse("2"), "-1");
  expect_value(decimal::parse("-1.5") + decimal::parse("1.5"), "0");

  expect_value(decimal::parse("0.999999999999999999") +
                   decimal::parse("0.000000000000000001"),
               "1");

  const auto maximum = decimal::parse("999999999999999999.999999999999999999");
  const auto smallest = decimal::parse("0.000000000000000001");
  CHECK_FALSE(maximum + smallest);
  CHECK((maximum + smallest).error() == error::overflow);

  const auto invalid = decimal::parse("not a decimal");
  const auto overflow = decimal::parse("1000000000000000000");
  CHECK_FALSE(invalid + overflow);
  CHECK((invalid + overflow).error() == error::invalid);
}

TEST_CASE("multiplication and division") {
  expect_value(decimal::parse("1.25") * decimal::parse("4"), "5");
  expect_value(decimal::parse("-1.25") * decimal::parse("4"), "-5");
  expect_value(decimal::parse("-5") / decimal::parse("2"), "-2.5");

  // Ties round to the scaled integer with an even low limb.
  expect_value(decimal::parse("0.000000000000000001") * decimal::parse("0.5"),
               "0");
  expect_value(decimal::parse("0.000000000000000003") * decimal::parse("0.5"),
               "0.000000000000000002");
  expect_value(decimal::parse("0.000000000000000003") / decimal::parse("2"),
               "0.000000000000000002");

  // Both operands have non-zero high limbs in their scaled representation.
  expect_value(decimal::parse("999999999") * decimal::parse("999999999"),
               "999999998000000001");

  const auto zero = decimal::parse("0");
  const auto one = decimal::parse("1");
  CHECK_FALSE(one / zero);
  CHECK((one / zero).error() == error::division_by_zero);

  const auto maximum = decimal::parse("999999999999999999.999999999999999999");
  CHECK_FALSE(maximum * decimal::parse("2"));
  CHECK((maximum * decimal::parse("2")).error() == error::overflow);
}

}  // namespace

}  // namespace bg::decimal
