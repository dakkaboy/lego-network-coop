cmake_minimum_required(VERSION 3.21)
project(lego_dlss LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The NGX backend requires a 64-bit Windows build")
endif()
set(NGX_SDK "" CACHE PATH "NVIDIA DLSS SDK root")
find_path(NGX_INCLUDE nvsdk_ngx.h HINTS "${NGX_SDK}/include" REQUIRED)
find_library(NGX_LIBRARY nvsdk_ngx_s HINTS "${NGX_SDK}/lib/Windows_x86_64/x64" REQUIRED)
add_library(lego-dlss STATIC dlss.cpp frame_generation.cpp)
target_compile_features(lego-dlss PUBLIC cxx_std_17)
set_property(TARGET lego-dlss PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
target_include_directories(lego-dlss PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${NGX_INCLUDE}")
target_link_libraries(lego-dlss PUBLIC "${NGX_LIBRARY}" d3d11 d3d12 dxgi)
add_executable(lego-dlss-worker worker.cpp)
set_property(TARGET lego-dlss-worker PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
target_link_libraries(lego-dlss-worker PRIVATE lego-dlss)
add_custom_command(TARGET lego-dlss-worker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${NGX_SDK}/lib/Windows_x86_64/rel/nvngx_dlss.dll" "$<TARGET_FILE_DIR:lego-dlss-worker>")
add_executable(lego-dlaa-gpu gpu_worker.cpp)
set_property(TARGET lego-dlaa-gpu PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
target_link_libraries(lego-dlaa-gpu PRIVATE lego-dlss d3dcompiler)
add_custom_command(TARGET lego-dlaa-gpu POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${NGX_SDK}/lib/Windows_x86_64/rel/nvngx_dlss.dll" "$<TARGET_FILE_DIR:lego-dlaa-gpu>")
add_custom_command(TARGET lego-dlaa-gpu POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${NGX_SDK}/lib/Windows_x86_64/rel/nvngx_dlssg.dll" "$<TARGET_FILE_DIR:lego-dlaa-gpu>")
find_program(DXC dxc HINTS "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64" REQUIRED)
foreach(entry mesh shade capture spotMask)
    set(header "${CMAKE_CURRENT_BINARY_DIR}/contact_${entry}.h")
    add_custom_command(OUTPUT "${header}" COMMAND "${DXC}" -T cs_6_5 -E "${entry}" -O3
        -Fh "${header}" -Vn "contact_${entry}" "${CMAKE_CURRENT_SOURCE_DIR}/contact_shadows.hlsl"
        DEPENDS contact_shadows.hlsl VERBATIM)
    target_sources(lego-dlaa-gpu PRIVATE "${header}")
endforeach()
target_include_directories(lego-dlaa-gpu PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
