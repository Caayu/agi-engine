#pragma once

#include "agi/core/NonCopyable.hpp"
#include <filesystem>
#include <memory>
#include <string_view>

namespace agi {

class GraphicsDevice;

class Shader final : public NonCopyable {
public:
    Shader();
    ~Shader();

    Shader(Shader&&) noexcept;
    Shader& operator=(Shader&&) noexcept;

    [[nodiscard]] bool compileFromSource(
        GraphicsDevice& device,
        std::string_view hlslSource,
        std::string_view debugName,
        std::string_view vsEntry = "VSMain",
        std::string_view psEntry = "PSMain",
        bool hasPixelShader = true
    );

    [[nodiscard]] bool compileFromFile(
        GraphicsDevice& device,
        const std::filesystem::path& filePath,
        std::string_view vsEntry = "VSMain",
        std::string_view psEntry = "PSMain",
        bool hasPixelShader = true
    );

    // Compute shader (cs_5_1) for kernels such as AGI Motion's skinning.
    [[nodiscard]] bool compileComputeFromSource(GraphicsDevice& device, std::string_view hlslSource,
                                                std::string_view debugName, std::string_view csEntry = "CSMain");
    [[nodiscard]] bool compileComputeFromFile(GraphicsDevice& device, const std::filesystem::path& filePath,
                                              std::string_view csEntry = "CSMain");

    void bind(GraphicsDevice& device) const;

    struct Impl;
    [[nodiscard]] Impl* impl() noexcept { return m_impl.get(); }
    [[nodiscard]] const Impl* impl() const noexcept { return m_impl.get(); }

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace agi
