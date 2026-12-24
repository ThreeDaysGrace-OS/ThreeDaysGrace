@echo off
setlocal
pushd "%~dp0" || exit /b 1
if exist "C:\msys64\ucrt64\bin\mingw32-make.exe" set "PATH=C:\msys64\ucrt64\bin;%PATH%"
echo Isletim Sistemleri - Uc saniyelik ornek
echo.
where mingw32-make.exe >nul 2>&1
if errorlevel 1 (
  echo MSYS2 UCRT64 icin GCC ve mingw32-make gerekli. README.md dosyasina bakin.
  goto hata
)
mingw32-make.exe
if errorlevel 1 goto hata
echo.
simulasyon.exe config\hizli.txt
if errorlevel 1 goto hata
echo.
echo Ornek tamamlandi. Ayrintilar olaylar.log ve olcum.csv dosyalarinda.
echo Bes deneyin asil kayitlari docs\deneyler klasorunde.
popd
if /I not "%~1"=="--test" pause
exit /b 0
:hata
echo Ornek calistirilamadi. Yukaridaki hatayi kontrol edin.
popd
if /I not "%~1"=="--test" pause
exit /b 1
