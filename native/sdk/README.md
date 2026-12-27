# BlupBlup Internal Plugin SDK (v1)

Oyun (`aimval-engine.exe`) icerisinde gomulu hicbir hile bulunmaz. Kendi internal DLL eklentinizi veya hilenizi gelistirmek icin [`blup_plugin_sdk.hpp`](blup_plugin_sdk.hpp) dosyasini kullanabilirsiniz.

## Nasil Calisir?

1. `aimval-engine.exe` disariya su C ABI sembolunu export eder:
   ```cpp
   extern "C" const BlupPluginApiV1* BlupGetPluginApi();
   ```
2. DLL'iniz `LoadLibrary` ile enjekte edildiginde veya gelistirme amacli `--plugin <dosya.dll>` argumaniyla baslatildiginda su sekilde baglanir:
   ```cpp
   auto get_api = reinterpret_cast<BlupGetPluginApiFn>(
       GetProcAddress(GetModuleHandleW(nullptr), "BlupGetPluginApi"));
   const BlupPluginApiV1* api = get_api();
   api->register_callbacks(&callbacks);
   ```
3. Kayit edilebilen callback'ler:
   - `on_overlay_present(user_data, screen_w, screen_h)` — DX11 overlay uzerine kendi ImGui / ESP cizimlerinizi yapabilirsiniz (`get_d3d11_device()`, `get_d3d11_context()`, `get_window_hwnd()`, `world_to_screen()`).
   - `on_wndproc(user_data, hwnd, msg, wparam, lparam, &handled)` — Menu acikken klavye/fare girdisini yakalayin (`menu_captures_input`).
   - `on_tick_assist(user_data, cam, targets, target_count, &out_assist, dt)` — Canli kamera, hedef kemikleri ve `BlupAssistOverride` uzerinden simulasyon / gorsel ozellikleri kontrol edin.

## Ornek Internal DLL

Tam ornek implementasyon [`../plugins/blup_cheat_dll/`](../plugins/blup_cheat_dll/) klasorundedir (`blup_internal_cheat.dll` olarak ayri build edilir, oyun paketine dahil edilmez).
