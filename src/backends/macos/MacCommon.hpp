#pragma once
// macOS Backend 내부 도우미 (Information.cpp 에서 정의)

#include <optional>
#include <string>

#include "../posix/PosixCommon.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::posix {
std::string sysctlString(const char* name);
template <class T>
std::optional<T> sysctlValue(const char* name);
extern template std::optional<i32> sysctlValue<i32>(const char*);
extern template std::optional<i64> sysctlValue<i64>(const char*);
extern template std::optional<u64> sysctlValue<u64>(const char*);
} // namespace platformoryta::detail::posix
