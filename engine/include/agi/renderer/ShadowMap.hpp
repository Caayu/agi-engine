#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include <memory>

namespace agi {

class GraphicsDevice;

class ShadowMap final : public NonCopyable {
public:
    ShadowMap();
    ~ShadowMap();

    [[nodiscard]] bool create(GraphicsDevice& device, u32 resolution = 2048);
    void beginPass(GraphicsDevice& device);
    void endPass(GraphicsDevice& device);

    [[nodiscard]] u32 resolution() const noexcept { return m_resolution; }

    struct Impl;
    [[nodiscard]] Impl* impl() noexcept { return m_impl.get(); }
    [[nodiscard]] const Impl* impl() const noexcept { return m_impl.get(); }

private:
    u32                   m_resolution{0};
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
