find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(blup_internal_cheat SHARED
    dllmain.cpp
    cheat_menu.cpp
    cheat_menu.hpp
    cheat_state.hpp
)

set_target_properties(blup_internal_cheat PROPERTIES
    OUTPUT_NAME "blup_internal_cheat"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)

target_compile_features(blup_internal_cheat PRIVATE cxx_std_20)
target_compile_definitions(blup_internal_cheat PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(blup_internal_cheat PRIVATE imgui::imgui nlohmann_json::nlohmann_json d3d11)
