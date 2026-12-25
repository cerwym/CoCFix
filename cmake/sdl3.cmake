include(FetchContent)

set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
foreach(subsystem AUDIO VIDEO GPU RENDER CAMERA DIALOG TRAY NOTIFICATION)
  set(SDL_${subsystem} OFF)
endforeach()

FetchContent_Declare(sdl3 DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
  URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
FetchContent_MakeAvailable(sdl3)
