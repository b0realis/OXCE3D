# The build directory owns this disposable profile. Never overwrite player options.
if(NOT EXISTS "${profile}/options.cfg")
  set(ufo true)
  set(tftd false)
  if(IS_DIRECTORY "${profile}/TFTD/GEODATA" AND NOT IS_DIRECTORY "${profile}/UFO/GEODATA")
    set(ufo false)
    set(tftd true)
  endif()
  file(WRITE "${profile}/options.cfg" "mods:
  - active: ${ufo}
    id: xcom1
  - active: ${tftd}
    id: xcom2
  - active: true
    id: OpenXcom3D
options:
  displayWidth: 1280
  displayHeight: 800
  fullscreen: false
  keepAspectRatio: true
  battlescapeScale: 4
  geoscapeScale: 4
  FPS: 60
")
endif()
