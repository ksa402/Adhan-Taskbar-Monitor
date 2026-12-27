# Adhan Taskbar Monitor

A lightweight, native Win32 C++ taskbar widget for Windows 10 & Windows 11 that displays a live countdown to the next Adhan and Iqamah directly on the Windows taskbar.

> [العربية](#العربية)

## Screenshots

| Taskbar Widget | Prayer Schedule Tooltip | Right-Click Menu |
| :---: | :---: | :---: |
| ![Taskbar Widget](docs/taskbar.png) | ![Tooltip](docs/tooltip.png) | ![Menu](docs/menu.png) |

## Features

- **RustyFiles Dock**: When the [RustyFiles](https://github.com/gelenmedya/rustyfiles) dock replaces the Windows taskbar, the widget stands beside its clock island, on the same see-through blurred glass, and returns to the taskbar when the dock closes (bottom and top docks).
- **Native Taskbar Integration**: Renders directly on the Windows taskbar (`Shell_TrayWnd`) with crisp DPI-aware text (`PerMonitorV2`), **fixed widget width** (centered layout that prevents resizing jitter or shifting adjacent taskbar icons), hover highlight, Windows 11 Widgets button avoidance, Windows 10 `ReBarWindow32` support, and automatic recovery on Explorer restart.
- **Live Adhan & Iqamah Countdown**:
  - Counts down to the next Adhan with Western/English numerals.
  - **5 minutes before Adhan**: Shows a steady translucent yellow rounded box behind the countdown (optional).
  - **Between Adhan & Iqamah**: Switches to the **Iqamah** countdown with a steady translucent red box (optional).
- **Global Islamic Calculation Support**:
  - **8 Calculation Methods**: Umm al-Qura (Makkah), Muslim World League (MWL), Egyptian General Authority, University of Islamic Sciences (Karachi), ISNA, UOIF (France), Diyanet (Turkey), and Shia Ithna-Ashari (Jafari).
  - **Asr Juristic Methods**: Standard (Shafi'i, Maliki, Hanbali) and Hanafi.
  - **High-Latitude Fallback**: Automatic 1/7th-of-night fallback for high-latitude regions.
- **Smart Location Search**:
  - Instant offline search across 55+ built-in Islamic & global cities.
  - Optional online search (via the free Open-Meteo geocoding API with OpenStreetMap Nominatim as a fallback, no API key required) to find any city or town worldwide, plus manual coordinate entry.
- **Manual Adhan Times & Per-Prayer Offsets**:
  - Switch to fixed manual `HH:MM` Adhan times (with a one-click copy from today's astronomical times), or apply per-prayer `± minute` offsets.
- **Customizable Iqamah Durations**: Configure Iqamah minutes individually for Fajr, Dhuhr, Asr, Maghrib, and Isha.
- **12-Hour / 24-Hour Format**: Defaults to 12-hour (`AM/PM` / `ص/م`) with a quick right-click toggle to 24-hour.
- **Bilingual UI (Arabic & English)**: Follows the Windows display language on first run, switchable at any time from the right-click menu.
- **Dark Mode & System Theme**: Follows Windows Light/Dark theme (`AppsUseLightTheme` / `SystemUsesLightTheme`), defaulting to Dark Mode.
- **Choose the Screen**: Show the widget on all screens, or only on one screen you pick from **Show on screen** in the right-click menu. If that screen is unplugged, the widget shows on the main screen until it is plugged back in.
- **Zero Dependencies**: Single standalone static `.exe` (~250 KB), no .NET or external runtime required.

## Usage

1. Download **`AdhanMonitor-Setup-<version>.exe`** (recommended installer — adds Start Menu shortcut & uninstaller) or the portable `AdhanMonitor-Portable-Not-Recommended.exe` from the [latest release](../../releases/latest) and run it.

> [!NOTE]
> **Windows SmartScreen Notice:** Because this is a free open-source app without a paid Code Signing certificate, Windows may show *"Windows protected your PC"* on first run. Click **More info** → **Run anyway** to proceed. You can also inspect and build the full source code yourself using `build.bat`.
2. Hover over the taskbar counter to view today's full prayer schedule.
3. **Right-click** the counter to configure:
   - Edit Location & Search
   - Calculation Method & Madhhab
   - Manual Adhan Times
   - Edit Iqamah Duration
   - Language (`العربية` / `English`)
   - 12-hour / 24-hour format
   - Yellow (pre-Adhan) and red (Iqamah) highlights
   - Show on screen (all screens or one screen)
   - Background behind taskbar text (for transparent taskbar mods)
   - Start with Windows
   - Check for updates

## Changelog

- **v1.2.5**: Fixed taskbar widget width to the maximum possible prayer + countdown width (`HH:MM:SS`) with centered content to eliminate resizing jitter.
- **v1.2.4**: Added **Show on screen** option (all screens or a specific monitor).
- **v1.2.2**: Improved **Start with Windows** persistence and Windows `StartupApproved\Run` handling.
- **v1.2.0**: Replaced blinking red alert with steady translucent yellow pre-Adhan (5 min) and red Iqamah highlights with independent menu toggles.

## Building from Source

Requires MSVC Build Tools (`cl.exe` and `rc.exe` / Windows 10+ SDK).

```bat
build.bat
```

This produces a standalone `AdhanMonitor.exe`.

## Support

If you find this project useful, you can support its development:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-ksa402-FFDD00?style=flat&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/ksa402)

## License

[MIT](LICENSE)

## Acknowledgments

The taskbar widget concept, layered rendering approach, and clean native Win32 architecture were inspired by [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) by [krisgfx9](https://github.com/krisgfx9). All credit for the original taskbar integration pattern belongs to its author.

---

<a id="العربية"></a>
## العربية

أداة خفيفة ومباشرة لشريط مهام ويندوز 10 وويندوز 11 (مكتوبة بلغة C++ Win32 أصلية بدون أي اعتماديات خارجية) تعرض عداداً تنازلياً حياً للوقت المتبقي على الأذان والإقامة مباشرة على شريط المهام.

### لقطات شاشة

| شريط المهام | تلميح المواقيت | القائمة |
| :---: | :---: | :---: |
| ![شريط المهام](docs/taskbar.png) | ![تلميح المواقيت](docs/tooltip.png) | ![القائمة](docs/menu.png) |

### المميزات

- **مدمجة بسلاسة في شريط المهام:** تدعم تعدد الشاشات ودقة العرض العالية (`PerMonitorV2`)، مع **عرض ثابت** يمنع تغير حجم الأداة أو تحريك الأيقونات المجاورة عند تغير الخانات، وتفادي زر Widgets في ويندوز 11، وتعديل عرض شريط المهام في ويندوز 10، وإعادة الظهور تلقائياً عند إعادة تشغيل Explorer.
- **عداد الأذان والإقامة وتنبيه بصري:**
  - يعرض المتبقي على الأذان بالأرقام الإنجليزية الواضحة.
  - **قبل الأذان بـ 5 دقائق:** يظهر مربع أصفر شفاف ثابت دائري الحواف خلف العداد (اختياري).
  - **بين الأذان والإقامة:** يتحول لعداد **الإقامة** مع مربع أحمر شفاف ثابت (اختياري).
- **دعم شامل لجميع أنحاء العالم الإسلامي والمذاهب:**
  - **8 طرق حساب معتمدة:** أم القرى (مكة المكرمة)، رابطة العالم الإسلامي (MWL)، الهيئة المصرية العامة للمساحة، كراتشي، ISNA، UOIF (فرنسا)، Diyanet (تركيا)، والجعفرية.
  - **مذهب العصر:** الجمهور (الشافعي، المالكي، الحنبلي) أو الحنفي.
  - معالجة تلقائية للمناطق ذات خطوط العرض العالية (أوروبا وكندا وغيرها).
- **بحث ذكي عن الموقع:**
  - بحث فوري بدون إنترنت لأكثر من 55 مدينة إسلامية وعالمية.
  - زر **بحث بالإنترنت** (عبر خدمة Open-Meteo المجانية، مع OpenStreetMap Nominatim كخيار احتياطي، بدون الحاجة لأي API Key) للبحث عن أي مدينة أو قرية في العالم، مع إمكانية إدخال الإحداثيات يدوياً.
- **إدخال يدوي لأوقات الأذان وتعديلات الدقائق:**
  - إمكانية ضبط أوقات أذان يدوية ثابتة (`HH:MM`) لكل صلاة مع زر لنسخ أوقات اليوم الفلكية، أو إضافة تعديل (`± دقيقة`) لكل صلاة على الحساب الفلكي.
- **تعديل مدة الإقامة:** ضبط دقائق الإقامة لكل صلاة على حدة (الفجر، الظهر، العصر، المغرب، العشاء).
- **تنسيق 12 / 24 ساعة:** الافتراضي 12 ساعة (`ص/م`) مع خيار التبديل السريع إلى 24 ساعة.
- **دعم اللغتين العربية والإنجليزية:** تتبع لغة عرض ويندوز عند أول تشغيل، مع إمكانية التبديل من قائمة زر الفأرة الأيمن.
- **الوضع الداكن:** يتبع ثيم النظام مع اعتماد الوضع الداكن افتراضياً في القوائم والنوافذ.
- **اختيار الشاشة:** يظهر العداد على كل الشاشات، أو على شاشة واحدة تختارها من **الظهور على الشاشة** في قائمة الزر الأيمن. إذا فُصلت تلك الشاشة يظهر على الشاشة الرئيسية حتى تُوصل من جديد.

### طريقة الاستخدام

1. حمّل ملف التثبيت **`AdhanMonitor-Setup-<version>.exe`** (الموصى به — يضيف اختصاراً في قائمة ابدأ وخيار إلغاء التثبيت من النظام) أو النسخة المحمولة `AdhanMonitor-Portable-Not-Recommended.exe` من صفحة [أحدث إصدار](../../releases/latest) وشغّله مباشرة.

> [!NOTE]
> **تنبيه بخصوص رسالة ويندوز (`Windows protected your PC`):** لأن البرنامج مجاني ومفتوح المصدر ولا يحمل شهادة توقيع رقمي مدفوعة، قد يُظهر ويندوز هذه الرسالة عند أول تشغيل. اضغط **More info** (معلومات إضافية) ثم **Run anyway** (التشغيل على أي حال) للمتابعة. كما يمكنك مراجعة الكود المصدري بالكامل وبناؤه بنفسك عبر `build.bat`.
2. مرّر الماوس فوق العداد لعرض جميع مواقيت اليوم.
3. اضغط **بزر الفأرة الأيمن** على العداد للوصول إلى جميع الإعدادات (الموقع، نظام التوقيت والمذهب، الضبط اليدوي، مدة الإقامة، اللغة، تنسيق 12/24 ساعة، الظهور على الشاشة، التشغيل مع ويندوز).

### الدعم

إذا أعجبك البرنامج وأفادك، يمكنك دعمه عبر:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-ksa402-FFDD00?style=flat&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/ksa402)

### شكر وتقدير

تمت الاستفادة في فكرة الظهور على شريط المهام وبنية الكود النظيفة بلغة Win32 من مشروع [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) للمطور [krisgfx9](https://github.com/krisgfx9)، مع حفظ كامل الحقوق والتقدير لصاحب الفكرة والتصميم الأصلي.
