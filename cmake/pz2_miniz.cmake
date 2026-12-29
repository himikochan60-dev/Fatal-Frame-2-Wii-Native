set(miniz_archive "https://github.com/richgel999/miniz/archive/refs/tags/3.0.2.zip")
if(EXISTS "${CMAKE_SOURCE_DIR}/build/deps/miniz-3.0.2.zip")
  set(miniz_archive "${CMAKE_SOURCE_DIR}/build/deps/miniz-3.0.2.zip")
endif()
# SOURCE_SUBDIR points at a folder without CMakeLists.txt: only download and unpack, the target below builds the four sources.
FetchContent_Declare(miniz URL "${miniz_archive}"
  URL_HASH SHA256=1b4fac7144a64d8d26c4642c25bd5b237599071eaf7c12fc6eaff294af31e931
  SOURCE_SUBDIR no_cmake
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_MakeAvailable(miniz)
add_library(uc_miniz STATIC ${miniz_SOURCE_DIR}/miniz.c ${miniz_SOURCE_DIR}/miniz_tdef.c ${miniz_SOURCE_DIR}/miniz_tinfl.c ${miniz_SOURCE_DIR}/miniz_zip.c)
target_include_directories(uc_miniz PUBLIC ${miniz_SOURCE_DIR} PRIVATE ${CMAKE_SOURCE_DIR}/modding/third_party)
target_include_directories(uc_miniz PUBLIC ${CMAKE_SOURCE_DIR}/modding/third_party)
install(FILES ${miniz_SOURCE_DIR}/LICENSE DESTINATION licenses/miniz)
install(FILES ${miniz_SOURCE_DIR}/LICENSE DESTINATION licenses/miniz)

