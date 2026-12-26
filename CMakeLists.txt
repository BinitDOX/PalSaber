include(qpm_defines.cmake)
include(${EXTERN_DIR}/includes/kaleb/shared/cmake/assets.cmake)

cmake_minimum_required(VERSION 3.21)
project(${COMPILE_ID})

file(READ ${CMAKE_CURRENT_SOURCE_DIR}/qpm.json PALSABER_QPM)
string(JSON MOD_VERSION GET "${PALSABER_QPM}" info version)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED 20)

set(SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_link_options(-Wl,--exclude-libs,ALL)
add_compile_options(-frtti -fexceptions -fvisibility=hidden)
add_compile_options(-O3)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
add_compile_definitions(VERSION=\"${MOD_VERSION}\")
add_compile_definitions(MOD_ID=\"${MOD_ID}\")

RECURSE_FILES(cpp_file_list ${SOURCE_DIR}/*.cpp)
RECURSE_FILES(c_file_list ${SOURCE_DIR}/*.c)
RECURSE_FILES(inline_hook_c ${EXTERN_DIR}/includes/beatsaber-hook/shared/inline-hook/*.c)
RECURSE_FILES(inline_hook_cpp ${EXTERN_DIR}/includes/beatsaber-hook/shared/inline-hook/*.cpp)

add_library(${COMPILE_ID} SHARED ${cpp_file_list} ${c_file_list} ${inline_hook_c} ${inline_hook_cpp} include/assets.hpp)

foreach(folder ${CMAKE_CURRENT_SOURCE_DIR} ${EXTERN_DIR} ${CMAKE_ANDROID_NDK} ${ANDROID_NDK})
    get_filename_component(real_folder "${folder}" REALPATH)
    target_compile_options(${COMPILE_ID} PRIVATE "-ffile-prefix-map=${folder}/=" "-ffile-prefix-map=${real_folder}/=")
endforeach()
target_compile_options(${COMPILE_ID} PRIVATE -ffunction-sections -fdata-sections)
target_link_options(${COMPILE_ID} PRIVATE -Wl,--gc-sections)

add_assets(${COMPILE_ID}-assets STATIC ${CMAKE_CURRENT_LIST_DIR}/assets ${INCLUDE_DIR}/assets.hpp)
target_link_libraries(${COMPILE_ID} PRIVATE ${COMPILE_ID}-assets)

get_target_property(all_sources ${COMPILE_ID} SOURCES)
list(FILTER all_sources INCLUDE REGEX "\\.c$")
set_source_files_properties(${all_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(${COMPILE_ID} PRIVATE "<pch.hpp>")

target_include_directories(${COMPILE_ID} PRIVATE .)
target_include_directories(${COMPILE_ID} PRIVATE ${SOURCE_DIR})
target_include_directories(${COMPILE_ID} PRIVATE ${INCLUDE_DIR})
target_include_directories(${COMPILE_ID} PUBLIC ${SHARED_DIR})
target_include_directories(${COMPILE_ID} PRIVATE ${EXTERN_DIR}/includes/${CODEGEN_ID}/include)

target_link_libraries(${COMPILE_ID} PRIVATE -llog -lz)
include(extern.cmake)

add_custom_command(TARGET ${COMPILE_ID} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory symbols
        COMMAND ${CMAKE_COMMAND} -E copy lib${COMPILE_ID}.so symbols/lib${COMPILE_ID}.so
        COMMAND ${CMAKE_STRIP} -d --strip-all lib${COMPILE_ID}.so)
