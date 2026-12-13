<!-- Release notes for every release: .github/workflows/release.yml replaces {VERSION}. Put what is new in the release
     description on GitHub after it is published, or above the first heading here before tagging. -->
Flight Deck {VERSION}: a WW2 Pacific carrier flight sim. Fly the F4U-1D Corsair and SBD-5 Dauntless off a US carrier, or the A6M5 Zero and B5N2 Kate off a Japanese one: deck launches, carrier qualification, recovery (including with a shot-up aircraft), CAP against inbound torpedo planes, airfield strikes, close air support and anti-shipping strikes.

## Install

**Windows:** download `FlightDeck-{VERSION}-Setup.exe` and run it. It installs for your user account only, so it needs no administrator prompt. Or unzip `FlightDeck-{VERSION}-win64.zip` anywhere and run `FlightDeck.exe`.

**Linux and Steam Deck** (the Windows build, run through Proton or Wine):

```
curl -fsSL https://github.com/LusciousLuchs/Project-F4U/releases/latest/download/install-linux.sh | bash
```

This adds Flight Deck to your applications menu and a `flight-deck` command. It runs the game with umu-launcher if you have it, else a Proton from Steam, else Wine. `flight-deck --uninstall` removes it.

## Foundry engine preview

`FlightDeck-Foundry-{VERSION}-Setup.exe` (or the `-win64.zip`) is the same game on the Foundry engine, the engine it is moving to: every mission, the islands, the ocean and the sound, rendered with Vulkan 1.3. It installs as its own program ("Flight Deck Foundry") next to Flight Deck, and updates itself the same way. Under Proton, add `FlightDeck-Foundry.exe` to Steam as a non-Steam game.

## Updates

The game updates itself:

- **Windows:** when a newer release is out, the main menu says so. Press U and the game downloads the new installer, checks it against `SHA256SUMS`, installs it and restarts. Add `-- --no-update-check` to the shortcut to turn the check off.
- **Linux:** the launcher checks for a new release each time you start the game, and installs it after checking its checksum.

## Files

| File | What it is |
| --- | --- |
| `FlightDeck-{VERSION}-Setup.exe` | Windows installer (64-bit) |
| `FlightDeck-{VERSION}-win64.zip` | Portable Windows build; also the one to add to Steam as a non-Steam game |
| `install-linux.sh` | Linux installer and launcher |
| `FlightDeck-Foundry-{VERSION}-Setup.exe` | The Foundry engine preview: Windows installer |
| `FlightDeck-Foundry-{VERSION}-win64.zip` | The Foundry engine preview: portable build |
| `SHA256SUMS` | Checksums of the files above |

Controls and tips are in `PLAYING.txt`, which comes with the game. Press F9 in flight to show the controls.
