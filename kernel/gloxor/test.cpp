import glox;
import gloxor.system.logging;
import std;
#include "test.hpp"
extern "C"
{
extern gx::ktest _moduleTesting[];
extern gx::ktest _moduleTestingEnd[];
}

namespace gx {
extern "C++"
{
void ktest_context_t::run()
{
    auto test_count = _moduleTestingEnd - _moduleTesting;
    gx::println("There are % tests", test_count);
    int pass_counter = 0;
    for (auto it = _moduleTesting; it != _moduleTestingEnd; ++it) {
        using namespace std::string_view_literals;
        auto res = it->init();
        if (not res) {
            gx::println("Test % failed", it->name);
        }
        pass_counter += res ? 1 : 0;
    }

    gx::println(
        "Tests: % passed; % failed;\r\n",
        pass_counter,
        test_count - pass_counter
    );
    gx::println(
        "Asserts: % count; % passed; % failed;\r\n",
        assert_counter,
        success_counter,
        failed_counter
    );
}
}
} // namespace gx
