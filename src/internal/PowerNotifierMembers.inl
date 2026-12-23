// PowerNotifier 의 특수 멤버 정의. unique_ptr<Impl> 소멸에 완전한 Impl 이 필요하므로 각 Backend 의 Power 파일이
// Impl 을 정의한 뒤 이 파일을 include 한다 (namespace platformoryta::power 바깥, 전역 위치에서).

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::power {

PowerNotifier::PowerNotifier(std::unique_ptr<Impl> impl) noexcept : m_impl(std::move(impl)) {}

PowerNotifier::PowerNotifier(PowerNotifier&& other) noexcept : m_impl(std::move(other.m_impl)) {}

PowerNotifier& PowerNotifier::operator=(PowerNotifier&& other) noexcept {
    if (this != &other) {
        if (m_impl) {
            detail::backend::destroyPowerNotifier(m_impl.get());
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

PowerNotifier::~PowerNotifier() {
    if (m_impl) {
        detail::backend::destroyPowerNotifier(m_impl.get());
    }
}

Result<PowerNotifier> PowerNotifier::create(std::function<void(PowerEvent)> callback) {
    if (!callback) {
        return makeError(PlatformErrorCode::InvalidArgument, "callback is empty");
    }
    auto impl = detail::backend::createPowerNotifier(std::move(callback));
    if (!impl) {
        return std::unexpected(std::move(impl).error());
    }
    return PowerNotifier(std::move(*impl));
}

} // namespace platformoryta::power
