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
> ### 3. Tasarım, Ekran-Hz Uyumlu Balistik VU & Donanım Konsolu (`src/ui/`)
> - **Özgün Estetik Kimlik — *Dieter Rams / Analog Studio Mixing Console*:** Klişe AI koyu lacivert/neon kart görünümü yerine mat toz-boya stüdyo kasası (`#141517` / `#1B1D20` / `#0F1012`), 1px donanım birleşimleri (`#2A2D33`), ipek baskı kırık beyaz etiketler (`#E8E6E1`), Braun sinyal turuncusu (`#E86A2C`), fosfor nane yeşili (`#34C77B`), sıcak pirinç (`#C8A252`) ve kırmızı tepe kırpma (`#D94343`).
> - **Ekran Tazeleme Hızına (60–360 Hz) Kilitli Animasyonlar:** `D2D1_PRESENT_OPTIONS_NONE` DWM VSync güdümlü `WM_PAINT` + `QueryPerformanceCounter` ile balistik 16 segmentli LED VU metreler (hızlı atak, yumuşak düşüş, yerçekimli tepe tutma ışığı), pürüzsüz fader hareketleri, yaylı anahtarlar ve yatay kinetik konsol kaydırma — durgunlukta %0 CPU.
> - **Gerçek Donanım Konsolu Yerleşimi:**
>   - Üst 3 modüllü donanım rafı: **Mikrofon Nöbetçisi** (canlı LED + 16 segmentli yatay VU + `LIVE/MUTED` basma anahtarı + kısayol çipi + Yüzen Gösterge anahtarı), **Auto-Ducker** (`ARMED/DUCKING` rozeti + işlenmiş yatay fader + Auto-Duck & Hafıza anahtarları), **Ana Çıkış Veriyolu** (16 segmentli VU + fader + Sustur).
>   - Ana konsol masası: Yan yana **gerçek dikey donanım kanal şeritleri** (gerçek `.exe` ikonu, `PRI`/`DUCK`/`NRM` + `PIN` butonları, ölçek çizgili dikey fader rayı + işlenmiş fader başlığı + fare tekerleğiyle hassas ayar + 16 segmentli dikey LED VU metre + alt sayısal gösterge + kırmızı LED'li `MUTE` butonu).
> - **Yüzen Mikrofon Nöbetçisi (`mic_pill.{h,cpp}`):** Aynı mat donanım estetiğinde, odak çalmayan (`WS_EX_NOACTIVATE`), çoklu monitör negatif koordinat destekli, 5-LED balistik göstergeli kapsül.
> - **Global Kısayol & Sistem Tepsisi:** `RegisterHotKey` (`Ctrl+Alt+M`, `Ctrl+Shift+M`, `Alt+M`, `F9`), `Shell_NotifyIconW` (`TaskbarCreated` dayanıklı), `WM_ENDSESSION` ses geri yükleme ve tek örnek (`CreateMutexW`) koruması.
>
> ### 4. Headless CLI & Doğrulama (`src/main.cpp`, `src/core/selftest.cpp`)
> - `ECHO.exe` → GUI + Sistem Tepsisi + Yüzen Mikrofon Göstergesi.
> - `ECHO.exe --toggle-mic` → Komut satırından varsayılan mikrofonu sustur/aç.
> - `ECHO.exe --render-preview <png>` → WIC Direct2D offscreen hedefiyle gerçek `docs/preview.png` üret.
> - `ECHO.exe --selftest <dir>` → JSON, ölçekleme, kısayol, atomik config, AutoDucker atak/bekleme/bırakma/geri yükleme matematiği, gerçek WASAPI enumerator/poll ve Direct2D önizleme testlerini çalıştırıp `selftest_report.txt` yazar.
> - **Teslim Kriterleri:** Sıkı `g++` 0 uyarı, `cppcheck` 0 uyarı, `%100 PASS` self-test, `objdump -p` sıfır harici DLL ve canlı GUI smoke testi.
