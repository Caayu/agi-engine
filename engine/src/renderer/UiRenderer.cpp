#include "agi/ui/Ui.hpp"
#include "D3D12Internal.hpp"
#include "agi/core/StartupTrace.hpp"
#include "UiShader.hpp"

namespace agi::ui {
struct Renderer::Impl {
    std::weak_ptr<GraphicsDevice::Impl> owner;
    u64 generation{};
    Texture2D atlas;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
    ~Impl() {
        if (auto dev = owner.lock()) {
            ComPtr<IUnknown> object;
            if (pso) { pso.As(&object); pso.Reset(); dev->deferObject(std::move(object)); }
            if (root) { root.As(&object); root.Reset(); dev->deferObject(std::move(object)); }
        }
    }
};
Renderer::Renderer() = default;
Renderer::~Renderer() = default;
void Renderer::shutdown() noexcept { m_impl.reset(); m_stats = {}; }
bool Renderer::initialize(GraphicsDevice& device, Canvas& canvas) {
    auto* dev = device.impl();
    if (!dev || !dev->ready() || dev->isFrameOpen) return false;
    auto impl = std::make_unique<Impl>();
    impl->owner = device.sharedImpl(); impl->generation = dev->generation;
    // GDI rasterizes the installed Windows UI font into a transient atlas.
    // No font file or generated atlas is redistributed. All work is startup-only.
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 1024; info.bmiHeader.biHeight = -1024;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HFONT font = CreateFontW(-32,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    if (!bitmap || !font || !bits) { if (bitmap) DeleteObject(bitmap); if (font) DeleteObject(font); DeleteDC(dc); return false; }
    auto oldBitmap = SelectObject(dc, bitmap); auto oldFont = SelectObject(dc, font);
    std::memset(bits, 0, 1024*1024*4);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255,255,255));
    bool ok = true;
    for (u32 i = 32; i < 256; ++i) {
        const int x = static_cast<int>(i%16)*56, y = static_cast<int>(i/16)*56;
        const wchar_t ch = static_cast<wchar_t>(i); SIZE extent{};
        ok &= GetTextExtentPoint32W(dc, &ch, 1, &extent) != FALSE;
        ok &= TextOutW(dc, x, y, &ch, 1) != FALSE;
        canvas.glyphs[i] = {{static_cast<f32>(x)/1024, static_cast<f32>(y)/1024,48.f/1024,48.f/1024},static_cast<f32>(extent.cx)};
    }
    GdiFlush();
    auto* pixels = static_cast<u32*>(bits);
    for (usize i = 0; i < 1024*1024; ++i) pixels[i] = 0x00ffffffu | ((pixels[i]&255u)<<24);
    pixels[0] = pixels[1] = pixels[1024] = pixels[1025] = 0xffffffffu;
    // white texel centre for the solid primitive, surrounded by white
    pixels[2] = pixels[1026] = pixels[2048] = pixels[2049] = pixels[2050] = 0xffffffffu;
    if (ok) ok = impl->atlas.createRGBA8(device,1024,1024,pixels);
    SelectObject(dc,oldFont); SelectObject(dc,oldBitmap); DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
    if (!ok) return false;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; params[0].Constants = {0,0,2};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[1].DescriptorTable = {1,&range};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxLOD = D3D12_FLOAT32_MAX; sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    D3D12_ROOT_SIGNATURE_DESC desc{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, error, vs, ps;
    if (FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error)) ||
        FAILED(dev->device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&impl->root)))) return false;
    StartupScope uiCompile{StartupPhase::ShaderCompile};
    if (FAILED(D3DCompile(kUiShader, std::strlen(kUiShader), "Ui", nullptr,nullptr,"VSMain","vs_5_0",0,0,&vs,&error)) ||
        FAILED(D3DCompile(kUiShader, std::strlen(kUiShader), "Ui", nullptr,nullptr,"PSMain","ps_5_0",0,0,&ps,&error))) return false;
    D3D12_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,16,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = impl->root.Get(); p.VS = {vs->GetBufferPointer(),vs->GetBufferSize()}; p.PS = {ps->GetBufferPointer(),ps->GetBufferSize()};
    p.InputLayout = {elements,3}; p.SampleMask = UINT_MAX; p.SampleDesc.Count = 1;
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; p.RasterizerState.DepthClipEnable = TRUE;
    auto& blend = p.BlendState.RenderTarget[0]; blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA; blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE; blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.NumRenderTargets = 1; p.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    {
        StartupScope uiPso{StartupPhase::PipelineCreate};
        if (FAILED(dev->device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&impl->pso)))) return false;
    }
    m_impl = std::move(impl); return true;
}
bool Renderer::render(GraphicsDevice& device, const Canvas& canvas) {
    m_stats = {};
    auto* dev = device.impl();
    if (!m_impl || !dev || !dev->ready() || !dev->isFrameOpen || dev->generation != m_impl->generation) return false;
    if (canvas.vertices().empty()) return true;
    for (const auto& batch:canvas.batches()) {
        const auto* texture=batch.image?batch.image->impl():m_impl->atlas.impl();
        if (!texture || texture->ownerGeneration!=dev->generation) return false;
    }
    const usize bytes = canvas.vertices().size()*sizeof(Vertex);
    if (bytes > UINT_MAX) return false;
    const auto upload = device.allocateFrameUpload(bytes, 16);
    if (!upload.isValid()) return false;
    std::memcpy(upload.cpuPtr,canvas.vertices().data(),bytes);
    dev->beginGpuPass(GpuPassId::UiPass);
    auto* list = dev->commandList.Get();
    dev->bindMainRenderTargets();
    list->SetPipelineState(m_impl->pso.Get()); list->SetGraphicsRootSignature(m_impl->root.Get());
    const f32 inverse[2] = {1.f/canvas.width(),1.f/canvas.height()};
    list->SetGraphicsRoot32BitConstants(0,2,inverse,0);
    ID3D12DescriptorHeap* heaps[] = {dev->srvHeap.Get()}; list->SetDescriptorHeaps(1,heaps);
    const D3D12_VERTEX_BUFFER_VIEW vb{upload.gpuAddress,static_cast<UINT>(bytes),sizeof(Vertex)};
    list->IASetVertexBuffers(0,1,&vb); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for (const Batch& batch : canvas.batches()) {
        const auto* texture = batch.image ? batch.image->impl() : m_impl->atlas.impl();
        list->SetGraphicsRootDescriptorTable(1,texture->srvHandle.gpu);
        list->DrawInstanced(batch.count,1,batch.first,0); ++m_stats.draws;
    }
    m_stats.vertices = static_cast<u32>(canvas.vertices().size()); m_stats.uploadBytes = bytes;
    dev->endGpuPass(GpuPassId::UiPass);
    dev->frameGeometry = {}; // UI replaced the cached world vertex buffer.
    return true;
}
} // namespace agi::ui
