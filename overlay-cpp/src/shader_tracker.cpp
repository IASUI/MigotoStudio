#include "shader_tracker.h"
#include <algorithm>
#include <cstdio>

uint64_t ShaderTracker::ComputeFnv1a64(const void* data, size_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

std::string ShaderTracker::FormatHash(uint64_t h) {
    char buf[20];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

void ShaderTracker::RegisterPixelShader(ID3D11PixelShader* ps, const void* bytecode, size_t len) {
    if (!ps || !bytecode || len == 0) return;
    std::string h = FormatHash(ComputeFnv1a64(bytecode, len));
    std::lock_guard<std::mutex> lk(m_mutex);
    m_psHashes[ps] = std::move(h);
}

void ShaderTracker::RegisterVertexShader(ID3D11VertexShader* vs, const void* bytecode, size_t len) {
    if (!vs || !bytecode || len == 0) return;
    std::string h = FormatHash(ComputeFnv1a64(bytecode, len));
    std::lock_guard<std::mutex> lk(m_mutex);
    m_vsHashes[vs] = std::move(h);
}

void ShaderTracker::OnPSSetShader(ID3D11PixelShader* ps) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!ps) {
        m_boundPs.clear();
        return;
    }
    auto it = m_psHashes.find(ps);
    if (it != m_psHashes.end()) {
        m_boundPs = it->second;
    } else {
        char buf[20];
        std::snprintf(buf, sizeof(buf), "ps_%08x", static_cast<unsigned int>(reinterpret_cast<uintptr_t>(ps) & 0xFFFFFFFFu));
        m_boundPs = buf;
    }
    m_curFramePsSet.insert(m_boundPs);
}

void ShaderTracker::OnVSSetShader(ID3D11VertexShader* vs) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!vs) {
        m_boundVs.clear();
        return;
    }
    auto it = m_vsHashes.find(vs);
    if (it != m_vsHashes.end()) {
        m_boundVs = it->second;
    } else {
        char buf[20];
        std::snprintf(buf, sizeof(buf), "vs_%08x", static_cast<unsigned int>(reinterpret_cast<uintptr_t>(vs) & 0xFFFFFFFFu));
        m_boundVs = buf;
    }
    m_curFrameVsSet.insert(m_boundVs);
}

void ShaderTracker::OnIASetIndexBuffer(ID3D11Buffer* ib, DXGI_FORMAT fmt) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!ib) {
        m_boundIb.clear();
        return;
    }
    D3D11_BUFFER_DESC desc = {};
    ib->GetDesc(&desc);
    uint64_t key = (static_cast<uint64_t>(desc.ByteWidth) << 16) ^ static_cast<uint64_t>(fmt) ^ (static_cast<uint64_t>(desc.BindFlags) << 40);
    char buf[24];
    std::snprintf(buf, sizeof(buf), "ib_%08llx", static_cast<unsigned long long>(key & 0xFFFFFFFFULL));
    m_boundIb = buf;
    m_curFrameIbSet.insert(m_boundIb);
}

void ShaderTracker::RegisterDx12Pso(
    ID3D12PipelineState* pso,
    const void* psBytecode, size_t psLen,
    const void* vsBytecode, size_t vsLen) {
    if (!pso) return;
    dx12PsoRegistered++;
    std::string psH = (psBytecode && psLen > 0) ? FormatHash(ComputeFnv1a64(psBytecode, psLen)) : "";
    std::string vsH = (vsBytecode && vsLen > 0) ? FormatHash(ComputeFnv1a64(vsBytecode, vsLen)) : "";
    std::lock_guard<std::mutex> lk(m_mutex);
    m_dx12PsoHashes[pso] = { std::move(psH), std::move(vsH) };
}

void ShaderTracker::OnDx12SetPipelineState(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso) {
    if (!cmdList) return;
    dx12SetPsoCalls++;
    std::lock_guard<std::mutex> lk(m_mutex);
    auto& st = m_dx12CmdStates[cmdList];
    if (!pso) {
        st.ps.clear();
        st.vs.clear();
        return;
    }
    auto it = m_dx12PsoHashes.find(pso);
    if (it != m_dx12PsoHashes.end()) {
        st.ps = it->second.first;
        st.vs = it->second.second;
    } else {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "pso_%08x", static_cast<unsigned int>(reinterpret_cast<uintptr_t>(pso) & 0xFFFFFFFFu));
        st.ps = buf;
        st.vs.clear();
    }

}

void ShaderTracker::OnDx12IASetIndexBuffer(ID3D12GraphicsCommandList* cmdList, const D3D12_INDEX_BUFFER_VIEW* view) {
    if (!cmdList) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    auto& st = m_dx12CmdStates[cmdList];
    if (!view || view->SizeInBytes == 0) {
        st.ib.clear();
        return;
    }
    uint64_t key = (static_cast<uint64_t>(view->SizeInBytes) << 8) ^ static_cast<uint64_t>(view->Format);
    char buf[24];
    std::snprintf(buf, sizeof(buf), "ib_%08llx", static_cast<unsigned long long>(key & 0xFFFFFFFFULL));
    st.ib = buf;

}

void ShaderTracker::OnDx12CommandListReset(ID3D12GraphicsCommandList* cmdList) {
    if (!cmdList) return;
    std::lock_guard<std::mutex> lk(m_mutex);
    m_dx12CmdStates.erase(cmdList);
}

bool ShaderTracker::EvalSkipLocked(const std::string& ps, const std::string& vs, const std::string& ib) {
    m_curDraws++;
    if (m_comparingOriginal) return false;

    bool skip = false;
    if (m_masterRulesEnabled) {
        if (!ps.empty() && m_blockedPs.count(ps)) skip = true;
        else if (!vs.empty() && m_blockedVs.count(vs)) skip = true;
        else if (!ib.empty() && m_blockedIb.count(ib)) skip = true;
    }

    if (!skip && m_huntingActive && !m_lockedHuntHash.empty()) {
        if (m_huntKind == 0 && ps == m_lockedHuntHash) skip = true;
        else if (m_huntKind == 1 && vs == m_lockedHuntHash) skip = true;
        else if (m_huntKind == 2 && ib == m_lockedHuntHash) skip = true;
    }

    if (skip) m_curSkipped++;
    return skip;
}

bool ShaderTracker::ShouldSkipCurrentDraw() {
    std::lock_guard<std::mutex> lk(m_mutex);
    return EvalSkipLocked(m_boundPs, m_boundVs, m_boundIb);
}

bool ShaderTracker::ShouldSkipDx12Draw(ID3D12GraphicsCommandList* cmdList) {
    dx12DrawCalls++;
    std::lock_guard<std::mutex> lk(m_mutex);
    auto it = m_dx12CmdStates.find(cmdList);
    if (it == m_dx12CmdStates.end()) {
        m_curDraws++;
        return false;
    }
    const auto& state = it->second;
    // Only offer shaders from actual draws, not compute passes or unused bindings.
    if (!state.ps.empty()) m_curFramePsSet.insert(state.ps);
    if (!state.vs.empty()) m_curFrameVsSet.insert(state.vs);
    if (!state.ib.empty()) m_curFrameIbSet.insert(state.ib);
    return EvalSkipLocked(state.ps, state.vs, state.ib);
}

void ShaderTracker::OnEndFrame(float deltaSec) {
    std::lock_guard<std::mutex> lk(m_mutex);

    // Some engines present more often than they record command lists.
    // Retain the last populated snapshot briefly across empty presents.
    if (isDx12Backend && m_curDraws == 0 && (m_emptySeconds += deltaSec) < 0.25f) {
        m_stats.drawCalls = m_stats.skippedDraws = 0;
        return;
    }
    if (m_curDraws) m_emptySeconds = 0.0f;
    m_snapshotPs.assign(m_curFramePsSet.begin(), m_curFramePsSet.end());
    m_snapshotVs.assign(m_curFrameVsSet.begin(), m_curFrameVsSet.end());
    m_snapshotIb.assign(m_curFrameIbSet.begin(), m_curFrameIbSet.end());
    std::sort(m_snapshotPs.begin(), m_snapshotPs.end());
    std::sort(m_snapshotVs.begin(), m_snapshotVs.end());
    std::sort(m_snapshotIb.begin(), m_snapshotIb.end());

    m_curFramePsSet.clear();
    m_curFrameVsSet.clear();
    m_curFrameIbSet.clear();

    m_stats.drawCalls = m_curDraws;
    m_stats.skippedDraws = m_curSkipped;
    m_stats.psCount = m_snapshotPs.size();
    m_stats.vsCount = m_snapshotVs.size();
    m_stats.ibCount = m_snapshotIb.size();
    if (deltaSec > 0.0001f) {
        float instFps = 1.0f / deltaSec;
        m_stats.fps = m_stats.fps > 0.0f ? (m_stats.fps * 0.9f + instFps * 0.1f) : instFps;
        m_stats.frameMs = deltaSec * 1000.0f;
    }
    m_curDraws = 0;
    m_curSkipped = 0;

    const auto& list = (m_huntKind == 0) ? m_snapshotPs : (m_huntKind == 1 ? m_snapshotVs : m_snapshotIb);
    if (!list.empty() && m_huntingActive) {
        if (!m_lockedHuntHash.empty()) {
            auto it = std::find(list.begin(), list.end(), m_lockedHuntHash);
            if (it != list.end()) {
                m_huntIndex = static_cast<int>(it - list.begin());
            } else {
                m_huntIndex = std::clamp(m_huntIndex, 0, static_cast<int>(list.size()) - 1);
                m_lockedHuntHash = list[m_huntIndex];
            }
        } else {
            m_huntIndex = std::clamp(m_huntIndex, 0, static_cast<int>(list.size()) - 1);
            m_lockedHuntHash = list[m_huntIndex];
        }
    }
}

void ShaderTracker::SyncSavedRules(const OverlayProfileData& profile) {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_masterRulesEnabled = profile.master_rules_enabled;
    m_blockedPs.clear();
    m_blockedVs.clear();
    m_blockedIb.clear();
    for (const auto& r : profile.hidden_rules) {
        if (!r.enabled || r.hash.empty()) continue;
        if (r.kind == "VS") m_blockedVs.insert(r.hash);
        else if (r.kind == "IB") m_blockedIb.insert(r.hash);
        else m_blockedPs.insert(r.hash);
    }
}

void ShaderTracker::SetHuntKind(int kind) {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_huntKind = std::clamp(kind, 0, 2);
    m_huntIndex = 0;
    m_lockedHuntHash.clear();
    const auto& list = (m_huntKind == 0) ? m_snapshotPs : (m_huntKind == 1 ? m_snapshotVs : m_snapshotIb);
    if (m_huntingActive && !list.empty()) {
        m_lockedHuntHash = list[0];
    }
}

void ShaderTracker::StepPrev() {
    std::lock_guard<std::mutex> lk(m_mutex);
    const auto& list = (m_huntKind == 0) ? m_snapshotPs : (m_huntKind == 1 ? m_snapshotVs : m_snapshotIb);
    if (list.empty()) return;
    m_comparingOriginal = false;
    if (!m_huntingActive) {
        m_huntingActive = true;
        m_huntIndex = static_cast<int>(list.size()) - 1;
    } else {
        m_huntIndex = (m_huntIndex <= 0) ? static_cast<int>(list.size()) - 1 : (m_huntIndex - 1);
    }
    m_lockedHuntHash = list[m_huntIndex];
}

void ShaderTracker::StepNext() {
    std::lock_guard<std::mutex> lk(m_mutex);
    const auto& list = (m_huntKind == 0) ? m_snapshotPs : (m_huntKind == 1 ? m_snapshotVs : m_snapshotIb);
    if (list.empty()) return;
    m_comparingOriginal = false;
    if (!m_huntingActive) {
        m_huntingActive = true;
        m_huntIndex = 0;
    } else {
        m_huntIndex = (m_huntIndex + 1) % static_cast<int>(list.size());
    }
    m_lockedHuntHash = list[m_huntIndex];
}

void ShaderTracker::ResetHunt() {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_huntingActive = false;
    m_comparingOriginal = false;
    m_lockedHuntHash.clear();
    m_huntIndex = 0;
}

void ShaderTracker::ToggleCompareOriginal() {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_comparingOriginal = !m_comparingOriginal;
}

size_t ShaderTracker::GetCurrentListSize() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_huntKind == 0) return m_snapshotPs.size();
    if (m_huntKind == 1) return m_snapshotVs.size();
    return m_snapshotIb.size();
}

std::string ShaderTracker::GetCurrentHash() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_huntingActive ? m_lockedHuntHash : std::string();
}

FrameStats ShaderTracker::GetStats() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_stats;
}
