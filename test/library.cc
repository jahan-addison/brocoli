#include <doctest/doctest.h> // for ResultBuilder, CHECK, TestCase, TEST_CASE

#include <credence/library.h> // for get_library_function, is_library_arg...

using namespace credence;

static_assert(get_library_function("printf").value().variadic);
static_assert(!get_library_function("main").has_value());

TEST_CASE("get_library_function")
{
    CHECK(get_library_function("print").value().arguments == 1);
    CHECK(get_library_function("getchar").value().arguments == 0);
    CHECK_FALSE(get_library_function("print").value().variadic);
    CHECK_FALSE(get_library_function("show").has_value());
}

TEST_CASE("is_library_argument_count")
{
    auto print = get_library_function("print").value();
    auto printf = get_library_function("printf").value();
    CHECK(is_library_argument_count(print, 1));
    CHECK_FALSE(is_library_argument_count(print, 0));
    CHECK_FALSE(is_library_argument_count(print, 2));
    CHECK(is_library_argument_count(printf, 1));
    CHECK(is_library_argument_count(printf, 10));
    CHECK_FALSE(is_library_argument_count(printf, 0));
    CHECK_FALSE(is_library_argument_count(printf, 11));
}
