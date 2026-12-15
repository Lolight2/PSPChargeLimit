# PSP Charge Limit 1.2 RC1

Leave your PSP plugged in and ready to use with the screen off. PSP Charge Limit pauses charging near your chosen limit and lets it resume when the battery drops to the lower setting.

**Leave the PSP on in the XMB (home menu).** The screen can go to sleep. Keep the console out of sleep mode (plugins only run while the console is on). Charge monitoring stops during games and homebrew. On a PSP Go, closing the slide can put the system to sleep.

## Installation

This build targets PSP-1000, 2000, 3000, Go and Street (E1000) with 6.60 or 6.61 custom firmware. A PSP-3000 running 6.60 accepted a pause request with RC1. A previous version was used on a PSP Go running 6.60 PRO. Other models remain experimental. Use only one charge limit plugin.

1. Back up your plugin list and settings. Copy the `seplugins` folder to the root of your Memory Stick or PSP Go internal storage.
2. Enable one copy for **VSH** in your plugin manager. To install manually, choose the entry below for your firmware and keep your other entries.
3. Restart the PSP and stay in the XMB. Connect your AC adapter or use USB charging on a supported model.

For ARK, add this line to `seplugins/PLUGINS.TXT`.

```text
vsh, ms0:/seplugins/gochargelimit/gochargelimit.prx, on
```

For PRO, add this line to `seplugins/vsh.txt`.

```text
ms0:/seplugins/gochargelimit/gochargelimit.prx 1
```

For **PSP Go internal storage**, use the matching line below instead of the Memory Stick entry.

ARK in `seplugins/PLUGINS.TXT`

```text
vsh, ef0:/seplugins/gochargelimit/gochargelimit.prx, on
```

PRO in `seplugins/vsh.txt`

```text
ef0:/seplugins/gochargelimit/gochargelimit.prx 1
```

Leave the plugin out of `GAME.TXT` and `POPS.TXT`.

## AC and USB charging

The plugin uses the same charge limit for AC and USB whenever the PSP detects external power. Switching cables doesn't reset a pause.

For USB, turn on [USB Charge](https://manuals.playstation.net/document/en/psp/current/settings/usbcharge.html) under **Settings > System Settings**. Depending on your firmware, you may need to stay in **Settings > USB Connection** to charge. The plugin doesn't enable USB charging on its own.

## Settings

Edit `seplugins/gochargelimit/gochargelimit.ini` and restart the PSP.

```ini
limit_percent=80
resume_percent=75
confirmation_samples=2
poll_seconds=30
logging=0
```

The defaults ask the PSP to pause at about 80% and allow charging again at about 75%. The gap keeps charging from switching on and off as the voltage changes slightly. The first reading is about 10 seconds after the plugin starts. Two readings in a row must agree.

- Choose a limit from 70 to 90 and a resume point from 50 to 85. Keep the resume point at least 3 below the limit.
- You can use 2 to 5 readings, 10 to 300 seconds apart.
- Keep both percentage lines. If the file is missing, unreadable or invalid, the plugin leaves charging alone.

### PSP Go settings

One settings file is enough. If both drives have `gochargelimit.ini` in the same plugin folder, the internal one takes priority. If only the Memory Stick has your settings, keep the card inserted and skip the sample internal file. The optional log goes beside the settings file.

## Does battery size matter?

You don't need to enter the capacity in mAh. The plugin uses the voltage reported by the PSP. The percentage settings are estimates, so the number on the screen can differ. The same voltage can correspond to different charge levels on different packs. Replacement batteries need to report usable voltage. Compatibility with every battery is unverified.

<details>
<summary>Voltage settings</summary>

| INI label | Internal threshold |
|---:|---:|
| 50% | 3700 mV |
| 55% | 3750 mV |
| 60% | 3800 mV |
| 65% | 3850 mV |
| 70% | 3900 mV |
| 75% | 3950 mV |
| 80% | 4050 mV |
| 85% | 4100 mV |
| 90% | 4150 mV |

Intermediate percentage values are interpolated. Keep `resume_percent` at
least 3 below `limit_percent`. The default 80/75 pair gives a 100 mV gap
to reduce rapid switching.

</details>

## Checking the result

Start while the PSP is charging and the power light is orange. Near your limit, the light should stop glowing orange even with the cable connected. Leave the PSP on in the XMB and use the same power source throughout the check. If you exit USB mode or the battery reaches full charge, charging may stop for those reasons too.

For more detail, set `logging=1` and restart. Look for `gochargelimit.log` beside your settings. A pause request records the reading before the change. In the next `after pause` entry, `online=1 charging=0` means the PSP detected external power and reported that the battery wasn't charging.

The log stops growing at 32 KiB. Save a full log elsewhere before starting a new one. Set `logging=0` to turn it off.

## Turning it off

Disable the VSH entry, fully power down, then start the PSP again.
