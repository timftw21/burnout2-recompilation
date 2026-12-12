# DXVK Native supplies the D3D11 interfaces and Vulkan implementation, without Wine.
find_package(OpenSSL REQUIRED)
find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
foreach(option IN ITEMS SDL_STATIC SDL_TEST_LIBRARY SDL_TESTS SDL_EXAMPLES SDL_INSTALL SDL_GPU SDL_RENDER SDL_OPENGL SDL_OPENGLES SDL_VULKAN)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_VULKAN ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(sdl3)
pkg_check_modules(B2_VKD3D REQUIRED IMPORTED_TARGET b2-vkd3d-shader>=2.2)
set(b2_shader_compiler_inputs ${B2_VKD3D_LINK_LIBRARIES}
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/vkd3d-copy-propagation.patch")
include("${CMAKE_CURRENT_LIST_DIR}/dxvk-native.cmake")
add_library(b2-platform INTERFACE)
target_include_directories(b2-platform SYSTEM INTERFACE
    "${b2_dxvk_source_SOURCE_DIR}/include/native"
    "${b2_dxvk_source_SOURCE_DIR}/include/native/windows"
    "${b2_dxvk_source_SOURCE_DIR}/include/native/directx")
target_compile_definitions(b2-platform INTERFACE DXVK_WSI_SDL3)
target_compile_options(b2-platform INTERFACE "$<$<COMPILE_LANGUAGE:CXX>:-fms-extensions;-Wno-ignored-attributes>")
target_link_libraries(b2-platform INTERFACE OpenSSL::Crypto Threads::Threads ${CMAKE_DL_LIBS})
add_library(b2-d3d11 INTERFACE)
target_link_libraries(b2-d3d11 INTERFACE b2-platform SDL3::SDL3-shared
    b2-dxvk-d3d11 b2-dxvk-dxgi)
add_library(b2-hlsl INTERFACE)
target_link_libraries(b2-hlsl INTERFACE PkgConfig::B2_VKD3D)
