#include <doctest/doctest.h> // for ResultBuilder, REQUIRE, TestCase

#include <credence/error.h>                          // for Credence_Exception
#include <credence/language/hir/analysis/analysis.h> // for Context, analyze
#include <credence/language/hoisting.h>              // for hoist_symbols
#include <credence/language/parser/parser.h>         // for parse
#include <credence/object/table.h>                   // for Vector, Tagged_Union
#include <credence/types.h>                          // for Typed_RValue
#include <credence/util.h>                           // for STRINGIFY, contains
#include <easyjson.h>                                // for JSON
#include <filesystem>                                // for path
#include <format>                                    // for format
#include <memory>                                    // for make_shared
#include <string>                                    // for basic_string, string
#include <string_view>                               // for string_view
#include <variant>                                   // for get

namespace fs = std::filesystem;

#define ROOT_PATH STRINGIFY(ROOT_TEST_PATH)

inline std::filesystem::path get_root_path()
{
    if (const char* env_root = std::getenv("CREDENCE_TEST_ROOT"))
        return fs::path(env_root);
    return fs::path(ROOT_PATH);
}

struct Analysis_Fixture
{
    using Node = credence::util::AST_Node;
    using Context = credence::language::hir::analysis::Context;

    /**
     * @brief Run semantic analysis on a B program
     */
    static inline Context make_context(std::string const& source, Node& ast)
    {
        ast = credence::language::parser::parse(source);
        auto symbols = credence::language::hoist_symbols(ast);
        auto context =
            Context{ .objects =
                         std::make_shared<credence::object::Object_Table>() };
        context.objects->hoisted_symbols() = symbols;
        credence::language::hir::analysis::define_definitions(context, ast);
        return context;
    }

    /**
     * @brief Get a B program's semantic error, or empty if it has none
     */
    static inline std::string get_semantic_error(std::string const& source)
    {
        try {
            Node ast{};
            make_context(source, ast);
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
};

TEST_CASE_FIXTURE(Analysis_Fixture, "Type Checking")
{
    // clang-format off
    // Type checking test cases from test/fixtures/types
    // each index corresponds to an ast in the fixtures
    const auto statuses = {
        false, false, false, false,
        false, false,  true,  false,
        false, true,  false, false,
        false, false, false, true,
        false, true, true, true,
        true, true
    };
    // clang-format on
    auto type_fixtures_path = get_root_path();
    type_fixtures_path.append("test/fixtures/types/ast");
    for (std::size_t i = 1; i <= statuses.size(); i++) {
        auto* status = statuses.begin() + i - 1;
        auto file_path =
            fs::path(type_fixtures_path).append(std::format("{}.json", i));
        auto path_contents =
            easyjson::JSON::load_file(file_path.string()).to_deque();
        if (*status)
            CHECK_NOTHROW_MESSAGE(credence::language::hir::analysis::analyze(
                                      path_contents[0], path_contents[1]),
                std::format("expected '{}.json' to not throw", i));
        else
            CHECK_THROWS_MESSAGE(credence::language::hir::analysis::analyze(
                                     path_contents[0], path_contents[1]),
                std::format("expected '{}.json' to throw", i));
    }
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_definitions")
{
    Node ast{};
    auto context = make_context(R"b(
main() {
  extrn unit;
  auto x, arr[3];
  x = unit;
}

add(a, *b) {
  return(a);
}

unit 10;
)b",
        ast);
    auto objects = context.objects;
    REQUIRE(objects->function_contains("main"));
    REQUIRE(objects->function_contains("add"));
    REQUIRE(objects->labels().contains("add"));
    auto& parameters = objects->get_stack_frame("add").parameters;
    REQUIRE(parameters.size() == 2);
    REQUIRE(parameters[0] == "a");
    REQUIRE(parameters[1] == "*b");
    REQUIRE(objects->get_stack_frame("main").vectors.at("arr").size == 3);
    REQUIRE(!objects->is_global_vector("arr"));
    REQUIRE(objects->get_global_vector("unit").data["0"] ==
            credence::type::Typed_RValue{ "10", "int", 4UL });
    REQUIRE(objects->globals().is_defined("unit"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_vector_definition")
{
    CHECK(has_semantic_error(
        "main() { } v [2] 1, 2, 3;", "invalid vector definition"));
    Node ast{};
    auto context = make_context("main() { } v [2] 1, 2.5;", ast);
    REQUIRE(context.vectors.at("v").size == 2);
    REQUIRE(context.vectors.at("v").data.at("0").type == "int");
    REQUIRE(context.vectors.at("v").data.at("1").type == "double");
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_global_vector")
{
    CHECK(has_semantic_error("main() { } v [2] 1, 2; v [1] 3;",
        "identifier is already defined in global scope"));
    // a vector with empty brackets is sized by its values
    Node ast{};
    auto context = make_context("main() { } v [] 1, 2, 3;", ast);
    REQUIRE(context.vectors.at("v").size == 3);
    CHECK(has_semantic_error(
        "main() { } v [];", "a vector has a size or values"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_variable_declaration")
{
    Node ast{};
    auto context = make_context("main() { extrn unit; } unit 10;", ast);
    REQUIRE(context.vectors.at("unit").size == 1);
    REQUIRE(context.vectors.at("unit").data.at("0").type == "int");
    REQUIRE(context.objects->get_global_vector("unit").size == 1);
    CHECK(has_semantic_error("main() { } unit 10; unit 5;",
        "identifier is already defined in global scope"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_union_definition")
{
    Node ast{};
    auto context = make_context(
        "union data_t { ab \"\", cd 0, list (0, \"\") }; main() { }", ast);
    auto const& tags = context.unions.at("data_t").tags;
    REQUIRE(tags.at("ab").front().type == "string");
    REQUIRE(tags.at("cd").front().type == "int");
    REQUIRE(tags.at("list").size() == 2);
    auto const& entries = context.objects->get_union("data_t").entries;
    using Typed_RValue = credence::type::Typed_RValue;
    REQUIRE(std::get<Typed_RValue>(entries.at("ab")).type == "string");
    REQUIRE(std::get<Typed_RValue>(entries.at("cd")) ==
            Typed_RValue{ "0", "int", 4 });
    auto const& list = std::get<credence::object::Vector>(entries.at("list"));
    REQUIRE(list.size == 2);
    REQUIRE(list.data.at("0").type == "int");
    REQUIRE(list.data.at("1").type == "string");
    CHECK(has_semantic_error(
        "union data_t { ab 0 }; union data_t { cd 0 }; main() { }",
        "union is already defined"));
    CHECK(has_semantic_error("union data_t { ab 0, ab 1 }; main() { }",
        "tag 'ab' is already defined in union"));
    CHECK(has_semantic_error(
        "union data_t { }; main() { }", "a union has a tag"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_union_statement")
{
    Node ast{};
    auto context = make_context(
        "union data_t { ab 0 }; main() { union data_t m, k; }", ast);
    REQUIRE(context.frames.at("main").unions.at("m") == "data_t");
    REQUIRE(context.frames.at("main").unions.at("k") == "data_t");
    CHECK(has_semantic_error(
        "main() { union data_t m; }", "union is not defined"));
    CHECK(has_semantic_error(
        "union data_t { ab 0 }; main() { auto m; union data_t m; }",
        "identifier is already defined in union declaration"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_union_declaration")
{
    Node ast{};
    auto context = make_context(R"b(
union data_t { ab 0, ll 0.0f };
union data_t k;

main() {
  extrn k;
  k.ll = 5.555f;
}
)b",
        ast);
    REQUIRE(context.objects->union_globals().at("k").symbol == "data_t");
    REQUIRE(context.frames.at("main").unions.at("k") == "data_t");
    CHECK(has_semantic_error(
        "union data_t k; main() { }", "union is not defined"));
    CHECK(has_semantic_error("union data_t { ab 0 }; union data_t k; k 5; "
                             "main() { }",
        "identifier is already defined in global scope"));
    // a global union variable is declared in a function with extrn
    CHECK(has_semantic_error(
        "union data_t { ab 0 }; union data_t k; main() { k.ab = 1; }",
        "not declared with 'auto' or 'extrn'"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_function_definition")
{
    CHECK(has_semantic_error(
        "main() { } main() { }", "function name already exists"));
    Node ast{};
    auto context = make_context("main() { } f(a, *b, c[2]) { }", ast);
    auto& frame = context.frames.at("f");
    REQUIRE(frame.parameters.size() == 3);
    REQUIRE(frame.locals.at("a").type == "word");
    REQUIRE(frame.locals.at("b").storage ==
            credence::language::hir::type_checking::Storage::POINTER);
    REQUIRE(frame.locals.at("c").storage ==
            credence::language::hir::type_checking::Storage::POINTER);
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_auto_statement")
{
    CHECK(has_semantic_error(
        "main() { auto x, x; }", "already defined in auto declaration"));
    CHECK(
        has_semantic_error("main() { auto v[1000]; }", "is a stack overflow"));
    Node ast{};
    auto context = make_context("main() { auto x, *p, v[3]; }", ast);
    auto& frame = context.frames.at("main");
    REQUIRE(frame.locals.at("x").type == "null");
    REQUIRE(frame.locals.at("p").storage ==
            credence::language::hir::type_checking::Storage::POINTER);
    REQUIRE(frame.vectors.at("v").size == 3);
    auto shared =
        make_context("f() { auto a[2]; } main() { auto a[5]; f(); }", ast);
    REQUIRE(shared.objects->get_stack_frame("f").vectors.at("a").size == 2);
    REQUIRE(shared.objects->get_stack_frame("main").vectors.at("a").size == 5);
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_extrn_statement")
{
    CHECK(has_semantic_error(
        "main() { extrn v; }", "symbol not defined in global scope"));
    CHECK(get_semantic_error("main() { extrn v; } v 1;").empty());
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_label_statement")
{
    CHECK(has_semantic_error(
        "main() { auto x; a: x = 1; a: x = 2; }", "label is already defined"));
    CHECK(get_semantic_error(
        "main() { auto x; a: x = 1; } f() { auto x; a: x = 1; }")
            .empty());
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_goto_statement")
{
    CHECK(has_semantic_error("main() { goto b; }", "label does not exist"));
    CHECK(get_semantic_error("main() { auto x; a: x = 1; goto a; }").empty());
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_return_statement")
{
    // a function may return from more than one statement
    CHECK(get_semantic_error(R"b(
main() {
  auto x;
  x = 1;
  if (x) return(1);
  return(2);
}
)b")
            .empty());
    CHECK(get_semantic_error(R"b(
exp(x, y) {
  if (x == 1 || y == 1)
    return(x * y);
  return(exp(x - 1, y - 1));
}

main() { }
)b")
            .empty());
    // but each return value must be the same type
    CHECK(has_semantic_error(R"b(
main() {
  auto x;
  x = 1;
  if (x) return(1);
  return(2.5);
}
)b",
        "is not the same type as a previous return"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_switch_statement")
{
    CHECK(has_semantic_error(R"b(
main() {
  auto x, *p;
  x = 1;
  switch (x) {
    case 1:
      p = x;
      break;
  }
}
)b",
        "right-hand-side 'x' is not a pointer"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "check_while_statement")
{
    CHECK(has_semantic_error(R"b(
main() {
  auto x, y;
  x = 1;
  while (x < 3) {
    y = "s";
  }
}
)b",
        "left-hand-side 'y' is not a pointer"));
}

TEST_CASE_FIXTURE(Analysis_Fixture, "define_function_parameters")
{
    using credence::language::hir::type_checking::Storage;
    Node ast{};
    auto context = make_context(R"b(
main() {
  show("hi", 1);
}
show(*s, n) {
  return(n);
}
fill(v[2]) {
  return(v);
}
)b",
        ast);
    auto const& show = context.parameters.at("show");
    REQUIRE(show.size() == 2);
    CHECK(show[0].first == "s");
    CHECK(show[0].second == Storage::POINTER);
    CHECK(show[1].first == "n");
    CHECK(show[1].second == Storage::SCALAR);
    CHECK(context.parameters.at("fill")[0].second == Storage::POINTER);
    CHECK(context.parameters.at("main").empty());
    CHECK(context.objects->get_stack_frame("show").parameters.front() == "*s");
}
