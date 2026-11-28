# Authorship and third-party notices

Looden Development develops the ZPM-specific telemetry, tuning, integration, packaging and interface. The application derives from the M5Stack Cardputer Zero template. Its source and build files carry M5Stack Technology CO LTD notices and MIT SPDX headers. Original Looden Development code and documentation are licensed under MIT. The original community licence is preserved verbatim. [Template](https://github.com/CardputerZero/Template) · [Template licence](LICENSES/M5Stack-Template.txt) · [ZPM licence](LICENSE)

| Distributed material or build input | Attribution and terms |
|---|---|
| LVGL 9.5.0 | LVGL Kft, MIT. The device GUI statically incorporates LVGL code. [Notice](LICENSES/LVGL.txt) |
| TLSF allocator inside LVGL | Matthew Conte, BSD three-clause. Retain the copyright, conditions and disclaimer with binary distributions. [Notice](LICENSES/TLSF.txt) |
| LVGL cubic Bézier easing and built-in formatting | Gaëtan Renaudeau and Marco Paland, respectively, MIT. [Easing](LICENSES/Bezier.txt) · [Formatting](LICENSES/printf.txt) |
| TJpgDec in LVGL | ChaN, permissive TJpgDec terms. Preserve the original source notice. [Notice](LICENSES/TJpgDec.txt) |
| fmt | Victor Zverovich and fmt contributors, MIT with a compiled-object exception. [Notice](LICENSES/fmt.rst) |
| Generated Montserrat bitmaps | The Montserrat Project Authors, SIL Open Font License 1.1. The 11, 13 and 15 px subsets retain their generation information. [Copyright and OFL](src/view/fonts/OFL.txt) |
| Embedded symbol glyphs in LVGL fonts | Fonticons, Inc., Font Awesome Free. The font form carries OFL 1.1 and the reserved font name. Upstream distinguishes SVG/JS artwork (CC BY 4.0) and code (MIT). [Full upstream notice](LICENSES/Font-Awesome-Free.txt) |
| Desktop simulator photographs/renderings | Cardputer Zero template shell images. The original embedded sRGB profile bears a 1998 Hewlett-Packard Company copyright. The images and profiles are obtained separately for desktop use. |
| Launcher icon and test-size derivative | The project owner confirms the icon was AI-generated specifically for Zero Performance Manager. This applies to the production icon and its 80 px test derivative. |
| Screenshots | Native captures of ZPM's rendered interface. Typeface and symbol credits appear above. |

Linux builds use system FreeType, libpng, zlib and JPEG libraries. The desktop additionally uses SDL2. Optional system Noto CJK fonts come from the operating system. The package expects Debian-provided runtimes and the existing platform services. The source tree includes the build recipes for these dependencies and the BSP acquisition URL. Contributors obtain their own toolchain, third-party sources and vendor sysroot. The notices in this tree apply to their named components.

The device GUI uses the FreeType project for font rendering. Portions of this software use the work of the FreeType Project and its contributors. [FreeType licensing](https://freetype.org/license.html)
