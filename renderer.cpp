#include "renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

using Microsoft::WRL::ComPtr;

namespace
{
    // Округляет "сырой" шаг сетки до красивого числа вида 1/2/5 * 10^n —
    // тот же приём, что дают графики TradingView для подписей цены.
    double NiceStep(double rawStep)
    {
        if (rawStep <= 0) return 1.0;
        double exponent = std::floor(std::log10(rawStep));
        double base = std::pow(10.0, exponent);
        double fraction = rawStep / base;
        double niceFraction = fraction <= 1.0 ? 1.0 : fraction <= 2.0 ? 2.0 : fraction <= 5.0 ? 5.0 : 10.0;
        return niceFraction * base;
    }
}

bool Renderer::Init(HWND hwnd)
{
    hwnd_ = hwnd;
    RECT rc; GetClientRect(hwnd, &rc);
    width_ = rc.right - rc.left;
    height_ = rc.bottom - rc.top;

    DXGI_SWAP_CHAIN_DESC1 scDesc = {};
    scDesc.Width = width_;
    scDesc.Height = height_;
    scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.SampleDesc.Count = 1;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL fl;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        nullptr, 0, D3D11_SDK_VERSION, &d3dDevice_, &fl, &d3dContext_)))
        return false;

    ComPtr<IDXGIDevice> dxgiDevice;
    d3dDevice_.As(&dxgiDevice);
    ComPtr<IDXGIAdapter> adapter;
    dxgiDevice->GetAdapter(&adapter);
    ComPtr<IDXGIFactory2> factory;
    adapter->GetParent(IID_PPV_ARGS(&factory));

    if (FAILED(factory->CreateSwapChainForHwnd(d3dDevice_.Get(), hwnd, &scDesc, nullptr, nullptr, &swapChain_)))
        return false;

    D2D1_FACTORY_OPTIONS opts = {};
#ifdef _DEBUG
    opts.debugLevel = D2D1_DEBUG_LEVEL_INFORMATION;
#endif
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts,
        reinterpret_cast<void**>(d2dFactory_.GetAddressOf()))))
        return false;

    ComPtr<ID2D1Device> d2dDevice;
    if (FAILED(d2dFactory_->CreateDevice(dxgiDevice.Get(), &d2dDevice))) return false;
    if (FAILED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dContext_))) return false;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()))))
        return false;

    CreateBitmapTarget();
    CreateBrushesAndText();
    return true;
}

void Renderer::Resize(UINT w, UINT h)
{
    if (w == 0 || h == 0) return;
    width_ = w; height_ = h;

    d2dContext_->SetTarget(nullptr);
    swapChain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    CreateBitmapTarget();
}

void Renderer::CreateBitmapTarget()
{
    ComPtr<IDXGISurface> backBuffer;
    swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer));

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));

    ComPtr<ID2D1Bitmap1> bitmap;
    d2dContext_->CreateBitmapFromDxgiSurface(backBuffer.Get(), &props, &bitmap);
    d2dContext_->SetTarget(bitmap.Get());
}

void Renderer::CreateBrushesAndText()
{
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0x26A69A), &bullBrush_);   // зелёный
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0xEF5350), &bearBrush_);   // красный
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0x1E222D), &gridBrush_);
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0x787B86), &axisTextBrush_);
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF, 0.5f), &lastPriceBrush_);
    d2dContext_->CreateSolidColorBrush(D2D1::ColorF(0x9598A1), &statusBrush_);

    dwriteFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"ru-RU", &axisTextFormat_);
    axisTextFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    axisTextFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    dwriteFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"ru-RU", &timeAxisTextFormat_);
    timeAxisTextFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    timeAxisTextFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    dwriteFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"ru-RU", &statusTextFormat_);
    statusTextFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    statusTextFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

float Renderer::PriceToY(double price, double lo, double hi) const
{
    float plotHeight = static_cast<float>(height_) - kTimeAxisHeight;
    double range = std::max(hi - lo, 1e-9);
    float t = static_cast<float>((price - lo) / range);
    return plotHeight - t * (plotHeight - 20.0f) - 10.0f;
}

void Renderer::Render(const std::vector<Candle>& candles,
                       const ChartViewport& viewport,
                       const std::wstring& statusMessage)
{
    d2dContext_->BeginDraw();
    d2dContext_->Clear(D2D1::ColorF(0x0B0E11));

    if (candles.empty())
    {
        DrawStatus(statusMessage.empty()
            ? L"Файл не открыт \u2014 Файл \u2192 Открыть... (Ctrl+O)"
            : statusMessage);
    }
    else
    {
        size_t total = candles.size();
        size_t firstIdx = static_cast<size_t>(std::max(0.0, std::floor(viewport.FirstVisible())));
        firstIdx = std::min(firstIdx, total - 1);
        size_t lastIdx = static_cast<size_t>(std::min(
            static_cast<double>(total),
            std::ceil(viewport.FirstVisible() + viewport.VisibleCount()) + 1));
        lastIdx = std::max(lastIdx, firstIdx + 1);
        lastIdx = std::min(lastIdx, total);

        double lo = candles[firstIdx].low;
        double hi = candles[firstIdx].high;
        for (size_t i = firstIdx; i < lastIdx; ++i)
        {
            lo = std::min(lo, candles[i].low);
            hi = std::max(hi, candles[i].high);
        }
        double pad = (hi - lo) * 0.08;
        if (pad <= 0) pad = std::max(hi * 0.001, 1e-6);
        lo -= pad; hi += pad;

        DrawCandles(candles, viewport, lo, hi);
        DrawPriceAxis(lo, hi);
        DrawTimeAxis(candles, viewport);

        if (!statusMessage.empty())
            DrawStatus(statusMessage);
    }

    d2dContext_->EndDraw();
    swapChain_->Present(1, 0);
}

void Renderer::DrawCandles(const std::vector<Candle>& candles, const ChartViewport& viewport,
                            double lo, double hi)
{
    float candleW = viewport.CandleWidthPx();
    float bodyW = std::max(1.0f, candleW * 0.7f);
    size_t total = candles.size();
    double first = viewport.FirstVisible();
    float plotWidth = static_cast<float>(width_) - kPriceAxisWidth;

    for (size_t i = 0; i < total; ++i)
    {
        float x = static_cast<float>((static_cast<double>(i) - first) * candleW);
        if (x + candleW < 0) continue;
        if (x > plotWidth) break;

        const Candle& c = candles[i];
        bool bull = c.close >= c.open;
        ID2D1SolidColorBrush* brush = bull ? bullBrush_.Get() : bearBrush_.Get();

        float xCenter = x + candleW / 2.0f;
        float yHigh = PriceToY(c.high, lo, hi);
        float yLow = PriceToY(c.low, lo, hi);
        float yOpen = PriceToY(c.open, lo, hi);
        float yClose = PriceToY(c.close, lo, hi);
        float yTop = std::min(yOpen, yClose);
        float yBot = std::max(yOpen, yClose);

        // фитиль
        d2dContext_->DrawLine(D2D1::Point2F(xCenter, yHigh), D2D1::Point2F(xCenter, yLow), brush, 1.0f);

        // тело свечи
        D2D1_RECT_F body = D2D1::RectF(xCenter - bodyW / 2, yTop, xCenter + bodyW / 2, std::max(yBot, yTop + 1.0f));
        d2dContext_->FillRectangle(body, brush);
    }

    // Линия текущей (последней) цены — как в TradingView
    const Candle& last = candles.back();
    float y = PriceToY(last.close, lo, hi);
    d2dContext_->DrawLine(D2D1::Point2F(0, y), D2D1::Point2F(plotWidth, y), lastPriceBrush_.Get(), 1.0f);
}

void Renderer::DrawPriceAxis(double lo, double hi)
{
    if (hi <= lo) return;

    float plotWidth = static_cast<float>(width_) - kPriceAxisWidth;
    const int desiredLines = 8;
    double step = NiceStep((hi - lo) / desiredLines);
    double firstLine = std::ceil(lo / step) * step;

    int decimals = (step >= 1.0) ? 0 : (step >= 0.1 ? 1 : 2);

    for (double price = firstLine; price <= hi; price += step)
    {
        float y = PriceToY(price, lo, hi);
        d2dContext_->DrawLine(D2D1::Point2F(0, y), D2D1::Point2F(plotWidth, y), gridBrush_.Get(), 1.0f);

        wchar_t buf[32];
        swprintf_s(buf, L"%.*f", decimals, price);

        D2D1_RECT_F labelRect = D2D1::RectF(plotWidth + 4, y - 8, static_cast<float>(width_), y + 8);
        d2dContext_->DrawText(buf, static_cast<UINT32>(wcslen(buf)), axisTextFormat_.Get(), labelRect, axisTextBrush_.Get());
    }
}

void Renderer::DrawTimeAxis(const std::vector<Candle>& candles, const ChartViewport& viewport)
{
    float plotWidth = static_cast<float>(width_) - kPriceAxisWidth;
    float y = static_cast<float>(height_) - kTimeAxisHeight;

    d2dContext_->DrawLine(D2D1::Point2F(0, y), D2D1::Point2F(plotWidth, y), gridBrush_.Get(), 1.0f);

    float candleW = viewport.CandleWidthPx();
    double first = viewport.FirstVisible();
    size_t total = candles.size();

    const float labelStepPx = 130.0f;
    for (float x = labelStepPx / 2; x < plotWidth; x += labelStepPx)
    {
        double idxD = first + x / candleW;
        if (idxD < 0 || idxD >= static_cast<double>(total)) continue;
        size_t idx = static_cast<size_t>(idxD);

        time_t t = static_cast<time_t>(candles[idx].startTs);
        tm localTm{};
        localtime_s(&localTm, &t);

        wchar_t buf[32];
        swprintf_s(buf, L"%02d:%02d:%02d", localTm.tm_hour, localTm.tm_min, localTm.tm_sec);

        D2D1_RECT_F rect = D2D1::RectF(x - 40, y + 2, x + 40, static_cast<float>(height_));
        d2dContext_->DrawText(buf, static_cast<UINT32>(wcslen(buf)), timeAxisTextFormat_.Get(), rect, axisTextBrush_.Get());
    }
}

void Renderer::DrawStatus(const std::wstring& text)
{
    D2D1_RECT_F rect = D2D1::RectF(0, 0, static_cast<float>(width_) - kPriceAxisWidth, static_cast<float>(height_) - kTimeAxisHeight);
    d2dContext_->DrawText(text.c_str(), static_cast<UINT32>(text.size()), statusTextFormat_.Get(), rect, statusBrush_.Get());
}
