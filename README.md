# QSSR SDK Converter

A PS5 ELF payload that creates an SDK-matched copy of your original QSSR module for a running game or homebrew application. The original file stays unchanged. Generated copies go into folders named after the game.

## Use

1. Download **QSSR.SDK.Matcher.elf** from [Releases](https://github.com/gangouskhan/qssr-sdk-converter/releases).
2. Upload the ELF to `/data/qssrconversion/QSSR.SDK.Matcher.elf` on your PS5.
3. Create `/data/qssrconversion/original/` and put your **untouched** `libScePsmlMfsr2b.prx` inside it.
4. Start the game you want to use the module with and leave it open.
5. Launch the ELF remotely through your usual payload sender, or use **Launch ELF** in Web File Manager. The converter detects the running game, creates or verifies its matched module, shows a completion notification, and **exits automatically**.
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

Each game folder also contains `match.json` with the SDK values and checksums. Status and logs are in `/data/qssrconversion/status.txt` and `matcher.log`. Run the ELF again for another game or an updated game version. It makes one conversion per launch and does not remain running in the background. If detection or conversion fails, it reports the error and exits after a bounded retry period of approximately ten seconds. Leave only the intended native game running.

When upgrading from the old 1.0.x watcher, first create `/data/qssrconversion/stop` and wait for `status.txt` to say `Stopped`, or restart the console. The old watcher must release its instance lock before the new converter can run. Version 1.1.0 does not use the stop file.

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
python3 test_watcher.py
python3 test_single_run.py
python3 test_single_run.py --sanitize
```

Version 1.1.0 uses the corrected application-info title-ID offset (`0x10`) and follows the returned process-record sizes. Its process-discovery and entry-point tests cover successful conversion, cache reuse, missing or ambiguous games, changing processes, unreadable metadata and failures, including automatic payload termination.

The 1.1.0 ELF was tested on firmware 14.42 with Grand Theft Auto IV already running. The first remote launch created a verified copy with mode `0755`; the second reused the same copy. Both launches completed and exited, and the untouched original retained its SHA-256.

## License

GPL-3.0-or-later. Includes code from VI.QSSR, MIT-licensed jsmn and BearSSL. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
