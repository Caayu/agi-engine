#include "agi/renderer/Shader.hpp"
#include "D3D12Internal.hpp"
#include <fstream>
#include <sstream>

namespace agi {

namespace {

bool compileHlslBlob(
    std::string_view source,
    std::string_view debugName,
    std::string_view entryPoint,
    std::string_view targetProfile,
    ComPtr<ID3DBlob>& outBlob) {

    UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    compileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
    compileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

    const std::string entryStr(entryPoint);
    const std::string profileStr(targetProfile);
    const std::string nameStr(debugName);

    ComPtr<ID3DBlob> errorBlob;
    const HRESULT hr = D3DCompile(
        source.data(),
        source.size(),
        nameStr.c_str(),
        nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entryStr.c_str(),
        profileStr.c_str(),
        compileFlags,
        0,
        outBlob.ReleaseAndGetAddressOf(),
        errorBlob.GetAddressOf()
    );

    if (FAILED(hr)) {
        const char* errMsg = errorBlob
            ? static_cast<const char*>(errorBlob->GetBufferPointer())
            : "Unknown HLSL compiler error";
        AGI_LOG_ERROR("D3D12 HLSL compilation failed in '{}' ({}): {}", nameStr, entryStr, errMsg);
        return false;
    }
    return true;
}

} // namespace

Shader::Shader()
    : m_impl(std::make_unique<Impl>()) {}

Shader::~Shader() = default;
Shader::Shader(Shader&&) noexcept = default;
Shader& Shader::operator=(Shader&&) noexcept = default;

bool Shader::compileFromSource(
    GraphicsDevice& /*device*/,
    std::string_view hlslSource,
    std::string_view debugName,
    std::string_view vsEntry,
    std::string_view psEntry,
    bool hasPixelShader) {

    if (!compileHlslBlob(hlslSource, debugName, vsEntry, "vs_5_1", m_impl->vsBlob)) {
        return false;
    }

    m_impl->psBlob.Reset();
    if (hasPixelShader) {
        if (!compileHlslBlob(hlslSource, debugName, psEntry, "ps_5_1", m_impl->psBlob)) {
            return false;
        }
    }

    return true;
}

bool Shader::compileFromFile(
    GraphicsDevice& device,
    const std::filesystem::path& filePath,
    std::string_view vsEntry,
    std::string_view psEntry,
    bool hasPixelShader) {

    std::ifstream file(filePath, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        return false;
    }

    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string source = buffer.str();
    const std::string name   = filePath.filename().string();

    return compileFromSource(device, source, name, vsEntry, psEntry, hasPixelShader);
}

bool Shader::compileComputeFromSource(GraphicsDevice& /*device*/, std::string_view hlslSource,
                                      std::string_view debugName, std::string_view csEntry) {
    return compileHlslBlob(hlslSource, debugName, csEntry, "cs_5_1", m_impl->csBlob);
}

bool Shader::compileComputeFromFile(GraphicsDevice& device, const std::filesystem::path& filePath,
                                    std::string_view csEntry) {
    std::ifstream file(filePath, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return compileComputeFromSource(device, buffer.str(), filePath.filename().string(), csEntry);
}

void Shader::bind(GraphicsDevice& /*device*/) const {
    // In Direct3D 12, shaders are bound via immutable Pipeline State Objects (ID3D12PipelineState).
}

} // namespace agi
