@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
cl /nologo /std:c++20 /EHsc /O2 /utf-8 /I..\..\scripthook-vi\sdk\include numpad_render.cpp /Fe:numpad_render.exe /Fo:%TEMP%\ d2d1.lib dwrite.lib windowscodecs.lib ole32.lib
