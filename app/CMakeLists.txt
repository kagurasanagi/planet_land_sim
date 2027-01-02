cmake_minimum_required(VERSION 3.20)
project(PlanetAtlas C CXX RC)

# バージョンは pyproject.toml の version だけに書く。exe のプロパティと画面の表示は、ここから作る
set(PYPROJECT ${CMAKE_CURRENT_SOURCE_DIR}/../pyproject.toml)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PYPROJECT})
file(STRINGS ${PYPROJECT} line REGEX "^version = " LIMIT_COUNT 1)
if(NOT line MATCHES "\"(([0-9]+)\\.([0-9]+)\\.([0-9]+)[^\"]*)\"")
  message(FATAL_ERROR "pyproject.toml の version を読めません: ${line}")
endif()
set(APP_VERSION ${CMAKE_MATCH_1})
set(V1 ${CMAKE_MATCH_2})
set(V2 ${CMAKE_MATCH_3})
set(V3 ${CMAKE_MATCH_4})
configure_file(version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/version.rc @ONLY)
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/version.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/planet.ico)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # 追加の部品なしで動く exe にする
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# シェーダーは、ビルドのときに変換して exe に入れる
find_program(FXC fxc PATHS "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64" "C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64" REQUIRED)
set(SH ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SH})
foreach(s terrain:vs:vs terrain:ps:ps terrain:rvs:vs terrain:rps:ps piece:pvs:vs piece:pps:ps sky:sky:ps post:full:vs post:down:ps post:up:ps post:tone:ps
          compute:cells:cs compute:coarse:cs compute:compose:cs compute:blend:cs compute:slope:cs compute:young:cs)
  string(REPLACE ":" ";" p ${s})
  list(GET p 0 f)
  list(GET p 1 e)
  list(GET p 2 t)
  set(o ${SH}/sh_${f}_${e}.h)
  add_custom_command(OUTPUT ${o} COMMAND ${FXC} /nologo /T ${t}_5_0 /E ${e} /O3 /Fh ${o} /Vn sh_${f}_${e} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${f}.hlsl
                     DEPENDS shaders/${f}.hlsl shaders/common.hlsli VERBATIM)
  list(APPEND SHADERS ${o})
endforeach()

# 惑星の計算（native/）も、同じ exe に入れる。exp や log は Windows の ucrtbase.dll を使う（native/CMakeLists.txt と同じ）
add_subdirectory(../native native EXCLUDE_FROM_ALL)
add_link_options(/NODEFAULTLIB:libucrt.lib /DEFAULTLIB:ucrt.lib)

set(IM third_party/imgui)
add_executable(planet WIN32 src/main.cpp src/app.cpp src/ui.cpp src/birth.cpp src/render.cpp src/movie.cpp src/scene.cpp src/planet.cpp src/engine.cpp src/story.cpp src/ui_story.cpp src/ui_war.cpp src/pieces.cpp src/lines.cpp src/ui_find.cpp src/util.cpp ${SHADERS} ${CMAKE_CURRENT_BINARY_DIR}/version.rc
  ${IM}/imgui.cpp ${IM}/imgui_draw.cpp ${IM}/imgui_tables.cpp ${IM}/imgui_widgets.cpp ${IM}/imgui_impl_win32.cpp ${IM}/imgui_impl_dx11.cpp)
target_include_directories(planet PRIVATE src ${IM} ${SH})
target_compile_options(planet PRIVATE /utf-8 /W3 /wd4244 /wd4267 /wd4305 /wd4838)
target_compile_definitions(planet PRIVATE UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS)
set_source_files_properties(src/main.cpp src/ui.cpp PROPERTIES COMPILE_DEFINITIONS "APP_VERSION=\"${APP_VERSION}\"")
target_link_libraries(planet PRIVATE world d3d11 dxgi d3dcompiler dwmapi imm32 windowscodecs mfplat mfreadwrite mfuuid mf ole32 shell32 user32 gdi32)
