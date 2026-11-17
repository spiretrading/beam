#include "Beam/Utilities/DoctestMain.hpp"

namespace {
  auto main_thread = std::thread::id();
}

TEST_SUITE("DoctestMain") {
  TEST_CASE("main_thread") {
    REQUIRE(std::this_thread::get_id() == main_thread);
  }
}

int main(int argc, char** argv) {
  main_thread = std::this_thread::get_id();
  return Beam::Details::run_doctest(argc, argv, 600);
}
