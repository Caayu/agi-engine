#include "agi/renderer/Renderer.hpp"
#include "BuiltinShaders.hpp"
#include "D3D12Internal.hpp"
#include <cmath>
#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <new>
#include <span>
#include <thread>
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
    f32 fogHeight[4];   // density, falloff, base height, sun scatter
    f32 wind[4];        // time, strength, direction x, direction z
    f32 lightCount[4];  // x: extra point lights used
    f32 lights[2 * kMaxExtraPointLights][4]; // position + range, colour + intensity
    f32 zones[2 * EnvironmentSettings::kMaxAmbientZones][4]; // min + factor, max + soft
};
static_assert(sizeof(f32[2 * kMaxExtraPointLights][4]) == 16u * 16u, "must match uLights[16]");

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
    f32 shading[4]; // mode, wind sway, emissive gain, macro tiling (Material::Shading)
};
static_assert(sizeof(PerObjectCBData) == 176u, "must match cbuffer PerObjectCB");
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

    // 1. Compile ShadowDepth & LitForward HLSL shaders (SM 5.1). Each program comes from the
    //    file next to the executable, or from the embedded copy when the file is missing or
    //    does not compile. The four programs are independent (D3DCompile is thread-safe and
    //    each writes only its own Shader), so they compile at the same time: serially they
    //    were a third of a second of every start.
    const auto compileProgram = [&](Shader& shader, const char* file, std::string_view embedded, const char* embeddedName,
                                    const char* psEntry, bool hasPixelShader) {
        if (!shaderDirectory.empty() &&
            shader.compileFromFile(device, shaderDirectory / file, "VSMain", psEntry, hasPixelShader)) {
            return true;
        }
        return shader.compileFromSource(device, embedded, embeddedName, "VSMain", psEntry, hasPixelShader);
    };
    std::array<bool, 4> compiled{};
    {
        std::array<std::function<void()>, 4> jobs{
            [&] { compiled[0] = compileProgram(m_impl->shadowShader, "ShadowDepth.hlsl", shaders::kShadowDepthHlsl,
                                               "ShadowDepth.hlsl (embedded)", "", false); },
            [&] { compiled[1] = compileProgram(m_impl->litShader, "LitForward.hlsl", shaders::kLitForwardHlsl,
                                               "LitForward.hlsl (embedded)", "PSMain", true); },
            // Cut-out variants: the same files, other entry points.
            [&] { compiled[2] = compileProgram(m_impl->litCutoutShader, "LitForward.hlsl", shaders::kLitForwardHlsl,
                                               "LitForward.hlsl (embedded)", "PSMainCutout", true); },
            [&] { compiled[3] = compileProgram(m_impl->shadowCutoutShader, "ShadowDepth.hlsl", shaders::kShadowDepthHlsl,
                                               "ShadowDepth.hlsl (embedded)", "PSCutout", true); },
        };
        std::vector<std::thread> threads;
        usize started = 0;
        for (; started + 1u < jobs.size(); ++started) {
            try {
                threads.emplace_back(jobs[started]);
            } catch (...) {
                break; // no thread: what is left compiles here
            }
        }
        for (usize j = started; j < jobs.size(); ++j) {
            jobs[j]();
        }
        for (std::thread& t : threads) {
            t.join();
        }
    }
    if (!compiled[0] || !compiled[1] || !compiled[2] || !compiled[3]) {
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

        StartupScope psoScope{StartupPhase::PipelineCreate};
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

        StartupScope psoScope{StartupPhase::PipelineCreate};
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

    m_impl->whiteTexture = Texture2D::createWhite(device);
    return (m_impl->whiteTexture != nullptr);
}

void Renderer::shutdown() {
    m_impl = std::make_unique<Impl>();
}

void Renderer::renderScene(GraphicsDevice& device, const Scene& scene, const math::Vec3& shadowFocusPoint) {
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
        frameData.fogHeight[0] = env.fogDensity;
        frameData.fogHeight[1] = env.fogHeightFalloff;
        frameData.fogHeight[2] = env.fogBaseHeight;
        frameData.fogHeight[3] = env.fogSunScatter;
        frameData.wind[0]      = env.time;
        frameData.wind[1]      = env.windStrength;
        frameData.wind[2]      = env.windDirX;
        frameData.wind[3]      = env.windDirZ;
        // The nearest extra lights to the camera (a handful in a scene: a
        // partial sort over a small fixed array, no allocation).
        {
            const std::vector<PointLight>& extra = scene.extraPointLights();
            const math::Vec3 eye                 = camera.position();
            std::array<std::pair<f32, u32>, kMaxExtraPointLights> best{};
            u32 used = 0;
            for (u32 i = 0; i < static_cast<u32>(extra.size()); ++i) {
                const PointLight& l = extra[i];
                if (!l.enabled || !(l.intensity > 0.0f) || !(l.range > 0.0f)) {
                    continue;
                }
                const f32 d = (l.position - eye).length() - l.range; // how far its reach is
                if (used < kMaxExtraPointLights) {
                    best[used++] = {d, i};
                } else {
                    auto worst = std::max_element(best.begin(), best.end());
                    if (d < worst->first) {
                        *worst = {d, i};
                    }
                }
            }
            frameData.lightCount[0] = static_cast<f32>(used);
            const u32 zoneCount = std::min<u32>(env.ambientZoneCount, static_cast<u32>(EnvironmentSettings::kMaxAmbientZones));
            frameData.lightCount[1] = static_cast<f32>(zoneCount);
            for (u32 z = 0; z < zoneCount; ++z) {
                const EnvironmentSettings::AmbientZone& zone = env.ambientZones[z];
                frameData.zones[2 * z][0]     = zone.min.x;
                frameData.zones[2 * z][1]     = zone.min.y;
                frameData.zones[2 * z][2]     = zone.min.z;
                frameData.zones[2 * z][3]     = zone.factor;
                frameData.zones[2 * z + 1][0] = zone.max.x;
                frameData.zones[2 * z + 1][1] = zone.max.y;
                frameData.zones[2 * z + 1][2] = zone.max.z;
                frameData.zones[2 * z + 1][3] = zone.soft;
            }
            for (u32 k = 0; k < used; ++k) {
                const PointLight& l      = extra[best[k].second];
                frameData.lights[2 * k][0]     = l.position.x;
                frameData.lights[2 * k][1]     = l.position.y;
                frameData.lights[2 * k][2]     = l.position.z;
                frameData.lights[2 * k][3]     = l.range;
                frameData.lights[2 * k + 1][0] = l.color.x;
                frameData.lights[2 * k + 1][1] = l.color.y;
                frameData.lights[2 * k + 1][2] = l.color.z;
                frameData.lights[2 * k + 1][3] = l.intensity;
            }
        }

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
            objData->shading[0]       = static_cast<f32>(entity.material.shading);
            objData->shading[1]       = entity.material.windSway;
            objData->shading[2]       = entity.material.emissive;
            objData->shading[3]       = entity.material.macroTiling;
            ++m_stats.transformBuilds;
            ++m_stats.objectConstantUploads;
            m_stats.objectConstantBytes += objCbAlloc.alignedBytes;
            objectCb[i] = objCbAlloc.gpuAddress;
        }
    }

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

        devImpl->endGpuPass(GpuPassId::ForwardPass);
    }
    m_stats.geometryBinds = devImpl->frameGeometry.geometryBinds - geometryBindsBefore;
}

} // namespace agi
