cmake_minimum_required(VERSION 3.15)
project(ZeroStripDSP LANGUAGES CXX)

# Web デモの音声処理（Emscripten 専用）。build.sh を参照
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# スロットの切り替え・4 つのエフェクト・VU は、プラグインと同じソースをそのままコンパイルする
set(PLUGIN_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../plugin/src")
set(JUCE_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE/modules")
file(GLOB_RECURSE EFFECT_SOURCES CONFIGURE_DEPENDS "${PLUGIN_SRC}/effects/*.cpp")

# JUCE 9 の juce_core は WASM の分岐を持つが、2 つ足りないものがあってコンパイルできない:
#  スレッドの優先順位の表が空（static_assert に掛かる）で、emscripten_get_now の宣言が無い。
#  サブモジュールは書き換えず、ビルドフォルダに直した写しを作って使う。
set(JUCE_CORE_WASM "${CMAKE_CURRENT_BINARY_DIR}/juce_core_wasm.cpp")
set(PRIORITIES_INCLUDE "#include \"native/juce_ThreadPriorities_native.h\"")
file(READ "${JUCE_MODULES}/juce_core/juce_core.cpp" JUCE_CORE_TEXT)
string(FIND "${JUCE_CORE_TEXT}" "${PRIORITIES_INCLUDE}" PRIORITIES_AT)
if(PRIORITIES_AT EQUAL -1)
    message(FATAL_ERROR "juce_core.cpp に ${PRIORITIES_INCLUDE} が見つかりません（JUCE の変更に合わせて直してください）")
endif()
string(REPLACE "${PRIORITIES_INCLUDE}" "#define JUCE_BSD 1 // 優先順位がどれも 0 の表\n${PRIORITIES_INCLUDE}\n#undef JUCE_BSD"
       JUCE_CORE_TEXT "${JUCE_CORE_TEXT}")
file(GENERATE OUTPUT "${JUCE_CORE_WASM}" CONTENT "#include <emscripten.h>\n${JUCE_CORE_TEXT}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${JUCE_MODULES}/juce_core/juce_core.cpp")

add_executable(zerostrip_dsp
    src/wasm_exports.cpp
    ${PLUGIN_SRC}/StripChain.cpp
    ${PLUGIN_SRC}/vu/VuMeter.cpp
    ${EFFECT_SOURCES}
    # JUCE は、音声処理に要るモジュールだけ（juce_audio_processors は src/shim のもので代える）
    ${JUCE_CORE_WASM}
    ${JUCE_MODULES}/juce_audio_basics/juce_audio_basics.cpp
    ${JUCE_MODULES}/juce_audio_formats/juce_audio_formats.cpp
    ${JUCE_MODULES}/juce_dsp/juce_dsp.cpp
)

# shim は JUCE/modules より先に探させる
target_include_directories(zerostrip_dsp PRIVATE src/shim src ${PLUGIN_SRC} ${JUCE_MODULES})
target_compile_definitions(zerostrip_dsp PRIVATE
    NDEBUG=1
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODULE_AVAILABLE_juce_core=1
    JUCE_MODULE_AVAILABLE_juce_audio_basics=1
    JUCE_MODULE_AVAILABLE_juce_audio_formats=1
    JUCE_MODULE_AVAILABLE_juce_dsp=1
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_SIMD=0
)
target_compile_options(zerostrip_dsp PRIVATE -O3)
# 写しの中の #include "native/..." などを、元のフォルダから探させる
set_source_files_properties("${JUCE_CORE_WASM}" PROPERTIES INCLUDE_DIRECTORIES "${JUCE_MODULES}/juce_core")

set_target_properties(zerostrip_dsp PROPERTIES
    SUFFIX ".wasm"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
)
target_link_options(zerostrip_dsp PRIVATE
    # 呼び出す関数は wasm_exports.cpp の EMSCRIPTEN_KEEPALIVE で書き出す
    "-sSTANDALONE_WASM=1"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=33554432"
    "-sSTACK_SIZE=262144"
    "--no-entry"
    "-O3"
)
