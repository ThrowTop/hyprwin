<div align="center">

<h1><img src="assets/banner.svg" width="480" alt="HyprWin"></h1>

**Hold the Windows key, grab a window anywhere, and move or resize it.**

And shortcuts for everything else, written in Lua.

[![Latest release](https://img.shields.io/github/v/release/ThrowTop/hyprwin?style=for-the-badge&label=latest&color=0891b2)](../../releases/latest)
[![Downloads](https://img.shields.io/github/downloads/ThrowTop/hyprwin/total?style=for-the-badge&color=30a14e)](../../releases)
[![Windows 11](https://img.shields.io/badge/Windows-11%20x64-6e7681?style=for-the-badge)](#install)
[![Released](https://img.shields.io/github/release-date/ThrowTop/hyprwin?style=for-the-badge&label=released&color=6e7681)](../../releases/latest)

<a href="../../releases/latest/download/HyprWin-Setup.exe"><img src="https://img.shields.io/badge/Download_for_Windows-0891b2?style=for-the-badge&logo=windows&logoColor=white" height="44" alt="Download for Windows"></a>

[Documentation](https://throwtop.dev/hyprwin-docs/) · [Lua API](https://throwtop.dev/hyprwin-docs/lua/hw/) · [Examples](https://throwtop.dev/hyprwin-docs/guides/examples/)

<br>

<img src="screenshots/demo.gif" width="900" alt="A glowing blue and magenta border is dragged from a window and the window follows on release, then another window is resized the same way">

</div>

## Effortless window movement

| Hold the Windows key and | |
|---|---|
| Drag with the left button | move the window under the pointer |
| Drag with the right button | resize it from the nearest corner |

## Three previews

Choose what you see while dragging, separately for moving and resizing:

<div align="center">
<img src="screenshots/previews.gif" width="900" alt="The same resize three times. overlay: only the border moves until release. live: the window itself is resized. thumbnail: a frozen picture of the window is stretched.">
</div>

```lua
hw.settings.move_preview = "live"
hw.settings.resize_preview = "overlay" -- the default for both
```

## The keyboard

Everything is in one file, `hyprwin.lua`. The Windows key is already part of every `hw.bind`:

```lua
-- Windows key + Q closes the window under the pointer
hw.bind("Q", function()
    local window = hw.window.at_cursor()
    if window then window:close() end
end)

hw.bind("RETURN", function() hw.launch("wt.exe") end)
hw.bind("M", function() hw.audio.mute("toggle") end)

-- The left half of the screen
hw.bind("LEFT", function()
    local window = hw.window.focused()
    local area = window and hw.mon.work_area(window)
    if area then
        window:set_visual_rect(rect.xywh(area.x, area.y, math.floor(area.w / 2), area.h))
    end
end)

-- A shortcut without the Windows key
hw.register_hotkey("SHIFT+PRINTSCREEN", function() hw.launch("SnippingTool.exe") end)
```

Lua also reaches monitors, audio devices and the volume of each app, the clipboard, simulated input, files, the
registry, notifications and timers. `hw_annotations.lua` in the download gives your editor completion for all of it.

Windows' own shortcuts give way while HyprWin has the key. The default configuration passes on Win+V, Win+R and Win+D;
add others the same way:

```lua
hw.bind("V", function() hw.input.send("SUPER+V") end)
```

## The border

```lua
hw.settings = {
    border         = 3,
    colors         = { color.hex("00a2ff"), color.hex("ff00f7") }, -- up to 16
    rotating       = true,
    rotation_speed = 120, -- degrees per second
    corner_radius  = 8,
    corner_style   = "rounded", -- or "continuous", as on macOS
}
```

Or draw it yourself with an [HLSL shader](https://throwtop.dev/hyprwin-docs/shaders/custom/). All settings are in the
[documentation](https://throwtop.dev/hyprwin-docs/lua/settings/).

## Nothing to do, nothing used

HyprWin is native C++ and draws with DirectX 11. It does not poll: its threads sleep until Windows wakes them, and the
mouse is only watched while you hold the Windows key.

## Install

1. Run [HyprWin-Setup.exe](../../releases/latest/download/HyprWin-Setup.exe). It asks for administrator rights once.
2. HyprWin starts when you sign in, with administrator rights and without asking for them. Turn this off with **Start with Windows** in its tray menu.
3. It waits in the tray. **Open Config Folder** in its menu leads to `hyprwin.lua`, and **Reload Config** applies your changes.

Your configuration is in `%APPDATA%\HyprWin`. **Change Config Folder...** in the menu moves it
anywhere else. Any program you run can edit it, and HyprWin runs it as administrator, so only use Lua you trust.

**Portable:** the [latest release](../../releases/latest) also has a ZIP. Extract it to a folder where it can stay and start
`hyprwin.exe`; the configuration stays beside it. It asks for administrator rights at every start, until you turn on
**Start with Windows**.

If the configuration has an error, HyprWin says what is wrong and runs with its defaults until you fix it and reload.

It looks for a new release when it starts, installs it, and uses it from the next start. **Check for Updates** in the menu does
that at any time. To turn off the check at startup:

```lua
hw.settings.auto_update = false
```

Windows 11, x64. Something not working? See [Troubleshooting](https://throwtop.dev/hyprwin-docs/getting-started/troubleshooting/).

## Goes well with snag

[snag](https://github.com/ThrowTop/snag) freezes the screen to zoom, draw, take a screenshot, copy text or pick a
colour. HyprWin starts it with a shortcut, so it does not run until you need it.

## Build it

Needs CMake 4.3, Ninja and Visual Studio 2022 or newer with the Desktop development with C++ workload. The package also
needs Inno Setup 7. Run it from an x64 Visual Studio developer prompt.

```powershell
git clone --recurse-submodules https://github.com/ThrowTop/hyprwin.git
cd hyprwin
cmake --workflow --preset release                          # build/output/hyprwin.exe
cmake --workflow --preset debug                            # build/output/hyprwin-debug.exe
cmake --workflow --preset perf                             # build/output/hyprwin-perf.exe
cmake --build --preset release --target hyprwin_package    # installer, ZIP and PDB, in build/packages
```

Debug and perf builds never update themselves.

To publish a release, push the tag `v<version>` that matches `version.txt`; the release workflow builds and uploads all three.
Then raise the patch version in `version.txt`, so that local builds stay ahead of the latest release.

## License

[MIT](LICENSE). The [first HyprWin](https://github.com/ThrowTop/hyprwin-v1) is kept separately.
