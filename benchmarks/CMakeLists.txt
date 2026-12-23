# 벤치마크 (PLATFORMORYTA_BUILD_BENCHMARKS=ON). 결과는 docs/BenchmarkResults.md 에 측정 환경과 함께 기록한다.
add_executable(platformoryta_benchmarks bench_platform.cpp)
target_link_libraries(platformoryta_benchmarks PRIVATE Platformoryta::Platform platformoryta_warnings)
set_target_properties(platformoryta_benchmarks PROPERTIES FOLDER "Platformoryta/Benchmarks")
