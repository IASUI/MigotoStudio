#pragma once
#include <d3d11.h>
#include <d3d12.h>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <mutex>
#include <atomic>

#include "profile_store.h"

struct FrameStats {
    float fps = 0.0f;
    float frameMs = 0.0f;
    uint32_t drawCalls = 0;
    uint32_t skippedDraws = 0;
    size_t psCount = 0;
    size_t vsCount = 0;
    size_t ibCount = 0;
};

struct CmdListBoundState {
    std::string ps;
    std::string vs;
    std::string ib;
};

class ShaderTracker {
public:
    static uint64_t ComputeFnv1a64(const void* data, size_t len);
    static std::string FormatHash(uint64_t h);

    // DX11 hooks
    void RegisterPixelShader(ID3D11PixelShader* ps, const void* bytecode, size_t len);
    void RegisterVertexShader(ID3D11VertexShader* vs, const void* bytecode, size_t len);
    void OnPSSetShader(ID3D11PixelShader* ps);
    void OnVSSetShader(ID3D11VertexShader* vs);
    void OnIASetIndexBuffer(ID3D11Buffer* ib, DXGI_FORMAT fmt);
    bool ShouldSkipCurrentDraw();

    // DX12 hooks (multi-threaded command list safe)
    void RegisterDx12Pso(ID3D12PipelineState* pso, const void* psBytecode, size_t psLen, const void* vsBytecode, size_t vsLen);
    void OnDx12SetPipelineState(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso);
    void OnDx12IASetIndexBuffer(ID3D12GraphicsCommandList* cmdList, const D3D12_INDEX_BUFFER_VIEW* view);
    bool ShouldSkipDx12Draw(ID3D12GraphicsCommandList* cmdList);
    void OnDx12CommandListReset(ID3D12GraphicsCommandList* cmdList);

    void OnEndFrame(float deltaSec);
    void SyncSavedRules(const OverlayProfileData& profile);

    // Hunting controls
    void SetHuntKind(int kind); // 0=PS, 1=VS, 2=IB
    int GetHuntKind() const { return m_huntKind; }
    void StepPrev();
    void StepNext();
    void ResetHunt();
    void ToggleCompareOriginal();
    bool IsHuntingActive() const { return m_huntingActive; }
    bool IsComparingOriginal() const { return m_comparingOriginal; }

    size_t GetCurrentListSize() const;
    int GetCurrentIndex() const { return m_huntIndex; }
    std::string GetCurrentHash() const;
    FrameStats GetStats() const;

    // Extra real-time render switches
    bool wireframeMode = false;
    bool showMiniFpsHud = false;
    bool isDx12Backend = false;

    // DX12 hook diagnostics (shown in the panel so a silent hook failure is never invisible again)
    std::atomic<uint32_t> dx12PsoRegistered{0};
    std::atomic<uint32_t> dx12SetPsoCalls{0};
    std::atomic<uint32_t> dx12DrawCalls{0};

private:
    bool EvalSkipLocked(const std::string& ps, const std::string& vs, const std::string& ib);

    mutable std::mutex m_mutex;

    std::unordered_map<const void*, std::string> m_psHashes;
    std::unordered_map<const void*, std::string> m_vsHashes;
    std::unordered_map<const void*, std::pair<std::string, std::string>> m_dx12PsoHashes; // pso -> (psHash, vsHash)
    std::unordered_map<const void*, CmdListBoundState> m_dx12CmdStates;

    std::string m_boundPs;
    std::string m_boundVs;
    std::string m_boundIb;

    std::unordered_set<std::string> m_curFramePsSet;
    std::unordered_set<std::string> m_curFrameVsSet;
    std::unordered_set<std::string> m_curFrameIbSet;

    std::vector<std::string> m_snapshotPs;
    std::vector<std::string> m_snapshotVs;
    std::vector<std::string> m_snapshotIb;

    bool m_masterRulesEnabled = true;
    std::unordered_set<std::string> m_blockedPs;
    std::unordered_set<std::string> m_blockedVs;
    std::unordered_set<std::string> m_blockedIb;

    int m_huntKind = 0;
    int m_huntIndex = 0;
    bool m_huntingActive = false;
    bool m_comparingOriginal = false;
    std::string m_lockedHuntHash;

    float m_emptySeconds = 0.0f;
    uint32_t m_curDraws = 0;
    uint32_t m_curSkipped = 0;
    FrameStats m_stats;
};
