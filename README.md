# InmarScope for Nooelec NESDR

A Windows 11 x64 build of [Sarah Rose's InmarScope](https://github.com/SarahRoseLives/InmarScope)
with better USB detection and a hardware bias-tee profile for the **Nooelec NESDR
SMArTee XTR** (RTL2832U + Elonics E4000). InmarScope is a multichannel L-band
receiver and decoder for Inmarsat Aero and Inmarsat-C/EGC.

## Download and run

1. Download `InmarScope_Win11_x64_Nooelec.zip` from the
   [Windows 11 x64 release](https://github.com/z1000biker/InmarScopeNooelec/releases/tag/nooelec-win11-1.0.19-r1)
   and extract the entire ZIP into a folder.
2. Close OnAir, SDR++, SDR# and any other program currently using the dongle.
   Plug the receiver into Windows.
3. Open `InmarScope.exe`. In **Control**, select **RTL-SDR**, choose the
   receiver under **Device**, then click **Start**. Use **Refresh devices**
   after reconnecting or changing receivers.
4. If your SMArTee XTR appears under a generic USB name, such as
   **RTL2838UHIDIR** or **Generic RTL2832U OEM**, enable **Hardware bias tee
   always on** before starting. The app selects this profile automatically
   when the USB product name identifies a SMArTee.

## What changed

- Selecting **RTL-SDR** or **Dual RTL** scans again immediately. The device
  list shows the USB product name and serial number when available.
- When opening a receiver fails, the app distinguishes an empty USB list
  from a device reported by Windows or a receiver that librtlsdr could
  enumerate but could not open.
- The SMArTee profile displays the fixed bias-tee state and skips the
  software bias-tee command. The **I/Q DC correction** setting is labelled
  separately.
- The ZIP includes `RTL_USB_Test.cmd`, the dependencies, a Greek quick-start
  guide and the corresponding source archive.

## USB troubleshooting

If **Refresh devices** reports **0 found**, click **Start** to see the
diagnostic message. If OnAir still receives live signals from the same
dongle, try the test below before changing the Windows driver.

Close InmarScope and OnAir, then run `RTL_USB_Test.cmd` from the extracted
folder. It uses the same RTL-SDR library as this build. A successful open
on the SMArTee XTR should show **Found Elonics E4000 tuner**. Press **Ctrl+C**
to stop once the sample test is running. If Windows sees the dongle but
both applications fail to open it, check **WinUSB** on **Bulk-In Interface 0**
using the [Nooelec Windows driver guide](https://support.nooelec.com/hc/en-us/articles/360005298053-NESDR-Installation-Guide).

## Antennas and bias tee

The [SMArTee XTR](https://www.nooelec.com/store/nesdr-smartee-xtr-sdr.html)
places **4.5 V DC** on its SMA antenna connector whenever USB power is
present. Software controls cannot switch off that hardware voltage.

| Antenna or receiver | Setup |
| --- | --- |
| Active RTL-SDR Blog L-band patch | Connect directly to the SMArTee XTR. The patch accepts 3.3–5 V through the coax. |
| DC-shorted passive antenna or unknown antenna | Place a 50 Ω SMA DC block rated for the receive band between the dongle and antenna. |
| Nooelec SMArt XTR (SKU 100724) | This model uses the same E4000 tuner and has no built-in bias tee. Use a suitable external bias tee if an active antenna requires power through the coax. |

[Nooelec SMArt series specifications](https://support.nooelec.com/hc/en-us/articles/360005807694-NESDR-SMArt-Series) ·
[RTL-SDR Blog L-band patch specifications](https://www.rtl-sdr.com/preorder-sale-active-l-band-1525-1660-inmarsat-and-iridium-patch-back-in-stock-for-44-95/)

## Build and verification

The code is based on InmarScope **1.0.19** at upstream commit
[`ea3602e`](https://github.com/SarahRoseLives/InmarScope/commit/ea3602e92ba35a061140456013d60d436a40bd33).
See [COMPILE.md](COMPILE.md) for the Windows/MSYS2 build and the other
supported build environments. The source archive inside the release ZIP
contains the cross-build recipe and dependency versions used for the
Windows executable.

The executable was built for Windows x64 and its DLL imports were checked.
The [RTL-SDR source regression test](tools/rtl_source_selftest.cpp) passed
against a simulated receiver. A physical SMArTee XTR on Windows 11 is
still needed to verify USB streaming and reception.

## License and credits

This build uses the public [InmarScope source by Sarah Rose (AD8NT)](https://github.com/SarahRoseLives/InmarScope).
InmarScope is licensed under the [GNU GPL v3](LICENSE). See the source tree
and the `Licenses` folder in the release ZIP for third-party notices.
