# PyrA Project, Git ap795/PyrA
# Copyright (c) 2026 Alexandre Papine
# SPDX-License-Identifier: MIT

# Pvue: the display layer viewers share above the reader - which planes make the
# picture and how they become RGBA8 (view_compose), what a viewer reports when a
# slide closes (slide_report, twinned in web/pvue_view.js), the browser client (wasm/,
# web/) and what a server feeding it agrees on (pvue_http.h). It reads pixels
# through the public C API only; Core's internal headers supply the composition
# rule (compose_rgb_from_channels), header-only.

# Headers for the viewers, spelled "pvue/<name>".
set(PVUE_PUBLIC_HEADERS
	cache_text.h contrast.h plane_display.h pvue_cache.h pvue_http.h pvue_view.h recording.h settings.h
	slide_report.h synthetic_codecs.h view_compose.h view_entries.h view_frame.h view_nav.h)
list(TRANSFORM PVUE_PUBLIC_HEADERS PREPEND "${PYRA_INCLUDE_DIR}/pvue/")
add_library(pyra_pvue STATIC ${PVUE_PUBLIC_HEADERS}
	view_compose.cpp view_recipe.cpp view_frame.cpp cache_text.cpp view_entries.cpp view_nav.cpp
	contrast.cpp recording.cpp slide_report.cpp settings.cpp plane_display.cpp display_rgba.h text_table.h)
target_compile_features(pyra_pvue PUBLIC cxx_std_20)
target_link_libraries(pyra_pvue PUBLIC Pyra::pyra)
target_include_directories(pyra_pvue PUBLIC "${PYRA_INCLUDE_DIR}"
	PRIVATE $<TARGET_PROPERTY:pyra_core,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(pyra_pvue PRIVATE $<TARGET_PROPERTY:pyra_core,INTERFACE_COMPILE_DEFINITIONS>)
if(PYRA_PVUE_WITH_ICC)
	set(pvue_skcms "${PROJECT_SOURCE_DIR}/Deps/libjxl/third_party/skcms")
	target_sources(pyra_pvue PRIVATE display_icc.cpp display_icc.h "${pvue_skcms}/skcms.cc")
	target_include_directories(pyra_pvue SYSTEM PRIVATE "${pvue_skcms}")
	target_compile_definitions(pyra_pvue PUBLIC PYRA_PVUE_WITH_ICC=1)
	target_link_libraries(pyra_pvue PRIVATE Threads::Threads)
	if(NOT EMSCRIPTEN AND NOT ((PYRA_WINDOWS_SDK OR PYRA_LINUX_SDK) AND PYR_WITH_JXL))
		pyra_install_dependency_notices("${pyra_notice_destination}" skcms)
	endif()
endif()
set_target_properties(pyra_pvue PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
	target_compile_options(pyra_pvue PRIVATE /W4 /permissive- /utf-8)
else()
	target_compile_options(pyra_pvue PRIVATE -Wall -Wextra)
endif()

if(EMSCRIPTEN)
	add_subdirectory(wasm)
elseif(BUILD_TESTING)
	add_executable(pyra_pvue_test tests/view_compose_test.cpp tests/render_display_test.cpp
		tests/slide_report_test.cpp tests/view_frame_test.cpp
		tests/cache_text_test.cpp tests/view_entries_test.cpp tests/view_nav_test.cpp
		tests/recording_test.cpp tests/settings_test.cpp tests/plane_display_test.cpp
		tests/contrast_test.cpp tests/frame_content_test.cpp tests/slides.h tests/vectors.h)
	target_link_libraries(pyra_pvue_test PRIVATE pyra_pvue)
	target_include_directories(pyra_pvue_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	if(PYRA_PVUE_WITH_ICC)
		target_sources(pyra_pvue_test PRIVATE tests/display_icc_test.cpp)
		target_include_directories(pyra_pvue_test SYSTEM PRIVATE "${pvue_skcms}")
	endif()
	target_compile_options(pyra_pvue_test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
	target_include_directories(pyra_pvue_test PRIVATE $<TARGET_PROPERTY:pyra_core,INTERFACE_INCLUDE_DIRECTORIES>)
	target_compile_definitions(pyra_pvue_test PRIVATE $<TARGET_PROPERTY:pyra_core,INTERFACE_COMPILE_DEFINITIONS>
		PYRA_PVUE_VECTORS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors")
	add_test(NAME pyra_pvue COMMAND pyra_pvue_test "${PYRA_TEST_OUTPUT_DIRECTORY}")
	set_tests_properties(pyra_pvue PROPERTIES FIXTURES_REQUIRED pyra_wsi_fixture TIMEOUT 120)
	if(WIN32)
		add_custom_command(TARGET pyra_pvue_test POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
			$<TARGET_RUNTIME_DLLS:pyra_pvue_test> $<TARGET_FILE_DIR:pyra_pvue_test>
			COMMAND_EXPAND_LISTS)
	endif()
	find_program(PYRA_NODE_EXECUTABLE NAMES node)
	if(PYRA_NODE_EXECUTABLE)
		add_test(NAME pyra_pvue_view COMMAND "${PYRA_NODE_EXECUTABLE}" --test
			"${CMAKE_CURRENT_SOURCE_DIR}/web/pvue_view_test.cjs")
		add_test(NAME pyra_pvue_settings COMMAND "${PYRA_NODE_EXECUTABLE}" --test
			"${CMAKE_CURRENT_SOURCE_DIR}/web/pvue_settings_test.cjs")
		# The page scripts against web/pvue_types.d.ts, when TypeScript is installed
		# (npm install -g typescript); nothing is emitted.
		find_program(PYRA_TSC_EXECUTABLE NAMES tsc.cmd tsc)
		if(PYRA_TSC_EXECUTABLE)
			add_test(NAME pyra_pvue_typecheck COMMAND "${PYRA_TSC_EXECUTABLE}" --pretty false
				-p "${CMAKE_CURRENT_SOURCE_DIR}/web/jsconfig.json")
			add_test(NAME pyra_pvue_worker_typecheck COMMAND "${PYRA_TSC_EXECUTABLE}" --pretty false
				-p "${CMAKE_CURRENT_SOURCE_DIR}/web/jsconfig.worker.json")
		endif()
	endif()
endif()
