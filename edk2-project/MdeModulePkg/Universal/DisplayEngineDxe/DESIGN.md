# Modular Graphical Display Engine (`DisplayEngineDxe`)

Drop-in replacement for `MdeModulePkg/Universal/DisplayEngineDxe` resolved first via `PACKAGES_PATH` (`edk2-project/`), requiring **zero patches** to `edk2/` or `edk2-platforms/`.

## Module Boundaries
- `DisplayEngine.c`: Thin UEFI DXE entry point implementing `EDKII_FORM_DISPLAY_ENGINE_PROTOCOL` and `EFI_HII_POPUP_PROTOCOL`.
- `Theme.h`: Palette, accent colors, and layout constants.
- `Canvas.h/.c`: 32-bit double-buffered GOP backbuffer, alpha-blended shapes, mouse cursor sprite, and single-blit `CanvasPresent()`.
- `Font.h/.c`: Pluggable font backend. Currently integer-scales HII glyphs (2x = 16x38px); swap `Font.c` alone to drop in a pre-baked anti-aliased TrueType atlas (Inter / JetBrains Mono).
- `Telemetry.h/.c`: Header bar hardware telemetry (`gRT->GetTime()`, ready to extend with SMBIOS CPU/RAM + CIX `EcPlatformProtocol` live fan/temp).
- `Input.h/.c`: Unified keyboard + `EFI_SIMPLE_POINTER_PROTOCOL` mouse event loop.
- `FormRenderer.h/.c`: HII form layout, mouse hover/click hit-testing, and popups.

## Next Milestones for Agent Iteration
1. **Interactive Option Editing:** Render and edit `EFI_IFR_ONE_OF_OP` (dropdown modal), `EFI_IFR_CHECKBOX_OP` (toggle switch), `EFI_IFR_NUMERIC_OP` (slider/number editor), and `EFI_IFR_STRING_OP` inside `FormRenderer.c`.
2. **Real Anti-Aliased Font Atlas:** Generate a C header (`FontAtlas.h`) from a `.ttf` font (e.g. 24px Inter) via Python Pillow and alpha-blend glyphs in `Font.c`.
3. **Background Artwork & Icons:** Load a custom BMP wallpaper using `BmpSupportLib` (`TranslateBmpToGopBlt`) inside `Canvas.c`.
4. **Live EC Telemetry:** Dynamically locate `gCixEcPlatformProtocolGuid` in `Telemetry.c` to display live fan duty & SoC temp in the header.
