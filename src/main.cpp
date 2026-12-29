#include <Geode/Geode.hpp>

using namespace geode::prelude;

// Individual QoL features live in src/features/*.cpp and register
// their own hooks with $modify. They are automatically compiled by CMakeLists.txt.

$on_mod(Loaded) {
    log::info("generalQOL loaded (v{})", Mod::get()->getVersion());
}
