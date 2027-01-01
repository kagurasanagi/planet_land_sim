cmake_minimum_required(VERSION 3.20)
project(PlanetCore C CXX)

# 計算の部分。core.dll は Python からも呼べる窓口、core_test.exe は部品ごとの確かめ
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# 追加の部品なしで動くように、VC の部品は中に入れる。exp や log は Windows の ucrtbase.dll を使う（Python と同じ答えにするため）
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_link_options(/NODEFAULTLIB:libucrt.lib /DEFAULTLIB:ucrt.lib)
add_compile_options(/utf-8 /W3 /wd4244 /wd4267 /wd4305 /wd4838 /fp:precise)
add_compile_definitions(NOMINMAX _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)

set(NP third_party/numpy)
add_library(numpy_random STATIC ${NP}/distributions.c ${NP}/logfactorial.c ${NP}/pcg64.c)
target_include_directories(numpy_random PUBLIC ${NP})
target_compile_options(numpy_random PUBLIC /wd4146)

file(GLOB SRC CONFIGURE_DEPENDS src/*.cpp)
list(FILTER SRC EXCLUDE REGEX "api\\.cpp$")
add_library(corelib STATIC ${SRC})
target_include_directories(corelib PUBLIC src)
target_link_libraries(corelib PUBLIC numpy_random)

add_library(core SHARED src/api.cpp)
target_link_libraries(core PRIVATE corelib)

file(GLOB TESTS CONFIGURE_DEPENDS test/*.cpp)
add_executable(core_test ${TESTS})
target_link_libraries(core_test PRIVATE corelib)

# ---- GPU ----
# シェーダーを変換する道具（dxc）。Windows SDK のものは、版によって 64ビット整数の足しこみ（シェーダーモデル 6.6）を知らないので、決まった版を取ってくる
set(DXC_DIR ${CMAKE_CURRENT_BINARY_DIR}/dxc)
if(NOT EXISTS ${DXC_DIR}/build/native/bin/x64/dxc.exe)
  file(DOWNLOAD https://www.nuget.org/api/v2/package/Microsoft.Direct3D.DXC/1.9.2602.24 ${DXC_DIR}/dxc.zip
       EXPECTED_HASH SHA256=4e4cef12283f7875a3602b9f5dc04f153c77cfa216559f58881305f59f8f7e2f)
  file(ARCHIVE_EXTRACT INPUT ${DXC_DIR}/dxc.zip DESTINATION ${DXC_DIR} PATTERNS "build/native/bin/x64/*" TOUCH)      # 中の日時が壊れているので、TOUCH で付け直す
endif()
set(DXC ${DXC_DIR}/build/native/bin/x64/dxc.exe)

# gpu/shaders/*.hlsl の「#ifdef k_名前」を1つずつ変換し、名前と中身の表 shaders.cpp を作る
set(SH ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SH})
file(GLOB HLSL CONFIGURE_DEPENDS gpu/shaders/*.hlsl)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HLSL})
set(INCS "#include <cstddef>\nstruct Shader { const char* name; const unsigned char* code; size_t size; };\n")
set(ROWS "")
foreach(f ${HLSL})
  file(STRINGS ${f} defs REGEX "^#ifdef k_")
  foreach(d ${defs})
    string(REGEX REPLACE "^#ifdef (k_[a-z0-9_]+).*" "\\1" k ${d})
    add_custom_command(OUTPUT ${SH}/${k}.h COMMAND ${DXC} -nologo -T cs_6_6 -E main -O3 -Gis -enable-16bit-types -HV 2021 -D ${k}=1 -Fh ${SH}/${k}.h -Vn sh_${k} ${f}
                       DEPENDS ${f} ${CMAKE_CURRENT_SOURCE_DIR}/gpu/shaders/common.hlsli VERBATIM)
    list(APPEND SHADERS ${SH}/${k}.h)
    string(APPEND INCS "#include \"${k}.h\"\n")
    string(APPEND ROWS "    {\"${k}\", sh_${k}, sizeof sh_${k}},\n")
  endforeach()
endforeach()
file(CONFIGURE OUTPUT ${SH}/shaders.cpp CONTENT "${INCS}extern const Shader SHADERS[] = {\n${ROWS}    {nullptr, nullptr, 0},\n};\n" @ONLY)

add_library(coregpu STATIC gpu/gpu.cpp ${SH}/shaders.cpp ${SHADERS})
target_include_directories(coregpu PUBLIC gpu PRIVATE ${SH})
target_link_libraries(coregpu PUBLIC d3d12 dxgi)
target_link_libraries(core_test PRIVATE coregpu)
