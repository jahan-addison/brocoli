#include <doctest/doctest.h> // for ResultBuilder, CHECK, TestCase

#include <credence/error.h>                          // for Credence_Exception
#include <credence/language/hir/analysis/analysis.h> // for analyze
#include <credence/language/hir/type_checking/type_checking.h> // for is_compatible
#include <credence/language/hoisting.h>      // for hoist_symbols
#include <credence/language/parser/parser.h> // for parse
#include <credence/library.h>                // for k_library_functions
#include <credence/util.h>                   // for AST_Node, contains
#include <easyjson.h>                        // for JSON
#include <string>                            // for basic_string, string
#include <string_view>                       // for string_view

struct Type_Checking_Fixture
{
    using Node = credence::util::AST_Node;
    using Storage = credence::language::hir::type_checking::Storage;

    /**
     * @brief Get a B program's semantic error, or empty if it has none
     */
    static inline std::string get_semantic_error(std::string const& source)
    {
        try {
            auto ast = credence::language::parser::parse(source);
            auto symbols = credence::language::hoist_symbols(ast);
            // the standard library functions, as main.cc adds them
            for (auto const& function : credence::k_library_functions)
                symbols[std::string{ function.name }]["type"] =
                    "function_definition";
            credence::language::hir::analysis::analyze(symbols, ast);
        } catch (credence::detail::Credence_Exception const& e) {
            return e.what();
        }
        return {};
    }

    /**
     * @brief Check that a B program raises a semantic error with a message
     */
    static inline bool has_semantic_error(std::string const& source,
        std::string_view message)
    {
        return credence::util::contains(get_semantic_error(source), message);
    }

    /**
     * @brief Check that a B program has no semantic errors
     */
    static inline bool is_valid(std::string const& source)
    {
        return get_semantic_error(source).empty();
    }
};

TEST_CASE("is_compatible")
{
    using namespace credence::language::hir::type_checking;
    CHECK(is_compatible("int", "int"));
    CHECK(is_compatible("null", "double"));
    CHECK(is_compatible("int", "null"));
    CHECK(is_compatible("word", "int"));
    CHECK(is_compatible("int", "word"));
    CHECK_FALSE(is_compatible("int", "double"));
    CHECK_FALSE(is_compatible("string", "int"));
}

TEST_CASE("is_numeric")
{
    using namespace credence::language::hir::type_checking;
    CHECK(is_numeric("int"));
    CHECK(is_numeric("double"));
    CHECK(is_numeric("word"));
    CHECK_FALSE(is_numeric("null"));
    CHECK_FALSE(is_numeric("string"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_scalar")
{
    CHECK(is_valid("main() { auto x, y; x = 5; y = x; }"));
    // a literal does not change a scalar's type
    CHECK(has_semantic_error("main() { auto x; x = 10; x = 3.14; }",
        "right-hand-side '3.14' with type 'double' is not the same type "
        "(int)"));
    CHECK(has_semantic_error("main() { auto x, y; x = 5; y = 2.5; x = y; }",
        "right-hand-side 'y' with type 'double' is not the same type (int)"));
    CHECK(has_semantic_error("main() { auto x; x = \"hello\"; }",
        "left-hand-side 'x' is not a pointer"));
    CHECK(has_semantic_error("main() { auto x, *p, y; y = 1; p = &y; x = p; }",
        "left-hand-side 'x' is not a pointer"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_scalar: word")
{
    // a binary expression or call result is a word, and a word agrees with
    // every type
    CHECK(is_valid(R"b(
main() {
  auto x, a, b, c;
  a = 1;
  b = 2;
  c = 3;
  x = a + b;
  x = c;
}
)b"));
    CHECK(is_valid(R"b(
main() {
  auto x, y;
  x = 1;
  y = (x + 1) * 2;
  x = y;
}
)b"));
    CHECK(is_valid("main() { auto x; x = f(); x = 5; } f() { return(1); }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_assignment_expression")
{
    // a copy of a parameter is a word
    CHECK(is_valid("main() { } f(a) { auto b; b = a; }"));
    CHECK(is_valid("main() { } f(a) { a = a + 2; return(a); }"));
    // a parameter in an expression or a return is allowed
    CHECK(is_valid("main() { } f(a) { auto b; b = a + 1; return(b); }"));
    CHECK(is_valid("main() { } f(a) { return(a); }"));
    CHECK(is_valid("main() { auto x, y; x = y = 2; }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_pointer")
{
    CHECK(is_valid("main() { auto *p, *q, x; x = 1; p = &x; q = p; }"));
    CHECK(is_valid("main() { auto *p; p = \"hello\"; }"));
    CHECK(is_valid("main() { auto *p, *q; p = q; }"));
    CHECK(is_valid("main() { auto *p, x; x = 1; p = &x; p = p + 1; }"));
    CHECK(has_semantic_error("main() { auto *p, x; x = 1; p = x; }",
        "right-hand-side 'x' is not a pointer"));
    CHECK(has_semantic_error(
        "main() { auto *p; p = 1; }", "right-hand-side '1' is not a pointer"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_pointer: pointer type")
{
    // once a pointer points to a type, it may only point to that type
    CHECK(has_semantic_error(
        "main() { auto *p, x, d; x = 1; d = 2.5; p = &x; p = &d; }",
        "'p' is a pointer to 'int', and '&d' is a pointer to 'double'"));
    CHECK(is_valid("main() { auto *p, x, y; x = 1; y = 2; p = &x; p = &y; }"));
    CHECK(has_semantic_error(
        "main() { auto *p, *q, d; d = 2.5; *p = 5; q = &d; p = q; }",
        "'p' is a pointer to 'int'"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture,
    "assign_to_dereference: uninitialized pointer")
{
    // the first assignment through a pointer sets the type it points to
    CHECK(is_valid("main() { auto *m, x; *m = 5; x = *m; }"));
    CHECK(has_semantic_error("main() { auto *m; *m = 5; *m = 2.5; }",
        "'*m' with type 'int' is not the same type (double)"));
    CHECK(has_semantic_error("main() { auto *m, d; d = 2.5; *m = 5; m = &d; }",
        "'m' is a pointer to 'int'"));
    // a dereference before the first assignment
    CHECK(has_semantic_error("main() { auto *m, x; x = *m; *m = 5; }",
        "'m' is an uninitialized pointer"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_dereference")
{
    CHECK(is_valid("main() { auto *p, x; x = 1; p = &x; *p = 2; x = *p; }"));
    CHECK(has_semantic_error("main() { auto *p, x; x = 1; p = &x; *p = 2.5; }",
        "is not the same type"));
    CHECK(has_semantic_error("main() { auto x; x = 1; *x = 2; }",
        "left-hand-side 'x' is not a pointer"));
    CHECK(has_semantic_error(
        "main() { auto *p, *q, x; x = 1; p = &x; q = p; *x = q; }",
        "is not a pointer"));
    // a store through a pointer parameter
    CHECK(is_valid("main() { } f(*b) { auto x; x = 2; *b = x; }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_vector")
{
    CHECK(is_valid("main() { extrn v; v[0] = 5; } v [3] 1, 2, 3;"));
    CHECK(is_valid("main() { auto v[3]; v[0] = 4; v[1] = v[0]; }"));
    CHECK(has_semantic_error(R"b(
main() {
  extrn nmbrs, strs;
  strs[1] = nmbrs[2];
}

nmbrs [3] 10, 20, 30;
strs [3] "hello", "there", "hi";
)b",
        "left-hand-side 'strs[1]' with type 'string' is not the same type"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "get_vector_at_offset")
{
    CHECK(has_semantic_error("main() { extrn v; v[3] = 1; } v [3] 1, 2, 3;",
        "invalid out-of-range vector access 'v' at index '3'"));
    CHECK(has_semantic_error(
        "main() { auto v[3]; v[1000] = 1; }", "is a buffer-overflow"));
    CHECK(has_semantic_error(
        "main() { auto x; x = v[1]; }", "identifier does not exist"));
    CHECK(has_semantic_error(
        "main() { auto v[3]; v[i] = 1; }", "invalid vector offset 'i'"));
    // a scalar offset's constant is bounds checked
    CHECK(has_semantic_error(R"b(
main() {
  auto x, y;
  extrn unit, mess;
  x = unit;
  y = mess[x];
}

unit 5;
mess [3] "too bad", "tough luck", "that sucks";
)b",
        "at index '5', the value of 'x'"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_vector_offset")
{
    CHECK(is_valid("main() { auto x; extrn v; x = v[1]; } v [2] 1, 2;"));
    CHECK(has_semantic_error(
        "main() { auto x, v[3]; x = v[1]; }", "element at '1' does not exist"));
    // a string element and an argv element are pointers
    CHECK(
        is_valid("main() { auto *s; extrn v; s = v[1]; } v [2] \"a\", \"b\";"));
    CHECK(is_valid("main(argc, argv) { auto *s; s = argv[1]; }"));
    CHECK(has_semantic_error(
        "main() { auto x; extrn v; x = v[1]; } v [2] \"a\", \"b\";",
        "left-hand-side 'x' is not a pointer"));
    CHECK(has_semantic_error("main(argc, argv) { auto x; x = argv[1]; }",
        "left-hand-side 'x' is not a pointer"));
    CHECK(has_semantic_error(R"b(
main() {
  extrn v;
  print(v[1]);
}
print(n) {
  return(n);
}
v [2] "a", "b";
)b",
        "invalid argument 'v[1]', parameter 'n' of 'print' is not a pointer"));
    // an offset not known at compile time is the first element's type
    CHECK(is_valid(
        "main() { } f(i) { auto *x; extrn v; x = v[i]; } v [2] \"a\", \"b\";"));
    CHECK(is_valid(R"b(
main() {
  auto i, x, v[3];
  i = 0;
  while (i < 3) {
    v[i] = i;
    i = i + 1;
  }
  x = v[2];
}
)b"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_increment_expression")
{
    CHECK(is_valid("main() { auto x; x = 1; x++; }"));
    CHECK(is_valid("main() { auto x, y; x = 1; y = x + 1; y--; }"));
    CHECK(has_semantic_error("main() { auto x; x++; }",
        "'x' with type 'null' is not a numeric type"));
    // a pointer increment keeps the pointer
    CHECK(is_valid("main() { auto *p, x; x = 1; p = &x; p++; }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_address_of_expression")
{
    CHECK(is_valid("main() { auto *p; extrn v; p = &v[1]; } v [2] 1, 2;"));
    CHECK(is_valid("main() { auto *p, *q; q = \"x\"; p = &q; }"));
    CHECK(has_semantic_error(
        "main() { auto *p; extrn v; p = &v[1]; } v [2] \"a\", \"b\";",
        "'&v[1]' is a pointer to a string pointer"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_dereference")
{
    CHECK(is_valid(R"b(
main() {
  auto *a, b, *c;
  b = 100;
  c = &b;
  a = c;
  *a = 10;
  *c = *a;
}
)b"));
    CHECK(has_semantic_error(
        "main() { auto *p, x; x = *p; }", "'p' is an uninitialized pointer"));
    CHECK(has_semantic_error("main() { auto *p, x, y; p = &x; y = *p; }",
        "'p' points to an uninitialized object"));
    CHECK(has_semantic_error(
        "main() { auto x, y; x = 1; y = *x; }", "'x' is not a pointer"));
    CHECK(is_valid("main() { } f(*a) { auto b; b = *a; }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_unary_expression")
{
    // the parser nests "*p + 1" as "*(p + 1)", the dereference applies to p
    CHECK(is_valid("main() { auto x, *p; x = 1; p = &x; x = *p + 1; }"));
    CHECK(has_semantic_error(
        "main() { auto x, p; x = *p + 1; }", "'p' is not a pointer"));
    CHECK(is_valid("main() { auto x; x = 1; x = -x; x = ~x; x = !x; }"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_union_member")
{
    CHECK(is_valid(R"b(
union data_t { ab "", cd 0, list (0, "") };

main() {
  auto x, *s;
  union data_t m;
  x = m.cd;
  s = m.ab;
}
)b"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0, list (0, "") };

main() {
  auto x;
  union data_t m;
  x = m.list;
}
)b",
        "tag 'm.list' is a tuple of 2 values, and each value is at "
        "'m.list[<index>]'"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  union data_t m;
  x = m.xy;
}
)b",
        "invalid union member access, 'xy' is not a tag of union 'data_t'"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  union data_t m;
  x = data_t.cd;
}
)b",
        "'data_t.cd' is only the right-hand-side of an 'is' expression"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  union data_t m;
  x = m;
}
)b",
        "invalid use of union 'm'"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "assign_to_union_member")
{
    CHECK(is_valid(R"b(
union data_t { ab "", cd 0, ll 0.0f, list (0, "") };

main() {
  union data_t m;
  m.ab = "hello world";
  m.cd = 5;
  m.ll = 5.555f;
  m.list[0] = 5;
  m.list[1] = "hi";
}
)b"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", ll 0.0f };

main() {
  union data_t m;
  m.ll = 5;
}
)b",
        "right-hand-side '5' with type 'int' is not the type of tag 'm.ll' "
        "(float)"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  union data_t m;
  m.ab = 5;
}
)b",
        "right-hand-side '5' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  union data_t m;
  m.cd = "hello";
}
)b",
        "left-hand-side 'm.cd' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { list (0, "") };

main() {
  union data_t m;
  m.list = 5;
}
)b",
        "tag 'm.list' is a tuple of 2 values"));
    CHECK(has_semantic_error(R"b(
union data_t { list (0, "") };

main() {
  union data_t m;
  m.list[0] = "hi";
}
)b",
        "left-hand-side 'm.list[0]' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { list (0, "") };

main() {
  union data_t m;
  m.list[2] = 5;
}
)b",
        "'m.list[2]' is out of range of tuple tag 'm.list' with 2 values"));
    CHECK(has_semantic_error(R"b(
union data_t { list (0, "") };

main() {
  auto i;
  union data_t m;
  i = 0;
  m.list[i] = 5;
}
)b",
        "'m.list[i]' is not a constant offset of a tuple tag"));
    CHECK(is_valid(R"b(
union data_t { list (0, "") };

main() {
  auto x, *s;
  union data_t m;
  m.list[0] = 4;
  m.list[1] = "hi";
  x = m.list[0];
  s = m.list[1];
}
)b"));
    CHECK(has_semantic_error(R"b(
union data_t { list (0, "") };

main() {
  auto x;
  union data_t m;
  x = m.list[2];
}
)b",
        "invalid union access, 'm.list[2]' is out of range of tuple tag "
        "'m.list' with 2 values"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  union data_t m;
  m = 5;
}
)b",
        "union 'm' is assigned through a tag"));
    CHECK(is_valid(R"b(
union data_t { ab "", cd 0, list (0, "") };
union other_t { ef 0, gh "" };

main() {
  union data_t m, n;
  union other_t o;
  m.cd = n.cd;
  m.ab = n.ab;
  m.cd = o.ef;
  m.ab = o.gh;
  m.list[0] = m.cd;
  m.list[1] = o.gh;
}
)b"));
    CHECK(has_semantic_error(R"b(
union data_t { cd 0, ll 0.0f };

main() {
  union data_t m, n;
  m.ll = n.cd;
}
)b",
        "right-hand-side 'n.cd' with type 'int' is not the type of tag 'm.ll' "
        "(float)"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };
union other_t { ef 0 };

main() {
  union data_t m;
  union other_t o;
  m.ab = o.ef;
}
)b",
        "right-hand-side 'o.ef' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  union data_t m, n;
  m.cd = n.ab;
}
)b",
        "left-hand-side 'm.cd' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", list (0, "") };

main() {
  union data_t m, n;
  m.list[0] = n.list[1];
}
)b",
        "left-hand-side 'm.list[0]' is not a pointer"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", list (0, "") };

main() {
  union data_t m, n;
  m.ab = n.list;
}
)b",
        "tag 'n.list' is a tuple of 2 values"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_is_expression")
{
    CHECK(is_valid(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  union data_t m;
  m.cd = 5;
  if (m is data_t.cd) {
    x = m.cd;
  }
}
)b"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };
union other_t { ef 0 };

main() {
  auto x;
  union data_t m;
  x = m is other_t.ef;
}
)b",
        "right-hand-side 'other_t.ef' is not a tag of union 'data_t'"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  union data_t m;
  x = m.cd is data_t.cd;
}
)b",
        "left-hand-side 'm.cd' is not a union variable"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "get_union_tag")
{
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x, n;
  n = 5;
  x = n.cd;
}
)b",
        "invalid member access, 'n' is not a union variable"));
    CHECK(has_semantic_error(R"b(
union data_t { ab "", cd 0 };

main() {
  auto x;
  x = data_t;
}
)b",
        "invalid use of union definition 'data_t'"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture, "type_check_function_expression")
{
    CHECK(is_valid(R"b(
main(argc, argv) {
  auto *m, v[2], x;
  m = "pointer";
  x = 5;
  show("hi");
  show(m);
  show(argv[1]);
  show(v);
  print(x);
  print(x + 1);
  show(print(x));
}
show(*s) {
  print2(s);
}
print2(*t) {
  return(t);
}
print(n) {
  return(n);
}
)b"));
    CHECK(has_semantic_error(R"b(
main() {
  show("hi");
}
show(s) {
  return(s);
}
)b",
        "invalid argument 'hi', parameter 's' of 'show' is not a pointer"));
    CHECK(has_semantic_error(R"b(
main() {
  auto *m;
  m = "pointer";
  show(m);
}
show(*s) {
  print2(s);
}
print2(t) {
  return(t);
}
)b",
        "invalid argument 's', parameter 't' of 'print2' is not a pointer"));
    CHECK(has_semantic_error(R"b(
main() {
  show(5);
}
show(*s) {
  return(s);
}
)b",
        "invalid argument '5', parameter 's' of 'show' is a pointer"));
    CHECK(has_semantic_error(R"b(
main() {
  auto x;
  x = 2.5;
  show(x);
}
show(*s) {
  return(s);
}
)b",
        "invalid argument 'x', parameter 's' of 'show' is a pointer"));
}

TEST_CASE_FIXTURE(Type_Checking_Fixture,
    "type_check_library_function_expression")
{
    CHECK(is_valid(R"b(
main() {
  auto x, *s, v[2];
  x = 5;
  s = "%d\n";
  v[0] = "a";
  v[1] = "b";
  print("hello");
  print(s);
  print(&x);
  print(v[1]);
  printf(s, x);
  printf("%d %d\n", x, x);
  putchar('a');
  getchar();
}
)b"));
    // a user-defined function of the same name is not checked
    CHECK(is_valid("main() { print(5, 6); } print(a, b) { return(a); }"));
    CHECK(has_semantic_error("main() { print(\"a\", \"b\"); }",
        "invalid argument count '2' of 'print', expected '1'"));
    CHECK(has_semantic_error("main() { getchar(1); }",
        "invalid argument count '1' of 'getchar', expected '0'"));
    CHECK(has_semantic_error("main() { printf(); }",
        "invalid argument count '0' of 'printf', expected 1 to '10'"));
    CHECK(has_semantic_error(
        "main() { printf(\"%d\", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10); }",
        "invalid argument count '11' of 'printf', expected 1 to '10'"));
    CHECK(has_semantic_error("main() { print(5); }",
        "invalid argument '5' of 'print', not a string or an address"));
    CHECK(has_semantic_error("main() { auto *p, x; x = 5; p = &x; print(p); }",
        "invalid argument 'p' of 'print', not a string or an address"));
    CHECK(has_semantic_error("main() { auto x; x = 5; printf(x); }",
        "invalid format string 'x' of 'printf'"));
}
