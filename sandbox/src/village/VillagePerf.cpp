#include "VillageApp.hpp"
#include <Windows.h>
#include <psapi.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <numeric>

namespace agi::village {
namespace {
using PerfClock = std::chrono::steady_clock;
f64 microseconds(PerfClock::duration d) { return std::chrono::duration<f64,std::micro>(d).count(); }
}

// The application has already closed the previous profiler epoch. Capture it
// before the next update mutates the scene. This cadence includes Present,
// fences, message pumping and profiler publication; it is NOT display latency.
void VillageApp::perfCollect() {
    const auto now=PerfClock::now();
    if (m_perfStart==PerfClock::time_point{}) { m_perfStart=now; m_perfLast=now; }
    m_perfElapsed=microseconds(now-m_perfStart)/1e6;
    if (m_frameCounter>0) {
        if (m_perfFrames.size()==m_perfFrames.capacity()) {
            m_perfFailed=true; window().requestClose(); return;
        }
        PerfFrame row{};
        row.submission=device().submittedFrameNumber();
        row.seconds=m_perfElapsed;
        row.wallUs=microseconds(now-m_perfLast);
        row.cpu=CpuProfiler::lastFrameProfile(); row.heap=MemoryTracker::lastFrameStats();
        row.updateUs=m_updateUs; row.renderUs=m_renderUs;
        row.uiBuildUs=m_uiBuildUs; row.uiSubmitUs=m_uiSubmitUs;
        row.physicsUs=m_totalPhysicsUs-m_perfPhysics;
        row.characterUs=m_totalCharacterUs-m_perfCharacter;
        row.arcanaUs=m_totalArcanaUs-m_perfArcana;
        row.ticks=m_totalTicks-m_perfTicks;
        row.simTime=m_simTime; row.feet=m_character->position();
        row.paused=m_playerUi.paused();
        row.render=renderer().lastFrameStats(); row.ui=m_uiRenderer.stats();
        row.physics=m_physics.lastStepStats();
        // Read at submission in onRender: endFrame has already rotated the arena slot.
        row.upload=m_perfUpload;
        const auto& magic=m_arcanaGame.arcana().stats();
        row.casts=magic.castTotal; row.fieldBodies=magic.bodiesUnderFields;
        row.activeMagic=std::accumulate(magic.active.begin(),magic.active.end(),0u);
        row.width=device().width(); row.height=device().height();
        m_perfFrames.push_back(row);
    }
    // Low-rate memory sampling is explicit, timed and included in wall cadence.
    // DXGI queries cover this process on the adapter, not global occupancy.
    if (m_perfMemory.empty() || m_perfElapsed-m_perfMemory.back().seconds>=0.5) {
        const auto queryStart=PerfClock::now();
        PerfMemory mem{}; mem.seconds=m_perfElapsed;
        PROCESS_MEMORY_COUNTERS_EX counters{}; counters.cb=sizeof(counters);
        mem.ramValid=K32GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters))!=0;
        mem.workingSet=counters.WorkingSetSize; mem.privateBytes=counters.PrivateUsage;
        mem.gpu=device().queryMemoryStats();
        mem.queryUs=microseconds(PerfClock::now()-queryStart);
        if (m_perfMemory.size()<m_perfMemory.capacity()) m_perfMemory.push_back(mem);
        else { m_perfFailed=true; window().requestClose(); }
    }
    m_perfPhysics=m_totalPhysicsUs; m_perfCharacter=m_totalCharacterUs;
    m_perfArcana=m_totalArcanaUs; m_perfTicks=m_totalTicks; m_perfLast=now;
    // Charged to the NEXT wall interval; exported explicitly, never subtracted.
    if (!m_perfFrames.empty()) m_perfFrames.back().collectUs=microseconds(PerfClock::now()-now);
}

void VillageApp::perfScript(f32 dt) {
    if (m_options.perfScenario=="magic" || m_options.perfScenario=="physics") { arcanaDemoScript(); return; }
    if (m_options.perfScenario=="gravity") {
        // v0.6.7B: the hall of the gravity bench with gravity changing by
        // itself every 2.5 s, running, looking about and striking all the
        // while, through the laboratory's own commands and the real keys.
        if (m_perfMenuStep<0) {
            m_perfMenuStep=0;
            handleLaboratory(sandbox::LabAction::GravityBench);
            handleLaboratory(sandbox::LabAction::GravitySequence);
        }
        const f64 t=m_perfElapsed;
        input().onKeyStateChanged(static_cast<u16>(Key::W),true);
        input().onKeyStateChanged(static_cast<u16>(Key::Shift),std::fmod(t,4.0)<2.0);
        input().onMouseButtonChanged(MouseButton::Left,std::fmod(t,1.5)<0.05);
        m_camera.addLook(0.5f*dt*static_cast<f32>(std::sin(t*0.7)),0.f);
        return;
    }
    if (m_options.perfScenario=="walk") {
        const f64 phase=m_perfElapsed/static_cast<f64>(m_options.perfSeconds);
        input().onKeyStateChanged(static_cast<u16>(Key::W),phase>=0.05 && phase<0.92);
        input().onKeyStateChanged(static_cast<u16>(Key::Shift),phase>=0.35 && phase<0.85);
        if (phase>=0.40 && phase<0.55) m_camera.addLook(0.48f*dt,0.f);
        else if (phase>=0.55 && phase<0.70) m_camera.addLook(-0.48f*dt,0.f);
        return;
    }
    // Repeat a two-second menu cycle through actual key edges, including scroll
    // and transitions. No game rules, time stepping or menu data are duplicated.
    const i32 step=static_cast<i32>(m_perfElapsed/0.2);
    if (step==m_perfMenuStep) return;
    m_perfMenuStep=step;
    const Key keys[]={Key::M,Key::Down,Key::X,Key::I,Key::F10,Key::Q,Key::Escape};
    for (Key key:keys) input().onKeyStateChanged(static_cast<u16>(key),false);
    switch (step%10) {
    case 0: input().onKeyStateChanged(static_cast<u16>(Key::M),true); break;
    case 2: input().onKeyStateChanged(static_cast<u16>(Key::Down),true); break;
    case 4: input().onKeyStateChanged(static_cast<u16>(Key::X),true); break;
    case 6: input().onKeyStateChanged(static_cast<u16>(Key::I),true); break;
    case 8: input().onKeyStateChanged(static_cast<u16>(Key::F10),true); break;
    default: break;
    }
}

void VillageApp::perfExport() {
    const auto tail=device().takeCompletedGpuProfiles();
    if (m_perfGpu.size()+tail.size()<=m_perfGpu.capacity()) m_perfGpu.insert(m_perfGpu.end(),tail.begin(),tail.end());
    else m_perfFailed=true;
    std::ofstream frames(m_options.perfCsv+".frames.csv");
    std::ofstream gpu(m_options.perfCsv+".gpu.csv");
    std::ofstream memory(m_options.perfCsv+".memory.csv");
    frames<<std::setprecision(12); gpu<<std::setprecision(12); memory<<std::setprecision(12);
    frames<<"submission,seconds,wall_us,collector_next_us,cpu_epoch,cpu_complete,cpu_drops,update_us,render_us,ui_build_us,ui_submit_us,physics_us,character_us,arcana_us,ticks,sim_seconds,x,y,z,paused,width,height,forward_draws,shadow_draws,forward_triangles,culled,dropped_draws,transforms,object_uploads,object_bytes,geometry_binds,texture_binds,ui_draws,ui_vertices,ui_bytes,upload_bytes,upload_capacity,upload_overflows,heap_allocs,heap_bytes,heap_live_bytes,awake,last_step_pairs,last_step_contacts,casts,active_magic,field_bodies";
    for (usize z=0;z<kProfileZoneCount;++z) {
        const auto name=profileZoneName(static_cast<ProfileZoneId>(z));
        frames<<','<<name<<"_us,"<<name<<"_self_us,"<<name<<"_calls";
    }
    frames<<'\n';
    for (const auto& r:m_perfFrames) {
        frames<<r.submission<<','<<r.seconds<<','<<r.wallUs<<','<<r.collectUs<<','<<r.cpu.frameNumber<<','<<r.cpu.complete<<','<<r.cpu.droppedScopes
            <<','<<r.updateUs<<','<<r.renderUs<<','<<r.uiBuildUs<<','<<r.uiSubmitUs<<','<<r.physicsUs<<','<<r.characterUs<<','<<r.arcanaUs<<','<<r.ticks
            <<','<<r.simTime<<','<<r.feet.x<<','<<r.feet.y<<','<<r.feet.z<<','<<r.paused<<','<<r.width<<','<<r.height
            <<','<<r.render.drawCalls<<','<<r.render.shadowDrawCalls<<','<<r.render.trianglesSubmitted<<','<<r.render.culledDraws<<','<<r.render.droppedDraws
            <<','<<r.render.transformBuilds<<','<<r.render.objectConstantUploads<<','<<r.render.objectConstantBytes<<','<<r.render.geometryBinds<<','<<r.render.textureBinds
            <<','<<r.ui.draws<<','<<r.ui.vertices<<','<<r.ui.uploadBytes<<','<<r.upload.usedBytes<<','<<r.upload.capacityBytes<<','<<r.upload.totalOverflowCount
            <<','<<r.heap.frameAllocations<<','<<r.heap.frameBytesAllocated<<','<<r.heap.liveBytes<<','<<r.physics.awakeBodies<<','<<r.physics.activePairs<<','<<r.physics.contactPoints
            <<','<<r.casts<<','<<r.activeMagic<<','<<r.fieldBodies;
        for (const auto& zone:r.cpu.zones) frames<<','<<zone.totalUs<<','<<zone.selfUs<<','<<zone.callCount;
        frames<<'\n';
    }
    gpu<<"submission,valid,frequency_hz,readback_frames";
    for (usize p=0;p<kGpuPassCount;++p) {
        const auto name=gpuPassName(static_cast<GpuPassId>(p));
        gpu<<','<<name<<"_active,"<<name<<"_us,"<<name<<"_cpu_record_us";
    }
    gpu<<'\n';
    for (const auto& r:m_perfGpu) {
        gpu<<r.completedFrameNumber<<','<<r.valid<<','<<r.timestampFrequencyHz<<','<<r.readbackLatencyFrames;
        for (const auto& p:r.passes) gpu<<','<<p.active<<','<<p.gpuDurationUs<<','<<p.cpuRecordUs;
        gpu<<'\n';
    }
    memory<<"seconds,query_us,ram_valid,working_set,private_bytes,vram_usage,vram_budget,dedicated_bytes,shared_usage,buffer_logical,buffer_placed,texture_logical,texture_placed,deferred_bytes,upload_capacity,srv_used,srv_capacity\n";
    for (const auto& r:m_perfMemory) memory<<r.seconds<<','<<r.queryUs<<','<<r.ramValid<<','<<r.workingSet<<','<<r.privateBytes<<','<<r.gpu.vramUsageBytes<<','<<r.gpu.vramBudgetBytes
        <<','<<r.gpu.dedicatedVideoMemoryBytes<<','<<r.gpu.sharedMemoryUsageBytes<<','<<r.gpu.liveBufferLogicalBytes<<','<<r.gpu.liveBufferPlacedBytes
        <<','<<r.gpu.liveTextureLogicalBytes<<','<<r.gpu.liveTexturePlacedBytes<<','<<r.gpu.pendingDeferredBytes<<','<<r.gpu.totalUploadCapacityBytes<<','<<r.gpu.srvUsed<<','<<r.gpu.srvCapacity<<'\n';
    frames.flush(); gpu.flush(); memory.flush();
    if (!frames || !gpu || !memory || device().droppedGpuProfileCount()!=0 || m_perfFrames.empty()) m_perfFailed=true;
    m_checkFailed|=m_perfFailed;
    AGI_LOG_INFO("PERF {}: {} CPU cadence rows, {} GPU rows, {} memory rows, GPU drops={}, QPC={} Hz; final CPU frame omitted (shutdown IO)",
        m_perfFailed?"FAILED":"OK",m_perfFrames.size(),m_perfGpu.size(),m_perfMemory.size(),device().droppedGpuProfileCount(),CpuProfiler::tickFrequencyHz());
}
} // namespace agi::village
