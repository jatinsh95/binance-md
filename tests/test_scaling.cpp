#include "types.hpp"
#include <cassert>
#include <iostream>
#include <cmath>

static int passed = 0, failed = 0;
#define CHECK(expr) \
    do { if (!(expr)) { std::cerr << "FAIL: " #expr " at line " << __LINE__ << "\n"; ++failed; } \
         else ++passed; } while(0)
#define CHECK_EQ(a,b) \
    do { auto _a=(a); auto _b=(b); \
         if (_a != _b) { std::cerr << "FAIL: " #a "=" << _a << " != " #b "=" << _b \
                                   << " at line " << __LINE__ << "\n"; ++failed; } \
         else ++passed; } while(0)

int main() {
    using namespace blc;

    // Whole number
    CHECK_EQ(scale_price(29000.0),    2900000000000LL);

    // 2 decimal places
    CHECK_EQ(scale_price(29000.50),   2900050000000LL);

    // 8 decimal places
    CHECK_EQ(scale_price(0.00000001), 1LL);

    // Qty
    CHECK_EQ(scale_qty(1.5),          150000000LL);
    CHECK_EQ(scale_qty(0.0),          0LL);
    CHECK_EQ(scale_qty(0.00000001),   1LL);

    // Typical BTC price
    CHECK_EQ(scale_price(43250.75),   4325075000000LL);

    // ETH qty
    CHECK_EQ(scale_qty(10.12345678),  1012345678LL);

    std::cout << "scaling tests: " << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
