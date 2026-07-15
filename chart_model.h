#pragma once
#include <vector>
#include <mutex>
#include <atomic>
#include "chart_data.h"

// Данные графика (свечи), разделяемые между фоновым потоком загрузки CSV
// и главным потоком. Viewport (зум/скролл) сюда намеренно не входит — он
// живёт и меняется только в главном потоке.
class ChartModel
{
public:
    // Сколько сделок в одной тиковой свече. Поменять здесь, если нужно
    // другое агрегирование (например, 50 или 500 сделок на свечу).
    static constexpr int kTradesPerCandle = 10000;

    // Вызывается из фонового потока после успешного парсинга CSV.
    void SetCandles(std::vector<Candle> candles)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        candles_ = std::move(candles);
        dirty_.store(true, std::memory_order_release);
        justLoaded_.store(true, std::memory_order_release);
    }

    // Вызывается из главного потока перед рендером.
    void SnapshotInto(std::vector<Candle>& out)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        out = candles_;
        dirty_.store(false, std::memory_order_release);
    }

    bool IsDirty() const { return dirty_.load(std::memory_order_acquire); }

    // Возвращает true один раз сразу после загрузки нового файла — сигнал
    // главному потоку сделать viewport.ScrollToEnd().
    bool ConsumeJustLoaded() { return justLoaded_.exchange(false, std::memory_order_acq_rel); }

private:
    std::mutex mutex_;
    std::vector<Candle> candles_;
    std::atomic<bool> dirty_{false};
    std::atomic<bool> justLoaded_{false};
};
