<p align="center"><img src="assets/title.png" width="800" alt="PSP Charge Limit"></p>

<p align="center"><img src="assets/ai-disclosure.png" width="800" alt="AI Disclosure"></p>

I used Codex, Claude and Mistral to help develop and document this plugin.

<p align="center"><img src="assets/summary.png" width="800" alt="Summary"></p>

Keep your PSP plugged in without charging it all the way to full. By default, PSP Charge Limit pauses charging near **80%** and lets it resume near **75%**. You can change both settings.

**Leave the PSP on in the XMB (home menu).** The screen can go to sleep. Keep the console out of sleep mode (plugins only run while the console is on). Charge monitoring stops during games and homebrew.

<p align="center"><a name="instructions"></a><img src="assets/instructions.png" width="800" alt="Instructions"></p>

[Download PSP Charge Limit 1.2 RC1](https://github.com/Lolight2/PSPChargeLimit/releases/download/v1.2.0-rc1/PSP-Charge-Limit-1.2.0-rc1.zip)

1. Unzip the download. Copy the `seplugins` folder to the root of your Memory Stick **or** PSP Go internal storage. Keep your other plugins.
2. Enable **one copy for VSH only**. Add the line for your drive and firmware to the file shown below.

   **PRO** in `seplugins/vsh.txt`

   Memory Stick<br>
   `ms0:/seplugins/gochargelimit/gochargelimit.prx 1`

   PSP Go internal storage<br>
   `ef0:/seplugins/gochargelimit/gochargelimit.prx 1`

   **ARK** in `seplugins/PLUGINS.TXT`

   Memory Stick<br>
   `vsh, ms0:/seplugins/gochargelimit/gochargelimit.prx, on`

   PSP Go internal storage<br>
   `vsh, ef0:/seplugins/gochargelimit/gochargelimit.prx, on`

3. Restart the PSP, stay in the XMB and connect your charger. On a PSP Go, closing the slide may put the system to sleep.

**Choose your limits** by editing `seplugins/gochargelimit/gochargelimit.ini` and restarting the PSP.

```ini
limit_percent=80
resume_percent=75
```

Choose a limit from 70 to 90 and a resume point from 50 to 85. Keep them at least three percentage points apart, with the resume point lower. The plugin estimates charge from battery voltage, so the percentage on screen may differ.

<p align="center"><img src="assets/compatibility.png" width="800" alt="Compatibility"></p>

For PSP-1000, PSP-2000, PSP-3000, PSP Go and PSP-E1000 running 6.60 or 6.61 custom firmware. RC1 was tested on a PSP-3000 running 6.60. An earlier version ran on a PSP Go with 6.60 PRO. Support for other models is experimental.

The same limits apply to AC and supported USB charging. See the [user guide](GUIDE.md) for USB setup, battery compatibility and how to check charging status.

<p align="center"><img src="assets/license.png" width="800" alt="License"></p>

[GNU GPLv3](LICENSE) (GPL-3.0-only). You can use, modify and share the software, including commercially. Distributed modified versions must also provide their source under the GPL.

Earlier releases retain the license they shipped with.

Copyright (c) 2026 PSPChargeLimit contributors.

<details>
<summary align="center"><img src="assets/technical-details.png" width="800" alt="Technical Details"></summary>

By default, the plugin waits for two consecutive readings before requesting a change. If the INI is missing or invalid, it leaves charging alone.

The PSP-3000 accepted a pause request and later reported external power with charging off. The test switched between AC and USB, so it did not establish the exact cutoff, automatic resume or independent results for each power source.

[Build and test from source](BUILD.md)

</details>