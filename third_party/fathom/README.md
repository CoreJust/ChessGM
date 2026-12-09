# Fathom

ChessGM uses the MIT-licensed Fathom library to read local Syzygy tablebases.
The included files come from [Fathom commit c9c6fef0dddc05d2e242c183acf5833149ab676d](https://github.com/jdart1/Fathom/tree/c9c6fef0dddc05d2e242c183acf5833149ab676d).

Extract the upstream library sources and license with this command.

```sh
git archive c9c6fef0dddc05d2e242c183acf5833149ab676d LICENSE src/tbprobe.c src/tbchess.c src/tbprobe.h src/tbconfig.h src/stdendian.h | tar -xf - -C /path/to/ChessGM/third_party/fathom
```

ChessGM patches `tbprobe.c` to return a failed probe when a table cannot be
mapped or its metadata describes sections outside the mapped file. On failure,
the loader frees partially initialized sections and releases the mapping.
Use complete tables from a trusted source. The loader checks section lengths
and relies on the format's existing symbol, index, and checksum assumptions.

See [LICENSE](LICENSE) for the upstream copyright and license.

The Windows file opener accepts UTF-8 directory paths from UCI.
