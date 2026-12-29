set(PZ2_GENERATED_DIR ${CMAKE_SOURCE_DIR}/generated CACHE PATH "translator output (one folder, game_*.cpp)")
file(GLOB game_sources ${PZ2_GENERATED_DIR}/*.cpp)
if(NOT game_sources)
  message(FATAL_ERROR "no translated game in ${PZ2_GENERATED_DIR}: run the translator first")
endif()
add_library(pz2_game OBJECT ${game_sources})
target_link_libraries(pz2_game PRIVATE uc_runtime)
if(UC_LINUX)
  target_compile_options(pz2_game PRIVATE -w "-iquote${PZ2_GENERATED_DIR}")
else()
  target_compile_options(pz2_game PRIVATE -w)
  target_include_directories(pz2_game PRIVATE ${PZ2_GENERATED_DIR})
endif()
add_executable(pz2 main.cpp audio_output.cpp gx_stream.cpp smooth.cpp big_blocks.cpp sdk.cpp pad.cpp words.cpp album.cpp gallery.cpp keys.cpp autosave.cpp photo.cpp collection.cpp achievements.cpp language.cpp updates.cpp steam.cpp crash.cpp disc.cpp first.cpp menu.cpp rows.cpp nobk/host.cpp nobk/f1_panel.cpp nobk/social.cpp nobk/settings.cpp nobk/account.cpp $<TARGET_OBJECTS:pz2_game>)
target_link_libraries(pz2 PRIVATE uc_platform uc_runtime uc_vulkan uc_common)
if(WIN32)
  target_link_libraries(pz2 PRIVATE uc_directx winmm winhttp crypt32 shell32 ole32 bcrypt)
  # signed updates from nobkonline.com (nobk_update.cpp of the port kit); the public halves of the owner's keys, any of them may sign
  file(STRINGS nobk/update_public_key.txt pz2_update_keys REGEX "^[0-9a-fA-F]+$")
  list(JOIN pz2_update_keys "" pz2_update_key)
  target_sources(pz2 PRIVATE nobk/nobk_update.cpp nobk/nobk_steam.cpp)
  set_source_files_properties(nobk/nobk_update.cpp nobk/nobk_steam.cpp PROPERTIES COMPILE_OPTIONS -w)
  target_compile_definitions(pz2 PRIVATE NOBK_UPDATE_KEY="${pz2_update_key}")
  target_link_options(pz2 PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /MAP /DELAYLOAD:vulkan-1.dll)   # Direct3D 12 is what we draw with: a PC without Vulkan starts too
  target_link_libraries(pz2 PRIVATE delayimp)
  target_sources(pz2 PRIVATE pz2.manifest)   # UTF-8 file names
endif()
add_custom_command(TARGET pz2 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:pz2>/data/shaders
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_BINARY_DIR}/renderer/shaders $<TARGET_FILE_DIR:pz2>/data/shaders
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data/menu $<TARGET_FILE_DIR:pz2>/data/menu
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data/achievements $<TARGET_FILE_DIR:pz2>/data/achievements
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:pz2>)

# nodtool reads the player's disc image (disc.cpp): the released program of encounter/nod, beside the sources, not in git
set(PZ2_NODTOOL ${CMAKE_SOURCE_DIR}/../tools/nodtool-windows-x86_64.exe CACHE FILEPATH "nodtool for the package")
if(WIN32 AND EXISTS ${PZ2_NODTOOL})
  add_custom_command(TARGET pz2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:pz2>/tools
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PZ2_NODTOOL} $<TARGET_FILE_DIR:pz2>/tools/nodtool.exe
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/data/tools/nodtool-license.txt $<TARGET_FILE_DIR:pz2>/tools/nodtool-license.txt)
endif()

target_include_directories(pz2 PRIVATE nobk ${stb_image_SOURCE_DIR} ${imgui_SOURCE_DIR})
set_source_files_properties(nobk/f1_panel.cpp nobk/host.cpp nobk/social.cpp nobk/account.cpp PROPERTIES COMPILE_OPTIONS -w)

if(WIN32 AND UC_UPSCALER_RUNTIME)   # the signed files of NVIDIA's and AMD's public SDKs; nvngx_dlssnr.dll is the player's own
  add_custom_command(TARGET pz2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${UC_UPSCALER_RUNTIME} $<TARGET_FILE_DIR:pz2> VERBATIM)
endif()

if(WIN32)
  add_subdirectory(${CMAKE_SOURCE_DIR}/tools/texture_convert ${CMAKE_BINARY_DIR}/tools/texture_convert)   # the HD textures are made with it on the PC
endif()

# the maker of the HD textures (its own program: runs once, on the player's PC, from the player's disc)
add_executable(pz2_hd hd/hd.cpp ${CMAKE_SOURCE_DIR}/renderer/gx_textures.cpp ${CMAKE_SOURCE_DIR}/renderer/texture_replacement.cpp)
target_include_directories(pz2_hd PRIVATE hd ${CMAKE_SOURCE_DIR}/renderer ${CMAKE_SOURCE_DIR}/tools/texture_convert ${CMAKE_BINARY_DIR}/_deps/stb_image-src)
if(WIN32)
  target_include_directories(pz2_hd PRIVATE ${CMAKE_SOURCE_DIR}/runtime)
else()
  target_compile_options(pz2_hd PRIVATE "SHELL:-iquote ${CMAKE_SOURCE_DIR}/runtime")   # its sched.h must not stand in for the system's
endif()

# the pictures of the Steam library (cover, wide, hero, logo, icon): made of the game's art, beside the sources, not in git. The icon is the program's own too
set(PZ2_STEAM_ART ${CMAKE_SOURCE_DIR}/../steam CACHE PATH "cover.png wide.png hero.png logo.png icon.ico")
if(EXISTS ${PZ2_STEAM_ART}/icon.ico)
  add_custom_command(TARGET pz2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${PZ2_STEAM_ART} $<TARGET_FILE_DIR:pz2>/steam)
  if(WIN32)
    file(TO_CMAKE_PATH "${PZ2_STEAM_ART}/icon.ico" pz2_icon)
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/pz2_icon.rc "1 ICON \"${pz2_icon}\"\n")
    enable_language(RC)
    target_sources(pz2 PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/pz2_icon.rc)
  endif()
endif()

# the pictures of the window before the game (frame of the Camera Obscura, the twins, logo, butterflies): made of the game's art, beside the sources, not in git
set(PZ2_FIRST_ART ${CMAKE_SOURCE_DIR}/../first CACHE PATH "frame.jpg twins.jpg logo.png butterfly0-3.png")
if(EXISTS ${PZ2_FIRST_ART}/frame.jpg)
  add_custom_command(TARGET pz2 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${PZ2_FIRST_ART} $<TARGET_FILE_DIR:pz2>/data/first)
endif()
