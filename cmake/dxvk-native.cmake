# Muon builds the pinned sources without requiring Python/Meson.
FetchContent_Declare(b2_dxvk_source
    URL https://codeload.github.com/doitsujin/dxvk/tar.gz/refs/tags/v3.2.1
    URL_HASH SHA256=232E5F2F31528C0426A95664F29E5525B61B102F5FFD2AB02CB77B6BFD3DBCE7
    SOURCE_DIR "${CMAKE_BINARY_DIR}/_deps/dxvk-3.2.1-src"
    SOURCE_SUBDIR b2-no-cmake DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_Declare(b2_muon
    URL https://codeload.github.com/muon-build/muon/tar.gz/dca69abaa0ee71063fc89c5f2df9acf35f1512ab
    URL_HASH SHA256=131FFAFA9946F441192BE96574982D86AF82B29F57A487C729ECAAB276B924B3
    SOURCE_SUBDIR b2-no-cmake DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_MakeAvailable(b2_dxvk_source b2_muon)

function(b2_dxvk_submodule name destination repository revision checksum)
    FetchContent_Declare(${name}
        URL "https://codeload.github.com/${repository}/tar.gz/${revision}"
        URL_HASH "SHA256=${checksum}"
        SOURCE_DIR "${b2_dxvk_source_SOURCE_DIR}/${destination}"
        SOURCE_SUBDIR b2-no-cmake DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    FetchContent_MakeAvailable(${name})
endfunction()
b2_dxvk_submodule(b2_dxvk_vulkan include/vulkan KhronosGroup/Vulkan-Headers
    6802bb4733b63ed5efd3adb308a6c885ef180ea1 9044FBB356160E43201DC2094ACB44C8A906722A63A35F48FC0F051579DB9BB6)
b2_dxvk_submodule(b2_dxvk_spirv include/spirv KhronosGroup/SPIRV-Headers
    04f10f650d514df88b76d25e83db360142c7b174 1B220E3EEC1714F0451B0E3652979BD280EDF10893F617837B88E6359A804DED)
b2_dxvk_submodule(b2_dxvk_spv subprojects/dxbc-spirv doitsujin/dxbc-spirv
    2ecf5bc90a18faf8ed54d2e54f5bb973fdfc445f DD9A0F1500139ACEDA7FA2703A95BAACF5923860CAD843EFB6B7A3A9B7008E43)
b2_dxvk_submodule(b2_dxvk_spv_headers subprojects/dxbc-spirv/submodules/spirv_headers KhronosGroup/SPIRV-Headers
    c8ad050fcb29e42a2f57d9f59e97488f465c436d 5B6F38B430F1C68C7395C570053403DA14EB4CECC7FCB4040E7A5248C2F63874)
b2_dxvk_submodule(b2_dxvk_directx include/native/directx Joshua-Ashton/mingw-directx-headers
    9df86f2341616ef1888ae59919feaa6d4fad693d 9C1B8BBFD2D6C758FAC4D93C2808A46BC1EEE429FE656B4F21B29E02615AA8AA)
# The release's display submodule identifies itself as 0.5.0-dev. Use stable 0.4.0.
b2_dxvk_submodule(b2_dxvk_display subprojects/libdisplay-info doitsujin/libdisplay-info
    c67a3e9bedb05ab61c7443704a1a107e76254595 34F2109F3BA5A56F4E12062210261C98214F32B5568684311AA029DA518BF2FD)

find_program(b2_dxvk_patch patch REQUIRED)
find_program(b2_dxvk_ninja ninja REQUIRED)
find_program(b2_dxvk_glslang NAMES glslang glslangValidator REQUIRED)
find_program(b2_dxvk_perl perl REQUIRED)
file(READ "${b2_dxvk_source_SOURCE_DIR}/subprojects/libdisplay-info/meson.build" b2_display_build)
if(NOT b2_display_build MATCHES "gen-search-table[.]pl")
    execute_process(COMMAND "${b2_dxvk_patch}" -p1 -i "${CMAKE_CURRENT_LIST_DIR}/dxvk-native.patch"
        WORKING_DIRECTORY "${b2_dxvk_source_SOURCE_DIR}" COMMAND_ERROR_IS_FATAL ANY)
endif()
configure_file("${CMAKE_CURRENT_LIST_DIR}/dxvk-pnp.pl"
    "${b2_dxvk_source_SOURCE_DIR}/subprojects/libdisplay-info/tool/gen-search-table.pl" COPYONLY)

get_directory_property(b2_sdl_version DIRECTORY "${sdl3_SOURCE_DIR}" DEFINITION PROJECT_VERSION)
set(b2_dxvk_so_version 0.30201)
set(b2_dxvk_work "${CMAKE_BINARY_DIR}/_deps/dxvk-3.2.1/$<CONFIG>")
set(b2_dxvk_library_dir "${b2_dxvk_work}/lib")
set(b2_dxvk_libraries "${b2_dxvk_library_dir}/libdxvk_d3d11.so.${b2_dxvk_so_version}"
    "${b2_dxvk_library_dir}/libdxvk_dxgi.so.${b2_dxvk_so_version}")
add_custom_command(OUTPUT ${b2_dxvk_libraries}
    COMMAND "${CMAKE_COMMAND}"
        "-DB2_DXVK_SOURCE=${b2_dxvk_source_SOURCE_DIR}"
        "-DB2_MUON_SOURCE=${b2_muon_SOURCE_DIR}"
        "-DB2_WORK=${b2_dxvk_work}"
        "-DB2_CC=${CMAKE_C_COMPILER}" "-DB2_CXX=${CMAKE_CXX_COMPILER}"
        "-DB2_NINJA=${b2_dxvk_ninja}" "-DB2_STRIP=${CMAKE_STRIP}"
        "-DB2_DXVK_SO_VERSION=${b2_dxvk_so_version}"
        "-DB2_SDL_VERSION=${b2_sdl_version}"
        "-DB2_SDL_INCLUDE=${sdl3_SOURCE_DIR}/include"
        "-DB2_SDL_LIB=$<TARGET_FILE_DIR:SDL3-shared>"
        -P "${CMAKE_CURRENT_LIST_DIR}/build-dxvk.cmake"
    DEPENDS SDL3-shared "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/build-dxvk.cmake"
        "${CMAKE_CURRENT_LIST_DIR}/dxvk-native.patch" "${CMAKE_CURRENT_LIST_DIR}/dxvk-pnp.pl"
        "${b2_dxvk_source_SOURCE_DIR}/subprojects/libdisplay-info/tool/gen-search-table.pl"
        "${b2_dxvk_source_SOURCE_DIR}/subprojects/libdisplay-info/meson.build"
    USES_TERMINAL VERBATIM)
add_custom_target(b2-dxvk-native DEPENDS ${b2_dxvk_libraries})
foreach(component IN ITEMS d3d11 dxgi)
    add_library(b2-dxvk-${component} SHARED IMPORTED GLOBAL)
    set_target_properties(b2-dxvk-${component} PROPERTIES
        IMPORTED_SONAME "libdxvk_${component}.so.0"
        IMPORTED_CONFIGURATIONS "${CMAKE_CONFIGURATION_TYPES}")
    foreach(config IN ITEMS "${CMAKE_BUILD_TYPE}" ${CMAKE_CONFIGURATION_TYPES})
        string(REPLACE "$<CONFIG>" "${config}" location "${b2_dxvk_library_dir}/libdxvk_${component}.so.${b2_dxvk_so_version}")
        set(property IMPORTED_LOCATION)
        if(config)
            string(TOUPPER "${config}" upper)
            string(APPEND property "_${upper}")
        endif()
        set_property(TARGET b2-dxvk-${component} PROPERTY ${property} "${location}")
    endforeach()
    add_dependencies(b2-dxvk-${component} b2-dxvk-native)
endforeach()
