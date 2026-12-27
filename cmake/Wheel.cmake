# Stage a clean Python project. Only the wheel build uses these loader paths.
if(NOT KITTEN_CONAN OR KITTEN_SANITIZE OR KITTEN_COVERAGE OR NOT CMAKE_BUILD_TYPE STREQUAL "Release")
  message(FATAL_ERROR "Python wheels require a Conan release build without instrumentation")
endif()
set(package src/kittencpp)
set(notices third-party)
if(APPLE)
  set_target_properties(kitten_c PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@loader_path")
  install(FILES "${ORT_ROOT}/lib/libonnxruntime.1.32.0.dylib"
          DESTINATION ${package} RENAME libonnxruntime.1.dylib)
else()
  # auditwheel locates the verified SDK at repair time and vendors private copies.
  set_target_properties(kitten_c PROPERTIES SKIP_BUILD_RPATH ON)
  install(FILES /usr/share/doc/libssl3t64/copyright DESTINATION ${notices}/openssl)
endif()
install(FILES $<TARGET_FILE:kitten_c> DESTINATION ${package} RENAME libkitten_c${CMAKE_SHARED_LIBRARY_SUFFIX})
# PEP 639 globs must match real files, which only exist in the staged project.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/python/pyproject.toml" metadata)
string(REPLACE "[project]" "[project]\nlicense-files = ['LICENSE-*', 'third-party/**/*']" metadata "${metadata}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pyproject.toml" "${metadata}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pyproject.toml" LICENSE-MIT LICENSE-APACHE DESTINATION .)
install(FILES python/src/kittencpp/__init__.py python/src/kittencpp/_native.py DESTINATION ${package})
install(FILES "${ORT_ROOT}/LICENSE" "${ORT_ROOT}/ThirdPartyNotices.txt" "${ORT_ROOT}/Privacy.md"
        DESTINATION ${notices}/onnxruntime)
install(FILES "${md4c_PACKAGE_FOLDER_RELEASE}/licenses/LICENSE.md" DESTINATION ${notices}/md4c)
install(FILES "${json-c_PACKAGE_FOLDER_RELEASE}/licenses/COPYING" DESTINATION ${notices}/json-c)
foreach(dep IN ITEMS libzip zlib)
  install(FILES "${${dep}_PACKAGE_FOLDER_RELEASE}/licenses/LICENSE" DESTINATION ${notices}/${dep})
endforeach()
set(ktp "${KittenTextProcessing_DATA_DIR}/../licenses/kitten_text_processing")
install(FILES "${ktp}/LICENSE" "${ktp}/LICENSE-SACREMOSES" "${ktp}/NOTICE"
        DESTINATION ${notices}/kitten_text_processing)
install(FILES "${Python3_STDLIB}/LICENSE.txt" DESTINATION ${notices}/cpython)
