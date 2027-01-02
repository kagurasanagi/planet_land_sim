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
# Vulkan SDK から、ヘッダーと、シェーダーを SPIR-V に変換する道具（dxc）と、確かめる道具（spirv-val）を使う
if(NOT DEFINED ENV{VULKAN_SDK})
  message(FATAL_ERROR "Vulkan SDK がありません。https://vulkan.lunarg.com/ から入れてください")
endif()
file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}" VK)
find_program(DXC_VK dxc PATHS ${VK}/Bin NO_DEFAULT_PATH REQUIRED)      # Windows SDK の dxc は SPIR-V を作れないので、使わない
find_program(SPIRV_VAL spirv-val PATHS ${VK}/Bin NO_DEFAULT_PATH REQUIRED)

# gpu/shaders/*.hlsl の「#ifdef k_名前」を1つずつ変換し、名前と中身の表 shaders.cpp を作る
set(SH ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SH})
file(GLOB HLSL CONFIGURE_DEPENDS gpu/shaders/*.hlsl)
file(GLOB HLSLI CONFIGURE_DEPENDS gpu/shaders/*.hlsli)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HLSL})
set(INCS "#include <cstddef>\n#include <cstdint>\nstruct Shader { const char* name; const uint32_t* code; size_t size; };\n")
set(ROWS "")
foreach(f ${HLSL})
  file(STRINGS ${f} defs REGEX "^#ifdef k_")
  foreach(d ${defs})
    string(REGEX REPLACE "^#ifdef (k_[a-z0-9_]+).*" "\\1" k ${d})
    # 配列は番号のまま、数（PARAMS）は31番で受け取る。float3 などの並びは、間をあけずに詰める
    set(VKARGS -nologo -spirv -fspv-target-env=vulkan1.2 -fvk-use-scalar-layout -fvk-b-shift 31 0 -T cs_6_6 -E main -O3 -HV 2021 -D ${k}=1)
    add_custom_command(OUTPUT ${SH}/${k}.h
      COMMAND ${DXC_VK} ${VKARGS} -Fo ${SH}/${k}.spv ${f}
      COMMAND ${SPIRV_VAL} --target-env vulkan1.2 --scalar-block-layout ${SH}/${k}.spv
      COMMAND ${CMAKE_COMMAND} -DIN=${SH}/${k}.spv -DOUT=${SH}/${k}.h -DNAME=sh_${k} -P ${CMAKE_CURRENT_SOURCE_DIR}/gpu/embed.cmake
      DEPENDS ${f} ${HLSLI} ${CMAKE_CURRENT_SOURCE_DIR}/gpu/embed.cmake VERBATIM)
    list(APPEND SHADERS ${SH}/${k}.h)
    string(APPEND INCS "#include \"${k}.h\"\n")
    string(APPEND ROWS "    {\"${k}\", sh_${k}, sizeof sh_${k}},\n")
  endforeach()
endforeach()
file(CONFIGURE OUTPUT ${SH}/shaders.cpp CONTENT "${INCS}extern const Shader SHADERS[] = {\n${ROWS}    {nullptr, nullptr, 0},\n};\n" @ONLY)

add_library(coregpu STATIC gpu/gpu.cpp ${SH}/shaders.cpp ${SHADERS})
target_include_directories(coregpu PUBLIC gpu PRIVATE ${SH} ${VK}/Include)

# ---- 惑星の計算 ----
# world/*.cpp は、planet/*.py の計算を移したもの。GPU も使う。1つの .py を、同じ名前の .cpp と .h にする
add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)
file(GLOB WORLD CONFIGURE_DEPENDS world/*.cpp)
file(GLOB DATA CONFIGURE_DEPENDS data/*.txt data/*.json)                  # 名前づくりの表。プログラムの中に入れる
set(DATA_CPP ${CMAKE_CURRENT_BINARY_DIR}/data.cpp)
add_custom_command(OUTPUT ${DATA_CPP}
  COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/data -DOUT=${DATA_CPP} -P ${CMAKE_CURRENT_SOURCE_DIR}/data/embed.cmake
  DEPENDS ${DATA} data/embed.cmake VERBATIM)
add_library(world STATIC ${WORLD} ${DATA_CPP})
target_include_directories(world PUBLIC world)
target_link_libraries(world PUBLIC corelib coregpu miniz PRIVATE bcrypt normaliz)
target_link_libraries(core_test PRIVATE world)

# 判定: できあがった惑星や地球の地形で計算し、目標の範囲と比べる（tools/judge.cpp）
file(GLOB JUDGE CONFIGURE_DEPENDS tools/*.cpp)
add_executable(judge ${JUDGE})
target_link_libraries(judge PRIVATE world)
