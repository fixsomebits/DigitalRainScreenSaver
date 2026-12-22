// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "settings.h"

using Microsoft::WRL::ComPtr;

// Process-wide Direct2D / DirectWrite factories.
class Graphics {
public:
    static bool Init();
    static void Shutdown();
    static ID2D1Factory* D2D();
    static IDWriteFactory* DWrite();
};

// The "digital rain" animation rendered into one window (a monitor or the preview box).
// It consists of one to three layers (back to front); the front layer also carries the
// falling and large messages.
class MatrixView {
public:
    MatrixView(HWND hwnd, const Settings& settings, bool preview, unsigned seed);
    ~MatrixView();

    MatrixView(const MatrixView&) = delete;
    MatrixView& operator=(const MatrixView&) = delete;

    void Resize(UINT width, UINT height);
    void Update(double dt);
    void Render();

private:
    static constexpr int kLevels = 6;          // palette levels, 0 = darkest ... 5 = leading character
    static constexpr uint16_t kNoGlyph = 0xFFFF;
    static constexpr int kGlowTrail = kLevels;     // atlas block of the trail glow
    static constexpr int kGlowHead = kLevels + 1;  // atlas block of the leading-character glow

    struct Drop {
        float head = 0.0f;       // row position of the leading character (fractional)
        float speed = 0.0f;      // rows per second
        float length = 0.0f;     // trail length in rows
        float brightness = 1.0f; // 0..1, gives some depth
        int lastRow = -1;        // last row the head has written a new character into
        int message = -1;        // index into messages_, -1 = none
        int msgOffset = 0;       // first character of the message shown by this drop
        int msgLength = 0;       // number of message characters shown by this drop
        int msgRow = 0;          // grid row of the first message character
    };

    struct Glint {
        int cell = 0;
        float time = 0.0f;
        float duration = 0.3f;
    };

    struct Layer {
        // configuration
        float scale = 1.0f;       // character size factor
        float speedScale = 1.0f;
        float brightness = 1.0f;  // overall brightness of the layer
        float densityScale = 1.0f;
        float afterglow = 1.0f;   // 0 = none
        bool front = false;

        // layout
        float fontPx = 20.0f;
        int cellW = 16, cellH = 22, cols = 0, rows = 0, offsetX = 0;
        float baseSpeed = 20.0f, baseTrail = 20.0f, spawnRate = 0.5f;
        double mutationRate = 0.0, mutationAccu = 0.0;

        // simulation state
        std::vector<uint16_t> grid;               // glyph per cell
        std::vector<std::vector<Drop>> columns;
        std::vector<float> residual;              // afterglow per cell
        std::vector<float> lum;                   // brightness of this frame (0..1)
        std::vector<float> headAlpha;             // overlay of the leading-character tint
        std::vector<uint16_t> override_;          // message glyph or kNoGlyph
        std::vector<Glint> glints;

        // glyph atlas: CPU masks (rebuilt on layout changes) and GPU bitmaps (per device)
        int atlasCell = 32, atlasCols = 1, atlasW = 0, atlasH = 0;
        std::vector<uint8_t> glyphMask, glowMask;
        // One bitmap holds all blocks (so Direct2D can batch the draw calls):
        // blocks 0..kLevels-1 = palette levels, kGlowTrail / kGlowHead = glow versions.
        ComPtr<ID2D1Bitmap> atlas;
        bool hasGlow = false;
    };

    void BuildGlyphs();
    void BuildLayers();
    void LayoutLayer(Layer& layer);
    bool BuildMasks(Layer& layer);
    HRESULT CreateDeviceResources();
    void DiscardDeviceResources();
    HRESULT UploadAtlases(Layer& layer);
    HRESULT CreateGrain();

    void UpdateLayer(Layer& layer, float dt);
    void SpawnDrop(Layer& layer, int col);
    void SpawnMessage(Layer& layer);
    uint16_t RandomGlyph();
    float Rand(float lo, float hi);
    int RandInt(int lo, int hi); // inclusive
    double NextMessageDelay();
    void Prewarm();

    void RenderLayer(Layer& layer, bool isFront);
    void DrawCell(Layer& layer, int block, int cell, uint16_t glyph, float opacity);
    D2D1_COLOR_F LevelColor(int level) const;

    // Large messages: text written across the screen with highlighted rain characters.
    bool BuildLargeMask(const Layer& layer, const std::wstring& text);
    void UpdateLarge(double dt);
    float LargeAlpha() const;

    HWND hwnd_;
    Settings settings_;
    bool preview_;
    std::mt19937 rng_;
    UINT width_ = 0, height_ = 0;

    // Glyphs: [0, randomGlyphCount_) are the random rain glyphs, message glyphs follow.
    std::vector<std::wstring> glyphs_;
    std::vector<bool> glyphMirrored_;
    uint16_t randomGlyphCount_ = 0;
    uint16_t spaceGlyph_ = 0;
    std::vector<std::vector<uint16_t>> messages_;
    std::wstring fontFamily_;

    std::vector<Layer> layers_; // back to front; the last one is the front layer

    double messageTimer_ = 0.0;
    std::vector<std::wstring> largeTexts_;
    std::vector<float> largeMask_;  // per cell of the front layer, 0..1
    double largeTimer_ = 0.0;
    double largeTime_ = -1.0;       // time since the current one started, < 0 = none
    int lastLarge_ = -1;

    // Device resources
    ComPtr<ID2D1HwndRenderTarget> rt_;
    ComPtr<ID2D1BitmapBrush> grainBrush_;
};
