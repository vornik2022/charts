#pragma once
#include <algorithm>
#include <cstddef>

// Состояние области просмотра графика: масштаб (ширина одной свечи в
// пикселях) и позиция скролла (дробный индекс первой видимой свечи — для
// плавности при зуме/панорамировании).
//
// Трогается только из главного (UI/render) потока — там же, где приходят
// сообщения мыши/колёсика — поэтому никакой синхронизации внутри не нужно.
class ChartViewport
{
public:
    void SetChartWidthPx(float w)
    {
        chartWidthPx_ = w;
        RecalcVisibleCount();
    }

    void SetCandleCount(size_t count)
    {
        totalCandles_ = count;
        Clamp();
    }

    // Прокрутить к самым последним (правым) свечам — вызывается после
    // загрузки нового файла.
    void ScrollToEnd()
    {
        firstVisible_ = std::max(0.0, static_cast<double>(totalCandles_) - visibleCount_);
    }

    void SetFirstVisible(double v)
    {
        firstVisible_ = v;
        Clamp();
    }

    void Pan(double deltaCandles)
    {
        firstVisible_ += deltaCandles;
        Clamp();
    }

    // delta — знак/сила прокрутки колёсика (например, GET_WHEEL_DELTA_WPARAM),
    // pivotXFraction — точка под курсором (0..1 по ширине графика), вокруг
    // которой происходит зум, как в TradingView (курсор "держит" цену/время).
    void Zoom(int delta, float pivotXFraction)
    {
        double candleUnderCursor = firstVisible_ + pivotXFraction * visibleCount_;

        float factor = delta > 0 ? 1.15f : 1.0f / 1.15f;
        candleWidthPx_ = std::clamp(candleWidthPx_ * factor, 1.0f, 60.0f);
        RecalcVisibleCount();

        firstVisible_ = candleUnderCursor - pivotXFraction * visibleCount_;
        Clamp();
    }

    double FirstVisible() const { return firstVisible_; }
    double VisibleCount() const { return visibleCount_; }
    float CandleWidthPx() const { return candleWidthPx_; }
    size_t TotalCandles() const { return totalCandles_; }

private:
    void RecalcVisibleCount()
    {
        visibleCount_ = chartWidthPx_ > 0 ? chartWidthPx_ / candleWidthPx_ : 100.0;
        Clamp();
    }

    void Clamp()
    {
        double maxFirst = std::max(0.0, static_cast<double>(totalCandles_) - visibleCount_);
        firstVisible_ = std::clamp(firstVisible_, 0.0, maxFirst);
    }

    double firstVisible_ = 0.0;
    double visibleCount_ = 100.0;
    float candleWidthPx_ = 6.0f;
    float chartWidthPx_ = 1000.0f;
    size_t totalCandles_ = 0;
};
