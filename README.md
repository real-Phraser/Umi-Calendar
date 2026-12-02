<div align="center">

<img src="resources/umi-logo.png" width="136" alt="segah logo"/>

# Umi Calendar

[![Windows](https://img.shields.io/badge/Windows-0078d4?style-logo=gitpod)](https://gitpod.io/#https://github.com/amnezia-vpn/amnezia-client)

---

اومی، یک ابزار سبک برای نمایش تاریخ‌های فارسی در ویندوز ۱۰ و ۱۱ است. برنامه ساعت و تقویم اصلی ویندوز را جایگزین نمی‌کند؛ با قرارگرفتن نشانگر روی ساعت تسک‌بار، کارت تاریخ نمایش داده می‌شود.
<div align="right">

------

<img width="289" height="347" alt="Screenshot 2026-12-01 111656" src="https://github.com/user-attachments/assets/e45e8688-0143-40de-a8de-cb54db2a1e5d" />


<img width="370" height="302" alt="Screenshot 2026-12-01 111644" src="https://github.com/user-attachments/assets/ef2ce2fe-7e40-4f97-889f-218700843782" />

------



## امکانات

- نمایش تاریخ هجری شمسی، میلادی و در صورت دریافت داده، قمری
- نمایش روز هفته و مناسبت‌های روز
- نمایش **تاریخ شاهنشاهی** 
- **تم تیره** با پس‌زمینه زغالی، متن روشن و رنگ‌های تأکیدی آبی
- **تم شیشه ای**
- امکان روشن/خاموش‌کردن تم تیره از منوی آیکون برنامه در System Tray؛ انتخاب کاربر در رجیستری کاربر جاری ذخیره می‌شود.
- پشتیبانی از چند نمایشگر و مقیاس‌بندی DPI

## تغییر تم

1. روی آیکون برنامه در کنار ساعت ویندوز راست‌کلیک کنید.
2. گزینه **Dark theme** را فعال یا غیرفعال کنید.
3. وضعیت انتخاب‌شده برای اجرای بعدی برنامه ذخیره می‌شود.

## ساخت از سورس

### پیش‌نیازها

- Windows 10 یا Windows 11
- Visual Studio یا Visual Studio Build Tools با workload مربوط به **Desktop development with C++**
- Xmake

### ساخت برنامه

در PowerShell، از پوشه‌ای که `xmake.lua` در آن قرار دارد اجرا کنید:

```powershell
xmake f -p windows -a x64 -m release
xmake build segah
```

فایل اجرایی برنامه در مسیر خروجی Xmake قرار می‌گیرد. برای ساخت نصب‌کننده:

```powershell
xmake build setup
```

نصب‌کننده با نام `setup.exe` در پوشه خروجی Release ساخته می‌شود. اگر پیکربندی یا مسیر خروجی Xmake در سیستم شما متفاوت باشد، مسیر دقیق را با `xmake -v` و خروجی دستور Build بررسی کنید.

## وابستگی‌ها و فناوری‌ها

- C++17 و Win32 API
- Direct2D، DirectWrite و DirectComposition
- WinHTTP برای دریافت مناسبت‌های روز
- Xmake برای پیکربندی و ساخت

## قابلیت‌های تازه

در این نسخه تم تیره، تم شیشه ای و نمایش تاریخ شاهنشاهی پیاده‌سازی شده‌اند.

## مجوز

این مخزن شامل سورس برنامه و فایل‌های منبع موردنیاز برای ساخت آن است. مجوز و شرایط استفاده از فونت Rubik تابع مجوز اصلی فونت است.
