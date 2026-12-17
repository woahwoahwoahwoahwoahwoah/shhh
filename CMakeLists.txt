cmake_minimum_required(VERSION 3.21)
project(shhh VERSION 0.5.0 DESCRIPTION "Virtual piano autoplayer" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# CorePrivate: Qt's zip reader (MusicXML .mxl and Audiveris books are zip files).
# WidgetsPrivate: where a menu's rows are, to scroll it (QMenu's own scrolling moves a menu kept
# shorter than the screen up the screen instead of its rows).
set(QT_NO_PRIVATE_MODULE_WARNING ON)
# Multimedia: Audio Reader decodes and plays recordings (its FFmpeg backend reads audio and video files).
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg CorePrivate WidgetsPrivate Multimedia)
qt_standard_project_setup()

# Everything except main.cpp lives in a static library so the test suite can use it.
file(GLOB_RECURSE SHHH_LIB_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/ui/*.cpp src/ui/*.h)
list(FILTER SHHH_LIB_SOURCES EXCLUDE REGEX "/src/core/tensor/")
add_library(shhh_lib STATIC ${SHHH_LIB_SOURCES})
target_include_directories(shhh_lib PUBLIC src)
target_compile_definitions(shhh_lib PUBLIC SHHH_VERSION="${PROJECT_VERSION}")
target_link_libraries(shhh_lib PUBLIC Qt6::Widgets Qt6::Svg Qt6::CorePrivate Qt6::WidgetsPrivate Qt6::Multimedia)

# The Shhh Audio Engine (Audio Reader): ShhhAudioEngine's own source, compiled in. What it was written
# for (LibTorch) is replaced by src/core/tensor, so there's no other program and no extra DLL. The fast
# kernels are built for AVX2 and for any PC; which run is decided while running. Always optimized: a
# debug build of it would take hours over a song.
file(GLOB SHHH_TENSOR_SOURCES CONFIGURE_DEPENDS src/core/tensor/*.cpp src/core/tensor/*.h src/core/tensor/*.inl src/core/tensor/ATen/*.h)
set(SHHH_AI "${CMAKE_SOURCE_DIR}/ShhhAudioEngine")
add_library(shhh_audio_engine STATIC ${SHHH_TENSOR_SOURCES}
    ${SHHH_AI}/src/audio.cpp ${SHHH_AI}/src/crf.cpp ${SHHH_AI}/src/evaluation.cpp ${SHHH_AI}/src/inference.cpp
    ${SHHH_AI}/src/initialize.cpp ${SHHH_AI}/src/interval_avx2.cpp ${SHHH_AI}/src/interval_kernel.cpp
    ${SHHH_AI}/src/layers.cpp ${SHHH_AI}/src/midi.cpp ${SHHH_AI}/src/model.cpp ${SHHH_AI}/src/weights.cpp)
set_target_properties(shhh_audio_engine PROPERTIES AUTOMOC OFF)
target_include_directories(shhh_audio_engine PUBLIC "${SHHH_AI}/include" src/core/tensor)
target_include_directories(shhh_audio_engine SYSTEM PRIVATE "${SHHH_AI}/third_party")
target_compile_definitions(shhh_audio_engine PRIVATE SHHH_AVX2 NOMINMAX)
if(NOT MSVC)
    target_compile_options(shhh_audio_engine PRIVATE -O3 -ffp-contract=off)
    set_source_files_properties("${SHHH_AI}/src/interval_avx2.cpp" PROPERTIES COMPILE_OPTIONS "-mavx2")
    set_source_files_properties(src/core/tensor/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-ffp-contract=fast")
    if(WIN32)
        # GCC can't keep the stack aligned to 32 bytes on 64-bit Windows: moves that don't need it.
        target_compile_options(shhh_audio_engine PRIVATE -Wa,-muse-unaligned-vector-move)
    endif()
endif()
target_link_libraries(shhh_lib PUBLIC shhh_audio_engine)

# Synthesia Video Reader's engine: ShhhVideoEngine's own source, compiled in. shhh gives it the
# pictures (Windows' decoders), so its FFmpeg part (video.cpp) isn't needed.
set(SHHH_VIDEO "${CMAKE_SOURCE_DIR}/ShhhVideoEngine")
add_library(shhh_video_engine STATIC ${SHHH_VIDEO}/src/detector.cpp ${SHHH_VIDEO}/src/settings.cpp ${SHHH_VIDEO}/src/midi.cpp)
set_target_properties(shhh_video_engine PROPERTIES AUTOMOC OFF)
target_include_directories(shhh_video_engine PUBLIC "${SHHH_VIDEO}/include")
target_link_libraries(shhh_lib PUBLIC shhh_video_engine)

# ONNX Runtime's C API (Audio Reader's note model). Only the header: the runtime itself is loaded
# when it's needed, from the "audio-reader" folder beside shhh.exe.
target_include_directories(shhh_lib SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/onnxruntime-1.32.0/include")
if(WIN32)
    target_compile_definitions(shhh_lib PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    # runtimeobject, shcore, shlwapi: Windows' own PDF renderer (Transcribe); winmm: its MIDI preview.
    # mfplat, mfreadwrite, mfuuid: Windows' own audio decoders (Audio Reader reads recordings with them).
    # winhttp: Windows' web client (Audio Reader asks YouTube whether a linked video is there).
    target_link_libraries(shhh_lib PUBLIC user32 advapi32 dwmapi runtimeobject shcore shlwapi winmm mfplat mfreadwrite mfuuid ole32 winhttp)
endif()
if(MSVC)
    target_compile_options(shhh_lib PRIVATE /W4 /permissive-)
else()
    target_compile_options(shhh_lib PRIVATE -Wall -Wextra)
endif()

qt_add_executable(shhh WIN32 src/main.cpp)
target_link_libraries(shhh PRIVATE shhh_lib)

if(WIN32)
    enable_language(RC)
    get_target_property(_qmake_for_icon Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin "${_qmake_for_icon}" DIRECTORY)
    get_filename_component(_qt_root "${_qt_bin}" DIRECTORY)
    get_filename_component(_cc_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)

    # The application icon, embedded in the executables: the very image shhh draws for its
    # windows and the taskbar (Logo::appIcon), written as an .ico at build time.
    qt_add_executable(shhh_icon tools/make_icon.cpp)
    set_target_properties(shhh_icon PROPERTIES WIN32_EXECUTABLE OFF)
    target_link_libraries(shhh_icon PRIVATE shhh_lib)
    set(SHHH_ICON_FILE "${CMAKE_BINARY_DIR}/shhh.ico")
    add_custom_command(OUTPUT "${SHHH_ICON_FILE}"
        COMMAND "${CMAKE_COMMAND}" "-DEXE=$<TARGET_FILE:shhh_icon>" "-DOUT=${SHHH_ICON_FILE}" "-DQTBIN=${_qt_bin}"
                "-DCCBIN=${_cc_bin}" "-DPLUGINS=${_qt_root}/plugins" -P "${CMAKE_SOURCE_DIR}/cmake/run_with_qt.cmake"
        DEPENDS shhh_icon "${CMAKE_SOURCE_DIR}/src/ui/Icons.cpp"
        COMMENT "Making the application icon"
        VERBATIM)
    # Icon, version information and an application manifest, in the executable's resources.
    set(SHHH_MANIFEST_FILE "${CMAKE_BINARY_DIR}/shhh.manifest")
    configure_file(resources/shhh.manifest.in "${SHHH_MANIFEST_FILE}" @ONLY)
    configure_file(resources/shhh.rc.in "${CMAKE_BINARY_DIR}/shhh.rc" @ONLY)
    set_source_files_properties("${CMAKE_BINARY_DIR}/shhh.rc" PROPERTIES OBJECT_DEPENDS "${SHHH_ICON_FILE};${SHHH_MANIFEST_FILE}")
    target_sources(shhh PRIVATE "${CMAKE_BINARY_DIR}/shhh.rc")
    if(MINGW)
        # A release executable without debug symbols.
        target_link_options(shhh PRIVATE $<$<CONFIG:Release>:-s>)
    endif()
endif()

option(SHHH_BUILD_TESTS "Build the test suite" ON)
if(SHHH_BUILD_TESTS)
    qt_add_executable(shhh_tests tests/tests.cpp)
    target_link_libraries(shhh_tests PRIVATE shhh_lib)
    # Sample files in the project folder (e.g. a MIDI file used as a regression test).
    target_compile_definitions(shhh_tests PRIVATE SHHH_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()

# The release: build/dist/shhh-<version>/ (shhh.exe with only the Qt files it uses) and the
# same folder zipped, build/dist/shhh-<version>-windows-x64.zip — a plain application folder,
# nothing unpacked or started at run time. User data stays in %LOCALAPPDATA%\shhh.
option(SHHH_RELEASE "Build the release folder and zip in build/dist" ON)
if(WIN32 AND SHHH_RELEASE)
    get_target_property(_qmake_rel Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qtbin_rel "${_qmake_rel}" DIRECTORY)
    find_program(WINDEPLOYQT_REL windeployqt HINTS "${_qtbin_rel}")
    set(SHHH_RELEASE_NAME "shhh-${PROJECT_VERSION}")
    set(SHHH_RELEASE_DIR "${CMAKE_BINARY_DIR}/dist/${SHHH_RELEASE_NAME}")
    set(SHHH_RELEASE_ZIP "${CMAKE_BINARY_DIR}/dist/${SHHH_RELEASE_NAME}-windows-x64.zip")
    # The music recognizer for Transcribe (Audiveris, AGPL-3.0), shipped unchanged beside shhh in
    # "audiveris": the program, its OCR data, its license and a notice with where its source is.
    set(SHHH_AUDIVERIS "${CMAKE_SOURCE_DIR}/third_party/audiveris-5.11.0")
    set(_engine_commands)
    if(EXISTS "${SHHH_AUDIVERIS}/Audiveris/Audiveris.exe")
        set(_engine_commands
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SHHH_AUDIVERIS}/Audiveris" "${SHHH_RELEASE_DIR}/audiveris"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SHHH_AUDIVERIS}/tessdata" "${SHHH_RELEASE_DIR}/audiveris/tessdata"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AUDIVERIS}/LICENSE-Audiveris.txt" "${SHHH_RELEASE_DIR}/audiveris/LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AUDIVERIS}/NOTICE.txt" "${SHHH_RELEASE_DIR}/audiveris/NOTICE.txt")
    else()
        message(WARNING "third_party/audiveris-5.11.0 is missing: the release won't be able to transcribe PDFs")
    endif()
    # Audio Reader's note model (Basic Pitch, Apache-2.0) and the runtime that runs it (ONNX
    # Runtime, MIT), in "audio-reader" with their licenses and a notice.
    set(SHHH_ORT "${CMAKE_SOURCE_DIR}/third_party/onnxruntime-1.32.0")
    set(SHHH_BASIC_PITCH "${CMAKE_SOURCE_DIR}/third_party/basic-pitch-0.4.0")
    if(EXISTS "${SHHH_ORT}/onnxruntime.dll" AND EXISTS "${SHHH_BASIC_PITCH}/nmp.onnx")
        list(APPEND _engine_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_RELEASE_DIR}/audio-reader"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/onnxruntime.dll" "${SHHH_RELEASE_DIR}/audio-reader/onnxruntime.dll"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/LICENSE.txt" "${SHHH_RELEASE_DIR}/audio-reader/LICENSE-onnxruntime.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/ThirdPartyNotices.txt" "${SHHH_RELEASE_DIR}/audio-reader/ThirdPartyNotices-onnxruntime.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/nmp.onnx" "${SHHH_RELEASE_DIR}/audio-reader/basic-pitch.onnx"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/LICENSE.txt" "${SHHH_RELEASE_DIR}/audio-reader/LICENSE-basic-pitch.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/NOTICE.txt" "${SHHH_RELEASE_DIR}/audio-reader/NOTICE.txt")
    else()
        message(WARNING "third_party/onnxruntime-1.32.0 or basic-pitch-0.4.0 is missing: the release won't be able to read audio")
    endif()
    # The Shhh Audio Engine's network (the engine itself is compiled in), in "audio-reader/advanced"
    # with its license and what both compiled-in engines come from.
    if(EXISTS "${SHHH_AI}/pretrained/2.0.safetensors" AND EXISTS "${SHHH_AI}/pretrained/2.0.conf")
        list(APPEND _engine_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_RELEASE_DIR}/audio-reader/advanced"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/pretrained/2.0.safetensors" "${SHHH_AI}/pretrained/2.0.conf" "${SHHH_RELEASE_DIR}/audio-reader/advanced"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/LICENSE" "${SHHH_RELEASE_DIR}/audio-reader/advanced/LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/third_party/json-LICENSE.txt" "${SHHH_RELEASE_DIR}/audio-reader/advanced/json-LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/cmake/NOTICE-engines.txt" "${SHHH_RELEASE_DIR}/audio-reader/advanced/NOTICE.txt")
    else()
        message(WARNING "ShhhAudioEngine/pretrained is missing: the release won't have the Shhh Audio Engine")
    endif()
    add_custom_command(OUTPUT "${SHHH_RELEASE_ZIP}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${SHHH_RELEASE_DIR}" "${SHHH_RELEASE_ZIP}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_RELEASE_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:shhh>" "${SHHH_RELEASE_DIR}/shhh.exe"
        COMMAND "${WINDEPLOYQT_REL}" --dir "${SHHH_RELEASE_DIR}" --no-translations --no-system-d3d-compiler --no-opengl-sw
                --skip-plugin-types tls,networkinformation,generic --compiler-runtime "${SHHH_RELEASE_DIR}/shhh.exe"
        ${_engine_commands}
        COMMAND "${CMAKE_COMMAND}" -E chdir "${CMAKE_BINARY_DIR}/dist" "${CMAKE_COMMAND}" -E tar cf "${SHHH_RELEASE_ZIP}" --format=zip "${SHHH_RELEASE_NAME}"
        DEPENDS shhh "${SHHH_AUDIVERIS}/NOTICE.txt" "${SHHH_BASIC_PITCH}/NOTICE.txt" "${CMAKE_SOURCE_DIR}/cmake/NOTICE-engines.txt"
        COMMENT "Making the release in build/dist"
        VERBATIM)
    add_custom_target(shhh_release ALL DEPENDS "${SHHH_RELEASE_ZIP}")
endif()

# Copy the Qt runtime next to the executable so it starts outside a Qt shell.
option(SHHH_DEPLOY "Run windeployqt after building" ON)
if(WIN32 AND SHHH_DEPLOY)
    get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qtbin "${_qmake}" DIRECTORY)
    find_program(WINDEPLOYQT windeployqt HINTS "${_qtbin}")
    if(WINDEPLOYQT)
        add_custom_command(TARGET shhh POST_BUILD
            COMMAND "${WINDEPLOYQT}" --no-translations --no-system-d3d-compiler --no-opengl-sw
                    "$<TARGET_FILE:shhh>"
            COMMENT "Deploying Qt runtime")
    endif()
endif()
