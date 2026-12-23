// DynamicLibrary 테스트용 모듈: C 링크 함수와 변수를 내보낸다.

#ifdef _WIN32
#define TEST_EXPORT extern "C" __declspec(dllexport)
#else
#define TEST_EXPORT extern "C" __attribute__((visibility("default")))
#endif

TEST_EXPORT int platformoryta_test_add(int a, int b) {
    return a + b;
}

TEST_EXPORT int platformoryta_test_counter = 42;

TEST_EXPORT const char* platformoryta_test_name() {
    return "platformoryta-test-library";
}
