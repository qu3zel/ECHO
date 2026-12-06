# ECHO — Master Build Prompt

Bu doküman, **ECHO** (Native Windows Per-App Audio Mixer, Auto-Ducker & Mic Sentinel) uygulamasını sıfırdan, tek parça ve sıfır dış bağımlılıkla üretebilmek için hazırlanmış tam spesifikasyon promptudur.

---

## Prompt (TR / EN Ready Specification)

> **Rol:** Kıdemli Windows Core Audio (WASAPI) sistem programcısı ve Direct2D arayüz tasarımcısı.
> **Hedef:** Windows'ta her uygulamanın sesini ayrı ayrı hatırlayan, sesli sohbette (Discord/Teams/Zoom) biri konuştuğunda müzik/tarayıcı sesini yumuşakça kısan (**Auto-Ducker**) ve mikrofonun açık mı kapalı mı olduğunu her ekranda canlı gösteren (**Mic Sentinel**) **tek çalıştırılabilir (.exe)**, **sıfır dış bağımlılıklı**, **C++17 + Win32 + Direct2D + DirectWrite + WIC + WASAPI** masaüstü uygulaması **ECHO**'yu sıfırdan eksiksiz inşa et.
>
> ### 1. Mimari & Sıfır Bağımlılık Kuralları
> - **Dil & Derleyici:** Modern C++17. Hem **MSVC (`cl.exe`)** hem **MinGW-w64 (`g++`)** ile tek komutla (`build.bat` ve `CMakeLists.txt`) derlenebilmeli.
> - **Sıfır Harici Kütüphane:** Qt, Electron, WebView2, .NET, ImGui, SDL, PortAudio, nlohmann/json veya üçüncü parti DLL **kesinlikle yasak**. Sadece standart Windows sistem DLL'leri (`d2d1`, `dwrite`, `dwmapi`, `windowscodecs`, `ole32`, `shell32`, `user32`, `gdi32`, `kernel32`, `propsys`) + UCRT.
> - **MinGW Uyumluluğu:** `res/icon.rc` (MinGW için manifestsiz) ve `res/app.rc` (MSVC için icon + manifest) ayrı tutulmalı; MinGW'de yalnızca forward-declare edilen `IAudioMeterInformation` arayüzü `#ifndef __IAudioMeterInformation_INTERFACE_DEFINED__` korumasıyla standart COM vtable olarak tanımlanmalı.
>
> ### 2. Çekirdek Ses & Otomasyon Motoru (`src/core/`)
> 1. **WASAPI Ses Motoru (`audio_engine.{h,cpp}`):**
>    - `IMMDeviceEnumerator` ile varsayılan çıkış (`eRender`/`eConsole`) ve varsayılan mikrofon (`eCapture`/`eCommunications`, yedek `eConsole`) cihazlarını algılar ve 2 saniyede bir tak-çıkar (hot-plug) değişikliklerini takip eder.
>    - `IAudioEndpointVolume` + `IAudioMeterInformation` ile ana çıkış ve mikrofon seviyesi, susturma durumu ve canlı pik (peak) ölçümü.
>    - `IAudioSessionManager2` → `IAudioSessionEnumerator` → `IAudioSessionControl2` → `ISimpleAudioVolume` + `IAudioMeterInformation` ile çalışan tüm ses oturumlarını listeler; aynı uygulamanın çoklu alt oturumlarını (ör. Chrome sekmeleri) küçük harfli `.exe` adına göre gruplar.
>    - `IPropertyStore` (`PKEY_Device_FriendlyName`) ile gerçek cihaz adlarını okur; ses cihazı olmayan headless sistemlerde çökmeden çalışır.
> 2. **Yumuşak Otomatik Ses Kısma Motoru (`ducker.{h,cpp}`):**
>    - Her uygulamaya 3 rolden biri atanabilir: **`PRIORITY`** (Discord, Teams, Zoom, OBS vb.), **`DUCK`** (Spotify, Chrome, Edge, Firefox, VLC vb.), **`NORMAL`**.
>    - Herhangi bir `PRIORITY` uygulaması ses eşiğinin üzerine çıktığında, tüm `DUCK` uygulamaları üstel yumuşak atak (~90ms) ile hedef kısma oranına (%10–%70, varsayılan %25) indirilir; konuşma bitince ~1.1s bekleme (hold) sonrası yumuşak bırakma (~350ms) ile **tam orijinal taban ses seviyesine** geri döner.
>    - Kullanıcı kısma sırasında kaydırıcıyı oynatırsa taban ses otomatik güncellenir; çıkışta veya Auto-Duck kapatıldığında kısılı tüm uygulamalar orijinal seslerine geri yüklenir.
> 3. **Yapılandırma & Çoklu Dil (`config.h`, `json.{h,cpp}`):**
>    - Sıfır bağımlılıklı UTF-8 JSON ayrıştırıcı/yazıcı + `%LOCALAPPDATA%\ECHO\config.json` atomik kaydetme (geçici dosya + `MoveFileExW`).
>    - Uygulama rolleri, "Hatırla / Pin Vol" ses seviyeleri, kısma oranı, dil (`auto`/`tr`/`en`), UI ölçeği (`0.80`–`1.30`), global mikrofon kısayol ön ayarı ve yüzen gösterge konumu kalıcı olarak saklanır.
>
> ### 3. Tasarım, Yüzen Gösterge & Sistem Tepsisi (`src/ui/`)
> - **Estetik Kimlik — *Midnight Cyan / Acoustic Studio*:** Koyu stüdyo arduvazı (`#090C11` / `#121823` / `#171F2E`), elektrik camgöbeği (`#38BDF8`), stüdyo turkuazı (`#2DD4BF`), canlı mikrofon zümrütü (`#22C55E`), sessiz mikrofon kırmızısı (`#EF4444`) ve kısma aktif kehribarı (`#F59E0B`).
> - **Yüzen Mikrofon Nöbetçisi (`mic_pill.{h,cpp}`):** `WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE` ile odak çalmayan, ekranda sürüklenebilen, canlı 4 çubuklu seviye ölçerli ve tek tıkla mikrofon susturan kompakt gösterge kapsülü.
> - **Global Kısayol & Sistem Tepsisi:** `RegisterHotKey` (`Ctrl+Alt+M`, `Ctrl+Shift+M`, `Alt+M`, `F9` döngülü ön ayarlar) ile tam ekran oyun/toplantı içinden anında mikrofon susturma; `Shell_NotifyIconW` sistem tepsisi ikonu + sağ tık menüsü + tek örnek (`CreateMutexW`) koruması.
> - **Ana Mikser Konsolu (`main_window.{h,cpp}`):**
>   - Sol stüdyo rayında Mikrofon Nöbetçisi kartı, Otomatik Ses Kısma kartı (canlı `ARMED`/`DUCKING` rozeti + hedef kısma kaydırıcısı) ve Ana Çıkış kartı.
>   - Ana alanda gerçek `.exe` ikonlu, canlı pik metreli, etkileşimli ses kaydırıcılı, `ÖNCELİK`/`KISILIR`/`NORMAL` rol döngülü, `Hatırla (Pin Vol)` ve `Sustur` butonlu kaydırılabilir uygulama şeritleri.
>   - `TR/EN` dil geçişi, `%80–%130` canlı UI ölçekleme, 4 adımlı etkileşimli Hızlı Tur (`?`), özel 6 çözünürlüklü `res/echo.ico`.
>
> ### 4. Headless CLI & Doğrulama (`src/main.cpp`, `src/core/selftest.cpp`)
> - `ECHO.exe` → GUI + Sistem Tepsisi + Yüzen Mikrofon Göstergesi.
> - `ECHO.exe --toggle-mic` → Komut satırından varsayılan mikrofonu sustur/aç.
> - `ECHO.exe --render-preview <png>` → WIC Direct2D offscreen hedefiyle gerçek `docs/preview.png` üret.
> - `ECHO.exe --selftest <dir>` → JSON, ölçekleme, kısayol, atomik config, AutoDucker atak/bekleme/bırakma/geri yükleme matematiği, gerçek WASAPI enumerator/poll ve Direct2D önizleme testlerini çalıştırıp `selftest_report.txt` yazar.
> - **Teslim Kriterleri:** Sıkı `g++` 0 uyarı, `cppcheck` 0 uyarı, `%100 PASS` self-test, `objdump -p` sıfır harici DLL ve canlı GUI smoke testi.
