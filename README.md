# kde-oled-zero-brightness

MacBook-style **true 0-nit OLED screen blackout** when turning brightness down to `0%` on **KDE Plasma 6 Wayland**.

A tiny, zero-dependency pure C11 daemon (~16 KB binary, ~3 MB RSS, 0% idle CPU) powered by `sd-bus`.

## Why?

On macOS (and Xfce / X11), pressing **Brightness Down** all the way to `0%` turns the display completely dark — and it **stays** dark while you type, move the mouse, or listen to music, until you press **Brightness Up**.

On KDE Plasma 6 Wayland with OLED laptops (ThinkPad X1 Carbon Gen 13 OLED, Zenbook OLED, XPS OLED, etc.):
- `0%` brightness in PowerDevil still leaves the OLED panel dimly glowing (~5–15 nits) because kernel/firmware backlight curves clamp above zero.
- Using `kscreen-doctor --dpms off` as a workaround fails because **any** keypress or touchpad movement immediately wakes the display back up (plus adds a multi-second modeset delay).

## How It Works

1. Subscribes directly to `org.kde.ScreenBrightness::BrightnessChanged` via `libsystemd` (`sd-bus`) — completely event-driven, zero polling, zero CPU usage when idle.
2. When the internal display brightness hits `0` (ignoring PowerDevil's automatic `dim`/`idle` transitions), it applies a 2 KB **zero-VCGT ICC profile** (`black.icc`) via `kscreen-doctor`:
   - Every RGB value maps to `(0, 0, 0)` in KWin's GPU color pipeline.
   - Because OLED pixels are self-emissive, `(0, 0, 0)` turns every subpixel **completely off (true 0 nits)** with **zero delay**.
   - Keyboard, mouse, touchpad, and background audio continue working normally without waking the screen.
3. The instant brightness goes above `0` (Brightness Up key or Plasma slider), it immediately restores your normal color profile (`sRGB` or `EDID`).
4. On daemon startup or clean shutdown (`SIGTERM`/`SIGINT`), it safely ensures the display is never left stuck black if brightness is above zero.

## Footprint

| Metric | Value |
|---|---|
| Language | Pure C11 (`libsystemd` `sd-bus` only) |
| Stripped binary | ~16 KB |
| Memory (RSS) | ~3.2 MB |
| Idle CPU | 0.0% (blocking `sd_bus_wait`) |
| Latency | Instant (< 1 frame) |

## Requirements

- KDE Plasma 6 on Wayland (`org.kde.ScreenBrightness` D-Bus service + `kscreen-doctor` from `libkscreen`)
- Build dependencies: `gcc`, `pkg-config`, `libsystemd` headers (`systemd-libs` on Arch, `libsystemd-dev` on Debian/Ubuntu, `systemd-devel` on Fedora)

## Quick Install (User Service)

```bash
git clone https://github.com/vaderhatt/kde-oled-zero-brightness.git
cd kde-oled-zero-brightness
make
make install-user
```

This installs `~/.local/bin/kde-oled-zero-brightness`, `~/.local/share/kde-oled-zero-brightness/black.icc`, and enables the systemd user unit `kde-oled-zero-brightness.service`.

## System-Wide Install

```bash
make
sudo make install
systemctl --user enable --now kde-oled-zero-brightness.service
```

## Configuration

Defaults work out of the box on almost all laptops (`eDP-1`, restoring `sRGB`). You can override them via CLI flags or environment variables in a systemd drop-in (`systemctl --user edit kde-oled-zero-brightness.service`):

| Flag | Env var | Default | Description |
|---|---|---|---|
| `-o, --output NAME` | `KDE_OLED_OUTPUT` | `eDP-1` | KWin output name (check `kscreen-doctor -o`) |
| `-r, --restore SRC` | `KDE_OLED_RESTORE` | `sRGB` | Color profile source on wake (`sRGB` or `EDID`) |
| `-i, --icc PATH` | `KDE_OLED_ICC` | auto-discovered | Path to zero-VCGT `black.icc` |

Example systemd drop-in for a panel that uses its built-in EDID color profile on `eDP-2`:

```ini
[Service]
Environment=KDE_OLED_OUTPUT=eDP-2
Environment=KDE_OLED_RESTORE=EDID
```

## Regenerating `black.icc`

`data/black.icc` is a minimal, deterministic 2 KB ICC v2.4 monitor profile containing an all-zero 256-entry 16-bit `vcgt` LUT. You can inspect or regenerate it from scratch with:

```bash
make icc
make test
```

## Notes

- **OLED vs LCD:** On OLED panels, `(0, 0, 0)` physically turns pixels off (true 0 nits). On traditional backlit LCDs, pixels turn pure black while the backlight stays at its minimum hardware level.
- **Safety:** If anything ever goes wrong while the screen is blacked out, press **Brightness Up** once or run `kscreen-doctor output.eDP-1.colorProfileSource.sRGB`.

## License

MIT — see [LICENSE](LICENSE).
