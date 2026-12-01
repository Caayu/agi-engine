#include "agi/core/Application.hpp"
#include "agi/core/Log.hpp"
#include "agi/core/MemoryStats.hpp"
#include "agi/core/Profiler.hpp"
#include "agi/core/StartupTrace.hpp"
#include <filesystem>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace agi {

namespace {

std::filesystem::path locateShaderDirectory() {
#ifdef _WIN32
    wchar_t exePathBuf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePathBuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        const std::filesystem::path exeDir = std::filesystem::path(exePathBuf).parent_path();
        const std::filesystem::path adjacent = exeDir / "shaders";
        if (std::filesystem::exists(adjacent)) {
            return adjacent;
        }
    }
#endif
    const std::filesystem::path cwdShaders = std::filesystem::current_path() / "shaders";
    if (std::filesystem::exists(cwdShaders)) {
        return cwdShaders;
    }
    return {};
}

} // namespace

Application::Application(ApplicationConfig config)
    : m_config(std::move(config)) {}

Application::~Application() = default;

int Application::run() {
    AGI_LOG_INFO("Starting {} ({}x{})...", m_config.title, m_config.width, m_config.height);

    WindowDesc winDesc{};
    winDesc.title     = m_config.title;
    winDesc.width     = m_config.width;
    winDesc.height    = m_config.height;
    winDesc.resizable = m_config.resizable;

    StartupTrace::mark("application: run");
    {
        StartupScope scope{StartupPhase::Window};
        if (!m_window.create(winDesc, m_input)) {
            AGI_LOG_ERROR("Failed to create Win32 application window.");
            return 1;
        }
    }
    StartupTrace::mark("window created");

    GraphicsDeviceDesc devDesc{};
    devDesc.nativeWindowHandle = m_window.nativeHandle();
    devDesc.width              = m_window.width();
    devDesc.height             = m_window.height();
    devDesc.vsync              = m_config.vsync;

    {
        StartupScope scope{StartupPhase::DeviceInit};
        if (!m_device.initialize(devDesc)) {
            AGI_LOG_ERROR("Failed to initialize Direct3D 12 graphics device.");
            return 1;
        }
    }
    StartupTrace::mark("d3d12 device ready");

    {
        StartupScope scope{StartupPhase::RendererInit};
        if (!m_renderer.initialize(m_device, locateShaderDirectory())) {
            AGI_LOG_ERROR("Failed to initialize 3D renderer.");
            return 1;
        }
    }
    StartupTrace::mark("renderer ready (shaders, pipelines, shadow map)");

    m_window.setResizeCallback([this](u32 width, u32 height) {
        if (width > 0 && height > 0) {
            if (m_device.resize(width, height)) {
                onResize(width, height);
            }
        }
    });

    StartupTrace::mark("application init: begin");
    (void)pumpWindowMessages(); // the resize callback is set: the window may answer now
    if (!onInit()) {
        AGI_LOG_ERROR("Application onInit() returned false.");
        onShutdown();
        m_renderer.shutdown();
        m_device.shutdown();
        m_window.destroy();
        return 1;
    }

    StartupTrace::mark("application init: done");
    m_clock.reset();
    AGI_LOG_INFO("Direct3D 12 initialized on adapter: {}{}",
                m_device.adapterName(),
                m_device.isWarpAdapter() ? " (WARP12 Software)" : "");

    bool firstFrameMarked = false;
    while (!m_window.shouldClose()) {
        MemoryTracker::beginFrame();
        CpuProfiler::beginFrame();

        bool exitLoop = false;
        {
            AGI_PROFILE_SCOPE(ProfileZoneId::Frame);

            m_input.beginFrame();
            if (!m_window.pollEvents()) {
                exitLoop = true;
            } else {
                m_clock.tick();

                if (!m_window.isMinimized()) {
                    {
                        AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate);
                        onUpdate(m_clock.deltaTime());
                    }
                    onRender();
                    if (!firstFrameMarked) {
                        firstFrameMarked = true;
                        StartupTrace::mark("first frame presented");
                    }
                }
            }
        }

        CpuProfiler::endFrame();
        MemoryTracker::endFrame();

        if (exitLoop || m_device.state() == GraphicsBackendState::Failed) {
            break;
        }
        if (m_window.isMinimized()) {
#ifdef _WIN32
            Sleep(16);
#endif
        }
    }

    const bool graphicsFailed = m_device.state() == GraphicsBackendState::Failed;
    AGI_LOG_INFO("Shutting down {}...", m_config.title);
    m_device.waitIdle();
    onShutdown();
    m_renderer.shutdown();
    m_device.shutdown();
    m_window.destroy();
    return graphicsFailed ? 1 : 0;
}

void Application::onResize(u32 /*width*/, u32 /*height*/) {}

bool Application::pumpWindowMessages() {
    m_input.beginFrame(); // what is pressed while loading is not a command of the first frame
    return m_window.pollEvents();
}

} // namespace agi
