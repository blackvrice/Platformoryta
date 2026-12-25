#pragma once
// Platformoryta 전체 공개 API (umbrella 헤더). 필요한 모듈 헤더만 include 해도 된다 — 컴파일 시간을 줄이려면 그렇게 한다.
//
//   #include <platformoryta/platform.hpp>
//   auto& info = platformoryta::information::platformInfo();

#include <platformoryta/Config.hpp>
#include <platformoryta/Export.hpp>
#include <platformoryta/Version.hpp>
#include <platformoryta/clipboard/Clipboard.hpp>
#include <platformoryta/dialog/Dialog.hpp>
#include <platformoryta/environment/Environment.hpp>
#include <platformoryta/error/PlatformError.hpp>
#include <platformoryta/filesystem/File.hpp>
#include <platformoryta/filesystem/FileSystem.hpp>
#include <platformoryta/filesystem/MemoryMappedFile.hpp>
#include <platformoryta/filesystem/Volume.hpp>
#include <platformoryta/hardware/Hardware.hpp>
#include <platformoryta/information/PlatformInfo.hpp>
#include <platformoryta/integration/Integration.hpp>
#include <platformoryta/ipc/Ipc.hpp>
#include <platformoryta/library/DynamicLibrary.hpp>
#include <platformoryta/path/SystemPath.hpp>
#include <platformoryta/power/Power.hpp>
#include <platformoryta/process/Process.hpp>
#include <platformoryta/thread/Thread.hpp>
#include <platformoryta/time/PlatformTime.hpp>
#include <platformoryta/watcher/FileWatcher.hpp>
