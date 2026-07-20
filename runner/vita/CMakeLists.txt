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
set(VITAMIPS_MSFS_TRUSTED "0" CACHE STRING
    "Allow trusted MIPS code to use absolute Vita filesystem paths")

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

# Applications own their ARM composition root: samples that demonstrate the
# host library provide their own main.c and the reference runner steps aside.
if(VITAMIPS_SAMPLE STREQUAL "42-host-contract")
  set(VITAMIPS_ARM_MAIN ${SDK_ROOT}/samples/42-host-contract/arm/main.c)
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
  ${SDK_ROOT}/sdk/common/src/ge_texture_codec.c
  ${SDK_ROOT}/sdk/common/src/ge_transform.c
  ${SDK_ROOT}/sdk/common/src/ge_vertex.c
  ${SDK_ROOT}/sdk/arm/vita/src/platform.c
  ${SDK_ROOT}/sdk/arm/vita/src/controller.c
  ${SDK_ROOT}/sdk/arm/vita/src/transport.c
  ${SDK_ROOT}/sdk/arm/vita/src/msfs.c
  ${SDK_ROOT}/sdk/arm/vita/src/audio.c
  ${vitamips_resources})

if(VITAMIPS_SAMPLE STREQUAL "10-upstream-interrupt")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_UPSTREAM_INTERRUPT_SAMPLE=1)
endif()
if(VITAMIPS_SAMPLE STREQUAL "40-suspend-resume")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_SUSPEND_SAMPLE=1)
endif()
if(VITAMIPS_GE_ZERO_COPY STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_GE_ZERO_COPY=1)
endif()
if(VITAMIPS_GE_FORMAT_PROBE STREQUAL "1")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_GE_FORMAT_PROBE=1)
endif()
if(VITAMIPS_SAMPLE STREQUAL "08-msfs")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_MSFS_SAMPLE=1)
  if(VITAMIPS_MSFS_TRUSTED STREQUAL "1")
    target_compile_definitions(VitaMipsRunner PRIVATE
      VITAMIPS_MSFS_TRUSTED=1)
  endif()
endif()
if(VITAMIPS_SAMPLE STREQUAL "11-wavegen" OR
   VITAMIPS_SAMPLE STREQUAL "13-audiolib" OR
   VITAMIPS_SAMPLE STREQUAL "14-audio-audible")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_AUDIO_SAMPLE=1)
endif()
if(VITAMIPS_SAMPLE STREQUAL "15-gu-triangle" OR
   VITAMIPS_SAMPLE STREQUAL "16-gum-indexed" OR
   VITAMIPS_SAMPLE STREQUAL "17-gum-perspective" OR
   VITAMIPS_SAMPLE STREQUAL "18-gu-primitives" OR
   VITAMIPS_SAMPLE STREQUAL "19-gum-screen-primitives" OR
   VITAMIPS_SAMPLE STREQUAL "20-gu-composite-layout" OR
   VITAMIPS_SAMPLE STREQUAL "21-gu-texture" OR
   VITAMIPS_SAMPLE STREQUAL "22-gu-texture-formats" OR
   VITAMIPS_SAMPLE STREQUAL "23-gu-lena" OR
   VITAMIPS_SAMPLE STREQUAL "24-gu-texture-extended" OR
   VITAMIPS_SAMPLE STREQUAL "29-gu-texture-swizzle" OR
   VITAMIPS_SAMPLE STREQUAL "30-gu-texture-mipmap" OR
   VITAMIPS_SAMPLE STREQUAL "31-gum-texture-3d" OR
   VITAMIPS_SAMPLE STREQUAL "32-gu-alpha-blend" OR
   VITAMIPS_SAMPLE STREQUAL "33-gu-alpha-mask" OR
   VITAMIPS_SAMPLE STREQUAL "34-gu-stencil" OR
   VITAMIPS_SAMPLE STREQUAL "35-gu-call-list" OR
   VITAMIPS_SAMPLE STREQUAL "36-gu-signal-stream" OR
   VITAMIPS_SAMPLE STREQUAL "37-ge-queue" OR
   VITAMIPS_SAMPLE STREQUAL "38-gu-blend-fix")
  target_compile_definitions(VitaMipsRunner PRIVATE
    VITAMIPS_GE_SAMPLE=1)
  target_sources(VitaMipsRunner PRIVATE
    ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge.c
    ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_texture.c
    ${SDK_ROOT}/sdk/arm/vita/src/gxm/ge_backend.c)
endif()

target_link_libraries(VitaMipsRunner
  SceAppMgr_stub
  SceCompat_stub
  SceShellSvc_stub
  SceCtrl_stub
  SceGxm_stub
  SceDisplay_stub
  SceRtc_stub
  SceAudio_stub
  m)

if(VITAMIPS_SAMPLE STREQUAL "15-gu-triangle" OR
   VITAMIPS_SAMPLE STREQUAL "16-gum-indexed" OR
   VITAMIPS_SAMPLE STREQUAL "17-gum-perspective" OR
   VITAMIPS_SAMPLE STREQUAL "18-gu-primitives" OR
   VITAMIPS_SAMPLE STREQUAL "19-gum-screen-primitives" OR
   VITAMIPS_SAMPLE STREQUAL "20-gu-composite-layout" OR
   VITAMIPS_SAMPLE STREQUAL "21-gu-texture" OR
   VITAMIPS_SAMPLE STREQUAL "22-gu-texture-formats" OR
   VITAMIPS_SAMPLE STREQUAL "23-gu-lena" OR
   VITAMIPS_SAMPLE STREQUAL "24-gu-texture-extended" OR
   VITAMIPS_SAMPLE STREQUAL "29-gu-texture-swizzle" OR
   VITAMIPS_SAMPLE STREQUAL "30-gu-texture-mipmap" OR
   VITAMIPS_SAMPLE STREQUAL "31-gum-texture-3d" OR
   VITAMIPS_SAMPLE STREQUAL "32-gu-alpha-blend" OR
   VITAMIPS_SAMPLE STREQUAL "33-gu-alpha-mask" OR
   VITAMIPS_SAMPLE STREQUAL "34-gu-stencil" OR
   VITAMIPS_SAMPLE STREQUAL "35-gu-call-list" OR
   VITAMIPS_SAMPLE STREQUAL "36-gu-signal-stream" OR
   VITAMIPS_SAMPLE STREQUAL "37-ge-queue" OR
   VITAMIPS_SAMPLE STREQUAL "38-gu-blend-fix")
  target_link_libraries(VitaMipsRunner
    vitashark
    SceShaccCgExt
    taihen_stub
    SceShaccCg_stub
    SceKernelModulemgr_stub
    SceLibKernel_stub)
endif()

vita_create_self(eboot.bin VitaMipsRunner UNSAFE)
vita_create_vpk(VitaMips.vpk ${VITA_TITLEID} eboot.bin
  VERSION 01.00 NAME ${VITA_APP_NAME})
