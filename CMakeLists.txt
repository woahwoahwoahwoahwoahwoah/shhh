cmake_minimum_required(VERSION 3.21)
project(shhh VERSION 0.9.3 DESCRIPTION "Virtual piano autoplayer" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg CorePrivate WidgetsPrivate Multimedia)
qt_standard_project_setup()

file(GLOB_RECURSE SHHH_LIB_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/ui/*.cpp src/ui/*.h)
list(FILTER SHHH_LIB_SOURCES EXCLUDE REGEX "/src/core/tensor/")
add_library(shhh_lib STATIC ${SHHH_LIB_SOURCES})
target_include_directories(shhh_lib PUBLIC src)
target_compile_definitions(shhh_lib PUBLIC SHHH_VERSION="${PROJECT_VERSION}")
target_link_libraries(shhh_lib PUBLIC Qt6::Widgets Qt6::Svg Qt6::CorePrivate Qt6::WidgetsPrivate Qt6::Multimedia)
if(NOT MSVC)
    set_source_files_properties(src/core/humanize/PianistAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-ffp-contract=fast;-Wa,-muse-unaligned-vector-move")
endif()

file(GLOB SHHH_TENSOR_SOURCES CONFIGURE_DEPENDS src/core/tensor/*.cpp src/core/tensor/*.h src/core/tensor/*.inl src/core/tensor/ATen/*.h)
set(SHHH_AI "${CMAKE_SOURCE_DIR}/ShhhAudioEngine")
add_library(shhh_audio_engine STATIC ${SHHH_TENSOR_SOURCES}
    ${SHHH_AI}/src/audio.cpp ${SHHH_AI}/src/crf.cpp ${SHHH_AI}/src/evaluation.cpp ${SHHH_AI}/src/inference.cpp
    ${SHHH_AI}/src/initialize.cpp ${SHHH_AI}/src/interval_avx2.cpp ${SHHH_AI}/src/interval_kernel.cpp
    ${SHHH_AI}/src/layers.cpp ${SHHH_AI}/src/listening.cpp ${SHHH_AI}/src/midi.cpp ${SHHH_AI}/src/model.cpp ${SHHH_AI}/src/weights.cpp)
set_target_properties(shhh_audio_engine PROPERTIES AUTOMOC OFF)
target_include_directories(shhh_audio_engine PUBLIC "${SHHH_AI}/include" src/core/tensor)
target_include_directories(shhh_audio_engine SYSTEM PRIVATE "${SHHH_AI}/third_party")
target_compile_definitions(shhh_audio_engine PRIVATE SHHH_AVX2 NOMINMAX)
if(NOT MSVC)
    target_compile_options(shhh_audio_engine PRIVATE -O3 -ffp-contract=off)
    set_source_files_properties("${SHHH_AI}/src/interval_avx2.cpp" PROPERTIES COMPILE_OPTIONS "-mavx2")
    set_source_files_properties(src/core/tensor/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-ffp-contract=fast")
    if(WIN32)
        target_compile_options(shhh_audio_engine PRIVATE -Wa,-muse-unaligned-vector-move)
    endif()
endif()
target_link_libraries(shhh_lib PUBLIC shhh_audio_engine)

set(SHHH_VIDEO "${CMAKE_SOURCE_DIR}/ShhhVideoEngine")
add_library(shhh_video_engine STATIC ${SHHH_VIDEO}/src/detector.cpp ${SHHH_VIDEO}/src/settings.cpp ${SHHH_VIDEO}/src/midi.cpp)
set_target_properties(shhh_video_engine PROPERTIES AUTOMOC OFF)
target_include_directories(shhh_video_engine PUBLIC "${SHHH_VIDEO}/include")
target_link_libraries(shhh_lib PUBLIC shhh_video_engine)

target_include_directories(shhh_lib SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/onnxruntime-1.32.0/include")
if(WIN32)
    target_compile_definitions(shhh_lib PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(shhh_lib PUBLIC user32 advapi32 dwmapi runtimeobject shcore shlwapi winmm mfplat mfreadwrite mfuuid ole32 winhttp version)
endif()
if(MSVC)
    target_compile_options(shhh_lib PRIVATE /W4 /permissive-)
else()
    target_compile_options(shhh_lib PRIVATE -Wall -Wextra)
endif()

qt_add_executable(shhh WIN32 src/main.cpp)
target_link_libraries(shhh PRIVATE shhh_lib)
option(SHHH_SELF_UPDATE "Let shhh install new versions by itself. Off until shhh is signed" OFF)
if(SHHH_SELF_UPDATE)
    target_compile_definitions(shhh PRIVATE SHHH_SELF_UPDATE)
endif()

if(WIN32)
    enable_language(RC)
    # Keep the CLI and its Node runtime beside shhh. Builds and imports never run npm.
    set(SHHH_LIBRESCORE "${CMAKE_SOURCE_DIR}/third_party/librescore-0.35.40-nicolasbonnin-b51c7a8")
    file(SHA256 "${SHHH_LIBRESCORE}/runtime.zip" _librescore_hash)
    if(NOT _librescore_hash STREQUAL "dc37cecea5eca4b32a56fee57ba73d653cf7694790e30c73177cfa1e016c137b")
        message(FATAL_ERROR "The bundled LibreScore archive is damaged or has changed")
    endif()
    set(_librescore_files "${SHHH_LIBRESCORE}/runtime.zip" "${SHHH_LIBRESCORE}/LICENSE-node.txt"
                          "${SHHH_LIBRESCORE}/NOTICE.txt" "${SHHH_LIBRESCORE}/package-lock.json")
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/librescore.stamp"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:shhh>/librescore"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:shhh>/librescore"
        COMMAND "${CMAKE_COMMAND}" -E chdir "$<TARGET_FILE_DIR:shhh>/librescore"
                "${CMAKE_COMMAND}" -E tar xf "${SHHH_LIBRESCORE}/runtime.zip"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SHHH_LIBRESCORE}/LICENSE-node.txt"
                "${SHHH_LIBRESCORE}/NOTICE.txt" "${SHHH_LIBRESCORE}/package-lock.json" "$<TARGET_FILE_DIR:shhh>/librescore"
        COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/librescore.stamp"
        DEPENDS ${_librescore_files}
        COMMENT "Deploying LibreScore CLI and its private Node runtime"
        VERBATIM)
    add_custom_target(shhh_librescore DEPENDS "${CMAKE_BINARY_DIR}/librescore.stamp")
    add_dependencies(shhh shhh_librescore)

    set(SHHH_YTDLP "${CMAKE_SOURCE_DIR}/third_party/yt-dlp-2026.12.12")
    set(SHHH_FFMPEG "${CMAKE_SOURCE_DIR}/third_party/ffmpeg-9.1")
    set(_ytdlp_zip "${SHHH_YTDLP}/yt-dlp_win.zip")
    set(_ffmpeg_7z "${SHHH_FFMPEG}/ffmpeg-9.1-essentials_build.7z")
    file(SHA256 "${_ytdlp_zip}" _ytdlp_hash)
    file(SHA256 "${_ffmpeg_7z}" _ffmpeg_hash)
    if(NOT _ytdlp_hash STREQUAL "838224680e56894d2873fad6441c29a6f52641d96f7ecfd03dd3c799be53a9d7")
        message(FATAL_ERROR "The bundled yt-dlp archive is damaged or has changed")
    endif()
    if(NOT _ffmpeg_hash STREQUAL "835b9a733445ba7a56a37a26cf7bde84e2f3ce7da2a8ec984276bb2abb1b922c")
        message(FATAL_ERROR "The bundled FFmpeg archive is damaged or has changed")
    endif()
    set(_youtube_files "${_ytdlp_zip}" "${SHHH_YTDLP}/LICENSE.txt" "${SHHH_YTDLP}/THIRD_PARTY_LICENSES.txt" "${SHHH_YTDLP}/NOTICE.txt"
                       "${_ffmpeg_7z}" "${SHHH_FFMPEG}/LICENSE.txt" "${SHHH_FFMPEG}/NOTICE.txt" "${CMAKE_SOURCE_DIR}/cmake/deploy_youtube.cmake")
    add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/youtube.stamp"
        COMMAND "${CMAKE_COMMAND}" "-DFOLDER=$<TARGET_FILE_DIR:shhh>/youtube" "-DYTDLP=${SHHH_YTDLP}" "-DYTDLP_ZIP=${_ytdlp_zip}"
                "-DFFMPEG=${SHHH_FFMPEG}" "-DFFMPEG_7Z=${_ffmpeg_7z}" -P "${CMAKE_SOURCE_DIR}/cmake/deploy_youtube.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/youtube.stamp"
        DEPENDS ${_youtube_files}
        COMMENT "Unpacking yt-dlp and FFmpeg"
        VERBATIM)
    add_custom_target(shhh_youtube DEPENDS "${CMAKE_BINARY_DIR}/youtube.stamp")
    add_dependencies(shhh shhh_youtube)

    get_target_property(_qmake_for_icon Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin "${_qmake_for_icon}" DIRECTORY)
    get_filename_component(_qt_root "${_qt_bin}" DIRECTORY)
    get_filename_component(_cc_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)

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
    set(SHHH_MANIFEST_FILE "${CMAKE_BINARY_DIR}/shhh.manifest")
    configure_file(resources/shhh.manifest.in "${SHHH_MANIFEST_FILE}" @ONLY)
    configure_file(resources/shhh.rc.in "${CMAKE_BINARY_DIR}/shhh.rc" @ONLY)
    set_source_files_properties("${CMAKE_BINARY_DIR}/shhh.rc" PROPERTIES OBJECT_DEPENDS "${SHHH_ICON_FILE};${SHHH_MANIFEST_FILE}")
    target_sources(shhh PRIVATE "${CMAKE_BINARY_DIR}/shhh.rc")
    if(MINGW)
        target_link_options(shhh PRIVATE $<$<CONFIG:Release>:-s>)
    endif()
    add_custom_command(TARGET shhh POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:shhh>/app"
        COMMAND "${CMAKE_COMMAND}" "-DFOLDER=$<TARGET_FILE_DIR:shhh>/app" -P "${CMAKE_SOURCE_DIR}/cmake/list_libraries.cmake"
        VERBATIM)
endif()

option(SHHH_BUILD_TESTS "Build the test suite" ON)
if(SHHH_BUILD_TESTS)
    qt_add_executable(shhh_tests tests/tests.cpp)
    target_link_libraries(shhh_tests PRIVATE shhh_lib)
    target_compile_definitions(shhh_tests PRIVATE SHHH_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    if(WIN32)
        add_dependencies(shhh_tests shhh_librescore shhh_youtube)
    endif()
endif()

option(SHHH_RELEASE "Build the release folder and zip in build/dist" ON)
if(WIN32 AND SHHH_RELEASE)
    get_target_property(_qmake_rel Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qtbin_rel "${_qmake_rel}" DIRECTORY)
    find_program(WINDEPLOYQT_REL windeployqt HINTS "${_qtbin_rel}")
    set(SHHH_RELEASE_NAME "shhh-${PROJECT_VERSION}")
    set(SHHH_RELEASE_DIR "${CMAKE_BINARY_DIR}/dist/${SHHH_RELEASE_NAME}")
    set(SHHH_APP_DIR "${SHHH_RELEASE_DIR}/app")
    set(SHHH_RELEASE_ZIP "${CMAKE_BINARY_DIR}/dist/${SHHH_RELEASE_NAME}-windows-x64.zip")
    set(SHHH_AUDIVERIS "${CMAKE_SOURCE_DIR}/third_party/audiveris-5.11.0")
    set(_engine_commands)
    if(EXISTS "${SHHH_AUDIVERIS}/Audiveris/Audiveris.exe")
        set(_engine_commands
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SHHH_AUDIVERIS}/Audiveris" "${SHHH_APP_DIR}/audiveris"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SHHH_AUDIVERIS}/tessdata" "${SHHH_APP_DIR}/audiveris/tessdata"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AUDIVERIS}/LICENSE-Audiveris.txt" "${SHHH_APP_DIR}/audiveris/LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AUDIVERIS}/NOTICE.txt" "${SHHH_APP_DIR}/audiveris/NOTICE.txt")
    else()
        message(WARNING "third_party/audiveris-5.11.0 is missing: the release won't be able to transcribe PDFs")
    endif()
    set(SHHH_ORT "${CMAKE_SOURCE_DIR}/third_party/onnxruntime-1.32.0")
    set(SHHH_BASIC_PITCH "${CMAKE_SOURCE_DIR}/third_party/basic-pitch-0.4.0")
    if(EXISTS "${SHHH_ORT}/onnxruntime.dll" AND EXISTS "${SHHH_BASIC_PITCH}/nmp.onnx")
        list(APPEND _engine_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_APP_DIR}/audio-reader"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/onnxruntime.dll" "${SHHH_APP_DIR}/audio-reader/onnxruntime.dll"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/LICENSE.txt" "${SHHH_APP_DIR}/audio-reader/LICENSE-onnxruntime.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_ORT}/ThirdPartyNotices.txt" "${SHHH_APP_DIR}/audio-reader/ThirdPartyNotices-onnxruntime.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/nmp.onnx" "${SHHH_APP_DIR}/audio-reader/basic-pitch.onnx"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/LICENSE.txt" "${SHHH_APP_DIR}/audio-reader/LICENSE-basic-pitch.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_BASIC_PITCH}/NOTICE.txt" "${SHHH_APP_DIR}/audio-reader/NOTICE.txt")
    else()
        message(WARNING "third_party/onnxruntime-1.32.0 or basic-pitch-0.4.0 is missing: the release won't be able to read audio")
    endif()
    if(EXISTS "${SHHH_AI}/pretrained/2.0.safetensors" AND EXISTS "${SHHH_AI}/pretrained/2.0.conf")
        list(APPEND _engine_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_APP_DIR}/audio-reader/advanced"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/pretrained/2.0.safetensors" "${SHHH_AI}/pretrained/2.0.conf" "${SHHH_APP_DIR}/audio-reader/advanced"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/LICENSE" "${SHHH_APP_DIR}/audio-reader/advanced/LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_AI}/third_party/json-LICENSE.txt" "${SHHH_APP_DIR}/audio-reader/advanced/json-LICENSE.txt"
            COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/cmake/NOTICE-engines.txt" "${SHHH_APP_DIR}/audio-reader/advanced/NOTICE.txt")
    else()
        message(WARNING "ShhhAudioEngine/pretrained is missing: the release won't have the Shhh Audio Engine")
    endif()
    set(SHHH_PIANIST "${CMAKE_SOURCE_DIR}/third_party/machine-pianist-1.0")
    if(EXISTS "${SHHH_PIANIST}/pianist-6.bin")
        list(APPEND _engine_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_APP_DIR}/humanization"
            COMMAND "${CMAKE_COMMAND}" -E copy "${SHHH_PIANIST}/pianist-5.bin" "${SHHH_PIANIST}/pianist-6.bin" "${SHHH_PIANIST}/pianist-7.bin"
                    "${SHHH_PIANIST}/NOTICE.txt" "${SHHH_APP_DIR}/humanization")
    else()
        message(WARNING "third_party/machine-pianist-1.0 is missing: the release won't have the AI pianist")
    endif()
    add_custom_command(OUTPUT "${SHHH_RELEASE_ZIP}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${SHHH_RELEASE_DIR}" "${SHHH_RELEASE_ZIP}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHHH_APP_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:shhh>" "${SHHH_RELEASE_DIR}/shhh.exe"
        COMMAND "${WINDEPLOYQT_REL}" --dir "${SHHH_APP_DIR}" --no-translations --no-system-d3d-compiler --no-opengl-sw
                --skip-plugin-types tls,networkinformation,generic --compiler-runtime "${SHHH_RELEASE_DIR}/shhh.exe"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE" "${SHHH_APP_DIR}/LICENSE.txt"
        COMMAND "${CMAKE_COMMAND}" "-DBUNDLE=$<TARGET_FILE_DIR:shhh>/librescore" "-DFOLDER=${SHHH_APP_DIR}"
                -P "${CMAKE_SOURCE_DIR}/cmake/deploy_librescore.cmake"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "$<TARGET_FILE_DIR:shhh>/youtube" "${SHHH_APP_DIR}/youtube"
        ${_engine_commands}
        COMMAND "${CMAKE_COMMAND}" "-DFOLDER=${SHHH_APP_DIR}" -P "${CMAKE_SOURCE_DIR}/cmake/list_libraries.cmake"
        COMMAND "${CMAKE_COMMAND}" "-DFOLDER=${SHHH_RELEASE_DIR}" "-DVERSION=${PROJECT_VERSION}" -P "${CMAKE_SOURCE_DIR}/cmake/list_release.cmake"
        COMMAND "${CMAKE_COMMAND}" -E chdir "${CMAKE_BINARY_DIR}/dist" "${CMAKE_COMMAND}" -E tar cf "${SHHH_RELEASE_ZIP}" --format=zip "${SHHH_RELEASE_NAME}"
        DEPENDS shhh ${_librescore_files} "${CMAKE_SOURCE_DIR}/cmake/deploy_librescore.cmake" "${CMAKE_BINARY_DIR}/youtube.stamp"
                "${SHHH_AUDIVERIS}/NOTICE.txt" "${SHHH_BASIC_PITCH}/NOTICE.txt" "${CMAKE_SOURCE_DIR}/cmake/NOTICE-engines.txt" "${CMAKE_SOURCE_DIR}/cmake/list_release.cmake" "${SHHH_PIANIST}/NOTICE.txt"
                "${CMAKE_SOURCE_DIR}/cmake/list_libraries.cmake"
        COMMENT "Making the release in build/dist"
        VERBATIM)
    add_custom_target(shhh_release ALL DEPENDS "${SHHH_RELEASE_ZIP}")
endif()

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
