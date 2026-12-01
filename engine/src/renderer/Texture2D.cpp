#include "agi/renderer/Texture2D.hpp"
#include "D3D12Internal.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

namespace {

u32 packRGBA8(const math::Vec4& c) noexcept {
    const auto r = static_cast<u32>(math::clamp(c.x, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto g = static_cast<u32>(math::clamp(c.y, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto b = static_cast<u32>(math::clamp(c.z, 0.0f, 1.0f) * 255.0f + 0.5f);
    const auto a = static_cast<u32>(math::clamp(c.w, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

struct MipLevelData {
    u32              width{1};
    u32              height{1};
    std::vector<u32> pixels;
};

std::vector<MipLevelData> buildMipChainRGBA8(u32 width, u32 height, const u32* basePixels) {
    std::vector<MipLevelData> chain;

    MipLevelData mip0{};
    mip0.width  = width;
    mip0.height = height;
    mip0.pixels.assign(basePixels, basePixels + static_cast<usize>(width) * height);
    chain.push_back(std::move(mip0));

    while (chain.back().width > 1u || chain.back().height > 1u) {
        const MipLevelData& prev = chain.back();
        MipLevelData next{};
        next.width  = std::max(1u, prev.width / 2u);
        next.height = std::max(1u, prev.height / 2u);
        next.pixels.resize(static_cast<usize>(next.width) * next.height);

        for (u32 y = 0; y < next.height; ++y) {
            for (u32 x = 0; x < next.width; ++x) {
                const u32 sx0 = std::min(x * 2u,      prev.width - 1u);
                const u32 sx1 = std::min(x * 2u + 1u, prev.width - 1u);
                const u32 sy0 = std::min(y * 2u,      prev.height - 1u);
                const u32 sy1 = std::min(y * 2u + 1u, prev.height - 1u);

                const u32 p00 = prev.pixels[static_cast<usize>(sy0) * prev.width + sx0];
                const u32 p10 = prev.pixels[static_cast<usize>(sy0) * prev.width + sx1];
                const u32 p01 = prev.pixels[static_cast<usize>(sy1) * prev.width + sx0];
                const u32 p11 = prev.pixels[static_cast<usize>(sy1) * prev.width + sx1];

                auto avgChannel = [&](u32 shift) -> u32 {
                    const u32 sum = ((p00 >> shift) & 0xFFu) +
                                    ((p10 >> shift) & 0xFFu) +
                                    ((p01 >> shift) & 0xFFu) +
                                    ((p11 >> shift) & 0xFFu);
                    return (sum + 2u) / 4u;
                };

                const u32 r = avgChannel(0u);
                const u32 g = avgChannel(8u);
                const u32 b = avgChannel(16u);
                const u32 a = avgChannel(24u);
                next.pixels[static_cast<usize>(y) * next.width + x] =
                    (a << 24u) | (b << 16u) | (g << 8u) | r;
            }
        }
        chain.push_back(std::move(next));
    }

    return chain;
}

} // namespace

Texture2D::Texture2D()
    : m_impl(std::make_unique<Impl>()) {}

Texture2D::~Texture2D() = default;
Texture2D::Texture2D(Texture2D&&) noexcept = default;
Texture2D& Texture2D::operator=(Texture2D&&) noexcept = default;

bool Texture2D::createRGBA8(GraphicsDevice& device, u32 width, u32 height, const u32* rgbaPixels) {
    if (width == 0 || height == 0 || rgbaPixels == nullptr) {
        return false;
    }

    GraphicsDevice::Impl* devImpl = device.impl();
    if (devImpl == nullptr || !devImpl->ready()) {
        return false;
    }
    ID3D12Device* d3dDevice = devImpl->device.Get();

    StartupScope createScope{StartupPhase::GpuTextureUpload};
    createScope.setBytes(static_cast<u64>(width) * height * 4u);
    m_impl->releaseToDevice();
    m_impl->ownerDevice = device.sharedImpl();
    m_impl->ownerGeneration = devImpl->generation;
    m_width             = 0;
    m_height            = 0;

    const std::vector<MipLevelData> mips = [&] {
        StartupScope mipScope{StartupPhase::MipGenerate};
        return buildMipChainRGBA8(width, height, rgbaPixels);
    }();
    const auto mipCount                  = static_cast<UINT16>(mips.size());

    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width            = width;
    texDesc.Height           = height;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels        = mipCount;
    texDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texDesc.Flags            = D3D12_RESOURCE_FLAG_NONE;

    const D3D12_HEAP_PROPERTIES defaultHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    HRESULT hr = d3dDevice->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &texDesc,
        D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr,
        IID_PPV_ARGS(m_impl->resource.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        AGI_LOG_ERROR("D3D12 Texture2D CreateCommittedResource failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(mipCount);
    std::vector<UINT> numRows(mipCount);
    std::vector<UINT64> rowSizes(mipCount);
    UINT64 uploadTotalBytes = 0;

    d3dDevice->GetCopyableFootprints(
        &texDesc,
        0,
        mipCount,
        0,
        footprints.data(),
        numRows.data(),
        rowSizes.data(),
        &uploadTotalBytes
    );

    const D3D12_HEAP_PROPERTIES uploadHeap = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC uploadDesc   = makeBufferDesc(uploadTotalBytes);

    ComPtr<ID3D12Resource> uploadBuffer;
    hr = d3dDevice->CreateCommittedResource(
        &uploadHeap,
        D3D12_HEAP_FLAG_NONE,
        &uploadDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(uploadBuffer.GetAddressOf())
    );
    if (FAILED(hr)) {
        AGI_LOG_ERROR("D3D12 Texture2D staging buffer creation failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    const D3D12_RANGE emptyReadRange{0, 0};
    void* mappedPtr = nullptr;
    if (FAILED(uploadBuffer->Map(0, &emptyReadRange, &mappedPtr))) {
        return false;
    }

    auto* dstBase = static_cast<u8*>(mappedPtr);
    for (UINT mip = 0; mip < mipCount; ++mip) {
        const MipLevelData& srcMip                = mips[mip];
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp = footprints[mip];
        u8* dstSubresource                        = dstBase + fp.Offset;
        const usize srcRowBytes                   = static_cast<usize>(srcMip.width) * sizeof(u32);

        for (u32 row = 0; row < srcMip.height; ++row) {
            std::memcpy(
                dstSubresource + static_cast<usize>(row) * fp.Footprint.RowPitch,
                reinterpret_cast<const u8*>(srcMip.pixels.data()) + static_cast<usize>(row) * srcRowBytes,
                srcRowBytes
            );
        }
    }
    uploadBuffer->Unmap(0, nullptr);

    const bool uploaded = devImpl->executeUpload([&](ID3D12GraphicsCommandList* cmdList) {
        for (UINT mip = 0; mip < mipCount; ++mip) {
            D3D12_TEXTURE_COPY_LOCATION dstLoc{};
            dstLoc.pResource        = m_impl->resource.Get();
            dstLoc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dstLoc.SubresourceIndex = mip;

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource       = uploadBuffer.Get();
            srcLoc.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint = footprints[mip];

            cmdList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
        }

        const D3D12_RESOURCE_BARRIER toShaderResource = makeTransitionBarrier(
            m_impl->resource.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        );
        cmdList->ResourceBarrier(1, &toShaderResource);
    });

    if (!uploaded) {
        ComPtr<IUnknown> retained;
        uploadBuffer.As(&retained);
        devImpl->deferObject(std::move(retained));
        return false;
    }

    m_impl->srvHandle = devImpl->allocateSrv();
    if (!m_impl->srvHandle.isValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format                  = texDesc.Format;
    srvDesc.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels     = mipCount;

    d3dDevice->CreateShaderResourceView(m_impl->resource.Get(), &srvDesc, m_impl->srvHandle.cpu);

    u64 mipLogicalBytes = 0;
    for (const MipLevelData& mip : mips) {
        mipLogicalBytes += static_cast<u64>(mip.pixels.size()) * sizeof(u32);
    }
    m_impl->footprint = GpuResourceFootprint{
        .kind         = GpuResourceKind::Texture,
        .logicalBytes = mipLogicalBytes,
        .placedBytes  = d3dDevice->GetResourceAllocationInfo(0, 1, &texDesc).SizeInBytes
    };
    devImpl->registerResource(m_impl->footprint);

    m_width  = width;
    m_height = height;
    return true;
}

std::shared_ptr<Texture2D> Texture2D::createWhite(GraphicsDevice& device) {
    const u32 whitePixel = 0xFFFFFFFFu;
    auto tex = std::make_shared<Texture2D>();
    if (!tex->createRGBA8(device, 1, 1, &whitePixel)) {
        return nullptr;
    }
    return tex;
}

std::shared_ptr<Texture2D> Texture2D::createCheckerboard(
    GraphicsDevice& device,
    u32 size,
    u32 cells,
    const math::Vec4& colorA,
    const math::Vec4& colorB,
    bool drawGridBorder) {

    const u32 safeSize  = std::max(size, 16u);
    const u32 safeCells = std::max(cells, 2u);
    const u32 cellSize  = std::max(safeSize / safeCells, 1u);

    std::vector<u32> pixels(static_cast<usize>(safeSize) * safeSize);
    const u32 packedA = packRGBA8(colorA);
    const u32 packedB = packRGBA8(colorB);
    const u32 border  = packRGBA8(math::lerp(colorA, colorB, 0.5f) * 0.78f);

    for (u32 y = 0; y < safeSize; ++y) {
        for (u32 x = 0; x < safeSize; ++x) {
            const u32 cx = x / cellSize;
            const u32 cy = y / cellSize;
            const bool isEven = ((cx + cy) % 2u) == 0u;

            u32 px = isEven ? packedA : packedB;
            if (drawGridBorder) {
                const u32 lx = x % cellSize;
                const u32 ly = y % cellSize;
                if (lx == 0 || ly == 0) {
                    px = border;
                }
            }
            pixels[static_cast<usize>(y) * safeSize + x] = px;
        }
    }

    auto tex = std::make_shared<Texture2D>();
    if (!tex->createRGBA8(device, safeSize, safeSize, pixels.data())) {
        return nullptr;
    }
    return tex;
}

} // namespace agi
