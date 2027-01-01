# QSSR SDK Converter

A PS5 ELF payload that creates an SDK-matched copy of your original QSSR module for a running game or homebrew application. The original file stays unchanged. Generated copies go into folders named after the game.

## Use

1. Download **QSSR.SDK.Matcher.elf** from [Releases](https://github.com/gangouskhan/qssr-sdk-converter/releases).
2. Upload the ELF to `/data/qssrconversion/QSSR.SDK.Matcher.elf` on your PS5.
3. Create `/data/qssrconversion/original/` and put your **untouched** `libScePsmlMfsr2b.prx` inside it.
4. Launch the ELF through your usual homebrew payload loader, or use **Launch ELF** in Web File Manager.
5. Start the game you want to use the module with. If it is already running, leave it open. Wait for the converter's completion notification.
6. Open `/data/qssrconversion/<Game name>/`. Copy its generated `libScePsmlMfsr2b.prx` to the location required by your game or QSSR payload, and set that destination file's permissions to `0755`.

For example, a game named `Your Game` produces:

```text
/data/qssrconversion/Your Game/libScePsmlMfsr2b.prx
/data/qssrconversion/Your Game/match.json
```

Keep the untouched module in `original/` for future conversions. You can move the generated copies wherever they are needed.

The original module must be 927,818 bytes with SHA-256:

```text
3e038374368d196c9bc42cc0167e80a63f29d4413d7110e4233b3bfb3ae25a18
```

Each game folder also contains `match.json` with the SDK values and checksums. Status and logs are in `/data/qssrconversion/`. Create a file named `stop` there to stop the watcher; remove it before starting again.

The converter reads SDK declarations from the running title's mounted files, including backported installations. The game or its QSSR payload still needs to load and use the resulting module. The original module is not included in this repository or its release downloads.

## Build

Use Python 3 and a compatible [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk):

```sh
python3 build.py --sdk /path/to/ps5-payload-sdk
```

The ELF is written to `build/QSSR.SDK.Matcher.elf`. Release builds use SDK revision `dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0` and a firmware-14.42-capable runtime with `libc.a` SHA-256 `a499b922a9cb482f43764000f4749b16754eafc8a66d8dcee42ce758cbfb3310`. Matching SDK source is provided with the release.

Offline conversion tests require your own original module:

```sh
python3 test.py --reference /path/to/libScePsmlMfsr2b.prx
python3 test.py --reference /path/to/libScePsmlMfsr2b.prx --sanitize
```

## License

GPL-3.0-or-later. Includes code from VI.QSSR, MIT-licensed jsmn and BearSSL. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
