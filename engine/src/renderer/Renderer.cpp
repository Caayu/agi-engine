#include "agi/renderer/Renderer.hpp"
#include "BuiltinShaders.hpp"
#include "D3D12Internal.hpp"
#include <cmath>
#include <cstring>
#include <new>
#include <span>
#include <type_traits>
#include <vector>

namespace agi {

namespace {

struct alignas(16) PerFrameCBData {
    math::Mat4 viewProj;
    math::Mat4 lightViewProj;
    math::Vec3 cameraPos;          f32 ambientIntensity;
    math::Vec3 dirLightDir;        f32 dirLightIntensity;
    math::Vec3 dirLightColor;      f32 shadowsEnabled;
    math::Vec3 pointLightPos;      f32 pointLightRange;
    math::Vec3 pointLightColor;    f32 pointLightIntensity;
    math::Vec3 skyColor;           f32 fogStart;
    math::Vec3 groundColor;        f32 fogEnd;
    math::Vec3 fogColor;           f32 shadowTexelSize;
};

// b1 layout shared by ShadowDepth and LitForward. Plain floats without default
// initializers: the struct is created directly inside the frame upload arena
// (write-combined memory), where every byte is written once, in ascending
// order, and never read back.
struct alignas(16) PerObjectCBData {
    f32 world[4][4];
    f32 normalMatrix[4][4];
    f32 baseColor[4];
    f32 uvScale[2];
    f32 specularStrength;
    f32 shininess;
};
static_assert(sizeof(PerObjectCBData) == 160u, "must match cbuffer PerObjectCB");
static_assert(std::is_trivially_default_constructible_v<PerObjectCBData>, "placement must not write");
static_assert(sizeof(math::Vec4) == sizeof(f32[4]) && sizeof(math::Vec2) == sizeof(f32[2]));

bool createRootSignature(ID3D12Device* device, ComPtr<ID3D12RootSignature>& outRootSig) {
    // Descriptor ranges for Albedo (t0) and ShadowMap (t1)
    D3D12_DESCRIPTOR_RANGE srvRangeAlbedo{};
    srvRangeAlbedo.RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRangeAlbedo.NumDescriptors                    = 1;
    srvRangeAlbedo.BaseShaderRegister                = 0; // t0
    srvRangeAlbedo.RegisterSpace                     = 0;
    srvRangeAlbedo.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE srvRangeShadow{};
    srvRangeShadow.RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRangeShadow.NumDescriptors                    = 1;
    srvRangeShadow.BaseShaderRegister                = 1; // t1
    srvRangeShadow.RegisterSpace                     = 0;
    srvRangeShadow.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParams[4]{};

    // Slot 0: Root CBV -> PerFrameCB (b0)
    rootParams[0].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[0].Descriptor.ShaderRegister = 0;
    rootParams[0].Descriptor.RegisterSpace  = 0;
    rootParams[0].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;

    // Slot 1: Root CBV -> PerObjectCB (b1)
    rootParams[1].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParams[1].Descriptor.ShaderRegister = 1;
    rootParams[1].Descriptor.RegisterSpace  = 0;
    rootParams[1].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;

    // Slot 2: Descriptor Table -> Albedo SRV (t0)
    rootParams[2].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[2].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[2].DescriptorTable.pDescriptorRanges   = &srvRangeAlbedo;
    rootParams[2].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_PIXEL;

    // Slot 3: Descriptor Table -> ShadowMap SRV (t1)
    rootParams[3].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParams[3].DescriptorTable.NumDescriptorRanges = 1;
    rootParams[3].DescriptorTable.pDescriptorRanges   = &srvRangeShadow;
    rootParams[3].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_PIXEL;

    // Static Samplers (s0: 8x Anisotropic Wrap, s1: PCF Comparison Border White)
    D3D12_STATIC_SAMPLER_DESC staticSamplers[2]{};

    staticSamplers[0].Filter           = D3D12_FILTER_ANISOTROPIC;
    staticSamplers[0].AddressU         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressV         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressW         = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].MipLODBias       = 0.0f;
    staticSamplers[0].MaxAnisotropy    = 8;
    staticSamplers[0].ComparisonFunc   = D3D12_COMPARISON_FUNC_NEVER;
    staticSamplers[0].BorderColor      = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    staticSamplers[0].MinLOD           = 0.0f;
    staticSamplers[0].MaxLOD           = D3D12_FLOAT32_MAX;
    staticSamplers[0].ShaderRegister   = 0; // s0
    staticSamplers[0].RegisterSpace    = 0;
    staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    staticSamplers[1].Filter           = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    staticSamplers[1].AddressU         = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    staticSamplers[1].AddressV         = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    staticSamplers[1].AddressW         = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    staticSamplers[1].MipLODBias       = 0.0f;
    staticSamplers[1].MaxAnisotropy    = 1;
    staticSamplers[1].ComparisonFunc   = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    staticSamplers[1].BorderColor      = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    staticSamplers[1].MinLOD           = 0.0f;
    staticSamplers[1].MaxLOD           = D3D12_FLOAT32_MAX;
    staticSamplers[1].ShaderRegister   = 1; // s1
    staticSamplers[1].RegisterSpace    = 0;
    staticSamplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSigDesc{};
    rootSigDesc.NumParameters     = static_cast<UINT>(std::size(rootParams));
    rootSigDesc.pParameters       = rootParams;
    rootSigDesc.NumStaticSamplers = static_cast<UINT>(std::size(staticSamplers));
    rootSigDesc.pStaticSamplers   = staticSamplers;
    rootSigDesc.Flags             = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serializedBlob;
    ComPtr<ID3DBlob> errorBlob;
    HRESULT hr = D3D12SerializeRootSignature(
        &rootSigDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        serializedBlob.GetAddressOf(),
        errorBlob.GetAddressOf()
    );
    if (FAILED(hr)) {
        const char* err = errorBlob
            ? static_cast<const char*>(errorBlob->GetBufferPointer())
            : "Unknown RootSignature error";
        AGI_LOG_ERROR("D3D12SerializeRootSignature failed: {}", err);
        return false;
    }

    hr = device->CreateRootSignature(
        0,
        serializedBlob->GetBufferPointer(),
        serializedBlob->GetBufferSize(),
        IID_PPV_ARGS(outRootSig.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        AGI_LOG_ERROR("CreateRootSignature failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    return true;
}

D3D12_GRAPHICS_PIPELINE_STATE_DESC makeBasePsoDesc(
    ID3D12RootSignature* rootSig,
    const D3D12_INPUT_ELEMENT_DESC* inputElements,
    UINT inputElementCount) {

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature        = rootSig;
    pso.InputLayout           = {inputElements, inputElementCount};
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.SampleMask            = UINT_MAX;
    pso.SampleDesc.Count      = 1;

    // Default Opaque Blend State
    pso.BlendState.AlphaToCoverageEnable  = FALSE;
    pso.BlendState.IndependentBlendEnable = FALSE;
    pso.BlendState.RenderTarget[0].BlendEnable           = FALSE;
    pso.BlendState.RenderTarget[0].LogicOpEnable         = FALSE;
    pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    // Default Solid Clockwise Back-Face Culling Rasterizer State
    pso.RasterizerState.FillMode              = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode              = D3D12_CULL_MODE_BACK;
    pso.RasterizerState.FrontCounterClockwise = FALSE;
    pso.RasterizerState.DepthBias             = D3D12_DEFAULT_DEPTH_BIAS;
    pso.RasterizerState.DepthBiasClamp        = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    pso.RasterizerState.SlopeScaledDepthBias  = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    pso.RasterizerState.DepthClipEnable       = TRUE;

    // Default Depth Test State
    pso.DepthStencilState.DepthEnable    = TRUE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pso.DepthStencilState.DepthFunc      = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pso.DepthStencilState.StencilEnable  = FALSE;

    return pso;
}

[[nodiscard]] math::Vec4 normalizePlane(const math::Vec4& p) noexcept {
    const f32 len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    if (len <= 1.0e-8f) {
        return p;
    }
    const f32 inv = 1.0f / len;
    return {p.x * inv, p.y * inv, p.z * inv, p.w * inv};
}

[[nodiscard]] AABB computeEntityWorldAabb(const AABB& localBounds, const Transform& t) noexcept {
    const math::Vec3 localCenter = (localBounds.min + localBounds.max) * 0.5f;
    const math::Vec3 localHalf   = (localBounds.max - localBounds.min) * 0.5f;
    const math::Vec3 scaledCenter{
        localCenter.x * t.scale.x,
        localCenter.y * t.scale.y,
        localCenter.z * t.scale.z
    };
    const math::Vec3 scaledHalf{
        std::fabs(localHalf.x * t.scale.x),
        std::fabs(localHalf.y * t.scale.y),
        std::fabs(localHalf.z * t.scale.z)
    };
    const math::Vec3 worldCenter = t.position + t.rotation.rotate(scaledCenter);
    return Collider::makeBox(scaledHalf).computeWorldAABB(worldCenter, t.rotation);
}

bool createSkinningRootSignature(ID3D12Device* device, ComPtr<ID3D12RootSignature>& out) {
    // b0: vertex and joint counts; t0 bind vertices, t1 influences, t2 palette
    // (raw root SRVs); u0 deformed vertices (raw root UAV). No descriptor heap
    // entry is used: nothing to allocate, nothing to recycle per frame.
    D3D12_ROOT_PARAMETER params[5]{};
    params[0].ParameterType            = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.Num32BitValues = 2;
    params[0].ShaderVisibility         = D3D12_SHADER_VISIBILITY_ALL;
    for (UINT i = 0; i < 3; ++i) {
        params[1 + i].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[1 + i].Descriptor.ShaderRegister = i;
        params[1 + i].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;
    }
    params[4].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[4].Descriptor.ShaderRegister = 0;
    params[4].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = static_cast<UINT>(std::size(params));
    desc.pParameters   = params;
    ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), error.GetAddressOf()))) {
        AGI_LOG_ERROR("Skinning root signature: {}", error ? static_cast<const char*>(error->GetBufferPointer()) : "?");
        return false;
    }
    return SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                 IID_PPV_ARGS(out.ReleaseAndGetAddressOf())));
}

[[nodiscard]] bool finitePalette(std::span<const math::Affine3x4> palette) noexcept {
    for (const math::Affine3x4& m : palette)
        for (const auto& row : m.m)
            for (const f32 v : row)
                if (!std::isfinite(v)) return false;
    return true;
}

} // namespace

math::Mat4 computeDirectionalShadowViewProj(
    const DirectionalLight& light, const math::Vec3& focusPoint, u32 shadowMapResolution) noexcept {
    // The axes of the light depend on its direction only (lookAtLH's rule).
    const math::Vec3 forward = light.direction.normalized();
    const math::Vec3 upRef   = (std::fabs(forward.y) > 0.98f) ? math::Vec3::unitZ() : math::Vec3::up();
    const math::Vec3 right   = math::Vec3::cross(upRef, forward).normalized();
    const math::Vec3 up      = math::Vec3::cross(forward, right);

    // The centre of the map follows the focus point in steps of one texel.
    // Following it exactly slides every shadow edge across the texel grid by
    // a fraction of a texel per frame while the focus moves (the player
    // walking): the edges crawl. In whole texels, a point of the world always
    // lands on the same place inside its texel.
    const f32 texel = (shadowMapResolution > 0u && light.shadowOrthoSize > 0.0f)
        ? light.shadowOrthoSize / static_cast<f32>(shadowMapResolution)
        : 0.0f;
    auto snapped = [texel](f32 value) noexcept {
        return (texel > 0.0f) ? std::floor(value / texel + 0.5f) * texel : value;
    };
    const f32 focusRight   = snapped(math::Vec3::dot(focusPoint, right));
    const f32 focusUp      = snapped(math::Vec3::dot(focusPoint, up));
    const f32 focusForward = snapped(math::Vec3::dot(focusPoint, forward));

    // View matrix of an eye at focus - forward * shadowDistance, written from
    // the snapped coordinates so no rounding of the eye position comes back in.
    math::Mat4 view = math::Mat4::identity();
    view.m[0][0] = right.x;   view.m[0][1] = right.y;   view.m[0][2] = right.z;   view.m[0][3] = -focusRight;
    view.m[1][0] = up.x;      view.m[1][1] = up.y;      view.m[1][2] = up.z;      view.m[1][3] = -focusUp;
    view.m[2][0] = forward.x; view.m[2][1] = forward.y; view.m[2][2] = forward.z; view.m[2][3] = light.shadowDistance - focusForward;

    const math::Mat4 proj = math::Mat4::orthographicLH(
        light.shadowOrthoSize,
        light.shadowOrthoSize,
        1.0f,
        light.shadowDistance * 2.2f
    );
    return proj * view;
}

Frustum Frustum::fromViewProj(const math::Mat4& vp) noexcept {
    const math::Vec4 r0{vp.m[0][0], vp.m[0][1], vp.m[0][2], vp.m[0][3]};
    const math::Vec4 r1{vp.m[1][0], vp.m[1][1], vp.m[1][2], vp.m[1][3]};
    const math::Vec4 r2{vp.m[2][0], vp.m[2][1], vp.m[2][2], vp.m[2][3]};
    const math::Vec4 r3{vp.m[3][0], vp.m[3][1], vp.m[3][2], vp.m[3][3]};

    Frustum f{};
    f.planes[0] = normalizePlane(r3 + r0); // Left
    f.planes[1] = normalizePlane(r3 - r0); // Right
    f.planes[2] = normalizePlane(r3 + r1); // Bottom
    f.planes[3] = normalizePlane(r3 - r1); // Top
    f.planes[4] = normalizePlane(r2);      // Near (D3D z >= 0)
    f.planes[5] = normalizePlane(r3 - r2); // Far  (D3D z <= w)
    return f;
}

bool Frustum::intersectsAabb(const AABB& box) const noexcept {
    for (const math::Vec4& plane : planes) {
        const f32 px = (plane.x >= 0.0f) ? box.max.x : box.min.x;
        const f32 py = (plane.y >= 0.0f) ? box.max.y : box.min.y;
        const f32 pz = (plane.z >= 0.0f) ? box.max.z : box.min.z;
        if (plane.x * px + plane.y * py + plane.z * pz + plane.w < 0.0f) {
            return false;
        }
    }
    return true;
}

struct Renderer::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    Shader                              litShader;
    Shader                              shadowShader;
    Shader                              litCutoutShader;    // PSMainCutout
    Shader                              shadowCutoutShader; // VSMain + PSCutout
    ShadowMap                           shadowMap;
    std::shared_ptr<Texture2D>          whiteTexture;
    // CPU-side per-frame scratch: GPU virtual address of each entity's
    // PerObjectCB in the current frame arena (0 = not drawn). Rebuilt every
    // renderScene(); never read across frames, so it cannot outlive the arena.
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> objectCb;
    std::vector<u8>                        passMask; // bit 0: forward visible, bit 1: shadow visible
    ComPtr<ID3D12RootSignature>         rootSignature;
    ComPtr<ID3D12PipelineState>         shadowPso;
    ComPtr<ID3D12PipelineState>         litPso;
    // Cut-out materials (Material::alphaCutout): two-sided, alpha-tested.
    ComPtr<ID3D12PipelineState>         shadowCutoutPso;
    ComPtr<ID3D12PipelineState>         litCutoutPso;
    // AGI Motion: GPU skinning kernel (optional: without it only the CPU path draws).
    Shader                              skinShader;
    ComPtr<ID3D12RootSignature>         skinRootSignature;
    ComPtr<ID3D12PipelineState>         skinPso;
    // Per-frame CPU scratch for skinned draws; capacity is kept, contents are
    // rebuilt every renderScene() and never read across frames.
    struct SkinnedEntry {
        bool                     active{false};
        u8                       mask{0};
        u32                      firstCb{0};
        D3D12_VERTEX_BUFFER_VIEW vb{};
    };
    struct SkinDispatch {
        SkinnedMeshInstance::Impl* instance{nullptr};
        const SkinnedMesh*         mesh{nullptr};
        D3D12_GPU_VIRTUAL_ADDRESS  palette{0};
    };
    std::vector<SkinnedEntry>              skinnedEntries;
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> skinnedCb;
    std::vector<SkinDispatch>              skinDispatches;
    std::vector<D3D12_RESOURCE_BARRIER>    skinBarriers;

    ~Impl() {
        if (auto dev = ownerDevice.lock()) {
            auto retireCom = [&](auto& comPtr) {
                if (comPtr) {
                    ComPtr<IUnknown> unk;
                    comPtr.As(&unk);
                    comPtr.Reset();
                    dev->deferObject(std::move(unk));
                }
            };
            retireCom(shadowPso);
            retireCom(litPso);
            retireCom(shadowCutoutPso);
            retireCom(litCutoutPso);
            retireCom(rootSignature);
            retireCom(skinPso);
            retireCom(skinRootSignature);
        }
    }
};

Renderer::Renderer()
    : m_impl(std::make_unique<Impl>()) {}

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::initialize(GraphicsDevice& device, const std::filesystem::path& shaderDirectory) {
    if (!device.impl() || !device.impl()->ready()) {
        return false;
    }
    m_impl = std::make_unique<Impl>();
    m_impl->ownerDevice     = device.sharedImpl();
    m_impl->ownerGeneration = device.impl()->generation;
    ID3D12Device* d3dDevice = device.impl()->device.Get();

    // 1. Compile ShadowDepth & LitForward HLSL shaders (SM 5.1)
    bool shadowOk = false;
    if (!shaderDirectory.empty()) {
        shadowOk = m_impl->shadowShader.compileFromFile(
            device, shaderDirectory / "ShadowDepth.hlsl", "VSMain", "", false);
    }
    if (!shadowOk) {
        shadowOk = m_impl->shadowShader.compileFromSource(
            device, shaders::kShadowDepthHlsl, "ShadowDepth.hlsl (embedded)", "VSMain", "", false);
    }
    if (!shadowOk) {
        return false;
    }

    bool litOk = false;
    if (!shaderDirectory.empty()) {
        litOk = m_impl->litShader.compileFromFile(
            device, shaderDirectory / "LitForward.hlsl", "VSMain", "PSMain", true);
    }
    if (!litOk) {
        litOk = m_impl->litShader.compileFromSource(
            device, shaders::kLitForwardHlsl, "LitForward.hlsl (embedded)", "VSMain", "PSMain", true);
    }
    if (!litOk) {
        return false;
    }

    // Cut-out variants: the same files, other entry points.
    bool cutoutOk = false;
    if (!shaderDirectory.empty()) {
        cutoutOk = m_impl->litCutoutShader.compileFromFile(
                       device, shaderDirectory / "LitForward.hlsl", "VSMain", "PSMainCutout", true) &&
                   m_impl->shadowCutoutShader.compileFromFile(
                       device, shaderDirectory / "ShadowDepth.hlsl", "VSMain", "PSCutout", true);
    }
    if (!cutoutOk) {
        cutoutOk = m_impl->litCutoutShader.compileFromSource(
                       device, shaders::kLitForwardHlsl, "LitForward.hlsl (embedded)", "VSMain", "PSMainCutout", true) &&
                   m_impl->shadowCutoutShader.compileFromSource(
                       device, shaders::kShadowDepthHlsl, "ShadowDepth.hlsl (embedded)", "VSMain", "PSCutout", true);
    }
    if (!cutoutOk) {
        return false;
    }

    // 2. Build Unified D3D12 Root Signature
    if (!createRootSignature(d3dDevice, m_impl->rootSignature)) {
        return false;
    }

    // 3. Build Immutable Pipeline State Objects (PSOs)
    constexpr D3D12_INPUT_ELEMENT_DESC inputLayoutDesc[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };

    // Shadow Depth-Only PSO
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC shadowPsoDesc = makeBasePsoDesc(
            m_impl->rootSignature.Get(),
            inputLayoutDesc,
            static_cast<UINT>(std::size(inputLayoutDesc))
        );
        ID3DBlob* shadowVs = m_impl->shadowShader.impl()->vsBlob.Get();
        shadowPsoDesc.VS   = {shadowVs->GetBufferPointer(), shadowVs->GetBufferSize()};
        shadowPsoDesc.PS   = {nullptr, 0};
        shadowPsoDesc.NumRenderTargets = 0;
        shadowPsoDesc.DSVFormat        = DXGI_FORMAT_D32_FLOAT;

        // The caster side of the bias. The slope term covers the 3x3 PCF
        // kernel of the lit shader (it reads up to two texels away from the
        // texel a surface was drawn into); the receiver side is a normal
        // offset in world units (computeShadowFactor).
        shadowPsoDesc.RasterizerState.DepthBias            = 1200;
        shadowPsoDesc.RasterizerState.SlopeScaledDepthBias = 2.0f;
        shadowPsoDesc.RasterizerState.DepthBiasClamp       = 0.01f;

        const HRESULT hr = d3dDevice->CreateGraphicsPipelineState(
            &shadowPsoDesc, IID_PPV_ARGS(m_impl->shadowPso.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) {
            AGI_LOG_ERROR("Failed to create D3D12 Shadow PSO (0x{:08X}).", static_cast<u32>(hr));
            return false;
        }

        ID3DBlob* cutVs = m_impl->shadowCutoutShader.impl()->vsBlob.Get();
        ID3DBlob* cutPs = m_impl->shadowCutoutShader.impl()->psBlob.Get();
        shadowPsoDesc.VS                       = {cutVs->GetBufferPointer(), cutVs->GetBufferSize()};
        shadowPsoDesc.PS                       = {cutPs->GetBufferPointer(), cutPs->GetBufferSize()};
        shadowPsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        const HRESULT hrCut = d3dDevice->CreateGraphicsPipelineState(
            &shadowPsoDesc, IID_PPV_ARGS(m_impl->shadowCutoutPso.ReleaseAndGetAddressOf()));
        if (FAILED(hrCut)) {
            AGI_LOG_ERROR("Failed to create D3D12 cut-out Shadow PSO (0x{:08X}).", static_cast<u32>(hrCut));
            return false;
        }
    }

    // Main Forward Lit PSO
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC litPsoDesc = makeBasePsoDesc(
            m_impl->rootSignature.Get(),
            inputLayoutDesc,
            static_cast<UINT>(std::size(inputLayoutDesc))
        );
        ID3DBlob* litVs = m_impl->litShader.impl()->vsBlob.Get();
        ID3DBlob* litPs = m_impl->litShader.impl()->psBlob.Get();
        litPsoDesc.VS   = {litVs->GetBufferPointer(), litVs->GetBufferSize()};
        litPsoDesc.PS   = {litPs->GetBufferPointer(), litPs->GetBufferSize()};
        litPsoDesc.NumRenderTargets = 1;
        litPsoDesc.RTVFormats[0]    = DXGI_FORMAT_R8G8B8A8_UNORM;
        litPsoDesc.DSVFormat        = DXGI_FORMAT_D32_FLOAT;

        const HRESULT hr = d3dDevice->CreateGraphicsPipelineState(
            &litPsoDesc, IID_PPV_ARGS(m_impl->litPso.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) {
            AGI_LOG_ERROR("Failed to create D3D12 LitForward PSO (0x{:08X}).", static_cast<u32>(hr));
            return false;
        }

        ID3DBlob* cutPs = m_impl->litCutoutShader.impl()->psBlob.Get();
        litPsoDesc.PS                       = {cutPs->GetBufferPointer(), cutPs->GetBufferSize()};
        litPsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        const HRESULT hrCut = d3dDevice->CreateGraphicsPipelineState(
            &litPsoDesc, IID_PPV_ARGS(m_impl->litCutoutPso.ReleaseAndGetAddressOf()));
        if (FAILED(hrCut)) {
            AGI_LOG_ERROR("Failed to create D3D12 cut-out LitForward PSO (0x{:08X}).", static_cast<u32>(hrCut));
            return false;
        }
    }

    // 4. Create 2048x2048 Shadow Map & Fallback White Texture
    if (!m_impl->shadowMap.create(device, 2048)) {
        return false;
    }

    // 5. AGI Motion GPU skinning (compute). A failure leaves the CPU path.
    {
        bool csOk = !shaderDirectory.empty() &&
            m_impl->skinShader.compileComputeFromFile(device, shaderDirectory / "Skinning.hlsl", "CSMain");
        if (!csOk) {
            csOk = m_impl->skinShader.compileComputeFromSource(
                device, shaders::kSkinningHlsl, "Skinning.hlsl (embedded)", "CSMain");
        }
        if (csOk && createSkinningRootSignature(d3dDevice, m_impl->skinRootSignature)) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC cs{};
            cs.pRootSignature = m_impl->skinRootSignature.Get();
            ID3DBlob* blob    = m_impl->skinShader.impl()->csBlob.Get();
            cs.CS             = {blob->GetBufferPointer(), blob->GetBufferSize()};
            if (FAILED(d3dDevice->CreateComputePipelineState(&cs, IID_PPV_ARGS(m_impl->skinPso.ReleaseAndGetAddressOf())))) {
                m_impl->skinPso.Reset();
            }
        }
        if (!m_impl->skinPso) {
            AGI_LOG_WARN("GPU skinning unavailable: skinned characters use the CPU path.");
        }
    }

    m_impl->whiteTexture = Texture2D::createWhite(device);
    return (m_impl->whiteTexture != nullptr);
}

bool Renderer::gpuSkinningAvailable() const noexcept {
    return m_impl && m_impl->skinPso != nullptr;
}

void Renderer::shutdown() {
    m_impl = std::make_unique<Impl>();
}

void Renderer::renderScene(GraphicsDevice& device, const Scene& scene, const math::Vec3& shadowFocusPoint,
                           std::span<const SkinnedDraw> skinned) {
    m_stats = RenderStats{};
    GraphicsDevice::Impl* devImpl      = device.impl();
    if (!devImpl || !devImpl->ready() || !devImpl->isFrameOpen || m_impl->ownerGeneration != devImpl->generation) return;
    ID3D12GraphicsCommandList* cmdList = devImpl->commandList.Get();
    FrameUploadArena& arena            = devImpl->uploadArenas[devImpl->frameIndex];
    const u32 geometryBindsBefore      = devImpl->frameGeometry.geometryBinds;

    const DirectionalLight& dirLight = scene.directionalLight();
    const PointLight& ptLight        = scene.pointLight();
    const EnvironmentSettings& env   = scene.environment();
    const Camera& camera             = scene.camera();

    const math::Mat4 viewProj      = camera.viewProjectionMatrix();
    const math::Mat4 lightViewProj =
        computeDirectionalShadowViewProj(dirLight, shadowFocusPoint, m_impl->shadowMap.resolution());
    const Frustum viewFrustum      = m_frustumCullingEnabled ? Frustum::fromViewProj(viewProj) : Frustum{};
    const Frustum lightFrustum     = (m_frustumCullingEnabled && dirLight.castsShadows)
        ? Frustum::fromViewProj(lightViewProj)
        : Frustum{};

    {
        AGI_PROFILE_SCOPE(ProfileZoneId::RenderPrep);

        PerFrameCBData frameData{};
        frameData.viewProj            = viewProj;
        frameData.lightViewProj       = lightViewProj;
        frameData.cameraPos           = camera.position();
        frameData.ambientIntensity    = env.ambientIntensity;
        frameData.dirLightDir         = dirLight.direction.normalized();
        frameData.dirLightIntensity   = dirLight.intensity;
        frameData.dirLightColor       = dirLight.color;
        frameData.shadowsEnabled      = dirLight.castsShadows ? 1.0f : 0.0f;
        frameData.pointLightPos       = ptLight.position;
        frameData.pointLightRange     = ptLight.range;
        frameData.pointLightColor     = ptLight.color;
        frameData.pointLightIntensity = ptLight.enabled ? ptLight.intensity : 0.0f;
        frameData.skyColor            = env.skyColor;
        frameData.fogStart            = env.fogStart;
        frameData.groundColor         = env.groundColor;
        frameData.fogEnd              = env.fogEnd;
        frameData.fogColor            = env.fogColor;
        frameData.shadowTexelSize     = 1.0f / static_cast<f32>(m_impl->shadowMap.resolution());

        const FrameUploadAllocation frameCbAlloc = arena.allocateConstant(frameData);
        if (!frameCbAlloc.isValid()) {
            for (const Entity& entity : scene.entities()) {
                if (!entity.visible || !entity.mesh) {
                    continue;
                }
                ++m_stats.droppedDraws;
                if (dirLight.castsShadows && entity.castsShadow) {
                    ++m_stats.droppedDraws;
                }
            }
            return;
        }

        ID3D12DescriptorHeap* heaps[] = {devImpl->srvHeap.Get()};
        cmdList->SetDescriptorHeaps(1, heaps);
        cmdList->SetGraphicsRootSignature(m_impl->rootSignature.Get());
        cmdList->SetGraphicsRootConstantBufferView(0, frameCbAlloc.gpuAddress);
    }

    // -------------------------------------------------------------------------
    // Per-object constants, built once per frame and shared by every pass
    // (v0.3, ADR 0005). Shadow and forward shaders declare the same b1 layout.
    // The upload allocation lives in this frame's arena, which is recycled only
    // after this frame slot's fence completes, so both passes of the same
    // command list may reference it. m_impl->objectCb is CPU-only scratch
    // (GPU virtual addresses), rebuilt every frame and never read across frames.
    // -------------------------------------------------------------------------
    const std::span<const Entity> entities = scene.entities();
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS>& objectCb = m_impl->objectCb;
    std::vector<u8>& passMask                        = m_impl->passMask;
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::RenderPrep);
        objectCb.resize(entities.size()); // capacity reused after the first frame
        passMask.resize(entities.size());
        for (usize i = 0; i < entities.size(); ++i) {
            const Entity& entity = entities[i];
            objectCb[i] = 0;
            passMask[i] = 0;
            if (!entity.visible || !entity.mesh) {
                continue;
            }

            u8 mask = 0x3u; // bit 0: forward, bit 1: shadow
            if (m_frustumCullingEnabled) {
                const AABB worldBox = computeEntityWorldAabb(entity.mesh->localBounds(), entity.transform);
                const bool inView   = viewFrustum.intersectsAabb(worldBox);
                const bool inShadow = dirLight.castsShadows && entity.castsShadow && lightFrustum.intersectsAabb(worldBox);
                if (!inView) {
                    ++m_stats.culledDraws;
                }
                mask = (inView ? 0x1u : 0x0u) | (inShadow ? 0x2u : 0x0u);
                if (mask == 0u) {
                    continue;
                }
            }
            passMask[i] = mask;

            const FrameUploadAllocation objCbAlloc = arena.allocate(sizeof(PerObjectCBData));
            if (!objCbAlloc.isValid()) {
                // Same accounting as v0.2: one dropped draw per pass it would join.
                if ((mask & 0x1u) != 0u) {
                    ++m_stats.droppedDraws;
                }
                if (dirLight.castsShadows && entity.castsShadow && (mask & 0x2u) != 0u) {
                    ++m_stats.droppedDraws;
                }
                continue;
            }
            // Built in place: no stack copy and no memcpy into the arena.
            PerObjectCBData* objData = new (objCbAlloc.cpuPtr) PerObjectCBData;
            entity.transform.worldAndNormalMatrices(objData->world, objData->normalMatrix);
            std::memcpy(objData->baseColor, &entity.material.baseColor, sizeof(objData->baseColor));
            std::memcpy(objData->uvScale, &entity.material.uvScale, sizeof(objData->uvScale));
            objData->specularStrength = entity.material.specularStrength;
            objData->shininess        = entity.material.shininess;
            ++m_stats.transformBuilds;
            ++m_stats.objectConstantUploads;
            m_stats.objectConstantBytes += objCbAlloc.alignedBytes;
            objectCb[i] = objCbAlloc.gpuAddress;
        }
    }

    // -------------------------------------------------------------------------
    // AGI Motion: skinned characters. Culled before any deformation; then one
    // per-object CB per submesh (shared by both passes, like the entities'),
    // and the deformed vertices: the CPU reference writes them into this
    // frame's arena, the GPU path dispatches the kernel into the character's
    // own buffer. Both passes then draw the very same vertices.
    // -------------------------------------------------------------------------
    std::vector<Impl::SkinnedEntry>& skinEntries = m_impl->skinnedEntries;
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS>& skinCb = m_impl->skinnedCb;
    std::vector<Impl::SkinDispatch>& dispatches = m_impl->skinDispatches;
    skinEntries.assign(skinned.size(), Impl::SkinnedEntry{});
    skinCb.clear();
    dispatches.clear();
    if (!skinned.empty()) {
        AGI_PROFILE_SCOPE(ProfileZoneId::Skinning);
        for (usize k = 0; k < skinned.size(); ++k) {
            const SkinnedDraw& d = skinned[k];
            if (!d.visible || !d.mesh) {
                continue;
            }
            const SkinnedMesh& mesh = *d.mesh;
            const SkinnedMesh::Impl* meshImpl = mesh.impl();
            const usize subCount = mesh.submeshes().size();
            bool consistent = meshImpl && meshImpl->indexBuffer && meshImpl->ownerGeneration == devImpl->generation &&
                              d.palette.size() == mesh.jointCount() &&
                              (d.materials.empty() || d.materials.size() == subCount) && finitePalette(d.palette);
            if (d.path == SkinningPath::Cpu) {
                consistent = consistent && d.cpuBindVertices.size() == mesh.vertexCount() &&
                             d.cpuInfluences.size() == mesh.vertexCount();
            } else {
                const SkinnedMeshInstance::Impl* inst = d.instance ? d.instance->impl() : nullptr;
                consistent = consistent && m_impl->skinPso && inst && inst->output && inst->createdFor == meshImpl &&
                             inst->ownerGeneration == devImpl->generation;
            }
            if (!consistent) {
                ++m_stats.skinnedRejected;
                continue;
            }

            const bool shadowWanted = dirLight.castsShadows && d.castsShadow;
            u8 mask = shadowWanted ? 0x3u : 0x1u;
            if (m_frustumCullingEnabled) {
                const AABB worldBox = computeEntityWorldAabb(d.modelBounds, d.transform);
                const bool inView   = viewFrustum.intersectsAabb(worldBox);
                const bool inShadow = shadowWanted && lightFrustum.intersectsAabb(worldBox);
                mask = (inView ? 0x1u : 0x0u) | (inShadow ? 0x2u : 0x0u);
                if (mask == 0u) {
                    ++m_stats.skinnedCulled; // not visible, casts nothing visible: not even deformed
                    continue;
                }
            }

            Impl::SkinnedEntry& e = skinEntries[k];
            e.firstCb = static_cast<u32>(skinCb.size());
            bool cbOk = true;
            for (usize s = 0; s < subCount; ++s) {
                const FrameUploadAllocation cb = arena.allocate(sizeof(PerObjectCBData));
                if (!cb.isValid()) {
                    cbOk = false;
                    break;
                }
                const Material& material = d.materials.empty() ? Material{} : d.materials[s];
                PerObjectCBData* data = new (cb.cpuPtr) PerObjectCBData;
                d.transform.worldAndNormalMatrices(data->world, data->normalMatrix);
                std::memcpy(data->baseColor, &material.baseColor, sizeof(data->baseColor));
                std::memcpy(data->uvScale, &material.uvScale, sizeof(data->uvScale));
                data->specularStrength = material.specularStrength;
                data->shininess        = material.shininess;
                ++m_stats.objectConstantUploads;
                m_stats.objectConstantBytes += cb.alignedBytes;
                skinCb.push_back(cb.gpuAddress);
            }
            if (!cbOk) {
                skinCb.resize(e.firstCb);
                ++m_stats.droppedDraws;
                continue;
            }

            if (d.path == SkinningPath::Cpu) {
                const usize bytes = static_cast<usize>(mesh.vertexCount()) * sizeof(Vertex);
                const FrameUploadAllocation vb = arena.allocate(bytes, 16u);
                if (!vb.isValid()) {
                    skinCb.resize(e.firstCb);
                    ++m_stats.droppedDraws;
                    continue;
                }
                Vertex* out = static_cast<Vertex*>(vb.cpuPtr);
                for (usize v = 0; v < d.cpuBindVertices.size(); ++v) {
                    Vertex deformed = d.cpuBindVertices[v];
                    motion::skinVertex(deformed.position, deformed.normal, d.cpuInfluences[v], d.palette,
                                       deformed.position, deformed.normal);
                    std::memcpy(out + v, &deformed, sizeof(Vertex)); // one sequential write (WC memory)
                }
                e.vb = {vb.gpuAddress, static_cast<UINT>(bytes), sizeof(Vertex)};
                m_stats.skinnedVerticesCpu += mesh.vertexCount();
                m_stats.skinningUploadBytes += vb.alignedBytes;
            } else {
                const FrameUploadAllocation pal = arena.allocate(d.palette.size_bytes(), 256u);
                if (!pal.isValid()) {
                    skinCb.resize(e.firstCb);
                    ++m_stats.droppedDraws;
                    continue;
                }
                std::memcpy(pal.cpuPtr, d.palette.data(), d.palette.size_bytes());
                dispatches.push_back({d.instance->impl(), &mesh, pal.gpuAddress});
                e.vb = d.instance->impl()->vbView;
                m_stats.skinnedVerticesGpu += mesh.vertexCount();
                m_stats.skinningUploadBytes += pal.alignedBytes;
            }
            e.mask   = mask;
            e.active = true;
            ++m_stats.skinnedDraws;
        }
    }

    if (!dispatches.empty()) {
        AGI_PROFILE_SCOPE(ProfileZoneId::Skinning);
        devImpl->beginGpuPass(GpuPassId::SkinningPass);
        std::vector<D3D12_RESOURCE_BARRIER>& barriers = m_impl->skinBarriers;
        barriers.clear();
        for (const Impl::SkinDispatch& sd : dispatches) {
            if (sd.instance->state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
                barriers.push_back(makeTransitionBarrier(sd.instance->output.Get(), sd.instance->state,
                                                         D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
                sd.instance->state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            }
        }
        if (!barriers.empty()) {
            cmdList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
        }
        cmdList->SetComputeRootSignature(m_impl->skinRootSignature.Get());
        cmdList->SetPipelineState(m_impl->skinPso.Get());
        for (const Impl::SkinDispatch& sd : dispatches) {
            const SkinnedMesh::Impl* mi = sd.mesh->impl();
            const UINT constants[2] = {sd.mesh->vertexCount(), sd.mesh->jointCount()};
            cmdList->SetComputeRoot32BitConstants(0, 2, constants, 0);
            cmdList->SetComputeRootShaderResourceView(1, mi->bindVertices->GetGPUVirtualAddress());
            cmdList->SetComputeRootShaderResourceView(2, mi->influences->GetGPUVirtualAddress());
            cmdList->SetComputeRootShaderResourceView(3, sd.palette);
            cmdList->SetComputeRootUnorderedAccessView(4, sd.instance->output->GetGPUVirtualAddress());
            cmdList->Dispatch((sd.mesh->vertexCount() + 63u) / 64u, 1, 1);
            ++m_stats.skinningDispatches;
        }
        barriers.clear();
        for (const Impl::SkinDispatch& sd : dispatches) {
            if (sd.instance->state != D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER) {
                barriers.push_back(makeTransitionBarrier(sd.instance->output.Get(), sd.instance->state,
                                                         D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER));
                sd.instance->state = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
            }
        }
        if (!barriers.empty()) {
            cmdList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
        }
        devImpl->endGpuPass(GpuPassId::SkinningPass);
    }

    // Draws every submesh of the active skinned entries for one pass, with the
    // pass's own rule for cut-out materials (alpha-tested, two-sided; in the
    // shadow pass they need their texture too).
    auto drawSkinned = [&](u8 passBit, bool forward, u64* boundAlbedo, bool* cutoutBound) {
        for (usize k = 0; k < skinned.size(); ++k) {
            const Impl::SkinnedEntry& e = skinEntries[k];
            if (!e.active || (e.mask & passBit) == 0u) {
                continue;
            }
            const SkinnedDraw& d = skinned[k];
            const auto ranges = d.mesh->submeshes();
            for (usize s = 0; s < ranges.size(); ++s) {
                cmdList->SetGraphicsRootConstantBufferView(1, skinCb[e.firstCb + s]);
                const Material* material = d.materials.empty() ? nullptr : &d.materials[s];
                const bool cutout = material && material->alphaCutout;
                if (cutout != *cutoutBound) {
                    *cutoutBound = cutout;
                    cmdList->SetPipelineState(forward ? (cutout ? m_impl->litCutoutPso.Get() : m_impl->litPso.Get())
                                                      : (cutout ? m_impl->shadowCutoutPso.Get() : m_impl->shadowPso.Get()));
                }
                if (forward || cutout) {
                    const Texture2D* tex = (material && material->albedoTexture &&
                                            material->albedoTexture->impl()->srvHandle.isValid() &&
                                            material->albedoTexture->impl()->ownerGeneration == devImpl->generation)
                        ? material->albedoTexture.get()
                        : m_impl->whiteTexture.get();
                    const D3D12_GPU_DESCRIPTOR_HANDLE albedo = tex->impl()->srvHandle.gpu;
                    if (albedo.ptr != *boundAlbedo) {
                        cmdList->SetGraphicsRootDescriptorTable(2, albedo);
                        *boundAlbedo = albedo.ptr;
                        ++m_stats.textureBinds;
                    }
                }
                devImpl->bindTriangleGeometry(e.vb, d.mesh->impl()->ibView);
                cmdList->DrawIndexedInstanced(ranges[s].indexCount, 1, ranges[s].firstIndex, 0, 0);
                if (forward) {
                    ++m_stats.drawCalls;
                    m_stats.trianglesSubmitted += ranges[s].indexCount / 3u;
                } else {
                    ++m_stats.shadowDrawCalls;
                }
            }
        }
    };

    // -------------------------------------------------------------------------
    // Pass 1: Directional Shadow Map Pass (Depth-Only PSO)
    // -------------------------------------------------------------------------
    if (dirLight.castsShadows) {
        AGI_PROFILE_SCOPE(ProfileZoneId::ShadowPass);
        devImpl->beginGpuPass(GpuPassId::ShadowPass);

        m_impl->shadowMap.beginPass(device);
        cmdList->SetPipelineState(m_impl->shadowPso.Get());
        bool shadowCutout = false;
        u64  shadowAlbedo = 0;

        for (usize i = 0; i < entities.size(); ++i) {
            const Entity& entity = entities[i];
            if (!entity.visible || !entity.castsShadow || !entity.mesh || objectCb[i] == 0 || (passMask[i] & 0x2u) == 0u) {
                continue; // a failed upload was already counted as dropped
            }
            if (entity.material.alphaCutout != shadowCutout) {
                shadowCutout = entity.material.alphaCutout;
                cmdList->SetPipelineState(shadowCutout ? m_impl->shadowCutoutPso.Get() : m_impl->shadowPso.Get());
            }
            if (shadowCutout) {
                const Texture2D* tex = (entity.material.albedoTexture &&
                                        entity.material.albedoTexture->impl()->srvHandle.isValid() &&
                                        entity.material.albedoTexture->impl()->ownerGeneration == devImpl->generation)
                    ? entity.material.albedoTexture.get()
                    : m_impl->whiteTexture.get();
                const D3D12_GPU_DESCRIPTOR_HANDLE albedo = tex->impl()->srvHandle.gpu;
                if (albedo.ptr != shadowAlbedo) {
                    cmdList->SetGraphicsRootDescriptorTable(2, albedo);
                    shadowAlbedo = albedo.ptr;
                    ++m_stats.textureBinds;
                }
            }
            cmdList->SetGraphicsRootConstantBufferView(1, objectCb[i]);

            entity.mesh->draw(device);
            ++m_stats.shadowDrawCalls;
        }
        drawSkinned(0x2u, false, &shadowAlbedo, &shadowCutout);

        m_impl->shadowMap.endPass(device);
        devImpl->endGpuPass(GpuPassId::ShadowPass);
    }

    // -------------------------------------------------------------------------
    // Pass 2: Main Forward Lighting Pass (LitForward PSO)
    // -------------------------------------------------------------------------
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::ForwardPass);
        devImpl->beginGpuPass(GpuPassId::ForwardPass);

        cmdList->SetPipelineState(m_impl->litPso.Get());
        cmdList->SetGraphicsRootDescriptorTable(3, m_impl->shadowMap.impl()->srvHandle.gpu);

        // Albedo table currently bound to root parameter 2 in this pass. The
        // root signature was set on this command list above, so nothing is
        // bound yet; 0 is never a valid descriptor handle.
        u64  boundAlbedo = 0;
        bool litCutout   = false;

        for (usize i = 0; i < entities.size(); ++i) {
            const Entity& entity = entities[i];
            if (!entity.visible || !entity.mesh || objectCb[i] == 0 || (passMask[i] & 0x1u) == 0u) {
                continue;
            }
            if (entity.material.alphaCutout != litCutout) {
                litCutout = entity.material.alphaCutout;
                cmdList->SetPipelineState(litCutout ? m_impl->litCutoutPso.Get() : m_impl->litPso.Get());
            }
            cmdList->SetGraphicsRootConstantBufferView(1, objectCb[i]);

            const Texture2D* tex = (entity.material.albedoTexture &&
                                    entity.material.albedoTexture->impl()->srvHandle.isValid() &&
                                    entity.material.albedoTexture->impl()->ownerGeneration == devImpl->generation)
                ? entity.material.albedoTexture.get()
                : m_impl->whiteTexture.get();
            const D3D12_GPU_DESCRIPTOR_HANDLE albedo = tex->impl()->srvHandle.gpu;
            if (albedo.ptr != boundAlbedo) {
                cmdList->SetGraphicsRootDescriptorTable(2, albedo);
                boundAlbedo = albedo.ptr;
                ++m_stats.textureBinds;
            }

            entity.mesh->draw(device);
            ++m_stats.drawCalls;
            m_stats.trianglesSubmitted += entity.mesh->indexCount() / 3u;
        }
        drawSkinned(0x1u, true, &boundAlbedo, &litCutout);

        devImpl->endGpuPass(GpuPassId::ForwardPass);
    }
    m_stats.geometryBinds = devImpl->frameGeometry.geometryBinds - geometryBindsBefore;
}

} // namespace agi
