file(GLOB fuzzing_HEADERS *.h)
set(fuzzing_SOURCES
  fuzz-stats.cpp
  fuzzing.cpp
  heap-types.cpp
  parameters.cpp
  random.cpp
  ${fuzzing_HEADERS}
)
target_sources(binaryen PRIVATE ${fuzzing_SOURCES})
