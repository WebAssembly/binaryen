FILE(GLOB cfg_HEADERS *.h)
set(cfg_SOURCES
  cfg.cpp
  Relooper.cpp
  ${cfg_HEADERS}
)
target_sources(binaryen PRIVATE ${cfg_SOURCES})
