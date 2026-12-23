// 시스템 정보 출력: 플랫폼 · CPU · 메모리 · 볼륨 · 전원 · 표준 디렉터리.
//   platformoryta_example_system_info

#include <cstdio>
#include <string>

#include <platformoryta/platform.hpp>

using namespace platformoryta;

namespace {
void print(const char* key, const std::string& value) {
    std::printf("%-22s %s\n", key, value.c_str());
}
std::string mib(u64 bytes) {
    return std::to_string(bytes / (1024 * 1024)) + " MiB";
}
} // namespace

int main() {
    const auto& p = information::platformInfo();
    print("SDK", std::string(information::sdkVersionString()));
    print("Operating system", p.name + " (" + p.version.toString() + ")");
    print("Kernel", p.kernel.name + " " + p.kernel.release);
    print("Architecture", std::string(information::architectureName(p.nativeArchitecture)) +
                              (p.emulated ? " (emulated)" : ""));
    if (auto cpu = hardware::cpuInfo()) {
        print("CPU", cpu->model);
        print("Cores", std::to_string(cpu->physicalCores) + " physical / " + std::to_string(cpu->logicalCores) + " logical");
        std::string simd;
        for (u32 f = 0; f < static_cast<u32>(hardware::SimdFeature::Count); ++f) {
            if (cpu->simd.has(static_cast<hardware::SimdFeature>(f))) {
                simd += std::string(hardware::simdFeatureName(static_cast<hardware::SimdFeature>(f))) + " ";
            }
        }
        print("SIMD", simd);
    } else {
        print("CPU", cpu.error().describe());
    }
    if (auto mem = hardware::memoryInfo()) {
        print("Memory", mib(mem->availablePhysicalBytes) + " free of " + mib(mem->totalPhysicalBytes));
    }
    if (auto vols = hardware::storageVolumes()) {
        for (const auto& v : *vols) {
            print("Volume", filesystem::toUtf8(v.mountPoint) + " " + v.fileSystem + " " + mib(v.availableBytes) + " / " +
                                mib(v.totalBytes) + " [" + std::string(filesystem::driveTypeName(v.driveType)) + "]");
        }
    }
    if (auto power = power::powerStatus()) {
        print("Power", std::string(power::powerSourceName(power->source)) +
                           (power->battery.percentage ? " battery " + std::to_string(static_cast<int>(*power->battery.percentage)) + "%" : ""));
    } else {
        print("Power", power.error().describe());
    }
    if (auto home = path::homeDirectory()) {
        print("Home", filesystem::toUtf8(*home));
    }
    if (auto cfg = path::configurationDirectory()) {
        print("Configuration", filesystem::toUtf8(*cfg));
    }
    return 0;
}
