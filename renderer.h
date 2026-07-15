#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX   // иначе windows.h (через d3d11.h) определит макросы min/max
                   // и сломает std::min/std::max/std::clamp во всех .cpp,
                   // которые подключают этот заголовок
#include <d3d11.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include "chart_data.h"
#include "chart_view.h"

// D3D11 swap chain + Direct2D device context поверх него (тот же путь, что
// использует Win2D под капотом) + DirectWrite для подписей осей.
class Renderer
{
public:
    bool Init(HWND hwnd);
    void Resize(UINT w, UINT h);

    // statusMessage: если не пусто — показывается поверх графика (например
    // "Загрузка файла..."); если candles пуст — показывается по центру как
    // единственный контент кадра.
    void Render(const std::vector<Candle>& candles,
                const ChartViewport& viewport,
                const std::wstring& statusMessage);

    // Ширина области графика в пикселях без учёта правой шкалы цены —
    // именно столько "видит" ChartViewport при расчёте зума/скролла.
    float PlotWidthPx() const
    {
        return static_cast<float>(width_) > kPriceAxisWidth
            ? static_cast<float>(width_) - kPriceAxisWidth
            : 0.0f;
    }

    static constexpr float kPriceAxisWidth = 80.0f;
    static constexpr float kTimeAxisHeight = 24.0f;

private:
    void CreateBitmapTarget();
    void CreateBrushesAndText();
    void DrawCandles(const std::vector<Candle>& candles, const ChartViewport& viewport, double lo, double hi);
    void DrawPriceAxis(double lo, double hi);
    void DrawTimeAxis(const std::vector<Candle>& candles, const ChartViewport& viewport);
    void DrawStatus(const std::wstring& text);
    float PriceToY(double price, double lo, double hi) const;

    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dContext_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;

    Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dContext_;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> axisTextFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> timeAxisTextFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> statusTextFormat_;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bullBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bearBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> gridBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> axisTextBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> lastPriceBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> statusBrush_;

    HWND hwnd_ = nullptr;
    UINT width_ = 0, height_ = 0;
};
