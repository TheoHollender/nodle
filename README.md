# Nodle

Nodle is a small language for describing graphs and
stating and proving properties about them. This repository contains its compiler,
written in C++20.

## Requirements

- A C++20 compiler
- GNU `make`
- [z3](https://github.com/Z3Prover/z3), used by the checker
  (`sudo apt install libz3-dev` on Ubuntu/Debian)
- [GoogleTest](https://github.com/google/googletest), only needed for the
  tests (`sudo apt install libgtest-dev` on Ubuntu/Debian)
- `clang-format`, only needed for `./lint.sh`

If you use Nix, `nix develop` opens a shell with all of the above.

## Building and running

```sh
make                       # build ./build/nodle and the test runner
make build/nodle           # build only the compiler (no GoogleTest needed)
make test                  # build and run all unit tests
make DEBUG=1               # debug build with AddressSanitizer + UBSan
make clean                 # delete the build directory
./lint.sh                  # format the code (./lint.sh --check to only check)
```

Run the compiler on one or more `.nodle` files:

```sh
./build/nodle examples/hw/HelloWorld.nodle
./build/nodle --debug-lexer examples/hw/HelloWorld.nodle        # print the token stream
./build/nodle -Dl --verbose-lexer-source examples/hw/HelloWorld.nodle  # also print source locations
./build/nodle --debug-parser examples/hw/HelloWorld.nodle        # print the AST
./build/nodle -Dp --verbose-parser-source examples/hw/HelloWorld.nodle # print the AST with the source locations
./build/nodle -Spg examples/hw/HelloWorld.nodle > parser.dot && dot -Tsvg parser.dot -o parser.svg # generate a graph representation of the parser
./build/nodle --emit-cpp examples/hw/HelloWorld.nodle            # print the C++ translation
./build/nodle -o hw.cpp examples/hw/HelloWorld.nodle             # write the C++ translation to hw.cpp
./build/nodle --help
```

Options go before the input files. Without `--debug-lexer`, `--debug-parser`, `--emit-cpp` or `-o`, the
compiler prints nothing and exits with status 0 if the file was parsed successfully.

### Compiling to C++

Nodle is translated to C++20. The generated file is self-contained, so it can be compiled directly:

```sh
./build/nodle -o hw.cpp examples/hw/HelloWorld.nodle
g++ -std=c++20 hw.cpp -o hw && ./hw # prints 42
./build/nodle -o rectangle.cpp examples/rectangle/Rectangle.nodle
g++ -std=c++20 rectangle.cpp -o rectangle && ./rectangle # prints (96, false, 4)
```

With Nix, `nix build` builds the compiler into `./result/bin/nodle`,
`nix run . -- <files>` runs it, and `nix flake check` runs the tests.

# Demo

We provide two sample codes for the demo, in addition to the three sample codes from the previous homeworks.

## Code layout

| Path | Contents |
| --- | --- |
| `nodle/cli/` | Command-line driver and compiler pipeline |
| `nodle/io/` | Source files, locations and error reporting |
| `nodle/lexer/` | Lexer |
| `nodle/ast/` | AST, visitors and printers |
| `nodle/parser/` | Parser-combinator library and the Nodle grammar |
| `nodle/types/` | Type checker and proof checking (z3) |
| `nodle/codegen/` | Translation to C++ |
| `argparse/` | Vendored argument-parsing library |
| `tests/` | Unit tests, mirroring the layout above |
| `examples/` | Example Nodle programs |
