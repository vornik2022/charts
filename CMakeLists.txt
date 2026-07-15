cmake_minimum_required(VERSION 3.20)
project(CandleChart LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(CandleChart WIN32
    main.cpp
    chart_data.cpp
    renderer.cpp
)

# CMake, в отличие от мастера создания проекта в самой Visual Studio, не
# включает Unicode-charset по умолчанию. Без этого CreateWindowEx/WNDCLASSEX/
# MessageBox резолвятся в *A (ANSI) варианты, а L"..." строки в коде — это
# wchar_t*, что даёт ошибки конвертации при компиляции.
target_compile_definitions(CandleChart PRIVATE UNICODE _UNICODE)

target_link_libraries(CandleChart PRIVATE
    d3d11.lib
    d2d1.lib
    dxgi.lib
    dwrite.lib
    comdlg32.lib
)

if (MSVC)
    target_compile_options(CandleChart PRIVATE /W4 /utf-8)
endif()
