#define WIN32_LEAN_AND_MEAN
#define NOMINMAX   // иначе windows.h определит макросы min/max и сломает std::min/std::max
#include <windows.h>
#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM / GET_WHEEL_DELTA_WPARAM
#include <commdlg.h>   // GetOpenFileNameW
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>
#include <string>
#include <algorithm>

#include "chart_data.h"
#include "chart_view.h"
#include "chart_model.h"
#include "renderer.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "comdlg32.lib")

namespace
{
    constexpr UINT ID_FILE_OPEN = 1001;
    constexpr UINT ID_FILE_EXIT = 1002;

    Renderer* g_renderer = nullptr;
    ChartModel* g_model = nullptr;
    ChartViewport* g_viewport = nullptr;

    bool g_dragging = false;
    int g_dragStartX = 0;
    double g_dragStartFirstVisible = 0;

    std::atomic<bool> g_loading{false};

    // Статус-строка пишется из фонового потока загрузки, читается из
    // главного потока при рендере — короткий мьютекс на std::wstring,
    // чтобы не ловить рванье строки при одновременном чтении/записи.
    std::mutex g_statusMutex;
    std::wstring g_statusText;

    void SetStatus(const std::wstring& s)
    {
        std::lock_guard<std::mutex> lock(g_statusMutex);
        g_statusText = s;
    }

    std::wstring GetStatus()
    {
        std::lock_guard<std::mutex> lock(g_statusMutex);
        return g_statusText;
    }

    // Выполняется в фоновом потоке — не блокирует UI на больших файлах.
    // Viewport здесь намеренно не трогаем (см. chart_model.h) — главный
    // поток сам сделает ScrollToEnd() через ConsumeJustLoaded().
    void LoadFileAsync(std::wstring path)
    {
        SetStatus(L"Загрузка файла...");

        std::vector<Trade> trades;
        std::wstring error;
        if (!LoadTradesFromCsv(path, trades, error))
        {
            SetStatus(L"Ошибка: " + error);
            g_loading.store(false, std::memory_order_release);
            return;
        }

        std::vector<Candle> candles = BuildTickCandles(trades, ChartModel::kTradesPerCandle);
        g_model->SetCandles(std::move(candles));

        SetStatus(L"");
        g_loading.store(false, std::memory_order_release);
    }

    void OpenFileDialog(HWND hwnd)
    {
        if (g_loading.load(std::memory_order_acquire))
            return; // предыдущая загрузка ещё не завершилась

        wchar_t fileName[MAX_PATH] = L"";

        OPENFILENAMEW ofn = {};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"CSV файлы (*.csv)\0*.csv\0Все файлы (*.*)\0*.*\0";
        ofn.lpstrFile = fileName;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        ofn.lpstrTitle = L"Открыть файл сделок";

        if (GetOpenFileNameW(&ofn))
        {
            g_loading.store(true, std::memory_order_release);
            std::thread(LoadFileAsync, std::wstring(fileName)).detach();
        }
    }

    HMENU CreateAppMenu()
    {
        HMENU hMenuBar = CreateMenu();
        HMENU hFileMenu = CreatePopupMenu();

        AppendMenuW(hFileMenu, MF_STRING, ID_FILE_OPEN, L"Открыть...\tCtrl+O");
        AppendMenuW(hFileMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hFileMenu, MF_STRING, ID_FILE_EXIT, L"Выход");

        AppendMenuW(hMenuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(hFileMenu), L"Файл");
        return hMenuBar;
    }

    LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_SIZE:
            if (g_renderer && g_viewport)
            {
                g_renderer->Resize(LOWORD(lParam), HIWORD(lParam));
                g_viewport->SetChartWidthPx(g_renderer->PlotWidthPx());
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
            case ID_FILE_OPEN: OpenFileDialog(hwnd); return 0;
            case ID_FILE_EXIT: PostMessage(hwnd, WM_CLOSE, 0, 0); return 0;
            }
            break;

        // Масштабирование колёсиком мыши, зум вокруг курсора — как в TradingView
        case WM_MOUSEWHEEL:
            if (g_viewport && g_renderer)
            {
                POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                ScreenToClient(hwnd, &pt);
                float plotW = g_renderer->PlotWidthPx();
                float pivot = plotW > 0 ? std::clamp(pt.x / plotW, 0.0f, 1.0f) : 0.5f;
                g_viewport->Zoom(GET_WHEEL_DELTA_WPARAM(wParam), pivot);
            }
            return 0;

        // Панорамирование перетаскиванием ЛКМ
        case WM_LBUTTONDOWN:
            if (g_viewport)
            {
                g_dragging = true;
                g_dragStartX = GET_X_LPARAM(lParam);
                g_dragStartFirstVisible = g_viewport->FirstVisible();
                SetCapture(hwnd);
            }
            return 0;

        case WM_MOUSEMOVE:
            if (g_dragging && g_viewport)
            {
                int dx = GET_X_LPARAM(lParam) - g_dragStartX;
                double deltaCandles = -dx / static_cast<double>(g_viewport->CandleWidthPx());
                g_viewport->SetFirstVisible(g_dragStartFirstVisible + deltaCandles);
            }
            return 0;

        case WM_LBUTTONUP:
            g_dragging = false;
            ReleaseCapture();
            return 0;

        case WM_KEYDOWN:
            if (wParam == 'O' && (GetKeyState(VK_CONTROL) & 0x8000))
            {
                OpenFileDialog(hwnd);
                return 0;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int)
{
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"CandleChartWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    HMENU hMenu = CreateAppMenu();

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Candle Chart \u2014 тиковые свечи (Direct2D)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 760,
        nullptr, hMenu, hInst, nullptr);
    ShowWindow(hwnd, SW_SHOW);

    Renderer renderer;
    if (!renderer.Init(hwnd))
    {
        MessageBoxW(hwnd, L"Не удалось инициализировать D3D11/Direct2D", L"Ошибка", MB_OK);
        return -1;
    }

    ChartModel model;
    ChartViewport viewport;
    viewport.SetChartWidthPx(renderer.PlotWidthPx());

    g_renderer = &renderer;
    g_model = &model;
    g_viewport = &viewport;

    std::vector<Candle> snapshot;

    MSG msg = {};
    while (msg.message != WM_QUIT)
    {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else
        {
            if (model.IsDirty())
            {
                model.SnapshotInto(snapshot);
                viewport.SetCandleCount(snapshot.size());
                if (model.ConsumeJustLoaded())
                    viewport.ScrollToEnd();
            }

            renderer.Render(snapshot, viewport, GetStatus());
        }
    }

    return 0;
}
