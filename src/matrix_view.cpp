// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#include "matrix_view.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <wincodec.h>

namespace {

ID2D1Factory* g_d2d = nullptr;
IDWriteFactory* g_dwrite = nullptr;

constexpr int kMaxDropsPerColumn = 3;
constexpr int kMaxAtlasSize = 4096;
constexpr float kAfterglowSeconds = 2.5f; // time constant of the afterglow
constexpr int kGrainSize = 128;

D2D1_COLOR_F ToColorF(COLORREF c, float mixWhite) {
    auto ch = [mixWhite](BYTE v) {
        const float f = v / 255.0f;
        return f + (1.0f - f) * mixWhite;
    };
    return D2D1::ColorF(ch(GetRValue(c)), ch(GetGValue(c)), ch(GetBValue(c)), 1.0f);
}

bool IsKatakana(wchar_t ch) { return ch >= 0xFF66 && ch <= 0xFF9D; }

std::wstring PickFontFamily(CharSet cs) {
    static const wchar_t* const kJapanese[] = {L"MS Gothic", L"Yu Gothic UI", L"Meiryo UI", L"Yu Gothic",
                                               L"Meiryo", L"MS UI Gothic", L"Consolas"};
    static const wchar_t* const kLatin[] = {L"Consolas", L"Lucida Console", L"Courier New"};

    const bool japanese = (cs == CharSet::Classic || cs == CharSet::Katakana);
    const wchar_t* const* list = japanese ? kJapanese : kLatin;
    const size_t count = japanese ? std::size(kJapanese) : std::size(kLatin);

    ComPtr<IDWriteFontCollection> fonts;
    if (g_dwrite && SUCCEEDED(g_dwrite->GetSystemFontCollection(&fonts, FALSE))) {
        for (size_t i = 0; i < count; ++i) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(list[i], &index, &exists)) && exists) return list[i];
        }
    }
    // DirectWrite font fallback will still find glyphs for missing characters.
    return list[0];
}

// Split a message into display cells. Surrogate pairs stay together.
std::vector<std::wstring> SplitIntoCells(const std::wstring& text) {
    std::vector<std::wstring> cells;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t ch = text[i];
        if (ch < 0x20) continue; // control characters
        if (IS_HIGH_SURROGATE(ch) && i + 1 < text.size() && IS_LOW_SURROGATE(text[i + 1])) {
            cells.push_back(text.substr(i, 2));
            ++i;
        } else if (!IS_LOW_SURROGATE(ch)) {
            cells.emplace_back(1, ch);
        }
    }
    return cells;
}

constexpr double kLargeFadeIn = 1.0;
constexpr double kLargeFadeOut = 1.5;

float SmoothStep(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::wstring PickLargeFont() {
    static const wchar_t* const kFonts[] = {L"Arial Black", L"Arial", L"Segoe UI", L"Tahoma"};
    ComPtr<IDWriteFontCollection> fonts;
    if (g_dwrite && SUCCEEDED(g_dwrite->GetSystemFontCollection(&fonts, FALSE))) {
        for (const wchar_t* f : kFonts) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(f, &index, &exists)) && exists) return f;
        }
    }
    return L"Arial";
}

std::wstring Trim(const std::wstring& s) {
    const size_t a = s.find_first_not_of(L" \t");
    if (a == std::wstring::npos) return L"";
    const size_t b = s.find_last_not_of(L" \t");
    return s.substr(a, b - a + 1);
}


// Box blur of a single-channel image (in place), used for the glow atlas.
void BoxBlur(std::vector<float>& img, int w, int h, int r) {
    std::vector<float> tmp(img.size());
    const float norm = 1.0f / (2 * r + 1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int k = -r; k <= r; ++k) sum += img[static_cast<size_t>(y) * w + std::clamp(x + k, 0, w - 1)];
            tmp[static_cast<size_t>(y) * w + x] = sum * norm;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float sum = 0.0f;
            for (int k = -r; k <= r; ++k) sum += tmp[static_cast<size_t>(std::clamp(y + k, 0, h - 1)) * w + x];
            img[static_cast<size_t>(y) * w + x] = sum * norm;
        }
}

D2D1_COLOR_F Scale(const D2D1_COLOR_F& c, float f) { return D2D1::ColorF(c.r * f, c.g * f, c.b * f, 1.0f); }

D2D1_COLOR_F Mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1.0f);
}

} // namespace

// ---------------------------------------------------------------------------
// Graphics
// ---------------------------------------------------------------------------

bool Graphics::Init() {
    if (!g_d2d && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2d))) return false;
    if (!g_dwrite && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                reinterpret_cast<IUnknown**>(&g_dwrite))))
        return false;
    return true;
}

void Graphics::Shutdown() {
    if (g_dwrite) { g_dwrite->Release(); g_dwrite = nullptr; }
    if (g_d2d) { g_d2d->Release(); g_d2d = nullptr; }
}

ID2D1Factory* Graphics::D2D() { return g_d2d; }
IDWriteFactory* Graphics::DWrite() { return g_dwrite; }


// ---------------------------------------------------------------------------
// MatrixView
// ---------------------------------------------------------------------------

MatrixView::MatrixView(HWND hwnd, const Settings& settings, bool preview, unsigned seed)
    : hwnd_(hwnd), settings_(settings), preview_(preview), rng_(seed) {
    BuildGlyphs();

    if (settings_.largeEnabled) {
        for (int m = 0; m < kMaxMessages; ++m) {
            if (!settings_.largeOn[m]) continue;
            std::wstring text = Trim(settings_.largeMessages[m]);
            if (text.size() > static_cast<size_t>(kMaxMessageLength)) text.resize(kMaxMessageLength);
            if (!text.empty()) largeTexts_.push_back(text);
        }
    }

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    width_ = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
    height_ = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
    BuildLayers();

    messageTimer_ = Rand(1.0f, 3.0f);
    largeTimer_ = Rand(3.0f, 6.0f); // first one shortly after the start
}

MatrixView::~MatrixView() { DiscardDeviceResources(); }

float MatrixView::Rand(float lo, float hi) {
    std::uniform_real_distribution<float> d(lo, hi);
    return d(rng_);
}

int MatrixView::RandInt(int lo, int hi) {
    if (hi <= lo) return lo;
    std::uniform_int_distribution<int> d(lo, hi);
    return d(rng_);
}

uint16_t MatrixView::RandomGlyph() {
    return static_cast<uint16_t>(RandInt(0, static_cast<int>(randomGlyphCount_) - 1));
}

double MatrixView::NextMessageDelay() {
    const double perMinute = MessagesPerMinute(settings_.messageFrequency);
    const double mean = 60.0 / perMinute;
    std::exponential_distribution<double> d(1.0 / mean);
    return std::max(0.4, d(rng_));
}

void MatrixView::BuildGlyphs() {
    std::wstring chars;
    std::wstring kana;
    for (wchar_t ch = 0xFF66; ch <= 0xFF9D; ++ch) kana += ch;

    switch (settings_.charSet) {
    case CharSet::Classic: chars = kana + L"0123456789:.\"=*+-<>|Z"; break;
    case CharSet::Katakana: chars = kana; break;
    case CharSet::LatinDigits: chars = L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; break;
    case CharSet::Binary: chars = L"01"; break;
    case CharSet::Hex: chars = L"0123456789ABCDEF"; break;
    default: chars = kana; break;
    }

    glyphs_.clear();
    glyphMirrored_.clear();
    for (wchar_t ch : chars) {
        glyphs_.emplace_back(1, ch);
        glyphMirrored_.push_back(settings_.mirrored && IsKatakana(ch));
    }
    randomGlyphCount_ = static_cast<uint16_t>(glyphs_.size());

    // Message glyphs are never mirrored, so the text stays readable.
    std::map<std::wstring, uint16_t> lookup;
    auto glyphFor = [&](const std::wstring& cell) -> uint16_t {
        auto it = lookup.find(cell);
        if (it != lookup.end()) return it->second;
        const uint16_t idx = static_cast<uint16_t>(glyphs_.size());
        glyphs_.push_back(cell);
        glyphMirrored_.push_back(false);
        lookup.emplace(cell, idx);
        return idx;
    };
    spaceGlyph_ = glyphFor(L" ");

    messages_.clear();
    if (settings_.messagesEnabled) {
        for (int m = 0; m < kMaxMessages; ++m) {
            if (!settings_.messageOn[m]) continue;
            std::wstring text = Trim(settings_.messages[m]);
            if (text.empty()) continue;
            if (text.size() > static_cast<size_t>(kMaxMessageLength)) text.resize(kMaxMessageLength);
            std::vector<uint16_t> seq;
            for (const auto& cell : SplitIntoCells(text)) seq.push_back(glyphFor(cell));
            if (!seq.empty()) messages_.push_back(std::move(seq));
        }
    }

    fontFamily_ = PickFontFamily(settings_.charSet);
}


void MatrixView::BuildLayers() {
    layers_.clear();
    if (settings_.depthLayers && !preview_) {
        // Background layers: smaller, slower and darker characters give an impression of depth.
        Layer back;
        back.scale = 0.55f;
        back.speedScale = 0.55f;
        back.brightness = 0.24f;
        back.densityScale = 0.55f;
        back.afterglow = 0.0f;
        layers_.push_back(back);

        Layer mid;
        mid.scale = 0.75f;
        mid.speedScale = 0.75f;
        mid.brightness = 0.45f;
        mid.densityScale = 0.7f;
        mid.afterglow = 0.4f;
        layers_.push_back(mid);
    }
    Layer front;
    front.front = true;
    layers_.push_back(front);

    for (auto& layer : layers_) {
        LayoutLayer(layer);
        BuildMasks(layer);
    }
    largeMask_.clear();
    largeTime_ = -1.0;
    Prewarm();
}

void MatrixView::LayoutLayer(Layer& L) {
    // Character size is defined for a 1080-line screen and scales with the resolution.
    float px = settings_.charSize * static_cast<float>(height_) / 1080.0f * L.scale;
    if (preview_) px = std::max(px, 7.0f);
    L.fontPx = std::clamp(px, 5.0f, 160.0f);

    L.cellH = std::max(4, static_cast<int>(std::lround(L.fontPx * 1.12f)));
    L.cellW = std::max(3, static_cast<int>(std::lround(L.fontPx * 0.80f)));
    L.cols = std::max(1, static_cast<int>(width_) / L.cellW);
    L.rows = std::max(1, (static_cast<int>(height_) + L.cellH - 1) / L.cellH);
    L.offsetX = (static_cast<int>(width_) - L.cols * L.cellW) / 2;

    const size_t cells = static_cast<size_t>(L.cols) * L.rows;
    L.grid.resize(cells);
    for (auto& g : L.grid) g = RandomGlyph();
    L.columns.assign(L.cols, {});
    L.residual.assign(cells, 0.0f);
    L.lum.assign(cells, 0.0f);
    L.headAlpha.assign(cells, 0.0f);
    L.override_.assign(cells, kNoGlyph);
    L.glints.clear();

    // Speed in screen heights per second, so it looks the same on every resolution.
    L.baseSpeed = L.rows * static_cast<float>(SpeedScreensPerSecond(settings_.speed)) * L.speedScale;
    L.baseTrail = std::max(4.0f, L.rows * (0.10f + settings_.trailLength * 0.065f));
    L.spawnRate = (0.06f + settings_.density * 0.085f) * L.densityScale;
    // Random changes all over the grid (most changes happen in the lit trails, see UpdateLayer).
    L.mutationRate = static_cast<double>(cells) * settings_.mutation * 0.004;
    L.mutationAccu = 0.0;
}

// Renders all glyphs in white into a CPU bitmap and derives the blurred glow mask from it.
bool MatrixView::BuildMasks(Layer& L) {
    L.glyphMask.clear();
    L.glowMask.clear();
    if (!Graphics::D2D() || !Graphics::DWrite()) return false;

    const int n = static_cast<int>(glyphs_.size());
    L.atlasCell = std::max(6, static_cast<int>(std::ceil(L.fontPx * 2.0f)));
    L.atlasCols = std::clamp(kMaxAtlasSize / L.atlasCell, 1, std::max(1, n));
    const int atlasRows = (n + L.atlasCols - 1) / L.atlasCols;
    L.atlasW = L.atlasCols * L.atlasCell;
    L.atlasH = atlasRows * L.atlasCell;

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return false;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(L.atlasW, L.atlasH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)))
        return false;
    ComPtr<ID2D1RenderTarget> target;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    if (FAILED(Graphics::D2D()->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target))) return false;

    // Bold characters are a little larger and use the bold face (or DirectWrite's emboldening).
    const float size = settings_.boldChars ? L.fontPx * 1.06f : L.fontPx;
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(Graphics::DWrite()->CreateTextFormat(
            fontFamily_.c_str(), nullptr, settings_.boldChars ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &format)))
        return false;
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush))) return false;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    const float cs = static_cast<float>(L.atlasCell);
    for (int i = 0; i < n; ++i) {
        const float x = static_cast<float>((i % L.atlasCols) * L.atlasCell);
        const float y = static_cast<float>((i / L.atlasCols) * L.atlasCell);
        const D2D1_RECT_F cell = D2D1::RectF(x, y, x + cs, y + cs);
        if (glyphMirrored_[i])
            target->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(x + cs * 0.5f, y + cs * 0.5f)));
        else
            target->SetTransform(D2D1::Matrix3x2F::Identity());
        target->PushAxisAlignedClip(cell, D2D1_ANTIALIAS_MODE_ALIASED);
        target->DrawText(glyphs_[i].c_str(), static_cast<UINT32>(glyphs_[i].size()), format.Get(), cell, brush.Get(),
                         D2D1_DRAW_TEXT_OPTIONS_NONE);
        target->PopAxisAlignedClip();
        // Faux bold: draw a second time shifted by a fraction of a pixel.
        if (settings_.boldChars && L.fontPx >= 9.0f) {
            const float dx = std::max(0.6f, L.fontPx * 0.035f);
            target->SetTransform(glyphMirrored_[i]
                                     ? D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(x + cs * 0.5f, y + cs * 0.5f)) *
                                           D2D1::Matrix3x2F::Translation(dx, 0.0f)
                                     : D2D1::Matrix3x2F::Translation(dx, 0.0f));
            target->PushAxisAlignedClip(cell, D2D1_ANTIALIAS_MODE_ALIASED);
            target->DrawText(glyphs_[i].c_str(), static_cast<UINT32>(glyphs_[i].size()), format.Get(), cell,
                             brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
            target->PopAxisAlignedClip();
        }
    }
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    if (FAILED(target->EndDraw())) return false;

    WICRect rect{0, 0, L.atlasW, L.atlasH};
    ComPtr<IWICBitmapLock> lock;
    if (FAILED(bitmap->Lock(&rect, WICBitmapLockRead, &lock))) return false;
    UINT stride = 0, bufSize = 0;
    BYTE* data = nullptr;
    if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&bufSize, &data)) || !data) return false;

    L.glyphMask.resize(static_cast<size_t>(L.atlasW) * L.atlasH);
    for (int y = 0; y < L.atlasH; ++y)
        for (int x = 0; x < L.atlasW; ++x)
            L.glyphMask[static_cast<size_t>(y) * L.atlasW + x] = data[static_cast<size_t>(y) * stride + x * 4 + 3];

    // Glow: blur every atlas cell separately (no bleeding into the neighbours) and boost it.
    L.glowMask.assign(L.glyphMask.size(), 0);
    const int radius = std::max(1, static_cast<int>(std::lround(L.fontPx * 0.20f)));
    std::vector<float> buf(static_cast<size_t>(L.atlasCell) * L.atlasCell);
    for (int i = 0; i < n; ++i) {
        const int ox = (i % L.atlasCols) * L.atlasCell;
        const int oy = (i / L.atlasCols) * L.atlasCell;
        for (int y = 0; y < L.atlasCell; ++y)
            for (int x = 0; x < L.atlasCell; ++x)
                buf[static_cast<size_t>(y) * L.atlasCell + x] =
                    L.glyphMask[static_cast<size_t>(oy + y) * L.atlasW + ox + x] / 255.0f;
        for (int pass = 0; pass < 3; ++pass) BoxBlur(buf, L.atlasCell, L.atlasCell, radius);
        for (int y = 0; y < L.atlasCell; ++y)
            for (int x = 0; x < L.atlasCell; ++x) {
                const float v = std::min(1.0f, buf[static_cast<size_t>(y) * L.atlasCell + x] * 2.6f);
                L.glowMask[static_cast<size_t>(oy + y) * L.atlasW + ox + x] = static_cast<uint8_t>(v * 255.0f + 0.5f);
            }
    }
    return true;
}

D2D1_COLOR_F MatrixView::LevelColor(int level) const {
    const D2D1_COLOR_F base = ToColorF(settings_.Color(), 0.0f);
    const D2D1_COLOR_F white = D2D1::ColorF(1, 1, 1, 1);
    const D2D1_COLOR_F bright = Mix(base, white, 0.42f);
    const D2D1_COLOR_F head = settings_.brightHeads ? Mix(base, white, 0.88f) : bright;
    if (!settings_.colorGradient) return level >= 5 ? head : (level == 4 ? bright : base);

    // The dark end of the gradient is shifted slightly towards blue/cyan, as in the film.
    const D2D1_COLOR_F cool = D2D1::ColorF(base.r * 0.85f, base.g * 0.9f + base.b * 0.1f,
                                           std::min(1.0f, base.b * 0.8f + base.g * 0.25f), 1.0f);
    switch (level) {
    case 0: return Scale(Mix(base, cool, 0.7f), 0.30f);
    case 1: return Scale(Mix(base, cool, 0.4f), 0.52f);
    case 2: return Scale(base, 0.78f);
    case 3: return base;
    case 4: return bright;
    default: return head;
    }
}

// Writes a mask tinted with a color as premultiplied BGRA pixels into one block of the atlas.
static void TintBlock(std::vector<uint32_t>& pixels, size_t offset, const std::vector<uint8_t>& mask,
                      const D2D1_COLOR_F& color) {
    const float r = color.r * 255.0f, g = color.g * 255.0f, b = color.b * 255.0f;
    for (size_t i = 0; i < mask.size(); ++i) {
        const float a = mask[i] / 255.0f;
        pixels[offset + i] = (static_cast<uint32_t>(mask[i]) << 24) | (static_cast<uint32_t>(r * a + 0.5f) << 16) |
                             (static_cast<uint32_t>(g * a + 0.5f) << 8) | static_cast<uint32_t>(b * a + 0.5f);
    }
}

HRESULT MatrixView::UploadAtlases(Layer& L) {
    L.atlas.Reset();
    L.hasGlow = false;
    if (!rt_ || L.glyphMask.empty()) return E_FAIL;

    // Glow blocks only if they fit into the maximum texture size.
    const UINT maxSize = std::min<UINT>(rt_->GetMaximumBitmapSize(), 8192);
    int blocks = kLevels + 2;
    if (settings_.glow <= 0 || static_cast<UINT>(blocks * L.atlasH) > maxSize) blocks = kLevels;
    if (static_cast<UINT>(blocks * L.atlasH) > maxSize || static_cast<UINT>(L.atlasW) > maxSize) return E_FAIL;

    const size_t blockSize = static_cast<size_t>(L.atlasW) * L.atlasH;
    std::vector<uint32_t> pixels(blockSize * blocks);
    for (int k = 0; k < kLevels; ++k) TintBlock(pixels, blockSize * k, L.glyphMask, LevelColor(k));
    if (blocks > kLevels) {
        TintBlock(pixels, blockSize * kGlowTrail, L.glowMask, LevelColor(3));
        TintBlock(pixels, blockSize * kGlowHead, L.glowMask, LevelColor(4));
        L.hasGlow = true;
    }
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    return rt_->CreateBitmap(D2D1::SizeU(L.atlasW, L.atlasH * blocks), pixels.data(), L.atlasW * 4, props, &L.atlas);
}

// Tile of fine noise: a little darkening plus a few faint colored specks.
HRESULT MatrixView::CreateGrain() {
    grainBrush_.Reset();
    std::vector<uint32_t> pixels(static_cast<size_t>(kGrainSize) * kGrainSize);
    const D2D1_COLOR_F c = LevelColor(1);
    for (auto& p : pixels) {
        const float u = Rand(0.0f, 1.0f);
        if (u < 0.5f) {
            p = static_cast<uint32_t>(Rand(0.0f, 60.0f)) << 24; // black, partly transparent
        } else if (u < 0.62f) {
            const float a = Rand(0.0f, 16.0f) / 255.0f;
            p = (static_cast<uint32_t>(a * 255.0f) << 24) | (static_cast<uint32_t>(c.r * a * 255.0f) << 16) |
                (static_cast<uint32_t>(c.g * a * 255.0f) << 8) | static_cast<uint32_t>(c.b * a * 255.0f);
        } else {
            p = 0;
        }
    }
    ComPtr<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    HRESULT hr = rt_->CreateBitmap(D2D1::SizeU(kGrainSize, kGrainSize), pixels.data(), kGrainSize * 4, props, &bmp);
    if (FAILED(hr)) return hr;
    return rt_->CreateBitmapBrush(
        bmp.Get(), D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
                                               D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR),
        &grainBrush_);
}

HRESULT MatrixView::CreateDeviceResources() {
    if (rt_) return S_OK;
    if (!Graphics::D2D()) return E_FAIL;

    // 96 DPI: one DIP equals one physical pixel; the process is per-monitor DPI aware.
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        96.0f, 96.0f);
    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(width_, height_), D2D1_PRESENT_OPTIONS_IMMEDIATELY);

    HRESULT hr = Graphics::D2D()->CreateHwndRenderTarget(props, hwndProps, &rt_);
    if (FAILED(hr)) {
        // No usable GPU (e.g. some remote / virtual sessions): fall back to software rendering.
        D2D1_RENDER_TARGET_PROPERTIES sw = props;
        sw.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        hr = Graphics::D2D()->CreateHwndRenderTarget(sw, hwndProps, &rt_);
        if (FAILED(hr)) return hr;
    }
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    for (auto& layer : layers_) {
        hr = UploadAtlases(layer);
        if (FAILED(hr)) {
            DiscardDeviceResources();
            return hr;
        }
    }
    if (settings_.filmGrain) CreateGrain(); // optional - ignore failures
    return S_OK;
}

void MatrixView::DiscardDeviceResources() {
    for (auto& layer : layers_) {
        layer.atlas.Reset();
        layer.hasGlow = false;
    }
    grainBrush_.Reset();
    rt_.Reset();
}

void MatrixView::Resize(UINT width, UINT height) {
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    BuildLayers();
    if (rt_) {
        if (FAILED(rt_->Resize(D2D1::SizeU(width_, height_)))) {
            DiscardDeviceResources();
            return;
        }
        for (auto& layer : layers_)
            if (FAILED(UploadAtlases(layer))) {
                DiscardDeviceResources();
                return;
            }
    }
}

void MatrixView::SpawnDrop(Layer& L, int col) {
    Drop d;
    d.head = -Rand(0.0f, 2.0f);
    d.speed = L.baseSpeed * Rand(0.6f, 1.4f);
    d.length = std::max(4.0f, L.baseTrail * Rand(0.6f, 1.4f));
    d.brightness = Rand(0.0f, 1.0f) < 0.3f ? Rand(0.5f, 0.75f) : Rand(0.8f, 1.0f);
    L.columns[col].push_back(d);
}

void MatrixView::SpawnMessage(Layer& L) {
    if (messages_.empty() || L.cols < 1 || L.rows < 3) return;

    // Prefer a message that is not visible at the moment.
    std::vector<bool> active(messages_.size(), false);
    for (const auto& col : L.columns)
        for (const auto& d : col)
            if (d.message >= 0) active[d.message] = true;
    std::vector<int> candidates;
    for (int i = 0; i < static_cast<int>(messages_.size()); ++i)
        if (!active[i]) candidates.push_back(i);
    if (candidates.empty()) return; // all messages are on screen - try again later
    const int msg = candidates[RandInt(0, static_cast<int>(candidates.size()) - 1)];
    const int len = static_cast<int>(messages_[msg].size());

    // Messages longer than the screen are word-wrapped and continued in further columns
    // (with one free column in between, so neighbouring parts do not run together).
    const int maxChunk = std::max(1, L.rows - 2);
    const auto& seq = messages_[msg];
    std::vector<std::pair<int, int>> chunks; // offset, length
    for (int pos = 0; pos < len;) {
        while (pos < len && seq[pos] == spaceGlyph_) ++pos;
        if (pos >= len) break;
        int end = std::min(len, pos + maxChunk);
        if (end < len && seq[end] != spaceGlyph_) {
            int cut = end - 1;
            while (cut > pos && seq[cut] != spaceGlyph_) --cut;
            if (cut > pos) end = cut;
        }
        int chunkEnd = end;
        while (chunkEnd > pos && seq[chunkEnd - 1] == spaceGlyph_) --chunkEnd;
        chunks.emplace_back(pos, chunkEnd - pos);
        pos = end;
    }
    if (chunks.empty()) return;
    const int span = static_cast<int>(chunks.size()) * 2 - 1;
    if (span > L.cols) return;

    // Prefer a place where the upper part of the columns is free.
    int startCol = -1;
    for (int attempt = 0; attempt < 40 && startCol < 0; ++attempt) {
        const int c = RandInt(0, L.cols - span);
        bool free = true;
        for (size_t k = 0; k < chunks.size() && free; ++k)
            for (const auto& d : L.columns[c + 2 * k])
                if (d.head - d.length < L.rows * 0.5f) { free = false; break; }
        // Keep a distance to other messages.
        for (int x = std::max(0, c - 2); x <= std::min(L.cols - 1, c + span + 1) && free; ++x)
            for (const auto& d : L.columns[x])
                if (d.message >= 0) { free = false; break; }
        if (free) startCol = c;
    }
    if (startCol < 0) startCol = RandInt(0, L.cols - span);

    const int startRow = (chunks.size() == 1) ? RandInt(0, std::max(0, L.rows - chunks[0].second - 1)) : 1;
    const float speed = L.baseSpeed * 0.8f;
    float delay = 0.0f;
    for (size_t k = 0; k < chunks.size(); ++k) {
        Drop d;
        d.message = msg;
        d.msgOffset = chunks[k].first;
        d.msgLength = chunks[k].second;
        d.msgRow = startRow;
        // Each following column starts writing when the previous one has finished.
        d.head = -1.0f - delay;
        delay += static_cast<float>(startRow + d.msgLength);
        d.speed = speed;
        d.length = std::max(L.baseTrail, d.msgLength * 1.6f + 8.0f);
        d.brightness = 1.0f;
        auto& drops = L.columns[startCol + 2 * k];
        if (static_cast<int>(drops.size()) >= kMaxDropsPerColumn) drops.erase(drops.begin());
        drops.push_back(d);
    }
}


// Simulates the screen for a few seconds, so it starts with a full screen of rain.
void MatrixView::Prewarm() {
    const float step = 1.0f / 20.0f;
    for (auto& L : layers_) {
        const float seconds = std::min(8.0f, 1.3f * L.rows / std::max(1.0f, L.baseSpeed * 0.6f));
        for (float t = 0.0f; t < seconds; t += step) UpdateLayer(L, step);
        L.glints.clear();
    }
}

void MatrixView::UpdateLayer(Layer& L, float dt) {
    const size_t cells = L.grid.size();
    const bool afterglow = settings_.afterglow && L.afterglow > 0.0f;
    const float decay = afterglow ? std::exp(-dt / kAfterglowSeconds) : 0.0f;
    const float afterglowLevel = 0.17f * L.afterglow;
    for (size_t i = 0; i < cells; ++i) {
        L.residual[i] *= decay;
        L.lum[i] = L.residual[i] * afterglowLevel;
        L.headAlpha[i] = 0.0f;
        L.override_[i] = kNoGlyph;
    }

    const float mutationScale = settings_.mutation / 4.0f; // 4 = default
    const bool smooth = settings_.smoothMotion;

    for (int c = 0; c < L.cols; ++c) {
        auto& drops = L.columns[c];
        for (auto& d : drops) {
            d.head += d.speed * dt;
            const int newRow = static_cast<int>(std::floor(d.head));
            while (d.lastRow < newRow) {
                ++d.lastRow;
                // The character below the head is chosen in advance, so it can fade in (smooth motion).
                const int next = d.lastRow + 1;
                if (next >= 0 && next < L.rows) L.grid[static_cast<size_t>(next) * L.cols + c] = RandomGlyph();
            }
        }
        drops.erase(std::remove_if(drops.begin(), drops.end(),
                                   [&L](const Drop& d) { return d.head - d.length > L.rows + 1.0f; }),
                    drops.end());

        // New drop when the top of the column is free.
        const bool topFree = drops.empty() || drops.back().head - drops.back().length > 2.0f;
        if (static_cast<int>(drops.size()) < kMaxDropsPerColumn && topFree && Rand(0.0f, 1.0f) < L.spawnRate * dt)
            SpawnDrop(L, c);

        for (const auto& d : drops) {
            const int headRow = static_cast<int>(std::floor(d.head));
            const float frac = d.head - headRow;
            const int top = std::max(0, static_cast<int>(std::ceil(d.head - d.length)));
            const int bottom = std::min(L.rows - 1, headRow);
            for (int r = top; r <= bottom; ++r) {
                const size_t idx = static_cast<size_t>(r) * L.cols + c;
                const float t = 1.0f - (d.head - r) / d.length;
                if (t <= 0.0f) continue;
                const bool isMsg = d.message >= 0 && r >= d.msgRow && r < d.msgRow + d.msgLength;
                if (!isMsg && L.override_[idx] != kNoGlyph) continue; // keep visible messages intact

                float b = (r == headRow) ? 1.0f : std::pow(t, 1.35f) * d.brightness;
                if (isMsg) {
                    L.override_[idx] = messages_[d.message][d.msgOffset + (r - d.msgRow)];
                    b = std::max(b, 0.75f);
                } else if (mutationScale > 0.0f) {
                    // Characters change mostly near the head and in the bright part of the trail.
                    const float rate = (r == headRow ? 9.0f : (b > 0.35f ? 2.5f * b : 0.0f)) * mutationScale;
                    if (rate > 0.0f && Rand(0.0f, 1.0f) < rate * dt) L.grid[idx] = RandomGlyph();
                }
                L.lum[idx] = std::max(L.lum[idx], b);
                L.residual[idx] = std::max(L.residual[idx], b);
            }

            // Leading character: bright tint, short afterglow above, fade-in below.
            if (headRow >= 0 && headRow < L.rows) L.headAlpha[static_cast<size_t>(headRow) * L.cols + c] = 1.0f;
            if (headRow - 1 >= 0 && headRow - 1 < L.rows) {
                float& a = L.headAlpha[static_cast<size_t>(headRow - 1) * L.cols + c];
                a = std::max(a, smooth ? 0.1f + 0.4f * (1.0f - frac) : 0.35f);
            }
            if (smooth && headRow + 1 >= 0 && headRow + 1 < L.rows) {
                const size_t idx = static_cast<size_t>(headRow + 1) * L.cols + c;
                L.headAlpha[idx] = std::max(L.headAlpha[idx], frac * 0.6f);
                L.lum[idx] = std::max(L.lum[idx], frac * 0.5f);
            }
        }
    }

    // Random character changes all over the grid.
    L.mutationAccu += L.mutationRate * dt;
    while (L.mutationAccu >= 1.0) {
        L.mutationAccu -= 1.0;
        L.grid[static_cast<size_t>(RandInt(0, static_cast<int>(cells) - 1))] = RandomGlyph();
    }

    // Glints: single characters flash up briefly.
    if (settings_.glints && L.brightness > 0.3f) {
        for (auto& g : L.glints) g.time += dt;
        L.glints.erase(std::remove_if(L.glints.begin(), L.glints.end(),
                                      [](const Glint& g) { return g.time >= g.duration; }),
                       L.glints.end());
        const float expected = static_cast<float>(cells) * 0.00025f * dt;
        int count = static_cast<int>(expected + Rand(0.0f, 1.0f));
        while (count-- > 0 && L.glints.size() < 64) {
            for (int attempt = 0; attempt < 6; ++attempt) {
                const int cell = RandInt(0, static_cast<int>(cells) - 1);
                if (L.lum[cell] < 0.15f) continue; // only visible characters
                L.glints.push_back({cell, 0.0f, Rand(0.25f, 0.6f)});
                break;
            }
        }
    }
}

void MatrixView::Update(double dt) {
    if (layers_.empty()) return;
    const float fdt = static_cast<float>(std::clamp(dt, 0.0, 0.1));
    for (auto& layer : layers_) UpdateLayer(layer, fdt);

    UpdateLarge(fdt);

    if (!messages_.empty()) {
        messageTimer_ -= fdt;
        if (messageTimer_ <= 0.0) {
            SpawnMessage(layers_.back());
            messageTimer_ = NextMessageDelay();
        }
    }
}

void MatrixView::DrawCell(Layer& L, int block, int cell, uint16_t glyph, float opacity) {
    if (opacity <= 0.01f || !L.atlas) return;
    const int c = cell % L.cols;
    const int r = cell / L.cols;
    // Glows use the whole atlas cell, characters only the inner part (less overdraw).
    const bool glow = block >= kLevels;
    const int size = glow ? L.atlasCell : std::min(L.atlasCell, static_cast<int>(std::ceil(L.fontPx * 1.4f)) + 2);
    const int inset = (L.atlasCell - size) / 2;
    const float sx = static_cast<float>((glyph % L.atlasCols) * L.atlasCell + inset);
    const float sy = static_cast<float>(block * L.atlasH + (glyph / L.atlasCols) * L.atlasCell + inset);
    const float cs = static_cast<float>(L.atlasCell);
    // Center the atlas cell on the grid cell (integer pixels -> 1:1 copy).
    const float dx = std::floor(L.offsetX + c * L.cellW + (L.cellW - cs) * 0.5f) + inset;
    const float dy = std::floor(r * L.cellH + (L.cellH - cs) * 0.5f) + inset;
    const float sz = static_cast<float>(size);
    rt_->DrawBitmap(L.atlas.Get(), D2D1::RectF(dx, dy, dx + sz, dy + sz), std::min(1.0f, opacity),
                    D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1::RectF(sx, sy, sx + sz, sy + sz));
}

void MatrixView::RenderLayer(Layer& L, bool isFront) {
    const int cells = static_cast<int>(L.grid.size());
    const float la = LargeAlpha();
    const bool largeActive = isFront && la > 0.0f && largeMask_.size() == L.grid.size();
    // While a large message is shown, the rest of the rain is dimmed a little.
    const float dim = 1.0f - 0.55f * la;
    auto dimAt = [&](int i) { return largeActive ? dim + (1.0f - dim) * largeMask_[i] : dim; };
    auto glyphAt = [&](int i) { return L.override_[i] != kNoGlyph ? L.override_[i] : L.grid[i]; };

    // Pass 1: glow
    const float glowK = settings_.glow / 10.0f * (isFront ? 1.0f : 0.6f);
    if (glowK > 0.0f && L.hasGlow) {
        for (int i = 0; i < cells; ++i) {
            const float b = L.lum[i] * L.brightness * dimAt(i);
            if (L.headAlpha[i] > 0.05f && isFront)
                DrawCell(L, kGlowHead, i, glyphAt(i), glowK * L.headAlpha[i] * 0.9f * dimAt(i));
            else if (L.headAlpha[i] > 0.05f)
                DrawCell(L, kGlowTrail, i, glyphAt(i), glowK * L.headAlpha[i] * 0.5f * L.brightness);
            else if (b > 0.35f)
                DrawCell(L, kGlowTrail, i, glyphAt(i), glowK * (b - 0.35f) / 0.65f * 0.75f);
        }
        if (largeActive)
            for (int i = 0; i < cells; ++i)
                if (largeMask_[i] > 0.3f) DrawCell(L, kGlowTrail, i, L.grid[i], glowK * la * largeMask_[i] * 0.6f);
    }

    // Pass 2: characters
    for (int i = 0; i < cells; ++i) {
        const float b = L.lum[i] * L.brightness * dimAt(i);
        if (b >= (isFront ? 0.02f : 0.035f)) {
            const uint16_t glyph = glyphAt(i);
            int level;
            float opacity;
            if (L.override_[i] != kNoGlyph) {
                level = 4; // messages stay bright and readable
                opacity = std::max(b, 0.6f);
            } else if (settings_.colorGradient) {
                level = b < 0.16f ? 0 : b < 0.34f ? 1 : b < 0.58f ? 2 : b < 0.86f ? 3 : 4;
                opacity = std::min(1.0f, 0.25f + b);
            } else {
                level = 3;
                opacity = b;
            }
            if (glyph != spaceGlyph_) DrawCell(L, level, i, glyph, opacity);
        }
        if (L.headAlpha[i] > 0.02f) {
            // Background layers get a softer leading character, so they do not sparkle.
            if (isFront)
                DrawCell(L, 5, i, glyphAt(i), L.headAlpha[i] * dimAt(i));
            else
                DrawCell(L, 3, i, glyphAt(i), L.headAlpha[i] * (L.brightness + 0.15f) * dimAt(i));
        }
    }

    // Large message: the characters inside the letters light up.
    if (largeActive) {
        for (int i = 0; i < cells; ++i) {
            const float m = largeMask_[i];
            if (m <= 0.02f) continue;
            DrawCell(L, 4, i, L.grid[i], la * m);
            if (m > 0.8f) DrawCell(L, 5, i, L.grid[i], la * 0.25f);
        }
    }

    // Glints
    for (const auto& g : L.glints) {
        const float p = std::sin(3.14159265f * g.time / g.duration) * (isFront ? 1.0f : 0.6f);
        if (glowK > 0.0f && L.hasGlow) DrawCell(L, kGlowHead, g.cell, glyphAt(g.cell), p * glowK);
        DrawCell(L, 5, g.cell, glyphAt(g.cell), p);
    }
}

void MatrixView::Render() {
    if (FAILED(CreateDeviceResources())) return;

    rt_->BeginDraw();
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    rt_->Clear(D2D1::ColorF(0, 0, 0, 1));

    for (size_t i = 0; i < layers_.size(); ++i) RenderLayer(layers_[i], i + 1 == layers_.size());

    // Film grain: the noise tile moves randomly every frame.
    if (grainBrush_) {
        grainBrush_->SetTransform(D2D1::Matrix3x2F::Translation(Rand(0.0f, static_cast<float>(kGrainSize)),
                                                               Rand(0.0f, static_cast<float>(kGrainSize))));
        rt_->FillRectangle(D2D1::RectF(0, 0, static_cast<float>(width_), static_cast<float>(height_)),
                           grainBrush_.Get());
    }

    const HRESULT hr = rt_->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) DiscardDeviceResources();
}

// ---------------------------------------------------------------------------
// Large messages
// ---------------------------------------------------------------------------

float MatrixView::LargeAlpha() const {
    if (largeTime_ < 0.0) return 0.0f;
    const double hold = settings_.largeDuration;
    double a;
    if (largeTime_ < kLargeFadeIn)
        a = largeTime_ / kLargeFadeIn;
    else if (largeTime_ < kLargeFadeIn + hold)
        a = 1.0;
    else
        a = 1.0 - (largeTime_ - kLargeFadeIn - hold) / kLargeFadeOut;
    return static_cast<float>(std::clamp(a, 0.0, 1.0));
}

void MatrixView::UpdateLarge(double dt) {
    if (largeTexts_.empty()) return;

    if (largeTime_ >= 0.0) {
        largeTime_ += dt;
        if (largeTime_ > kLargeFadeIn + settings_.largeDuration + kLargeFadeOut) {
            largeTime_ = -1.0;
            const double mean = 60.0 / LargeMessagesPerMinute(settings_.largeFrequency);
            std::exponential_distribution<double> d(1.0 / mean);
            largeTimer_ = std::max(1.0, d(rng_));
        }
        return;
    }

    largeTimer_ -= dt;
    if (largeTimer_ > 0.0) return;

    // Pick a text, avoiding the previous one when there is a choice.
    int pick = RandInt(0, static_cast<int>(largeTexts_.size()) - 1);
    if (largeTexts_.size() > 1 && pick == lastLarge_)
        pick = (pick + 1 + RandInt(0, static_cast<int>(largeTexts_.size()) - 2)) % static_cast<int>(largeTexts_.size());
    lastLarge_ = pick;

    if (BuildLargeMask(layers_.back(), largeTexts_[pick]))
        largeTime_ = 0.0;
    else
        largeTimer_ = 10.0; // rendering failed - try again later
}

// Renders the text in software into a small bitmap (one cell = sub x sub samples,
// corrected for the non-square cells) and converts the coverage into a per-cell mask.
bool MatrixView::BuildLargeMask(const Layer& L, const std::wstring& text) {
    if (!Graphics::D2D() || !Graphics::DWrite() || L.cols < 4 || L.rows < 3) return false;

    const int sub = 4;
    const UINT w = static_cast<UINT>(L.cols * sub);
    const UINT h = static_cast<UINT>(std::max(1L, std::lround(L.rows * sub * static_cast<float>(L.cellH) / L.cellW)));

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return false;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap))) return false;

    ComPtr<ID2D1RenderTarget> target;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    if (FAILED(Graphics::D2D()->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target))) return false;

    // Find the largest font size where every word fits the width and all lines fit the height.
    static const std::wstring family = PickLargeFont();
    const float maxW = w * 0.92f, maxH = h * 0.85f;
    std::vector<std::wstring> words;
    for (size_t pos = 0; pos < text.size();) {
        const size_t end = text.find(L' ', pos);
        const std::wstring word = text.substr(pos, end == std::wstring::npos ? std::wstring::npos : end - pos);
        if (!word.empty()) words.push_back(word);
        if (end == std::wstring::npos) break;
        pos = end + 1;
    }

    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    float size = h * 0.5f;
    for (int attempt = 0; attempt < 60 && size >= 4.0f; ++attempt, size *= 0.92f) {
        ComPtr<IDWriteTextFormat> format;
        if (FAILED(Graphics::DWrite()->CreateTextFormat(family.c_str(), nullptr, DWRITE_FONT_WEIGHT_BLACK,
                                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                                        L"en-us", &format)))
            return false;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

        bool wordsFit = true;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (const auto& word : words) {
            ComPtr<IDWriteTextLayout> wl;
            DWRITE_TEXT_METRICS wm{};
            if (FAILED(Graphics::DWrite()->CreateTextLayout(word.c_str(), static_cast<UINT32>(word.size()),
                                                            format.Get(), 100000.0f, 100000.0f, &wl)) ||
                FAILED(wl->GetMetrics(&wm)) || wm.width > maxW) {
                wordsFit = false;
                break;
            }
        }
        if (!wordsFit) continue;

        format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout.Reset();
        if (FAILED(Graphics::DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(),
                                                        maxW, static_cast<float>(h), &layout)) ||
            FAILED(layout->GetMetrics(&metrics)))
            return false;
        if (metrics.height <= maxH) break;
        layout.Reset();
    }
    if (!layout) return false;

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush))) return false;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    target->DrawTextLayout(D2D1::Point2F((w - maxW) * 0.5f, (h - metrics.height) * 0.5f), layout.Get(), brush.Get());
    if (FAILED(target->EndDraw())) return false;

    WICRect rect{0, 0, static_cast<INT>(w), static_cast<INT>(h)};
    ComPtr<IWICBitmapLock> lock;
    if (FAILED(bitmap->Lock(&rect, WICBitmapLockRead, &lock))) return false;
    UINT stride = 0, bufSize = 0;
    BYTE* data = nullptr;
    if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&bufSize, &data)) || !data) return false;

    largeMask_.assign(L.grid.size(), 0.0f);
    for (int r = 0; r < L.rows; ++r) {
        const UINT y0 = static_cast<UINT>(static_cast<double>(r) * h / L.rows);
        const UINT y1 = std::max(y0 + 1, static_cast<UINT>(static_cast<double>(r + 1) * h / L.rows));
        for (int c = 0; c < L.cols; ++c) {
            unsigned sum = 0, count = 0;
            for (UINT y = y0; y < y1 && y < h; ++y) {
                const BYTE* row = data + static_cast<size_t>(y) * stride;
                for (UINT x = c * sub; x < static_cast<UINT>((c + 1) * sub); ++x) {
                    sum += row[x * 4 + 3]; // alpha = coverage
                    ++count;
                }
            }
            const float coverage = count ? sum / (255.0f * count) : 0.0f;
            largeMask_[static_cast<size_t>(r) * L.cols + c] = SmoothStep(0.25f, 0.6f, coverage);
        }
    }
    return true;
}
