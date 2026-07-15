#include "chart_data.h"
#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace
{
    // Возвращает [begin, end) очередного поля, начиная с cur; сдвигает cur
    // за запятую (или до stop, если это последнее поле в строке).
    std::pair<const char*, const char*> NextField(const char*& cur, const char* stop)
    {
        const char* comma = static_cast<const char*>(memchr(cur, ',', stop - cur));
        const char* fieldEnd = comma ? comma : stop;
        const char* fieldStart = cur;
        cur = comma ? comma + 1 : stop;
        return { fieldStart, fieldEnd };
    }

    // Некоторые биржи отдают unix-время в мс или мкс вместо секунд с
    // плавающей точкой — на всякий случай нормализуем по порядку величины.
    double NormalizeTimestamp(double ts)
    {
        if (ts > 1e14) return ts / 1e6; // микросекунды
        if (ts > 1e11) return ts / 1e3; // миллисекунды
        return ts;                      // уже секунды
    }
}

bool LoadTradesFromCsv(const std::wstring& path,
                        std::vector<Trade>& outTrades,
                        std::wstring& errorMsg)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        errorMsg = L"Не удалось открыть файл";
        return false;
    }

    file.seekg(0, std::ios::end);
    const size_t fileSize = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    std::string buffer(fileSize, '\0');
    file.read(buffer.data(), static_cast<std::streamsize>(fileSize));
    file.close();

    outTrades.clear();
    outTrades.reserve(fileSize / 60 + 16); // грубая оценка ~60 байт на строку

    const char* p = buffer.data();
    const char* end = p + buffer.size();

    // Пропускаем строку заголовка
    if (const char* firstNl = static_cast<const char*>(memchr(p, '\n', end - p)))
        p = firstNl + 1;

    while (p < end)
    {
        const char* lineStart = p;
        const char* nl = static_cast<const char*>(memchr(p, '\n', end - p));
        const char* lineEnd = nl ? nl : end;

        if (lineEnd > lineStart)
        {
            const char* cur = lineStart;
            auto tsField    = NextField(cur, lineEnd); // timestamp
            NextField(cur, lineEnd);                   // symbol (пропускаем)
            auto sideField  = NextField(cur, lineEnd);  // side
            auto sizeField  = NextField(cur, lineEnd);  // size
            auto priceField = NextField(cur, lineEnd);  // price

            if (tsField.second > tsField.first && priceField.second > priceField.first)
            {
                Trade t;
                t.timestamp = NormalizeTimestamp(std::strtod(tsField.first, nullptr));
                t.size = std::strtod(sizeField.first, nullptr);
                t.price = std::strtod(priceField.first, nullptr);
                t.side = (sideField.second > sideField.first) ? *sideField.first : 0;
                outTrades.push_back(t);
            }
        }

        p = nl ? nl + 1 : end;
    }

    if (outTrades.empty())
    {
        errorMsg = L"В файле не найдено ни одной сделки — проверьте формат CSV";
        return false;
    }

    // Некоторые биржевые экспорты идут от новых сделок к старым — если так,
    // разворачиваем, чтобы график шёл слева (старые) направо (новые).
    if (outTrades.front().timestamp > outTrades.back().timestamp)
        std::reverse(outTrades.begin(), outTrades.end());

    return true;
}

std::vector<Candle> BuildTickCandles(const std::vector<Trade>& trades,
                                      int tradesPerCandle)
{
    std::vector<Candle> candles;
    if (trades.empty() || tradesPerCandle <= 0)
        return candles;

    candles.reserve(trades.size() / static_cast<size_t>(tradesPerCandle) + 1);

    for (size_t i = 0; i < trades.size(); i += static_cast<size_t>(tradesPerCandle))
    {
        size_t groupEnd = std::min(i + static_cast<size_t>(tradesPerCandle), trades.size());

        Candle c;
        c.open = trades[i].price;
        c.close = trades[groupEnd - 1].price;
        c.high = trades[i].price;
        c.low = trades[i].price;
        c.startTs = trades[i].timestamp;
        c.endTs = trades[groupEnd - 1].timestamp;
        c.tradeCount = static_cast<int>(groupEnd - i);

        for (size_t j = i; j < groupEnd; ++j)
        {
            c.high = std::max(c.high, trades[j].price);
            c.low = std::min(c.low, trades[j].price);
            c.volume += trades[j].size;
        }

        candles.push_back(c);
    }

    return candles;
}
