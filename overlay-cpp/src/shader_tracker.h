#pragma once
#include <d3d11.h>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <mutex>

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

class ShaderTracker {
public:
    static uint64_t ComputeFnv1a64(const void* data, size_t len);
    static std::string FormatHash(uint64_t h);

    void RegisterPixelShader(ID3D11PixelShader* ps, const void* bytecode, size_t len);
    void RegisterVertexShader(ID3D11VertexShader* vs, const void* bytecode, size_t len);

    void OnPSSetShader(ID3D11PixelShader* ps);
    void OnVSSetShader(ID3D11VertexShader* vs);
    void OnIASetIndexBuffer(ID3D11Buffer* ib, DXGI_FORMAT fmt);

    bool ShouldSkipCurrentDraw();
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
    bool skipAllBlendedDraws = false;

private:
    mutable std::mutex m_mutex;

    std::unordered_map<const void*, std::string> m_psHashes;
    std::unordered_map<const void*, std::string> m_vsHashes;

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

    uint32_t m_curDraws = 0;
    uint32_t m_curSkipped = 0;
    FrameStats m_stats;
};
