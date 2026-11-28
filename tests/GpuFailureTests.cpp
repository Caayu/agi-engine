#include "agi/Engine.hpp"
#include <iostream>
#include <set>

using namespace agi;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (false)

int main(int argc, char**) {
    GraphicsDeviceDesc desc{};
    desc.width = 64; desc.height = 64;
    desc.enableFaultInjection = true;
    desc.enableDebugLayer = true;
    desc.enableGpuValidation = true;
    for (auto fault : {GraphicsFault::AllocatorReset, GraphicsFault::ListReset,
            GraphicsFault::ListClose, GraphicsFault::Signal, GraphicsFault::SetEvent,
            GraphicsFault::Wait, GraphicsFault::Present, GraphicsFault::CompletedValue,
            GraphicsFault::UploadAllocatorReset, GraphicsFault::UploadListReset,
            GraphicsFault::UploadListClose}) {
        GraphicsDevice device;
        if (!device.initialize(desc)) { CHECK(false); return 1; }
        const auto diag = device.diagnostics();
        std::cout << "fault=" << static_cast<int>(fault) << " layer=" << diag.debugLayer
                  << " infoQueue=" << diag.infoQueue << " gpuValidation=" << diag.gpuValidation << '\n';
        if (argc > 1 && !(diag.debugLayer && diag.infoQueue && diag.gpuValidation)) {
            std::cout << "UNAVAILABLE: D3D12 debug layer/InfoQueue/GPU validation; gate remains open\n";
            return 77;
        }
        const bool upload = fault >= GraphicsFault::UploadAllocatorReset;
        const bool begin = fault == GraphicsFault::AllocatorReset || fault == GraphicsFault::ListReset ||
            fault == GraphicsFault::CompletedValue || fault == GraphicsFault::SetEvent || fault == GraphicsFault::Wait;
        if (!upload && !begin) CHECK(device.beginFrame({0,0,0,1}));
        CHECK(device.injectFailureOnce(fault));
        if (upload) {
            Texture2D texture;
            const u32 pixel = 0xffffffff;
            CHECK(!texture.createRGBA8(device, 1, 1, &pixel));
        } else if (begin) CHECK(!device.beginFrame({0,0,0,1}));
        else CHECK(!device.endFrame());
        CHECK(device.state() == GraphicsBackendState::Failed);
        CHECK(device.failure().operation == fault);
        CHECK(!device.beginFrame({0,0,0,1}));
        CHECK(!device.endFrame()); CHECK(!device.waitIdle()); CHECK(!device.resize(128,128));
        CHECK(!device.allocateFrameUpload(256).isValid());
        CHECK(!device.lastCompletedGpuProfile().valid);
        CHECK(device.shutdown());
        CHECK(device.diagnostics().errors == 0);
        CHECK(device.initialize(desc));
        CHECK(device.submittedFrameNumber() == 0);
        CHECK(device.beginFrame({0,0,0,1}));
        CHECK(!device.resize(128,128)); // reject open recording without changing it
        CHECK(device.endFrame()); CHECK(device.waitIdle());
        CHECK(device.resize(128,128)); CHECK(device.shutdown());
        CHECK(device.diagnostics().errors == 0);
    }
    // Upload submission failures must retain temporary/default resources until teardown.
    for (auto fault : {GraphicsFault::Signal, GraphicsFault::SetEvent, GraphicsFault::Wait}) {
        GraphicsDevice device;
        CHECK(device.initialize(desc));
        CHECK(device.injectFailureOnce(fault));
        Texture2D texture;
        const u32 pixel = 0xffffffff;
        CHECK(!texture.createRGBA8(device, 1, 1, &pixel));
        CHECK(device.pendingDeferredResourceCount() > 0);
        CHECK(device.shutdown()); CHECK(device.diagnostics().errors == 0);
    }
    {
        GraphicsDevice terminal;
        CHECK(terminal.initialize(desc));
        CHECK(terminal.beginFrame({0,0,0,1})); CHECK(terminal.endFrame());
        CHECK(terminal.injectFailureOnce(GraphicsFault::TeardownWait));
        CHECK(!terminal.shutdown());
        CHECK(terminal.state() == GraphicsBackendState::Failed);
        CHECK(!terminal.beginFrame({0,0,0,1}));
        CHECK(terminal.shutdown()); // only terminal cleanup may retry a fence
    }
    GraphicsDevice device;
    CHECK(device.initialize(desc));
    std::set<u64> ids;
    for (u32 i = 0; i < 20; ++i) {
        CHECK(device.beginFrame({0,0,0,1})); CHECK(device.endFrame());
        for (const auto& sample : device.takeCompletedGpuProfiles()) CHECK(ids.insert(sample.completedFrameNumber).second);
    }
    CHECK(device.waitIdle());
    for (const auto& sample : device.takeCompletedGpuProfiles()) CHECK(ids.insert(sample.completedFrameNumber).second);
    if (kProfilingEnabled) { CHECK(ids.size() == 20); CHECK(*ids.begin() == 1); CHECK(*ids.rbegin() == 20); }
    CHECK(device.droppedGpuProfileCount() == 0);
    CHECK(device.shutdown()); CHECK(device.diagnostics().errors == 0);
    std::cout << "GPU failure assertions: " << failures << "\n";
    return failures ? 1 : 0;
}
