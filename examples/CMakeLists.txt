# 예제: 각 파일이 독립 실행 파일. 설치 패키지 소비 예는 packaging/consumer
foreach(example IN ITEMS system_info process_run watch_directory)
    add_executable(platformoryta_example_${example} ${example}.cpp)
    target_link_libraries(platformoryta_example_${example} PRIVATE Platformoryta::Platform platformoryta_warnings)
    set_target_properties(platformoryta_example_${example} PROPERTIES FOLDER "Platformoryta/Examples")
endforeach()
