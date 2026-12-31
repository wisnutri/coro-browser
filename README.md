# Portable browser

A portable Chromium for Windows 11 that only opens Google services (with
Gemini) and Claude. It is
[ungoogled-chromium](https://github.com/ungoogled-software/ungoogled-chromium-windows)
with a few patches and a small launcher.

- No installer. Extract the folder inside your user folder and start
  `PortableBrowser.exe`. All data stays in the `data` folder next to it.
- The browser and the launcher never write to the Windows registry.
- Sites that are not in `allowed-sites.txt` are blocked.
- Saved logins are encrypted for your Windows account.
- When you close the browser, it asks whether to delete the session and cookies.

## Folders

| Path | Content |
| --- | --- |
| `patches/` | The changes to Chromium: no registry writes, no jump list, and the site filter |
| `launcher/` | `PortableBrowser.exe` and its tests |
| `config/allowed-sites.txt` | The list of sites that ships with the browser |
| `scripts/` | Adds the patches to upstream, checks them, and makes the package |
| `upstream.txt` | The ungoogled-chromium-windows commit that is built |

## Build

Start the **build** workflow from the Actions tab. It takes many hours, because
Chromium is large and GitHub limits each job to 6 hours. The result is the
`PortableBrowser` artifact. Packaging fails if any program in it could write to
the registry.

## Update

Put the newest commit of ungoogled-chromium-windows in `upstream.txt`. The
**check** workflow tells within minutes whether the patches still fit. Then
start the build. Do this for every Chromium security release.

## Known limits

- Start the browser with `PortableBrowser.exe`. `app\chrome.exe` on its own has
  no list of sites, so it blocks all of them.
- The filter covers web requests. It does not cover audio and video calls,
  which connect to addresses that the call service chooses.
- Google hosts pages that anyone can make, such as Google Sites, so the filter
  does not stop every phishing page.
- Saved logins can't be moved to another PC or Windows account.
- Windows itself records which programs run. A program can't prevent that.
