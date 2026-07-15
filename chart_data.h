#pragma once
#include <vector>
#include <string>

// Одна сделка из CSV-файла биржи.
// Ожидаемый формат столбцов (заголовок пропускается автоматически):
// timestamp,symbol,side,size,price,tickDirection,trdMatchID,grossValue,
// homeNotional,foreignNotional,RPI
// Используются только timestamp, side, size, price — остальное не нужно
// для построения свечей и парсится/пропускается без сохранения.
struct Trade
{
    double timestamp = 0; // unix-время в секундах (нормализовано, см. .cpp)
    double size = 0;
    double price = 0;
    char side = 0; // первый символ поля side: 'B' (Buy) или 'S' (Sell)
};

// Тиковая свеча: строится не по времени, а по фиксированному числу сделок.
struct Candle
{
    double open = 0, high = 0, low = 0, close = 0;
    double volume = 0;
    double startTs = 0, endTs = 0;
    int tradeCount = 0;
};

// Читает CSV-файл сделок биржи целиком в память и парсит нужные поля.
// Возвращает false и текст ошибки в errorMsg, если файл не удалось
// открыть/прочитать или в нём не нашлось ни одной валидной строки.
bool LoadTradesFromCsv(const std::wstring& path,
                        std::vector<Trade>& outTrades,
                        std::wstring& errorMsg);

// Группирует сделки в тиковые свечи по tradesPerCandle сделок в каждой.
// Последняя свеча может содержать меньше сделок, если их не хватает на
// полную группу.
std::vector<Candle> BuildTickCandles(const std::vector<Trade>& trades,
                                      int tradesPerCandle);
