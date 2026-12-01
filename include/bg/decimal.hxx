#if !defined(LIBBGD_HXX__INCLUDED)
#define LIBBGD_HXX__INCLUDED

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>

namespace bg::decimal {

enum class error {
  overflow,
  division_by_zero,
  invalid,
};

[[nodiscard]] constexpr auto to_string(error e) noexcept -> std::string_view {
  switch (e) {
    case error::overflow:
      return "overflow";
    case error::division_by_zero:
      return "division_by_zero";
    case error::invalid:
      return "invalid";
  }
  return "error";
}

inline auto& operator<<(std::ostream& os, error e) {
  return os << to_string(e);
}

using result = std::expected<struct decimal, error>;

struct decimal {
 private:
  using u64 = std::uint64_t;
  using wide = std::array<u64, 4>;

  // Values are stored as signed two's-complement integers scaled by 10^18.
  static constexpr u64 scale = 1'000'000'000'000'000'000ULL;

  // 10^36 - 1, split into two 64-bit limbs.
  static constexpr u64 maxh = 0x00C097CE7BC90715ULL;
  static constexpr u64 maxl = 0xB34B9F0FFFFFFFFFULL;

  u64 high = 0;
  u64 low = 0;

  constexpr decimal(u64 hi, u64 lo) noexcept : high{hi}, low{lo} {}

  // The carry from a two-limb addition is zero or one.
  static constexpr auto add(u64& r, u64 a, u64 b) noexcept {
    r = a + b;
    return static_cast<u64>(r < a);
  }

  // Adding three limbs can carry by two, so preserve both carries.
  static constexpr auto add(u64& r, u64 a, u64 b, u64 c) noexcept {
    const auto carry = add(r, a, b);
    return carry + add(r, r, c);
  }

  // The borrow from a two-limb subtraction is zero or one.
  static constexpr auto sub(u64& r, u64 a, u64 b) noexcept {
    r = a - b;
    return static_cast<u64>(a < b);
  }

  static constexpr auto sub(u64& r, u64 a, u64 b, u64 borrow) noexcept {
    const auto result = a - b;
    r = result - borrow;
    return static_cast<u64>(a < b) + static_cast<u64>(result < borrow);
  }

  // r is a remainder smaller than d. Compare 2r with d without division.
  static constexpr auto round(decimal q, decimal r, decimal d) noexcept {
    u64 hi, lo;

    const auto c = add(lo, r.low, r.low);
    add(hi, r.high, r.high, c);

    const auto twice = decimal{hi, lo};
    return twice > d || (twice == d && (q.low & 1));
  }

  static constexpr auto muladd(u64& r, u64 a, u64 b, u64 c) noexcept {
    // Split operands into 32-bit halves so this remains portable and
    // constexpr without relying on a compiler-specific 128-bit integer.
    constexpr u64 mask = (u64{1} << 32) - 1;
    const auto al = a & mask;
    const auto ah = a >> 32;
    const auto bl = b & mask;
    const auto bh = b >> 32;
    const auto p0 = al * bl;
    const auto p1 = al * bh;
    const auto p2 = ah * bl;
    const auto p3 = ah * bh;
    auto carry = add(r, p0, p1 << 32);
    carry += add(r, r, p2 << 32);
    carry += add(r, r, c);
    return p3 + (p1 >> 32) + (p2 >> 32) + carry;
  }

  // Precondition: hi < d.
  static constexpr auto divwide(u64 hi, u64 lo, u64 d, u64& rem) noexcept {
    if (!hi) {
      rem = lo % d;
      return lo / d;
    }

    constexpr auto base = u64{1} << 32;
    constexpr auto mask = base - 1;

    const auto s = std::countl_zero(d);
    const auto v = d << s;
    const auto v0 = v & mask;
    const auto v1 = v >> 32;

    auto r = s ? (hi << s) | (lo >> (64 - s)) : hi;
    // Consume one base-2^32 numerator digit and correct the trial quotient.
    const auto digit = [&](u64 next) constexpr noexcept {
      auto q = r / v1;
      auto rh = r % v1;
      while (q >= base || q * v0 > (rh << 32) + next) {
        --q;
        rh += v1;
        if (rh >= base) break;
      }
      r = (r << 32) + next - q * v;
      return q;
    };

    const auto tail = lo << s;
    const auto q1 = digit(tail >> 32);
    const auto q0 = digit(tail & mask);
    rem = r >> s;
    return (q1 << 32) | q0;
  }

  // Unsigned magnitudes, little-endian limbs.
  static constexpr auto mulwide(decimal a, decimal b) noexcept {
    wide r{};

    // The scale is a single limb; avoid multiplying by zero limbs.
    if (!a.high && !b.high) {
      r[1] = muladd(r[0], a.low, b.low, 0);
    } else if (!a.high) {
      r[1] = muladd(r[0], a.low, b.low, 0);
      r[2] = muladd(r[1], a.low, b.high, r[1]);
    } else if (!b.high) {
      r[1] = muladd(r[0], a.low, b.low, 0);
      r[2] = muladd(r[1], a.high, b.low, r[1]);
    } else {
      r[1] = muladd(r[0], a.low, b.low, 0);
      r[2] = muladd(r[1], a.high, b.low, r[1]);

      const auto c = muladd(r[1], a.low, b.high, r[1]);
      r[3] = muladd(r[2], a.high, b.high, r[2]);
      r[3] += add(r[2], r[2], c);
    }
    return r;
  }

  // Unsigned quotient, checked for 128-bit capacity. d != 0.
  static constexpr auto div256(wide n, decimal d, decimal& rem) noexcept
      -> result {
    if (n[3] > d.high || (n[3] == d.high && n[2] >= d.low))
      return std::unexpected{error::overflow};

    decimal q;
    if (!d.high) {
      auto r = n[2];
      q.high = divwide(r, n[1], d.low, r);
      q.low = divwide(r, n[0], d.low, r);
      rem = decimal{0, r};
      return q;
    }

    const auto s = std::countl_zero(d.high);
    const auto v0 = d.low << s;
    const auto v1 = s ? (d.high << s) | (d.low >> (64 - s)) : d.high;
    if (s) {
      for (auto i = 3; i > 0; --i) {
        n[i] = (n[i] << s) | (n[i - 1] >> (64 - s));
      }
      n[0] <<= s;
    }

    for (auto j = 1; j >= 0; --j) {
      u64 digit;
      u64 r;
      bool carry = false;

      if (n[j + 2] == v1) {
        digit = ~u64{0};
        carry = add(r, n[j + 1], v1) != 0;
      } else {
        digit = divwide(n[j + 2], n[j + 1], v1, r);
      }

      u64 pl;
      auto ph = muladd(pl, digit, v0, 0);
      while (!carry && (ph > r || (ph == r && pl > n[j]))) {
        --digit;
        carry = add(r, r, v1) != 0;
        ph -= sub(pl, pl, v0);
      }

      const auto borrow = sub(n[j], n[j], pl);
      sub(n[j + 1], r, ph, borrow);
      n[j + 2] = 0;
      if (j) {
        q.high = digit;
      } else {
        q.low = digit;
      }
    }
    rem = s ? decimal{n[1] >> s, (n[0] >> s) | (n[1] << (64 - s))}
            : decimal{n[1], n[0]};
    return q;
  }

  [[nodiscard]] constexpr auto neg() const noexcept {
    return decimal{~high + (low == 0), u64{0} - low};
  }

  [[nodiscard]] constexpr auto abs() const noexcept {
    return is_neg() ? neg() : *this;
  }

  static constexpr auto checked(decimal m, bool neg) noexcept -> result {
    // m is an unsigned magnitude here; apply the sign only after validating
    // that it fits the decimal domain.
    if (m.high > maxh || (m.high == maxh && m.low > maxl))
      return std::unexpected{error::overflow};
    return neg ? m.neg() : m;
  }

  static constexpr auto checked(decimal n) noexcept {
    return checked(n.abs(), n.is_neg());
  }

  struct parsed {
    u64 whole;
    u64 fraction;
    unsigned fraction_digits;
    bool negative;
  };

  // This only recognizes the decimal spelling. Scaling and signed-range
  // validation stay in parse(), so each phase has one responsibility.
  [[nodiscard]] static constexpr auto scan(std::string_view s) noexcept
      -> std::expected<parsed, error> {
    auto neg = false;
    if (!s.empty() && (s.front() == '+' || s.front() == '-')) {
      neg = s.front() == '-';
      s.remove_prefix(1);
    }

    u64 whole = 0, frac = 0;
    unsigned digits = 0;
    bool point = false;
    bool seen = false;
    bool previous_digit = false;

    for (auto i = 0uz; i < s.size(); ++i) {
      const char ch = s[i];
      if (ch == '\'') {
        if (!previous_digit || i + 1 == s.size() || s[i + 1] < '0' ||
            s[i + 1] > '9')
          return std::unexpected{error::invalid};
        previous_digit = false;
        continue;
      }

      if (ch == '.' && !point) {
        point = true;
        previous_digit = false;
        continue;
      }

      if (ch < '0' || ch > '9') return std::unexpected{error::invalid};

      seen = previous_digit = true;
      const u64 d = ch - '0';
      if (point) {
        if (digits == 18) return std::unexpected{error::invalid};
        frac = frac * 10 + d;
        ++digits;
      } else {
        if (whole >= scale / 10) return std::unexpected{error::overflow};
        whole = whole * 10 + d;
      }
    }
    if (!seen) return std::unexpected{error::invalid};

    return parsed{whole, frac, digits, neg};
  }

  static constexpr auto muldiv(decimal a, decimal b, decimal c) noexcept
      -> result {
    if (c.is_zero()) return std::unexpected{error::division_by_zero};

    // The wide operation is unsigned; determine the final sign before
    // converting every operand to its magnitude.
    const auto neg = (a.is_neg() != b.is_neg()) != c.is_neg();
    const auto d = c.abs();

    decimal rem;
    const auto r = div256(mulwide(a.abs(), b.abs()), d, rem);
    if (!r) return std::unexpected{r.error()};

    auto q = *r;
    if (q.high > maxh || (q.high == maxh && q.low > maxl))
      return std::unexpected{error::overflow};

    if (round(q, rem, d)) q.high += add(q.low, q.low, u64{1});
    return checked(q, neg);
  }

 public:
  constexpr decimal() noexcept = default;

  template <std::integral T>
  [[nodiscard]] static constexpr auto from(T n) noexcept -> result {
    if constexpr (std::numeric_limits<T>::digits >= 60) {
      if (n >= static_cast<T>(scale)) return std::unexpected{error::overflow};
      if constexpr (std::signed_integral<T>) {
        if (n <= -static_cast<T>(scale))
          return std::unexpected{error::overflow};
      }
    }
    auto m = n < 0 ? u64{0} - static_cast<u64>(n) : static_cast<u64>(n);
    u64 lo;
    const auto hi = muladd(lo, m, scale, 0);
    return checked(decimal{hi, lo}, n < 0);
  }

  template <std::floating_point T>
  [[nodiscard]] static constexpr auto from(T n) noexcept -> result {
    static_assert(std::numeric_limits<T>::radix == 2);
    if (n != n) return std::unexpected{error::invalid};

    const T m = n < 0 ? -n : n;

    // Guard the floating-to-integer conversion with an exact power of two.
    if (m >= static_cast<T>(0x1p60L)) return std::unexpected{error::overflow};

    const auto whole = static_cast<u64>(m);
    if (whole >= scale) return std::unexpected{error::overflow};

    T fraction = m - static_cast<T>(whole);
    u64 frac = 0;

    // Below 2^-61, the scaled fractional part is strictly below one half.
    if (fraction >= static_cast<T>(0x1p-61L)) {
      std::array<bool, std::numeric_limits<T>::digits + 61> bits{};
      std::size_t count = 0;

      while (fraction != 0) {
        fraction *= T{2};
        const auto bit = fraction >= T{1};
        bits[count++] = bit;
        if (bit) {
          fraction -= T{1};
        }
      }

      bool guard = false;
      bool sticky = false;

      while (count != 0) {
        const auto sum = frac + (bits[--count] ? scale : 0);

        sticky |= guard;
        guard = (sum & 1) != 0;
        frac = sum >> 1;
      }
      if (guard && (sticky || (frac & 1))) {
        ++frac;
      }
    }

    u64 lo;
    const auto hi = muladd(lo, whole, scale, frac);
    return checked(decimal{hi, lo}, n < 0);
  }

  [[nodiscard]] constexpr bool is_zero() const noexcept {
    return high == 0 && low == 0;
  }

  [[nodiscard]] constexpr bool is_neg() const noexcept {
    return (high >> 63) != 0;
  }

  [[nodiscard]] static constexpr auto parse(std::string_view s) noexcept
      -> result {
    const auto text = scan(s);
    if (!text) return std::unexpected{text.error()};

    auto fraction = text->fraction;
    for (auto digits = text->fraction_digits; digits < 18; ++digits) {
      fraction *= 10;
    }

    u64 lo;
    const auto hi = muladd(lo, text->whole, scale, fraction);
    return checked(decimal{hi, lo}, text->negative);
  }

  [[nodiscard]] constexpr bool operator==(const decimal&) const noexcept =
      default;

  [[nodiscard]] constexpr auto operator<=>(const decimal& b) const noexcept
      -> std::strong_ordering {
    constexpr auto sign = u64{1} << 63;
    if (auto c = (high ^ sign) <=> (b.high ^ sign); c != 0) return c;
    return low <=> b.low;
  }

  [[nodiscard]] friend constexpr auto operator<=>(const result& a,
                                                  const result& b) noexcept
      -> std::partial_ordering {
    if (a && b) return *a <=> *b;
    if (!a && !b && a.error() == b.error())
      return std::partial_ordering::equivalent;
    return std::partial_ordering::unordered;
  }

  [[nodiscard]] friend constexpr auto operator-(const result& a) noexcept
      -> result {
    if (!a) return std::unexpected{a.error()};
    return a->neg();
  }

  [[nodiscard]] friend constexpr auto operator+(const result& a,
                                                const result& b) noexcept
      -> result {
    if (!a) return std::unexpected{a.error()};
    if (!b) return std::unexpected{b.error()};

    u64 hi, lo;

    const auto c = add(lo, a->low, b->low);
    add(hi, a->high, b->high, c);
    return checked(decimal{hi, lo});
  }

  [[nodiscard]] friend constexpr auto operator-(const result& a,
                                                const result& b) noexcept
      -> result {
    if (!a) return std::unexpected{a.error()};
    if (!b) return std::unexpected{b.error()};

    u64 hi, lo;

    const auto c = sub(lo, a->low, b->low);
    sub(hi, a->high, b->high, c);
    return checked(decimal{hi, lo});
  }

  [[nodiscard]] friend constexpr auto operator*(const result& a,
                                                const result& b) noexcept
      -> result {
    if (!a) return std::unexpected{a.error()};
    if (!b) return std::unexpected{b.error()};
    return muldiv(*a, *b, decimal{0, scale});
  }

  [[nodiscard]] friend constexpr auto operator/(const result& a,
                                                const result& b) noexcept
      -> result {
    if (!a) return std::unexpected{a.error()};
    if (!b) return std::unexpected{b.error()};
    return muldiv(*a, decimal{0, scale}, *b);
  }

  static constexpr auto max_chars = 38uz;

  [[nodiscard]] constexpr auto to_chars(char* first, char* last,
                                        bool trim = true) const noexcept {
    char buf[max_chars];
    auto p = buf;

    const auto m = abs();
    if (is_neg()) {
      *p++ = '-';
    }

    u64 fraction;
    auto integral = divwide(m.high, m.low, scale, fraction);

    char digits[18];
    auto end = digits;

    do {
      *end++ = '0' + integral % 10;
      integral /= 10;
    } while (integral);

    while (end != digits) {
      *p++ = *--end;
    }

    if (fraction || !trim) {
      *p++ = '.';

      const auto begin = p;
      p += 18;

      for (auto i = p; i != begin;) {
        *--i = '0' + fraction % 10;
        fraction /= 10;
      }
      if (trim) {
        while (p != begin && p[-1] == '0') --p;
      }
    }

    const auto size = p - buf;
    return last - first < size
               ? std::to_chars_result{last, std::errc::value_too_large}
               : std::to_chars_result{std::copy_n(buf, size, first), {}};
  }

  [[nodiscard]] constexpr auto to_string(bool trim = true) const {
    char buf[max_chars];
    const auto r = to_chars(buf, buf + max_chars, trim);
    return std::string{buf, r.ptr};
  }
};

inline auto& operator<<(std::ostream& os, const decimal& d) {
  char buf[decimal::max_chars];
  const auto r = d.to_chars(buf, buf + sizeof(buf));
  return os << std::string_view{buf, static_cast<std::size_t>(r.ptr - buf)};
}

inline auto& operator<<(std::ostream& os, const result& r) {
  return r ? os << *r : os << r.error();
}

[[nodiscard]] constexpr auto operator""_d(const char* s) noexcept {
  return decimal::parse(s);
}

}  // namespace bg::decimal

template <>
struct std::formatter<bg::decimal::error> : std::formatter<std::string_view> {
  auto format(bg::decimal::error e, std::format_context& ctx) const {
    return std::formatter<std::string_view>::format(to_string(e), ctx);
  }
};

template <>
struct std::formatter<bg::decimal::decimal> : std::formatter<std::string_view> {
  auto format(const bg::decimal::decimal& d, std::format_context& ctx) const {
    char buf[bg::decimal::decimal::max_chars];
    const auto r = d.to_chars(buf, buf + sizeof(buf));
    return std::formatter<std::string_view>::format(
        std::string_view{buf, static_cast<std::size_t>(r.ptr - buf)}, ctx);
  }
};

template <>
struct std::formatter<bg::decimal::result>
    : std::formatter<bg::decimal::decimal> {
  auto format(const bg::decimal::result& r, std::format_context& ctx) const {
    return r ? std::formatter<bg::decimal::decimal>::format(*r, ctx)
             : std::formatter<std::string_view>::format(
                   bg::decimal::to_string(r.error()), ctx);
  }
};

#endif  // !defined(LIBBGD_HXX__INCLUDED)
