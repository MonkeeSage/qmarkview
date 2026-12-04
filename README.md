# QMarkView

A minimal Markdown viewer built with Qt 6. Markdown is rendered with
`QTextDocument::setMarkdown()` (GitHub dialect); fenced code blocks are
syntax-highlighted with [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting)
when it is available.

## Usage

```sh
qmarkview README.md          # open a file
qmarkview --watch notes.md   # reload automatically when the file changes
some-command | qmarkview     # render piped text
qmarkview - < notes.md       # read standard input explicitly
```

Files can also be opened from the File menu, the recent files list, or by
dragging them onto the window.

## Building

Requirements: CMake ≥ 3.21, a C++20 compiler, Qt ≥ 6.5 (Widgets).
Optional: KF6SyntaxHighlighting for code block highlighting.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local   # optional
```

Pass `-DQMARKVIEW_SYNTAX_HIGHLIGHTING=OFF` to build without syntax
highlighting even if KF6SyntaxHighlighting is installed.

## Code style

Formatting is defined in `.clang-format` (Qt style). With `clang-format` installed:

```sh
cmake --build build --target format        # reformat src/
cmake --build build --target format-check  # fail if anything is unformatted
```

## License

MIT, see [LICENSE](LICENSE).
