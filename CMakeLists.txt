cmake_minimum_required(VERSION 3.21)

project(PhantomBrowserCEF LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PHANTOM_CEF_VERSION "144.0.6+g5f7e671+chromium-144.0.7559.59")
set(PHANTOM_CEF_ARCH "windows64")
set(PHANTOM_CEF_BASE_DIR "${CMAKE_SOURCE_DIR}/third_party/cef")
file(TO_CMAKE_PATH "${PHANTOM_CEF_BASE_DIR}" PHANTOM_CEF_BASE_DIR)

if(NOT CEF_ROOT)
  file(GLOB _phantom_cef_dirs LIST_DIRECTORIES true "${PHANTOM_CEF_BASE_DIR}/cef_binary_*_${PHANTOM_CEF_ARCH}")
  list(LENGTH _phantom_cef_dirs _phantom_cef_dir_count)
  if(_phantom_cef_dir_count EQUAL 1)
    list(GET _phantom_cef_dirs 0 CEF_ROOT)
  endif()
endif()

if(CEF_ROOT)
  file(TO_CMAKE_PATH "${CEF_ROOT}" CEF_ROOT)
endif()

if(NOT CEF_ROOT OR NOT EXISTS "${CEF_ROOT}/include/cef_app.h")
  message(FATAL_ERROR
    "CEF SDK not found. Run tools/setup-cef.ps1 first, or pass -DCEF_ROOT=<path to cef_binary_...>.")
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
SET_CEF_TARGET_OUT_DIR()

set(CEF_TARGET "phantom_cef")

add_executable(${CEF_TARGET} WIN32
  src/AppDataStore.cpp
  src/AppDataStore.h
  src/main.cpp
  src/PhantomApp.cpp
  src/PhantomApp.h
  src/DownloadScanService.cpp
  src/DownloadScanService.h
  src/PhantomBridgeHandler.cpp
  src/PhantomBridgeHandler.h
  src/PhantomSchemeHandler.cpp
  src/PhantomSchemeHandler.h
  src/BrowserClient.cpp
  src/BrowserClient.h
  src/BrowserWindow.cpp
  src/BrowserWindow.h
  src/TabManager.cpp
  src/TabManager.h
  src/TabModel.h
  src/VirusTotalScanner.cpp
  src/VirusTotalScanner.h
)

SET_EXECUTABLE_TARGET_PROPERTIES(${CEF_TARGET})
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)

target_include_directories(${CEF_TARGET} PRIVATE
  "${CEF_ROOT}"
  "${CEF_ROOT}/include"
)

target_compile_definitions(${CEF_TARGET} PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

target_link_libraries(${CEF_TARGET} PRIVATE
  libcef_lib
  libcef_dll_wrapper
  ${CEF_STANDARD_LIBS}
  comctl32
  shlwapi
  user32
  gdi32
  shell32
  winhttp
  bcrypt
  crypt32
)

COPY_FILES("${CEF_TARGET}" "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "${CEF_TARGET_OUT_DIR}")
COPY_FILES("${CEF_TARGET}" "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "${CEF_TARGET_OUT_DIR}")

add_custom_command(TARGET ${CEF_TARGET} POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_SOURCE_DIR}/assets"
    "$<TARGET_FILE_DIR:${CEF_TARGET}>/assets")

PRINT_CEF_CONFIG()
