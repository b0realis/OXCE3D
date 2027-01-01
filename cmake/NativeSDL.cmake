# Use the same headers and runtime on developer machines and release builders.
# SDL is shared. Its image and mixer add-ons use built-in codecs and link into
# the game, so the complete package has only one SDL runtime to locate.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
function(oxce_native_sdl)
  set(SDL_SHARED ON)
  set(SDL_STATIC OFF)
  set(SDL_TEST_LIBRARY OFF)
  set(SDL_TESTS OFF)
  set(SDL_EXAMPLES OFF)
  set(SDL_INSTALL OFF)
  set(SDL_RPATH OFF)
  set(SDL_DEPS_SHARED ON)
  set(SDL_HIDAPI_LIBUSB OFF)
  FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
    URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
  FetchContent_MakeAvailable(SDL3)

  set(BUILD_SHARED_LIBS OFF)
  foreach(feature TESTS EXAMPLES INSTALL VENDORED)
    set(SDLIMAGE_${feature} OFF)
    set(SDLMIXER_${feature} OFF)
  endforeach()
  foreach(feature AVIF JXL WEBP TIF BACKEND_IMAGEIO PNG_LIBPNG PNG_SAVE JPG_SAVE)
    set(SDLIMAGE_${feature} OFF)
  endforeach()
  foreach(feature GME MOD OPUS WAVPACK FLAC_LIBFLAC MP3_MPG123 MIDI_FLUIDSYNTH VORBIS_VORBISFILE)
    set(SDLMIXER_${feature} OFF)
  endforeach()
  FetchContent_Declare(SDL3_image
    URL https://github.com/libsdl-org/SDL_image/releases/download/release-3.4.10/SDL3_image-3.4.10.tar.gz
    URL_HASH SHA256=081f583c499b34e0b573d84b7e13cdb6f74328eb35510e1a38504f22a20f7ebb)
  FetchContent_Declare(SDL3_mixer
    URL https://github.com/libsdl-org/SDL_mixer/releases/download/release-3.2.6/SDL3_mixer-3.2.6.tar.gz
    URL_HASH SHA256=21ae2d101350e0aae075383c01a51aa5a66f18bf87181fd83df1707926b50569)
  FetchContent_MakeAvailable(SDL3_image SDL3_mixer)
  foreach(lib sdl3 sdl3_image sdl3_mixer)
    configure_file("${${lib}_SOURCE_DIR}/LICENSE.txt" "${CMAKE_BINARY_DIR}/licenses/${lib}.txt" COPYONLY)
  endforeach()
  configure_file("${sdl3_mixer_SOURCE_DIR}/src/dr_libs/LICENSE" "${CMAKE_BINARY_DIR}/licenses/dr_libs.txt" COPYONLY)
  foreach(ext "" ".artistic" ".LGPL")
    configure_file("${sdl3_mixer_SOURCE_DIR}/src/timidity/COPYING${ext}" "${CMAKE_BINARY_DIR}/licenses/timidity${ext}.txt" COPYONLY)
  endforeach()
endfunction()
oxce_native_sdl()
