#include <doctest/doctest.h>

#include <platformoryta/ipc/Ipc.hpp>

#include <array>
#include <cstring>
#include <future>
#include <string>
#include <thread>

using namespace platformoryta::ipc;

// POSIX 백엔드는 아직 스텁이다 (src/backends/posix/Ipc.cpp). 구현되면 이 분기를 없애고 왕복 시험을 모든 플랫폼에서 돌린다
#if defined(_WIN32)

TEST_CASE("IPC: SharedMemory create, open, write, and read") {
    const std::string shmName = "PlatformorytaTestShm_v020";
    auto writer = SharedMemory::create(shmName, 4096u);
    REQUIRE(writer.has_value());
    CHECK(writer->isOpen());
    CHECK(writer->size() == 4096u);

    const std::string msg = "Hello Platformoryta SharedMemory v0.2.0";
    std::memcpy(writer->bytes().data(), msg.data(), msg.size());

    auto reader = SharedMemory::open(shmName, 4096u);
    REQUIRE(reader.has_value());
    const std::string got(reinterpret_cast<const char*>(reader->bytes().data()), msg.size());
    CHECK(got == msg);
}

TEST_CASE("IPC: NamedPipeServer and NamedPipeClient roundtrip") {
    const std::string pipeName = "PlatformorytaTestPipe_v020";
    auto server = NamedPipeServer::create(pipeName);
    REQUIRE(server.has_value());

    std::promise<void> ready;
    auto readyFuture = ready.get_future();

    std::jthread srvThread([&] {
        ready.set_value();
        if (!server->waitForConnection()) return;
        std::array<std::byte, 64> buf{};
        auto n = server->read(buf);
        if (!n || *n == 0) return;
        const std::string req(reinterpret_cast<const char*>(buf.data()), *n);
        const std::string resp = "PIPE_ACK:" + req;
        (void)server->write({reinterpret_cast<const std::byte*>(resp.data()), resp.size()});
        server->disconnect();
    });

    readyFuture.wait();
    auto client = NamedPipeClient::connect(pipeName, 3000u);
    REQUIRE(client.has_value());

    const std::string payload = "ping-ipc";
    auto sent = client->write({reinterpret_cast<const std::byte*>(payload.data()), payload.size()});
    REQUIRE(sent.has_value());
    CHECK(*sent == payload.size());

    std::array<std::byte, 64> reply{};
    auto got = client->read(reply);
    REQUIRE(got.has_value());
    const std::string replyStr(reinterpret_cast<const char*>(reply.data()), *got);
    CHECK(replyStr == "PIPE_ACK:ping-ipc");
}

#else

TEST_CASE("IPC: POSIX backend reports Unsupported until it is implemented") {
    auto created = SharedMemory::create("PlatformorytaTestShm_v020", 4096u);
    REQUIRE_FALSE(created.has_value());
    CHECK(created.error().code == platformoryta::PlatformErrorCode::Unsupported);
    auto opened = SharedMemory::open("PlatformorytaTestShm_v020", 4096u);
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error().code == platformoryta::PlatformErrorCode::Unsupported);
    auto server = NamedPipeServer::create("PlatformorytaTestPipe_v020");
    REQUIRE_FALSE(server.has_value());
    CHECK(server.error().code == platformoryta::PlatformErrorCode::Unsupported);
    auto client = NamedPipeClient::connect("PlatformorytaTestPipe_v020", 100u);
    REQUIRE_FALSE(client.has_value());
    CHECK(client.error().code == platformoryta::PlatformErrorCode::Unsupported);
}

#endif
