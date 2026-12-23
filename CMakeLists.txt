cmake_minimum_required (VERSION 3.22...5.1.0)

if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.24.0")
    cmake_policy(SET CMP0135 NEW)
	cmake_policy(SET CMP0091 NEW)
endif()

project(athena
	VERSION 0.6.0
	DESCRIPTION "X11/Athena `More` Widget Toolset for rapid GUI Applications"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 90)

include(FetchContent)
include(CheckLibraryExists)
include(CMakePackageConfigHelpers)
include(CMakeDependentOption)
include(GNUInstallDirs)

set(BUILD_DIR ${CMAKE_SOURCE_DIR}/build)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${BUILD_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/built")
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_SHARED_LIBS "Build the library as a shared (dynamically-linked) " OFF)
option(BUILD_NATIVE_XAW "Linux: Build using Native X11 Athena Widget Toolkit " OFF)
option(BUILD_QUICKJS_NG "Build `fork` QuickJS-NG, not QuickJS, for `JavaScript` runtime" ON)
option(BUILD_JS_ONLY "Build QuickJS-NG bypassing `CMakeLists.txt`, no executables" ON)
option(BUILD_APP "Build standalone `Browser` App" OFF)

if (WIN32 OR APPLE)
    message(FATAL_ERROR "Linux Only!")
else()
    execute_process(
      COMMAND ${CMAKE_C_COMPILER} -dumpmachine
      RESULT_VARIABLE RESULT
      OUTPUT_VARIABLE PROJECT__ARCH
      ERROR_QUIET
    )
    if (RESULT)
      message(FATAL_ERROR "Failed to determine target architecture triplet: ${RESULT}")
    endif()

    string(REGEX MATCH "([^-]+).*" ARCH_MATCH ${PROJECT__ARCH})
    if (NOT CMAKE_MATCH_1 OR NOT ARCH_MATCH)
      message(FATAL_ERROR "Failed to match the target architecture triplet: ${PROJECT__ARCH}")
    endif()

    set(PROJECT__ARCH ${CMAKE_MATCH_1})
	message(STATUS "Target architecture - ${PROJECT__ARCH}")

	set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -rdynamic -no-pie -D USE_DEBUG -DDUMP_LEAKS")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-format -fno-strict-aliasing -D NeedFunctionPrototypes")

	find_package(opentls QUIET)
	if(NOT opentls_FOUND)
		FetchContent_Declare(opentls
			URL https://github.com/zelang-dev/opentls/archive/refs/tags/4.1.25.zip
			URL_MD5 07edc33a00dd46b8e92b341bcc777818
		)
		FetchContent_MakeAvailable(opentls)
		file(COPY ${opentls_SOURCE_DIR}/include/tls.h
			DESTINATION ${CMAKE_CURRENT_SOURCE_DIR}/include)
	endif()

	find_package(TIFF REQUIRED)
	find_package(LIBAVIF QUIET COMPONENTS AOM)
	if(NOT LIBAVIF_FOUND)
		message(FATAL_ERROR "Avif not found, installation required:\n
		`sudo apt install libavif-dev`\n
		`dnf install libavif-devel`\n")
	endif()
	find_package(WebP QUIET)
	if(NOT WebP_FOUND)
		message(FATAL_ERROR "WebP not found, installation required:\n
		`sudo apt install libwebp-dev`\n
		`dnf install libwebp-devel`\n")
	endif()
	find_package(FFmpeg QUIET)
	if(NOT FFmpeg_FOUND)
		message(FATAL_ERROR "FFmpeg not found, installation required:\n
		`sudo apt install libavcodec-dev libavformat-dev libswscale-dev libavutil-dev`\n
		`dnf install ffmpeg-devel`\n")
	endif()
	find_package(ALSA QUIET)
	if(NOT ALSA_FOUND)
		message(FATAL_ERROR "ALSA/asound not found, installation required:\n
		`sudo apt-get install libasound2-dev`\n
		`dnf install alsa-lib-devel`\n")
	endif()
	find_package(Threads REQUIRED)
	find_package(ZLIB REQUIRED)

	set(athena_files
		${CMAKE_CURRENT_SOURCE_DIR}/src/athena.c
		${CMAKE_CURRENT_SOURCE_DIR}/src/xrCanvas.c
		${CMAKE_CURRENT_SOURCE_DIR}/src/libsmallregex.c
		)

	file(GLOB Xaw95_files ${CMAKE_CURRENT_SOURCE_DIR}/src/Xaw95/*.c)
	#file(GLOB XtRender_files ${CMAKE_CURRENT_SOURCE_DIR}/src/XtRender/*.c)

	if(BUILD_SHARED_LIBS)
		add_library(Xaw95 SHARED ${Xaw95_files})
		#add_library(XtRender SHARED ${XtRender_files})
		add_library(${PROJECT_NAME} SHARED ${athena_files})
	else()
		add_library(Xaw95 STATIC ${Xaw95_files})
		#add_library(XtRender STATIC ${XtRender_files})
		add_library(${PROJECT_NAME} STATIC ${athena_files})
	endif()
	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

	set(XRENDER)
	find_package(X11 REQUIRED COMPONENTS Xmu Xt OPTIONAL_COMPONENTS XRender)
	if(NOT X11_Xrender_FOUND)
		message(FATAL_ERROR "XRender not found, installation required:
		`sudo apt install libxrender-dev`
		`dnf install libXrender-devel`")
	else()
		set(XRENDER X11::Xrender)
	endif()

	if(BUILD_NATIVE_XAW)
		find_library(X11_Xaw_LIB Xaw)
		set(ATHENA ${XRENDER} Xaw)
		#set(ATHENA ${XRENDER} XtRender Xaw)
	else()
		set(ATHENA ${XRENDER} Xaw95)
		#set(ATHENA ${XRENDER} XtRender Xaw95)
	endif(BUILD_NATIVE_XAW)

	target_include_directories(Xaw95
		PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

	#target_include_directories(XtRender
	#	PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	#	PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${WebP_INCLUDE_DIRS}>
		$<INSTALL_INTERFACE:${WebP_INCLUDE_DIRS}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${libavif_INCLUDE_DIRS}>
		$<INSTALL_INTERFACE:${libavif_INCLUDE_DIRS}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${TIFF_INCLUDE_DIRS}>
		$<INSTALL_INTERFACE:${TIFF_INCLUDE_DIRS}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${${FFMPEG_INCLUDE_DIRS}}>
		$<INSTALL_INTERFACE:${${FFMPEG_INCLUDE_DIRS}}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${${ALSA_INCLUDE_DIRS}}>
		$<INSTALL_INTERFACE:${${ALSA_INCLUDE_DIRS}}>)

	target_include_directories(${PROJECT_NAME}
		PRIVATE $<BUILD_INTERFACE:${OPENSSL_INCLUDE_DIR}>
		$<INSTALL_INTERFACE:${OPENSSL_INCLUDE_DIR}>)

	if(BUILD_NATIVE_XAW)
		target_compile_definitions(${PROJECT_NAME} PUBLIC NATIVE_XAW=1)
	endif(BUILD_NATIVE_XAW)

	target_compile_definitions(${PROJECT_NAME}
		PUBLIC ATHENA_DATA="${CMAKE_INSTALL_FULL_DATAROOTDIR}/athena"
		PUBLIC DEFAULT_PIXPATH="${CMAKE_INSTALL_FULL_DATAROOTDIR}/athena/pixmaps")
	target_link_libraries(${PROJECT_NAME}
		${ATHENA} X11::Xmu X11::Xt Xpm X11::X11 ALSA::ALSA
		${OPENSSL_SSL_LIBRARY} ${OPENSSL_CRYPTO_LIBRARY} opentls crypto dl m Threads::Threads
		TIFF::TIFF avif ${AOM_LIBRARIES} ${WebP_LIBRARY} ${WebP_DECODER_LIBRARY}
		avformat avcodec swscale avutil swresample ${FFMPEG_LIBRARIES})
endif()

if(BUILD_QUICKJS_NG)
	add_compile_definitions(USE_QUICKJS_NG=1)
endif()

add_compile_definitions(USE_PLATFORM_ARH="Linux ${PROJECT__ARCH}")
add_subdirectory(bow)
target_link_libraries(${PROJECT_NAME} bow)

add_library(ATHENA::WIDGETS ALIAS ${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES
	OUTPUT_NAME ${PROJECT_NAME}
	ARCHIVE_OUTPUT_NAME ${PROJECT_NAME}
	EXPORT_NAME ${PROJECT_NAME}
	VERSION  ${PROJECT_VERSION}
	SOVERSION ${PROJECT_VERSION_MAJOR}
)

if(NOT CMAKE_VERSION VERSION_LESS 3.27.0)
	set_target_properties(${PROJECT_NAME} PROPERTIES DLL_NAME_WITH_SOVERSION TRUE)
endif()

set(_fmt TGZ)
if(WIN32)
  set(_fmt ZIP)
endif()

set(CPACK_GENERATOR ${_fmt})
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_NUGET_COMPONENT_INSTALL ON)
set(CPACK_WIX_COMPONENT_INSTALL ON)
set(CPACK_NSIS_MODIFY_PATH ON)
set(CPACK_COMPONENTS_ALL_IN_ONE_PACKAGE 1)
set(CPACK_VERBATIM_VARIABLES YES)

set(CPACK_PACKAGE_VENDOR "https://github.com/zelang-dev/${PROJECT_NAME}")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})

set(CMAKE_INSTALL_CONFIG_NAME ${CMAKE_BUILD_TYPE})
set(INCLUDE_INSTALL_DIR ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME}
    CACHE PATH "Location of header files" )

set(SYSCONFIG_INSTALL_DIR ${CMAKE_INSTALL_SYSCONFDIR}/${PROJECT_NAME}
    CACHE PATH "Location of configuration files" )

configure_package_config_file(${PROJECT_NAME}Config.cmake.in
  	${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
	INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/"${PROJECT_NAME}"
	PATH_VARS INCLUDE_INSTALL_DIR SYSCONFIG_INSTALL_DIR)

write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion )

set(CPACK_PACKAGE_DIRECTORY "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Package")
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_NAME}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY ${PROJECT_NAME})

set(CPACK_PACKAGE_CONTACT "lstubbs@zelang.dev")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Lawrence Stubbs ${CPACK_PACKAGE_CONTACT}")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${PROJECT__ARCH}")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libasound2-dev,libavcodec-dev,libavformat-dev,libswscale-dev,libavutil-dev,libglx-dev,libglu1-mesa-dev,libx11-dev,libxt-dev")

set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
set(CPACK_COMPONENT_LIBRARIES_DISPLAY_NAME "${PROJECT_NAME}")
set(CPACK_COMPONENT_LIBRARIES_DESCRIPTION ${PROJECT_DESCRIPTION})

set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.md)
set(CPACK_RESOURCE_FILE_README ${CMAKE_CURRENT_SOURCE_DIR}/README.md)

set(CPACK_PACKAGE_VENDOR "https://github.com/zelang-dev/${PROJECT_NAME}")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION ${PROJECT_DESCRIPTION})

set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_URL "https://zelang-dev.github.io/${PROJECT_NAME}/")
set(CPACK_RPM_PACKAGE_ARCHITECTURE "${PROJECT__ARCH}")
set(CPACK_RPM_PACKAGE_REQUIRES "alsa-lib-devel,ffmpeg-devel,mesa-libGL-devel,mesa-libGLU-devel,libX11-devel,libXt-devel")

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
	${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake
	DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}" )

if(BUILD_NATIVE_XAW)
	#set(EXPORTER ${PROJECT_NAME} XtRender)
	set(EXPORTER ${PROJECT_NAME})
else()
	#set(EXPORTER ${PROJECT_NAME} XtRender Xaw95)
	set(EXPORTER ${PROJECT_NAME} Xaw95)
endif(BUILD_NATIVE_XAW)

message("-- Linux: Location for `xpm` and other required files:\t${CMAKE_INSTALL_FULL_DATAROOTDIR}/athena")
install(
	TARGETS ${EXPORTER}
	EXPORT "${PROJECT_NAME}Targets"
	ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
	LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
	PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
	INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(
	EXPORT "${PROJECT_NAME}Targets"
	FILE "${PROJECT_NAME}Targets.cmake"
	NAMESPACE ATHENA::
	DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
)

if(NOT EXISTS "${BUILD_DIR}/share")
	file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/share DESTINATION ${BUILD_DIR})
endif()

install(TARGETS ${PROJECT_NAME} DESTINATION lib)
install(DIRECTORY include DESTINATION include)
install(DIRECTORY share DESTINATION share)
set(CPACK_INSTALL_CMAKE_CONFIGURATIONS Release)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    option(BUILD_EXAMPLES "whether or not examples should be built" ON)

    if(BUILD_EXAMPLES)
        add_subdirectory(examples)
    endif()
endif()
