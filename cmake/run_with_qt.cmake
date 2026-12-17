# Runs a build-time tool that uses Qt (shhh_icon) with the Qt and compiler runtimes on PATH.
#   cmake -DEXE=<tool> -DOUT=<argument> -DQTBIN=<Qt bin> -DCCBIN=<compiler bin> -DPLUGINS=<Qt plugins> -P run_with_qt.cmake
set(ENV{PATH} "${QTBIN};${CCBIN};$ENV{PATH}")
set(ENV{QT_PLUGIN_PATH} "${PLUGINS}")
set(ENV{QT_QPA_PLATFORM} "offscreen")
execute_process(COMMAND "${EXE}" "${OUT}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${EXE} failed: ${result}")
endif()
