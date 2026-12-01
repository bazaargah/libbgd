#include <bg/decimal.hxx>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string_view>

namespace {

using bg::decimal::decimal;
using bg::decimal::result;

constexpr auto iterations = std::size_t{1'000'000};
volatile std::uint64_t benchmark_sink = 0;

auto number(std::string_view text) -> decimal {
  return *decimal::parse(text);
}

void consume(const result& value) {
  benchmark_sink ^= static_cast<std::uint64_t>(value && !value->is_zero());
}

template <class Operation>
void measure(std::string_view name, Operation operation) {
  const auto start = std::chrono::steady_clock::now();
  operation();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds =
      std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  std::cout << name << ": " << nanoseconds / iterations << " ns/op\n";
}

}  // namespace

auto main() -> int {
  constexpr std::array inputs{
      "0.000000000000000001",
      "1.25",
      "-123456789.987654321",
      "999999999.999999999",
  };
  const std::array values{
      number(inputs[0]),
      number(inputs[1]),
      number(inputs[2]),
      number(inputs[3]),
  };

  measure("parse", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(decimal::parse(inputs[i % inputs.size()]));
  });
  measure("integral construction", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(decimal::from(static_cast<std::int64_t>(i % 1'000'000)));
  });
  measure("floating construction", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(decimal::from(static_cast<double>(i % 1'000'000) + 0.5));
  });
  measure("to_chars", [&] {
    std::array<char, decimal::max_chars> buffer{};
    for (auto i = std::size_t{}; i < iterations; ++i) {
      const auto converted =
          values[i % values.size()].to_chars(buffer.data(),
                                              buffer.data() + buffer.size());
      benchmark_sink ^= static_cast<std::uint64_t>(
          converted.ptr - buffer.data());
    }
  });
  measure("addition", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(result{values[i % values.size()]} +
              result{values[(i + 1) % values.size()]});
  });
  measure("subtraction", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(result{values[i % values.size()]} -
              result{values[(i + 1) % values.size()]});
  });
  measure("multiplication", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(result{values[i % values.size()]} * result{values[1]});
  });
  measure("division", [&] {
    for (auto i = std::size_t{}; i < iterations; ++i)
      consume(result{values[i % values.size()]} / result{values[1]});
  });

  std::cout << "sink: " << benchmark_sink << '\n';
}
