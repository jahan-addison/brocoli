#include <doctest/doctest.h> // for ResultBuilder, CHECK_THROWS, TestCase

#include <credence/ir/generator.h>               // for make_ir
#include <credence/language/hoisting.h>          // for hoist_symbols
#include <credence/language/parser/parser.h>     // for parse
#include <credence/target/arm64/architecture.h>  // for Architecture
#include <credence/target/common/accessor.h>     // for check_parameter_count
#include <credence/target/x86_64/architecture.h> // for Architecture

TEST_CASE("check_parameter_count")
{
    using credence::target::common::memory::check_parameter_count;
    namespace arm64 = credence::target::arm64;
    namespace x86_64 = credence::target::x86_64;

    // seven parameters, one past the argument registers of x86-64
    auto ast = credence::language::parser::parse(R"b(
f(a, b, c, d, e, g, h) {
  return(a + h);
}

main() {
  f(1, 2, 3, 4, 5, 6, 7);
}
)b");
    auto symbols = credence::language::hoist_symbols(ast);
    auto ir = credence::ir::make_ir(symbols, ast);
    CHECK_NOTHROW(check_parameter_count<arm64::Architecture>(*ir.objects));
    CHECK_THROWS(check_parameter_count<x86_64::Architecture>(*ir.objects));

    // nine parameters, one past the argument registers of ARM64
    ast = credence::language::parser::parse(R"b(
f(a, b, c, d, e, g, h, i, j) {
  return(a + j);
}

main() {
  f(1, 2, 3, 4, 5, 6, 7, 8, 9);
}
)b");
    symbols = credence::language::hoist_symbols(ast);
    ir = credence::ir::make_ir(symbols, ast);
    CHECK_THROWS(check_parameter_count<arm64::Architecture>(*ir.objects));
}
