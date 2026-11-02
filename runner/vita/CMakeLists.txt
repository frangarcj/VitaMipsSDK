cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake"
        CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Set VITASDK to the VitaSDK directory")
  endif()
endif()

project(VitaMipsRunner C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITAMIPS_SAMPLE "triangle" CACHE STRING "MIPS sample packaged by runner")
set(VITAMIPS_FEATURES "" CACHE STRING
    "Space-separated feature list from the sample's sample.mk manifest")
set(VITAMIPS_MSFS_TRUSTED "0" CACHE STRING
    "Allow trusted MIPS code to use absolute Vita filesystem paths")
set(VITAMIPS_PAYLOAD_FROM_FILE "0" CACHE STRING
    "Load the MIPS payload from ux0:data/VitaMips/payload.bin when present")
set(VITAMIPS_RAZOR "" CACHE STRING "Frame number for a Razor snapshot; empty for none")
set(VITAMIPS_RUN_SECONDS "0" CACHE STRING
    "With PAYLOAD_FROM_FILE: stay awake, then exit cleanly after this long")

string(REPLACE " " ";" VITAMIPS_FEATURE_LIST "${VITAMIPS_FEATURES}")

set(VITA_APP_NAME "VitaMips")
set(VITA_TITLEID "VITAMIPS0")
set(SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -Wall -Wextra -O3")
set(VITA_MAKE_FSELF_FLAGS "${VITA_MAKE_FSELF_FLAGS} -a 0x2800000000000013")

include_directories(
  ${SDK_ROOT}/sdk/common/include
  ${SDK_ROOT}/sdk/arm/include
  ${SDK_ROOT}/sdk/arm/vita/include
)

function(add_resources out_var)
  set(result)
  foreach(ref_f ${ARGN})
    set(out_f "${CMAKE_CURRENT_BINARY_DIR}/${ref_f}.o")
    get_filename_component(out_dir ${out_f} DIRECTORY)
    add_custom_command(OUTPUT ${out_f}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${out_dir}
      COMMAND ${CMAKE_LINKER} -r -b binary -o ${out_f} ${ref_f}
      DEPENDS ${ref_f}
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
      VERBATIM)
    list(APPEND result ${out_f})
  endforeach()
  set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

add_resources(vitamips_resources
  res/payload.bin
  res/license.rif
  shaders/clear_f.gxp
  shaders/clear_v.gxp)

# Applications own their ARM composition root: samples with the host-main
# feature provide their own arm/main.c and the reference runner steps aside.
if("host-main" IN_LIST VITAMIPS_FEATURE_LIST)
  set(VITAMIPS_ARM_MAIN ${SDK_ROOT}/samples/${VITAMIPS_SAMPLE}/arm/main.c)
else()
  set(VITAMIPS_ARM_MAIN main.c)
endif()

add_executable(VitaMipsRunner
  ${VITAMIPS_ARM_MAIN}
  ${SDK_ROOT}/sdk/arm/src/service_ops.c
  ${SDK_ROOT}/sdk/arm/vita/src/host.c
  ${SDK_ROOT}/sdk/arm/vita/src/harness.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/device.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/presenter.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/scanout.c
  ${SDK_ROOT}/sdk/common/src/debug_font.c
  bsod.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/capture.c
  ${SDK_ROOT}/sdk/arm/src/dispatcher.c
  ${SDK_ROOT}/sdk/arm/src/service.c
  ${SDK_ROOT}/sdk/arm/src/services/clock.c
  ${SDK_ROOT}/sdk/arm/src/services/control.c
  ${SDK_ROOT}/sdk/arm/src/services/echo.c
  ${SDK_ROOT}/sdk/arm/src/services/log.c
  ${SDK_ROOT}/sdk/arm/src/services/display.c
  ${SDK_ROOT}/sdk/arm/src/services/input.c
  ${SDK_ROOT}/sdk/arm/src/services/msfs.c
  ${SDK_ROOT}/sdk/arm/src/services/audio.c
  ${SDK_ROOT}/sdk/arm/src/audio_queue.c
  ${SDK_ROOT}/sdk/arm/src/services/me.c
  ${SDK_ROOT}/sdk/arm/src/services/ge.c
  ${SDK_ROOT}/sdk/common/src/ge.c
  ${SDK_ROOT}/sdk/common/src/lifecycle.c
  ${SDK_ROOT}/sdk/common/src/ge_primitive.c
  ${SDK_ROOT}/sdk/common/src/ge_patch.c
  ${SDK_ROOT}/sdk/common/src/ge_texture_codec.c
  ${SDK_ROOT}/sdk/common/src/ge_transform.c
  ${SDK_ROOT}/sdk/common/src/ge_vertex.c
  ${SDK_ROOT}/sdk/common/src/gpu_arena.c
  ${SDK_ROOT}/sdk/common/src/shader_cache.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/shader_disk_cache.c
  ${SDK_ROOT}/sdk/arm/vita/src/platform.c
  ${SDK_ROOT}/sdk/arm/vita/src/controller.c
  ${SDK_ROOT}/sdk/arm/vita/src/transport.c
  ${SDK_ROOT}/sdk/arm/vita/src/msfs.c
  ${SDK_ROOT}/sdk/arm/vita/src/audio.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_init.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_special.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_scene.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_state.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_draw.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_texture.c
  ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_backend.c
  ${vitamips_resources})

if("upstream-interrupt" IN_LIST VITAMIPS_FEATURE_LIST)
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_UPSTREAM_INTERRUPT_SAMPLE=1)
endif()
if("suspend" IN_LIST VITAMIPS_FEATURE_LIST)
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_SUSPEND_SAMPLE=1)
endif()
if("display-capture" IN_LIST VITAMIPS_FEATURE_LIST)
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_DISPLAY_CAPTURE_SAMPLE=1)
endif()
if(VITAMIPS_GE_ZERO_COPY STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_GE_ZERO_COPY=1)
endif()
if(VITAMIPS_GE_FORMAT_PROBE STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_GE_FORMAT_PROBE=1)
endif()
if(VITAMIPS_MSFS_TRUSTED STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_MSFS_TRUSTED=1)
endif()
if(VITAMIPS_PAYLOAD_FROM_FILE STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_PAYLOAD_FROM_FILE=1)
  if(NOT VITAMIPS_RUN_SECONDS STREQUAL "0")
    target_compile_definitions(VitaMipsRunner PRIVATE
      VITAMIPS_RUN_SECONDS=${VITAMIPS_RUN_SECONDS}u)
  endif()
endif()

target_link_libraries(VitaMipsRunner
  SceAppMgr_stub
  SceCompat_stub
  ScePower_stub
  SceShellSvc_stub
  SceCtrl_stub
  SceGxm_stub
  SceDisplay_stub
  SceRtc_stub
  SceAudio_stub
  vitashark
  SceShaccCgExt
  taihen_stub
  SceShaccCg_stub
  SceKernelModulemgr_stub
  SceLibKernel_stub
  m)

vita_create_self(eboot.bin VitaMipsRunner UNSAFE)
# A Razor frame snapshot for per-draw GPU costs, with the recorder from OpenRazor.
if(VITAMIPS_RAZOR)
  enable_language(CXX)
  set(RAZOR_RECORDER "$ENV{HOME}/Fun/openrazor/razor/recorder")
  set(RAZOR_STUBS ${CMAKE_BINARY_DIR}/razor-stubs)
  file(MAKE_DIRECTORY ${RAZOR_STUBS})
  execute_process(COMMAND vita-libs-gen ${RAZOR_RECORDER}/SceGpuEs4User.yml ${RAZOR_STUBS})
  execute_process(COMMAND make -C ${RAZOR_STUBS} OUTPUT_QUIET)
  target_sources(VitaMipsRunner PRIVATE ${RAZOR_RECORDER}/razor.cpp razor_bridge.cpp)
  target_include_directories(VitaMipsRunner PRIVATE ${RAZOR_RECORDER})
  target_compile_definitions(VitaMipsRunner PRIVATE VITAMIPS_RAZOR=${VITAMIPS_RAZOR})
  target_link_directories(VitaMipsRunner PRIVATE ${RAZOR_STUBS})
  target_link_libraries(VitaMipsRunner SceRazorCapture_stub_weak ScePamgr_stub_weak
                        SceGpuEs4User_stub ScePower_stub stdc++)
endif()

# Shaders precompiled on a console by tools/pull-shader-cache.sh.
file(GLOB vitamips_bundled_shaders CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/shadercache/*.gxpc)
set(vitamips_vpk_files)
foreach(shader ${vitamips_bundled_shaders})
  get_filename_component(shader_name ${shader} NAME)
  list(APPEND vitamips_vpk_files FILE ${shader} shadercache/${shader_name})
endforeach()
vita_create_vpk(VitaMips.vpk ${VITA_TITLEID} eboot.bin
  VERSION 01.00 NAME ${VITA_APP_NAME}
  ${vitamips_vpk_files})
