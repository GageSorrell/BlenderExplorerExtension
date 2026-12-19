cmake_minimum_required(VERSION 3.24)
project(BlenderExplorerExtension LANGUAGES CXX)

include(FetchContent)

set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(nlohmann_json
    URL https://codeload.github.com/nlohmann/json/tar.gz/65ee68451d8eb2b5f3a30b410476ab83deb3289b # v3.12.0
    URL_HASH SHA256=13ef31d691947940a08909f8e0772f1d7d68e5da1678ee812a49c4bb0c996b2f
)
FetchContent_MakeAvailable(nlohmann_json)

set(JSON_VALIDATOR_INSTALL OFF CACHE INTERNAL "")
set(JSON_VALIDATOR_BUILD_TESTS OFF CACHE INTERNAL "")
set(JSON_VALIDATOR_BUILD_EXAMPLES OFF CACHE INTERNAL "")
FetchContent_Declare(json_schema_validator
    URL https://codeload.github.com/pboettch/json-schema-validator/tar.gz/55b49c221b41c8369342d4d23e52d9f31119c848 # 2.4.0
    URL_HASH SHA256=3d611d7d829197a9083688e0399f75f562a547cc7859ceb6dd4f51bfeaa18d63
)
FetchContent_MakeAvailable(json_schema_validator)

set(settings_schema "${CMAKE_CURRENT_SOURCE_DIR}/schemas/settings.schema.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${settings_schema}")
file(READ "${settings_schema}" settings_schema_json)
configure_file(src/settings_schema.h.in generated/settings_schema.h @ONLY)

add_library(blender_explorer_settings STATIC src/settings.cpp)
target_compile_features(blender_explorer_settings PUBLIC cxx_std_17)
target_compile_definitions(blender_explorer_settings PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_include_directories(blender_explorer_settings PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(blender_explorer_settings PRIVATE nlohmann_json_schema_validator)

include(CTest)
if(BUILD_TESTING)
    add_executable(settings_tests tests/settings_tests.cpp)
    target_link_libraries(settings_tests PRIVATE blender_explorer_settings nlohmann_json::nlohmann_json)
    add_test(NAME settings COMMAND settings_tests)
endif()
